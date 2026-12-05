//============================================================================
// SPDX-License-Identifier: WTFPL
#include "comm_msg.h"
#include "comm_broker.h"
#include "sm_assert.h"
#include "bsp.h"
#include <stdlib.h>
#include <string.h>

SM_DEFINE_MODULE("comm_msg")

//============================================================================
// every reliable msg maintains it's own msg seq
static uint8_t l_udpLinkHdlc_rlabMsgSeq_[
    UDP_LINK_HDLC_MSG_IDS_RELIABLE_END_ -
    UDP_LINK_HDLC_MSG_IDS_RELIABLE_START_
];


//============================================================================
static struct CommBrokerEvt *CommMsg_newEvt_(uint16_t sig, size_t len) {
    struct CommBrokerEvt *evt = SST_NEW(struct CommBrokerEvt, sig);

    evt->raw = (uint8_t *)malloc(len);
    SM_REQUIRE(evt->raw != NULL);
    (void)memset(evt->raw, 0, len);
    evt->raw[2] = (uint8_t)(len - 3U);   // Len covers the payload only
    return evt;
}

//============================================================================
void UdpLinkHdlcMsg_postData(uint8_t type, uint8_t dataLen, uint8_t *data) {
    struct CommBrokerEvt *evt;

    SM_REQUIRE((size_t)dataLen <= (COMM_MSG_RAW_CAP - 4U));
    evt = CommMsg_newEvt_(COMM_BROKER_UDP_PASSTHRU_DATA_SIG,
                          4U + (size_t)dataLen);
    evt->raw[3] = type;
    (void)memcpy(&evt->raw[4], data, dataLen);
    SST_Task_post(AO_Broker, &evt->super);
}

void UdpLinkHdlcMsg_postPassthruCmd(uint8_t cmdSig, uint8_t cmdDataLen,
                                    uint8_t *data)
{
    struct CommBrokerEvt *evt;

    SM_REQUIRE((size_t)cmdDataLen <= (COMM_MSG_RAW_CAP - 4U));
    evt = CommMsg_newEvt_(COMM_BROKER_UDP_PASSTHRU_CMD_SIG,
                          4U + (size_t)cmdDataLen);
    evt->raw[3] = cmdSig;
    (void)memcpy(&evt->raw[4], data, cmdDataLen);
    SST_Task_post(AO_Broker, &evt->super);
}

void UdpLinkHdlcMsg_postReliableCmd(uint8_t cmdSig, uint8_t cmdDataLen,
                                    uint8_t *data)
{
    size_t const idx =
        (size_t)(cmdSig - (uint8_t)UDP_LINK_HDLC_MSG_IDS_RELIABLE_START_);
    struct CommBrokerEvt *evt;

    SM_REQUIRE(idx < ARRAY_NELEM(l_udpLinkHdlc_rlabMsgSeq_));
    SM_REQUIRE((size_t)cmdDataLen <= (COMM_MSG_RAW_CAP - 5U));
    evt = CommMsg_newEvt_(COMM_BROKER_UDP_RELIABLE_SIG,
                          5U + (size_t)cmdDataLen);
    evt->raw[3] = l_udpLinkHdlc_rlabMsgSeq_[idx]++;
    evt->raw[4] = cmdSig;
    (void)memcpy(&evt->raw[5], data, cmdDataLen);
    SST_Task_post(AO_Broker, &evt->super);
}

void UdpLinkHdlcMsg_postOrderedCmd(uint8_t cmdSig, uint8_t cmdDataLen,
                                   uint8_t *data)
{
    size_t const idx =
        (size_t)(cmdSig - (uint8_t)UDP_LINK_HDLC_MSG_IDS_RELIABLE_START_);
    struct CommBrokerEvt *evt;

    SM_REQUIRE(idx < ARRAY_NELEM(l_udpLinkHdlc_rlabMsgSeq_));
    SM_REQUIRE((size_t)cmdDataLen <= (COMM_MSG_RAW_CAP - 5U));
    evt = CommMsg_newEvt_(COMM_BROKER_UDP_RELIABLE_ORDERED_SIG,
                          5U + (size_t)cmdDataLen);
    evt->raw[3] = l_udpLinkHdlc_rlabMsgSeq_[idx]++;
    evt->raw[4] = cmdSig;
    (void)memcpy(&evt->raw[5], data, cmdDataLen);
    SST_Task_post(AO_Broker, &evt->super);
}

//============================================================================
void Comm_UdpHdlcMsg_demoPost(void) {
    static uint8_t l_arg_[4];
    static uint32_t l_rnd_ = BSP_CADENCE_SEED;
    uint32_t r = (l_rnd_ = l_rnd_ * 1103515245U + 12345U);
    uint8_t const burst = (uint8_t)((r >> 24) % 11U);   // 0..10 concurrent
    uint8_t i;

    for (i = 0U; i < burst; ++i) {
        r = (l_rnd_ = l_rnd_ * 1103515245U + 12345U);
        (void)memcpy(l_arg_, &r, sizeof l_arg_);

        switch ((r >> 16) % 10U) {
            case 0U: {
                UdpLinkHdlcMsg_postData(UDP_LINK_HDLC_DATA_A, 4U, l_arg_);
                break;
            }
            case 1U: {
                UdpLinkHdlcMsg_postData(UDP_LINK_HDLC_DATA_B, 4U, l_arg_);
                break;
            }
            case 2U: {
                UdpLinkHdlcMsg_postPassthruCmd(UDP_LINK_HDLC_CMD_PT_A, 4U,
                                               l_arg_);
                break;
            }
            case 3U: {
                UdpLinkHdlcMsg_postPassthruCmd(UDP_LINK_HDLC_CMD_PT_B, 4U,
                                               l_arg_);
                break;
            }
            case 4U: {
                UdpLinkHdlcMsg_postPassthruCmd(UDP_LINK_HDLC_CMD_PT_C, 4U,
                                               l_arg_);
                break;
            }
            case 5U: {
                UdpLinkHdlcMsg_postReliableCmd(UDP_LINK_HDLC_CMD_REL_A, 4U,
                                               l_arg_);
                break;
            }
            case 6U: {
                UdpLinkHdlcMsg_postReliableCmd(UDP_LINK_HDLC_CMD_REL_B, 4U,
                                               l_arg_);
                break;
            }
            case 7U: {
                UdpLinkHdlcMsg_postReliableCmd(UDP_LINK_HDLC_CMD_REL_C, 4U,
                                               l_arg_);
                break;
            }
            case 8U: {
                UdpLinkHdlcMsg_postOrderedCmd(UDP_LINK_HDLC_CMD_SEQ_A, 4U,
                                              l_arg_);
                break;
            }
            default: {
                UdpLinkHdlcMsg_postOrderedCmd(UDP_LINK_HDLC_CMD_SEQ_B, 4U,
                                              l_arg_);
                break;
            }
        }
    }
}
