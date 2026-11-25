//============================================================================
// Copyright (C) 2026 Sunny Matato
//
// This program is free software. It comes without any warranty, to
// the extent permitted by applicable law. You can redistribute it
// and/or modify it under the terms of the Do What The Fuck You Want
// To Public License, Version 2, as published by Sam Hocevar.
// See http://www.wtfpl.net/ for more details.
//============================================================================
#include <stddef.h>
#include "sm_port.h"
#include "sm_linker.h"
#include "sm_link_msg.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("sm_linker")

static void SM_Linker_init_(SST_Task *task, SST_Evt const *e);
static void SM_Linker_dispatch_(SST_Task *task, SST_Evt const *e);
static void SM_Linker_sendReady_(SM_Linker *me, SM_Link_Evt const *evt);

/* TOP-initial */
static SM_StatePtr SM_Linker_TOP_initial(SM_Hsm * const me);

/* SM_Linker_active */
static SM_StatePtr SM_Linker_active_init_(SM_Hsm * const me);
static SM_RetState SM_Linker_active_(SM_Hsm * const me,
                                     SST_Evt const * const e);
static SM_HsmState SM_Linker_active = {
    SM_HSM_TOP,                              /* super */
    (SM_InitHandler)&SM_Linker_active_init_, /* init_ */
    (SM_ActionHandler)NULL,                  /* entry_ */
    (SM_ActionHandler)NULL,                  /* exit_ */
    (SM_StateHandler)&SM_Linker_active_      /* handler_ */
};

/* SM_Linker_transIdle */
static SM_RetState SM_Linker_transIdle_(SM_Hsm * const me,
                                        SST_Evt const * const e);
static SM_HsmState SM_Linker_transIdle = {
    (SM_StatePtr)&SM_Linker_active,          /* super */
    (SM_InitHandler)NULL,                    /* init_ */
    (SM_ActionHandler)NULL,                  /* entry_ */
    (SM_ActionHandler)NULL,                  /* exit_ */
    (SM_StateHandler)&SM_Linker_transIdle_   /* handler_ */
};

/* SM_Linker_transBusy */
static SM_RetState SM_Linker_transBusy_(SM_Hsm * const me,
                                        SST_Evt const * const e);
static SM_HsmState SM_Linker_transBusy = {
    (SM_StatePtr)&SM_Linker_active,          /* super */
    (SM_InitHandler)NULL,                    /* init_ */
    (SM_ActionHandler)NULL,                  /* entry_ */
    (SM_ActionHandler)NULL,                  /* exit_ */
    (SM_StateHandler)&SM_Linker_transBusy_   /* handler_ */
};

static SM_StatePtr SM_Linker_TOP_initial(SM_Hsm * const me) {
    (void)me;
    return _SM_INIT(&SM_Linker_active);
}

static SM_StatePtr SM_Linker_active_init_(SM_Hsm * const me) {
    (void)me;
    return _SM_INIT(&SM_Linker_transIdle);
}

/* IPriv: defer an event into a caller-selected queue; false on full. */
static bool SM_Linker_deferMsg_(SM_Linker *me, SST_EQueue *queue,
                                SM_Link_Evt const *evt)
{
    SM_REQUIRE(me != NULL && queue != NULL && evt != NULL);
    return SST_Task_defer(&me->super, queue, &evt->super);
}

/* IPriv: defer an event at the pop end of a caller-selected queue;
 * the next recall returns it first. false on full. */
static bool SM_Linker_deferFront_(SM_Linker *me,
                                  SST_EQueue *queue, SM_Link_Evt const *evt)
{
    SM_REQUIRE(me != NULL && queue != NULL && evt != NULL);
    return SST_EQueue_enterLIFO(queue, &evt->super);
}

/* IPriv: recall one deferred event from a caller-selected queue;
 * false on empty. */
static bool SM_Linker_recallMsg_(SM_Linker *me, SST_EQueue *queue) {
    SM_REQUIRE(me != NULL && queue != NULL);
    return SST_Task_recall(&me->super, queue);
}

/* IPriv: is a transfer claimed by this endpoint still pending? Endpoint
 * identity answers "same type": the pending entry must route to the same
 * endpoint through the same find used by defer. */
static bool SM_Linker_hasPendingType_(SM_Linker *me,
                                      SM_LinkDeferQ const *ep)
{
    size_t i;
    for (i = 0U; i < me->pendingTbl.size; ++i) {
        SM_Link_Evt const *pending = me->pendingTbl.sto[i];
        if (pending != NULL &&
            SM_LinkDeferTable_find(&me->deferTbl, pending) == ep) {
            return true;
        }
    }
    return false;
}

/* IPriv: repost a detached due-retry entry to the linker inbox; the
 * inbox takes over the detached table reference. */
