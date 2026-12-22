/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_UI_H
#define BSX_UI_H
#include "bsx.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_OVERLAY_UI_SERVICE_V1 "BSX.Overlay.UI/1"
#define BSX_OVERLAY_UI_MAX_PANELS 16u
#define BSX_OVERLAY_UI_MAX_WIDGETS 32u
#define BSX_OVERLAY_UI_MAX_TEXT 128u
#define BSX_OVERLAY_UI_MAX_ITEMS 256u

enum bsx_overlay_ui_widget_kind {
    BSX_OVERLAY_UI_TEXT = 1,
    BSX_OVERLAY_UI_BUTTON = 2,
    BSX_OVERLAY_UI_CHECKBOX = 3,
    BSX_OVERLAY_UI_SLIDER = 4,
    BSX_OVERLAY_UI_SAME_LINE = 5,
    BSX_OVERLAY_UI_PROGRESS = 6,
    BSX_OVERLAY_UI_COMBO = 7,
    BSX_OVERLAY_UI_INPUT_TEXT = 8,
    BSX_OVERLAY_UI_SECTION = 9,
    BSX_OVERLAY_UI_END_SECTION = 10,
    BSX_OVERLAY_UI_SEPARATOR = 11
};

/* Invoked asynchronously on BSX_EVENT_FRAME via bsx->defer -- never directly
 * from DX12 Present or the render thread. text_utf8 is only borrowed during the call.
 * It runs as the plugin whose DLL holds the callback: an exception or crash in it
 * switches that plugin off, not the overlay. */
typedef void (*bsx_overlay_ui_action_fn)(uint64_t panel_id, uint64_t widget_id, uint32_t kind,
                                         uint8_t bool_value, float float_value, int32_t int_value,
                                         const char* text_utf8, void* user);

/* get_service(BSX_OVERLAY_UI_SERVICE_V1), registered by BSX.Overlay when
 * [Overlay] Enabled=1. Check struct_size >= sizeof(bsx_overlay_ui_service_v1)
 * and api_version >= 1.
 * Thread-safe bounded retained UI for native C/C++ plugins: up to 16 panels,
 * 32 widgets per panel, 127-byte UTF-8 labels/text, and 256-byte double-NUL
 * combo item lists. Strings are copied on call. Widget interactions queue and
 * invoke registered callbacks on FRAME via bsx->defer.
 * When a plugin stops, its panels go away with it. The callback's code must stay
 * loaded. A callback in a standalone .asi that crashes is logged and not called again.
 * Append-only ABI: never remove or reorder fields; raise api_version on additions. */
typedef struct bsx_overlay_ui_service_v1 {
    uint32_t struct_size;
    uint32_t api_version;
    void* context;
    bsx_result (*create_panel)(void* context, const char* owner, const char* title, uint64_t* out_panel_id);
    bsx_result (*remove_panel)(void* context, uint64_t panel_id);
    bsx_result (*clear_panel)(void* context, uint64_t panel_id);
    bsx_result (*add_text)(void* context, uint64_t panel_id, const char* text, uint64_t* out_widget_id);
    bsx_result (*add_separator)(void* context, uint64_t panel_id, uint64_t* out_widget_id);
    bsx_result (*add_same_line)(void* context, uint64_t panel_id, uint64_t* out_widget_id);
    bsx_result (*add_progress)(void* context, uint64_t panel_id, float fraction, const char* overlay_text,
                               uint64_t* out_widget_id);
    bsx_result (*add_button)(void* context, uint64_t panel_id, const char* label,
                             bsx_overlay_ui_action_fn callback, void* user, uint64_t* out_widget_id);
    bsx_result (*add_checkbox)(void* context, uint64_t panel_id, const char* label, uint8_t checked,
                               bsx_overlay_ui_action_fn callback, void* user, uint64_t* out_widget_id);
    bsx_result (*add_slider)(void* context, uint64_t panel_id, const char* label,
                             float min_value, float max_value, float initial_value,
                             bsx_overlay_ui_action_fn callback, void* user, uint64_t* out_widget_id);
    bsx_result (*add_combo)(void* context, uint64_t panel_id, const char* label,
                            const char* items_nul, int32_t selected_index,
                            bsx_overlay_ui_action_fn callback, void* user, uint64_t* out_widget_id);
    bsx_result (*add_input_text)(void* context, uint64_t panel_id, const char* label,
                                 const char* initial_text,
                                 bsx_overlay_ui_action_fn callback, void* user, uint64_t* out_widget_id);
    bsx_result (*add_section)(void* context, uint64_t panel_id, const char* label,
                              uint8_t default_open, uint64_t* out_widget_id);
    bsx_result (*end_section)(void* context, uint64_t panel_id, uint64_t* out_widget_id);
    bsx_result (*set_text)(void* context, uint64_t panel_id, uint64_t widget_id, const char* text);
    bsx_result (*set_value)(void* context, uint64_t panel_id, uint64_t widget_id,
                            uint8_t bool_value, float float_value, int32_t int_value);
} bsx_overlay_ui_service_v1;

#ifdef __cplusplus
}
#endif
#endif
