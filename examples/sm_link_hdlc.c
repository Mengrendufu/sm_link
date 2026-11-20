/* SPDX-License-Identifier: WTFPL */
#include <stddef.h>
#include "sm_link_hdlc.h"
#include "sm_assert.h"

SM_DEFINE_MODULE("sm_link_hdlc")

static void SM_LinkHdlc_gc_(void *ctx, uint8_t const *raw) {
    SM_LinkHdlc *me = ctx;
    me->txFrame.raw = NULL;
    (void)raw;
}

static void SM_LinkHdlc_notify_(void *ctx, HdlcEncoderStatus status) {
    SM_LinkHdlc *me = ctx;
    if (status == HDLC_ENCODER_READY) {
        me->encoding = false;
    }
    if (me->notify.notify != NULL) {
        me->notify.notify(me->notify.ctx, status);
    }
}

void SM_LinkHdlc_ctor(SM_LinkHdlc *me, SM_LinkHdlcConfig const *config) {
    HdlcEncoderNotifySink notify;
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(config != NULL);
    /* Other endpoint/framing validation belongs to the real codec ctors. */
    me->notify = config->notify;
    me->encoding = false;
    me->progressing = false;
    me->txFrame.raw = NULL;
    me->txFrame.emit = config->emit;
    me->txFrame.gc.gc = SM_LinkHdlc_gc_;
    me->txFrame.gc.ctx = me;
    SM_REQUIRE(config->emit.emit != NULL);
    notify.notify = SM_LinkHdlc_notify_;
    notify.ctx = me;
    HdlcEncoder_ctor(&me->encoder, config->framing, notify);
    HdlcDecoder_ctor(&me->decoder, config->framing,
                     config->acquire, config->received);
}

bool SM_LinkHdlc_send(SM_LinkHdlc *me, uint8_t const *raw) {
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(raw != NULL);
    SM_REQUIRE(!me->progressing);
    if (me->encoding) {
        return false;
    }
    me->txFrame.raw = raw;
    me->encoding = true;
    me->progressing = true;
    HdlcEncoder_init(&me->encoder, &me->txFrame);
    me->progressing = false;
    return true;
}

void SM_LinkHdlc_encodeStep(SM_LinkHdlc *me) {
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(!me->progressing);
    me->progressing = true;
    HdlcEncoder_dispatch(&me->encoder);
    me->progressing = false;
}

void SM_LinkHdlc_decode(SM_LinkHdlc *me, HdlcDecoderEvt const *e) {
    SM_REQUIRE(me != NULL);
    SM_REQUIRE(e != NULL);
    SM_REQUIRE(!me->progressing);
    me->progressing = true;
    HdlcDecoder_dispatch(&me->decoder, e);
    me->progressing = false;
}
