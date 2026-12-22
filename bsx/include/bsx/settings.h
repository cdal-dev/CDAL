/* BSX.Settings/1: settings for C and C++ plugins.
 *
 * Describe the settings once, next to bsx_plugin_query. The text is JSON, with the item types and
 * field names Lua scripts use in bsx.ui.mcm:
 *
 *   BSX_PLUGIN_SETTINGS({
 *     "title": "My Mod",
 *     "section": "Main",
 *     "items": [
 *       {"type": "checkbox", "key": "Enabled", "label": "Show the report", "default": true},
 *       {"type": "slider", "key": "Lines", "label": "Lines", "min": 1, "max": 20, "step": 1, "default": 5},
 *       {"type": "hotkey", "key": "Key", "label": "Show now", "default": "Ctrl+Shift+T"}
 *     ]
 *   });
 *
 * BSX then checks the plugin's INI file against it, gives config_int and config_string the
 * described default when a value is missing or wrong, shows a page in the overlay and saves what
 * the player changes to <plugin>.dll.ini. CDAL Companion reads the same text from the DLL file.
 * An older BSX ignores the description, so keep the fallbacks you pass to config_int.
 *
 * Item types: section, separator, text, checkbox, slider, combo, hotkey, input_text, color.
 * bsx/README.md has every field and limit.
 *
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#pragma once
#include <bsx/bsx.h>

/* Takes plain JSON. The compiler turns it into the exported string bsx_plugin_settings, so it can
 * hold // comments but no #if. MSVC takes at most 16,380 bytes. Use it once, outside a namespace. */
#ifdef __cplusplus
#define BSX_PLUGIN_SETTINGS(...) extern "C" BSX_EXPORT const char bsx_plugin_settings[]; \
    extern "C" const char bsx_plugin_settings[] = #__VA_ARGS__
#else
#define BSX_PLUGIN_SETTINGS(...) BSX_EXPORT extern const char bsx_plugin_settings[]; \
    const char bsx_plugin_settings[] = #__VA_ARGS__
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_SETTINGS_SERVICE "BSX.Settings/1"
#define BSX_SETTINGS_VERSION 1u

/* The value of each type is text, as it stands in the INI file. */
typedef enum bsx_setting_type {
    BSX_SETTING_SECTION = 1,   /* a heading; open says if it starts unfolded */
    BSX_SETTING_SEPARATOR = 2,
    BSX_SETTING_TEXT = 3,
    BSX_SETTING_CHECKBOX = 4,  /* value "1" or "0" */
    BSX_SETTING_SLIDER = 5,    /* a number, "." as decimal point */
    BSX_SETTING_COMBO = 6,     /* 1 for the first choice */
    BSX_SETTING_HOTKEY = 7,    /* "Ctrl+Shift+T", or "" for none */
    BSX_SETTING_INPUT_TEXT = 8,
    BSX_SETTING_COLOR = 9      /* "#RRGGBBAA" */
} bsx_setting_type;

typedef struct bsx_settings_page_v1 {
    char file[260];     /* the plugin's DLL name: what change() and reset() take */
    char name[256];     /* the plugin's name */
    char title[128];
    char error[256];    /* why the last save failed, or "" */
    uint32_t item_count;
    uint32_t live;      /* 1: the plugin asked for changes, 0: they apply at the next game start */
} bsx_settings_page_v1;

typedef struct bsx_settings_item_v1 {
    uint32_t type;      /* bsx_setting_type */
    uint32_t open;
    double min_value, max_value, step; /* slider; step 0: any number */
    uint32_t choice_count;
    char label[128];
    char section[64];
    char key[64];
    char value[192];
    char default_value[192];
    char choices[256];  /* combo: the texts, each ended by a NUL, and one more NUL */
} bsx_settings_item_v1;

/* One changed setting, on the game's FRAME thread. The strings live until the call returns. */
typedef void (*bsx_setting_changed_fn)(const char* section, const char* key, const char* value, void* user);

/* get_service(BSX_SETTINGS_SERVICE), also through bsx_get_service from a standalone ASI. Any
 * thread. Check it for NULL (an older BSX), then struct_size and api_version. Rows are copies.
 * section NULL means "". Append-only.
 *
 * For the plugin itself:
 *   on_change  calls fn for each setting the player changes, with the newest value; one per plugin,
 *              fn NULL removes it. config_int and config_string already return the new value.
 *              Changes the plugin makes with set() are not sent back to it.
 *   get_number, get_hotkey, get_color  read a described setting in a ready-made form. get_hotkey
 *              gives what BSX.Hotkeys/1 register_key takes, or key 0 for no hotkey.
 *   set        changes a described setting and saves it.
 * They return BSX_E_NOT_FOUND when the description has no such setting (or another type), and
 * set() and change() BSX_E_ARGS when the value does not fit. A slider value between two steps
 * moves to the nearest one.
 *
 * For a settings page (the overlay uses these):
 *   revision   goes up on every change; read the rows again when it did.
 *   page_count, page_at, item_at  what there is to show.
 *   change     the player's change; file is bsx_settings_page_v1.file.
 *   reset      puts every setting of the plugin back to its default. */
typedef struct bsx_settings_service_v1 {
    uint32_t struct_size, api_version;
    bsx_result (*on_change)(bsx_plugin* self, bsx_setting_changed_fn fn, void* user);
    bsx_result (*get_number)(bsx_plugin* self, const char* section, const char* key, double* out);
    bsx_result (*get_hotkey)(bsx_plugin* self, const char* section, const char* key,
                             uint32_t* virtual_key, uint32_t* modifiers);
    bsx_result (*get_color)(bsx_plugin* self, const char* section, const char* key, float out_rgba[4]);
    bsx_result (*set)(bsx_plugin* self, const char* section, const char* key, const char* value);
    uint64_t (*revision)(void);
    uint32_t (*page_count)(void);
    bsx_result (*page_at)(uint32_t page, bsx_settings_page_v1* out);
    bsx_result (*item_at)(uint32_t page, uint32_t item, bsx_settings_item_v1* out);
    bsx_result (*change)(const char* file, const char* section, const char* key, const char* value);
    bsx_result (*reset)(const char* file);
} bsx_settings_service_v1;

#ifdef __cplusplus
}
#endif
