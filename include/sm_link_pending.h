//============================================================================
// Copyright (C) 2026 Sunny Matato
//
// This program is free software. It comes without any warranty, to
// the extent permitted by applicable law. You can redistribute it
// and/or modify it under the terms of the Do What The Fuck You Want
// To Public License, Version 2, as published by Sam Hocevar.
// See http://www.wtfpl.net/ for more details.
//============================================================================
#ifndef SM_LINK_PENDING_H_
#define SM_LINK_PENDING_H_

//============================================================================
#include <stddef.h>
#include "sm_link_msg.h"

//============================================================================
typedef struct {
    SM_Link_Evt const **sto;
    size_t size;
} SM_LinkPendingTable;

// ISink =====================================================================
typedef void (*SM_LinkPending_Sink_MsgOps)(SM_Link_Evt const *evt);

// IOrchestrator =============================================================
void SM_LinkPendingTable_ctor(SM_LinkPendingTable *me,
                              SM_Link_Evt const **sto, size_t size);

bool SM_LinkPendingTable_enter(SM_LinkPendingTable *me,
                               SM_Link_Evt const *evt);

void SM_LinkPendingTable_retryTraverse(SM_LinkPendingTable *me,
                                       SM_LinkPending_Sink_MsgOps retry,
                                       SM_LinkPending_Sink_MsgOps endDrop);

SM_Link_Evt const *SM_LinkPendingTable_match(
    SM_LinkPendingTable *me, SM_Link_Evt const *ack,
    IMsgIdentify_Sink_MatchInst match);

#endif // SM_LINK_PENDING_H_
