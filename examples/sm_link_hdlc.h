/* SPDX-License-Identifier: WTFPL */
#ifndef SM_LINK_HDLC_H_
#define SM_LINK_HDLC_H_

#include <stdbool.h>
#include "hdlc_decoder.h"
#include "hdlc_encoder.h"

typedef struct {
    HdlcFramingVtbl const *framing;
    HdlcEncoderByteSink emit;
    HdlcEncoderNotifySink notify;
    HdlcDecoderAcquireSink acquire;
    HdlcDecoderFrameSink received;
} SM_LinkHdlcConfig;

/* Example adapter owns codec instances and the encoder descriptor; borrows raw
 * storage and callback contexts. No byte queues, DMA state or event allocator.
 * All operations/callbacks on one instance must be serialized. */
typedef struct {
    HdlcEncoder encoder;
    HdlcDecoder decoder;
    HdlcEncoderFrameSink txFrame;
    HdlcEncoderNotifySink notify;
    bool encoding;
    bool progressing;
} SM_LinkHdlc;

void SM_LinkHdlc_ctor(SM_LinkHdlc *me, SM_LinkHdlcConfig const *config);
/* Borrow the complete raw frame body without copying. At least
 * 3 + raw[2] bytes must be readable and immutable until Encoder READY.
 * Busy returns false without taking a borrow. No ownership transfer: each
 * send is an exclusive read-only borrow for the encoding duration; encoder
 * GC is bookkeeping only, never pld reclamation, and custody returns to
 * the link-side reference chain afterwards. */
bool SM_LinkHdlc_send(SM_LinkHdlc *me, uint8_t const *raw);
/* One encoder step, only when the byte sink can accept output. READY is
 * encoding completion, NOT a physical TRAN_DONE event. No cancellation. */
void SM_LinkHdlc_encodeStep(SM_LinkHdlc *me);
/* Application classifies raw input using its framing, just as for sm_hdlc.
 * Decoder sink receives carrier ownership and must enqueue/wrap a complete
 * frame for the AO (or consume it); never redispatch the codec in a callback.
 * ACK/data classification and receive-carrier GC remain application policy. */
void SM_LinkHdlc_decode(SM_LinkHdlc *me, HdlcDecoderEvt const *e);

#endif
