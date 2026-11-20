/* SPDX-License-Identifier: WTFPL */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sm_linker.h"

#define CHECK(expr_) do { \
    if (!(expr_)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr_); \
        abort(); \
    } \
} while (0)

/* A single-threaded test AO. These queues/pending slots are test doubles, not
 * production SST adapters. Refcounts model distinct AO/defer/pending/TX refs. */
typedef struct {
    SM_LinkEvt super;
    unsigned id;
    unsigned domain;
    unsigned refs;
    unsigned gc;
    unsigned attempts;
    unsigned expires;
    unsigned due;
    bool retired;
    bool inflight;
    bool retry_queued;
} Msg;

typedef struct {
    SM_LinkEvt super;
    unsigned value;
} Control;

typedef struct {
    Msg *items[32];
    size_t count;
    size_t capacity;
} Queue;

typedef struct {
    SM_Linker super;
    Queue active;
    Queue normal;
    Queue ordered[2];
    Msg *owner[2];
    Msg *pending[8];
    unsigned now;
    unsigned starts[32];
    size_t start_count;
    unsigned acknowledged;
    unsigned unconfirmed;
    unsigned recalls_x;
    unsigned ack_sent;
    unsigned received;
    unsigned rejected;
    SM_LinkRejectReason reject_reason;
    SM_LinkReceiveResult disposition;
    bool allow_send;
} TestLink;

void SM_onAssert(char const *module, int line) {
    fprintf(stderr, "contract: %s:%d\n", module, line);
    abort();
}

static Msg msg(unsigned id, unsigned domain) {
    Msg m = {0};
    m.super.sig = SM_LINK_TRAN_MSG;
    m.id = id;
    m.domain = domain;
    m.refs = 1;
    m.expires = 1000;
    return m;
}

static void retain(Msg *m) {
    CHECK(m->refs != 0);
    ++m->refs;
}

static void release(Msg *m) {
    CHECK(m->refs != 0);
    if (--m->refs == 0) {
        ++m->gc;
    }
}

static bool push(Queue *q, Msg *m, bool lifo) {
    CHECK(q->count <= q->capacity);
    if (q->count == q->capacity) {
        return false;
    }
    retain(m);
    if (lifo) {
        memmove(q->items + 1, q->items, q->count * sizeof(q->items[0]));
        q->items[0] = m;
    } else {
        q->items[q->count] = m;
    }
    ++q->count;
    return true;
}

static Msg *pop(Queue *q) {
    Msg *m;
    if (q->count == 0) {
        return NULL;
    }
    m = q->items[0];
    --q->count;
    memmove(q->items, q->items + 1, q->count * sizeof(q->items[0]));
    return m;
}

static void recall(TestLink *t, Queue *q) {
    Msg *m = pop(q);
    if (m != NULL) {
        CHECK(push(&t->active, m, true));
        release(m);
    }
}

static bool is_deferrable(SM_Linker *me, SM_LinkEvt const *e) {
    Msg const *m = (Msg const *)e;
    (void)me;
    return m->domain != 0 && !m->retired;
}

static bool needs_defer(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    Msg const *m = (Msg const *)e;
    Msg *owner = t->owner[m->domain - 1];
    return owner != NULL && owner != m;
}

static bool defer_msg(SM_Linker *me, SM_LinkEvt const *e) {
    return push(&((TestLink *)me)->normal, (Msg *)e, false);
}

static bool defer_msg_x(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    Msg *m = (Msg *)e;
    return push(&t->ordered[m->domain - 1], m, false);
}

static void recall_msg(SM_Linker *me) {
    TestLink *t = (TestLink *)me;
    recall(t, &t->normal);
}

static void recall_msg_x(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    Msg const *m = (Msg const *)e;
    Msg *next;
    if (m->domain == 0) {
        return;
    }
    CHECK(t->owner[m->domain - 1] == m);
    ++t->recalls_x;
    t->owner[m->domain - 1] = NULL;
    next = pop(&t->ordered[m->domain - 1]);
    if (next != NULL) {
        t->owner[m->domain - 1] = next;
        CHECK(push(&t->active, next, true));
        release(next);
    }
}

