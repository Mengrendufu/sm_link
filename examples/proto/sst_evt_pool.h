/* SPDX-License-Identifier: WTFPL */
#ifndef SST_EVT_POOL_H_
#define SST_EVT_POOL_H_

/* Pulled by the bundled sst_port.h when SST_EVT_POOL_NUM > 0; supplies
 * the application GC hook for pooled events. SST_Evt is not yet
 * declared at this include point inside sst_port.h, hence void const *. */
void svcCarrier_gc(void const *evt);
#define SST_GC(evt_) svcCarrier_gc((void const *)(evt_))

#endif
