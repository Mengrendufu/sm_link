# sm_link

This repository is an application, not a reusable component: one process
image that talks to a mirrored peer over UDP/HDLC. `sm_link/` is the
passive Linker HSM, built as its own library because the link is what this
application is about. `ports/` is the project's port panel: `sm_port.h`
adapts the HSM's `container_of` need and `sm_link_port.h` maps the
linker's port surface onto SST. `application/` holds the wire format, the
two AOs and the composition root. `bsp/` holds the board
preset, the tick driver and the process-wide fault hooks. The kernel (`sm_sst`) and the codec
(`sm_hdlc`) are pinned under `3rd_party/` as submodules; no port is
bundled here.

## Behavior Ownership

`SM_Linker` uses `active -> transIdle / transBusy` with caller-owned
storage for its generic defer queue, PendingTable and DeferTable.
It owns no task, inbox or timer. The host AO initializes and dispatches
the HSM, drives the retry timer and implements `SM_Linker_selfPost()`
and `SM_Linker_selfRecall()` without dispatching the HSM inline.
The application mounts `recvProcess` for non-ACK frame delivery,
`trigSending` for TX, `makeAck` for ACK creation, and `instMatch` for
ACK pairing. HDLC instances and drivers belong to the application.
`SM_Linker_deferFail()`, `SM_Linker_enterFail()` and
`SM_Link_MsgIO_pldGc()` remain application ports.

`ports/sm_link_port.h` maps that surface onto the SST kernel:
`SST_EQueue_enFIFO/enLIFO` for the queue operations, `queue->frontEvt` for
the peek, and `SST_Evt_refCtr_inc_`/`SST_Evt_gc` for reference counting.
Static (non-pooled) events keep the no-op contract: the retain wrapper
skips them, matching SST's own `poolId == 0` rule.
An AO inbox must have room for both `SST_Task_post()` and a non-empty
`SST_Task_recall()`; overflow is a contract violation, not a recoverable refusal.
While busy, the linker appends TX input to its generic defer queue.
Retries, events carrying sequential-defer history
(`SM_LinkMsg_isDeferred()`) and ACKs insert at the pop end via
`SST_EQueue_enterLIFO()` so the next recall returns them first; other
events append FIFO. On `TRAN_DONE` the linker returns to idle after
recalling at most one event: the endpoint successor if ready, otherwise
one generic-deferred event.
Each per-type endpoint tracks a non-owning `front` pointer from the first
send through ACK wait and retries. Other events claimed by that endpoint
wait in its FIFO. When `front` ends (including a failed pending insert),
the linker reserves the waiting head as the new `front` before recalling
it, so a later arrival cannot overtake it. Types without an endpoint
do not wait on this gate. Defer endpoints
are registered with `SM_Linker_mountDeferQ()` after ctor and before
`SM_Linker_init`, each binding caller-owned queue storage and an
`SM_Link_IsDeferType` predicate. The deferrable bit enables endpoint
lookup and must stay stable along with the matching endpoint during a
transfer. A message with no matching endpoint can still use the generic
busy queue. Defer operations return
their result like QPC's `QActive_defer`. A full generic busy queue
violates its capacity contract and asserts. With assertions disabled,
the dropped event is finalized so it cannot leave a stale `front`.
A full mounted endpoint
queue is reported through the `SM_Linker_deferFail` port — the linker
then reclaims the event's msg segment, and the overflow policy is
application-owned.

## Event Contracts

The four `SM_LINK_*` signals in `sm_link_evt.h` are fixed constants —
a closed vocabulary consumed only by the linker's own dispatch. The
application continues its own signal enum from `SM_LINK_MAX_SIG`.

`SM_Link_Evt.msg.raw` points to opaque, protocol-defined message storage. The
linker keeps that pointer and the object alive without interpreting its bytes.
The selected protocol owns the frame topology, message size, payload view,
sequence fields and ACK layout. The producer stamps ACK, pendable and
deferrable bits before posting. The generic busy queue does not filter
messages by type. The protocol's sequence update
helper writes the caller-supplied attempt sequence to writable, unpublished
storage; it does not allocate a sequence value.

- `TRAN_MSG` / `RECV_FRAME`: the producer initializes `msg.raw`, the retry
  counters and classification bits before setting the signal and `ctx.linker`
  and publishing the event. The example does message initialization in
  `SvcMsg_prepare()`.
  The ACK factory returns an initialized non-pendable `TRAN_MSG` with
  the ACK bit and valid TX routing context.
