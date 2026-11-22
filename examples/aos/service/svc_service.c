/* SPDX-License-Identifier: WTFPL */
#include "svc_service.h"
#include <stdio.h>
#include "bsp.h"
#include "svc_carrier.h"
#include "svc_link.h"
#include "svc_msg.h"
#include "sm_linker.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("svc_service")

SvcService svcService;

static void SvcService_init_(SST_Task *task, SST_Evt const *e);
static void SvcService_dispatch_(SST_Task *task, SST_Evt const *e);

void SvcService_ctor(SvcService *me) {
    SM_REQUIRE(me != NULL);
    me->xferIter = 0U;
    me->rnd = 0x9E3779B9U; /* fixed seed: both peers mirror the burst shape */
    SST_TimeEvt_ctor(&me->beat, SVC_BEAT_SIG, &me->super);
    SST_Task_ctor(&me->super, SvcService_init_, SvcService_dispatch_);
}

void SvcService_start(SvcService *me, SST_TaskPrio prio) {
    SM_REQUIRE(me != NULL);
    SST_Task_start(&me->super, prio, me->inbox,
                   (SST_QCtr)SVC_SERVICE_INBOX_LEN, NULL);
}

/* ---- business dispatch ---------------------------------------------- */

static void SvcService_init_(SST_Task *task, SST_Evt const *e) {
    SvcService *me = (SvcService *)task;
    (void)e;
    /* the first one-shot beat; dispatch re-arms each randomized cadence */
    SST_TimeEvt_arm(&me->beat, (SST_TCtr)BSP_TICKS_PER_SEC, 0U);
}

static void SvcService_dispatch_(SST_Task *task, SST_Evt const *e) {
    SvcService *me = (SvcService *)task;
    switch (e->sig) {
        case SVC_BEAT_SIG: {
            uint8_t burst;
            uint8_t urgN;
            me->rnd = me->rnd * 1103515245U + 12345U;
            burst = (uint8_t)(1U + ((me->rnd >> 16) % 6U)); /* 1..6 CMDs */
            urgN = (uint8_t)((me->rnd >> 8) % 5U);           /* 0..4 URGs */
            printf("svc: burst %u+%u\n", (unsigned)burst, (unsigned)urgN);
            while (burst-- != 0U) {
                SvcCarrier * const c = svcCarrier_new();
                uint8_t const data[2] = { me->xferIter, 0xA5U };
                SM_ALLEGE(SvcMsg_build(c->raw, sizeof c->raw, SVC_MSG_CMD,
                                       me->xferIter, data, sizeof data));
                ++me->xferIter;
                SM_Linker_msgMount(&c->evt, c->raw);
                c->evt.super.sig = SM_LINK_TRAN_MSG_SIG;
                /* The post transfers this AO's carrier reference to the
                 * link inbox. */
                SST_Task_post(&svcLink.linker.super, &c->evt.super);
            }
            /* URGs chase the CMDs: posted last and unserialized, their
             * DONEs race a table already claimed by this burst. */
            while (urgN-- != 0U) {
                SvcCarrier * const u = svcCarrier_new();
                uint8_t const d[2] = { me->xferIter, 0x5AU };
                SM_ALLEGE(SvcMsg_build(u->raw, sizeof u->raw,
                                       SVC_MSG_URG, me->xferIter,
                                       d, sizeof d));
                ++me->xferIter;
                SM_Linker_msgMount(&u->evt, u->raw);
                u->evt.super.sig = SM_LINK_TRAN_MSG_SIG;
                SST_Task_post(&svcLink.linker.super, &u->evt.super);
            }
            /* Randomized one-shot cadence, ~100-600 ms, keeps defer and
             * retry under irregular pressure. */
            SST_TimeEvt_arm(&me->beat,
                            (SST_TCtr)(10U + ((me->rnd >> 20) % 51U)), 0U);
            break;
        }
        case SVC_RECV_SIG: {
            SM_Link_Evt const *rx = SST_EVT_DOWNCAST(SM_Link_Evt, e);
            uint8_t dlen = 0U;
            uint8_t const *d = SvcMsg_dataOf(rx->msg, &dlen);
            printf("svc: recv type=%u xfer=%u dataLen=%u data0=%02x\n",
                   (unsigned)SvcMsg_typeOf(rx->msg),
                   (unsigned)SvcMsg_xferOf(rx->msg), (unsigned)dlen,
                   d != NULL && dlen != 0U ? (unsigned)d[0] : 0U);
            break;
        }
        default:
            break;
    }
}

/* ---- process policy ports (one implementation per image) ------------ */

/* IPort_FrameProcess: deliver inbound non-ACK frames to this AO; the
 * post adds this AO's queue reference while the linker's dispatch
 * reference ends with this call. */
void SM_Linker_recvFrameProcess(SM_Linker *me, SM_Link_Evt const *frame) {
    (void)me;
    ((SM_Link_Evt *)frame)->super.sig = SVC_RECV_SIG;
    SST_Task_post(&svcService.super, &frame->super);
}

/* IPort_FailContract: a mounted endpoint queue overflowed. This image
 * observes and drops — the linker reclaims the msg after return. */
void SM_Linker_deferFail(SM_Linker *me, SM_Link_Evt const *evt,
                         SST_EQueue const *queue)
{
    (void)me;
    (void)queue;
    printf("svc: deferFail type=%u xfer=%u\n",
           (unsigned)SvcMsg_typeOf(evt->msg),
           (unsigned)SvcMsg_xferOf(evt->msg));
}

/* IPort_FailContract: pending table full on a completed pendable send.
 * This image observes and ends the transfer untracked. */
void SM_Linker_enterFail(SM_Linker *me, SM_Link_Evt const *evt) {
    (void)me;
    printf("svc: enterFail type=%u xfer=%u\n",
           (unsigned)SvcMsg_typeOf(evt->msg),
           (unsigned)SvcMsg_xferOf(evt->msg));
}
