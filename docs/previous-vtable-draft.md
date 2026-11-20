# Previous Vtable Draft (Superseded)

Historical notes only. See `../README.md` for the current shape. Its old
15-operation vtable, bind phase and test instructions no longer apply.
Previous test results do not validate the current revision.

First executable C99 HSM draft for one `sm_linker` communication endpoint,
based on the reviewed `YOLO_qm523.qm` generated `smlink.c`.

This version implements the state topology, the `Msg / TableUnit /
PendingTable` split from `YOLO.mdj`, and a real `sm_hdlc` adapter. UML's
`Defer` is provided by the independent sibling `sm_defer` sidecar, not owned
by the link layer and not yet integrated into `sm_sst`.
It is **not yet a complete reliable transport implementation**. The host AO,
event pool, clock/deadline policy, ACK payload schema, ordering-domain policy
and hardware backend remain application responsibilities.
The pre-existing `docs/index.html` is an earlier MAVLink reference page,
not documentation of this implementation.

## Responsibility

The intended link service uses ACK and finite retries to improve delivery over
an unreliable link. By default it does not guarantee ordering or deduplication.
Business AO/HSMs decide whether an incoming intent is currently meaningful.

Optional message-specific policies may provide:

- Sender-side ordering gates and isolated FIFO deferred queues.
- Receiver-side filtering using signal-specific logical sequence numbers.
- Transparent traffic that bypasses ordering gates.

Sender gating orders local transfer progression. It does not by itself prove
receiver delivery order after retry exhaustion or delayed old copies.
A message should carry a complete business intent, rather than depending on
separately lossy messages to complete its meaning.

## Object Model

`SM_Linker` is an abstract integration base with an `SM_Hsm` base member and
an immutable `SM_LinkerVtbl`. An application embeds it as the first member of
a derived C object, adds storage and backend references, and supplies virtual
methods receiving `SM_Linker *me`.

There is one owning AO, not separate transmitter and receiver AOs. The host
AO serially calls `SM_Linker_dispatch()`; this library neither implements an
AO scheduler nor starts a task. It does not depend on QP or SST.

All virtual methods are required; unused policies need explicit no-op/pass
implementations. This avoids silently assuming successful delivery or ACK
handling when a required integration action was never wired.

```text
AppLink
  SM_Linker super
    SM_Hsm super
    SM_LinkerVtbl const *vptr
    SM_LinkPendingTable *pendingTbl
    SM_Defer *msgQueue
    SM_LinkHdlc *hdlc
  SM_LinkPendingTable pending
    SM_LinkTableUnit slots[N]
  SM_Defer normal, orderedX, ...  (from independent sm_defer)
  SM_LinkHdlc codec
    HdlcEncoder encoder
    HdlcDecoder decoder
  application AO queue / backend / policy state
```

Construct with `SM_Linker_ctor()`, which initializes the HSM without invoking
virtual methods, then use `SM_Linker_bind()` to attach constructed pending,
generic defer and HDLC objects. These are borrowed references, not allocations.
Per-X queues and gate reservation remain in the derived object.
The application, vtable and referenced services outlive their use. Methods can
enqueue events but cannot synchronously redispatch the same linker.
Different linker instances have independent state.

The UML `SST_Task` inheritance is represented by the host's one-AO integration;
this library still uses `sm_hsm` and does not introduce a second scheduler.
It does not cast its event type to an SST event or modify SST sources.

`SM_LinkEvt` contains only a signal. Application event types embed it first
and define their own payload, TransferID, time value and routing context.
Do not cast an unrelated framework event to `SM_LinkEvt` based only on a
similar layout; explicitly adapt the host event or use a compatible wrapper
whose lifetime covers every queue, pending and TX reference.

### Concrete Data Objects

| UML class | C type/header | Role |
| --- | --- | --- |
| Msg | `SM_LinkMsg`, `sm_link_msg.h` | Seq, RecID, payload length and borrowed payload; local deferrable flag |
| TableUnit | `SM_LinkTableUnit`, `sm_link_pending.h` | Event reference, remaining retry budget and retry-queued/in-flight marker |
| PendingTable | `SM_LinkPendingTable`, `sm_link_pending.h` | Typed external slot array, ACK selection, retry and retirement operations |
| Defer | `SM_Defer`, sibling `sm_defer/include/sm_defer.h` | Framework sidecar: bounded external FIFO with one-at-a-time LIFO recovery |
| HDLC collaboration | `SM_LinkHdlc`, `sm_link_hdlc.h` | Owns real encoder/decoder instances and an encoder descriptor |