- `TRAN_DONE` uses `SM_LinkDoneEvt` with the destination in `ctxLinker`
  and completed request in `ctx`. In the single-link example the host
  dispatches its `RETRY_TIMEOUT` directly to its only Linker.

Publish message-bearing events via `&evt.super` without overwriting SST pool
metadata. A post transfers the publisher's event reference to the recipient
queue — do not `SST_gc` after posting. Defer, pending and retries use the
same event and immutable frame
body. The carrier keeps its body alive. Do not repost or reinitialize a TX
event yourself while it belongs to this transfer.

The event and its `msg` are two separate storage segments with separate
reclamation paths. `SST_gc` always manages the event reference; transfer-end
release points (send-path completion, ACK detach, exhausted drop, ACK
factory reference) additionally call `SM_Link_MsgIO_pldGc()` immediately
before the paired `SST_gc`. `SM_Link_MsgIO_pldGc` owns only the msg segment:
non-final calls are no-ops (pooled implementations may test `refCtr <= 1`),
and when the msg shares the event's allocated block the port is a no-op and
the block's reclamation covers both. Mid-life reference balancing
(defer/recall, inbox drop, table-entry rollback) uses `SST_gc` alone and
never touches the msg segment. RX-side `msg` storage stays with the
receive-path owner; it is not released through `SM_Link_MsgIO_pldGc`. The
encoder's frame borrow is an exclusive read-only lease per attempt: it
alone reads the body until READY, then custody returns to the link-side
reference chain (send path, then PendingTable for pendable messages). Its
GC performs bookkeeping only and never releases the msg segment; retries
re-borrow the same immutable body under a fresh Seq.

PendingTable uses a caller-supplied array of `SM_Link_Evt const *` slots.
Each occupied slot holds one retained event reference, not the raw body or
separately allocated retry metadata. TX events must be writable: the AO
uses `retryCtr` for the interval and decrements `retryLeft` only when
it hands a retry to the sender. The default budget is two resends,
not counting the first send.

Call `SM_Linker_ctor(me, deferSto, deferSize)` to bind the mandatory
busy-defer queue. Construct the facility members on the public fields:
`SM_LinkPendingTable_ctor(&me->pendingTbl, ...)` and
`SM_LinkDeferTable_ctor(&me->deferTbl, ...)` (either may bind zero slots).
Sizes count pointer slots; keep storage alive for the linker's lifetime.
Bind the instance callbacks and call `SM_Linker_init(me, NULL)`.
Post to the host AO; it dispatches serially with
`SM_Hsm_dispatch_(&me->hsm, evt)`. Start event producers only after
initialization. No allocation, cancellation or reconfiguration API is
introduced.

An ACK detaches and releases the table reference. A retry detaches that
reference and reposts the event to the AO inbox, where it re-enters
ordinary `TRAN_MSG` scheduling like any other message.

The send hook accepts one owned TX event reference, the attempt Seq and
a completion sink. The backend calls the sink once after both Encoder READY
and physical output completion, while the event is still valid, supplying
a caller-owned `SM_LinkDoneEvt` carrier (one outstanding send per carrier).
The sink consumes the send reference and returns the event to the AO as
`TRAN_DONE` payload through `done->ctx`; the AO performs pending entry
and releases the send reference in its own dispatch context, calling
`SM_Link_MsgIO_pldGc()` before `SST_gc()` so the protocol can
reclaim the msg segment at the transfer's end. Where encoder GC releases
the frame's reference earlier, the backend needs its own reference through
physical completion.
The ACK factory transfers one owned, new, non-pendable TRAN_MSG event.
The linker posts it normally; the post transfers the factory reference
to the inbox.

## Agreed Retry Policy

After each physical send completes, the completion sink registers a
reliable message in PendingTable. Do not reserve an entry before sending
or buffer unmatched ACKs: an ACK processed while the message is off the
table (including during a retry) is treated as lost. Serialize
registration with the AO's ACK lookup and timeout scan; the `TRAN_DONE`
payload carries the completed TX back, so registration runs in AO dispatch
context. `TRAN_DONE` also tells the AO that the send path can accept
another message. Encoder GC is a separate lifetime concern.

The example host's `retryTimeEvt` posts `SM_LINK_RETRY_TIMEOUT_SIG`
every `BSP_TICKS_PER_SEC / 100` BSP ticks; the application's `bsp.h`
supplies `BSP_TICKS_PER_SEC` and the division pins the retry service to
a fixed 100 Hz whatever the real tick rate. After each send
completes, the linker reloads `retryCtr`
to `SM_LINK_DEFAULT_RETRY_CTR`.
Each tick advances the countdown for all pending entries in both idle
and busy. Once it reaches zero, the linker releases exhausted entries and
reposts every due retry to the inbox. The countdown measures
processed ticks, not elapsed time since completion; there is no
separate lifetime counter. Retrying may deliver duplicates. If the table is full at
completion, the message is not tracked for retries. The linker does not
report per-message completion results to the application.

