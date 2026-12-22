/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
/* Internal bridge between BSX.asi (Loader) and BSX.Overlay.dll. Hidden from
 * bsx_get_service() and reserved in register_service(). It tells the overlay which
 * plugin a button or page belongs to, so its callback runs, and faults, as that
 * plugin's own work, and its panels go away when the plugin is switched off. */
#ifndef BSX_OVERLAY_HOST_ABI_H
#define BSX_OVERLAY_HOST_ABI_H
#include <bsx/bsx.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_OVERLAY_HOST_SERVICE_V1 "BSX.Overlay.Host/1"
#define BSX_OVERLAY_HOST_VERSION 1u

/* Runs outside every loader lock, on the thread that switched the plugin off. */
typedef void (*bsx_overlay_plugin_stopped_fn)(void* user, bsx_plugin* stopped, const char* name);

typedef struct bsx_overlay_host_service_v1 {
    uint32_t struct_size;
    uint32_t api_version; /* BSX_OVERLAY_HOST_VERSION */
    void* context;

    /* The plugin or connected standalone mod (BSX.Events/1) whose DLL holds address; else the one
     * whose callback is running on this thread; else NULL (a standalone .asi that isn't connected). The handle stays valid for the
     * session and can be passed as self to defer(). */
    bsx_plugin* (*plugin_from_address)(void* context, const void* address);
    /* One watcher per process; a second call replaces the first. */
    bsx_result (*watch_stopped)(void* context, bsx_plugin* self, bsx_overlay_plugin_stopped_fn fn, void* user);
} bsx_overlay_host_service_v1;

#ifdef __cplusplus
}
#endif
#endif /* BSX_OVERLAY_HOST_ABI_H */