`sto` is a typed `SM_LinkTableUnit *`, rather than UML's untyped `void *`;
`size` counts slots. No fixed table/queue array is hidden in a linker instance.
The extra `retryQueued` bit is scheduling metadata, not a wire field: without
it, successive timeout checks could enqueue several retries of the same event.
`SM_LinkEvtRefs` supplies retain/release operations; `SM_LinkPostSink` enqueues
and retains on success for the pending table. The independent queue instead
uses `SM_DeferRefs` / `SM_DeferPostSink` with opaque `void const *` events.
The application supplies typed adapters to its event runtime; no function
pointer or event-pointer-array casts are needed. These small interface values
are copied into their owners.

`sm_link` depends on `sm_defer`, never the reverse. Queue selection and recovery
timing remain link policy; ACKs, pending records and message types are unknown
to the sidecar. No `sm_sst` framework source is changed by this extraction.

The UML PendingTable-to-Defer dependency is realized through the AO post
boundary, not by making the table own X queues: retries are reposted, whereas
the linker still coordinates gate release and one-at-a-time X recovery.

## State Topology

```text
initial -> active -> transIdle

active:
  RECV_ACK      -> take_ack -> [matched] recall_msg_x -> finish
  RECV_FRAME    -> receive -> [accepted/filtered] send_ack
  RETRY_TIMEOUT -> collect terminal expiries -> retry_pending

transIdle:
  TRAN_MSG:
    is_deferrable && needs_defer:
      defer_msg_x -> recall_msg -> stay idle
    otherwise:
      start_send -> [started] transBusy

transBusy:
  TRAN_MSG  -> defer_msg -> stay busy
  TRAN_DONE -> sent -> recall_msg -> transIdle
```

Both child states delegate other events to `active`, preserving reception,
ACK matching and timeout processing while local output is busy.
`transIdle` corrects the draft's spelling `transIlde`; the hierarchy is unchanged.
Unknown events bubble out unhandled, including `TRAN_DONE` while idle.

Clarifications relative to the QM action placeholders:

1. Only a matched and detached pending transfer releases its ordering gate.
2. Receive disposition precedes ACK generation. Resource refusal is not ACKed.
3. Retry checking collects terminal expiries before posting eligible retries.
4. Failed deferral reports a local rejection. Failed/skipped sends stay idle
   and advance the generic queue, because no completion event will follow.
5. `sent` explicitly handles physical TX bookkeeping/reference release before
   the draft's generic recall action.

These are action contracts and guarded outcomes, not additional HSM states.

## Two Deferred Loops

| Loop | Blocked on | Recovery |
| --- | --- | --- |
| `msgQueue` | Local frame output resource | Physical frame completion, or an idle candidate moved to its X queue / not started |
| `msgXQueue` | Another transfer owning the same ordering gate | Matching ACK or terminal abandonment |

`defer_msg` and `defer_msg_x` retain an event reference on success and none on
failure. Queue exhaustion is an ordinary refusal reported through `rejected`.
The application selects its refusal policy; this base does not drop an older
event automatically.

`recall_msg` and `recall_msg_x` take at most one oldest event and post it LIFO
to the AO queue. The old queue reference is transferred without a lifetime
gap. Do not drain several FIFO items into repeated LIFO posts.

`SM_Defer_defer()` implements the FIFO retention; `SM_Defer_recall()`
posts one event through the configured LIFO sink, then releases its own
reference. If the AO queue refuses, it keeps the original item and reference;
the host must arrange another recall opportunity. Empty/full queues, including
zero-capacity queues, are normal outcomes.

`recall_msg_x` releases only the completed transfer's gate, then reserves that
gate for any recalled successor. The reservation remains valid even if this
successor subsequently waits in `msgQueue` for local TX resources.
Unrelated message domains and protocol ACK traffic must not acquire that gate.
ACK output still shares physical frame scheduling: never write ACK bytes
directly into another frame in progress.