static void SM_Linker_retryMsg_(SM_Linker *me,
                                SM_Link_Evt const *retry)
{
    SM_REQUIRE(me != NULL && retry != NULL);
    SST_Task_post(&me->super, &retry->super);
    SST_gc(&retry->super);
}

/* IPriv_MsgIOHelpers: end a detached entry's transfer lifecycle: recall one deferred
 * message when a mounted endpoint claims its type, reclaim the msg
 * segment (pldGc), then release the retained reference. Shared teardown
 * for the retry-exhaustion and ACK-match end paths. */
static void SM_Linker_dropEndedMsg_(SM_Linker *me,
                                    SM_Link_Evt const *ended)
{
    SM_LinkDeferQ *ep;
    SM_REQUIRE(me != NULL && ended != NULL);
    ep = SM_LinkDeferTable_find(&me->deferTbl, ended);
    if (ep != NULL) {
        (void)SM_Linker_recallMsg_(me, &ep->queue);
    }
    SM_LinkMsg_pldGc(ended);
    SST_gc(&ended->super);
}

static void SM_Linker_txComplete_(SM_Linker *me,
                                  SM_Link_Evt const *evt,
                                  SM_LinkDoneEvt *done)
{
    SM_REQUIRE(me != NULL && evt != NULL && done != NULL);
    /* The DONE carrier returns the event to AO dispatch, which enters it
     * in the pending table and releases the send reference it carries. */
    done->super.sig = SM_LINK_TRAN_DONE_SIG;
    done->ctx = evt;
    SST_Task_post(&me->super, &done->super);
}

static void SM_Linker_sendAck_(SM_Linker *me, SM_Link_Evt const *frame) {
    SM_Link_Evt const *ack;
    ack = SM_LinkMsg_makeAck(frame);
    if (ack == NULL) {
        return;
    }
    SM_REQUIRE(ack->super.sig == SM_LINK_TRAN_MSG_SIG && ack->msg != NULL);
    SM_REQUIRE(!SM_LinkMsg_isPendable(ack));
    /* ACK bytes enter ordinary frame scheduling, never an active frame.
     * The post transfers the factory's event reference to the inbox;
     * the msg segment is reclaimed when the sent ACK completes at
     * TRAN_DONE. */
    SST_Task_post(&me->super, &ack->super);
}

static void SM_Linker_sendReady_(SM_Linker *me, SM_Link_Evt const *evt) {
    uint8_t const seq = me->seqIter++;
    SM_Linker_trigMsgSending(me, evt, seq, SM_Linker_txComplete_);
}

static SM_RetState SM_Linker_active_(SM_Hsm * const me, SST_Evt const * const e) {
    switch (e->sig) {
        case SM_LINK_RECV_FRAME_SIG: {
            SM_Linker *ao = container_of(me, SM_Linker, hsm);
            SM_Link_Evt const *frame = SST_EVT_DOWNCAST(SM_Link_Evt, e);
            if (SM_LinkMsg_isAckMsg(frame)) {
                SM_Link_Evt const *ended =
                    SM_LinkPendingTable_match(&ao->pendingTbl, frame,
                                              &SM_LinkMsg_match);
                if (ended != NULL) {
                    SM_Linker_dropEndedMsg_(ao, ended);
                }
            } else {
                SM_Linker_recvFrameProcess(ao, frame);
                if (SM_LinkMsg_isPendable(frame)) {
                    SM_Linker_sendAck_(ao, frame);
                }
            }
            return _SM_HANDLED();
        }
        case SM_LINK_RETRY_TIMEOUT_SIG: {
            SM_Linker *ao = container_of(me, SM_Linker, hsm);
            SM_LinkPendingTable_retryTraverse(&ao->pendingTbl, ao,
                                              SM_Linker_retryMsg_,
                                              SM_Linker_dropEndedMsg_);
            return _SM_HANDLED();
        }
        default: {
            return _SM_SUPER();
        }
    }
}

static SM_RetState SM_Linker_transIdle_(SM_Hsm * const me, SST_Evt const * const e) {
    switch (e->sig) {
        case SM_LINK_TRAN_MSG_SIG: {
            SM_Linker *ao = container_of(me, SM_Linker, hsm);
            SM_Link_Evt const *tx = SST_EVT_DOWNCAST(SM_Link_Evt, e);
            SM_LinkDeferQ *ep = SM_LinkDeferTable_find(&ao->deferTbl, tx);
            if (ep != NULL && SM_Linker_hasPendingType_(ao, ep)) {
                if (SM_Linker_deferMsg_(ao, &ep->queue, tx)) {
                    SM_LinkMsg_stampDeferred(tx);
                    (void)SM_Linker_recallMsg_(ao,
                                               &ao->genericDeferMsgQueue);
                } else {
                    SM_Linker_deferFail(ao, tx, &ep->queue);
                    SM_LinkMsg_pldGc(tx);
                }
                return _SM_HANDLED();
            }
            (void)SST_newRef(e);
            SM_Linker_sendReady_(ao, tx);
            return _SM_TRAN(&SM_Linker_transBusy);
        }
        default: {
            return _SM_SUPER();
        }
    }
}

