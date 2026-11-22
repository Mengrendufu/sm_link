/* SPDX-License-Identifier: WTFPL */
#ifndef SST_EVT_POOL_H_
#define SST_EVT_POOL_H_

#ifndef SST_EVT_POOL_NUM
#define SST_EVT_POOL_NUM 0U
#endif

#if (SST_EVT_POOL_NUM > 0U)

/* Pooled events pull common_c's static_pool onto the include path and
 * the port's static_pool_port.h for its counter sizing. */
#include "static_pool.h"

/* The application supplies block storage before starting AOs; each call
 * registers one pool under poolId 1..SST_EVT_POOL_NUM. poolSize is the
 * storage size in bytes, blockSize the smallest block it must serve. */
void SST_EvtPool_init(void *sto, PoolCtr poolSize, PoolCtr blockSize);

typedef struct {
    unsigned min;      /* fewest free blocks ever seen */
    unsigned total;
    unsigned blockSize;
} SST_EvtPoolLevel;

SST_EvtPoolLevel SST_EvtPool_level(unsigned poolId);
unsigned SST_EvtPool_total(void);
unsigned SST_EvtPool_min(void);

void *SST_Evt_new(PoolCtr blockSize);
void SST_Evt_gc(void *evt);

/* A fresh event holds one implicit publisher reference (refCtr 0).
 * Posting transfers it to the queue; the publisher must not gc it. */
#define SST_NEW(evtType_) ((evtType_ *)SST_Evt_new(sizeof(evtType_)))
#define SST_GC(evt_) SST_Evt_gc((void *)(evt_))

#else

#define SST_GC(evt_) ((void)(evt_))

#endif

#endif
