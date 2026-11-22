#ifndef BSP_H
#define BSP_H

/* Board identity resolved through the build-selected preset:
 * config/local/bsp_addr.h or config/remote/bsp_addr.h. */
#include "bsp_addr.h"

#define BSP_TICKS_PER_SEC 100U

/* Spawn the tick driver thread that calls SST_TimeEvt_tick at
 * BSP_TICKS_PER_SEC; start it after the AOs are up. */
void BSP_tickStart(void);

#endif
