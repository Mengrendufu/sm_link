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

/* ISink_MsgOps: consumes one table entry detached by retryTraverse,
 * invoked after detaching with the caller's linker context. The
 * application's concrete ops are retry repost and end-drop. */
typedef void (*SM_LinkPendingSink_MsgOps)(SM_Linker *linker,
                                          SM_Link_Evt const *evt);

/* ISink_MsgMatch: caller-supplied per-entry key comparator for the
 * generic match scan; the selected protocol implements it. */
typedef bool (*SM_LinkPendingSink_MsgMatch)(SM_Link_Evt const *entry,
                                            SM_Link_Evt const *key);

/* IPub_Orchestrator: bind the caller-owned slot array; size counts slots. */
void SM_LinkPendingTable_ctor(SM_LinkPendingTable *me,
                              SM_Link_Evt const **sto, size_t size);
/* IPub_Orchestrator: retain on successful insertion. Duplicate pointer/full returns false.
 * Caller ensures each live protocol transfer key is unique.
 * All table operations execute in the owning AO's dispatch context. */
bool SM_LinkPendingTable_enter(SM_LinkPendingTable *me,
                               SM_Link_Evt const *evt);

/* IPub_Orchestrator: traverse once on a retry opportunity. Decrement counters and detach
 * each countdown-expired entry: retries-left entries report to the retry
 * sink, exhausted entries to the ended sink, each invoked after
 * detaching with the caller's linker context. */
void SM_LinkPendingTable_retryTraverse(SM_LinkPendingTable *me,
                                       SM_Linker *linker,
                                       SM_LinkPendingSink_MsgOps retrySink,
                                       SM_LinkPendingSink_MsgOps endedSink);

/* IPub_Orchestrator: detach the first entry the caller-supplied comparator accepts
 * and return its retained reference; NULL when no entry matches. */
SM_Link_Evt const *SM_LinkPendingTable_match(
    SM_LinkPendingTable *me, SM_Link_Evt const *key,
    SM_LinkPendingSink_MsgMatch match);

#endif
