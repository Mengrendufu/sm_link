/* SPDX-License-Identifier: WTFPL */
/* Ordering verification for the generic busy-defer queue. The send
 * backend parks every transmission instead of completing it, so the
 * test thread alone decides when TRAN_DONE arrives; each phase
 * synchronizes on the linker's own queue occupancy and send log, never
 * on wall-clock guesses. Asserts the three pop-end (LIFO) entries —
 * ACKs, sequential-defer history, retries — against fresh FIFO traffic.
 * AO inbox insertion stays FIFO throughout; posts are serialized from
 * this thread so dispatch order follows post order. */
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include "dbc_assert.h"
#include "loopback_evt.h"
#include "protocol_template.h"
#include "sm_assert.h"
#include "sm_link_msg.h"
#include "sm_linker.h"

#define CHECK(cond_)                                                   \
    do {                                                               \
        if (!(cond_)) {                                                \
            fprintf(stderr, "ordering check failed: %s\n", #cond_);   \
            return EXIT_FAILURE;                                       \
        }                                                              \
    } while (0)

static SM_Linker linker;
static SST_Evt const *inbox[8];
static SST_Evt const *deferred[8];
static SM_Link_Evt const *pending[4];
static SM_LinkDeferQ deferQs[1];
static SST_Evt const *commandDeferred[2];

static uint8_t cmd1Body[] = { 0U, PROTOCOL_COMMAND, 3U, 0x11U, 0xAAU, 0xBBU };
static uint8_t cmd2Body[] = { 0U, PROTOCOL_COMMAND, 3U, 0x22U, 0xCCU, 0xDDU };
static uint8_t infoBody[] = { 0U, PROTOCOL_INFO, 0U };
static uint8_t ackPriBody[] = { 0U, PROTOCOL_ACK, 2U, PROTOCOL_COMMAND, 0x99U };
static uint8_t rxAckBody[PROTOCOL_ACK_SIZE];

static SM_Link_Evt cmd1Evt;
static SM_Link_Evt cmd2Evt;
static SM_Link_Evt ackPriEvt;
static SM_Link_Evt infoEvt[6];
static SM_Link_Evt rxAckEvt;
static SST_Evt retryTick;

static SM_Link_Evt const *sentLog[16];
static size_t volatile sentCnt;
static SM_Link_Evt const *volatile inFlightEvt;
static SM_LinkSink_TranDoneNotify inFlightDone;
static SM_LinkDoneEvt doneCarrier;

void SM_Linker_trigMsgSending(SM_Linker *me, SM_Link_Evt const *evt,
                              uint8_t seq, SM_LinkSink_TranDoneNotify done) {
    (void)me;
    (void)seq;
    if (sentCnt >= (sizeof sentLog / sizeof sentLog[0])) {
        abort();
    }
    sentLog[sentCnt++] = evt;
    inFlightEvt = evt;
    inFlightDone = done;
    /* Completion is withheld; the test cranks it per phase. */
}

void SM_Linker_recvFrameProcess(SM_Linker *me, SM_Link_Evt const *frame) {
    (void)me;
    (void)frame;
    abort(); /* The test injects ACK frames only. */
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

void SST_onStart(void) {}
void SST_onIdle(void) {}

void SM_onAssert(char const *module, int label) {
    fprintf(stderr, "%s:%d: assertion failed\n", module, label);
    abort();
}

void DBC_fault_handler(char const *module, int label) {
    SM_onAssert(module, label);
}

static int waitFor(size_t volatile *field, size_t target) {
    int i;
    for (i = 0; i < 5000; ++i) {
        if (*field == target) {
            return 1;
        }
        Sleep(1U);
    }
    return 0;
}

/* Release the parked send as TRAN_DONE through the backend-supplied
 * carrier, exactly once per trigMsgSending. */
static void completeSend(void) {
    SM_Link_Evt const *evt = inFlightEvt;
    if (evt == NULL || inFlightDone == NULL) {
        abort();
    }
    inFlightEvt = NULL;
    inFlightDone(&linker, evt, &doneCarrier);
}

static void mountTx(SM_Link_Evt *evt, void const *body) {
    SM_Linker_msgMount(evt, body);
    evt->super.sig = SM_LINK_TRAN_MSG_SIG;
}

int main(void) {
    ProtocolMsg cmd1;
    size_t i;

    SST_init();
    SM_Linker_ctor(&linker, deferred, 8U);
    SM_LinkPendingTable_ctor(&linker.pendingTbl, pending, 4U);
    SM_LinkDeferTable_ctor(&linker.deferTbl, deferQs, 1U);
    if (!SM_Linker_mountDeferQ(&linker, commandDeferred, 2U,
                               Protocol_isCommandMsg)) {
        return EXIT_FAILURE;
    }
    SST_Task_start(&linker.super, 1U, inbox, 8U, NULL);

    mountTx(&cmd1Evt, cmd1Body);
    mountTx(&cmd2Evt, cmd2Body);
    mountTx(&ackPriEvt, ackPriBody);
    for (i = 0U; i < (sizeof infoEvt / sizeof infoEvt[0]); ++i) {
        mountTx(&infoEvt[i], infoBody);
    }
    retryTick.sig = SM_LINK_RETRY_TIMEOUT_SIG;

    /* The injected RX frame acknowledges cmd1's transfer key. */
    if (!Protocol_unpack(cmd1Body, sizeof cmd1Body, &cmd1) ||
        !Protocol_buildAck(rxAckBody, sizeof rxAckBody, &cmd1)) {
        return EXIT_FAILURE;
    }
    SM_Linker_msgMount(&rxAckEvt, rxAckBody);
    rxAckEvt.super.sig = SM_LINK_RECV_FRAME_SIG;

    /* Busy window: two fresh FIFO entries, then an ACK that must jump
     * ahead of both at the pop end. */
    SST_Task_post(&linker.super, &cmd1Evt.super);
    SST_Task_post(&linker.super, &infoEvt[0].super);
    SST_Task_post(&linker.super, &infoEvt[1].super);
    SST_Task_post(&linker.super, &ackPriEvt.super);
    CHECK(waitFor((size_t volatile *)&linker.genericDeferMsgQueue.nUsed,
                  3U));
    completeSend();
    CHECK(waitFor(&sentCnt, 2U));
    CHECK(sentLog[0] == &cmd1Evt);
    CHECK(sentLog[1] == &ackPriEvt);
    completeSend();
    CHECK(waitFor(&sentCnt, 3U));
    CHECK(sentLog[2] == &infoEvt[0]);
    completeSend();
    CHECK(waitFor(&sentCnt, 4U));
    CHECK(sentLog[3] == &infoEvt[1]);
    completeSend(); /* info1 done; generic empty, linker idle. */

    /* cmd1 still pends, so cmd2 takes the endpoint defer path and gets
     * stamped. It re-enters generic through recall while info3 waits. */
    SST_Task_post(&linker.super, &cmd2Evt.super);
    CHECK(waitFor((size_t volatile *)&deferQs[0].queue.nUsed, 1U));
    SST_Task_post(&linker.super, &infoEvt[2].super);
    CHECK(waitFor(&sentCnt, 5U));
    SST_Task_post(&linker.super, &infoEvt[3].super);
    CHECK(waitFor((size_t volatile *)&linker.genericDeferMsgQueue.nUsed,
                  1U));
    SST_Task_post(&linker.super, &rxAckEvt.super);
    CHECK(waitFor((size_t volatile *)&linker.genericDeferMsgQueue.nUsed,
                  2U));
    completeSend(); /* info2 done; recall pops the stamped cmd2 first. */
    CHECK(waitFor(&sentCnt, 6U));
    CHECK(sentLog[4] == &infoEvt[2]);
    CHECK(sentLog[5] == &cmd2Evt);
    completeSend(); /* cmd2 done; pending again, retry armed. */
    CHECK(waitFor(&sentCnt, 7U));
    CHECK(sentLog[6] == &infoEvt[3]);
    completeSend(); /* info3 done; linker idle, cmd2 pending. */

    /* Retry: two ticks age cmd2 out of pending; its repost must take
     * the pop end ahead of the fresh info5 already FIFO'd there. */
    SST_Task_post(&linker.super, &infoEvt[4].super);
    CHECK(waitFor(&sentCnt, 8U));
    SST_Task_post(&linker.super, &infoEvt[5].super);
    CHECK(waitFor((size_t volatile *)&linker.genericDeferMsgQueue.nUsed,
                  1U));
    SST_Task_post(&linker.super, &retryTick);
    SST_Task_post(&linker.super, &retryTick);
    CHECK(waitFor((size_t volatile *)&linker.genericDeferMsgQueue.nUsed,
                  2U));
    completeSend(); /* info4 done; recall pops the retry first. */
    CHECK(waitFor(&sentCnt, 9U));
    CHECK(sentLog[7] == &infoEvt[4]);
    CHECK(sentLog[8] == &cmd2Evt);
    completeSend(); /* Retry done; pending again. */
    CHECK(waitFor(&sentCnt, 10U));
    CHECK(sentLog[9] == &infoEvt[5]);
    completeSend();

    CHECK(linker.genericDeferMsgQueue.nUsed == 0U);
    CHECK(deferQs[0].queue.nUsed == 0U);
    puts("Ordering: ACK, defer-history and retry took the pop end; "
         "fresh traffic stayed FIFO");
    return EXIT_SUCCESS;
}
