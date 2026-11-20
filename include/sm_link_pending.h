/* SPDX-License-Identifier: WTFPL */
#ifndef SM_LINK_PENDING_H_
#define SM_LINK_PENDING_H_

#include <stddef.h>
#include "sm_link_evt.h"

typedef struct SM_Linker SM_Linker;

typedef struct {
    SM_Link_Evt const **sto;
    size_t size;
} SM_LinkPendingTable;

/* ISink: consumes one table entry detached by retryTraverse, invoked
 * after detaching with the caller's linker context. */
typedef void (*SM_LinkPendingSink)(SM_Linker *linker,
                                   SM_Link_Evt const *evt);

void SM_LinkPendingTable_ctor(SM_LinkPendingTable *me,
                              SM_Link_Evt const **sto, size_t size);
/* Retain on successful insertion. Duplicate pointer/full returns false.
 * Caller ensures each live protocol transfer key is unique.
 * All table operations execute in the owning AO's dispatch context. */
bool SM_LinkPendingTable_enter(SM_LinkPendingTable *me,
                               SM_Link_Evt const *evt);

/* Traverse once on a retry opportunity. Decrement counters and detach
 * each countdown-expired entry: retries-left entries report to the retry
 * sink, exhausted entries to the ended sink, each invoked after
 * detaching with the caller's linker context. */
void SM_LinkPendingTable_retryTraverse(SM_LinkPendingTable *me,
                                       SM_Linker *linker,
                                       SM_LinkPendingSink retrySink,
                                       SM_LinkPendingSink endedSink);

/* IPort_Search: the selected protocol supplies both operations.
 * match only compares events. matchAckMsg detaches and transfers the
 * first matching retained reference. */
bool SM_LinkPendingTable_match(SM_Link_Evt const *pending,
                               SM_Link_Evt const *key);
SM_Link_Evt const *SM_LinkPendingTable_matchAckMsg(
    SM_LinkPendingTable *me, SM_Link_Evt const *ack);

#endif
