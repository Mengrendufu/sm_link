// SPDX-License-Identifier: WTFPL
#include "svc_link.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include "bsp.h"
#include "sm_port.h"
#include "svc_carrier.h"
#include "svc_msg.h"
#include "svc_service.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("svc_link")

SvcLink svcLink;

static void SvcLink_init_(SST_Task *task, SST_Evt const *evt) {
    SvcLink *me = container_of(task, SvcLink, super);
    SM_Linker_init(&me->linker, evt);
    SST_TimeEvt_arm(&me->retryTimeEvt,
                    BSP_TICKS_PER_SEC / 100U, BSP_TICKS_PER_SEC / 100U);
}

static void SvcLink_dispatch_(SST_Task *task, SST_Evt const *evt) {
    SvcLink *me = container_of(task, SvcLink, super);
    SM_Hsm_dispatch_(&me->linker.hsm, evt);
}

void SvcLink_post(SvcLink *me, SM_Link_Evt *evt) {
    evt->ctx.linker = &me->linker;
    evt->ctx.encoder = &me->encoder;
    SST_Task_post(&me->super, &evt->super);
}

void SM_Linker_selfPost(SM_Linker *me, void const *evt) {
    SvcLink *host = container_of(me, SvcLink, linker);
    SST_Task_post(&host->super, evt);
}

void SM_Linker_selfRecall(SM_Linker *me, void *eQueue) {
    SvcLink *host = container_of(me, SvcLink, linker);
    (void)SST_Task_recall(&host->super, eQueue);
}

// ---- TX backend ----------------------------------------------------

// Byte sink: the whole datagram is assembled before sendto.
static void SvcLink_emitByte_(void *ctx, uint8_t byte) {
    SvcLink *me = ctx;
    SM_REQUIRE(me->wireLen < sizeof me->wire);
    me->wire[me->wireLen++] = byte;
}

// Encoder GC is bookkeeping only: the msg segment stays owned by the
// event reference chain and is reclaimed through SST_gc.
static void SvcLink_encGc_(void *ctx, uint8_t const *raw) {
    SvcLink *me = ctx;
    me->txFrame.raw = NULL;
    (void)raw;
}

static void SvcLink_encNotify_(void *ctx, HdlcEncoderStatus status) {
    SvcLink *me = ctx;
    me->encoding = (status == HDLC_ENCODER_BUSY);
}

// Mounted TX adapter: synchronous UDP send — encode the attempt Seq,
// assemble one datagram, sendto, report completion. The send reference
// is consumed by done(), which posts it back as TRAN_DONE.
static void SvcLink_trigSending_(SM_Linker *me, SM_Link_Evt const *evt,
                                 uint8_t seq, SM_LinkSink_TranDoneNotify done)
{
    SvcLink *ao = container_of(me, SvcLink, linker);
    HdlcEncoder *encoder;
    SM_REQUIRE(evt != NULL && done != NULL);
    encoder = evt->ctx.encoder;
    SM_REQUIRE(encoder == &ao->encoder);
    SvcMsg_stampSeq((uint8_t *)evt->msg.raw, seq);
    ao->wireLen = 0U;
    ao->txFrame.raw = evt->msg.raw;
    HdlcEncoder_init(encoder, &ao->txFrame);
    while (ao->encoding) {
        HdlcEncoder_dispatch(encoder);
    }
    // sendto returning means the kernel accepted the datagram; loss
    // beyond this point is the link's own business.
    (void)sendto(ao->sock, ao->wire, ao->wireLen, 0U,
                 (struct sockaddr const *)&ao->peer, sizeof ao->peer);
    done(me, evt, &ao->doneEvt);
}

// ---- RX pump side --------------------------------------------------

// Acquire sink: supply contract — pool exhaustion asserts inside
// SST_Evt_new, so a returned carrier is always usable.
static HdlcDecoderFrame *SvcLink_acquire_(void *ctx) {
    (void)ctx;
    return &svcCarrier_new()->frame;
}

// Frame sink: the decoded frame body becomes the msg segment of a
// pooled RECV_FRAME event; the post transfers the pump's carrier
// reference to this link AO's inbox.
static void SvcLink_frameSink_(void *ctx, HdlcDecoderFrame *frame) {
    SvcLink *me = ctx;
    SvcCarrier *c = container_of(frame, SvcCarrier, frame);
    if (frame->raw[SVC_HDR_LEN] < SVC_PLD_DATA) {
        SST_gc(&c->evt.super);
        return;
    }
    SvcMsg_prepare(&c->evt, frame->raw);
    c->evt.super.sig = SM_LINK_RECV_FRAME_SIG;
    SvcLink_post(me, &c->evt);
}

