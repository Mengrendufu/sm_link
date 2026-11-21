/* SPDX-License-Identifier: WTFPL */
#ifndef SM_LINK_DEFER_H_
#define SM_LINK_DEFER_H_

#include <stdbool.h>
#include <stddef.h>
#include "sst.h"
#include "sm_link_evt.h"

#ifdef __cplusplus
extern "C" {
#endif

/* IMount_Match: reports whether evt belongs to this defer
 * endpoint's message type. One mounted queue per deferrable type. */
typedef bool (*SM_LinkDeferMount_Match)(SM_Link_Evt const *evt);

/* A mounted per-type defer endpoint: the queue and its type claim. */
typedef struct {
    SST_EQueue queue;
    SM_LinkDeferMount_Match isType;
} SM_LinkDeferQ;

/* Per-type defer route table; the caller owns the endpoint records.
 * All table operations execute in the owning AO's dispatch context. */
typedef struct {
    SM_LinkDeferQ *sto;
    size_t size;
    size_t cnt;
} SM_LinkDeferTable;

/* IPub_Orchestrator: bind the caller-owned endpoint record array;
 * size counts slots. */
void SM_LinkDeferTable_ctor(SM_LinkDeferTable *me,
                            SM_LinkDeferQ *sto, size_t size);

/* IPub_Orchestrator: fill one bound endpoint slot with caller-owned
 * queue storage and its type predicate. Register after construction
 * and before the owning AO starts; returns false once all bound slots
 * are taken. A message type with no mounted endpoint is never
 * deferred. */
bool SM_LinkDeferTable_mount(SM_LinkDeferTable *me,
                             SST_Evt const **qSto, size_t capacity,
                             SM_LinkDeferMount_Match isType);

/* IPub_Orchestrator: first mounted endpoint claiming evt's type, else NULL. */
SM_LinkDeferQ *SM_LinkDeferTable_find(SM_LinkDeferTable *me,
                                      SM_Link_Evt const *evt);

#ifdef __cplusplus
}
#endif
#endif
