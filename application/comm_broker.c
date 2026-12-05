//============================================================================
// SPDX-License-Identifier: WTFPL
#include "sst.h"
#include "sm_port.h"
#include "comm_broker.h"
#include "comm_broker_priv.h"
#include "comm_msg.h"
#include "udp_link.h"
#include "sm_assert.h"
#include "bsp.h"
#include <stdlib.h>

//============================================================================
SM_DEFINE_MODULE("comm_broker")

static CommBroker CommBroker_inst_;
SST_Task * const AO_Broker = &CommBroker_inst_.super;

static SM_Link_Evt retryTick_ = {
    .super = SST_EVT_INITIALIZER(SM_LINK_RETRY_TIMEOUT_SIG)
};

#define COMM_BROKER_RETRY_RATE 100U  // 100 Hz

// helpers ===================================================================
#define COMM_BROKER_TICKS(hz_) ((SST_TCtr)(BSP_TICKS_PER_SEC / (hz_)))

#define COMM_BROKER_RATE_MIN  1U     // 1 Hz
#define COMM_BROKER_RATE_MAX  100U   // 100 Hz
#define COMM_BROKER_RATE_SPAN (COMM_BROKER_RATE_MAX - COMM_BROKER_RATE_MIN + 1U)

static uint32_t rnd_ = BSP_CADENCE_SEED; // preset-selected: peers differ
static void CommBroker_armNext_(CommBroker * const ao) {
    uint32_t const r = (rnd_ = rnd_ * 1103515245U + 12345U);
    uint32_t const hz = COMM_BROKER_RATE_MIN +
                        ((r >> 20) % COMM_BROKER_RATE_SPAN);
    (void)SST_TimeEvt_arm(&ao->timeEvt, COMM_BROKER_TICKS(hz), (SST_TCtr)0);
}

static void CommBroker_routeUdp_(CommBroker * const ao, SST_Evt const * const e) {
    struct CommBrokerEvt const *in = (struct CommBrokerEvt const *)e;
    SM_Link_Evt *out;

    out = SST_NEW(SM_Link_Evt, SM_LINK_TRAN_MSG_SIG);
    out->ctx.linker = &ao->linkerUdp;
    out->ctx.encoder = &ao->encoderHdlcUdp;
    out->msg.raw = in->raw;
    out->msg.characteristics = 0U;

    switch (e->sig) {
        case COMM_BROKER_UDP_PASSTHRU_DATA_SIG: {
            in->raw[1] = (uint8_t)COMM_BROKER_REC_PASSTHRU_DATA;
            break;
        }
        case COMM_BROKER_UDP_PASSTHRU_CMD_SIG: {
            in->raw[1] = (uint8_t)COMM_BROKER_REC_PASSTHRU_CMD;
            break;
        }
        case COMM_BROKER_UDP_ACK_SIG: {
            in->raw[1] = (uint8_t)COMM_BROKER_REC_ACK;
            SM_LinkMsg_setAck(out, true);
            break;
        }
        case COMM_BROKER_UDP_RELIABLE_SIG: {
            in->raw[1] = (uint8_t)COMM_BROKER_REC_RELIABLE;
            SM_LinkMsg_setPendable(out, true);
            out->msg.retryLeft = SM_LINK_DEFAULT_RETRY_LIFE;
            out->msg.retryCtr = 0U;
            break;
        }
        case COMM_BROKER_UDP_RELIABLE_ORDERED_SIG: {
            in->raw[1] = (uint8_t)COMM_BROKER_REC_RELIABLE_ORDERED;
            SM_LinkMsg_setPendable(out, true);
            SM_LinkMsg_setDeferrable(out, true);
            out->msg.retryLeft = SM_LINK_DEFAULT_RETRY_LIFE;
            out->msg.retryCtr = 0U;
            break;
        }
        default: {
            break;
        }
    }

    SM_Hsm_dispatch_(&ao->linkerUdp.hsm, (void const *)&out->super);
}

// SM_Link::IPorts ===========================================================
void SM_Linker_selfPost(SM_Linker *me, void const *evt) {
    CommBrokerRepostEvt *brEvt = SST_NEW(CommBrokerRepostEvt,
                                         COMM_BROKER_LINK_SELF_POST_SIG);
    brEvt->linker = me;
    brEvt->inner = (SM_LinkEvtBase const *)evt;
    SM_LINK_EVT_RETAIN(brEvt->inner);
    SST_Task_post(&CommBroker_inst_.super, &brEvt->super);
}

void SM_Linker_selfRecall(SM_Linker *me, void *eQueue) {
    SST_Evt const *inner = SST_EQueue_get((SST_EQueue *)eQueue);
    CommBrokerRepostEvt *r;

    if (inner == (SST_Evt const *)0) {
        return; // empty is a no-op
    }
    r = SST_NEW(CommBrokerRepostEvt, COMM_BROKER_LINK_SELF_POST_SIG);
    r->linker = me;
    r->inner = (SM_LinkEvtBase const *)inner;
    SST_Task_postLIFO(&CommBroker_inst_.super, &r->super);
}

void SM_Linker_deferFail(SM_Linker *me, SM_Link_Evt const *evt,
                         SM_LinkEQueue const *queue)
{
    (void)me;
    (void)evt;
    (void)queue;
    SM_ERROR("defer queue overflow");
}

