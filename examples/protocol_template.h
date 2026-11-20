/* SPDX-License-Identifier: WTFPL */
#ifndef SM_LINK_PROTOCOL_TEMPLATE_H_
#define SM_LINK_PROTOCOL_TEMPLATE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sm_link_evt.h"

enum {
    PROTOCOL_ACK = 0x01,
    PROTOCOL_COMMAND = 0x02,
    PROTOCOL_INFO = 0x03,
    PROTOCOL_HEADER_SIZE = 3,
    PROTOCOL_ACK_SIZE = PROTOCOL_HEADER_SIZE + 2
};

typedef struct {
    uint8_t recID;
    uint8_t const *payload;
    uint8_t payloadLen;
} ProtocolMsg;

/* Protocol-owned frame topology: Seq | RecID | Length | Payload. */
size_t Protocol_msgSize(void const *msg);
bool Protocol_buildMsg(uint8_t *raw, size_t size, uint8_t recID,
                       uint8_t const *pld, uint8_t pldLen);
void Protocol_updateMsgSeq(uint8_t *raw, uint8_t seq);
bool Protocol_updateMsgTransferSeq(uint8_t *raw, size_t size,
                                   uint8_t transferID);

/* Borrow a view of one decoded frame body. Unknown RecIDs are allowed. */
bool Protocol_unpack(uint8_t const *raw, size_t size, ProtocolMsg *msg);
/* Write a reply into caller-owned storage for a decoded COMMAND. */
bool Protocol_buildAck(uint8_t *raw, size_t size, ProtocolMsg const *command);

/* Protocol-owned linker operations. */
bool Protocol_readAckKey(SM_Link_Evt const *ack,
                         uint8_t *recID, uint8_t *transferID);

/* IMount predicate for the COMMAND defer endpoint. */
bool Protocol_isCommandMsg(SM_Link_Evt const *evt);

#endif
