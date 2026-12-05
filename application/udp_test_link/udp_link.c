//============================================================================
// SPDX-License-Identifier: WTFPL
#include "udp_link.h"
#include "sm_port.h"
#include "comm_broker_priv.h"
#include "comm_msg.h"
#include "sm_assert.h"
#include "bsp.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

SM_DEFINE_MODULE("udp_link")

// for sending ===============================================================
static uint8_t wire_[96];
static size_t wireLen_;

// encoder facilitie =========================================================
static void UdpLink_emitByte(void *ctx, uint8_t byte);
static void UdpLink_encGc(void *ctx, uint8_t const *raw);
static HdlcEncoderFrameSink ecdFrame;

// HdlcEncoderByteSink::emit::emit
static void UdpLink_emitByte(void *ctx, uint8_t byte) {
    (void)ctx;
    if (wireLen_ < sizeof wire_) {
        wire_[wireLen_++] = byte;
    }
}

// HdlcEncoderFrameSink::gc::gc
static void UdpLink_encGc(void *ctx, uint8_t const *raw) {
    (void)ctx;
    (void)raw;
    ecdFrame.raw = (uint8_t const *)0;
}

// HdlcEncoderNotifySink::notify
static void UdpLink_encNotify(void *ctx, HdlcEncoderStatus status);
static HdlcEncoderNotifySink ecdNotify;

static bool encoding_;
static void UdpLink_encNotify(void *ctx, HdlcEncoderStatus status) {
    (void)ctx;
    encoding_ = (status == HDLC_ENCODER_BUSY);
}

// decoder facilitie =========================================================
static HdlcDecoderFrame *UdpLink_acquire(void *ctx);
static void UdpLink_frameSink(void *ctx, HdlcDecoderFrame *frame);
HdlcDecoderAcquireSink acquire;
HdlcDecoderFrameSink frameSink;

// HdlcDecoderFrameSink::acquire
static HdlcDecoderFrame *UdpLink_acquire(void *ctx) {
    HdlcDecoderFrame *frame;

    (void)ctx;
    frame = (HdlcDecoderFrame *)malloc(sizeof *frame);
    SM_REQUIRE(frame != NULL);
    frame->raw = (uint8_t *)malloc(96U);
    SM_REQUIRE(frame->raw != NULL);
    frame->size = 96U;
    return frame;
}

// HdlcDecoderFrameSink::emit
static void UdpLink_frameSink(void *ctx, HdlcDecoderFrame *frame) {
    CommBroker * const ao = ctx;

    // to linker
    SM_Link_Evt *in = SST_NEW(SM_Link_Evt, SM_LINK_RECV_FRAME_SIG);

    // decoder know exactly it's link context
    in->ctx.linker = &ao->linkerUdp;
    in->ctx.encoder = &ao->encoderHdlcUdp;
    in->msg.raw = frame->raw;
    in->msg.retryLeft = 0U;
    in->msg.retryCtr = 0U;
    in->msg.characteristics = 0U;

    // recId decides what this frame is on the wire
    switch (((uint8_t const *)frame->raw)[1]) {
        case COMM_BROKER_REC_ACK: {
            SM_LinkMsg_setAck(in, true);
            break;
        }
        case COMM_BROKER_REC_RELIABLE:
        case COMM_BROKER_REC_RELIABLE_ORDERED: {
            SM_LinkMsg_setPendable(in, true);
            break;
        }
        default: {
            break;
        }
    }

    // to broker
    CommBrokerRepostEvt *brEvt = SST_NEW(CommBrokerRepostEvt,
                                         COMM_BROKER_RECV_UDP_HDLC_MSG_SIG);
    brEvt->linker = &ao->linkerUdp;
    brEvt->inner = &in->super;

    free(frame);
    SST_Task_post(&ao->super, &brEvt->super);
}

// transport =================================================================
static int sock_ = -1;
static struct sockaddr_in peer_;

// recv pump =================================================================
static void UdpLink_onRxByte_(CommBroker * const ao, uint8_t byte) {
    HdlcDecoderEvt ev;

    if (byte == (*HdlcFraming_defaultVtbl.frameFlag)()) {
        ev.sig = HDLC_DECODER_FRAME_FLAG_SIG;
    } else if (byte == (*HdlcFraming_defaultVtbl.escape)()) {
        ev.sig = HDLC_DECODER_ESCAPE_SIG;
    } else {
        ev.sig = HDLC_DECODER_BYTE_SIG;
    }
    ev.byte = byte;
    HdlcDecoder_dispatch(&ao->decoderHdlcUdp, &ev);
}
static void *UdpLink_rxPump_(void *arg) {
    CommBroker * const ao = arg;
    uint8_t buf[96];

    for (;;) {
        ssize_t const n = recvfrom(sock_, buf, sizeof buf, 0U,
                                   (struct sockaddr *)0, (socklen_t *)0);
        ssize_t i;
        for (i = 0; i < n; ++i) {
            UdpLink_onRxByte_(ao, buf[i]);
        }
    }
    return (void *)0;
}

