/*
 * CDAL hooks: one shared hook manager for every plugin in the process.
 *
 * Plugins that hook through CDAL never overwrite each other:
 *   - Each target gets one real hook. Every plugin's hook joins a chain behind
 *     it, ordered by priority (higher runs first; ties run in registration order).
 *   - Function hooks: the detour receives control and calls *original to
 *     continue the chain. *original stays valid while other plugins hook and
 *     unhook around it.
 *   - Mid hooks: callbacks run in priority order at one instruction with the
 *     full register context, and may change registers. Function and mid hooks
 *     can share an address: the mid hooks run first, with the registers the
 *     caller passed, then the function chain.
 *   - Patches: byte writes that are refused if they overlap another plugin's
 *     patch or hook.
 *   - All changes are serialised and made with the game's threads paused.
 *   - CDAL/hooks.log and cdal_hook_at() show every hook, its owner and any hook
 *     that another, non-CDAL mod had already placed at the same address.
 *
 * Unhooking only takes a plugin out of the chain; the real hook stays in place
 * so that code already running through it stays valid.
 *
 * Part of the shared runtime (cdal.dll); the header-only mode cannot coordinate
 * between plugins.
 *
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
 */
#ifndef CDAL_HOOKS_H
#define CDAL_HOOKS_H

#include "cdal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Raised whenever functions are added here.
 *   1: CDAL 0.2, the hook manager
 *   2: CDAL 0.6, adds cdal_read_original
 *   3: CDAL 0.11, adds id to cdal_hook_options */
#define CDAL_HOOKS_API_VERSION 3u

typedef uint32_t cdal_hook_handle; /* 0 is never a valid handle */

typedef enum cdal_hook_kind {
    CDAL_HOOK_FUNCTION = 1,
    CDAL_HOOK_MID = 2,
    CDAL_HOOK_PATCH = 3
} cdal_hook_kind;

typedef struct cdal_hook_options {
    uint32_t struct_size; /* sizeof(cdal_hook_options) */
    const char* owner;    /* plugin name, shown in logs; required */
    int32_t priority;     /* higher runs first; default 0 */
    /* Hooks API 3. An older cdal.dll reads only the fields above; set struct_size to the whole struct. */
    uint32_t reserved;    /* 0. In the first layout these bytes were padding, so they never carry a value */
    uint32_t id;          /* cdal_patch only: the CDAL id target was worked out from (an id's address plus an
                             offset), so hooks.log and cdal_hook_at can name it. 0: none */
    uint32_t reserved2;   /* 0 */
} cdal_hook_options;

/* Register state at a mid hook. Same layout as SafetyHook's x64 context. */
typedef union cdal_xmm {
    uint8_t u8[16];
    uint16_t u16[8];
    uint32_t u32[4];
    uint64_t u64[2];
    float f32[4];
    double f64[2];
} cdal_xmm;

typedef struct cdal_context {
    cdal_xmm xmm0, xmm1, xmm2, xmm3, xmm4, xmm5, xmm6, xmm7, xmm8, xmm9, xmm10, xmm11, xmm12, xmm13, xmm14, xmm15;
    uintptr_t rflags, r15, r14, r13, r12, r11, r10, r9, r8, rdi, rsi, rdx, rcx, rbx, rax, rbp;
    uintptr_t rsp;            /* read-only */
    uintptr_t trampoline_rsp; /* to change rsp, see SafetyHook's documentation */
    uintptr_t rip;            /* where execution resumes; points at the relocated original instructions */
} cdal_context;

typedef void (*cdal_mid_fn)(cdal_context* ctx, void* user);

typedef struct cdal_hook_info {
    uint32_t struct_size; /* set by the caller to sizeof(cdal_hook_info) */
    cdal_hook_handle handle;
    cdal_hook_kind kind;
    uintptr_t target;
    const char* owner;
    int32_t priority;
    uint32_t id;          /* CDAL id the hook was placed by, 0 if by address */
    const char* name;     /* CDAL name, or "" */
    const char* foreign;  /* module of a non-CDAL hook already at target, or "" */
    uint32_t chain_index; /* position in the chain at target, 0 = runs first */
} cdal_hook_info;

/* Function hooks. On success *original receives the function to call to continue. */
CDAL_API cdal_result cdal_hook_function(uintptr_t target, void* detour, void** original,
                                        const cdal_hook_options* options, cdal_hook_handle* out);
CDAL_API cdal_result cdal_hook_function_id(uint32_t id, void* detour, void** original,
                                           const cdal_hook_options* options, cdal_hook_handle* out);

/* Mid hooks: fn(ctx, user) runs when execution reaches target. */
CDAL_API cdal_result cdal_hook_mid(uintptr_t target, cdal_mid_fn fn, void* user, const cdal_hook_options* options,
                                   cdal_hook_handle* out);
CDAL_API cdal_result cdal_hook_mid_id(uint32_t id, cdal_mid_fn fn, void* user, const cdal_hook_options* options,
                                      cdal_hook_handle* out);

/* Byte patches. The original bytes come back on cdal_unhook. */
CDAL_API cdal_result cdal_patch(uintptr_t target, const void* bytes, size_t size, const cdal_hook_options* options,
                                cdal_hook_handle* out);
CDAL_API cdal_result cdal_patch_id(uint32_t id, const void* bytes, size_t size, const cdal_hook_options* options,
                                   cdal_hook_handle* out);

/* Removes one hook or patch. Call before your plugin unloads. CDAL_E_HOOK_FAILED means a patch's original
 * bytes could not be written back: it is still in place, and the handle stays valid. */
CDAL_API cdal_result cdal_unhook(cdal_hook_handle handle);

/* Every active hook and patch, ordered by target, then chain position. Strings stay valid for the life of the process. */
CDAL_API uint32_t cdal_hook_count(void);
CDAL_API cdal_result cdal_hook_at(uint32_t index, cdal_hook_info* out);

/* Hooks API 2 (CDAL 0.6). Copies size bytes at target into out as the game had them before CDAL
 * changed them: bytes under a CDAL hook's jump or a CDAL patch come from the copy CDAL kept when it
 * placed them, every other byte is read from memory. *changed (may be NULL) gets 1 if CDAL changes
 * any byte in the range right now, else 0. Use it to read the instructions at the start of a
 * function another plugin hooked (a rip-relative global, a call target), or to check bytes before
 * you hook or patch. Bytes that a hook placed outside CDAL had already changed come back as that
 * mod left them (cdal_hook_info.foreign names it). Fails with CDAL_E_ARGS if out is NULL, size is 0
 * or the range isn't readable. */
CDAL_API cdal_result cdal_read_original(uintptr_t target, void* out, size_t size, uint32_t* changed);

#ifdef __cplusplus
}
#endif

#endif /* CDAL_HOOKS_H */
