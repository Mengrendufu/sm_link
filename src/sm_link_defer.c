/* SPDX-License-Identifier: WTFPL */
#include "sm_link_defer.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("sm_link_defer")

void SM_LinkDeferTable_ctor(SM_LinkDeferTable *me,
                            SM_LinkDeferQ *sto, size_t size)
{
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(size == 0U || sto != NULL);
    me->sto = sto;
    me->size = size;
    me->cnt = 0U;
}

bool SM_LinkDeferTable_mount(SM_LinkDeferTable *me,
                             SST_Evt const **qSto, size_t capacity,
                             SM_LinkDeferMount_Match isType)
{
    SM_LinkDeferQ *ep;
    SM_REQUIRE(me != NULL && isType != NULL);
    SM_REQUIRE(qSto != NULL && capacity > 0U);
    if (me->cnt >= me->size) {
        return false;
    }
    ep = &me->sto[me->cnt++];
    SST_EQueue_init(&ep->queue, qSto, capacity);
    ep->isType = isType;
    return true;
}

SM_LinkDeferQ *SM_LinkDeferTable_find(SM_LinkDeferTable *me,
                                      SM_Link_Evt const *evt)
{
    size_t i;
    SM_REQUIRE(me != NULL && evt != NULL);
    for (i = 0U; i < me->cnt; ++i) {
        if (me->sto[i].isType(evt)) {
            return &me->sto[i];
        }
    }
    return NULL;
}
