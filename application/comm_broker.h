//============================================================================
// SPDX-License-Identifier: WTFPL
#ifndef COMM_BROKER_H_
#define COMM_BROKER_H_

//============================================================================
#include <stdint.h>
#include "sst.h"
#include "application_signals.h"

//============================================================================
enum CommBrokerSignals {
    // public ................................................................
    COMM_BROKER_TIMEOUT_SIG = APPLICATION_PUB_SIG_MAX,
    COMM_BROKER_RETRY_TIMEOUT_SIG,

    // udp link ..............................................................
    COMM_BROKER_UDP_PASSTHRU_DATA_SIG,
    COMM_BROKER_UDP_PASSTHRU_CMD_SIG,
    COMM_BROKER_UDP_ACK_SIG,
    COMM_BROKER_UDP_RELIABLE_SIG,
    COMM_BROKER_UDP_RELIABLE_ORDERED_SIG,

    COMM_BROKER_RECV_UDP_HDLC_MSG_SIG,
    COMM_BROKER_LINK_SELF_POST_SIG, // CommBrokerRepostEvt

    COMM_BROKER_MAX_SIG
};

#define COMM_MSG_RAW_CAP 32
struct CommBrokerEvt {
    SST_Evt super;
    uint8_t *raw;   // heap wire body (Seq|RecID|Len|payload)
};

extern SST_Task * const AO_Broker;

void CommBroker_ctor(void);
void CommBroker_start(void);

#endif // COMM_BROKER_H_
