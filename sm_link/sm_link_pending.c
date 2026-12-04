// SPDX-License-Identifier: WTFPL
#include "sm_link_pending.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("sm_link_pending")

void SM_LinkPendingTable_ctor(SM_LinkPendingTable *me,
                              SM_Link_Evt const **sto, size_t size)
{
    size_t i;
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(size == 0 || sto != NULL);
    me->sto = sto;
    me->size = size;
    for (i = 0; i < size; ++i) {
        sto[i] = NULL;
    }
}

bool SM_LinkPendingTable_enter(SM_LinkPendingTable *me,
                               SM_Link_Evt const *evt)
{
    size_t i;
    size_t freeSlot;
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(evt != NULL);
    freeSlot = me->size;
    for (i = 0U; i < me->size; ++i) {
        SM_Link_Evt const *entry = me->sto[i];

        // contract: the caller guarantees the event is not already pending
        SM_REQUIRE(entry != evt);

        if (entry == NULL && freeSlot == me->size) {
            freeSlot = i;
        }
    }
    if (freeSlot == me->size) {
        return false;
    }
    SM_LINK_EVT_RETAIN(&evt->super);
    me->sto[freeSlot] = evt;
    return true;
}

void SM_LinkPendingTable_retryTraverse(SM_LinkPendingTable *me,
                                       SM_LinkPending_Sink_MsgOps retry,
                                       SM_LinkPending_Sink_MsgOps endDrop)
{
    size_t i;
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(retry != NULL && endDrop != NULL);
    for (i = 0; i < me->size; ++i) {
        SM_Link_Evt const *ended = NULL;
        SM_Link_Evt *retryEvt = NULL;
        SM_Link_Evt *evt = (SM_Link_Evt *)me->sto[i];
        if (evt != NULL) {
            if (evt->msg.retryCtr != 0U) {
                --evt->msg.retryCtr;
            }
            if (evt->msg.retryCtr == 0U) {
                me->sto[i] = NULL;
                if (evt->msg.retryLeft == 0U) {
                    ended = evt;
                } else {
                    --evt->msg.retryLeft;
                    SM_LinkMsg_setInRetry(evt, true);
                    retryEvt = evt;
                }
            }
        }
        if (retryEvt != NULL) {
            retry(retryEvt);
        }
        if (ended != NULL) {
            endDrop(ended);
        }
    }
}

SM_Link_Evt const *SM_LinkPendingTable_match(
    SM_LinkPendingTable *me,
    SM_Link_Evt const *ack,
    IMsgIdentify_Sink_MatchInst match)
{
    SM_Link_Evt const *found = NULL;
    size_t i;
    SM_REQUIRE(me != NULL && match != NULL);
    for (i = 0; i < me->size; ++i) {
        SM_Link_Evt const *entry = me->sto[i];
        if (entry != NULL && match(ack, entry)) {
            me->sto[i] = NULL;
            found = entry;
            break;
        }
    }
    return found;
}
