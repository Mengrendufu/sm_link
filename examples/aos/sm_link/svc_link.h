// SPDX-License-Identifier: WTFPL
#ifndef SVC_LINK_H_
#define SVC_LINK_H_

#include <stddef.h>
#include <stdint.h>
#include <pthread.h>
#include <netinet/in.h>
#include "sm_linker.h"
#include "hdlc_encoder.h"
#include "hdlc_decoder.h"
#include "hdlc_framing.h"

enum {
    SVC_LINK_INBOX_LEN = 64,
    SVC_LINK_GEN_DEFER_LEN = 32,
    SVC_LINK_PENDING_LEN = 4,
    SVC_LINK_DEFER_EP_NUM = 1,
    SVC_LINK_CMD_DEFER_LEN = 4,
    // 2 flags + worst-case escaped 3+32 body
    SVC_LINK_WIRE_CAP = 2U + 2U * 35U
};

// Single-link host AO; only the host owns an inbox and retry timer.
typedef struct {
    SST_Task super;
    SST_TimeEvt retryTimeEvt;
    SM_Linker linker;
    HdlcEncoder encoder;
    HdlcDecoder decoder;
    HdlcEncoderFrameSink txFrame;
    SM_LinkDoneEvt doneEvt;    // one outstanding send per carrier
    HdlcFramingVtbl const *framing;
    int sock;
    struct sockaddr_in peer;
    pthread_t rxThread;
    uint8_t wire[SVC_LINK_WIRE_CAP];
    size_t wireLen;
    bool encoding;             // notify flag, AO dispatch context only
    // instance-bound link storage
    SST_Evt const *inbox[SVC_LINK_INBOX_LEN];
    SST_Evt const *genDefer[SVC_LINK_GEN_DEFER_LEN];
    SM_Link_Evt const *pendingSto[SVC_LINK_PENDING_LEN];
    SM_LinkDeferQ deferEpSto[SVC_LINK_DEFER_EP_NUM];
    SST_Evt const *cmdDeferSto[SVC_LINK_CMD_DEFER_LEN];
} SvcLink;

// The one link instance of this process image.
extern SvcLink svcLink;

void SvcLink_ctor(SvcLink *me, HdlcFramingVtbl const *framing);
void SvcLink_post(SvcLink *me, SM_Link_Evt *evt);
// Bind socket, spawn the receive pump, start the AO task.
void SvcLink_start(SvcLink *me, SST_TaskPrio prio);

#endif
