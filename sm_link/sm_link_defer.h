//============================================================================
// Copyright (C) 2026 Sunny Matato
//
// This program is free software. It comes without any warranty, to
// the extent permitted by applicable law. You can redistribute it
// and/or modify it under the terms of the Do What The Fuck You Want
// To Public License, Version 2, as published by Sam Hocevar.
// See http://www.wtfpl.net/ for more details.
//============================================================================
#ifndef SM_LINK_DEFER_H_
#define SM_LINK_DEFER_H_

//============================================================================
#include <stdbool.h>
#include <stddef.h>
#include "sm_link_evt.h"

// IMount ====================================================================
typedef bool (*SM_Link_IsDeferType)(SM_Link_Evt const *evt);

//============================================================================
// defer queue of specific deferrable msg
typedef struct {
    SM_LinkEQueue queue;
    SM_Link_IsDeferType isDeferType; // mounted when constructed
    SM_Link_Evt const *front; // Non-owning; current TX or recalled successor.
} SM_LinkDeferQ;

// aggregation table of defer queue
typedef struct {
    SM_LinkDeferQ *sto;
    size_t size;
    size_t cnt;
} SM_LinkDeferTable;

// IPub ======================================================================
void SM_LinkDeferTable_ctor(SM_LinkDeferTable *me,
                            SM_LinkDeferQ *sto, size_t size);

bool SM_LinkDeferTable_mount(SM_LinkDeferTable *me,
                             SM_LinkEvtBase const **qSto, size_t capacity,
                             SM_Link_IsDeferType isDeferType);

SM_LinkDeferQ *SM_LinkDeferTable_find(SM_LinkDeferTable *me,
                                      SM_Link_Evt const *evt);

#endif // SM_LINK_DEFER_H_
