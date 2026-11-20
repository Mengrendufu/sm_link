/* SPDX-License-Identifier: WTFPL */
#ifndef SM_LINK_SM_PORT_H_
#define SM_LINK_SM_PORT_H_

#include <stdbool.h>
#include <stddef.h>

#ifndef container_of
#define container_of(ptr_, type_, member_) \
    ((type_ *)(((char *)(ptr_)) - offsetof(type_, member_)))
#endif /* container_of */

#include "sm_hsm.h"

#endif
