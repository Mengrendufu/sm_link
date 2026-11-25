//============================================================================
// Copyright (C) 2026 Sunny Matato
//
// This program is free software. It comes without any warranty, to
// the extent permitted by applicable law. You can redistribute it
// and/or modify it under the terms of the Do What The Fuck You Want
// To Public License, Version 2, as published by Sam Hocevar.
// See http://www.wtfpl.net/ for more details.
//============================================================================
#ifndef SM_LINK_PORT_H_
#define SM_LINK_PORT_H_

// See include/sm_link_port_template.h for the custom port contract.
#ifdef SM_LINK_PORT_HEADER
#include SM_LINK_PORT_HEADER
#else
#include "sst.h"

#define SM_LinkEvtBase SST_Evt
#define SM_LinkEQueue SST_EQueue

#define SM_LINK_EVT_SIG(evt_) ((evt_)->sig)
#define SM_LINK_EVT_SET_SIG(evt_, sig_) ((evt_)->sig = (sig_))
#define SM_LINK_EVT_RETAIN(evt_) ((void)SST_newRef(evt_))
#define SM_LINK_EVT_RELEASE(evt_) SST_gc(evt_)

#define SM_LINK_QUEUE_INIT(queue_, storage_, size_) \
    SST_EQueue_init((queue_), (storage_), (size_))
#define SM_LINK_QUEUE_PEEK(queue_) SST_EQueue_peek(queue_)
#define SM_LINK_QUEUE_ENTER_FIFO(queue_, evt_) \
            SST_EQueue_enterFIFO((queue_), (evt_))
#define SM_LINK_QUEUE_ENTER_LIFO(queue_, evt_) \
            SST_EQueue_enterLIFO((queue_), (evt_))
#endif

// Link message and completion carriers embed the base as their first member.
#define SM_LINK_EVT_DOWNCAST(type_, evt_) ((type_ const *)(evt_))

#endif // SM_LINK_PORT_H_
