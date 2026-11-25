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

//============================================================================
#include <stdbool.h>
#include "sm_link_evt.h"

// IMsgIdentify ==============================================================

// ::IPub ....................................................................
enum {
    SM_LINK_MSG_ACK_BIT = 0x01U,
    SM_LINK_MSG_PENDABLE_BIT = 0x02U,
    SM_LINK_MSG_DEFERRABLE_BIT = 0x04U,
    SM_LINK_MSG_DEFERRED_BIT = 0x08U,
    SM_LINK_MSG_IN_RETRY_BIT = 0x10U,
};

static inline void SM_LinkMsg_setAck(SM_Link_Evt *evt, bool enabled) {
    if (enabled) {
        evt->msg.characteristics |= SM_LINK_MSG_ACK_BIT;
    } else {
        evt->msg.characteristics &= (uint8_t)~SM_LINK_MSG_ACK_BIT;
    }
}
static inline bool SM_LinkMsg_isAck(SM_Link_Evt const *evt) {
    return (evt->msg.characteristics & SM_LINK_MSG_ACK_BIT) != 0U;
}

static inline void SM_LinkMsg_setPendable(SM_Link_Evt *evt, bool enabled) {
    if (enabled) {
        evt->msg.characteristics |= SM_LINK_MSG_PENDABLE_BIT;
    } else {
        evt->msg.characteristics &= (uint8_t)~SM_LINK_MSG_PENDABLE_BIT;
    }
}
static inline bool SM_LinkMsg_isPendable(SM_Link_Evt const *evt) {
    return (evt->msg.characteristics & SM_LINK_MSG_PENDABLE_BIT) != 0U;
}

static inline void SM_LinkMsg_setDeferrable(SM_Link_Evt *evt, bool enabled) {
    if (enabled) {
        evt->msg.characteristics |= SM_LINK_MSG_DEFERRABLE_BIT;
    } else {
        evt->msg.characteristics &= (uint8_t)~SM_LINK_MSG_DEFERRABLE_BIT;
    }
}
static inline bool SM_LinkMsg_isDeferrable(SM_Link_Evt const *evt) {
    return (evt->msg.characteristics & SM_LINK_MSG_DEFERRABLE_BIT) != 0U;
}

static inline void SM_LinkMsg_setDeferred(SM_Link_Evt *evt, bool enabled) {
    if (enabled) {
        evt->msg.characteristics |= SM_LINK_MSG_DEFERRED_BIT;
    } else {
        evt->msg.characteristics &= (uint8_t)~SM_LINK_MSG_DEFERRED_BIT;
    }
}
static inline bool SM_LinkMsg_isDeferred(SM_Link_Evt const *evt) {
    return (evt->msg.characteristics & SM_LINK_MSG_DEFERRED_BIT) != 0U;
}

static inline void SM_LinkMsg_setInRetry(SM_Link_Evt *evt, bool enabled) {
    if (enabled) {
        evt->msg.characteristics |= SM_LINK_MSG_IN_RETRY_BIT;
    } else {
        evt->msg.characteristics &= (uint8_t)~SM_LINK_MSG_IN_RETRY_BIT;
    }
}
static inline bool SM_LinkMsg_isInRetry(SM_Link_Evt const *evt) {
    return (evt->msg.characteristics & SM_LINK_MSG_IN_RETRY_BIT) != 0U;
}

// ::ISink ...................................................................
typedef bool (*IMsgIdentify_Sink_MatchInst)(SM_Link_Evt const *ack,
                                            SM_Link_Evt const *pending);

// IMsgIO ====================================================================

// ::IPub ....................................................................
static inline void SM_LinkMsg_armRetry(SM_Link_Evt const *evt) {
    ((SM_Link_Evt *)evt)->msg.retryCtr = SM_LINK_DEFAULT_RETRY_CTR;
}

// ::ISink ...................................................................
// create co-responding ack of specific msg
typedef SM_Link_Evt const * (*IMsgIO_Sink_MakeAck)(SM_Link_Evt const *msg);

// IPort .....................................................................
// gc msg's pld
void SM_Link_MsgIO_pldGc(SM_Link_Evt const *evt);

// IMsgIO ====================================================================

#endif // SM_LINK_MSG_H_
