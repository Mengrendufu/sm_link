/* SPDX-License-Identifier: WTFPL */
#include <string.h>
#include "protocol_template.h"

#ifndef SM_LINK_AO_EVT_HEADER
#error "Define SM_LINK_AO_EVT_HEADER to the owning AO's public EVT header"
#else
#include SM_LINK_AO_EVT_HEADER
#endif

#include "sm_link_msg.h"
#include "sm_link_pending.h"
#include "sm_linker.h"

static uint8_t ackBody[PROTOCOL_ACK_SIZE];
static SM_Link_Evt ackEvent;

static uint8_t const *Protocol_raw_(SM_Link_Evt const *evt) {
    return (uint8_t const *)evt->msg;
}

size_t Protocol_msgSize(void const *msg) {
    uint8_t const *raw = msg;
    return raw != NULL ? (size_t)PROTOCOL_HEADER_SIZE + raw[2] : 0U;
}

bool Protocol_buildMsg(uint8_t *raw, size_t size, uint8_t recID,
                       uint8_t const *pld, uint8_t pldLen) {
    if (raw == NULL || (pld == NULL && pldLen != 0U) ||
        size < PROTOCOL_HEADER_SIZE ||
        size - PROTOCOL_HEADER_SIZE < pldLen) {
        return false;
    }
    raw[0] = 0U;
    raw[1] = recID;
    raw[2] = pldLen;
    if (pldLen != 0U) {
        (void)memcpy(raw + PROTOCOL_HEADER_SIZE, pld, pldLen);
    }
    return true;
}

void Protocol_updateMsgSeq(uint8_t *raw, uint8_t seq) {
    raw[0] = seq;
}

bool Protocol_updateMsgTransferSeq(uint8_t *raw, size_t size,
                                   uint8_t transferID) {
    if (raw == NULL || size < PROTOCOL_HEADER_SIZE + 1U ||
        raw[1] != PROTOCOL_COMMAND || raw[2] < 1U) {
        return false;
    }
    raw[3] = transferID;
    return true;
}

bool Protocol_unpack(uint8_t const *raw, size_t size, ProtocolMsg *msg) {
    if (raw == NULL || msg == NULL || size < PROTOCOL_HEADER_SIZE ||
        size - PROTOCOL_HEADER_SIZE != raw[2]) {
        return false;
    }
    msg->recID = raw[1];
    msg->payload = raw + PROTOCOL_HEADER_SIZE;
    msg->payloadLen = raw[2];
    return true;
}

static bool isCommand(ProtocolMsg const *msg) {
    return msg->recID == PROTOCOL_COMMAND && msg->payloadLen >= 1U;
}

bool Protocol_buildAck(uint8_t *raw, size_t size, ProtocolMsg const *command) {
    if (command == NULL || command->payload == NULL || !isCommand(command)) {
        return false;
    }
    {
        uint8_t const ackPayload[] = { command->recID, command->payload[0] };
        return Protocol_buildMsg(raw, size, PROTOCOL_ACK,
                                 ackPayload, sizeof ackPayload);
    }
}

bool SM_LinkMsg_isPendable(SM_Link_Evt const *evt) {
    uint8_t const *raw = Protocol_raw_(evt);
    return raw != NULL && raw[1] == PROTOCOL_COMMAND && raw[2] >= 1U;
}

bool Protocol_isCommandMsg(SM_Link_Evt const *evt) {
    uint8_t const *raw = Protocol_raw_(evt);
    return raw != NULL && raw[1] == PROTOCOL_COMMAND;
}

bool SM_LinkMsg_isAckMsg(SM_Link_Evt const *evt) {
    uint8_t const *raw = Protocol_raw_(evt);
    return raw != NULL && raw[1] == PROTOCOL_ACK;
}

void SM_LinkMsg_pldGc(SM_Link_Evt const *evt) {
    /* All example message bodies are static; there is no pld to reclaim. */
    (void)evt;
}

bool Protocol_readAckKey(SM_Link_Evt const *ack,
                          uint8_t *recID, uint8_t *transferID) {
    uint8_t const *raw = Protocol_raw_(ack);
    if (raw == NULL || recID == NULL || transferID == NULL ||
        raw[1] != PROTOCOL_ACK || raw[2] != 2U) {
        return false;
    }
    *recID = raw[3];
    *transferID = raw[4];
    return true;
}

SM_Link_Evt const *SM_Linker_makeAckMsg(SM_Linker *me,
                                      SM_Link_Evt const *frame) {
    ProtocolMsg msg;
    size_t len = Protocol_msgSize(frame->msg);
    (void)me;
    if (!Protocol_unpack(frame->msg, len, &msg) ||
        !Protocol_buildAck(ackBody, sizeof ackBody, &msg)) {
        return NULL;
    }
    SM_Linker_msgMount(&ackEvent, ackBody);
    ackEvent.super.sig = SM_LINK_TRAN_MSG_SIG;
    return &ackEvent;
}

bool SM_LinkPendingTable_match(SM_Link_Evt const *pending,
                               SM_Link_Evt const *key) {
    uint8_t const *left;
    uint8_t const *right;
    uint8_t recID;
    uint8_t transferID;
    if (!SM_LinkMsg_isPendable(pending)) {
        return false;
    }
    left = Protocol_raw_(pending);
    if (Protocol_readAckKey(key, &recID, &transferID)) {
        return left[1] == recID && left[3] == transferID;
    }
    if (!SM_LinkMsg_isPendable(key)) {
        return false;
    }
    right = Protocol_raw_(key);
    return left[1] == right[1];
}

SM_Link_Evt const *SM_LinkPendingTable_matchAckMsg(
    SM_LinkPendingTable *me, SM_Link_Evt const *ack) {
    SM_Link_Evt const *found = NULL;
    size_t i;
    for (i = 0U; i < me->size; ++i) {
        SM_Link_Evt const *pending = me->sto[i];
        if (pending != NULL && SM_LinkPendingTable_match(pending, ack)) {
            me->sto[i] = NULL;
            found = pending;
            break;
        }
    }
    return found;
}

