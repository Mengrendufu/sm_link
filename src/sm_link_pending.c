/* SPDX-License-Identifier: WTFPL */
#include "sm_link_pending.h"
#include "sm_link_msg.h"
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
    bool entered = false;
    bool duplicate = false;
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(evt != NULL);
    (void)SST_newRef(&evt->super);
    for (i = 0U; i < me->size; ++i) {
        if (me->sto[i] == evt) {
            duplicate = true;
            break;
        }
        if (me->sto[i] == NULL) {
            me->sto[i] = evt;
            entered = true;
            break;
        }
    }
    /* A live table entry may never re-enter; callers must not report a
     * transfer as freshly completed while it is still tracked. */
    SM_REQUIRE(!duplicate);
    if (!entered) {
        SST_gc(&evt->super);
    }
    return entered;
}

void SM_LinkPendingTable_retryTraverse(SM_LinkPendingTable *me,
                                       SM_Linker *linker,
                                       SM_LinkPendingSink_MsgOps retry,
                                       SM_LinkPendingSink_MsgOps endDrop)
{
    size_t i;
    SM_REQUIRE(me != NULL && linker != NULL);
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
            retry(linker, retryEvt);
        }
        if (ended != NULL) {
            endDrop(linker, ended);
        }
    }
}

SM_Link_Evt const *SM_LinkPendingTable_match(
    SM_LinkPendingTable *me,
    SM_Link_Evt const *key,
    SM_LinkPendingSink_MsgMatch match)
{
    SM_Link_Evt const *found = NULL;
    size_t i;
    SM_REQUIRE(me != NULL && match != NULL);
    for (i = 0; i < me->size; ++i) {
        SM_Link_Evt const *entry = me->sto[i];
        if (entry != NULL && match(entry, key)) {
            me->sto[i] = NULL;
            found = entry;
            break;
        }
    }
    return found;
}
