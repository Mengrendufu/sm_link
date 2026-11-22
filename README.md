# sm_link

`include/` and `src/` contain the Linker AO core. `ports/` holds the
platform-neutral `sm_port.h` plus bundled host SST ports under
`ports/win32` and `ports/posix`. `examples/` builds two peer
control-module images over UDP/HDLC (see "Peer Services"); the `sm_link`
target itself does not link HDLC. Historical `tests/` sources are
not built or registered and do not validate the current API.

## Behavior Ownership

`include/sm_linker.h` declares the AO/link-side module ports consumed by
the linker alongside the public API. The application supplies `SM_Linker_recvFrameProcess` for
complete-frame delivery/filtering, `SM_LinkMsg_makeAck` as the
acknowledgement event factory and `SM_Linker_trigMsgSending`
to accept an outgoing event and start its encoder/backend, and
`SM_Linker_deferFail` to take the overflow decision when a mounted
defer queue is full, and `SM_Linker_enterFail` when a completed
pendable transfer finds no free pending-table slot. The selected
protocol/application owns the wire topology and sequence helpers, and
supplies `SM_LinkMsg_isPendable()`,
`SM_LinkMsg_isAckMsg()`,
`SM_LinkMsg_pldGc()` and the
`SM_LinkPendingTable_match*` operations. Provide one
implementation of each
module port per build; the `SM_Linker_*` ports receive the active linker
instance.
The HSM still uses
`active -> transIdle / transBusy`.

`SM_Linker` is an SST active object with a private HSM, a generic defer
queue, a PendingTable and a DeferTable, each backed by caller-owned
storage. HDLC instances and driver setup belong to the application.

The bundled host ports provide `SST_newRef` and `SST_gc` in `ports/<host>/sst_port.c`,
and exposes them alongside
`SST_Task_defer`, `SST_Task_recall`, `SST_EQueue_peek` and
`SST_EQueue_enterLIFO` through
`sst.h`. These are port extensions, not upstream SST APIs.
An AO inbox must have room for both `SST_Task_post()` and a non-empty
`SST_Task_recall()`; overflow is a contract violation, not a recoverable refusal.
While busy, the linker appends TX input to its generic defer queue.
Retries, events carrying sequential-defer history
(`SM_LinkMsg_isDeferred()`) and ACKs insert at the pop end via
`SST_EQueue_enterLIFO()` so the next recall returns them first; other
events append FIFO. On
`TRAN_DONE` it recalls one event and returns to idle. When an idle TX event
is deferrable and an entry of the same message type still awaits an ACK
in the pending table, the linker defers it into the mounted per-type
queue and recalls one generic-deferred event. Each mounted type appears
in the pipe one at a time; other types send without waiting. When a
pending entry ends through an ACK or exhausted retries, the linker
recalls one event from the endpoint claiming its type. Defer endpoints
are registered with `SM_Linker_mountDeferQ()` after ctor and before
`SST_Task_start`, each binding caller-owned queue storage and an
`SM_LinkDeferMount_Match` predicate; a message type with no mounted endpoint
is never deferred. There is no order registry. Defer operations return
their result like QPC's `QActive_defer`. A full generic busy queue
violates its capacity contract and asserts; a full mounted endpoint
queue is reported through the `SM_Linker_deferFail` port — the linker
then reclaims the event's msg segment, and the overflow policy is
application-owned.

## Event Contracts

The four `SM_LINK_*` signals in `sm_link_evt.h` are fixed constants —
a closed vocabulary consumed only by the linker's own dispatch. The
application continues its own signal enum from `SM_LINK_MAX_SIG`.

