// SPDX-License-Identifier: WTFPL
#ifndef SVC_MSG_H_
#define SVC_MSG_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sm_link_evt.h"

// Wire frame body consumed by the codec layer:
//   raw[0] Seq    link attempt sequence, stamped by the backend per send
//   raw[1] RecID  receiver id — fixed at SVC_RECID_ANY on this two-node link
//   raw[2] Len    payload byte count
//   raw[3..]      payload

enum {
    SVC_HDR_SEQ = 0,
    SVC_HDR_RECID = 1,
    SVC_HDR_LEN = 2,
    SVC_HDR_SIZE = 3,
    SVC_RECID_ANY = 0
};

// Payload layout — its own namespace, unrelated to SST_Signal values.
enum {
    SVC_PLD_TYPE = 0, // pld[0] message type, values below
    SVC_PLD_XFER = 1, // pld[1] transfer id: CMD assigns, ACK echoes
    SVC_PLD_DATA = 2  // pld[2..] application data
};

enum {
    SVC_MSG_CMD = 0x01, // pendable request; serialized by the CMD defer
                        // endpoint — at most one transfer in flight
    SVC_MSG_ACK = 0x02, // link-level acknowledgement of a CMD transfer
    SVC_MSG_INFO = 0x03, // non-pendable application notification
    SVC_MSG_URG = 0x04  // pendable but unserialized: no defer endpoint,
                        // concurrent pending entries by design
};

// Message construction and access.
bool SvcMsg_build(uint8_t *raw, size_t cap, uint8_t type, uint8_t xfer,
                  uint8_t const *data, uint8_t dataLen);
void SvcMsg_stampSeq(uint8_t *raw, uint8_t seq);
uint8_t SvcMsg_typeOf(void const *msg);
uint8_t SvcMsg_xferOf(void const *msg);
uint8_t const *SvcMsg_dataOf(void const *msg, uint8_t *len);
void SvcMsg_prepare(SM_Link_Evt *evt, void const *raw);
bool SvcMsg_matchAck(SM_Link_Evt const *ack, SM_Link_Evt const *pending);
SM_Link_Evt const *SvcMsg_makeAck(SM_Link_Evt const *frame);

// IMount_Match for the CMD defer endpoint.
bool SvcMsg_isCmd(SM_Link_Evt const *evt);

#endif
