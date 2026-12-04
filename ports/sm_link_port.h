// SPDX-License-Identifier: WTFPL
#ifndef SM_LINK_PORT_H_
#define SM_LINK_PORT_H_

// Maps the linker's port surface onto the SST kernel that owns this
// application. The linker stores callers' events, so the event base and
// the queue type are SST's.

#include "sst.h"

#define SM_LinkEvtBase SST_Evt
#define SM_LinkEQueue  SST_EQueue

#define SM_LINK_EVT_SIG(evt_)           ((evt_)->sig)
#define SM_LINK_EVT_SET_SIG(evt_, sig_) ((evt_)->sig = (sig_))

// True when the event comes from the SST event pool. Only a pooled event
// can be held across a retry cycle without the application reusing it.
#if (SST_EVT_POOL_NUM > 0U)
    #define SM_LINK_EVT_IS_POOLED(evt_) ((evt_)->poolId != 0U)
#else // (SST_EVT_POOL_NUM == 0U)
    #define SM_LINK_EVT_IS_POOLED(evt_) (false)
#endif // (SST_EVT_POOL_NUM > 0U)

// Reference bookkeeping only; payload reclamation is SM_Link_MsgIO_pldGc.
// Static events keep the old no-op contract: SST only counts pool events.
static inline void SM_LinkPort_retain(SST_Evt const * const evt) {
#if (SST_EVT_POOL_NUM > 0U)
    if (evt->poolId != 0U) {
        SST_Evt_refCtr_inc_(evt);
    }
#else
    (void)evt;
#endif
}

#define SM_LINK_EVT_RETAIN(evt_)  SM_LinkPort_retain((SST_Evt const *)(evt_))
#define SM_LINK_EVT_RELEASE(evt_) ((void)SST_Evt_gc((SST_Evt const *)(evt_)))

// SST_EQueue_init() takes a 16-bit length; every caller here asks for a
// capacity that already fits SST_EQUEUE_CTR_SIZE.
#define SM_LINK_QUEUE_INIT(queue_, storage_, size_) \
    SST_EQueue_init((queue_), (SST_Evt const **)(storage_), (uint16_t)(size_))
// SST keeps the pop-end event in frontEvt, which is what peek needs.
#define SM_LINK_QUEUE_PEEK(queue_) ((queue_)->frontEvt)
#define SM_LINK_QUEUE_ENTER_FIFO(queue_, evt_) \
    SST_EQueue_enFIFO((queue_), (SST_Evt const *)(evt_))
#define SM_LINK_QUEUE_ENTER_LIFO(queue_, evt_) \
    SST_EQueue_enLIFO((queue_), (SST_Evt const *)(evt_))

// Link carriers embed the base as their first member.
#define SM_LINK_EVT_DOWNCAST(type_, evt_) ((type_ const *)(evt_))

#endif // SM_LINK_PORT_H_
