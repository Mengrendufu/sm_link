//============================================================================
// Copyright (C) 2026 Sunny Matato
//
// This program is free software. It comes without any warranty, to
// the extent permitted by applicable law. You can redistribute it
// and/or modify it under the terms of the Do What The Fuck You Want
// To Public License, Version 2, as published by Sam Hocevar.
// See http://www.wtfpl.net/ for more details.
//============================================================================
#ifndef SM_LINK_EVT_H_
#define SM_LINK_EVT_H_

//============================================================================
#include <stdint.h>
#include "sm_link_port.h"

// internal signals ==========================================================
enum SM_Link_Signals {
    SM_LINK_TRAN_MSG_SIG = 0,
    SM_LINK_TRAN_DONE_SIG,
    SM_LINK_RECV_FRAME_SIG,
    SM_LINK_RETRY_TIMEOUT_SIG,
    SM_LINK_MAX_SIG
};

// Default retry config ======================================================
#define SM_LINK_DEFAULT_RETRY_LIFE 2U
#define SM_LINK_DEFAULT_RETRY_CTR  2U

// internal events ===========================================================
typedef struct {
    void *linker;
    void *encoder;
} SM_Link_DispatchCtx;

typedef struct {
    uint8_t retryLeft;
    uint8_t retryCtr;
    uint8_t characteristics; // bitmask
    void const * raw;
} SM_Link_Msg;

// msg event
typedef struct {
    SM_LinkEvtBase super;
    SM_Link_DispatchCtx ctx;
    SM_Link_Msg msg;
} SM_Link_Evt;

// event when done
typedef struct {
    SM_LinkEvtBase super;
    void *ctxLinker;
    SM_Link_Evt const *ctx;
} SM_LinkDoneEvt;

#endif // SM_LINK_EVT_H_
