// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "model.hpp"
#include "custom_ui_schema.hpp"
#include "ui_skin.hpp"
#include "locale.hpp"
#include "startup.hpp"
#include "frame_generation.hpp"
#include "discovery.hpp"
#include "file_worker.hpp"
#include "../src/overlay_host_abi.h"
#include <bsx/hotkeys.h>
#include <Windows.h>
#include <array>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <mutex>
#include <map>
#include <set>
#include <thread>
#include <utility>

namespace bsx::overlay {
// Internal widget table shared by both renderers. Raw text only;
// never pass plugin/log/script text as an ImGui format string.
struct App;
struct WidgetSlot {
    float x = 0, y = 0, max_x = 0, max_y = 0;
};
struct PanelListView {
    const ListBoxCache& cache;
    const char* title;
    size_t lang;
    char* query;
    size_t capacity;
    int& category;
    int selected;
    float width, height, scale;
    bool (*contains)(std::string_view, std::string_view);
};
struct WidgetsV1 {
    void (*text)(const char*);
    void (*separator)();
    bool (*header)(const char*);
    bool (*input)(char*, size_t);
    bool (*button)(const char*);
    bool (*checkbox)(const char*, bool*);
    bool (*slider)(const char*, float*, float, float);
    void (*push_id)(int);
    void (*pop_id)();
    void (*same_line)() = nullptr;
    void (*progress)(float, const char*) = nullptr;
    bool (*combo)(const char*, int*, const char*) = nullptr;
    bool (*input_text)(const char*, char*, size_t) = nullptr;
    bool (*collapsing_header)(const char*, bool) = nullptr;
    void (*section_end)() = nullptr;
    bool (*console_input)(char*, size_t, bool (*)(char*, size_t, int, void*), void*) = nullptr;
    bool (*poll_hotkey_capture)(char* out, size_t cap, bool* cancelled, bool* cleared) = nullptr;
    bool (*color_edit4)(const char*, float col[4]) = nullptr;
    bool (*begin_tab_bar)(const char*) = nullptr;
    void (*end_tab_bar)() = nullptr;
    bool (*begin_tab_item)(const char*) = nullptr;
    void (*end_tab_item)() = nullptr;
    bool (*begin_child)(const char* str_id, float w, float h, bool border) = nullptr;
    void (*end_child)() = nullptr;
    bool (*selectable)(const char* label, bool selected) = nullptr;
    void (*set_next_item_width)(float width) = nullptr;
    bool (*is_item_hovered)() = nullptr;
    bool (*begin_tooltip)() = nullptr;
    void (*end_tooltip)() = nullptr;
    bool (*tree_node)(const char* label, bool default_open) = nullptr;
    void (*tree_pop)() = nullptr;
    bool (*drag_float)(const char* label, float* v, float speed, float vmin, float vmax) = nullptr;
    bool (*multiline)(const char* label, char* buf, size_t cap, float height) = nullptr;
    bool (*begin_table)(const char* str_id, int columns) = nullptr;
    void (*end_table)() = nullptr;
    void (*table_next_row)() = nullptr;
    bool (*table_next_column)() = nullptr;
    void (*table_setup_column)(const char* label) = nullptr;
    void (*table_headers_row)() = nullptr;
    void (*colored_text)(const char* text, const float col[4]) = nullptr;
    void (*push_style_color)(int idx, const float col[4]) = nullptr;
    void (*pop_style_color)(int count) = nullptr;
    bool (*input_text_live)(const char*, char*, size_t) = nullptr;
    bool (*begin_combo)(const char*, const char*) = nullptr;
    void (*end_combo)() = nullptr;
    void (*set_keyboard_focus_here)() = nullptr;
    bool (*slider_int)(const char* label, int* v, int vmin, int vmax, const char* fmt) = nullptr;
    void (*text_wrapped)(const char* text) = nullptr;
    void (*separator_text)(const char* label) = nullptr;
    void (*spacing)() = nullptr;
    void (*indent)(float width) = nullptr;
    void (*unindent)(float width) = nullptr;
    void (*begin_disabled)(bool disabled) = nullptr;
    void (*end_disabled)() = nullptr;
    bool (*begin_form)(const char* str_id, float label_width) = nullptr;
    void (*push_style_var_float)(int idx, float val) = nullptr;
    void (*push_style_var_vec2)(int idx, float x, float y) = nullptr;
    void (*pop_style_var)(int count) = nullptr;
    void (*set_window_font_scale)(float scale) = nullptr;
    bool (*button_sized)(const char* label, float w, float h) = nullptr;
    void (*progress_sized)(float fraction, float w, float h, const char* overlay) = nullptr;
    void (*push_item_height)(float height) = nullptr;
    void (*pop_item_height)() = nullptr;
    void (*draw_skin_backdrop)(const UiSkin* skin) = nullptr;
    bool (*draw_skin_header)(const UiSkin* skin) = nullptr;
    void (*draw_skin_decorations)(const UiSkin* skin, UiSkinDecoLayer layer) = nullptr;
    void (*player_header)(void* font, const char* title, const char* caption, const char* emblem, const float* accent) = nullptr;
    void* title_font = nullptr;
    void* page_context = nullptr;
    void (*draw_page)(void*, App&, PlayerPage&, bool) = nullptr;
    // The offscreen Designer observes widget bounds without consuming game input.
    void (*inspect_item)(uint64_t panel, const char* key) = nullptr;
    // Internal native drawing hooks. Recorded commands and external hosts
    // retain the same labels, IDs and actions through the generic callbacks.
    bool (*player_button)(const char*, const char*, bool, float, const float*) = nullptr;
    void (*begin_offset)(WidgetSlot&, float, float) = nullptr;
    void (*end_offset)(const WidgetSlot&) = nullptr;
    void (*allow_overlap)(bool) = nullptr;
    void (*prepare_panel)(WidgetsV1&) = nullptr;
    int (*panel_tabs)(const std::vector<std::string>&, int, float) = nullptr;
    float (*panel_content_height)() = nullptr;
    float panel_spare_height = 0;
    bool (*mod_enabled)(const char*, bool*) = nullptr;
    bool (*filter_mods)(const char*, char*, size_t) = nullptr;
    // Null requests a stable width for breakpoints including a possible scrollbar.
    float (*panel_space)(float* available_height) = nullptr;
    float (*action_width)(const char*, bool) = nullptr;
    bool (*panel_grid)(int id, int columns, float first_width) = nullptr;
    int (*panel_list)(const PanelListView&) = nullptr;
    void (*help_text)(const char*) = nullptr;
    void (*row_divider)(float opacity, bool grid) = nullptr;
    bool (*fits_inline)(const char*) = nullptr;
};
struct Renderer;
struct UiCommand {
    enum Kind {
        text, separator, header, input, button, checkbox, slider, push_id, pop_id,
        same_line, progress, combo, input_text, section_header, section_end, hotkey,
        color_picker, begin_tab_bar, begin_tab_item, end_tab_item, end_tab_bar,
        tooltip, tree_node, tree_pop, drag_float, multiline,
        begin_table, table_row, table_cell, end_table, colored_text,
        begin_child, end_child,
        selectable, set_next_item_width, table_setup_column, table_headers_row,
        push_style_color, pop_style_color, begin_combo, end_combo, reset_header,
        set_keyboard_focus_here, slider_int,
        text_wrapped, separator_text, spacing, indent, unindent,
        begin_disabled, end_disabled, begin_form, form_row, end_form,
        push_style_var_float, push_style_var_vec2, pop_style_var,
        set_window_font_scale, push_item_height, pop_item_height
    } kind;
    std::string label;
    int id = 0;
    uint64_t panel_id = 0, widget_id = 0;
    uint32_t ui_kind = 0;
    bool is_native = false;
    bool bval = false;
    float fval = 0.0f, fmin = 0.0f, fmax = 1.0f;
    float fh = 0.0f;
    int ival = 0;
    std::string text_val;
    std::string items_nul;
    std::string command;
    std::string expand_key;
    float color[4]{1.0f, 1.0f, 1.0f, 1.0f};
};
struct PendingUiAction {
    uint64_t panel_id = 0, widget_id = 0;
    uint32_t kind = 0;
    bool bool_value = false;
    float float_value = 0.0f;
    int32_t int_value = 0;
    std::string text_value;
    float color[4]{1.0f, 1.0f, 1.0f, 1.0f};
};
struct PendingSettingEdit {
    std::string folder, section, key, value;
};
struct PendingConflictAction {
    bool clear = false;
    std::string channel, script_id;
    bool has_priority = false;
    int priority = 0;
    bool has_muted = false;
    bool muted = false;
};
struct App {
    bsx_interface api{};
    Config config;
    std::recursive_mutex mutex;
    Model model;
    char input[4097]{};
    std::string pending;
    std::vector<std::string> pending_commands;
    std::vector<PendingUiAction> pending_ui;
    std::vector<std::string> pending_approvals;
    struct CapApproval { std::string folder; uint32_t caps = 0; std::string sha256; };
    std::vector<CapApproval> pending_cap_approvals;
    std::vector<std::string> pending_revokes;
    std::string approval_notice;
    char mods_filter[64]{};
    std::string settings_folder, settings_notice;
    std::vector<SettingEditRow> settings_rows;
    std::map<std::string, std::array<char, 192>> settings_inputs;
    std::vector<PendingSettingEdit> pending_settings;
    bool pending_settings_reload = false;
    bool settings_refresh_requested = false;
    std::vector<PendingConflictAction> pending_conflicts;
    std::string conflict_notice;
    std::string console_notice;
    std::vector<std::string> console_history;
    int console_history_pos = -1;
    std::string console_history_draft;
    std::string console_clear_anchor;
    int log_filter = 0; // 0 = All, 1 = Warn/Error, 2 = Lua
    std::string log_clear_anchor;
    std::string selected_mod_owner;
    std::map<std::string, std::string> selected_panel;
    struct SoloFit { float content = 0, shown = 0; };
    std::map<std::string, SoloFit> solo_fit;
    bool mods_stacked_view = false;
    int selected_status_subtab = 0; // 0 = Scripts, 1 = Plugins, 2 = Conflicts & Load Order, 3 = Overlay (legacy)
    int selected_tools_subtab = 0;  // 0 = Scripts, 1 = Plugins, 2 = Conflicts, 3 = Console, 4 = Log, 5 = All
    bool structured_ui = false;
    int active_tab = 1; // 0 = All, 1 = Mods, 2 = Tools/Status, 3 = Console, 4 = Log, 5 = Settings, 6 = Hotkeys
    std::set<std::string> favorite_mods;
    // A player's explicit display choice overrides a skin's suggested window.
    std::set<std::string> hub_owners, solo_owners, play_owners;
    std::set<std::string> open_solo_owners;
    std::map<std::string, std::string> mod_hotkeys;
    std::map<std::string, uint64_t> mod_hotkey_tokens;
    std::vector<std::unique_ptr<std::string>> mod_hotkey_owners;
    bool mod_hotkeys_dirty = true;
    char hotkeys_filter[96]{};
    std::string mod_hotkey_notice, notice_owner;
    bool focus_mods_search = false;
    WindowGeometry window_geometry;
    // Transient skin placement must never overwrite the shared HUD settings.
    WindowGeometry placed_hub;
    std::string placed_hub_owner;
    bool reset_layout_requested = false;
    std::string layout_notice;
    std::string backend_notice;
    float current_ui_scale = 1.0f;
    float last_viewport_w = 1920.0f;
    float last_viewport_h = 1080.0f;
    std::map<std::pair<uint64_t, uint64_t>, std::array<char, BSX_LUA_UI_MAX_TEXT>> widget_inputs;
    std::map<std::pair<uint64_t, uint64_t>, std::string> widget_inputs_synced;
    std::map<std::pair<uint64_t, uint64_t>, ListBoxCache> listbox_cache;
    std::map<std::pair<uint64_t, uint64_t>, std::array<char, BSX_LUA_UI_MAX_TEXT>> listbox_filters;
    std::map<std::pair<uint64_t, uint64_t>, int> listbox_cat_idx;
    std::map<std::pair<uint64_t, uint64_t>, OverflowTextCache> widget_overflow_cache;
    std::map<uint64_t, std::string> hud_panel_keys;
    LocaleState locale;
    std::atomic<bool> force_locale_refresh{false};
    std::atomic<bool> open{false}, keep_visible{false}, play_through{false};
    std::atomic<bool> off{false}, has_hud{false}, has_pinned_hud{false}, has_solo_hud{false}, solo_show_main{false};
    std::atomic<bool> has_toasts{false}, has_draws{false}, has_skin_hud{false};
    std::atomic<bool> has_interactive_solo{false}, close_solo_requested{false};
    // When a pinned workspace is visible, the overlay key changes focus in
    // place. The frame thread must never wait for the renderer to do this.
    std::atomic<bool> pinned_solo_visible{false}, hidden_pins{false}, toggle_pin_visibility_requested{false};
    std::set<std::string> hidden_pinned_windows;
    void forget_hidden_pins() noexcept {
        hidden_pinned_windows.clear();
        hidden_pins = false;
    }
    // Called with the model lock. Hiding is session-only. An input reset,
    // a new window or a fresh hub visit discards the old restore target.
    void toggle_pin_visibility() {
        if (open) return;
        if (pinned_solo_visible) {
            hidden_pinned_windows = std::move(open_solo_owners);
            open_solo_owners.clear();
            hidden_pins = !hidden_pinned_windows.empty();
        } else if (hidden_pins && open_solo_owners.empty()) {
            for (const auto& owner : hidden_pinned_windows) {
                if (is_owner_solo_effective(owner) && !is_default_ui_replaced(owner))
                    open_solo_owners.insert(owner);
            }
            forget_hidden_pins();
            force_refresh = true;
        }
        sync_surface_flags();
        has_interactive_solo = false;
        clear_input = true;
    }
    bool toggle_pinned_focus() noexcept {
        if (open || !pinned_solo_visible || close_solo_requested) return false;
        has_interactive_solo = !has_interactive_solo.load();
        clear_input = true;
        if (has_interactive_solo) {
            force_refresh = true;
            force_locale_refresh = true;
        } else {
            capturing_hotkey = false;
            capture_is_overlay_toggle = false;
        }
        return true;
    }
    bool is_interactive() const noexcept {
        const bool editing = open.load(std::memory_order_relaxed)
            ? !play_through.load(std::memory_order_relaxed)
            : has_interactive_solo.load(std::memory_order_relaxed);
        return editing || custom_ui.has_interactive_surface();
    }
    bool is_default_ui_replaced(std::string_view owner) const {
        if (owner.empty()) return false;
        if (const auto skin = ui_skins.find(owner); skin && skin->enabled && skin->window.replace_default_ui) {
            return true;
        }
        return custom_ui.owner_replaces_default_ui(owner);
    }
    bool is_owner_solo_effective(std::string_view owner) const {
        const std::string id(owner);
        if (hub_owners.count(id)) return false;
        if (solo_owners.count(id)) return true;
        const auto skin = ui_skins.find(owner);
        return skin && skin->enabled && skin->window.mode == UiSkinWindowMode::Solo;
    }
    void sync_surface_flags() noexcept {
        if (hidden_pins && (open || !open_solo_owners.empty())) forget_hidden_pins();
        bool solo_open = false, solo_input = false, pinned = false;
        try {
            for (const auto& o : open_solo_owners) {
                if (is_default_ui_replaced(o)) continue;
                solo_open = true;
                if (play_owners.count(o)) pinned = true;
                else solo_input = true;
            }
            if (!solo_open && open.load(std::memory_order_relaxed)) {
                for (const auto& sp : model.script_panels) {
                    if (hub_owners.count(sp.owner) || skin_solo_dismissed.count(sp.owner) || is_default_ui_replaced(sp.owner)) continue;
                    if (const auto skin = ui_skins.find(sp.owner);
                        skin && skin->enabled && skin->window.mode == UiSkinWindowMode::Solo) {
                        solo_open = true;
                        break;
                    }
                }
                if (!solo_open) {
                    for (const auto& np : model.native_panels) {
                        if (hub_owners.count(np.owner) || skin_solo_dismissed.count(np.owner) || is_default_ui_replaced(np.owner)) continue;
                        if (const auto skin = ui_skins.find(np.owner);
                            skin && skin->enabled && skin->window.mode == UiSkinWindowMode::Solo) {
                            solo_open = true;
                            break;
                        }
                    }
                }
            }
            has_skin_hud.store(ui_skins.has_hud_decorations(), std::memory_order_relaxed);
        } catch (...) {}
        // Visibility continues to request frames during play without claiming game input.
        // All visible windows share one cursor. Returning it to the game
        // also makes other open drawers passive, without changing their pins.
        if (!pinned_solo_visible.exchange(pinned) || !pinned) {
            has_interactive_solo.store(!pinned && solo_input, std::memory_order_relaxed);
        }
        has_hud.store(model_has_hud(model) || solo_open, std::memory_order_relaxed);
        has_pinned_hud.store(model_has_pinned_hud(model) || solo_open, std::memory_order_relaxed);
        has_solo_hud.store(model_has_solo_hud(model), std::memory_order_relaxed);
    }
    std::atomic<bool> ui_hovered{false};
    // ImGui's unavailable sentinel lets Lua use the OS cursor until the first sample.
    std::atomic<float> mouse_x{-FLT_MAX}, mouse_y{-FLT_MAX};
    std::atomic<uint8_t> mouse_buttons{0};
    void publish_pointer(float x, float y, const bool* down, bool hovered) noexcept {
        const auto buttons = static_cast<uint8_t>((down[0] ? 1u : 0u) |
                                                   (down[1] ? 2u : 0u) |
                                                   (down[2] ? 4u : 0u));
        ui_hovered.store(hovered, std::memory_order_relaxed);
        mouse_x.store(x, std::memory_order_relaxed);
        mouse_y.store(y, std::memory_order_relaxed);
        mouse_buttons.store(buttons, std::memory_order_relaxed);
    }
    std::atomic<bool> clear_input{false}, force_refresh{false};
    uint64_t toggle_registration = 0;
    Startup startup;
    std::atomic<DWORD> frame_thread{0};
    std::atomic<uint64_t> game_frames{0};
    std::atomic<uint64_t> key_events{0}, key_resets{0}, toggle_matches{0}, toggle_ignored{0};
    FrameGeneration framegen;
    CreationBoundary creation;
    std::chrono::steady_clock::time_point refreshed{}, toasts_refreshed{};
    std::atomic<Renderer*> renderer{nullptr};
    bool reshade = false;
    bool detached = false;
    std::atomic<OverlayBackend> active_backend{OverlayBackend::Auto};
    std::vector<UiCommand> ui_commands;
    std::map<std::string, bool> expanded;
    std::map<std::string, std::pair<float, float>> hud_positions;
    std::map<std::string, std::pair<float, float>> hud_sizes;
    // Updated under the existing UI lock. FRAME persists a settled size,
    // never a minimized viewport or each intermediate resize event.
    OverlayViewport viewport_candidate, saved_viewport;
    std::chrono::steady_clock::time_point viewport_changed{};
    void observe_viewport(int width, int height, unsigned dpi) {
        const OverlayViewport next{width, height, static_cast<int>(dpi)};
        if (!next.valid() || next == viewport_candidate) return;
        viewport_candidate = next;
        viewport_changed = std::chrono::steady_clock::now();
    }
    bool hud_positions_dirty = false;
    std::chrono::steady_clock::time_point hud_positions_saved{};
    std::string hud_ini_path;
    std::string overlay_ini_path;
    bool capturing_hotkey = false, capture_is_overlay_toggle = false, capture_is_native = false;
    std::string capture_mod_hotkey_owner;
    uint64_t capture_panel_id = 0, capture_widget_id = 0;
    std::string pending_toggle_key_name, toggle_key_notice;
    std::atomic<bool> pending_keep_visible_save{false}, pending_pinned_alpha_save{false};
    std::atomic<bool> pending_theme_save{false}, pending_ui_scale_save{false};
    std::atomic<bool> pending_overlay_alpha_save{false}, pending_show_dev_tabs_save{false};
    std::atomic<bool> pending_backend_save{false};
    std::atomic<bool> style_dirty{false};
    bool console_enter = false, console_run = false;
    NativeUiStore native_ui;
    void init_native_ui();
    CustomUiStore custom_ui;
    void init_custom_ui();
    // Buttons and pages belong to the plugin that registered them (callback_host.hpp). Without
    // the host service (an older BSX.asi) everything counts as unowned.
    const bsx_overlay_host_service_v1* overlay_host = nullptr;
    bool (*callback_guard)(void* user, const char* label, void (*fn)(void*), void* call) noexcept = nullptr;
    void plugin_stopped(bsx_plugin* plugin, const char* name);
    CallbackHost callback_host(bool (*defer)(void* user, void* owner) noexcept) noexcept;
    struct UiDispatch {
        App* app;
        void* plugin;
        bool custom;
    };
    bool defer_ui(void* plugin, bool custom) noexcept;
    std::mutex ui_dispatches_mutex;
    std::vector<std::unique_ptr<UiDispatch>> ui_dispatches; // one per plugin and kind, kept for the session
    UiSkinStore ui_skins;
    struct DefaultPage {
        std::shared_ptr<PlayerPage> content;
        std::set<std::string> required;
    };
    std::map<std::string, DefaultPage> default_pages;
    uint64_t last_skin_revision = 0;
    std::set<std::string> skin_solo_dismissed;
    std::map<std::string, uint64_t> skin_applied_geom_rev;
    void sync_ui_skins_state() noexcept;
    struct CustomHotkeyBinding {
        std::string owner, doc_id, surface_id;
        uint64_t token = 0;
    };
    std::vector<std::unique_ptr<CustomHotkeyBinding>> custom_hotkey_bindings;
    // Hotkeys arrive on FRAME, where nothing may wait for the renderer's lock: the callbacks
    // only record the request and frame() acts on it once the lock is free. doc_id empty: a mod.
    struct HotkeyRequest {
        std::string owner, doc_id, surface_id;
    };
    std::mutex hotkey_requests_mutex; // held only to push or take the list
    std::vector<HotkeyRequest> hotkey_requests;
    void request_hotkey(const std::string& owner, const std::string& doc_id, const std::string& surface_id);
    void apply_hotkey_requests();        // frame(), under mutex
    bool toggle_mod_surface(const std::string& owner);
    std::atomic<bool> frame_thread_warned{false};
    void log(const char*);
    void disable(const char*);
    void frame();
    FileWorker files; // last: its thread stops before the state above goes away
};
extern App* app;
std::string filter_log_text(std::string_view log_text, int filter, std::string_view clear_anchor, size_t lang_idx = 0);
std::string filter_console_text(std::string_view console_text, std::string_view clear_anchor, size_t lang_idx = 0);
void push_console_history(App&, std::string_view cmd);
bool step_console_history(App&, int direction, char* buf, size_t cap);
void contents(App&, const WidgetsV1&);
struct HudWindowSpec {
    const char* title = nullptr;
    float alpha = 0.45f;
    float x = -1.0f, y = -1.0f;
    float w = 0.0f, h = 0.0f;
    bool interactive = false;
    bool resizable = false;
    bool no_title_bar = false;
    bool* open_flag = nullptr;
    bool force_pos = false;
    bool force_size = false;
    bool mod_window = false;
};
void draw_hud_panels(App&, const WidgetsV1&,
                     bool (*begin_window)(const char* title, float alpha, float x, float y, bool interactive, float* out_x, float* out_y),
                     void (*end_window)());
void draw_hud_panels(App&, const WidgetsV1&,
                     bool (*begin_window)(const char* title, float alpha, float x, float y, float w, float h, bool interactive, float* out_x, float* out_y),
                     void (*end_window)());
void draw_hud_panels_v2(App&, const WidgetsV1&,
                        bool (*begin_window)(const HudWindowSpec&, float* out_x, float* out_y, float* out_w, float* out_h),
                        void (*end_window)());
void draw_toasts(App&,
                 bool (*begin_toast)(const char* id, float alpha, float right_x, float y, float* out_h),
                 void (*text_line)(uint32_t level, const char* text),
                 void (*end_toast)(),
                 float viewport_w);
struct ForegroundDrawApi {
    void (*line)(float x1, float y1, float x2, float y2, uint32_t color, float thickness) = nullptr;
    void (*rect)(float x1, float y1, float x2, float y2, uint32_t color, bool filled, float thickness) = nullptr;
    void (*circle)(float cx, float cy, float radius, uint32_t color, bool filled, float thickness) = nullptr;
    void (*text)(float x, float y, uint32_t color, const char* text) = nullptr;
    void (*text_scaled)(float x, float y, uint32_t color, float scale, const char* text) = nullptr;
    void (*triangle)(float x1, float y1, float x2, float y2, float x3, float y3,
                     uint32_t color, bool filled, float thickness) = nullptr;
    void (*image)(uint64_t texture_id, float x1, float y1, float x2, float y2, uint32_t tint) = nullptr;
    void (*text_styled)(float x, float y, uint32_t color, float scale, uint8_t font_id, uint8_t text_style, const char* text) = nullptr;
};
void draw_script_primitives(const App&, const ForegroundDrawApi&);
bool read_app_bound_widget(const App& a, const char* default_owner, const char* spec,
                           BoundWidgetSnapshot& out);
bool write_app_bound_widget(App& a, const char* default_owner, const char* spec,
                            const BoundWidgetWrite& write);
void hydrate_app_panels_from_dump(App& a,
                                  const std::vector<bsx_lua_ui_panel_v6>& panels,
                                  const std::map<uint64_t, std::map<uint64_t, std::vector<std::string>>>& lists);
void record_ui(App&); // game thread builds the ReShade widget command snapshot
void replay_ui(App&, const WidgetsV1&); // ReShade only renders and records input
inline bool should_esc_close_overlay(bool menu_interactive, bool want_text_input,
                                     bool popup_open, bool capturing_hotkey,
                                     bool esc_pressed) noexcept {
    return menu_interactive && !want_text_input && !popup_open && !capturing_hotkey && esc_pressed;
}
inline void apply_esc_close(App& a) noexcept {
    if (a.open.load(std::memory_order_relaxed) && !a.play_through.load(std::memory_order_relaxed)) {
        if (a.keep_visible.load(std::memory_order_relaxed)) {
            a.play_through.store(true, std::memory_order_relaxed);
        } else {
            a.open.store(false, std::memory_order_relaxed);
            a.play_through.store(false, std::memory_order_relaxed);
        }
    } else if (a.pinned_solo_visible) {
        a.has_interactive_solo = false;
    } else if (!a.open_solo_owners.empty() || a.has_interactive_solo.load(std::memory_order_relaxed)) {
        try {
            for (const auto& o : a.open_solo_owners) a.skin_solo_dismissed.insert(o);
            for (const auto& s : a.ui_skins.snapshot_all()) {
                if (s && s->enabled && s->window.mode == UiSkinWindowMode::Solo) {
                    a.skin_solo_dismissed.insert(s->owner);
                }
            }
        } catch (...) {}
        a.open_solo_owners.clear();
        a.sync_surface_flags();
    } else if (a.custom_ui.has_interactive_surface()) {
        a.custom_ui.close_closable_interactive_surfaces();
    }
    a.clear_input.store(true, std::memory_order_relaxed);
    a.capturing_hotkey = false;
    a.capture_is_overlay_toggle = false;
    a.capture_mod_hotkey_owner.clear();
}
bool start_detached_renderer(App&, HMODULE);
void detached_renderer_frame(App&);
void detached_renderer_notify_user_open(App&);
bool start_renderer(App&, HMODULE);
void discover_renderer(App&); // worker only; drains copied creation metadata
void start_frame_generation(App&);
void renderer_frame(App&);
bool start_reshade(App&, HMODULE);
bool start_async(App&);
void frame_callback(uint32_t, const void*, void*);
void toggle_callback(uint32_t, const void*, void*);
void key_reset_callback(uint32_t, const void*, void*);
struct NativeFaultInfo {
    DWORD code = 0;
    uintptr_t address = 0;
    uintptr_t rva = 0;
    char module[64]{};
};
// Guard only our work, never the next hook/game callback. Compiled /EHa so
// C++ ownership/locks unwind if a native exception reaches this boundary.
bool guarded(void (*fn)(void*), void*) noexcept;
bool guarded(void (*fn)(void*), void*, NativeFaultInfo*) noexcept;
}
