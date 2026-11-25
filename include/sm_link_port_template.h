// SPDX-License-Identifier: WTFPL
#ifndef SM_LINK_PORT_TEMPLATE_H_
#define SM_LINK_PORT_TEMPLATE_H_

// Copy to the project's ports directory, rename the guard and replace the
// project_* names. Select the resulting header via SM_LINK_PORT_HEADER.
#include "project_event_queue.h"

#define SM_LinkEvtBase ProjectEvt
#define SM_LinkEQueue ProjectQueue

#define SM_LINK_EVT_SIG(evt_) project_evt_sig(evt_)
#define SM_LINK_EVT_SET_SIG(evt_, sig_) project_evt_set_sig((evt_), (sig_))
#define SM_LINK_EVT_RETAIN(evt_) project_evt_retain(evt_)
#define SM_LINK_EVT_RELEASE(evt_) project_evt_release(evt_)

// Storage is an array of SM_LinkEvtBase const * slots. Successful inserts
// retain one reference; a full queue returns false and retains nothing.
#define SM_LINK_QUEUE_INIT(queue_, storage_, size_) \
    project_queue_init((queue_), (storage_), (size_))
// Borrow the next event recall would move; NULL means empty.
#define SM_LINK_QUEUE_PEEK(queue_) project_queue_peek(queue_)
#define SM_LINK_QUEUE_ENTER_FIFO(queue_, evt_) \
            project_queue_append((queue_), (evt_))
#define SM_LINK_QUEUE_ENTER_LIFO(queue_, evt_) \
            project_queue_prepend((queue_), (evt_))

#endif // SM_LINK_PORT_TEMPLATE_H_
