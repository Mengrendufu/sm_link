/* SPDX-License-Identifier: WTFPL */
#include "bsp.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "sst.h"
#include "dbc_assert.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("bsp")

/* The BSP tick driver: one side thread feeding SST_TimeEvt_tick at the
 * board's BSP_TICKS_PER_SEC rate; all AO time events derive from it. */
static void *BSP_tick_(void *arg) {
    struct timespec const tick = {
        0, 1000000000L / (long)BSP_TICKS_PER_SEC
    };
    (void)arg;
    for (;;) {
        (void)nanosleep(&tick, NULL);
        SST_TimeEvt_tick();
    }
    return NULL;
}

void BSP_tickStart(void) {
    pthread_t t;
    SM_REQUIRE(pthread_create(&t, NULL, BSP_tick_, NULL) == 0);
    (void)pthread_detach(t);
}

/* Assert fault handlers the application must supply. */
void SM_onAssert(char const *module, int label) {
    fprintf(stderr, "sm_assert %s:%d\n", module, label);
    abort();
}

void DBC_fault_handler(char const *module, int label) {
    fprintf(stderr, "dbc_assert %s:%d\n", module, label);
    abort();
}

/* Hooks the SST port expects the application to provide. */
void SST_onStart(void) {
}

void SST_onIdle(void) {
    (void)pause();
}