void SM_Linker_enterFail(SM_Linker *me, SM_Link_Evt const *evt) {
    (void)me;
    (void)evt;
    SM_ERROR("pending table overflow");
}

void SM_Link_MsgIO_pldGc(SM_Link_Evt const *evt) {
    free((void *)evt->msg.raw);
}

// HSM declaration ===========================================================
// TOP-init
static SM_StatePtr CommBroker_TOP_initial_(SM_Hsm * const me) SM_HSM_RETT;

// active
static SM_RetState CommBroker_active_(SM_Hsm * const me, SST_Evt const * const e) SM_HSM_RETT;
SM_HsmState SM_HSM_ROM CommBroker_active = {
    (SM_StatePtr)SM_HSM_TOP,                // super
    (SM_InitHandler)NULL,                   // init_
    (SM_ActionHandler)NULL,                 // entry_
    (SM_ActionHandler)NULL,                 // exit_
    (SM_StateHandler)&CommBroker_active_    // handler
};

// constructor ===============================================================
static void CommBroker_init(SST_Task * const me, SST_Evt const * const e) {
    (void)me;
    (void)e;
    SM_Linker_init(&CommBroker_inst_.linkerUdp, (void const *)0);
    SM_Hsm_init_(&CommBroker_inst_.sm_hsm_, (SM_InitHandler)&CommBroker_TOP_initial_);
}

static void CommBroker_dispatch(SST_Task * const me, SST_Evt const * const e) {
    (void)me;
    SM_Hsm_dispatch_(&CommBroker_inst_.sm_hsm_, (void const *)e);
}

void CommBroker_ctor(void) {
    SST_Task_ctor(AO_Broker, &CommBroker_init, &CommBroker_dispatch);

    SST_TimeEvt_ctor(&CommBroker_inst_.timeEvt, COMM_BROKER_TIMEOUT_SIG,
                     AO_Broker);
    SST_TimeEvt_ctor(&CommBroker_inst_.retryEvt, COMM_BROKER_RETRY_TIMEOUT_SIG,
                     AO_Broker);

    UdpLink_ctor(&CommBroker_inst_);
}

void CommBroker_start(void) {
    static SST_Evt const *l_queue[128];
    SST_Task_start(AO_Broker, (SST_TaskPrio)1U,
                   l_queue, (uint16_t)ARRAY_NELEM(l_queue),
                   (SST_Evt const *)0);
    UdpLink_start(&CommBroker_inst_);
}

// HSM implementation ========================================================
// TOP-init
static SM_StatePtr CommBroker_TOP_initial_(SM_Hsm * const me) SM_HSM_RETT {
    CommBroker * const ao = container_of(me, CommBroker, sm_hsm_);
    CommBroker_armNext_(ao);
    (void)SST_TimeEvt_arm(&ao->retryEvt,
                          BSP_TICKS_PER_SEC / 100U,
                          BSP_TICKS_PER_SEC / 100U);
    return _SM_INIT(&CommBroker_active);
}

// active
static SM_RetState CommBroker_active_(SM_Hsm * const me, SST_Evt const * const e) SM_HSM_RETT {
    CommBroker * const ao = container_of(me, CommBroker, sm_hsm_);
    switch (e->sig) {
        case COMM_BROKER_TIMEOUT_SIG: {
            CommBroker_armNext_(ao);
            Comm_UdpHdlcMsg_demoPost();   // demo traffic source
            return _SM_HANDLED();
        }
        case COMM_BROKER_RETRY_TIMEOUT_SIG: {
            SM_Hsm_dispatch_(&ao->linkerUdp.hsm, (void const *)&retryTick_.super);
            return _SM_HANDLED();
        }
        case COMM_BROKER_LINK_SELF_POST_SIG: {
            CommBrokerRepostEvt const *brEvt = (CommBrokerRepostEvt const *)e;
            SM_Hsm_dispatch_(&brEvt->linker->hsm, (void const *)brEvt->inner);
            SM_LINK_EVT_RELEASE(brEvt->inner);
            return _SM_HANDLED();
        }
        case COMM_BROKER_RECV_UDP_HDLC_MSG_SIG: {
            CommBrokerRepostEvt const *brEvt =
                (CommBrokerRepostEvt const *)e;
            SM_Link_Evt const *frame =
                (SM_Link_Evt const *)brEvt->inner;
            SM_Hsm_dispatch_(&brEvt->linker->hsm, (void const *)brEvt->inner);
            free((void *)frame->msg.raw);
            SM_LINK_EVT_RELEASE(brEvt->inner);
            return _SM_HANDLED();
        }
        case COMM_BROKER_UDP_PASSTHRU_DATA_SIG:
        case COMM_BROKER_UDP_PASSTHRU_CMD_SIG:
        case COMM_BROKER_UDP_RELIABLE_SIG:
        case COMM_BROKER_UDP_RELIABLE_ORDERED_SIG:
        case COMM_BROKER_UDP_ACK_SIG: {
            CommBroker_routeUdp_(ao, e);
            return _SM_HANDLED();
        }
        default: {
            return _SM_SUPER();
        }
    }
}