static void UdpLink_dump_(char const *tag, uint8_t const *raw);

// sm_link facilitie =========================================================
static void UdpLink_trigSending(SM_Linker *me, SM_Link_Evt const *evt,
                                uint8_t seq, SM_LinkSink_TranDoneNotify done)
{
    static SM_LinkDoneEvt doneEvt_;
    HdlcEncoder * const encoder = (HdlcEncoder *)evt->ctx.encoder;

    ((uint8_t *)evt->msg.raw)[0] = seq;
    UdpLink_dump_("send", (uint8_t const *)evt->msg.raw);
    wireLen_ = 0U;
    ecdFrame.raw = (uint8_t const *)evt->msg.raw;
    HdlcEncoder_init(encoder, &ecdFrame);
    while (encoding_) {
        HdlcEncoder_dispatch(encoder);
    }
    (void)sendto(sock_, wire_, wireLen_, 0U,
                 (struct sockaddr const *)&peer_, sizeof peer_);
    done(me, evt, &doneEvt_);
}

// One line per frame body, shared by the TX and RX traces.
static void UdpLink_dump_(char const *tag, uint8_t const *raw) {
    char kind[7];
    char typeS[3] = "--";
    char seqS[4] = "---";
    char sigS[3] = "--";
    uint32_t arg = 0U;

    switch (raw[1]) {
        case COMM_BROKER_REC_PASSTHRU_DATA: {
            (void)strcpy(kind, "data");
            (void)snprintf(typeS, sizeof typeS, "%02X", raw[3]);
            if (raw[2] >= 4U) {
                (void)memcpy(&arg, &raw[4], 4U);
            }
            break;
        }
        case COMM_BROKER_REC_PASSTHRU_CMD: {
            (void)strcpy(kind, "ptcmd");
            (void)snprintf(sigS, sizeof sigS, "%02X", raw[3]);
            if (raw[2] >= 4U) {
                (void)memcpy(&arg, &raw[4], 4U);
            }
            break;
        }
        case COMM_BROKER_REC_RELIABLE: {
            (void)strcpy(kind, "rel");
            (void)snprintf(seqS, sizeof seqS, "%3u", raw[3]);
            (void)snprintf(sigS, sizeof sigS, "%02X", raw[4]);
            if (raw[2] >= 4U) {
                (void)memcpy(&arg, &raw[5], 4U);
            }
            break;
        }
        case COMM_BROKER_REC_RELIABLE_ORDERED: {
            (void)strcpy(kind, "relord");
            (void)snprintf(seqS, sizeof seqS, "%3u", raw[3]);
            (void)snprintf(sigS, sizeof sigS, "%02X", raw[4]);
            if (raw[2] >= 4U) {
                (void)memcpy(&arg, &raw[5], 4U);
            }
            break;
        }
        default: {
            (void)snprintf(kind, sizeof kind, "id%u", raw[1]);
            break;
        }
    }
    (void)printf("[%s] %-6s Seq=%3u Len=%3u type=%s cmdSeq=%s sig=%s arg=%08X\n",
                 tag, kind, raw[0], raw[2], typeS, seqS, sigS, arg);
    (void)fflush(stdout);
}

static void UdpLink_recvProcess(SM_Linker *me, SM_Link_Evt const *frame) {
    (void)me;
    UdpLink_dump_("recv", (uint8_t const *)frame->msg.raw);
}

static SM_Link_Evt const *UdpLink_makeAck(SM_Link_Evt const *frame) {
    SM_Link_Evt *ackEvt = SST_NEW(SM_Link_Evt, SM_LINK_TRAN_MSG_SIG);
    uint8_t *ackBody = (uint8_t *)malloc(6U);
    uint8_t const *frameRaw = (uint8_t const *)frame->msg.raw;
    ackBody[0] = 0; // Seq, filled by trigSending
    ackBody[1] = COMM_BROKER_REC_ACK; // Protocol Category Header
    ackBody[2] = 3;
    ackBody[3] = frameRaw[1]; // recId of curr reliable frame
    ackBody[4] = frameRaw[3]; // cmdSeq
    ackBody[5] = frameRaw[4]; // cmdSig

    ackEvt->ctx.linker = frame->ctx.linker;
    ackEvt->ctx.encoder = frame->ctx.encoder;
    ackEvt->msg.raw = (void const *)ackBody;
    ackEvt->msg.retryLeft = 0U;
    ackEvt->msg.retryCtr = 0U;
    ackEvt->msg.characteristics = 0U;
    SM_LinkMsg_setAck(ackEvt, true);

    return ackEvt;
}

