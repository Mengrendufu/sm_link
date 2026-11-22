/* SPDX-License-Identifier: WTFPL */
#include "svc_carrier.h"
#include <stdbool.h>
#include "static_pool.h"
#include "sst_port.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("svc_carrier")

static StaticPool carrierPool;
static STATIC_POOL_ELEM_TYPE(SvcCarrier) carrierSto[SVC_CARRIER_NUM];

void svcCarrier_init(void) {
    StaticPool_init(&carrierPool, carrierSto,
                    (PoolCtr)sizeof carrierSto, (PoolCtr)sizeof(SvcCarrier));
}

SvcCarrier *svcCarrier_new(void) {
    SvcCarrier *c;
    SST_Port_enterCritical();
    c = StaticPool_get(&carrierPool);
    if (c != NULL) {
        c->evt.super.poolId = 1U;
        c->evt.super.refCtr = 1U;
    }
    SST_Port_leaveCritical();
    return c;
}

void svcCarrier_gc(void const *v) {
    SST_Evt *e = (SST_Evt *)v;
    SM_REQUIRE(e != NULL);
    if (e->poolId == 0U) {
        return; /* static/embedded events are not pooled */
    }
    SST_Port_enterCritical();
    if (--e->refCtr == 0U) {
        StaticPool_put(&carrierPool, e);
    }
    SST_Port_leaveCritical();
}
