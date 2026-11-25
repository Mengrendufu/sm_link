// SPDX-License-Identifier: WTFPL
#ifndef SVC_SERVICE_H_
#define SVC_SERVICE_H_

#include "sst.h"
#include "sm_linker.h"

// Service AO signals: the application vocabulary continues past the
// linker's closed set.
enum {
    SVC_RECV_SIG = SM_LINK_MAX_SIG, // delivered inbound frame (SM_Link_Evt)
    SVC_BEAT_SIG                    // traffic cadence tick (SST_TimeEvt)
};

enum { SVC_SERVICE_INBOX_LEN = 32 };

// The business AO: the link's traffic pump and result sink. Owns the
// cadence timer that originates pendable CMDs and the dispatch that
// consumes delivered frames; carries no link mechanism.
typedef struct {
    SST_Task super;
    SST_TimeEvt beat;
    uint8_t xferIter;
    uint32_t rnd;          // burst-shape LCG state
    SST_Evt const *inbox[SVC_SERVICE_INBOX_LEN];
} SvcService;

extern SvcService svcService;

void SvcService_ctor(SvcService *me);
void SvcService_start(SvcService *me, SST_TaskPrio prio);
void SvcService_recvFrameProcess(SM_Linker *me, SM_Link_Evt const *frame);

#endif
