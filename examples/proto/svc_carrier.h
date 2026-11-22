/* SPDX-License-Identifier: WTFPL */
#ifndef SVC_CARRIER_H_
#define SVC_CARRIER_H_

#include "hdlc_decoder.h"
#include "sm_link_evt.h"

/* Largest frame body this example moves: Seq|RecID|Len|pld. */
enum {
    SVC_RAW_CAP = 32,
    SVC_CARRIER_NUM = 192
};

/* One block carries the SST event, its embedded msg segment, and the
 * decoder frame descriptor used on the receive path; evt.msg points
 * into raw. Allocation comes from the port event pool (SST_NEW):
 * poolId/refCtr are managed there, and posting the event transfers the
 * publisher's reference to the recipient queue. */
typedef struct {
    SM_Link_Evt evt;
    HdlcDecoderFrame frame;
    uint8_t raw[SVC_RAW_CAP];
} SvcCarrier;

/* Fresh pooled carrier with its decoder descriptor bound to raw.
 * Pool exhaustion violates the capacity contract inside SST_Evt_new. */
SvcCarrier *svcCarrier_new(void);

#endif
