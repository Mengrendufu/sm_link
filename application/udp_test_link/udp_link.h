//============================================================================
// SPDX-License-Identifier: WTFPL
#ifndef UDP_LINK_H_
#define UDP_LINK_H_

//============================================================================
#include "comm_broker_priv.h"

//============================================================================
void UdpLink_ctor(CommBroker *ao);
void UdpLink_start(CommBroker *ao);

#endif // UDP_LINK_H_
