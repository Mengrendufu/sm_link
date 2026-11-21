//============================================================================
// Copyright (C) 2026 Sunny Matato
//
// This program is free software. It comes without any warranty, to
// the extent permitted by applicable law. You can redistribute it
// and/or modify it under the terms of the Do What The Fuck You Want
// To Public License, Version 2, as published by Sam Hocevar.
// See http://www.wtfpl.net/ for more details.
//============================================================================
#ifndef SM_LINK_MSG_H_
#define SM_LINK_MSG_H_

#include <stdbool.h>
#include "sm_link_evt.h"

/* IPort_MsgIdentify: should this event be tracked in PendingTable? */
bool SM_LinkMsg_isPendable(SM_Link_Evt const *evt);

/* IPort_MsgIdentify: is this received frame an acknowledgement? */
bool SM_LinkMsg_isAckMsg(SM_Link_Evt const *evt);

/* IPort_MsgIdentify: are these two events the same transfer identity? */
bool SM_LinkMsg_match(SM_Link_Evt const *msg1,
                      SM_Link_Evt const *msg2);

/* IPub_MsgIdentify: was this event picked for retransmission? A link-core
 * predicate over evt's own retryLeft bookkeeping, not a protocol
 * port. True once retryTraverse has selected the event for retry at
 * least once; stays true until the transfer ends. msgMount sets the
 * DEFAULT_RETRY_LIFE start value this compares against. */
static inline bool SM_LinkMsg_isInRetry(SM_Link_Evt const *evt) {
    return evt->retryLeft < SM_LINK_DEFAULT_RETRY_LIFE;
}

/* IPub_MsgIO: arm the retry countdown when a transfer enters the pending
 * table. TX bookkeeping may write through the const per SM_Link_Evt's
 * writable contract. */
static inline void SM_LinkMsg_armRetry(SM_Link_Evt const *evt) {
    ((SM_Link_Evt *)evt)->retryCtr = SM_LINK_DEFAULT_RETRY_CTR;
}

/* IPub_MsgIdentify: has this event waited in a mounted endpoint queue? The
 * sequential-defer history survives the AO inbox hop so a later
 * busy-window defer can keep the event's seniority. */
static inline bool SM_LinkMsg_isDeferred(SM_Link_Evt const *evt) {
    return evt->deferred != 0U;
}

/* IPub_MsgIO: stamp sequential-defer history when the event successfully
 * enters a mounted endpoint queue. TX bookkeeping may write through
 * the const per SM_Link_Evt's writable contract. */
static inline void SM_LinkMsg_stampDeferred(SM_Link_Evt const *evt) {
    ((SM_Link_Evt *)evt)->deferred = 1U;
}

/* IPort_MsgIO: ACK factory. Return one owned, new, non-pendable
 * TRAN_MSG event acknowledging frame, or NULL to send no
 * acknowledgement. The linker posts the event through ordinary frame
 * scheduling and releases the factory reference; the event's sig must
 * be TRAN_MSG with msg != NULL. */
SM_Link_Evt const *SM_LinkMsg_makeAck(SM_Link_Evt const *frame);

/* IPort_MsgIO: reclaim the msg segment. The event and its msg
 * are two separate segments; msg is plain storage with no reference guard
 * of its own, so call sites invoke pldGc immediately BEFORE the paired
 * SST_gc exactly at a transfer end — ACK match, retry exhaustion, or a
 * completed send that left no pending entry — never at mid-life
 * reference balancing (defer/recall, inbox drop, table-entry rollback,
 * send-reference release on successful pending entry). When msg lives
 * inside the same allocated block as the event, pldGc is a no-op and
 * the block's own reclamation covers both. */
void SM_LinkMsg_pldGc(SM_Link_Evt const *evt);

#endif
