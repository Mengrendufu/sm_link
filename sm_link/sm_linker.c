// SPDX-License-Identifier: WTFPL
#include <stddef.h>
#include "sm_port.h"
#include "sm_linker.h"
#include "sm_link_msg.h"
#include "sm_assert.h"

//============================================================================
SM_DEFINE_MODULE("sm_linker")

// HSM =======================================================================
// TOP-initial
static SM_StatePtr SM_Linker_TOP_initial(void * const me);

// SM_Linker_active
static SM_StatePtr SM_Linker_active_init_(void * const me);
static SM_RetState SM_Linker_active_(void * const hsm, void const * const evt);
static SM_HsmState SM_Linker_active = {
    SM_HSM_TOP,                              // super
    &SM_Linker_active_init_,                 // init_
    (SM_ActionHandler)NULL,                  // entry_
    (SM_ActionHandler)NULL,                  // exit_
    &SM_Linker_active_                       // handler_
};

// SM_Linker_transIdle
static SM_RetState SM_Linker_transIdle_(void * const hsm, void const * const evt);
static SM_HsmState SM_Linker_transIdle = {
    (SM_StatePtr)&SM_Linker_active,          // super
    (SM_InitHandler)NULL,                    // init_
    (SM_ActionHandler)NULL,                  // entry_
    (SM_ActionHandler)NULL,                  // exit_
    &SM_Linker_transIdle_                   // handler_
};

// SM_Linker_transBusy
static SM_RetState SM_Linker_transBusy_(void * const hsm, void const * const evt);
static SM_HsmState SM_Linker_transBusy = {
    (SM_StatePtr)&SM_Linker_active,          // super
    (SM_InitHandler)NULL,                    // init_
    (SM_ActionHandler)NULL,                  // entry_
    (SM_ActionHandler)NULL,                  // exit_
    &SM_Linker_transBusy_                   // handler_
};

// helpers ===================================================================
// IPriv: defer an event into a caller-selected queue; false on full.
static bool SM_Linker_deferMsg_(SM_LinkEQueue *queue,
                                SM_Link_Evt const *evt)
{
    return SM_LINK_QUEUE_ENTER_FIFO(queue, &evt->super);
}

// IPriv: defer an event at the pop end of a caller-selected queue;
// the next recall returns it first. false on full.
static bool SM_Linker_deferFront_(SM_LinkEQueue *queue,
                                  SM_Link_Evt const *evt)
{
    return SM_LINK_QUEUE_ENTER_LIFO(queue, &evt->super);
}

static SM_LinkDeferQ *SM_Linker_findDeferQ_(SM_Linker *me,
                                            SM_Link_Evt const *evt)
{
    // DEFERRABLE and PENDABLE are orthogonal. A non-pendable event cannot
    // hold a front across a busy window (its front clears at its own
    // TRAN_DONE), so it only ever waits behind a pendable one and leaves the
    // queue as a plain, non-pendable event.
    return SM_LinkMsg_isDeferrable(evt) ?
           SM_LinkDeferTable_find(&me->deferTbl, evt) :
           NULL;
}

// IPriv: repost a detached due-retry entry to the linker inbox; the
// inbox takes over the detached table reference.
static void SM_Linker_retryMsg_(SM_Link_Evt const *retry)
{
    SM_Linker_selfPost(retry->ctx.linker, &retry->super);
    SM_LINK_EVT_RELEASE(&retry->super);
}

static bool SM_Linker_finishMsg_(SM_Linker *me, SM_Link_Evt const *ended) {
    SM_LinkDeferQ *dq = SM_Linker_findDeferQ_(me, ended);
    bool recalled = false;
    if (dq != NULL && dq->front == ended) {
        SM_LinkEvtBase const *next = SM_LINK_QUEUE_PEEK(&dq->queue);
        // Reserve the successor
        // before recall moves its reference to the inbox.
        dq->front = next != NULL ?
                    SM_LINK_EVT_DOWNCAST(SM_Link_Evt, next) :
                    NULL;
        if (dq->front != NULL) {
            SM_Linker_selfRecall(me, &dq->queue);
            recalled = true;
        }
    }
    SM_Link_MsgIO_pldGc(ended);
    return recalled;
}

// ACK and retry exhaustion consume the reference detached from pending.
static void SM_Linker_dropEndedMsg_(SM_Link_Evt const *ended) {
    SM_Linker *me = ended->ctx.linker;
    SM_REQUIRE(me != NULL);
    SM_Linker_finishMsg_(me, ended);
    SM_LINK_EVT_RELEASE(&ended->super);
}