A transfer's own retry must pass `needs_defer`. A queued retry whose transfer
has already ended must return false from `is_deferrable`, then be skipped by
`start_send`; it must not enter a later transfer's X queue.

## Pending and Lifetime Contract

The concrete table uses a fixed one-dimensional array of `SM_LinkTableUnit`.
It holds event pointers, not copies of messages. `retryCtr` and `retryQueued`
are stored beside each pointer, so retry bookkeeping never mutates the event.

`enter()` retains on success; full table/duplicate pointer insertion returns
false. `take()` detaches and transfers the reference; `remove()` detaches and
releases it in place. `ackCheck()` uses an injected matcher and transfers only
the first matched reference, leaving ACK identity/peer/session interpretation
outside the container. `msgIsPending()` checks exact pointer membership, not
signal equality. `takeExpired()` uses an injected terminal-expiry predicate.

The virtual pending API is intentionally separate from the AO state topology:

| Method | Contract |
| --- | --- |
| `take_ack` | Match active transfer identity, detach once, transfer its retained reference; unmatched ACK returns NULL |
| `take_expired` | Detach one terminally expired transfer and transfer its reference; repeated calls eventually return NULL |
| `retry_pending` | Post due retries without creating a new transfer or duplicate queued attempts |
| `finish` | Report final outcome and consume the detached pending reference |

The pending insertion belongs to a successful `start_send` transaction.
Reserve storage and the ordering gate before exposing a new transmission.
On refusal, do not strand newly acquired state. A retry reuses its original
pending record, TransferID, signal-specific sequence and business content.
The intended retry baseline is one initial attempt plus at most two retries;
pass `SM_LINK_DEFAULT_RETRIES` to `enter()` for this budget.

`retryCheck()` queries an injected due predicate. It posts retries through the
supplied FIFO AO sink, decreases the retry budget only on successful posting,
and suppresses another posting while that retry is queued/in flight.
`retryDone()` clears that marker after physical completion or local refusal;
the host sets its next ACK deadline and excludes ongoing TX from the due
predicate. The helper does not replenish consumed budget after local refusal.
Once no retries remain, the next due ACK deadline detaches and returns an
unconfirmed event. Merely scheduling the last retry does not retire it.

For each exhausted record returned by `retryCheck()`, the `retry_pending`
virtual method must run the same `recall_msg_x` / `finish` actions used for
terminal expiry. Call until NULL to finish a scan. The container does not
silently release a gate, GC a transferred reference or notify a business AO.
`takeExpired()` independently permits total-lifetime retirement even while a
retry is queued or TX is active; those owners still retain their references.

A retry timeout only schedules another attempt. Lifetime expiry / exhausted
retry policy terminates the transfer. `UNCONFIRMED` never proves non-delivery.
ID matching must include the peer/session scope if one linker serves several
peers, and IDs must not be reused while an old ACK could match a new transfer.

When checking expiry inside the AO, detach and finish in that RTC; do not
rewrite `evt->sig` and repost it as a different kind of event. External timer
contexts post a time notification to the AO instead of mutating pending state.

Each owner has a separate lifetime obligation:

- AO queue: owns its queued reference, releases it after dispatch.
- Deferred queue: retains on defer, transfers to the AO queue on recall.
- Pending table: retains until ACK or terminal expiry.
- TX backend: retains until physical completion, even if pending ended earlier.

`SM_Linker_dispatch()` borrows its input and does not GC it. `start_send`
retains TX ownership on success; `sent` releases it. The base's `sending`
pointer is borrowed from that TX reference and cleared before calling `sent`.
Neither ACK nor expiry cancels an already started frame.

Queued retries can outlive pending retirement. Their queue reference prevents
use-after-free; `start_send` must skip retired attempts without reporting a
second terminal result. A refusal of a still-live retry must either keep it
eligible for a later attempt or explicitly retire it through the same final
cleanup policy. The `rejected` hook cannot silently forget it.

## Receive and HDLC Integration

`receive` returns one explicit disposition:

- `ACCEPTED`: delivered or retained by a policy that assumes delivery ownership.
- `FILTERED`: deliberately handled as duplicate/stale; do not deliver again.
- `REJECTED`: not accepted, for example destination queue full.

