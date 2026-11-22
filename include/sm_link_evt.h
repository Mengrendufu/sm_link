/* SPDX-License-Identifier: WTFPL */
#ifndef SM_LINK_EVT_H_
#define SM_LINK_EVT_H_

#include <stdint.h>
#include "sst.h"

/* Signal semantics are defined by this module; the numeric values are
 * application-owned. Supply "app_signal_config.h" on the include path,
 * assigning distinct SST_Signal constants for these four signals,
 * accounting for any shared signal range with the app's other AOs:
 * SM_LINK_TRAN_MSG_SIG: outgoing message request (SM_Link_Evt, protocol message).
 * SM_LINK_TRAN_DONE_SIG: physical transmission complete (SM_LinkDoneEvt
 * whose ctx carries the completed TX event back to the AO).
 * SM_LINK_RECV_FRAME_SIG: decoded receive frame (SM_Link_Evt, protocol message;
 * ACK frames arrive on the same signal and are split by isAckMsg).
 * SM_LINK_RETRY_TIMEOUT_SIG: service pending retries while idle (SST_Evt suffices).
 */
#include "app_signal_config.h"

enum { SM_LINK_DEFAULT_RETRY_LIFE = 2 };
/* Per-attempt ACK window in RETRY_TIMEOUT ticks. Sized for peer
 * scheduling latency (its inbox/busy/task jitter), not just wire RTT. */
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
