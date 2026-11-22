/* SPDX-License-Identifier: WTFPL */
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
    SVC_LINK_INBOX_LEN = 16,
    SVC_LINK_GEN_DEFER_LEN = 16,
    SVC_LINK_PENDING_LEN = 4,
    SVC_LINK_DEFER_EP_NUM = 1,
    SVC_LINK_CMD_DEFER_LEN = 4,
    /* 2 flags + worst-case escaped 3+32 body */
    SVC_LINK_WIRE_CAP = 2U + 2U * 35U
};

/* The link AO: a dialect-blind communication machine mounted with the
 * process protocol semantics and the UDP/HDLC transport mechanism.
 * Everything after the linker hsm is link-instance state; the runtime
 * contract with the rest of the process is SST events only. */
typedef struct {
    SM_Linker linker;          /* AO shell + link HSM instance state */
    HdlcEncoder encoder;
    HdlcDecoder decoder;
    HdlcEncoderFrameSink txFrame;
    SM_LinkDoneEvt doneEvt;    /* one outstanding send per carrier */
    HdlcFramingVtbl const *framing;
    int sock;
    struct sockaddr_in peer;
    pthread_t rxThread;
    uint8_t wire[SVC_LINK_WIRE_CAP];
    size_t wireLen;
    bool encoding;             /* notify flag, AO dispatch context only */
    /* instance-bound link storage */
    SST_Evt const *inbox[SVC_LINK_INBOX_LEN];
    SST_Evt const *genDefer[SVC_LINK_GEN_DEFER_LEN];
    SM_Link_Evt const *pendingSto[SVC_LINK_PENDING_LEN];
    SM_LinkDeferQ deferEpSto[SVC_LINK_DEFER_EP_NUM];
    SST_Evt const *cmdDeferSto[SVC_LINK_CMD_DEFER_LEN];
} SvcLink;

/* The one link instance of this process image. */
extern SvcLink svcLink;

void SvcLink_ctor(SvcLink *me, HdlcFramingVtbl const *framing);
/* Bind socket, spawn the receive pump, start the AO task. */
void SvcLink_start(SvcLink *me, SST_TaskPrio prio);

#endif
