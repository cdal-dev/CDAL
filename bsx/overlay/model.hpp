// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/bsx.h>
#include <bsx/settings.h>
#include <bsx/status.h>
#include "native_ui.hpp"
#include "service.h"
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace bsx::overlay {
enum class OverlayBackend : uint8_t { Auto = 0, Detached = 1, Dx12 = 2, ReShade = 3 };
enum class OverlayTheme : uint8_t { CrimsonDark = 0, SlateNeutral = 1, HighContrast = 2, ObsidianGold = 3 };
struct WindowGeometry {
    bool valid = false;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};
// Render target in physical pixels, independent of the draggable menu.
struct OverlayViewport {
    int width = 0, height = 0, dpi = 0;
    bool valid() const noexcept {
        return width >= 320 && width <= 16384 && height >= 240 && height <= 16384 &&
               dpi >= 48 && dpi <= 480;
    }
    bool operator==(const OverlayViewport& other) const noexcept {
        return width == other.width && height == other.height && dpi == other.dpi;
    }
};
struct OverlayHudState {
    OverlayViewport viewport;
    std::map<std::string, std::pair<float, float>> positions;
    std::map<std::string, std::pair<float, float>> sizes;
    WindowGeometry window;
    std::set<std::string> favorites;
    std::set<std::string> hub_owners, solo_owners, play_owners;
    std::map<std::string, std::string> mod_hotkeys;
};
struct Config {
    unsigned toggle_key = 0x79;
    size_t log_lines = 200;
    int hdr_paper_white_nits = 200;
    bool debug = false, start_open = false;
    int default_tab = 1; // F10, Mods tab
    bool keep_visible = false;
    int pinned_alpha = 78;
    std::string language = "auto";
    OverlayBackend backend = OverlayBackend::Auto;
    OverlayTheme theme = OverlayTheme::CrimsonDark;
    int ui_scale_pct = 100; // 0 = auto, or 85..175
    int overlay_alpha = 96; // 50..100
    bool show_dev_tabs = false;
};
Config configuration(const bsx_interface&);
unsigned toggle_key(std::string_view);
std::string toggle_key_name(unsigned vk);
bool parse_hotkey_chord(std::string_view chord, uint32_t& vk_out, uint32_t& mods_out) noexcept;
std::string canonical_hotkey_chord(std::string_view chord);
std::string normalize_hotkey_key(std::string_view chord);
OverlayBackend parse_backend(std::string_view) noexcept;
const char* backend_name(OverlayBackend) noexcept;
OverlayTheme parse_theme(std::string_view) noexcept;
const char* theme_name(OverlayTheme) noexcept;
int parse_ui_scale(std::string_view) noexcept;
std::string ui_scale_ini_value(int pct);
bool save_overlay_ini_key(const std::string& ini_path, std::string_view key, std::string_view value);
std::string read_overlay_ini_key(const bsx_interface& api, std::string_view key);
bool save_overlay_toggle_key(const std::string& ini_path, std::string_view key_name);
int parse_tab(std::string_view);
// COM identities only, owned/synchronized by the renderer. A creation witness
// is invalidated on replacement until that exact chain successfully presents.
class QueueWitnesses {
    struct Pair { uintptr_t chain, queue; bool presented = false; };
    std::vector<Pair> pairs_;
public:
    bool capture(uintptr_t chain, uintptr_t queue);
    void presented(uintptr_t chain);
    uintptr_t select(uintptr_t chain) const;
    void erase(uintptr_t chain);
};
struct Plugin { std::string name, version, state, reason, status; };
// state starts with the script's own state ("on", "off: reason", "pending"); "; errors=N" and diagnostics follow.
struct ScriptRow { std::string folder, name, state; bool is_on = false, is_paused = false; };
struct SettingEditRow { std::string section, key, value; };
struct HookConflictEntry {
    std::string script_id;
    int priority = 0;
    int effective_priority = 0;
    bool muted = false;
    bool enabled = true;
    double mult = 1.0;
    double add = 0.0;
    bool has_override = false;
};
struct HookConflictChannel {
    std::string channel;
    double effective_value = 1.0;
    std::string winner;
    bool conflict = false;
    std::vector<HookConflictEntry> entries;
};
struct ListBoxItem {
    std::string category;
    std::string label;
};
struct ListBoxCache {
    uint32_t version = 0;
    std::vector<ListBoxItem> items;
    std::vector<std::string> categories;
};
struct OverflowTextCache {
    uint32_t version = 0;
    std::string raw_nul;
};
struct Model {
    std::string versions, scripts, output, log;
    std::vector<Plugin> plugins;
    std::vector<ScriptRow> script_rows;
    std::vector<bsx_lua_ui_panel_v6> script_panels;
    std::vector<NativeUiPanel> native_panels;
    std::vector<bsx_lua_toast_v1> toasts;
    std::vector<bsx_lua_draw_primitive_v4> draws;
    std::vector<bsx_lua_pending_approval_v1> pending_approvals;
    std::vector<bsx_lua_pending_approval_v2> pending_approvals_v2;
    std::vector<std::string> approved_scripts; // folders whose changes approval can be withdrawn
    std::vector<HookConflictChannel> conflict_channels;
    bool console_available = false;
    bool settings_available = false;
    bool conflicts_available = false;
    bool textures_available = false;
};
Model snapshot(const bsx_interface&, const Config&, const std::string& cdal_version, const std::string& build, bool full = true, size_t lang_idx = 0);
std::vector<ScriptRow> parse_script_rows(std::string_view scripts_text);
std::string log_tail(const std::filesystem::path&, size_t lines, size_t lang_idx = 0);
const bsx_lua_console_service_v1* console_service(const bsx_interface&);
bool submit(const bsx_interface&, const char* source);
const bsx_lua_ui_service_v1* ui_service(const bsx_interface&);
const bsx_lua_ui_service_v2* ui_service_v2(const bsx_interface&);
const bsx_lua_ui_service_v3* ui_service_v3(const bsx_interface&);
const bsx_lua_ui_service_v4* ui_service_v4(const bsx_interface&);
const bsx_lua_ui_service_v5* ui_service_v5(const bsx_interface&);
const bsx_lua_ui_service_v6* ui_service_v6(const bsx_interface&);
bool copy_listbox_items(const bsx_interface&, uint64_t panel_id, uint64_t widget_id,
                        uint32_t& out_version, std::vector<ListBoxItem>& out_items,
                        std::vector<std::string>& out_categories);
bool copy_widget_overflow_raw(const bsx_interface&, uint64_t panel_id, uint64_t widget_id,
                              uint32_t& out_version, std::string& out_raw_nul);
const bsx_lua_toast_service_v1* toast_service(const bsx_interface&);
std::vector<bsx_lua_toast_v1> snapshot_toasts(const bsx_interface&);
const bsx_lua_draw_service_v1* draw_service(const bsx_interface&);
const bsx_lua_draw_service_v2* draw_service_v2(const bsx_interface&);
const bsx_lua_draw_service_v3* draw_service_v3(const bsx_interface&);
const bsx_lua_draw_service_v4* draw_service_v4(const bsx_interface&);
const bsx_lua_textures_service_v1* textures_service(const bsx_interface&);
bool copy_texture(const bsx_interface&, uint64_t texture_id, uint32_t& width_out, uint32_t& height_out,
                  std::vector<uint8_t>& rgba_out);
bool has_active_draws(const bsx_interface&);
void snapshot_draws_into(const bsx_interface&, std::vector<bsx_lua_draw_primitive_v4>& out);
std::vector<bsx_lua_draw_primitive_v4> snapshot_draws(const bsx_interface&);
void set_draw_viewport(const bsx_interface&, float width, float height);
const bsx_lua_approval_service_v1* approval_service(const bsx_interface&);
std::vector<bsx_lua_pending_approval_v1> snapshot_pending_approvals(const bsx_interface&);
bool approve_script_changes(const bsx_interface&, const std::string& folder, std::string& notice_out, size_t lang_idx = 0);
const bsx_lua_approval_service_v2* approval_service_v2(const bsx_interface&);
std::vector<bsx_lua_pending_approval_v2> snapshot_pending_approvals_v2(const bsx_interface&);
std::vector<std::string> snapshot_approved_scripts(const bsx_interface&);
bool revoke_script_approval(const bsx_interface&, const std::string& folder, std::string& notice_out, size_t lang_idx = 0);
// BSX_OK from an approval service means "saved, reload queued". It never means the script runs.
bool approve_script_with_caps(const bsx_interface&, const std::string& folder, uint32_t caps_mask, std::string& notice_out,
                              size_t lang_idx = 0, const std::string& sha256 = {}, bool* restart_out = nullptr);
// What a full snapshot says about one script's approval.
struct ScriptStanding {
    std::string state;         // ScriptRow::state without its diagnostics; empty when the script has no row
    std::string sha256;        // the files that wait for approval
    uint32_t missing_caps = 0;
    bool approved = false;     // Approval/3 lists it as approved
    bool on = false, active = false; // active: on, not paused and not read-only
    bool same(const ScriptStanding& o) const {
        return state == o.state && sha256 == o.sha256 && missing_caps == o.missing_caps && approved == o.approved;
    }
};
// What the Mods tab says about one approval, from the click until it no longer describes the script.
struct ApprovalNotice {
    enum class Phase : uint8_t { Queued, Active, Restart, Inactive, Failed, Revoked };
    Phase phase = Phase::Queued;
    std::string folder, text, detail;
    std::string sha256; // the files the player approved; empty when only capabilities were missing
    uint32_t caps = 0;
    bool restart = false;
    bool settled = false; // false while the reload, or a refusal's first snapshot, is still to come
    ScriptStanding seen;  // at the click, then in the snapshot that settled it; a result goes away when it changes
};
ApprovalNotice request_approval(const bsx_interface&, const Model&, const std::string& folder, uint32_t caps_mask,
                                size_t lang_idx = 0, const std::string& sha256 = {});
ApprovalNotice request_revoke(const bsx_interface&, const Model&, const std::string& folder, size_t lang_idx = 0);
// Adds a notice in place of an older one for the same folder.
void put_approval_notice(std::vector<ApprovalNotice>&, ApprovalNotice);
// Follows a full snapshot: settles what was queued and drops what no longer holds.
void update_approval_notices(std::vector<ApprovalNotice>&, const Model&, size_t lang_idx = 0);
// A ":reload" command answers a refusal ("reload before approving"), even when it changes nothing else.
void drop_refusals_on_reload(std::vector<ApprovalNotice>&, std::string_view command);
const bsx_lua_settings_service_v1* settings_service(const bsx_interface&);
std::vector<SettingEditRow> list_script_settings(const bsx_interface&, const std::string& folder);
bool save_script_setting(const bsx_interface&, const std::string& folder,
                         const std::string& section, const std::string& key, const std::string& value);
const bsx_lua_conflicts_service_v1* conflicts_service(const bsx_interface&);
std::vector<HookConflictChannel> parse_conflicts_json(std::string_view json);
std::vector<HookConflictChannel> snapshot_conflicts(const bsx_interface&);
bool set_hook_override(const bsx_interface&, const std::string& channel, const std::string& script_id,
                       bool has_priority, int priority, bool has_muted, bool muted, std::string& notice_out, size_t lang_idx = 0);
bool clear_hook_overrides(const bsx_interface&, std::string& notice_out, size_t lang_idx = 0);
struct HudPanelConfig {
    float alpha = 0.45f;
    float x = -1.0f;
    float y = -1.0f;
    float w = 0.0f;
    float h = 0.0f;
    bool solo = false;
    bool hide_when_closed = false;
};
bool panel_hud_config(const bsx_lua_ui_panel_v5&, HudPanelConfig& out) noexcept;
bool panel_hud_config(const bsx_lua_ui_panel_v6&, HudPanelConfig& out) noexcept;
bool panel_is_hud(const bsx_lua_ui_panel_v2&, float& alpha_out, float& x_out, float& y_out) noexcept;
bool panel_is_hud(const bsx_lua_ui_panel_v3&, float& alpha_out, float& x_out, float& y_out) noexcept;
bool panel_is_hud(const bsx_lua_ui_panel_v4&, float& alpha_out, float& x_out, float& y_out) noexcept;
bool panel_is_hud(const bsx_lua_ui_panel_v5&, float& alpha_out, float& x_out, float& y_out) noexcept;
bool panel_is_hud(const bsx_lua_ui_panel_v6&, float& alpha_out, float& x_out, float& y_out) noexcept;
bool model_has_hud(const Model&) noexcept;
bool model_has_pinned_hud(const Model&) noexcept;
bool model_has_solo_hud(const Model&) noexcept;
std::string hud_pos_key(std::string_view owner, std::string_view title);
OverlayHudState load_hud_state(const std::string& path);
bool save_hud_state(const std::string& path, const OverlayHudState&);
std::map<std::string, std::pair<float, float>> load_hud_positions(const std::string& path);
bool save_hud_positions(const std::string& path, const std::map<std::string, std::pair<float, float>>& positions);
bool submit_ui_action(const bsx_interface&, uint64_t panel_id, uint64_t widget_id,
                      uint32_t kind, bool bool_value, float float_value);
bool submit_ui_action_v2(const bsx_interface&, uint64_t panel_id, uint64_t widget_id,
                         uint32_t kind, bool bool_value, float float_value,
                         int32_t int_value, const char* text_utf8);
// The pages of C++ plugins that describe their settings (BSX.Settings/1), shaped like the panel a
// Lua script's bsx.ui.mcm makes, so both look and work the same. submit_ui_action_v3 sends what the
// player does on one back to the service.
bool is_settings_panel(uint64_t panel_id) noexcept;
inline constexpr uint32_t kWidgetFlagWholeNumber = 1u << 31; // overlay only: a slider without decimals
std::vector<bsx_lua_ui_panel_v6> settings_panels(const bsx_interface& api, size_t lang_idx);
bool submit_ui_action_v3(const bsx_interface&, uint64_t panel_id, uint64_t widget_id,
                         uint32_t kind, bool bool_value, float float_value,
                         int32_t int_value, const char* text_utf8,
                         const float* color_rgba4);
}
