/* SPDX-License-Identifier: WTFPL */
#include "svc_msg.h"
#include <string.h>
#include "svc_carrier.h"
#include "sm_linker.h"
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
    return SvcMsg_typeOf(evt->msg) == SVC_MSG_CMD;
}

/* ---- sm_link required ports ---------------------------------------- */

bool SM_LinkMsg_isPendable(SM_Link_Evt const *evt) {
    uint8_t const type = SvcMsg_typeOf(evt->msg);
    return type == SVC_MSG_CMD || type == SVC_MSG_URG;
}

bool SM_LinkMsg_isAckMsg(SM_Link_Evt const *evt) {
    return SvcMsg_typeOf(evt->msg) == SVC_MSG_ACK;
}

/* Pending-table entry vs received ACK frame: a pendable type and an
 * ACK sharing the transfer id ends the transfer. */
bool SM_LinkMsg_match(SM_Link_Evt const *msg1,
                      SM_Link_Evt const *msg2)
{
    return SM_LinkMsg_isPendable(msg1) &&
           SvcMsg_typeOf(msg2->msg) == SVC_MSG_ACK &&
           SvcMsg_xferOf(msg1->msg) == SvcMsg_xferOf(msg2->msg);
}

/* ACK factory: fresh carrier, ACK payload echoes the pendable frame's
 * transfer id. The returned event transfers to the linker's inbox
 * when posted. */
SM_Link_Evt const *SM_LinkMsg_makeAck(SM_Link_Evt const *frame) {
    SvcCarrier *c;
    if (!SM_LinkMsg_isPendable(frame)) {
        return NULL;
    }
    c = svcCarrier_new();
    SM_ALLEGE(SvcMsg_build(c->raw, sizeof c->raw, SVC_MSG_ACK,
                           SvcMsg_xferOf(frame->msg), NULL, 0U));
    SM_Linker_msgMount(&c->evt, c->raw);
    c->evt.super.sig = SM_LINK_TRAN_MSG_SIG;
    return &c->evt;
}

/* evt.msg points into the event's own carrier block; the pool
 * reference machinery reclaims the whole block, so there is no
 * separate msg segment to release here. */
void SM_LinkMsg_pldGc(SM_Link_Evt const *evt) {
    (void)evt;
}
