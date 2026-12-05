//============================================================================
// SPDX-License-Identifier: WTFPL
#ifndef BSP_CONFIG_H
#define BSP_CONFIG_H

//============================================================================
// Link endpoint identity for this board image.
#define BSP_LOCAL_ADDR  "10.0.0.2"
#define BSP_LOCAL_PORT  9002
#define BSP_REMOTE_ADDR "10.0.0.1"
#define BSP_REMOTE_PORT 9001

// Cadence seed: the two presets differ so the peer bursts do not line up.
#define BSP_CADENCE_SEED 0x85EBCA6BU

#endif // BSP_CONFIG_H