`SM_Link_Evt.msg` points to opaque, protocol-defined message storage. The
linker keeps that pointer and the object alive without interpreting its bytes.
The selected protocol owns the frame topology, message size, payload view,
sequence fields and ACK layout. The supplied `SM_LinkMsg_isPendable()`
identifies events requiring an ACK on both TX and RX. Idle TX events of
mounted types defer while a same-type entry is still pending; the generic
busy queue does not filter messages by type. The protocol's sequence update
helper writes the caller-supplied attempt sequence to writable, unpublished
storage; it does not allocate a sequence value.

- `TRAN_MSG`: call `SM_Linker_msgMount()` before first publication, then
  set the signal. The ACK factory must also return an initialized TX event.
- `RECV_FRAME`: set the signal and `msg` before publication. ACK frames
  arrive on the same signal; the linker splits them through
  `SM_LinkMsg_isAckMsg` before pending-table matching.
- `TRAN_DONE` and `RETRY_TIMEOUT` can be plain `SST_Evt` events.

Publish message-bearing events via `&evt.super` without overwriting SST pool
metadata. A post transfers the publisher's event reference to the recipient
queue — do not `SST_gc` after posting. Defer, pending and retries use the
same event and immutable frame
body. The carrier keeps its body alive. Do not repost or reinitialize a TX
event yourself while it belongs to this transfer.

The event and its `msg` are two separate storage segments with separate
reclamation paths. `SST_gc` always manages the event reference; transfer-end
release points (send-path completion, ACK detach, exhausted drop, ACK
factory reference) additionally call `SM_LinkMsg_pldGc()` immediately
before the paired `SST_gc`. `SM_LinkMsg_pldGc` owns only the msg segment:
non-final calls are no-ops (pooled implementations may test `refCtr <= 1`),
and when the msg shares the event's allocated block the port is a no-op and
the block's reclamation covers both. Mid-life reference balancing
(defer/recall, inbox drop, table-entry rollback) uses `SST_gc` alone and
never touches the msg segment. RX-side `msg` storage stays with the
receive-path owner; it is not released through `SM_LinkMsg_pldGc`. The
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

Call `SM_Linker_ctor(me, deferSto, deferSize)` to wire the task and HSM
and bind the mandatory busy-defer queue, then compose the facility
members with their own ctors on the public fields:
`SM_LinkPendingTable_ctor(&me->pendingTbl, ...)` and
`SM_LinkDeferTable_ctor(&me->deferTbl, ...)` (either may bind zero slots).
Sizes count pointer slots; keep storage alive for the linker's lifetime.
Start it with `SST_Task_start(&me->super, ...)`, supplying the AO queue
storage. After start returns, post to `&me->super`; SST dispatches events
to the internal HSM. There is no public direct dispatch entry point.
The old split `bind` and public `encode` helper are removed. No allocation,
cancellation or reconfiguration API is introduced.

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
`SM_LinkMsg_pldGc()` before `SST_gc()` so the protocol can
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

The linker's embedded `retryTimeEvt` posts `SM_LINK_RETRY_TIMEOUT_SIG`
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
and exhausted entries to two caller-supplied `SM_LinkPendingSink_MsgOps`
sinks after detaching; all table operations run in the owning AO's dispatch
context. The linker passes its inbox repost
for retries and its internal drop-ended teardown for exhausted entries; the
latter recalls one deferred event when a mounted endpoint claims its
type, then reclaims the msg segment via
`SM_LinkMsg_pldGc()` and releases the retained reference. The ACK-match
end path uses the same helper.
`SM_LinkPendingTable_match()` is a core-owned scan: it detaches and
returns the first entry a caller-supplied `SM_LinkPendingSink_MsgMatch`
comparator accepts. The linker injects the protocol's
`SM_LinkMsg_match()` — an `IPort_MsgIdentify` predicate that in the
example matches on `(OriginalRecID, TransferID)`, not the per-attempt
Seq; `Protocol_readAckKey()` extracts the ACK key. PendingTable itself
does not parse the wire layout.

The core does not prescribe ACK wire layout, peer/session/ID reuse or
hardware backpressure.

