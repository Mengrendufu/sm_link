/* SPDX-License-Identifier: WTFPL */
#ifndef STATIC_POOL_PORT_H_
#define STATIC_POOL_PORT_H_

#include <stdint.h>

/* common_c static_pool port point: one byte counters, the carrier pool
 * stays well under 255 blocks. Pool get/put run under the SST port
 * critical section, so no lock macros are needed here. */
#define STATIC_POOL_CTR_SIZE 1

#endif