static void SM_Linker_txComplete_(SM_Linker *me,
                                  SM_Link_Evt const *evt,
                                  SM_LinkDoneEvt *done)
{
    SM_REQUIRE(me != NULL && evt != NULL && done != NULL);
    // The DONE carrier returns the event to AO dispatch, which enters it
    // in the pending table and releases the send reference it carries.
    SM_LINK_EVT_SET_SIG(&done->super, SM_LINK_TRAN_DONE_SIG);
    done->ctxLinker = me;
    done->ctx = evt;
    SM_Linker_selfPost(me, &done->super);
}

static void SM_Linker_sendAck_(SM_Linker *me, SM_Link_Evt const *frame) {
    SM_Link_Evt const *ack;
    ack = me->makeAck(frame);
    if (ack == NULL) {
        return;
    }
    SM_REQUIRE(SM_LINK_EVT_SIG(&ack->super) == SM_LINK_TRAN_MSG_SIG &&
               ack->msg.raw != NULL);
    SM_REQUIRE(ack->ctx.linker == me && SM_LinkMsg_isAck(ack));
    SM_REQUIRE(!SM_LinkMsg_isPendable(ack));
    // ACK bytes enter ordinary frame scheduling, never an active frame.
    // The post transfers the factory's event reference to the inbox;
    // the msg segment is reclaimed when the sent ACK completes at
    // TRAN_DONE.
    SM_Linker_selfPost(me, &ack->super);
}

static void SM_Linker_sendReady_(SM_Linker *me, SM_Link_Evt const *evt) {
    uint8_t const seq = me->seqIter++;

    // A pendable event outlives this send: it waits for an ACK and may be
    // resent. Only a pooled event survives that window, because the pool
    // does not hand out a block that is still referenced. A static event
    // would be reused by the application before the transfer ends.
    SM_REQUIRE(!SM_LinkMsg_isPendable(evt) ||
               SM_LINK_EVT_IS_POOLED(&evt->super));

    me->trigSending(me, evt, seq, SM_Linker_txComplete_);
}

// Orchestrator ==============================================================
void SM_Linker_ctor(SM_Linker *me,
                    SM_LinkEvtBase const **deferSto, size_t deferSize)
{
    SM_REQUIRE(me != NULL);
    // Busy defer is unconditional: a zero-capacity generic queue fails
    // every busy-window TRAN_MSG.
    SM_REQUIRE(deferSto != NULL && deferSize > 0U);
    SM_LINK_QUEUE_INIT(&me->genericDeferMsgQueue, deferSto, deferSize);
    me->seqIter = 0U;
    me->instMatch = NULL;
    me->makeAck = NULL;
    me->recvProcess = NULL;
    me->trigSending = NULL;
}

bool SM_Linker_mountDeferQ(SM_Linker *me,
                           SM_LinkEvtBase const **sto, size_t capacity,
                           SM_Link_IsDeferType isDeferType)
{
    SM_REQUIRE(me != NULL);
    return SM_LinkDeferTable_mount(&me->deferTbl, sto, capacity, isDeferType);
}

void SM_Linker_init(SM_Linker *me, void const * const evt) {
    (void)evt;
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(me->instMatch != NULL && me->makeAck != NULL);
    SM_REQUIRE(me->recvProcess != NULL && me->trigSending != NULL);
    SM_Hsm_init_(&me->hsm, SM_Linker_TOP_initial);
}

// HSM implementation ========================================================
// TOP-initial
static SM_StatePtr SM_Linker_TOP_initial(void * const me) {
    (void)me;
    return _SM_INIT(&SM_Linker_active);
}

// active
static SM_StatePtr SM_Linker_active_init_(void * const me) {
    (void)me;
    return _SM_INIT(&SM_Linker_transIdle);
}
static SM_RetState SM_Linker_active_(void * const hsm, void const * const evt) {
    SM_Hsm * const me = hsm;
    SM_LinkEvtBase const * const e = evt;
    switch (SM_LINK_EVT_SIG(e)) {
        case SM_LINK_RECV_FRAME_SIG: {
            SM_Linker *ao = container_of(me, SM_Linker, hsm);
            SM_Link_Evt const *frame = SM_LINK_EVT_DOWNCAST(SM_Link_Evt, e);
            SM_REQUIRE(frame->ctx.linker == ao && frame->msg.raw != NULL);
            if (SM_LinkMsg_isAck(frame)) {
                SM_Link_Evt const *ended =
                    SM_LinkPendingTable_match(&ao->pendingTbl, frame,
                                              ao->instMatch);
                if (ended != NULL) {
                    SM_Linker_dropEndedMsg_(ended);
                }
            } else {
                ao->recvProcess(ao, frame);
                if (SM_LinkMsg_isPendable(frame)) {
                    SM_Linker_sendAck_(ao, frame);
                }
            }
            return _SM_HANDLED();
        }
        case SM_LINK_RETRY_TIMEOUT_SIG: {
            SM_Linker *ao = container_of(me, SM_Linker, hsm);
            SM_LinkPendingTable_retryTraverse(&ao->pendingTbl,
                                              SM_Linker_retryMsg_,
                                              SM_Linker_dropEndedMsg_);
            return _SM_HANDLED();
        }
        case SM_LINK_TRAN_DONE_SIG: {
            // Only transBusy owns a completion. Reaching active with one
            // means the owner reported a send that was never started, or
            // reported the same send twice.
            SM_ERROR("TRAN_DONE without a transfer in flight");
            return _SM_HANDLED();
        }
        default: {
            return _SM_SUPER();
        }
    }
}

