//============================================================================
// SPDX-License-Identifier: WTFPL
#include "sst.h"
#include "bsp.h"
#include "comm_broker.h"
#include "sm_link_evt.h"

//============================================================================
int main(void) {
    SST_Kernel_init();
    BSP_init();

    // small: sized for the largest small event the broker routes
    // (SM_Link_Evt), so application events fit the same pool.
    static SST_MPOOL_EL(SM_Link_Evt) smallSto[512];
    SST_EvtPool_init(smallSto, sizeof(smallSto), sizeof(smallSto[0]));
    // medium
    // large

    CommBroker_ctor();
    CommBroker_start();

    return SST_Kernel_run(); // never returns
}