static SM_LinkSendResult start_send(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    Msg *m = (Msg *)e;
    size_t i;
    size_t free_slot = 8;
    bool pending = false;
    if (m->retired) {
        return SM_LINK_SKIPPED;
    }
    if (!t->allow_send) {
        return SM_LINK_NOT_STARTED;
    }
    for (i = 0; i < 8; ++i) {
        pending = pending || t->pending[i] == m;
        if (t->pending[i] == NULL) {
            free_slot = i;
        }
    }
    if (!pending) {
        if (free_slot == 8) {
            return SM_LINK_NOT_STARTED;
        }
        t->pending[free_slot] = m;
        retain(m);
    }
    if (m->domain != 0) {
        CHECK(t->owner[m->domain - 1] == NULL ||
              t->owner[m->domain - 1] == m);
        t->owner[m->domain - 1] = m;
    }
    CHECK(!m->inflight);
    CHECK(m->attempts < 3);
    m->inflight = true;
    m->retry_queued = false;
    ++m->attempts;
    retain(m);
    CHECK(t->start_count < 32);
    t->starts[t->start_count++] = m->id;
    return SM_LINK_STARTED;
}

static void sent(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    Msg *m = (Msg *)e;
    CHECK(m->inflight);
    m->inflight = false;
    m->due = t->now + 10;
    release(m);
}

static SM_LinkEvt const *take_ack(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    Control const *ack = (Control const *)e;
    size_t i;
    for (i = 0; i < 8; ++i) {
        Msg *m = t->pending[i];
        if (m != NULL && m->id == ack->value) {
            t->pending[i] = NULL;
            m->retired = true;
            return &m->super;
        }
    }
    return NULL;
}

static SM_LinkEvt const *take_expired(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    Control const *tick = (Control const *)e;
    size_t i;
    t->now = tick->value;
    for (i = 0; i < 8; ++i) {
        Msg *m = t->pending[i];
        if (m != NULL &&
            (t->now >= m->expires ||
             (m->attempts == 3 && !m->inflight && !m->retry_queued &&
              t->now >= m->due))) {
            t->pending[i] = NULL;
            m->retired = true;
            return &m->super;
        }
    }
    return NULL;
}

static void retry_pending(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    size_t i;
    (void)e;
    for (i = 0; i < 8; ++i) {
        Msg *m = t->pending[i];
        if (m != NULL && !m->inflight && !m->retry_queued &&
            t->now >= m->due) {
            CHECK(push(&t->active, m, false));
            m->retry_queued = true;
        }
    }
}

static void finish(SM_Linker *me, SM_LinkEvt const *e, SM_LinkResult result) {
    TestLink *t = (TestLink *)me;
    Msg *m = (Msg *)e;
    CHECK(m->retired);
    if (result == SM_LINK_ACKNOWLEDGED) {
        ++t->acknowledged;
    } else {
        CHECK(result == SM_LINK_UNCONFIRMED);
        ++t->unconfirmed;
    }
    release(m);
}

static SM_LinkReceiveResult receive(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    (void)e;
    ++t->received;
    return t->disposition;
}

static void send_ack(SM_Linker *me, SM_LinkEvt const *e) {
    TestLink *t = (TestLink *)me;
    (void)e;
    CHECK(t->received > t->ack_sent);
    CHECK(t->disposition != SM_LINK_RX_REJECTED);
    ++t->ack_sent;
}

static void rejected(SM_Linker *me, SM_LinkEvt const *e,
                     SM_LinkRejectReason reason) {
    TestLink *t = (TestLink *)me;
    Msg const *m = (Msg const *)e;
    ++t->rejected;
    t->reject_reason = reason;
    /* This test policy refuses new requests and drops their unused gate.
     * Retry refusal requires a separate production retry/retirement policy. */
    CHECK(m->attempts == 0);
    if (m->domain != 0 && t->owner[m->domain - 1] == m) {
        recall_msg_x(me, e);
    }
}

static SM_LinkerVtbl const vtable = {
    is_deferrable, needs_defer, defer_msg, defer_msg_x,
    recall_msg, recall_msg_x, start_send, sent, take_ack, take_expired,
    retry_pending, finish, receive, send_ack, rejected
};

static void init(TestLink *t) {
    memset(t, 0, sizeof(*t));
    t->active.capacity = 32;
    t->normal.capacity = 8;
    t->ordered[0].capacity = 8;
    t->ordered[1].capacity = 8;
    t->allow_send = true;
    SM_Linker_ctor(&t->super, &vtable);
}

static void submit(TestLink *t, Msg *m) {
    CHECK(push(&t->active, m, false));
    release(m);
}

static bool run_one(TestLink *t) {
    Msg *m = pop(&t->active);
    if (m == NULL) {
        return false;
    }
    SM_Linker_dispatch(&t->super, &m->super);
    release(m);
    return true;
}

