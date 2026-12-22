/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
/* BSX.Control/1: one owner at a time for things that only one mod can change.
 *
 * Two mods that both slow the game down don't clash as hooks: CDAL chains them, and the player gets
 * both. The same goes for pausing the world, taking the player's input and hiding the HUD. A lease
 * from this service says who has the say. Each control has its own lease. It works for BSX plugins and for standalone
 * .asi mods connected through BSX.Events/1. The camera has its own lease, BSX.Camera/1. */
#ifndef BSX_CONTROL_H
#define BSX_CONTROL_H
#include "bsx.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_CONTROL_SERVICE_V1 "BSX.Control/1"
#define BSX_CONTROL_VERSION 1u
#define BSX_CONTROL_MAX_OWNER 64u /* bytes, including the terminating NUL */

typedef uint64_t bsx_control_lease; /* 0 is never a lease */

/* New controls are added at the end; ask supports() before you use one. */
enum bsx_control {
    /* How fast the game world runs. The value multiplies the speed the game itself picked for this
     * frame, so its own slow motion still shows: 0.5 is half speed. BSX applies 0.05 to 5. Menus keep
     * their own time. To stop the world, use BSX_CONTROL_PAUSE instead of a small value here. */
    BSX_CONTROL_TIME_SCALE = 1,
    /* The three below take 1, or 0 to keep the lease and let the game carry on for now. */

    /* The game world stands still: nothing in it gets any time. The game keeps drawing and FRAME
     * events keep coming. */
    BSX_CONTROL_PAUSE = 2,
    /* The controlled character doesn't move or act on the player's input, for a menu or an editor that
     * reads the keys itself. The camera still turns. BSX_CAMERA_FLAG_SUPPRESS_INPUT does the same for
     * a camera lease and works next to this one: input is back when both have ended. */
    BSX_CONTROL_INPUT = 3,
    /* The game's HUD as a whole. BSX can't hide it itself, so this one needs
     * BSX_CONTROL_FLAG_SELF_APPLIED: 1 while you hide it. A mod that changes a single part of the HUD
     * doesn't need the lease. */
    BSX_CONTROL_HUD = 4
};

enum bsx_control_flags {
    BSX_CONTROL_FLAG_NONE = 0u,
    /* The mod changes the game itself, and only takes the lease so that others know. BSX applies
     * nothing, needs no hook for it, and hands value (0 to 1000, whatever it means to the mod) to
     * whoever asks get_owner. */
    BSX_CONTROL_FLAG_SELF_APPLIED = 1u << 0
};

typedef struct bsx_control_owner_v1 {
    uint32_t struct_size;              /* caller sets sizeof(bsx_control_owner_v1) */
    uint32_t active;                   /* 1 while a lease is held; the rest is 0 or empty otherwise */
    uint32_t flags;                    /* bsx_control_flags */
    float value;
    char owner[BSX_CONTROL_MAX_OWNER]; /* "<mod>" or "<mod>:<label>" */
} bsx_control_owner_v1;

/* bsx->get_service(BSX_CONTROL_SERVICE_V1), or bsx_get_service for a standalone .asi. Check
 * struct_size and api_version before calling. Every function is safe from any thread except DllMain.
 * err_out / err_cap are optional; a failure writes a NUL-terminated reason.
 *
 * A lease ends without release() when a save starts loading, at any other loading screen the game
 * asks for, at the title screen, and when its owner is switched off, faults in a BSX callback or
 * disconnects. The game is back to normal then. Check is_active() and acquire again if you still
 * want it; WORLD_READY is a good moment. BSX can only see those moments on a game build where the
 * SAVE_LOAD, LOAD_REQUEST and TITLE_SCREEN events work.
 *
 * Append-only ABI: never remove or reorder fields; raise api_version on additions. */
typedef struct bsx_control_service_v1 {
    uint32_t struct_size;
    uint32_t api_version; /* BSX_CONTROL_VERSION */
    void* context;

    /* Nonzero if this BSX knows the control (enum bsx_control). */
    uint8_t (*supports)(void* context, uint32_t control);

    /* 1 if BSX can apply the control on this game build, else 0 with the reason. The first call can
     * answer that the hook is placed on the next frame: ask again then. A lease with
     * BSX_CONTROL_FLAG_SELF_APPLIED doesn't need this. */
    uint8_t (*is_available)(void* context, uint32_t control, char* err_out, size_t err_cap);

    /* Takes the control and sets value.
     * owner: bsx->self, or the handle from BSX.Events/1 connect(). label is optional and names the
     * feature, for example "bullet time".
     * BSX_E_BUSY: someone holds it, and err_out says who. BSX_E_UNAVAILABLE: BSX can't apply it here
     * or not yet, as is_available() says. BSX_E_ARGS: a bad value, control, flag or owner. */
    bsx_result (*acquire)(void* context, bsx_plugin* owner, const char* label, uint32_t control,
                          uint32_t flags, float value, bsx_control_lease* out_lease,
                          char* err_out, size_t err_cap);

    /* Changes the value while the lease is active. BSX_E_NOT_FOUND: the lease has ended. */
    bsx_result (*set_value)(void* context, bsx_control_lease lease, float value,
                            char* err_out, size_t err_cap);

    /* BSX_E_NOT_FOUND: the lease had already ended, which is harmless. */
    bsx_result (*release)(void* context, bsx_control_lease lease);

    /* Cheap enough to ask every frame: it takes no lock. */
    uint8_t (*is_active)(void* context, bsx_control_lease lease);

    /* Who holds the control now. BSX_E_ARGS: an unknown control or a bad struct. */
    bsx_result (*get_owner)(void* context, uint32_t control, bsx_control_owner_v1* out);
} bsx_control_service_v1;

#ifdef __cplusplus
}
#endif
#endif /* BSX_CONTROL_H */
