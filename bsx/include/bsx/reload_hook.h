/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
 * Optional, synchronous decision made inside an existing resident callback. */
#ifndef BSX_RELOAD_HOOK_H
#define BSX_RELOAD_HOOK_H
#include "reload.h"

typedef struct bsx_reload_hook {
    uint32_t kind;       /* author-defined, nonzero */
    int64_t input[4];    /* copied numbers only */
    int64_t result;      /* only this field is copied back on success */
} bsx_reload_hook;

/* Returns zero without changing the resident fallback when unavailable,
 * re-entered, switching, declined or throwing. Never wait for a swap. */
BSX_RELOAD_EXTERN int bsx_reload_hook_call(bsx_reload_hook* packet);

/* Optional companion export. Multiple threads may call this while the FRAME
 * calculation runs. Use only packet data and constants. No I/O, model access,
 * retained addresses, thread-local state, BSX calls or game calls. */
#define BSX_RELOAD_HOOK(Function) \
    BSX_RELOAD_EXTERN BSX_EXPORT int bsx_reload_hook_v1(bsx_reload_hook* packet) { \
        return (Function)(packet); \
    }
#endif
