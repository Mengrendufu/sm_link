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

/* IPort_MsgIO: should this event be tracked in PendingTable? */
bool SM_LinkMsg_isPendable(SM_Link_Evt const *evt);

/* IPort_MsgIO: is this received frame an acknowledgement? */
bool SM_LinkMsg_isAckMsg(SM_Link_Evt const *evt);

/* IPub: was this event picked for retransmission? A link-core
 * predicate over evt's own retryLeft bookkeeping, not a protocol
 * port. True once retryTraverse has selected the event for retry at
 * least once; stays true until the transfer ends. msgMount sets the
 * DEFAULT_RETRY_LIFE start value this compares against. */
static inline bool SM_LinkMsg_isInRetry(SM_Link_Evt const *evt) {
    return evt->retryLeft < SM_LINK_DEFAULT_RETRY_LIFE;
}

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
