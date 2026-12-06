//============================================================================
// SPDX-License-Identifier: WTFPL
#ifndef COMM_BROKER_PRIV_H_
#define COMM_BROKER_PRIV_H_

//============================================================================
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sst.h"
#include "sm_linker.h"
#include "comm_broker.h"
#include "hdlc_encoder.h"
#include "hdlc_decoder.h"

//============================================================================
typedef struct {
    SST_Task super;
    SM_Hsm sm_hsm_;
    SST_TimeEvt timeEvt;
    SST_TimeEvt retryEvt;

    SM_Linker linkerUdp;         // component
    HdlcEncoder encoderHdlcUdp;  // component
    HdlcDecoder decoderHdlcUdp;  // component
} CommBroker;

// The image hosts exactly one broker; the link hooks close over it.
extern CommBroker CommBroker_inst_;

typedef struct {
    SST_Evt super;                 // sig = COMM_BROKER_LINK_SELF_POST_SIG
    SM_Linker *linker;             // which link it came from
    SM_LinkEvtBase const *inner;   // the link event being reposted
} CommBrokerRepostEvt;

// Wire record id of the UDP link hdlc protocol, carried in raw[1].
enum CommBrokerRecIds {
    COMM_BROKER_REC_ACK = 0,
    COMM_BROKER_REC_PASSTHRU_DATA,
    COMM_BROKER_REC_PASSTHRU_CMD,
    COMM_BROKER_REC_RELIABLE, // not ordered
    COMM_BROKER_REC_RELIABLE_ORDERED
};

#endif // COMM_BROKER_PRIV_H_
