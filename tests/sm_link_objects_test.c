/* SPDX-License-Identifier: WTFPL */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sm_linker.h"

#define CHECK(e_) do { if (!(e_)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #e_); abort(); \
} } while (0)

typedef struct {
    SM_LinkMsg super;
    unsigned refs;
    unsigned gc;
    unsigned deadline;
    unsigned expires;
    bool retired;
    bool inflight;
    uint8_t payload[3];
} Event;

typedef struct {
    SM_LinkEvt const *items[16];
    size_t count;
    size_t capacity;
    bool lifo;
} Queue;

void SM_onAssert(char const *module, int line) {
    fprintf(stderr, "%s:%d: contract violation\n", module, line);
    abort();
}

static void retain(void *ctx, SM_LinkEvt const *e) {
    Event *evt = (Event *)e;
    (void)ctx;
    CHECK(evt->refs > 0);
    ++evt->refs;
}

static void release(void *ctx, SM_LinkEvt const *e) {
    Event *evt = (Event *)e;
    (void)ctx;
    CHECK(evt->refs > 0);
    if (--evt->refs == 0) {
        ++evt->gc;
    }
}

static SM_LinkEvtRefs const refs = {retain, release, NULL};

static bool post(void *ctx, SM_LinkEvt const *e) {
    Queue *q = ctx;
    if (q->count == q->capacity) {
        return false;
    }
    retain(NULL, e);
    if (q->lifo) {
        memmove(q->items + 1, q->items, q->count * sizeof(q->items[0]));
        q->items[0] = e;
    } else {
        q->items[q->count] = e;
    }
    ++q->count;
    return true;
}

static bool post_lifo(void *ctx, SM_LinkEvt const *e) {
    Queue *q = ctx;
    bool previous = q->lifo;
    bool accepted;
    q->lifo = true;
    accepted = post(ctx, e);
    q->lifo = previous;
    return accepted;
}

/* Type adapters belong to the link application, not the generic sidecar.
 * Do not cast typed function pointers or typed pointer arrays to void **. */
static void defer_retain(void *ctx, void const *e) {
    retain(ctx, e);
}

static void defer_release(void *ctx, void const *e) {
    release(ctx, e);
}

static bool defer_post(void *ctx, void const *e) {
    return post(ctx, e);
}

static bool defer_post_lifo(void *ctx, void const *e) {
    return post_lifo(ctx, e);
}

static SM_DeferRefs const defer_refs = {defer_retain, defer_release, NULL};

static SM_LinkEvt const *pop(Queue *q) {
    SM_LinkEvt const *e;
    CHECK(q->count != 0);
    e = q->items[0];
    --q->count;
    memmove(q->items, q->items + 1, q->count * sizeof(q->items[0]));
    return e;
}

static void event_init(Event *e, uint8_t id, uint8_t recID, bool ordered) {
    memset(e, 0, sizeof(*e));
    e->refs = 1;
    e->expires = 1000;
    e->payload[0] = id; /* Test-only transfer identity, NOT a library schema. */
    e->payload[1] = 0x7E;
    e->payload[2] = 0x7D;
    SM_LinkMsg_ctor(&e->super, 0x7E, recID, e->payload, 3, ordered);
}

static bool matches(void *ctx, SM_LinkEvt const *pending, SM_LinkEvt const *ack) {
    SM_LinkMsg const *p = (SM_LinkMsg const *)pending;
    SM_LinkMsg const *a = (SM_LinkMsg const *)ack;
    (void)ctx;
    return p->pld[0] == a->pld[0];
}

static bool selected(void *ctx, SM_LinkEvt const *e) {
    return e == ctx;
}

