//============================================================================
// SPDX-License-Identifier: WTFPL
#ifndef APPLICATION_SIGNALS_H_
#define APPLICATION_SIGNALS_H_

//============================================================================
// Application signals start at zero. The linker uses its own values only
// on the events its owner builds and dispatches to it, so the two
// vocabularies never share a dispatch context.
enum ApplicationSignals {
    // list public signals here ......
    APPLICATION_PUB_SIG_MAX
};

#endif // APPLICATION_SIGNALS_H_