static SM_RetState SM_Linker_transBusy_(SM_Hsm * const me, SST_Evt const * const e) {
    SM_Linker *ao = container_of(me, SM_Linker, hsm);
    switch (e->sig) {
        case SM_LINK_TRAN_DONE_SIG: {
            SM_Link_Evt const *tx = ((SM_LinkDoneEvt const *)e)->ctx;
            SM_REQUIRE(tx != NULL);
            if (SM_LinkMsg_isPendable(tx)) {
                if (SM_LinkPendingTable_enter(&ao->pendingTbl, tx)) {
                    SM_LinkMsg_armRetry(tx);
                } else {
                    SM_Linker_enterFail(ao, tx);
                    SM_LinkMsg_pldGc(tx);
                }
            } else {
                SM_LinkMsg_pldGc(tx);
            }
            SST_gc(&tx->super);
            (void)SM_Linker_recallMsg_(ao, &ao->genericDeferMsgQueue);
            return _SM_TRAN(&SM_Linker_transIdle);
        }
        case SM_LINK_TRAN_MSG_SIG: {
            SM_Link_Evt const *tx = SST_EVT_DOWNCAST(SM_Link_Evt, e);
            /* Retries, sequential-defer history and ACKs keep their
             * seniority at the generic queue's pop end; anything else
             * queues FIFO. */
            if (
                SM_LinkMsg_isInRetry(tx) || SM_LinkMsg_isDeferred(tx) ||
                SM_LinkMsg_isAckMsg(tx)
            ) {
                SM_ALLEGE(
                    SM_Linker_deferFront_(ao, &ao->genericDeferMsgQueue, tx)
                );
            } else {
                SM_ALLEGE(
                    SM_Linker_deferMsg_(ao, &ao->genericDeferMsgQueue, tx)
                );
            }
            return _SM_HANDLED();
        }
        default: {
            return _SM_SUPER();
        }
    }
}

void SM_Linker_msgMount(SM_Link_Evt *evt, void const *msg) {
    SM_REQUIRE(evt != NULL && msg != NULL);
    evt->msg.raw = msg;
    evt->msg.retryCtr = 0U;
    evt->msg.retryLeft = SM_LINK_DEFAULT_RETRY_LIFE;
    evt->msg.characteristics = 0U;
}

void SM_Linker_ctor(SM_Linker *me,
                    SST_Evt const **deferSto, size_t deferSize)
{
    SM_REQUIRE(me != NULL);
    /* Busy defer is unconditional: a zero-capacity generic queue fails
     * every busy-window TRAN_MSG. */
    SM_REQUIRE(deferSto != NULL && deferSize > 0U);
    SST_EQueue_init(&me->genericDeferMsgQueue, deferSto, deferSize);
    me->seqIter = 0U;
    SST_TimeEvt_ctor(&me->retryTimeEvt, SM_LINK_RETRY_TIMEOUT_SIG,
                     &me->super);
    SST_Task_ctor(&me->super, SM_Linker_init_, SM_Linker_dispatch_);
}

bool SM_Linker_mountDeferQ(SM_Linker *me,
                           SST_Evt const **sto, size_t capacity,
                           SM_LinkDeferMount_Match isType)
{
    SM_REQUIRE(me != NULL);
    return SM_LinkDeferTable_mount(&me->deferTbl, sto, capacity, isType);
}

static void SM_Linker_init_(SST_Task *task, SST_Evt const *e) {
    SM_Linker *me = (SM_Linker *)task;
    (void)e;
    /* The arm interval divides the BSP tick rate down to the fixed
     * 100 Hz retry cadence, so retryCtr counts ~10 ms windows whatever
     * BSP_TICKS_PER_SEC is. */
    SST_TimeEvt_arm(&me->retryTimeEvt,
                    BSP_TICKS_PER_SEC / 100U, BSP_TICKS_PER_SEC / 100U);
    SM_Hsm_init_(&me->hsm, (SM_InitHandler)SM_Linker_TOP_initial);
}

static void SM_Linker_dispatch_(SST_Task *task, SST_Evt const *e) {
    SM_Linker *me = (SM_Linker *)task;
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(e != NULL);
    if (e->sig == SM_LINK_TRAN_MSG_SIG || e->sig == SM_LINK_RECV_FRAME_SIG) {
        SM_REQUIRE(SST_EVT_DOWNCAST(SM_Link_Evt, e)->msg != NULL);
    }
    SM_Hsm_dispatch_(&me->hsm, e);
}