static void test_objects(void) {
    Event a, b, c, ack;
    Queue q = {{0}, 0, 0, true};
    SM_LinkPostSink sink = {post, &q};
    SM_Defer defer;
    SM_DeferPostSink defer_sink = {defer_post, &q};
    void const *qsto[2];
    SM_LinkPendingTable table;
    SM_LinkTableUnit sto[1];
    SM_LinkEvt const *taken;
    SM_LinkAckMatcher matcher = {matches, NULL};
    SM_LinkEvtPredicate due = {selected, &a};
    uint8_t raw[8] = {0};
    HdlcDecoderFrame frame = {raw, sizeof(raw)};
    SM_LinkMsg view;
    event_init(&a, 1, 0x7D, true);
    event_init(&b, 2, 0x7D, true);
    event_init(&c, 3, 0x7D, false);
    event_init(&ack, 1, 0xA1, false);

    CHECK(SM_LinkMsg_writeRaw(&a.super, raw, 5) == 0 && raw[0] == 0);
    CHECK(SM_LinkMsg_writeRaw(&a.super, raw, sizeof(raw)) == 6);
    CHECK(raw[0] == 0x7E && raw[1] == 0x7D && raw[2] == 3);
    CHECK(SM_LinkMsg_fromFrame(&view, &frame));
    CHECK(view.pld == raw + 3 && memcmp(view.pld, a.payload, 3) == 0);
    frame.size = 5;
    CHECK(!SM_LinkMsg_fromFrame(&view, &frame));
    CHECK(view.pld == raw + 3);
    CHECK(SM_LinkMsg_isDeferrable(&a.super));
    a.super.seq = 255;
    SM_LinkMsg_seqUpdate(&a.super);
    CHECK(a.super.seq == 0);

    SM_Defer_ctor(&defer, qsto, 2, defer_refs, defer_sink);
    CHECK(SM_Defer_defer(&defer, &a.super.super));
    CHECK(SM_Defer_defer(&defer, &b.super.super));
    CHECK(!SM_Defer_defer(&defer, &c.super.super) && c.refs == 1);
    CHECK(!SM_Defer_recall(&defer) && defer.count == 2);
    q.capacity = 16;
    CHECK(post(&q, &c.super.super));
    CHECK(SM_Defer_recall(&defer));
    CHECK(q.items[0] == &a.super.super);
    release(NULL, pop(&q));
    CHECK(SM_Defer_defer(&defer, &a.super.super)); /* Ring wraparound. */
    CHECK(SM_Defer_recall(&defer));
    CHECK(q.items[0] == &b.super.super);
    release(NULL, pop(&q));
    CHECK(SM_Defer_recall(&defer));
    release(NULL, pop(&q));
    release(NULL, pop(&q)); /* C stayed behind each recalled event. */
    CHECK(!SM_Defer_recall(&defer));

    q.lifo = false;
    q.capacity = 0;
    SM_LinkPendingTable_ctor(&table, sto, 1, refs);
    CHECK(SM_LinkPendingTable_enter(&table, &a.super.super, 2));
    CHECK(!SM_LinkPendingTable_enter(&table, &a.super.super, 2));
    CHECK(!SM_LinkPendingTable_enter(&table, &b.super.super, 2));
    CHECK(SM_LinkPendingTable_msgIsPending(&table, &a.super.super));
    CHECK(SM_LinkPendingTable_retryCheck(&table, due, sink) == NULL);
    CHECK(sto[0].retryCtr == 2 && !sto[0].retryQueued);
    q.capacity = 16;
    CHECK(SM_LinkPendingTable_retryCheck(&table, due, sink) == NULL);
    CHECK(SM_LinkPendingTable_retryCheck(&table, due, sink) == NULL);
    CHECK(q.count == 1 && sto[0].retryCtr == 1);
    release(NULL, pop(&q));
    SM_LinkPendingTable_retryDone(&table, &a.super.super);
    CHECK(SM_LinkPendingTable_retryCheck(&table, due, sink) == NULL);
    release(NULL, pop(&q));
    SM_LinkPendingTable_retryDone(&table, &a.super.super);
    taken = SM_LinkPendingTable_retryCheck(&table, due, sink);
    CHECK(taken == &a.super.super && sto[0].evtRef == NULL);
    release(NULL, taken);
    CHECK(a.refs == 1 && a.super.super.sig == SM_LINK_TRAN_MSG);

    CHECK(SM_LinkPendingTable_enter(&table, &a.super.super, 2));
    CHECK(SM_LinkPendingTable_ackCheck(&table, &b.super.super, matcher) == NULL);
    taken = SM_LinkPendingTable_ackCheck(&table, &ack.super.super, matcher);
    CHECK(taken == &a.super.super);
    release(NULL, taken);
    CHECK(SM_LinkPendingTable_ackCheck(&table, &ack.super.super, matcher) == NULL);
    CHECK(SM_LinkPendingTable_enter(&table, &a.super.super, 2));
    CHECK(SM_LinkPendingTable_retryCheck(&table, due, sink) == NULL);
    taken = SM_LinkPendingTable_ackCheck(&table, &ack.super.super, matcher);
    release(NULL, taken);
    CHECK(a.refs == 2); /* Caller plus queued retry, even after ACK removal. */
    CHECK(SM_LinkPendingTable_enter(&table, &b.super.super, 2));
    SM_LinkPendingTable_retryDone(&table, &a.super.super);
    CHECK(SM_LinkPendingTable_msgIsPending(&table, &b.super.super));
    release(NULL, pop(&q)); /* Stale retry cannot affect the reused slot. */
    CHECK(SM_LinkPendingTable_remove(&table, &b.super.super));
    CHECK(SM_LinkPendingTable_enter(&table, &a.super.super, 2));
    taken = SM_LinkPendingTable_takeExpired(&table, due);
    CHECK(taken == &a.super.super);
    release(NULL, taken);
    CHECK(SM_LinkPendingTable_enter(&table, &a.super.super, 2));
    CHECK(SM_LinkPendingTable_remove(&table, &a.super.super));
    CHECK(!SM_LinkPendingTable_remove(&table, &a.super.super));
    CHECK(!SM_LinkTableUnit_decRetryCtr(&sto[0]));
    release(NULL, &a.super.super);
    release(NULL, &b.super.super);
    release(NULL, &c.super.super);
    release(NULL, &ack.super.super);
    CHECK(a.gc == 1 && b.gc == 1 && c.gc == 1 && ack.gc == 1);
}