static bool UdpLink_matchAck(SM_Link_Evt const *ack,
                             SM_Link_Evt const *pending)
{
    uint8_t const *a = (uint8_t const *)ack->msg.raw;
    uint8_t const *p = (uint8_t const *)pending->msg.raw;

    return (a[3] == p[1]) &&   // recId of the frame being acknowledged
           (a[4] == p[3]) &&   // cmdSeq
           (a[5] == p[4]);     // cmdSig
}

// DeferQ::IMount of: msg set in a deferQ ....................................
static bool UdpLink_isDeferSeqA(SM_Link_Evt const *evt) {
    bool msgBelongsToThisDeferQ = false;
    uint8_t const msgCmdSig = ((uint8_t const *)evt->msg.raw)[4];
    switch (msgCmdSig) {
        case UDP_LINK_HDLC_CMD_SEQ_A: {
            msgBelongsToThisDeferQ = true;
            break;
        }
        default: {
            break;
        }
    }
    return msgBelongsToThisDeferQ;
}

static bool UdpLink_isDeferSeqB(SM_Link_Evt const *evt) {
    bool msgBelongsToThisDeferQ = false;
    uint8_t const msgCmdSig = ((uint8_t const *)evt->msg.raw)[4];
    switch (msgCmdSig) {
        case UDP_LINK_HDLC_CMD_SEQ_B: {
            msgBelongsToThisDeferQ = true;
            break;
        }
        default: {
            break;
        }
    }
    return msgBelongsToThisDeferQ;
}

// construct =================================================================
void UdpLink_ctor(CommBroker *ao) {
    static SM_LinkEvtBase const *genDefer_[32];
    static SM_Link_Evt const *pendingSto_[16];
    static SM_LinkDeferQ deferEpSto_[2];
    static SM_LinkEvtBase const *epDeferSto_[2][16];

    struct sockaddr_in local;

    (void)memset(&local, 0, sizeof local);
    (void)memset(&peer_, 0, sizeof peer_);
    sock_ = socket(AF_INET, SOCK_DGRAM, 0);
    SM_REQUIRE(sock_ >= 0);

    local.sin_family = AF_INET;
    local.sin_port = htons((uint16_t)BSP_LOCAL_PORT);
    SM_ALLEGE(inet_pton(AF_INET, BSP_LOCAL_ADDR, &local.sin_addr) == 1);
    SM_ALLEGE(bind(sock_, (struct sockaddr const *)&local, sizeof local) == 0);

    peer_.sin_family = AF_INET;
    peer_.sin_port = htons((uint16_t)BSP_REMOTE_PORT);
    SM_ALLEGE(inet_pton(AF_INET, BSP_REMOTE_ADDR, &peer_.sin_addr) == 1);

    ecdFrame.emit.emit = &UdpLink_emitByte;
    ecdFrame.emit.ctx = ao;
    ecdFrame.gc.gc = &UdpLink_encGc;
    ecdFrame.gc.ctx = ao;

    ecdNotify.notify = &UdpLink_encNotify;
    ecdNotify.ctx = ao;
    HdlcEncoder_ctor(&ao->encoderHdlcUdp, &HdlcFraming_defaultVtbl, ecdNotify);

    acquire.acquire = &UdpLink_acquire;
    acquire.ctx = ao;
    frameSink.emit = &UdpLink_frameSink;
    frameSink.ctx = ao;
    HdlcDecoder_ctor(&ao->decoderHdlcUdp, &HdlcFraming_defaultVtbl,
                     acquire, frameSink);

    SM_LinkPendingTable_ctor(&ao->linkerUdp.pendingTbl, pendingSto_,
                             ARRAY_NELEM(pendingSto_));
    SM_LinkDeferTable_ctor(&ao->linkerUdp.deferTbl, deferEpSto_,
                           ARRAY_NELEM(deferEpSto_));
    SM_Linker_ctor(&ao->linkerUdp, genDefer_, ARRAY_NELEM(genDefer_));
    ao->linkerUdp.instMatch = &UdpLink_matchAck;
    ao->linkerUdp.makeAck = &UdpLink_makeAck;
    ao->linkerUdp.recvProcess = &UdpLink_recvProcess;
    ao->linkerUdp.trigSending = &UdpLink_trigSending;
    (void)SM_Linker_mountDeferQ(&ao->linkerUdp, epDeferSto_[0],
                                ARRAY_NELEM(epDeferSto_[0]),
                                &UdpLink_isDeferSeqA);
    (void)SM_Linker_mountDeferQ(&ao->linkerUdp, epDeferSto_[1],
                                ARRAY_NELEM(epDeferSto_[1]),
                                &UdpLink_isDeferSeqB);
}

static pthread_t rxThread_;
void UdpLink_start(CommBroker *ao) {
    SM_ALLEGE(pthread_create(&rxThread_, (pthread_attr_t const *)0,
                             &UdpLink_rxPump_, ao) == 0);
}