Ordering/deduplication remain optional. Sender gating alone cannot guarantee
remote order after abandonment or delayed copies. Abandoning a transfer does
not prove non-delivery. HDLC Seq is not implicitly a TransferID. Receive-carrier lifetime
remains with the application's event owner.

## Peer Services

`examples/` builds two equal-status control-module images that exchange
pendable commands over UDP/HDLC, exercising ACK, pending, retry and defer
in both directions at once. Layout: `aos/sm_link` is the link AO (codec
instances, UDP socket, receive-pump side thread, `trigMsgSending`
backend); `aos/service` is the business AO (a cadence timer originating
CMDs, the inbound delivery sink, and the process's `recvFrameProcess`,
`deferFail`, `enterFail` policies); `proto/` is the process coupling
surface (wire layout `Seq | RecID | Len | type | xferId | data`, the
`SM_LinkMsg_*` port implementations, and the pooled carrier);
`bsp/config/{local,remote}/bsp_addr.h` holds the two mirrored endpoint
identities selected at configure time.

Each build tree produces one image through the `SVC_PRESET` board preset:

```sh
cmake -S . -B build-local  -DSM_LINK_BUILD_EXAMPLES=ON -DSVC_PRESET=local
cmake --build build-local
cmake -S . -B build-remote -DSM_LINK_BUILD_EXAMPLES=ON -DSVC_PRESET=remote
cmake --build build-remote
```

`local` binds 10.0.0.1:9001 with peer 10.0.0.2:9002; `remote` mirrors it.
Both binaries land at `examples/Service` inside their build tree.

The intended link is two network namespaces over a veth pair so `tc
netem` impairs only the lab path. `examples/scripts/netlab.sh` wraps the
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

## Static Checks

Use strict compiler `-fsyntax-only` and compile-only `-fanalyzer`, including
disabled-assertion configurations. Include this module's headers plus sibling
`sm_hsm/include`, `sm_sst/include`, the selected protocol header and the
consumer's SST port directory.

On Win32 and POSIX hosts, unless the application supplies an `sm_sst`
target or sets `SM_LINK_SST_PORT_DIR`, CMake uses the matching bundled
port and the SST C core; the POSIX port links pthreads.
Call `SST_init()` once before starting tasks. Workers live until process
exit. Do not post to an AO before its synchronous init has finished.
`SST_Task_run()` uses application-provided `SST_onStart` and `SST_onIdle`.
Use `SST_EQueue_init()` through `sst.h` with caller-owned event
pointer storage. `SST_Task_defer(task, queue, evt)` appends to the defer
queue. `SST_Task_recall(task, queue)` inserts
the event at the defer queue's pop end into the AO inbox front and returns
false only if the defer queue is empty. Deferring a pooled event retains a separate reference
before dispatch releases its own. On recall, the inbox retains a reference
before Defer releases its own. The AO releases the inbox reference via
`SST_gc()` after dispatch.
Without pools, keep event carriers alive externally. The bundled event
pool (`ports/sst_evt_pool.h/.c`) activates when `SST_EVT_POOL_NUM > 0`:
it needs common_c's `static_pool` on the include path and is registered
per pool through `SST_EvtPool_init(sto, poolSize, blockSize)` with
caller-owned block storage before starting AOs. `SST_NEW` returns a
block with one implicit publisher reference; posting transfers it to
the queue; `SST_gc`/`SST_GC` release counted references.
With a custom SST target or `SM_LINK_SST_PORT_DIR`, provide the same SST
port extensions (`SM_LINK_SST_DIR` overrides the SST sources and headers,
where applicable).
Compile the AO and linker with the same `SST_EVT_POOL_NUM`: it changes the
layout of `SST_Evt`.

Static checks do not validate runtime behavior, interleavings, real-time
properties or hardware. Earlier vtable notes are preserved under
`docs/previous-vtable-draft.md` and are explicitly superseded.
