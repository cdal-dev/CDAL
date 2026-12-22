/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_CUSTOM_UI_H
#define BSX_CUSTOM_UI_H

#include "bsx.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* get_service(BSX_CUSTOM_UI_SERVICE_V1), registered by BSX.Overlay when
 * [Overlay] Enabled=1. Check struct_size >= sizeof(bsx_custom_ui_service_v1)
 * and api_version >= 1.
 *
 * Declarative GPU vector UI framework (schema "bsx.ui/1") for BSX Lua scripts,
 * native C/C++ BSX plugins, and standalone .asi mods.
 *
 * Thread safety:
 * - All service entry points are thread-safe and copy their input strings.
 * - mount_json validates bounded UTF-8 JSON against schema "bsx.ui/1" and
 *   replaces any existing document with the same (owner, doc_id).
 * - asset_root_utf8 is optional (NULL or "" disables file-backed images/fonts).
 *   When provided, all font and image paths are strictly confined inside
 *   asset_root_utf8 (no absolute paths, drive letters, UNC paths, or ".."
 *   segments).
 * - Event callbacks (bsx_custom_ui_event_fn) are dispatched on the game FRAME
 *   thread (never from DX12 Present or the DetachedOverlay render thread).
 *   String arguments to the callback are borrowed only for the call duration.
 *   A callback runs as the plugin whose DLL holds it: a crash in it switches
 *   that plugin off, not the overlay, and a stopped plugin's documents go away.
 * - poll_events_json is an alternative pull API for callers that prefer
 *   draining JSON event batches without registering a C callback.
 *
 * Append-only ABI: never remove or reorder fields; raise api_version on
 * additions. */
#define BSX_CUSTOM_UI_SERVICE_V1 "BSX.CustomUI/1"
#define BSX_CUSTOM_UI_API_VERSION 1u
#define BSX_CUSTOM_UI_SCHEMA_V1 "bsx.ui/1"

#define BSX_CUSTOM_UI_MAX_DOCS 32u
#define BSX_CUSTOM_UI_MAX_SURFACES_PER_DOC 16u
#define BSX_CUSTOM_UI_MAX_NODES_PER_DOC 512u
#define BSX_CUSTOM_UI_MAX_JSON_BYTES (256u * 1024u)
#define BSX_CUSTOM_UI_MAX_EVENTS 256u
#define BSX_CUSTOM_UI_MAX_TEXTURES 64u
#define BSX_CUSTOM_UI_MAX_TEXTURE_DIM 2048u

/* Dispatched on BSX_EVENT_FRAME (never on Present or the detached render thread).
 * All string pointers are non-NULL UTF-8 and valid only during the callback. */
typedef void (*bsx_custom_ui_event_fn)(void* user,
                                       const char* doc_id,
                                       const char* surface_id,
                                       const char* node_id,
                                       const char* event_kind,
                                       const char* payload_json);

typedef struct bsx_custom_ui_service_v1 {
    uint32_t struct_size;
    uint32_t api_version;
    void* context;

    /* Parses and mounts a "bsx.ui/1" document for (owner, doc_id).
     * Returns 1 on success, 0 on validation or capacity error (writing a
     * NUL-terminated error message to err_buf when err_buf != NULL && err_cap > 0). */
    int (*mount_json)(void* ctx,
                      const char* owner,
                      const char* doc_id,
                      const char* json_utf8,
                      const char* asset_root_utf8,
                      bsx_custom_ui_event_fn cb,
                      void* user,
                      char* err_buf,
                      size_t err_cap);

    /* Unmounts a single (owner, doc_id) document. Returns 1 if removed, 0 if not found. */
    int (*unmount)(void* ctx, const char* owner, const char* doc_id);

    /* Unmounts all documents owned by owner. Returns count removed (0 if none). */
    int (*unmount_owner)(void* ctx, const char* owner);

    /* Shallow-merges top-level keys from a JSON object into (owner, doc_id)'s state store.
     * Returns 1 on success, 0 on missing document or invalid JSON object. */
    int (*set_state_json)(void* ctx,
                          const char* owner,
                          const char* doc_id,
                          const char* state_json_utf8);

    /* Sets explicit visibility override (0 = hidden, nonzero = visible) for a surface.
     * Returns 1 on success, 0 if (owner, doc_id, surface_id) is not found. */
    int (*set_surface_visible)(void* ctx,
                               const char* owner,
                               const char* doc_id,
                               const char* surface_id,
                               uint8_t visible);

    /* Returns 1 if the surface is currently visible, 0 if hidden, or -1 if not found. */
    int (*get_surface_visible)(void* ctx,
                               const char* owner,
                               const char* doc_id,
                               const char* surface_id);

    /* Drains pending UI events for owner (or all owners if owner == NULL or "")
     * as a UTF-8 JSON array:
     *   [{"owner":"...","doc":"...","surface":"...","node":"...","kind":"...","payload":...}]
     * Returns 0 when no events are queued (writing NUL if out_json && cap > 0).
     * When events are queued, returns required bytes INCLUDING NUL:
     * - If out_json == NULL or cap < required, does NOT drain (size query / retry).
     * - If out_json != NULL and cap >= required, copies JSON + NUL and drains. */
    size_t (*poll_events_json)(void* ctx,
                               const char* owner,
                               char* out_json,
                               size_t cap);

    /* Writes a UTF-8 JSON snapshot of all mounted documents and their surfaces.
     * Copies NUL-terminated JSON when out_json != NULL and cap > 0, and returns
     * required bytes INCLUDING NUL (0 only when ctx is NULL). NULL/0 is a size query. */
    size_t (*snapshot_docs_json)(void* ctx, char* out_json, size_t cap);
} bsx_custom_ui_service_v1;

#ifdef __cplusplus
}
#endif

#endif /* BSX_CUSTOM_UI_H */
