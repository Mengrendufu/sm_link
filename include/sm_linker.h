/* SPDX-License-Identifier: WTFPL */
#ifndef SM_LINKER_H_
#define SM_LINKER_H_

#include <stdbool.h>
#include <stdint.h>
#include "sm_hsm.h"
#include "sm_link_evt.h"
#include "sm_link_pending.h"
#include "sm_link_defer.h"
#include "bsp.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SM_Linker SM_Linker;

struct SM_Linker {
    SST_Task super;
    SM_Hsm hsm;
    uint8_t seqIter;
    SST_TimeEvt retryTimeEvt;
    SST_EQueue genericDeferMsgQueue;
    SM_LinkPendingTable pendingTbl;
    SM_LinkDeferTable deferTbl;
};

/* IPub_MsgIOHelpers: attach existing protocol-defined message storage and
 * initialize retry bookkeeping before publication. Does not allocate,
 * copy, set SST metadata or post. */
void SM_Linker_msgMount(SM_Link_Evt *evt, void const *msg);

/* IPub_Orchestrator: wire the task and HSM, and bind the generic
 * busy-defer queue — the linker's one mandatory storage: every
 * busy-window defer lands there, so deferSto must be non-empty.
 * The facility members are composed with their own ctors on the
 * public fields before SST_Task_start(), in any order:
 *   SM_LinkPendingTable_ctor(&me->pendingTbl, sto, size)
 *       — may bind zero slots to disable transfer tracking;
 *   SM_LinkDeferTable_ctor(&me->deferTbl, sto, size)
 *       — may bind zero slots when no type is deferrable;
 * then SM_Linker_mountDeferQ() once per deferrable type. All bound
 * storage must outlive the linker. Start with SST_Task_start()
 * on &me->super; SST initializes the HSM to active -> transIdle.
 * Do not post before SST_Task_start() returns. TRAN_MSG and RECV_FRAME
 * must be SM_Link_Evt instances. RETRY_TIMEOUT is driven by the
 * embedded retryTimeEvt, armed at task init to fire every
 * BSP_TICKS_PER_SEC / 100 ticks — the application calls
 * SST_TimeEvt_tick() at its BSP_TICKS_PER_SEC rate, and the division
 * pins the retry service to a fixed 100 Hz.
 * TRAN_DONE is posted internally by the completion sink carrying the
 * completed TX. A busy TRAN_DONE belongs to the current
 * TX; idle TRAN_DONE and unknown signals are unhandled. */
void SM_Linker_ctor(SM_Linker *me,
                    SST_Evt const **deferSto, size_t deferSize);

/* IPub_Orchestrator: register one per-type defer endpoint into the
 * linker's defer table. Call after ctor and before SST_Task_start;
 * each call claims one bound slot and returns false once all are
 * taken. A message type with no mounted endpoint is never deferred. */
bool SM_Linker_mountDeferQ(SM_Linker *me,
                           SST_Evt const **sto, size_t capacity,
                           SM_LinkDeferMount_Match isType);

/* ISink_TranDoneNotify: backend-invoked once per send after encoding and
 * physical output complete, carrying the caller-owned SM_LinkDoneEvt. */
typedef void (*SM_LinkSink_TranDoneNotify)(SM_Linker *me,
                                           SM_Link_Evt const *evt,
                                           SM_LinkDoneEvt *done);

/* IPort_FrameProcess: application supplies one implementation per build.
 * Borrow input through return (including subsequent ACK creation). Async
 * delivery retains an independent reference; do not GC the dispatch input.
 * Pendable frames are acknowledged after this call regardless of the
 * application's disposition. */
void SM_Linker_recvFrameProcess(SM_Linker *me, SM_Link_Evt const *frame);

/* IPort_FailContract: application supplies one implementation per build.
 * A mounted defer endpoint's queue was full when the linker tried to
 * defer evt; the overflow policy is application-owned (observe, count,
 * or assert). evt and queue are borrowed for this call only: do not
 * retain, repost, or dispatch evt. After the call the linker reclaims
 * the msg segment; the event reference ends with dispatch. The generic
 * busy defer queue asserts on overflow instead: its capacity is a
 * build-time contract. */
void SM_Linker_deferFail(SM_Linker *me, SM_Link_Evt const *evt,
                        SST_EQueue const *queue);

/* IPort_FailContract: application supplies one implementation per build.
 * A completed pendable transfer found no free pending-table slot;
 * tracking capacity is exhausted and the transfer ends untracked.
 * The overflow policy is application-owned (observe, count, or assert).
 * evt is borrowed for this call only: do not retain, repost, or
 * dispatch it. After the call the linker reclaims the msg segment;
 * the event reference ends with dispatch. */
void SM_Linker_enterFail(SM_Linker *me, SM_Link_Evt const *evt);

/* IPort_FrameProcess: application supplies one implementation per build.
 * Accept one owned send reference. Encode with the supplied attempt Seq
 * without modifying the published message. The Linker supplies done as an
 * ISink; invoke done(me, evt, doneEvt) once after encoding and physical
 * output complete, supplying a caller-owned SM_LinkDoneEvt carrier (one
 * outstanding send per carrier). done consumes the send reference and
 * returns the event to the AO through done->ctx as TRAN_DONE payload;
 * do not release or reuse it afterwards. The AO performs pending entry
 * and the release in its own dispatch context. Do not redispatch the AO. */
void SM_Linker_trigMsgSending(SM_Linker *me, SM_Link_Evt const *evt,
                              uint8_t seq, SM_LinkSink_TranDoneNotify done);

#ifdef __cplusplus
}
#endif
#endif
