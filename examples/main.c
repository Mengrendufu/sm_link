/* SPDX-License-Identifier: WTFPL */
#include <stdio.h>
#include "bsp.h"
#include "sst.h"
#include "svc_carrier.h"
#include "svc_link.h"
#include "svc_service.h"
#include "hdlc_framing.h"

/* Composition root for one peer image: the board preset selects which
 * link endpoint identity this process carries. Two equal-status control
 * modules — each originates pendable CMDs, acknowledges the peer's and
 * retries its own — over a UDP/HDLC link. */
int main(void) {
    (void)setvbuf(stdout, NULL, _IONBF, 0U); /* live logs under capture */
    SST_init();
    svcCarrier_init();
    SvcLink_ctor(&svcLink, &HdlcFraming_defaultVtbl);
    SvcService_ctor(&svcService);
    SvcLink_start(&svcLink, 1U);
    SvcService_start(&svcService, 2U);
    BSP_tickStart();
    return SST_Task_run();
}