// idle
static SM_RetState SM_Linker_transIdle_(void * const hsm, void const * const evt) {
    SM_Hsm * const me = hsm;
    SM_LinkEvtBase const * const e = evt;
    switch (SM_LINK_EVT_SIG(e)) {
        case SM_LINK_TRAN_MSG_SIG: {
            SM_Linker *ao = container_of(me, SM_Linker, hsm);
            SM_Link_Evt const *tx = SM_LINK_EVT_DOWNCAST(SM_Link_Evt, e);
            SM_LinkDeferQ *dq;
            SM_REQUIRE(tx->ctx.linker == ao && tx->msg.raw != NULL);

            // does this message have to keep its order?
            if (SM_LinkMsg_isDeferrable(tx)) {
                dq = SM_LinkDeferTable_find(&ao->deferTbl, tx);
                SM_REQUIRE(dq != NULL);

                // is it blocked by an earlier one on that queue?
                if (dq->front != NULL && dq->front != tx) {
                    if (SM_Linker_deferMsg_(&dq->queue, tx)) {
                        SM_LinkMsg_setDeferred((SM_Link_Evt *)tx, true);
                    } else {
                        SM_Linker_deferFail(ao, tx, &dq->queue);
                        SM_Link_MsgIO_pldGc(tx);
                    }
                    SM_Linker_selfRecall(ao, &ao->genericDeferMsgQueue);
                    return _SM_HANDLED();
                } else {
                    dq->front = tx; // ready to block later one
                    SM_LINK_EVT_RETAIN(e);
                    SM_Linker_sendReady_(ao, tx);
                    return _SM_TRAN(&SM_Linker_transBusy);
                }
            } else {
                SM_LINK_EVT_RETAIN(e);
                SM_Linker_sendReady_(ao, tx);
                return _SM_TRAN(&SM_Linker_transBusy);
            }
        }
        default: {
            return _SM_SUPER();
        }
    }
}

// busy
static SM_RetState SM_Linker_transBusy_(void * const hsm, void const * const evt) {
    SM_Hsm * const me = hsm;
    SM_LinkEvtBase const * const e = evt;
    SM_Linker *ao = container_of(me, SM_Linker, hsm);
    switch (SM_LINK_EVT_SIG(e)) {
        case SM_LINK_TRAN_DONE_SIG: {
            SM_LinkDoneEvt const *done = SM_LINK_EVT_DOWNCAST(SM_LinkDoneEvt,
                                                              e);
            SM_Link_Evt const *tx = done->ctx;
            bool recalled = false;
            SM_REQUIRE(done->ctxLinker == ao &&
                       tx != NULL &&
                       tx->ctx.linker == ao);
            if (SM_LinkMsg_isPendable(tx)) {
                if (SM_LinkPendingTable_enter(&ao->pendingTbl, tx)) {
                    SM_LinkMsg_armRetry(tx);
                } else {
                    SM_Linker_enterFail(ao, tx);
                    recalled = SM_Linker_finishMsg_(ao, tx);
                }
            } else {
                recalled = SM_Linker_finishMsg_(ao, tx);
            }
            SM_LINK_EVT_RELEASE(&tx->super);
            if (!recalled) {
                SM_Linker_selfRecall(ao, &ao->genericDeferMsgQueue);
            }
            return _SM_TRAN(&SM_Linker_transIdle);
        }
        case SM_LINK_TRAN_MSG_SIG: {
            SM_Link_Evt const *tx = SM_LINK_EVT_DOWNCAST(SM_Link_Evt, e);
            bool deferred;
            SM_REQUIRE(tx->ctx.linker == ao && tx->msg.raw != NULL);
            // Retries, sequential-defer history and ACKs keep their
            // seniority at the generic queue's pop end; anything else
            // queues FIFO.
            if (
                SM_LinkMsg_isInRetry(tx) || SM_LinkMsg_isDeferred(tx) ||
                SM_LinkMsg_isAck(tx)
            ) {
                deferred = SM_Linker_deferFront_(&ao->genericDeferMsgQueue,
                                                 tx);
            } else {
                deferred = SM_Linker_deferMsg_(&ao->genericDeferMsgQueue,
                                               tx);
            }
            SM_ASSERT(deferred);
            if (!deferred) {
                SM_Linker_finishMsg_(ao, tx);
            }
            return _SM_HANDLED();
        }
        default: {
            return _SM_SUPER();
        }
    }
}
