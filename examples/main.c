/* SPDX-License-Identifier: WTFPL */
#include <stdio.h>
#include "bsp.h"
#include "sst.h"
#include "svc_carrier.h"
#include "svc_link.h"
#include "svc_service.h"
#include "hdlc_framing.h"

/* The port event pool's block storage is process-owned: one pool of
 * SvcCarrier blocks serves every pooled event in this image. */
static STATIC_POOL_ELEM_TYPE(SvcCarrier) evtSto[SVC_CARRIER_NUM];

/* Composition root for one peer image: the board preset selects which
 * link endpoint identity this process carries. Two equal-status control
 * modules — each originates pendable CMDs, acknowledges the peer's and
 * retries its own — over a UDP/HDLC link. */
int main(void) {
    (void)setvbuf(stdout, NULL, _IONBF, 0U); /* live logs under capture */
    SST_init();
    SST_EvtPool_init(evtSto, (PoolCtr)sizeof evtSto,
                     (PoolCtr)sizeof(SvcCarrier));
    SvcLink_ctor(&svcLink, &HdlcFraming_defaultVtbl);
    SvcService_ctor(&svcService);
    SvcLink_start(&svcLink, 1U);
    SvcService_start(&svcService, 2U);
    BSP_tickStart();
    return SST_Task_run();
}