/* Real HDLC and concrete storage behind the unchanged HSM virtual boundary. */
typedef struct {
    SM_Linker super;
    SM_LinkPendingTable pending;
    SM_LinkTableUnit units[2];
    SM_Defer normal;
    SM_Defer ordered;
    void const *normal_sto[4];
    void const *ordered_sto[4];
    SM_LinkHdlc hdlc;
    uint8_t raw[258];
    uint8_t wire[520];
    size_t wire_size;
    HdlcDecoderFrame carriers[16];
    uint8_t rxraw[16][258];
    size_t acquired;
    Event incoming[16];
    size_t incoming_count;
    Event outgoing_ack[16];
    size_t ack_count;
    Queue active;
    Event *owner;
    unsigned now;
    unsigned acknowledged;
    unsigned unconfirmed;
    unsigned delivered;
    unsigned filtered;
    unsigned last_id;
    unsigned ready;
} App;

static bool is_deferrable(SM_Linker *me, SM_LinkEvt const *evt) {
    Event const *e = (Event const *)evt;
    (void)me;
    return !e->retired && SM_LinkMsg_isDeferrable(&e->super);
}
static bool needs_defer(SM_Linker *me, SM_LinkEvt const *evt) {
    App *a = (App *)me;
    return a->owner != NULL && &a->owner->super.super != evt;
}
static bool defer_msg(SM_Linker *me, SM_LinkEvt const *evt) {
    return SM_Defer_defer(me->msgQueue, evt);
}
static bool defer_x(SM_Linker *me, SM_LinkEvt const *evt) {
    return SM_Defer_defer(&((App *)me)->ordered, evt);
}
static void recall_msg(SM_Linker *me) {
    (void)SM_Defer_recall(me->msgQueue);
}
static void recall_x(SM_Linker *me, SM_LinkEvt const *evt) {
    App *a = (App *)me;
    Event const *ended = (Event const *)evt;
    if (ended->super.deferrable) {
        CHECK(a->owner == ended);
        a->owner = NULL;
        if (a->ordered.count != 0) {
            Event *next = (Event *)a->ordered.sto[a->ordered.head];
            if (SM_Defer_recall(&a->ordered)) {
                a->owner = next;
            }
        }
    }
}
static SM_LinkSendResult start_send(SM_Linker *me, SM_LinkEvt const *evt) {
    App *a = (App *)me;
    Event *e = (Event *)evt;
    bool inserted = false;
    if (e->retired) {
        return SM_LINK_SKIPPED;
    }
    if (e->super.recID != 0xA1 &&
        !SM_LinkPendingTable_msgIsPending(me->pendingTbl, evt)) {
        if (!SM_LinkPendingTable_enter(me->pendingTbl, evt,
                                       SM_LINK_DEFAULT_RETRY_LIFE)) {
            return SM_LINK_NOT_STARTED;
        }
        inserted = true;
    }
    if (!SM_Linker_encode(me, &e->super)) {
        if (inserted) {
            CHECK(SM_LinkPendingTable_remove(me->pendingTbl, evt));
        }
        return SM_LINK_NOT_STARTED;
    }
    if (e->super.deferrable) {
        a->owner = e;
    }
    retain(NULL, evt);
    e->inflight = true;
    return SM_LINK_STARTED;
}
static void sent(SM_Linker *me, SM_LinkEvt const *evt) {
    App *a = (App *)me;
    Event *e = (Event *)evt;
    CHECK(e->inflight);
    e->inflight = false;
    e->deadline = a->now + 10;
    SM_LinkPendingTable_retryDone(me->pendingTbl, evt);
    release(NULL, evt);
}
static SM_LinkEvt const *take_ack(SM_Linker *me, SM_LinkEvt const *evt) {
    SM_LinkAckMatcher matcher = {matches, NULL};
    return SM_LinkPendingTable_ackCheck(me->pendingTbl, evt, matcher);
}
static bool expired(void *ctx, SM_LinkEvt const *evt) {
    return ((App *)ctx)->now >= ((Event const *)evt)->expires;
}
static bool due(void *ctx, SM_LinkEvt const *evt) {
    Event const *e = (Event const *)evt;
    return !e->inflight && ((App *)ctx)->now >= e->deadline;
}
static SM_LinkEvt const *take_expired(SM_Linker *me, SM_LinkEvt const *tick) {
    SM_LinkEvtPredicate predicate = {expired, me};
    (void)tick;
    return SM_LinkPendingTable_takeExpired(me->pendingTbl, predicate);
}
static void finish(SM_Linker *me, SM_LinkEvt const *evt, SM_LinkResult result) {
    App *a = (App *)me;
    ((Event *)evt)->retired = true;
    if (result == SM_LINK_ACKNOWLEDGED) {
        ++a->acknowledged;
    } else {
        ++a->unconfirmed;
    }
    release(NULL, evt);
}
static void retry_pending(SM_Linker *me, SM_LinkEvt const *tick) {
    App *a = (App *)me;
    SM_LinkEvtPredicate predicate = {due, a};
    SM_LinkPostSink fifo = {post, &a->active};
    SM_LinkEvt const *ended;
    (void)tick;
    while ((ended = SM_LinkPendingTable_retryCheck(me->pendingTbl,
                                                  predicate, fifo)) != NULL) {
        recall_x(me, ended);
        finish(me, ended, SM_LINK_UNCONFIRMED);
    }
}
static SM_LinkReceiveResult receive(SM_Linker *me, SM_LinkEvt const *evt) {
    App *a = (App *)me;
    SM_LinkMsg const *m = (SM_LinkMsg const *)evt;
    if (m->pld[0] == a->last_id) {
        ++a->filtered;
        return SM_LINK_RX_FILTERED;
    }
    a->last_id = m->pld[0];
    ++a->delivered;
    return SM_LINK_RX_ACCEPTED;
}
static void send_ack(SM_Linker *me, SM_LinkEvt const *evt) {
    App *a = (App *)me;
    SM_LinkMsg const *m = (SM_LinkMsg const *)evt;
    Event *ack;
    CHECK(a->ack_count < 16);
    ack = &a->outgoing_ack[a->ack_count++];
    event_init(ack, m->pld[0], 0xA1, false);
    CHECK(post(&a->active, &ack->super.super));
    release(NULL, &ack->super.super);
}
static void rejected(SM_Linker *me, SM_LinkEvt const *evt,
                     SM_LinkRejectReason reason) {
    (void)me;
    (void)evt;
    (void)reason;
    CHECK(false);
}
static SM_LinkerVtbl const vtable = {
    is_deferrable, needs_defer, defer_msg, defer_x, recall_msg, recall_x,
    start_send, sent, take_ack, take_expired, retry_pending, finish,
    receive, send_ack, rejected
};
static void emit(void *ctx, uint8_t byte) {
    App *a = ctx;
    CHECK(a->wire_size < sizeof(a->wire));
    a->wire[a->wire_size++] = byte;
}
static void notify(void *ctx, HdlcEncoderStatus status) {
    if (status == HDLC_ENCODER_READY) {
        ++((App *)ctx)->ready;
    }
}
static HdlcDecoderFrame *acquire(void *ctx) {
    App *a = ctx;
    size_t i = a->acquired++;
    CHECK(i < 16);
    a->carriers[i].raw = a->rxraw[i];
    a->carriers[i].size = sizeof(a->rxraw[i]);
    return &a->carriers[i];
}
static void received(void *ctx, HdlcDecoderFrame *frame) {
    App *a = ctx;
    Event *evt;
    CHECK(a->incoming_count < 16);
    evt = &a->incoming[a->incoming_count++];
    memset(evt, 0, sizeof(*evt));
    evt->refs = 1;
    CHECK(SM_LinkMsg_fromFrame(&evt->super, frame));
    CHECK(evt->super.pldLen == 3);
    if (evt->super.recID == 0xA1) {
        evt->super.super.sig = SM_LINK_RECV_ACK; /* Before event publication. */
    }
    CHECK(post(&a->active, &evt->super.super));
    release(NULL, &evt->super.super);
    /* Static non-reused carriers remain valid through each queued event.
     * A production carrier owner would recycle it when that event is GC'd. */
}
static void app_init(App *a, size_t raw_capacity) {
    SM_LinkHdlcConfig config;
    SM_DeferPostSink lifo;
    memset(a, 0, sizeof(*a));
    a->active.capacity = 16;
    lifo.post = defer_post_lifo;
    lifo.ctx = &a->active;
    SM_Defer_ctor(&a->normal, a->normal_sto, 4, defer_refs, lifo);
    SM_Defer_ctor(&a->ordered, a->ordered_sto, 4, defer_refs, lifo);
    SM_LinkPendingTable_ctor(&a->pending, a->units, 2, refs);
    config.framing = &HdlcFraming_defaultVtbl;
    config.txRaw = a->raw;
    config.txCapacity = raw_capacity;
    config.emit.emit = emit;
    config.emit.ctx = a;
    config.notify.notify = notify;
    config.notify.ctx = a;
    config.acquire.acquire = acquire;
    config.acquire.ctx = a;
    config.received.emit = received;
    config.received.ctx = a;
    SM_LinkHdlc_ctor(&a->hdlc, &config);
    SM_Linker_ctor(&a->super, &vtable);
    SM_Linker_bind(&a->super, &a->pending, &a->normal, &a->hdlc);
}
static void drain(App *a) {
    unsigned guard = 0;
    while (a->active.count != 0) {
        SM_LinkEvt const *evt = pop(&a->active);
        CHECK(++guard < 100);
        SM_Linker_dispatch(&a->super, evt);
        release(NULL, evt);
    }
}
static void control(App *a, uint16_t sig) {
    SM_LinkEvt e = {sig};
    SM_Linker_dispatch(&a->super, &e);
}
static void transmit(App *a, bool deliver) {
    uint8_t wire[520];
    size_t size;
    size_t i;
    unsigned guard = 0;
    CHECK(a->super.sending != NULL);
    while (a->hdlc.encoding) {
        CHECK(++guard < 522);
        SM_LinkHdlc_encodeStep(&a->hdlc);
    }
    CHECK(a->super.sending != NULL); /* READY did not pretend physical done. */
    size = a->wire_size;
    memcpy(wire, a->wire, size);
    a->wire_size = 0;
    control(a, SM_LINK_TRAN_DONE);
    if (deliver) {
        for (i = 0; i < size; ++i) {
            HdlcDecoderEvt e;
            e.byte = wire[i];
            e.sig = wire[i] == 0x7E ? HDLC_DECODER_FRAME_FLAG_SIG :
                    wire[i] == 0x7D ? HDLC_DECODER_ESCAPE_SIG :
                                     HDLC_DECODER_BYTE_SIG;
            SM_Linker_decode(&a->super, &e);
        }
    }
    drain(a);
}

