// SPDX-License-Identifier: WTFPL
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdlib.h>
#include "sst_priv.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("sst_port")

static pthread_mutex_t SST_portLock_;

void SST_init(void) {
    pthread_mutexattr_t attr;
    if (
        pthread_mutexattr_init(&attr) != 0 ||
        pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE) != 0 ||
        pthread_mutex_init(&SST_portLock_, &attr) != 0
    ) {
        abort();
    }
    pthread_mutexattr_destroy(&attr);
}

void SST_start(void) {
    // The application owns pool storage and registration.
}

void SST_Port_enterCritical(void) {
    pthread_mutex_lock(&SST_portLock_);
}

void SST_Port_leaveCritical(void) {
    pthread_mutex_unlock(&SST_portLock_);
}

static void *SST_aoThread_(void *arg) {
    SST_Task *me = arg;
    for (;;) {
        SST_Evt const *evt;
        while (sem_wait(&me->wake) != 0) {
            if (errno != EINTR) {
                abort();
            }
        }
        SST_PORT_CRIT_ENTRY();
        SM_ASSERT(me->nUsed != 0U);
        evt = me->qBuf[me->tail];
        me->tail = me->tail == 0U ? me->end : me->tail - 1U;
        --me->nUsed;
        SST_PORT_CRIT_EXIT();
        (*me->dispatch)(me, evt);
        SST_gc(evt);
    }
    return NULL;
}

void SST_Task_setPrio(SST_Task *me, SST_TaskPrio prio) {
    pthread_t thread;
    SM_REQUIRE(prio > 0U && prio <= SST_MAX_TASK);
    SM_REQUIRE(SST_tasks_[prio] == NULL);
    me->prio = prio;
    if (sem_init(&me->wake, 0, 0U) != 0) {
        abort();
    }
    SST_tasks_[prio] = me;
    if (pthread_create(&thread, NULL, SST_aoThread_, me) != 0) {
        (void)sem_destroy(&me->wake);
        abort();
    }
    // The worker and its semaphore live until process exit.
    (void)pthread_detach(thread);
}

void SST_Task_pend(SST_Task *me) {
    if (sem_post(&me->wake) != 0) {
        abort();
    }
}

SST_LockKey SST_Task_lock(SST_TaskPrio ceiling) {
    (void)ceiling;
    return 0U;
}

void SST_Task_unlock(SST_LockKey lock_key) {
    (void)lock_key;
}

SST_Evt const *SST_newRef(SST_Evt const *evt) {
    SM_REQUIRE(evt != NULL);
#if (SST_EVT_POOL_NUM > 0U)
    SST_PORT_CRIT_ENTRY();
    if (evt->poolId != 0U) {
        SM_ASSERT(evt->poolId <= SST_EVT_POOL_NUM && evt->refCtr < UINT8_MAX);
        ++((SST_Evt *)evt)->refCtr;
    }
    SST_PORT_CRIT_EXIT();
#endif
    return evt;
}

void SST_gc(SST_Evt const *evt) {
    SM_REQUIRE(evt != NULL);
    SST_GC(evt);
}

void SST_EQueue_init(SST_EQueue *me, SST_Evt const **sto, size_t size) {
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(size == 0U || sto != NULL);
    me->sto = sto;
    me->end = size - 1U;
    me->head = 0U;
    me->tail = 0U;
    me->nUsed = 0U;
}

bool SST_Task_defer(SST_Task const *me, SST_EQueue *queue,
                   SST_Evt const *evt) {
    SM_REQUIRE(me != NULL);
    (void)me;
    return SST_EQueue_enterFIFO(queue, evt);
}

bool SST_EQueue_enterFIFO(SST_EQueue *queue, SST_Evt const *evt) {
    SM_REQUIRE(queue != NULL && evt != NULL);
    if (queue->nUsed == queue->end + 1U) {
        return false;
    }
    queue->sto[queue->head] = SST_newRef(evt);
    queue->head = queue->head == 0U ? queue->end : queue->head - 1U;
    ++queue->nUsed;
    return true;
}

bool SST_EQueue_enterLIFO(SST_EQueue *me, SST_Evt const *evt) {
    SM_REQUIRE(me != NULL && evt != NULL);
    if (me->nUsed == me->end + 1U) {
        return false;
    }
    // LIFO insert claims the free slot one step ahead of tail, so the
    // next recall returns this event before the previously queued
    // entries.
    me->tail = me->tail == me->end ? 0U : me->tail + 1U;
    me->sto[me->tail] = SST_newRef(evt);
    ++me->nUsed;
    return true;
}

SST_Evt const *SST_EQueue_peek(SST_EQueue const *me) {
    SM_REQUIRE(me != NULL);
    return me->nUsed != 0U ? me->sto[me->tail] : NULL;
}

bool SST_Task_recall(SST_Task *me, SST_EQueue *queue) {
    SST_Evt const *evt;
    SM_REQUIRE(me != NULL);
    evt = SST_EQueue_peek(queue);
    if (evt == NULL) {
        return false;
    }

    SST_PORT_CRIT_ENTRY();
    SM_REQUIRE(me->nUsed <= me->end);
    // Pop moves tail down; posting at the front moves it up.
    me->tail = me->tail == me->end ? 0U : me->tail + 1U;
    me->qBuf[me->tail] = SST_newRef(evt);
    ++me->nUsed;
    SST_Task_pend(me);
    SST_PORT_CRIT_EXIT();

    queue->sto[queue->tail] = NULL;
    queue->tail = queue->tail == 0U ? queue->end : queue->tail - 1U;
    --queue->nUsed;
    SST_gc(evt);
    return true;
}
