//============================================================================
// Copyright (C) 2026 Sunny Matato
//
// This program is free software. It comes without any warranty, to
// the extent permitted by applicable law. You can redistribute it
// and/or modify it under the terms of the Do What The Fuck You Want
// To Public License, Version 2, as published by Sam Hocevar.
// See http://www.wtfpl.net/ for more details.
//============================================================================
#ifndef BSP_H_
#define BSP_H_

// Board identity and cadence seed resolved through the build-selected
// preset: config/local/bsp_config.h or config/remote/bsp_config.h.
#include "bsp_config.h"

#define BSP_TICKS_PER_SEC 100U

// Board setup, called once before the AOs start. The tick runs from the
// kernel idle hook at BSP_TICKS_PER_SEC.
void BSP_init(void);

#endif // BSP_H_