// The pump is this instance's side thread: it only feeds bytes to its
// own decoder, which serializes all dispatch on this context.
static void *SvcLink_rxPump_(void *arg) {
    SvcLink *me = arg;
    uint8_t const flag = me->framing->frameFlag();
    uint8_t const esc = me->framing->escape();
    uint8_t buf[1024];
    HdlcDecoderEvt e;
    for (;;) {
        ssize_t const n = recvfrom(me->sock, buf, sizeof buf, 0U,
                                   NULL, NULL);
        ssize_t i;
        if (n <= 0) {
            continue; // interrupted or empty datagram
        }
        for (i = 0; i < n; ++i) {
            e.byte = buf[i];
            e.sig = buf[i] == flag ? HDLC_DECODER_FRAME_FLAG_SIG :
                    buf[i] == esc  ? HDLC_DECODER_ESCAPE_SIG :
                                     HDLC_DECODER_BYTE_SIG;
            HdlcDecoder_dispatch(&me->decoder, &e);
        }
    }
    return NULL;
}

// ---- assembly ------------------------------------------------------

void SvcLink_ctor(SvcLink *me, HdlcFramingVtbl const *framing) {
    HdlcEncoderNotifySink notify = { SvcLink_encNotify_, me };
    HdlcDecoderAcquireSink acquire = { SvcLink_acquire_, me };
    HdlcDecoderFrameSink frameSink = { SvcLink_frameSink_, me };
    SM_REQUIRE(me != NULL && framing != NULL);
    me->framing = framing;
    me->sock = -1;
    me->encoding = false;
    me->wireLen = 0U;
    me->txFrame.emit.emit = SvcLink_emitByte_;
    me->txFrame.emit.ctx = me;
    me->txFrame.gc.gc = SvcLink_encGc_;
    me->txFrame.gc.ctx = me;
    HdlcEncoder_ctor(&me->encoder, framing, notify);
    HdlcDecoder_ctor(&me->decoder, framing, acquire, frameSink);
    SM_LinkPendingTable_ctor(&me->linker.pendingTbl,
                             me->pendingSto, SVC_LINK_PENDING_LEN);
    SM_LinkDeferTable_ctor(&me->linker.deferTbl,
                           me->deferEpSto, SVC_LINK_DEFER_EP_NUM);
    SM_Linker_ctor(&me->linker, me->genDefer, SVC_LINK_GEN_DEFER_LEN);
    me->linker.instMatch = SvcMsg_matchAck;
    me->linker.makeAck = SvcMsg_makeAck;
    me->linker.recvProcess = SvcService_recvFrameProcess;
    me->linker.trigSending = SvcLink_trigSending_;
    SM_ALLEGE(SM_Linker_mountDeferQ(&me->linker, me->cmdDeferSto,
                                    SVC_LINK_CMD_DEFER_LEN, SvcMsg_isCmd));
    SST_Task_ctor(&me->super, SvcLink_init_, SvcLink_dispatch_);
    SST_TimeEvt_ctor(&me->retryTimeEvt, SM_LINK_RETRY_TIMEOUT_SIG, &me->super);
}

void SvcLink_start(SvcLink *me, SST_TaskPrio prio) {
    struct sockaddr_in local = { 0 };
    SM_REQUIRE(me != NULL);
    me->sock = socket(AF_INET, SOCK_DGRAM, 0);
    SM_REQUIRE(me->sock >= 0);
    local.sin_family = AF_INET;
    local.sin_port = htons((uint16_t)BSP_LOCAL_PORT);
    SM_REQUIRE(inet_pton(AF_INET, BSP_LOCAL_ADDR,
                         &local.sin_addr) == 1);
    SM_REQUIRE(bind(me->sock, (struct sockaddr const *)&local,
                    sizeof local) == 0);
    me->peer.sin_family = AF_INET;
    me->peer.sin_port = htons((uint16_t)BSP_REMOTE_PORT);
    SM_REQUIRE(inet_pton(AF_INET, BSP_REMOTE_ADDR,
                         &me->peer.sin_addr) == 1);
    // The AO task must be accepting posts before the pump can feed it.
    SST_Task_start(&me->super, prio, me->inbox,
                   (SST_QCtr)SVC_LINK_INBOX_LEN, NULL);
    SM_REQUIRE(pthread_create(&me->rxThread, NULL,
                              SvcLink_rxPump_, me) == 0);
    (void)pthread_detach(me->rxThread);
}
