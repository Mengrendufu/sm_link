// SPDX-License-Identifier: WTFPL
#include "svc_msg.h"
#include <string.h>
#include "svc_carrier.h"
#include "sm_link_msg.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("svc_msg")

bool SvcMsg_build(uint8_t *raw, size_t cap, uint8_t type, uint8_t xfer,
                  uint8_t const *data, uint8_t dataLen)
{
    uint8_t const pldLen = (uint8_t)(SVC_PLD_DATA + dataLen);
    if (raw == NULL || cap < (size_t)SVC_HDR_SIZE + pldLen ||
        (data == NULL && dataLen != 0U)) {
        return false;
    }
    raw[SVC_HDR_SEQ] = 0U;
    raw[SVC_HDR_RECID] = SVC_RECID_ANY;
    raw[SVC_HDR_LEN] = pldLen;
    raw[SVC_HDR_SIZE + SVC_PLD_TYPE] = type;
    raw[SVC_HDR_SIZE + SVC_PLD_XFER] = xfer;
    if (dataLen != 0U) {
        (void)memcpy(raw + SVC_HDR_SIZE + SVC_PLD_DATA, data, dataLen);
    }
    return true;
}

void SvcMsg_stampSeq(uint8_t *raw, uint8_t seq) {
    raw[SVC_HDR_SEQ] = seq;
}

uint8_t SvcMsg_typeOf(void const *msg) {
    uint8_t const *raw = msg;
    return (raw != NULL && raw[SVC_HDR_LEN] >= 1U)
               ? raw[SVC_HDR_SIZE + SVC_PLD_TYPE]
               : 0U;
}

uint8_t SvcMsg_xferOf(void const *msg) {
    uint8_t const *raw = msg;
    return (raw != NULL && raw[SVC_HDR_LEN] >= 2U)
               ? raw[SVC_HDR_SIZE + SVC_PLD_XFER]
               : 0U;
}

uint8_t const *SvcMsg_dataOf(void const *msg, uint8_t *len) {
    uint8_t const *raw = msg;
    if (raw == NULL || raw[SVC_HDR_LEN] < SVC_PLD_DATA) {
        return NULL;
    }
    if (len != NULL) {
        *len = (uint8_t)(raw[SVC_HDR_LEN] - SVC_PLD_DATA);
    }
    return raw + SVC_HDR_SIZE + SVC_PLD_DATA;
}

bool SvcMsg_isCmd(SM_Link_Evt const *evt) {
    return SvcMsg_typeOf(evt->msg.raw) == SVC_MSG_CMD;
}

void SvcMsg_prepare(SM_Link_Evt *evt, void const *raw) {
    uint8_t type;
    SM_REQUIRE(evt != NULL && raw != NULL);
    evt->msg.raw = raw;
    evt->msg.retryCtr = 0U;
    evt->msg.retryLeft = SM_LINK_DEFAULT_RETRY_LIFE;
    evt->msg.characteristics = 0U;
    type = SvcMsg_typeOf(raw);
    SM_LinkMsg_setAck(evt, type == SVC_MSG_ACK);
    SM_LinkMsg_setPendable(evt, type == SVC_MSG_CMD || type == SVC_MSG_URG);
    SM_LinkMsg_setDeferrable(evt, type == SVC_MSG_CMD);
}

// Pending-table entry vs received ACK frame: a pendable type and an
// ACK sharing the transfer id ends the transfer.
bool SvcMsg_matchAck(SM_Link_Evt const *ack, SM_Link_Evt const *pending)
{
    return SvcMsg_xferOf(ack->msg.raw) == SvcMsg_xferOf(pending->msg.raw);
}

// ACK factory: fresh carrier, ACK payload echoes the pendable frame's
// transfer id. The returned event transfers to the linker's inbox
// when posted.
SM_Link_Evt const *SvcMsg_makeAck(SM_Link_Evt const *frame) {
    SvcCarrier *c = svcCarrier_new();
    SM_ALLEGE(SvcMsg_build(c->raw, sizeof c->raw, SVC_MSG_ACK,
                           SvcMsg_xferOf(frame->msg.raw), NULL, 0U));
    SvcMsg_prepare(&c->evt, c->raw);
    c->evt.ctx = frame->ctx;
    c->evt.super.sig = SM_LINK_TRAN_MSG_SIG;
    return &c->evt;
}

// evt.msg.raw points into the event's own carrier block; the pool
// reference machinery reclaims the whole block, so there is no
// separate msg segment to release here.
void SM_Link_MsgIO_pldGc(SM_Link_Evt const *evt) {
    (void)evt;
}
