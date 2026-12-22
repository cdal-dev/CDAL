/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
/* BSX.Events/1: game events for standalone .asi mods.
 *
 * A BSX plugin uses bsx->subscribe instead. A mod that ships as its own .asi looks this service up
 * through BSX.asi's bsx_get_service export, connects once, and then gets the events below through
 * the same guarded dispatch that BSX plugins use. BSX stays optional for the mod: without BSX.asi
 * the lookup finds nothing, and the mod runs whatever it runs without BSX. */
#ifndef BSX_EVENTS_H
#define BSX_EVENTS_H
#include "bsx.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_EVENTS_SERVICE_V1 "BSX.Events/1"
#define BSX_EVENTS_VERSION 1u
#define BSX_EVENTS_MAX_NAME 64u /* bytes, including the terminating NUL */

typedef struct bsx_events_client_v1 {
    uint32_t struct_size;  /* sizeof(bsx_events_client_v1) */
    uint32_t api_version;  /* BSX_API_VERSION this mod was built with */
    const char* name;      /* the mod's name, as players know it; copied. Not "BSX" or "BSX.*" */
    const char* version;   /* "1.2.0", or NULL; copied */
    const void* module;    /* the mod's HMODULE, or the address of any function in it */
} bsx_events_client_v1;

/* Get it with bsx_get_service(BSX_EVENTS_SERVICE_V1); NULL until BSX has started. Check struct_size
 * and api_version before calling. Every function is safe from any thread except DllMain.
 * err_out / err_cap are optional; a failure writes a NUL-terminated reason.
 *
 * What happens when a callback crashes. A guarded fault (access violation, illegal instruction,
 * divide by zero, ...) or a C++ exception in one of the mod's callbacks does not reach the game.
 * BSX logs it under the mod's name, stops every event and deferred call of that mod for the rest of
 * the session, and releases what it held through BSX (its BSX.Camera/1 and BSX.Control/1 leases,
 * hotkeys, overlay panels). The .asi stays loaded, and hooks it placed itself keep running: check is_connected() if
 * they depend on the events. Connecting again is refused until the game restarts.
 * This guards only what BSX calls. A crash in the mod's own hooks or threads is not caught.
 *
 * Append-only ABI: never remove or reorder fields; raise api_version on additions. */
typedef struct bsx_events_service_v1 {
    uint32_t struct_size;
    uint32_t api_version; /* BSX_EVENTS_VERSION */
    void* context;

    /* Nonzero if a standalone mod can subscribe to this event here: FRAME, SAVE_LOAD, SAVE_LOADED,
     * WORLD_READY, TITLE_SCREEN, LOAD_REQUEST and KEY. Payloads, threads and limits are those in
     * bsx.h. It doesn't say whether the event works on this game build: subscribe does. */
    uint8_t (*supports)(void* context, uint32_t event);

    /* Registers the mod and returns its handle. The handle is also a valid owner for
     * BSX.Camera/1 and BSX.Control/1 acquire() and self for BSX.Hotkeys/1, so those end with the connection too.
     * BSX keeps the module loaded until the game exits, because a game thread may be inside one of
     * its callbacks at any time.
     * BSX_E_ARGS: bad info, or the module is a BSX plugin. BSX_E_BUSY: the name is in use.
     * BSX_E_UNAVAILABLE: BSX is still starting (try again later), [BSX] ModEvents=0, or this mod was
     * stopped after a fault. */
    bsx_result (*connect)(void* context, const bsx_events_client_v1* info, bsx_plugin** out_client,
                          char* err_out, size_t err_cap);

    /* Removes every subscription, drops deferred calls, releases what the handle holds, and waits
     * for callbacks running on other threads. The handle is dead afterwards; connect() gives a new
     * one. From inside one of the mod's own callbacks, that callback may finish. */
    bsx_result (*disconnect)(void* context, bsx_plugin* client);

    /* The same rules as bsx_interface.subscribe and unsubscribe, including the SAVE_LOAD replay
     * when a BSX plugin or bsx.ini had that event on before the load.
     * BSX_E_UNKNOWN_EVENT: supports() is 0 for it. BSX_E_UNAVAILABLE: it is off on this game build
     * or in bsx.ini. BSX_E_ARGS: a dead handle, or fn is not in a loaded module. */
    bsx_result (*subscribe)(void* context, bsx_plugin* client, uint32_t event, bsx_event_fn fn,
                            void* user, char* err_out, size_t err_cap);
    bsx_result (*unsubscribe)(void* context, bsx_plugin* client, uint32_t event, bsx_event_fn fn);

    /* Calls fn(user) once on the game thread at the next FRAME, before FRAME subscribers: the way
     * to move work from a worker thread to the game thread. Same rules as bsx_interface.defer. */
    bsx_result (*defer)(void* context, bsx_plugin* client, void (*fn)(void* user), void* user,
                        char* err_out, size_t err_cap);

    /* 1 while events can still reach the mod, else 0 with the reason. */
    uint8_t (*is_connected)(void* context, bsx_plugin* client, char* err_out, size_t err_cap);
} bsx_events_service_v1;

#ifdef __cplusplus
}
#endif
#endif /* BSX_EVENTS_H */
