//============================================================================
// SPDX-License-Identifier: WTFPL
#ifndef COMM_MSG_H_
#define COMM_MSG_H_

//============================================================================
#include <stdint.h>

//============================================================================
enum UdpLinkMsgIds {
    // pass through data msg
    UDP_LINK_HDLC_DATA_A,    // REC_PASSTHRU_DATA
    UDP_LINK_HDLC_DATA_B,    // REC_PASSTHRU_DATA

    // pass through command msg
    UDP_LINK_HDLC_CMD_PT_A,  // REC_PASSTHRU_CMD
    UDP_LINK_HDLC_CMD_PT_B,  // REC_PASSTHRU_CMD
    UDP_LINK_HDLC_CMD_PT_C,  // REC_PASSTHRU_CMD

    UDP_LINK_HDLC_MSG_IDS_RELIABLE_START_,

    // reliable not ordered command msg
    UDP_LINK_HDLC_CMD_REL_A, // REC_RELIABLE
    UDP_LINK_HDLC_CMD_REL_B, // REC_RELIABLE
    UDP_LINK_HDLC_CMD_REL_C, // REC_RELIABLE

    // reliable and ordered command msg
    UDP_LINK_HDLC_CMD_SEQ_A, // REC_RELIABLE_ORDERED
    UDP_LINK_HDLC_CMD_SEQ_B,  // REC_RELIABLE_ORDERED

    UDP_LINK_HDLC_MSG_IDS_RELIABLE_END_,

    UDP_LINK_HDLC_MAX_MSG_ID
};

//============================================================================
// Wire body layouts, by record class:
//   data     Seq|RecID|Len|type|data[dataLen]                 len 4+dataLen
//   ptcmd    Seq|RecID|Len|cmdSig|cmdData[cmdDataLen]      len 4+cmdDataLen
//   reliable Seq|RecID|Len|cmdSeq|cmdSig|cmdData[len]      len 5+cmdDataLen
// RecID and Seq are filled by the broker/linker; msgSeq and the payload here.
void UdpLinkHdlcMsg_postData(uint8_t type, uint8_t dataLen, uint8_t *data);
void UdpLinkHdlcMsg_postPassthruCmd(uint8_t cmdSig, uint8_t cmdDataLen,
                                    uint8_t *data);
void UdpLinkHdlcMsg_postReliableCmd(uint8_t cmdSig, uint8_t cmdDataLen,
                                    uint8_t *data);
void UdpLinkHdlcMsg_postOrderedCmd(uint8_t cmdSig, uint8_t cmdDataLen,
                                   uint8_t *data);

// Demo source: emit one message of the test set, picked pseudo-randomly.
void Comm_UdpHdlcMsg_demoPost(void);

#endif // COMM_MSG_H_
