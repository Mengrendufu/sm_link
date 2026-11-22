/* SPDX-License-Identifier: WTFPL */
#include "sst.h"

#if (SST_EVT_POOL_NUM > 0U)

#include "sm_assert.h"

SM_DEFINE_MODULE("sst_evt_pool")

static uint8_t l_poolsNum;
static StaticPool l_pools[SST_EVT_POOL_NUM];

void SST_EvtPool_init(void * const sto,
                      PoolCtr const poolSize,
                      PoolCtr const blockSize)
{
    SM_REQUIRE(l_poolsNum < SST_EVT_POOL_NUM);
    SM_REQUIRE(sto != (void *)0);
    SM_REQUIRE(blockSize >= sizeof(SST_Evt));
    StaticPool_init(&l_pools[l_poolsNum], sto, poolSize, blockSize);
    ++l_poolsNum;
}

void *SST_Evt_new(PoolCtr const blockSize) {
    SST_Evt *evt;
    uint8_t poolNum = 0U;

    SM_REQUIRE(blockSize >= sizeof(SST_Evt));

    SST_PORT_CRIT_ENTRY();
    while ((poolNum < l_poolsNum)
           && (l_pools[poolNum].blockSize < blockSize)) {
        ++poolNum;
    }
    SM_ENSURE(poolNum < l_poolsNum);
    evt = (SST_Evt *)StaticPool_get(&l_pools[poolNum]);
    SM_ENSURE(evt != (SST_Evt *)0);
    evt->poolId = poolNum + 1U;
    evt->refCtr = 0U;
    SST_PORT_CRIT_EXIT();
    return evt;
}

void SST_Evt_gc(void * const evt) {
    SST_Evt * const e = (SST_Evt *)evt;
    SM_REQUIRE(e != (SST_Evt *)0);

    SST_PORT_CRIT_ENTRY();
    if (e->poolId != 0U) {
        uint8_t const poolNum = e->poolId - 1U;
        SM_ASSERT(poolNum < l_poolsNum);
        if (e->refCtr > 1U) {
            --e->refCtr;
        } else {
            StaticPool_put(&l_pools[poolNum], evt);
        }
    }
    SST_PORT_CRIT_EXIT();
}

SST_EvtPoolLevel SST_EvtPool_level(unsigned const poolId) {
    SST_EvtPoolLevel level;
    SM_REQUIRE(poolId > 0U && poolId <= l_poolsNum);
    SST_PORT_CRIT_ENTRY();
    {
        StaticPool const * const pool = &l_pools[poolId - 1U];
        level.min = (unsigned)pool->nMin;
        level.total = (unsigned)pool->nTot;
        level.blockSize = (unsigned)pool->blockSize;
    }
    SST_PORT_CRIT_EXIT();
    return level;
}

unsigned SST_EvtPool_min(void) {
    unsigned min_ = 0U;
    uint8_t i;
    SST_PORT_CRIT_ENTRY();
    for (i = 0U; i < l_poolsNum; ++i) {
        min_ += (unsigned)l_pools[i].nMin;
    }
    SST_PORT_CRIT_EXIT();
    return min_;
}

unsigned SST_EvtPool_total(void) {
    unsigned total = 0U;
    uint8_t i;
    SST_PORT_CRIT_ENTRY();
    for (i = 0U; i < l_poolsNum; ++i) {
        total += (unsigned)l_pools[i].nTot;
    }
    SST_PORT_CRIT_EXIT();
    return total;
}

#endif
