/* SPDX-License-Identifier: WTFPL */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dbc_assert.h"
#include "loopback_evt.h"
#include "protocol_template.h"
#include "sm_assert.h"
#include "sm_link_hdlc.h"
#include "sm_link_msg.h"
#include "sm_linker.h"

static SM_Linker linker;
static SM_LinkHdlc pipe;
static HANDLE received;
static SST_Evt const *inbox[8];
static SST_Evt const *deferred[4];
static SM_Link_Evt const *pending[4];
static SM_LinkDeferQ deferQs[1];
static SST_Evt const *commandDeferred[2];
static uint8_t txBody[] = { 0U, PROTOCOL_COMMAND, 3U, 42U, 0x7EU, 0x7DU };
static SM_Link_Evt txEvent;
static uint8_t waitingBody[] = { 0U, PROTOCOL_COMMAND, 3U, 43U, 0x7EU, 0x7DU };
static SM_Link_Evt waitingEvent;
static uint8_t infoBody[] = { 0U, PROTOCOL_INFO, 0U };
static SM_Link_Evt infoEvent;
static uint8_t rxBody[sizeof txBody];
static SM_Link_Evt rxEvent = { .msg = rxBody };
static SM_LinkDoneEvt doneEvt;
static uint8_t decoderBody[sizeof txBody];
static HdlcDecoderFrame decoderFrame = { decoderBody, sizeof decoderBody };
static uint8_t wire[2U + 2U * (sizeof txBody + 1U)];
static size_t wireSize;

static void emitByte(void *ctx, uint8_t byte) {
    (void)ctx;
    if (wireSize == sizeof wire) {
        abort();
    }
    wire[wireSize++] = byte;
}

static HdlcDecoderFrame *acquireFrame(void *ctx) {
    (void)ctx;
    return &decoderFrame;
}

static void receiveFrame(void *ctx, HdlcDecoderFrame *frame) {
    SM_Linker *me = ctx;
    size_t len = PROTOCOL_HEADER_SIZE + frame->raw[2];
    ProtocolMsg msg;
    if (len > sizeof rxBody || !Protocol_unpack(frame->raw, len, &msg)) {
        abort();
    }
    /* The next send cannot run until this RX event has been dispatched. */
    memcpy(rxBody, frame->raw, len);
    rxEvent.super.sig = SM_LINK_RECV_FRAME_SIG;
    SST_Task_post(&me->super, &rxEvent.super);
    if (msg.recID == PROTOCOL_ACK && msg.payload[1] == waitingBody[3]) {
        SST_Task_post(&me->super, &infoEvent.super);
    }
}

static bool hasPendingCommand_(SM_Linker const *me) {
    size_t i;
    for (i = 0U; i < me->pendingTbl.size; ++i) {
        SM_Link_Evt const *entry = me->pendingTbl.sto[i];
        if (entry != NULL && SM_LinkMsg_isPendable(entry)) {
            return true;
        }
    }
    return false;
}

void SM_Linker_deferFail(SM_Linker *me, SM_Link_Evt const *evt,
                         SST_EQueue const *queue) {
    (void)me;
    (void)evt;
    (void)queue;
    abort();
}

void SM_Linker_enterFail(SM_Linker *me, SM_Link_Evt const *evt) {
    (void)me;
    (void)evt;
    abort();
}

void SM_Linker_trigMsgSending(SM_Linker *me, SM_Link_Evt const *evt,
                              uint8_t seq, SM_LinkSink_TranDoneNotify done) {
    uint8_t attempt[sizeof txBody];
    size_t len = Protocol_msgSize(evt->msg);
    size_t i;
    if (len > sizeof attempt) {
        abort();
    }
    if ((evt == &infoEvent || evt == &waitingEvent) &&
        hasPendingCommand_(me)) {
        abort();
    }
    wireSize = 0U;
    memcpy(attempt, evt->msg, len);
    Protocol_updateMsgSeq(attempt, seq);
    if (!SM_LinkHdlc_send(&pipe, attempt)) {
        abort();
    }
    while (pipe.encoding) {
        SM_LinkHdlc_encodeStep(&pipe);
    }
    /* The in-memory transport has accepted the whole encoded frame. */
    done(me, evt, &doneEvt);
    for (i = 0U; i < wireSize; ++i) {
        uint8_t byte = wire[i];
        HdlcDecoderEvt input = { HDLC_DECODER_BYTE_SIG, byte };
        if (byte == HdlcFraming_defaultVtbl.frameFlag()) {
            input.sig = HDLC_DECODER_FRAME_FLAG_SIG;
        } else if (byte == HdlcFraming_defaultVtbl.escape()) {
            input.sig = HDLC_DECODER_ESCAPE_SIG;
        }
        SM_LinkHdlc_decode(&pipe, &input);
    }
}

