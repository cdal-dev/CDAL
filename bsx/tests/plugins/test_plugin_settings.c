/* Plugins for test_plugin_settings.cpp. TP_CASE: 1 described and live, 2 described without
 * on_change, 3 a description with a mistake, 4 no description.
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#include <bsx/settings.h>
#include <stdio.h>
#include <string.h>

#if TP_CASE == 1
#define NAME "Live"
BSX_PLUGIN_SETTINGS({
    "title": "Live \"page\"",
    "section": "Main",
    "items": [
        {"type": "section", "label": "General", "open": true},
        {"type": "checkbox", "key": "Enabled", "label": "Enabled", "default": true},  // a comment
        {"type": "slider", "key": "Lines", "label": "Lines", "min": 1, "max": 20, "step": 1, "default": 5},
        {"type": "slider", "key": "Scale", "min": 0.5, "max": 2, "default": 1.25},
        {"type": "combo", "key": "Corner", "items": ["Left", "Right"], "default": 2},
        {"type": "hotkey", "key": "Key", "default": "Ctrl+Shift+T"},
        {"type": "input_text", "key": "Name", "default": "Tally"},
        {"type": "color", "key": "Tint", "default": "#FF8000FF"}
    ]
});
#elif TP_CASE == 2
#define NAME "Quiet"
BSX_PLUGIN_SETTINGS({"items": [{"type": "checkbox", "key": "A"}, {"type": "knob", "key": "B"}]});
#elif TP_CASE == 3
#define NAME "Mistake"
BSX_PLUGIN_SETTINGS({"items": [{"type": "checkbox"}]});
#else
#define NAME "Plain"
#endif

static const bsx_interface* api;
static const bsx_settings_service_v1* settings;
static char seen[512];

static void changed(const char* section, const char* key, const char* value, void* user) {
    const size_t used = strlen(seen);
    if (user != &seen) return;
    snprintf(seen + used, sizeof seen - used, "%s.%s=%s ", section, key, value);
    /* The plugin's own change does not come back to it. */
    if (strcmp(key, "Name") == 0) settings->set(api->self, "Main", "Lines", "7");
}

BSX_EXPORT const char* seen_changes(void) { return seen; }
BSX_EXPORT void forget_changes(void) { seen[0] = 0; }
BSX_EXPORT const bsx_interface* plugin_api(void) { return api; }

BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) {
    static bsx_plugin_info info;
    info.struct_size = sizeof info;
    info.api_version = BSX_API_VERSION;
    info.name = NAME;
    return &info;
}

BSX_EXPORT int bsx_plugin_load(const bsx_interface* bsx) {
    api = bsx;
    settings = (const bsx_settings_service_v1*)bsx->get_service(BSX_SETTINGS_SERVICE);
    if (!settings || settings->struct_size < sizeof *settings || settings->api_version != BSX_SETTINGS_VERSION) return 0;
#if TP_CASE == 1
    /* The described defaults and the INI's values count before the plugin has loaded. */
    if (bsx->config_int(bsx->self, "Main", "Enabled", 0) != 1 || bsx->config_int(bsx->self, "Main", "Lines", 0) != 9) return 0;
    if (settings->on_change(bsx->self, changed, &seen) != BSX_OK) return 0;
#else
    (void)changed;
#endif
#if TP_CASE >= 3
    if (settings->on_change(bsx->self, changed, &seen) != BSX_E_NOT_FOUND) return 0;
    if (bsx->config_int(bsx->self, "Main", "A", 3) != 4) return 0; /* as without a description */
#endif
    return 1;
}