static void drain(TestLink *t) {
    unsigned guard = 0;
    while (run_one(t)) {
        CHECK(++guard < 100);
    }
}

static void control(TestLink *t, uint16_t sig, unsigned value) {
    Control e = {{sig}, value};
    SM_Linker_dispatch(&t->super, &e.super);
}

static void test_double_defer(void) {
    TestLink t;
    Msg x1 = msg(1, 1), x2 = msg(2, 1), x3 = msg(3, 1);
    Msg b1 = msg(4, 2), b2 = msg(5, 2), transparent = msg(6, 0);
    init(&t);
    submit(&t, &x1);
    drain(&t);
    submit(&t, &x2);
    submit(&t, &b1);
    submit(&t, &x3);
    submit(&t, &b2);
    submit(&t, &transparent);
    drain(&t);
    CHECK(t.normal.count == 5);
    control(&t, SM_LINK_TRAN_DONE, 0);
    drain(&t);
    CHECK(t.ordered[0].count == 1 && t.starts[1] == 4);
    control(&t, SM_LINK_TRAN_DONE, 0);
    drain(&t);
    CHECK(t.ordered[0].count == 2 && t.ordered[1].count == 1);
    CHECK(t.starts[2] == 6);
    control(&t, SM_LINK_TRAN_DONE, 0);
    control(&t, SM_LINK_RECV_ACK, 4);
    CHECK(t.active.items[0] == &b2);
    drain(&t);
    CHECK(t.starts[3] == 5);
    control(&t, SM_LINK_TRAN_DONE, 0);
    control(&t, SM_LINK_RECV_ACK, 1);
    drain(&t);
    CHECK(t.starts[4] == 2 && t.ordered[0].count == 1);
    control(&t, SM_LINK_TRAN_DONE, 0);
    control(&t, SM_LINK_RECV_ACK, 2);
    drain(&t);
    CHECK(t.starts[5] == 3);
    control(&t, SM_LINK_TRAN_DONE, 0);
    control(&t, SM_LINK_RECV_ACK, 3);
    control(&t, SM_LINK_RECV_ACK, 5);
    control(&t, SM_LINK_RECV_ACK, 6);
    CHECK(t.acknowledged == 6);
    CHECK(x1.gc == 1 && x2.gc == 1 && x3.gc == 1);
    CHECK(b1.gc == 1 && b2.gc == 1 && transparent.gc == 1);
}

static void test_retry_and_expiry(void) {
    TestLink t;
    Msg x = msg(1, 1), next = msg(2, 1);
    init(&t);
    submit(&t, &x);
    submit(&t, &next);
    drain(&t);
    control(&t, SM_LINK_TRAN_DONE, 0);
    drain(&t);
    CHECK(t.ordered[0].count == 1);
    control(&t, SM_LINK_RETRY_TIMEOUT, 10);
    control(&t, SM_LINK_RETRY_TIMEOUT, 10);
    CHECK(t.active.count == 1);
    drain(&t);
    CHECK(x.attempts == 2 && t.ordered[0].count == 1);
    control(&t, SM_LINK_TRAN_DONE, 0);
    control(&t, SM_LINK_RETRY_TIMEOUT, 20);
    drain(&t);
    CHECK(x.attempts == 3);
    control(&t, SM_LINK_TRAN_DONE, 0);
    control(&t, SM_LINK_RETRY_TIMEOUT, 30);
    CHECK(t.unconfirmed == 1 && x.gc == 1);
    CHECK(t.active.items[0] == &next);
    drain(&t);
    control(&t, SM_LINK_TRAN_DONE, 0);
    control(&t, SM_LINK_RECV_ACK, 2);
    CHECK(next.gc == 1);
}

