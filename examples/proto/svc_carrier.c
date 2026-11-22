/* SPDX-License-Identifier: WTFPL */
#include "svc_carrier.h"
#include "sst.h"

SvcCarrier *svcCarrier_new(void) {
    SvcCarrier * const c = SST_NEW(SvcCarrier);
    c->frame.raw = c->raw;
    c->frame.size = sizeof c->raw;
    return c;
}
