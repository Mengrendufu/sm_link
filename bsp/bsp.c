// SPDX-License-Identifier: WTFPL
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "sst.h"
#include "dbc_assert.h"
#include "sm_assert.h"
#include "bsp.h"

//============================================================================
#if !defined(DBC_DISABLE) || !defined(SM_DBC_DISABLE)
SST_NORETURN void BSP_fault_(char const * const module, int const label) {
    (void)fprintf(stderr, "contract violated: %s:%d\n", module, label);
    (void)fflush(stderr);
    (void)abort();
}
#endif // !defined(DBC_DISABLE) || !defined(SM_DBC_DISABLE)

//============================================================================
#ifndef DBC_DISABLE
DBC_NORETURN
void DBC_fault_handler(char const * const module, int const label) {
    BSP_fault_(module, label);
}
#endif // ndef DBC_DISABLE

#ifndef SM_DBC_DISABLE
SM_NORETURN
void SM_onAssert(char const * const module, int const label) {
    BSP_fault_(module, label);
}
#endif // ndef SM_DBC_DISABLE

//============================================================================
void BSP_init(void) {
    // No board peripherals yet. The tick is paced from the idle hook so
    // the kernel needs no extra thread.
}

//============================================================================
void SST_Kernel_init(void) {
}

void SST_Kernel_start(void) {
    SST_portKernelStart_(); // release the AO threads of the POSIX port
}

void SST_Kernel_onStart(void) {
}

void SST_Kernel_onIdle(void) {
    struct timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = (long)(1000000000L / (long)BSP_TICKS_PER_SEC);
    (void)nanosleep(&ts, (struct timespec *)0);
    SST_TimeEvt_tick();
}
