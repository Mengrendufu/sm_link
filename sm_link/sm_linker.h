//============================================================================
// Copyright (C) 2026 Sunny Matato
//
// This program is free software. It comes without any warranty, to
// the extent permitted by applicable law. You can redistribute it
// and/or modify it under the terms of the Do What The Fuck You Want
// To Public License, Version 2, as published by Sam Hocevar.
// See http://www.wtfpl.net/ for more details.
//============================================================================
#ifndef SM_LINKER_H_
#define SM_LINKER_H_

//============================================================================
#include <stdbool.h>
#include <stdint.h>
#include "sm_hsm.h"
#include "sm_link_evt.h"
#include "sm_link_msg.h"
#include "sm_link_pending.h"
#include "sm_link_defer.h"

//============================================================================
typedef struct SM_Linker SM_Linker;

// IFrameProcess::IMount =====================================================
typedef void (*SM_Link_RecvFrameProcess)(SM_Linker *me,
                                         SM_Link_Evt const *frame);

typedef void (*SM_LinkSink_TranDoneNotify)(SM_Linker *me,
                                           SM_Link_Evt const *evt,
                                           SM_LinkDoneEvt *done);

typedef void (*SM_Link_TrigMsgSending)(
    SM_Linker *me, SM_Link_Evt const *evt,
    uint8_t seq, SM_LinkSink_TranDoneNotify done);

//============================================================================
struct SM_Linker {
    SM_Hsm hsm;

    uint8_t seqIter;
    SM_LinkEQueue genericDeferMsgQueue;
    SM_LinkPendingTable pendingTbl;
    SM_LinkDeferTable deferTbl;

    IMsgIdentify_Sink_MatchInst instMatch;
    IMsgIO_Sink_MakeAck makeAck;

    SM_Link_RecvFrameProcess recvProcess;
    SM_Link_TrigMsgSending trigSending;
};

// IOrchestrator::IPub =======================================================
void SM_Linker_ctor(SM_Linker *me,
                    SM_LinkEvtBase const **deferSto, size_t deferSize);

void SM_Linker_init(SM_Linker *me, void const * const evt);

bool SM_Linker_mountDeferQ(SM_Linker *me,
                           SM_LinkEvtBase const **sto, size_t capacity,
                           SM_Link_IsDeferType isDeferType);

// IContract::IPort ==========================================================
void SM_Linker_deferFail(SM_Linker *me, SM_Link_Evt const *evt,
                        SM_LinkEQueue const *queue);

void SM_Linker_enterFail(SM_Linker *me, SM_Link_Evt const *evt);

// ISelfPost::IPort ==========================================================
// Queue for the owning AO; neither port may dispatch the HSM inline.
void SM_Linker_selfPost(SM_Linker *me, void const *evt);

// Move one deferred event to the front of the owner inbox; empty is a no-op.
void SM_Linker_selfRecall(SM_Linker *me, void *eQueue);

#endif // SM_LINKER_H_