static void test_hdlc_hsm_roundtrip(void) {
    App a;
    Event first, next;
    size_t i;
    app_init(&a, sizeof(a.raw));
    event_init(&first, 7, 0x7D, true);
    event_init(&next, 8, 0x7D, true);
    CHECK(post(&a.active, &first.super.super));
    release(NULL, &first.super.super);
    drain(&a);
    CHECK(!SM_LinkHdlc_send(&a.hdlc, &next.super)); /* Busy preserves raw. */
    CHECK(post(&a.active, &next.super.super));
    release(NULL, &next.super.super);
    drain(&a);
    CHECK(a.normal.count == 1);
    transmit(&a, true);  /* Data accepted; ACK now transmitting. */
    CHECK(a.delivered == 1 && a.ordered.count == 1);
    transmit(&a, false); /* Lose first ACK. */
    CHECK(first.gc == 0 && a.acknowledged == 0);
    a.now = 10;
    control(&a, SM_LINK_RETRY_TIMEOUT);
    control(&a, SM_LINK_RETRY_TIMEOUT);
    CHECK(a.active.count == 1);
    drain(&a);
    transmit(&a, true);  /* Retry filtered, but ACK still produced. */
    CHECK(a.filtered == 1 && a.delivered == 1);
    transmit(&a, true);  /* ACK retires first; next is recalled and starts. */
    CHECK(first.gc == 1 && a.owner == &next && a.acknowledged == 1);
    transmit(&a, true);
    transmit(&a, true);
    CHECK(a.acknowledged == 2 && a.unconfirmed == 0 && next.gc == 1);
    CHECK(a.owner == NULL && a.super.sending == NULL && a.ready == 6);
    CHECK(a.delivered == 2 && a.filtered == 1);
    CHECK(a.units[0].evtRef == NULL && a.units[1].evtRef == NULL);
    for (i = 0; i < a.incoming_count; ++i) {
        CHECK(a.incoming[i].gc == 1);
    }
    for (i = 0; i < a.ack_count; ++i) {
        CHECK(a.outgoing_ack[i].gc == 1);
    }
}