## Draft Limits

Each link instance uses one
8-bit transmit counter for all frame categories. Each transmission attempt,
including a retry, takes the next sequence value in send order (255 wraps
to 0). Packet Seq is not a transfer ID; ACK matching across retries must
not depend on the per-attempt Seq. The send hook receives the assigned Seq
and must present it to the encoder without modifying the published body.
The example HDLC adapter borrows exactly the protocol-defined send buffer it
is given.

Reference TransferID policy: when building a message that
requires an ACK, assign a one-byte TransferID and write it into the wire
payload before publishing the event. Subsequent sends and retries reuse
that ID without modifying the payload. The ACK echoes the same ID in its
payload; the ACK policy reads the key without modifying either frame.

`SM_LinkPendingTable_retryTraverse()` decrements retry counters and
detaches each countdown-expired entry, reporting retries-left entries
and exhausted entries to two caller-supplied `SM_LinkPending_Sink_MsgOps`
sinks after detaching; all table operations run in the owning AO's dispatch
context. The linker passes its inbox repost
for retries and its internal drop-ended teardown for exhausted entries; the
latter recalls one deferred event when a mounted endpoint claims its
type, then reclaims the msg segment via
`SM_Link_MsgIO_pldGc()` and releases the retained reference. The ACK-match
end path uses the same helper.
`SM_LinkPendingTable_match()` is a core-owned scan: it detaches and
returns the first entry the mounted `IMsgIdentify_Sink_MatchInst`
comparator accepts. It calls the comparator as `(ack, pending)`. The
example matches on TransferID, not the per-attempt Seq. PendingTable
itself does not parse the wire layout.

The core does not prescribe ACK wire layout, peer/session/ID reuse or
hardware backpressure.

Ordering/deduplication remain optional. Sender gating alone cannot guarantee
remote order after abandonment or delayed copies. Abandoning a transfer does
not prove non-delivery. HDLC Seq is not implicitly a TransferID. Receive-carrier lifetime
remains with the application's event owner.

## Peer Services

`application/` builds two equal-status control-module images that exchange
pendable commands over UDP/HDLC, exercising ACK, pending, retry and defer
in both directions at once. Layout: `application/svc_link.c` is the host AO
(one Linker HSM, one retry timer, codec
instances, UDP socket, receive-pump side thread, `trigMsgSending`
backend); `application/svc_service.c` is the business AO (a cadence timer
originating CMDs, the inbound delivery sink, and the process's
`deferFail`, `enterFail` policies); `application/proto/` is the process
coupling surface (wire layout `Seq | RecID | Len | type | xferId | data`, the
message classification, ACK hooks and pooled carrier);
`bsp/config/{local,remote}/bsp_config.h` holds the two mirrored endpoint
identities and cadence seeds selected at configure time.

Each build tree produces one image through the `SVC_PRESET` board preset:

```sh
cmake -S . -B build-local  -DSVC_PRESET=local
cmake --build build-local
cmake -S . -B build-remote -DSVC_PRESET=remote
cmake --build build-remote
```

`local` binds 10.0.0.1:9001 with peer 10.0.0.2:9002; `remote` mirrors it.
Both images are named `service` at the top of their build tree.

This repository pins its two dependencies, so clone recursively:

```sh
git submodule update --init --recursive
```

`3rd_party/sst` carries its own `3rd_party/sm_hsm` submodule, referenced
from that repository's `.gitmodules` over SSH, so pulling it needs SSH
access. The FreeRTOS and CMSIS submodules `sm_sst` also declares stay
uninitialized because this application builds only the kernel's core units
and the POSIX port. `SM_LINK_SST_DIR` and `SM_LINK_HDLC_DIR` override the
`3rd_party/` defaults.

The intended link is two network namespaces over a veth pair so `tc
netem` impairs only the lab path. `scripts/netlab.sh` wraps the
topology: `up` creates namespaces/addresses, `impair "loss 30%"` attaches
netem per egress (second argument impairs the other direction, enabling
asymmetric cases), `heal` clears qdiscs, `run <localBin> <remoteBin>`
execs both peers, `down` tears down. It needs root for the netns
operations; a rootless run works inside `unshare -Urmn` with the same
subcommands.

