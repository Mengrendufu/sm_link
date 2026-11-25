// SPDX-License-Identifier: WTFPL
#ifndef SST_PORT_H_
#define SST_PORT_H_

// Requires _POSIX_C_SOURCE >= 200809L for sem_t and the recursive
// mutex attribute used by the bundled implementation.

#include <stddef.h>
#include <stdint.h>
#include <semaphore.h>

// The bundled event pool lives in ports/sst_evt_pool.*; inert unless
// the consumer defines SST_EVT_POOL_NUM > 0. The application supplies
// pool storage through SST_EvtPool_init before starting AOs.
#include "sst_evt_pool.h"

typedef uint8_t SST_TaskPrio;
typedef uint32_t SST_LockKey;

#define SST_PORT_TASK_ATTR sem_t wake;
typedef struct SST_EQueue SST_EQueue;

// Use caller-owned storage and serialize operations in the owning AO.
// Drain before reinitializing. Defer appends FIFO; SST_EQueue_enterLIFO
// inserts at the pop end so the next recall returns it first. Both
// retain the event on success.
// peek borrows until the next mutation. Recall posts the event at the
// pop end to the AO inbox front, then releases the defer reference.
// Recall returns false only if the defer queue is empty. An AO inbox
// overflow violates the post contract.

// Port extensions after the task operations:
// newRef returns the same event, retaining it if pooled.
// gc drops a pooled reference or recycles the event; static events are unaffected.
#define SST_PORT_TASK_OPER \
    struct SST_EQueue { \
        SST_Evt const **sto; \
        size_t end; \
        size_t head; \
        size_t tail; \
        size_t nUsed; \
    }; \
    void SST_Task_setPrio(SST_Task *me, SST_TaskPrio prio); \
    void SST_Task_pend(SST_Task *me); \
    SST_Evt const *SST_newRef(SST_Evt const *evt); \
    void SST_gc(SST_Evt const *evt); \
    bool SST_Task_defer(SST_Task const *me, SST_EQueue *queue, SST_Evt const *evt); \
    bool SST_Task_recall(SST_Task *me, SST_EQueue *queue); \
    void SST_EQueue_init(SST_EQueue *me, SST_Evt const **sto, size_t size); \
    SST_Evt const *SST_EQueue_peek(SST_EQueue const *me); \
    bool SST_EQueue_enterFIFO(SST_EQueue *me, SST_Evt const *evt); \
    bool SST_EQueue_enterLIFO(SST_EQueue *me, SST_Evt const *evt);

void SST_Port_enterCritical(void);
void SST_Port_leaveCritical(void);
void SST_onIdle(void);

#define SST_PORT_CRIT_STAT
#define SST_PORT_CRIT_ENTRY() SST_Port_enterCritical()
#define SST_PORT_CRIT_EXIT() SST_Port_leaveCritical()
#define SST_PORT_TASK_PEND() SST_Task_pend(me)

#endif