void SM_Linker_recvFrameProcess(SM_Linker *me, SM_Link_Evt const *frame) {
    ProtocolMsg msg;
    size_t len = Protocol_msgSize(frame->msg);
    if (!Protocol_unpack(frame->msg, len, &msg)) {
        abort();
    }
    if (msg.recID == PROTOCOL_COMMAND && msg.payloadLen == 3U &&
        memcmp(msg.payload + 1U, txBody + PROTOCOL_HEADER_SIZE + 1U, 2U) == 0) {
        SM_Link_Evt const *entry = NULL;
        size_t k;
        for (k = 0U; k < me->pendingTbl.size; ++k) {
            SM_Link_Evt const *p = me->pendingTbl.sto[k];
            if (p != NULL && SM_LinkMsg_match(p, frame)) {
                entry = p;
                break;
            }
        }
        if (entry != &txEvent && entry != &waitingEvent) {
            abort();
        }
    } else if (msg.recID == PROTOCOL_INFO && msg.payloadLen == 0U) {
        if (!SetEvent(received)) {
            abort();
        }
    } else {
        abort();
    }
}

void SST_onStart(void) {}
void SST_onIdle(void) {}

void SM_onAssert(char const *module, int label) {
    fprintf(stderr, "%s:%d: assertion failed\n", module, label);
    abort();
}

void DBC_fault_handler(char const *module, int label) {
    SM_onAssert(module, label);
}

int main(void) {
    SM_LinkHdlcConfig const config = {
        .framing = &HdlcFraming_defaultVtbl,
        .emit = { emitByte, NULL },
        .acquire = { acquireFrame, NULL },
        .received = { receiveFrame, &linker }
    };
    received = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (received == NULL) {
        return EXIT_FAILURE;
    }
    SST_init();
    SM_LinkHdlc_ctor(&pipe, &config);
    SM_Linker_ctor(&linker, deferred, 4U);
    SM_LinkPendingTable_ctor(&linker.pendingTbl, pending, 4U);
    SM_LinkDeferTable_ctor(&linker.deferTbl, deferQs, 1U);
    if (!SM_Linker_mountDeferQ(&linker, commandDeferred, 2U,
                               Protocol_isCommandMsg)) {
        abort();
    }
    SST_Task_start(&linker.super, 1U, inbox, 8U, NULL);
    SM_Linker_msgMount(&infoEvent, infoBody);
    infoEvent.super.sig = SM_LINK_TRAN_MSG_SIG;
    SM_Linker_msgMount(&txEvent, txBody);
    txEvent.super.sig = SM_LINK_TRAN_MSG_SIG;
    SM_Linker_msgMount(&waitingEvent, waitingBody);
    waitingEvent.super.sig = SM_LINK_TRAN_MSG_SIG;
    SST_Task_post(&linker.super, &txEvent.super);
    SST_Task_post(&linker.super, &waitingEvent.super);
    if (WaitForSingleObject(received, 5000U) != WAIT_OBJECT_0) {
        fputs("Loopback did not complete the ACK exchange\n", stderr);
        return EXIT_FAILURE;
    }
    if (deferQs[0].queue.nUsed != 0U) {
        fputs("Command defer queue did not drain\n", stderr);
        return EXIT_FAILURE;
    }
    CloseHandle(received);
    puts("Loopback confirmed the command and received the info frame");
    return EXIT_SUCCESS;
}
