/* SPDX-License-Identifier: WTFPL */
#ifndef SM_LINK_EVT_H_
#define SM_LINK_EVT_H_

#include <stdint.h>
#include "sst.h"

/* The linker's closed signal vocabulary; all four are posted to the AO
 * inbox and consumed by its dispatch alone, so fixed constants suffice.
 * SM_LINK_TRAN_MSG_SIG: outgoing message request (SM_Link_Evt,
 * protocol message).
 * SM_LINK_TRAN_DONE_SIG: physical transmission complete (SM_LinkDoneEvt;
 * ctx returns the completed TX event to the AO).
 * SM_LINK_RECV_FRAME_SIG: decoded receive frame (SM_Link_Evt, protocol
 * message; ACK frames arrive on the same signal, split by isAckMsg).
 * SM_LINK_RETRY_TIMEOUT_SIG: retry tick servicing pending-table retries;
 * driven by the linker's embedded retryTimeEvt.
 * An application AO's own signal enum may continue from SM_LINK_MAX_SIG.
 */
enum {
    SM_LINK_TRAN_MSG_SIG = 0,
    SM_LINK_TRAN_DONE_SIG,
    SM_LINK_RECV_FRAME_SIG,
    SM_LINK_RETRY_TIMEOUT_SIG,
    SM_LINK_MAX_SIG
};

/* The application's BSP owns the real time-tick rate BSP_TICKS_PER_SEC
 * (via bsp.h) and the tick driver. sm_link divides that rate down so
 * the embedded retryTimeEvt fires at a fixed 100 Hz cadence. */

enum { SM_LINK_DEFAULT_RETRY_LIFE = 2 };
/* Per-attempt ACK window in RETRY_TIMEOUT ticks, each ~10 ms at the
 * fixed 100 Hz retry cadence. Sized for peer scheduling latency
 * (its inbox/busy/task jitter), not just wire RTT. */
enum { SM_LINK_DEFAULT_RETRY_CTR = 2 };

/* msg points to protocol-defined storage. The linker keeps it alive without
 * interpreting its bytes. TX events themselves must be writable so the linker
 * can update the retry counters and defer-history flag. */
typedef struct {
    SST_Evt super;
    uint8_t retryLeft; /* Remaining resends, not counting the first send. */
    uint8_t retryCtr;  /* Retry ticks left before the next resend. */
    uint8_t deferred;  /* Sequential-defer history: nonzero once the event
                          has waited in a mounted endpoint queue. */
    void const *msg;
} SM_Link_Evt;

/* Backend-supplied TRAN_DONE carrier. The completion sink fills ctx and the
 * signal, then posts it back to the AO, which performs pending-table entry
 * and the send-reference release in its own dispatch context. */
typedef struct {
    SST_Evt super;
    SM_Link_Evt const *ctx;
} SM_LinkDoneEvt;

#endif