Each service emits randomized bursts at a ~100-600 ms cadence
(deterministic LCG seed, mirrored on both peers): 1-6 pendable CMDs
followed by 0-4 pendable URGs. The peer ACKs each pendable frame and
delivers it to its service AO, which prints the received type/xferId.
The two pendable classes exercise different link paths: CMD is mounted
on a defer endpoint, so bursts drive same-type CMDs into that endpoint
and report `deferFail` overflow; URG has no endpoint, so concurrent
URG transfers enter the pending table directly and report `enterFail`
when its DONE finds all four slots claimed. Under loss the pending
table, retries and retry-exhaustion drops all exercise visibly.
Under loss, retries re-send the frame after `TRAN_DONE` tracked it in the
pending table; a lost ACK produces a retransmitted frame, so receivers may
log duplicate xferIds — duplicates are expected, the link guarantees
delivery effort, not dedup or order.

## SST Port Mapping

`ports/sm_link_port.h` is the only file that names SST. It fixes
`SM_LinkEvtBase` to `SST_Evt` and `SM_LinkEQueue` to `SST_EQueue`, then maps
the linker's internal port surface onto the kernel:

| Operation | SST mapping |
| --- | --- |
| `SM_LINK_EVT_SIG(evt)` / `SM_LINK_EVT_SET_SIG(evt, sig)` | `evt->sig` |
| `SM_LINK_EVT_RETAIN(evt)` / `SM_LINK_EVT_RELEASE(evt)` | `SST_Evt_refCtr_inc_` for pooled events and a no-op for static ones; `SST_Evt_gc` |
| `SM_LINK_QUEUE_INIT(queue, storage, size)` | `SST_EQueue_init` over caller-owned `SST_Evt const *` slots |
| `SM_LINK_QUEUE_PEEK(queue)` | `queue->frontEvt`, the event recall would move next |
| `SM_LINK_QUEUE_ENTER_FIFO(queue, evt)` / `SM_LINK_QUEUE_ENTER_LIFO(queue, evt)` | `SST_EQueue_enFIFO` / `SST_EQueue_enLIFO`; both retain one reference on success and return `false` when full |

`SST_EQueue_init()` takes a 16-bit length, so every capacity the
application binds must fit `SST_EQUEUE_CTR_SIZE`; `application/sst_config.h`
picks one byte. RETAIN/RELEASE cover the event reference only; payload
reclamation stays with `SM_Link_MsgIO_pldGc()`.

`SM_Linker_selfPost` and `SM_Linker_selfRecall` remain application ports.
Posting must keep the event alive until dispatch, including when the caller
drops its detached pending reference after posting. Recall moves one event
from the defer queue to the front of the host inbox and transfers the queue
reference; an empty queue is a no-op. Neither operation dispatches the HSM
inline.

## Static Checks

Use strict compiler `-fsyntax-only` and compile-only `-fanalyzer`, including
disabled-assertion configurations. Include `sm_link`, `ports`,
`application/proto`, `application`, `bsp` and the selected
`bsp/config/<preset>`, plus sm_sst's `include` and `ports/posix`.

The kernel is initialized once through `SST_Kernel_init()`. `SST_Kernel_run()`
releases the parked AO threads and then calls the application's
`SST_Kernel_onStart()` and `SST_Kernel_onIdle()` in its idle loop. Workers
live until process exit. Do not post to an AO before its synchronous init
has finished. `SST_EQueue_init()` takes caller-owned event pointer storage.
`SST_EQueue_enFIFO(queue, evt)` appends without requiring a task.
`SST_Task_recall(task, queue)` inserts the defer queue's pop end at the AO
inbox front and returns false only when the queue is empty. Deferring a
pooled event retains a separate reference before dispatch releases its own;
on recall the inbox retains one before the queue releases its own. The AO
releases the inbox reference via `SST_GC()` after dispatch.

`application/sst_config.h` is the single configuration for the image. It must
agree across the kernel, the linker and both AOs because `SST_EVT_POOL_NUM`
changes the layout of `SST_Evt`. It selects one pooled event pool; `main.c`
registers `SST_MPOOL_EL(SvcCarrier)` storage through
`SST_EvtPool_init(sto, poolSize, evtSize)` before starting the AOs.
`SST_NEW(type, sig)` returns a block with one implicit publisher reference;
posting transfers it to the queue; `SST_GC` releases counted references.
Without pools, keep event carriers alive externally.

Static checks do not validate runtime behavior, interleavings, real-time
properties or hardware. Earlier vtable notes are preserved under
`docs/previous-vtable-draft.md` and are explicitly superseded.