static void test_late_ack_and_reserved_gate(void) {
    TestLink t;
    Msg x1 = msg(1, 1), x2 = msg(2, 1), x3 = msg(3, 1);
    Msg blocker = msg(4, 0);
    init(&t);
    submit(&t, &x1);
    submit(&t, &x2);
    drain(&t);
    control(&t, SM_LINK_TRAN_DONE, 0);
    drain(&t);
    submit(&t, &blocker);
    drain(&t);
    control(&t, SM_LINK_RETRY_TIMEOUT, 10);
    drain(&t); /* X1's retry is now in the normal defer queue. */
    control(&t, SM_LINK_RECV_ACK, 1);
    CHECK(x1.gc == 0 && t.owner[0] == &x2);
    drain(&t); /* X2 moves to normal defer but retains its reserved gate. */
    submit(&t, &x3);
    drain(&t);
    control(&t, SM_LINK_TRAN_DONE, 0);
    drain(&t); /* Stale X1 skipped; X2 can start, X3 cannot overtake. */
    CHECK(x1.gc == 1 && x1.attempts == 1);
    CHECK(t.starts[2] == 2);
    control(&t, SM_LINK_TRAN_DONE, 0);
    drain(&t);
    CHECK(t.ordered[0].count == 1);
    control(&t, SM_LINK_RECV_ACK, 1); /* Duplicate ACK must not release X2. */
    CHECK(t.owner[0] == &x2 && t.acknowledged == 1);
    control(&t, SM_LINK_RECV_ACK, 2);
    drain(&t);
    control(&t, SM_LINK_TRAN_DONE, 0);
    control(&t, SM_LINK_RECV_ACK, 3);
    control(&t, SM_LINK_RECV_ACK, 4);
    CHECK(x2.gc == 1 && x3.gc == 1 && blocker.gc == 1);
}

static void test_retirement_during_tx(void) {
    TestLink t;
    Msg x = msg(1, 1), other = msg(2, 0);
    init(&t);
    x.expires = 5;
    submit(&t, &x);
    drain(&t);
    control(&t, SM_LINK_RETRY_TIMEOUT, 5);
    CHECK(t.unconfirmed == 1 && x.refs == 1 && x.gc == 0);
    submit(&t, &other);
    drain(&t);
    CHECK(t.normal.count == 1);
    control(&t, SM_LINK_RECV_ACK, 1);
    CHECK(t.acknowledged == 0);
    control(&t, SM_LINK_TRAN_DONE, 0);
    CHECK(x.gc == 1);
    drain(&t);
    control(&t, SM_LINK_RECV_ACK, 2); /* ACK may precede local done dispatch. */
    CHECK(other.gc == 0 && other.refs == 1);
    control(&t, SM_LINK_TRAN_DONE, 0);
    CHECK(other.gc == 1);
}

static void test_receive_and_refusal(void) {
    TestLink t, independent;
    Msg x1 = msg(1, 1), x2 = msg(2, 1), b = msg(3, 0);
    Msg refused = msg(4, 0), alone = msg(5, 0);
    unsigned i;
    init(&t);
    init(&independent);
    for (i = 0; i < 2; ++i) {
        if (i == 1) {
            submit(&t, &x1);
            drain(&t);
        }
        t.disposition = SM_LINK_RX_ACCEPTED;
        control(&t, SM_LINK_RECV_FRAME, 0);
        t.disposition = SM_LINK_RX_FILTERED;
        control(&t, SM_LINK_RECV_FRAME, 0);
        t.disposition = SM_LINK_RX_REJECTED;
        control(&t, SM_LINK_RECV_FRAME, 0);
    }
    CHECK(t.received == 6 && t.ack_sent == 4);
    t.normal.capacity = 0;
    submit(&t, &b);
    drain(&t);
    CHECK(t.reject_reason == SM_LINK_MSG_QUEUE_FULL && b.gc == 1);
    control(&t, SM_LINK_TRAN_DONE, 0);
    t.ordered[0].capacity = 0;
    submit(&t, &x2);
    drain(&t);
    CHECK(t.reject_reason == SM_LINK_MSG_X_QUEUE_FULL && x2.gc == 1);
    t.allow_send = false;
    submit(&t, &refused);
    drain(&t);
    CHECK(t.reject_reason == SM_LINK_SEND_REFUSED && refused.gc == 1);
    submit(&independent, &alone);
    drain(&independent);
    CHECK(independent.start_count == 1);
    control(&independent, SM_LINK_TRAN_DONE, 0);
    control(&independent, SM_LINK_RECV_ACK, 5);
    CHECK(alone.gc == 1);
    control(&t, 999, 0);
    control(&t, SM_LINK_TRAN_DONE, 0); /* Unhandled idle completion. */
    control(&t, SM_LINK_RECV_ACK, 1);
    CHECK(x1.gc == 1 && t.rejected == 3);
}

int main(void) {
    test_double_defer();
    test_retry_and_expiry();
    test_late_ack_and_reserved_gate();
    test_retirement_during_tx();
    test_receive_and_refusal();
    puts("sm_linker: 5 scenario groups passed");
    return 0;
}