Only accepted/filtered inputs proceed to `send_ack`. That method decides
whether this frame type needs an ACK; transparent input can use a no-op.
ACK means disposition at this boundary, not successful business execution.
If `receive` forwards a frame asynchronously, retain an independent delivery
reference; its input remains borrowed and valid for the subsequent ACK call.

`SM_LinkHdlc` constructs and drives the existing `HdlcEncoder` / `HdlcDecoder`;
it does not reproduce their framing, escaping or checksum logic.

The `Msg` C struct is not a wire image: its payload is a pointer.
`SM_LinkMsg_writeRaw()` assembles `Seq RecID Length Payload` into caller-owned
contiguous storage, returning 0 without a write if capacity is insufficient.
`SM_LinkHdlc_send()` performs that copy, installs its persistent frame
descriptor in the real encoder, and returns false on busy/capacity refusal.
The work buffer needs `3 + payload length` bytes (258 for maximum payload).
Its storage/callback contexts outlive encoding and must not alias the Msg or
its payload. `SM_Linker_encode()` exposes this operation to the idle
`start_send` method; admission, pending/gate reservation and rollback stay there.

Drive `SM_LinkHdlc_encodeStep()` only when the output byte sink has capacity.
For RX, classify raw bytes into `HdlcDecoderEvt` in the application, then call
`SM_Linker_decode()` outside linker dispatch. Decoder delivery transfers a
carrier to the configured sink; wrap/enqueue it as a frame or ACK event for
the same AO. Do not redispatch a codec/linker synchronously in those callbacks.
`SM_LinkMsg_fromFrame()` constructs a borrowed payload view, not another
payload allocation. Retain the underlying carrier for the entire queued view
lifetime and recycle it through its application owner, not through the decoder.

No new framing or ACK wire payload schema is defined here. `Msg.seq` maps to
the HDLC wrapper Seq. `seqUpdate()` increments it modulo 256 only on explicit
request before publication; no automatic sequence policy is imposed. TransferID
and signal-specific deduplication sequences remain distinct payload concerns.
Encoder GC and physical TX completion are distinct. Reliable message storage
must survive single-attempt encoder GC, and DMA buffers survive backend use.
Encoder READY only releases the adapter's raw working borrow. The application
backend, not this adapter, posts exactly one `TRAN_DONE` per successful
`start_send`, after physical output completion. Then `sent` releases that TX
reference. ACK output enters the same frame scheduler rather than interleaving
bytes with another in-progress encoded frame.

## Build and Verification

The default build uses sibling `../sm_hsm`, `../sm_hdlc` and `../sm_defer`
sources without modifying them. Set `SM_LINK_HSM_DIR` / `SM_LINK_HDLC_DIR` /
`SM_LINK_DEFER_DIR` for other locations. Applications may instead provide a
`sm_hsm` target, both `sm_hdlc_encoder` / `sm_hdlc_decoder` targets, and/or a
`sm_defer` target first. The runtime target must export the
runtime/`sm_assert.h` includes.
The application's assertion handler `SM_onAssert(module, line)` must not return.
The default host port only supplies standard types; embedded ports can provide
their own preconfigured `sm_hsm` target.

```sh
cmake -S . -B /tmp/sm-link-build-debug \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-Wall -Wextra -Wpedantic -Werror"
cmake --build /tmp/sm-link-build-debug
ctest --test-dir /tmp/sm-link-build-debug --output-on-failure
```

As a subdirectory, `sm_link` does not register its own tests.
It does not allocate heap memory, run a clock, or access a physical transport.

`sm_linker_test` retains the topology-focused test adapter for independent
domains, ACK/expiry while output is busy, stale retry suppression, gate
reservation, refusal paths and independent instances.

`sm_link_objects_test` uses the real data objects and encoder/decoder through
the HSM and the external `sm_defer` module: data is framed/escaped, decoded,
ACKed, the first ACK is lost, a retry
is filtered but ACKed again, and the next ordered message is recalled.
It checks raw capacity refusal, FIFO/LIFO recovery, post refusal, retry
exhaustion and event references. RecID `0xA1` and payload IDs in this test are
test-only choices, not a public protocol definition. Its AO, clock, static
carrier supply, byte sink and filter are test adapters; no MCU timing or
physical DMA implementation is claimed.