static void test_codec_limits(void) {
    App a;
    Event too_big;
    SM_LinkMsg empty, maximum;
    uint8_t payload[255];
    unsigned guard = 0;
    app_init(&a, 3);
    event_init(&too_big, 1, 0x7D, false);
    CHECK(!SM_LinkHdlc_send(&a.hdlc, &too_big.super));
    CHECK(!a.hdlc.encoding && a.raw[0] == 0 && a.wire_size == 0);
    SM_LinkMsg_ctor(&empty, 1, 2, NULL, 0, false);
    CHECK(SM_LinkHdlc_send(&a.hdlc, &empty));
    while (a.hdlc.encoding) {
        CHECK(++guard < 20);
        SM_LinkHdlc_encodeStep(&a.hdlc);
    }
    CHECK(a.ready == 1 && a.raw[2] == 0);
    release(NULL, &too_big.super.super);

    /* Reconstruction is safe here: no pending/deferred/TX work or RX input. */
    app_init(&a, sizeof(a.raw));
    memset(payload, 0x7E, sizeof(payload));
    SM_LinkMsg_ctor(&maximum, 0x7D, 0x7E, payload, 255, false);
    CHECK(SM_LinkHdlc_send(&a.hdlc, &maximum));
    guard = 0;
    while (a.hdlc.encoding) {
        CHECK(++guard < 522);
        SM_LinkHdlc_encodeStep(&a.hdlc);
    }
    CHECK(a.raw[2] == 255 && a.raw[257] == 0x7E);
    CHECK(a.wire_size <= 520 && a.ready == 1);
}

int main(void) {
    test_objects();
    test_hdlc_hsm_roundtrip();
    test_codec_limits();
    puts("sm_link: concrete objects and real HDLC/HSM ACK-loss roundtrip passed");
    return 0;
}
