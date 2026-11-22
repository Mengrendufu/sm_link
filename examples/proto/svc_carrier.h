/* SPDX-License-Identifier: WTFPL */
#ifndef SVC_CARRIER_H_
#define SVC_CARRIER_H_

#include "hdlc_decoder.h"
#include "sm_link_evt.h"

/* Largest frame body this example moves: Seq|RecID|Len|pld. */
enum {
    SVC_RAW_CAP = 32,
    SVC_CARRIER_NUM = 16
};

/* One block carries the SST event, its embedded msg segment, and the
 * decoder frame descriptor used on the receive path; evt.msg points
 * into raw. Pooled via SST_EVT_POOL_NUM=1: poolId 1 marks the block,
 * refCtr tracks the SST reference chain, svcCarrier_gc returns at zero. */
typedef struct {
    SM_Link_Evt evt;
    HdlcDecoderFrame frame;
    uint8_t raw[SVC_RAW_CAP];
} SvcCarrier;

/* Bind the static block storage; call once before the AOs start. */
void svcCarrier_init(void);
/* Fresh carrier with one counted reference, or NULL when the pool is
 * exhausted. */
SvcCarrier *svcCarrier_new(void);

#endif
