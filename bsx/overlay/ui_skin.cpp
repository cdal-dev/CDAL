// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "ui_skin.hpp"
#include "service.h"
#include <bsx/lua_service.h>
#include <bsx/ui.h>
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>

namespace bsx::overlay {

namespace {

constexpr size_t kMaxSkinWidgets = 512u;
constexpr size_t kMaxWidgetKeyLen = 256u;
constexpr size_t kMaxWidgetLabelLen = 128u;
constexpr auto kDiskPollInterval = std::chrono::milliseconds(500);

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : static_cast<char>(c));
    }
    return out;
}

void write_err(std::string* out, const std::string& msg) {
    if (out) *out = msg;
}

void copy_cstr_bounded(const std::string& src, char* dst, size_t cap) noexcept {
    if (!dst || cap == 0) return;
    const size_t n = (std::min)(src.size(), cap - 1);
    if (n > 0) std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

std::string color_to_hex(const UiColor& c) {
    auto b = [](float f) -> unsigned {
        return static_cast<unsigned>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f));
    };
    char buf[16]{};
    const unsigned a = b(c.a);
    if (a == 255u) {
        std::snprintf(buf, sizeof buf, "#%02X%02X%02X", b(c.r), b(c.g), b(c.b));
    } else {
        std::snprintf(buf, sizeof buf, "#%02X%02X%02X%02X", b(c.r), b(c.g), b(c.b), a);
    }
    return buf;
}

bool read_optional_color(const JsonValue& obj, std::string_view key, UiColor& dst, std::string& err) {
    const auto* v = obj.find(key);
    if (!v || v->is_null()) return true;
    if (v->is_string() && v->str_val.empty()) return true;
    UiColor c;
    if (!parse_ui_color(*v, c)) {
        err = "invalid color for '" + std::string(key) + "'";
        return false;
    }
    dst = c;
    return true;
}

bool read_optional_float(const JsonValue& obj, std::string_view key,
                         std::optional<float>& dst, float lo, float hi, std::string& err) {
    const auto* v = obj.find(key);
    if (!v || v->is_null()) return true;
    if (!v->is_number() || !std::isfinite(v->num_val)) {
        err = "expected finite number for '" + std::string(key) + "'";
        return false;
    }
    dst = std::clamp(static_cast<float>(v->num_val), lo, hi);
    return true;
}

bool read_optional_bool(const JsonValue& obj, std::string_view key,
                        std::optional<bool>& dst, std::string& err) {
    const auto* v = obj.find(key);
    if (!v || v->is_null()) return true;
    if (!v->is_bool()) {
        err = "expected boolean for '" + std::string(key) + "'";
        return false;
    }
    dst = v->bool_val;
    return true;
}

bool is_reparse_point(const std::filesystem::path& p) noexcept {
    return is_reparse_point_path(p);
}

bool strip_skin_asset_prefix(std::string_view owner, std::string_view ref, std::string_view& out_filename) noexcept {
    out_filename = {};
    if (ref.empty() || !is_valid_skin_owner(owner)) return false;
    const size_t slash = ref.find_first_of("/\\");
    if (slash == std::string_view::npos) {
        out_filename = ref;
        return is_valid_skin_asset_filename(out_filename);
    }
    // Allow exact "assets/<owner>/<filename>" (matching skin's own owner) with no further subdirectories.
    const std::string_view seg0 = ref.substr(0, slash);
    if (to_lower_ascii(seg0) != "assets") return false;
    const std::string_view rest = ref.substr(slash + 1);
    const size_t slash2 = rest.find_first_of("/\\");
    if (slash2 == std::string_view::npos) return false;
    const std::string_view seg1 = rest.substr(0, slash2);
    if (seg1 != owner) return false;
    const std::string_view seg2 = rest.substr(slash2 + 1);
    if (seg2.find_first_of("/\\") != std::string_view::npos) return false;
    out_filename = seg2;
    return is_valid_skin_asset_filename(out_filename);
}

bool lua_widget_kind_from_name(std::string_view name, uint32_t& out) noexcept {
    const std::string low = to_lower_ascii(name);
    if (low == "text") { out = BSX_LUA_UI_TEXT; return true; }
    if (low == "separator") { out = BSX_LUA_UI_SEPARATOR; return true; }
    if (low == "button") { out = BSX_LUA_UI_BUTTON; return true; }
    if (low == "checkbox") { out = BSX_LUA_UI_CHECKBOX; return true; }
    if (low == "slider") { out = BSX_LUA_UI_SLIDER; return true; }
    if (low == "same_line") { out = BSX_LUA_UI_SAME_LINE; return true; }
    if (low == "progress") { out = BSX_LUA_UI_PROGRESS; return true; }
    if (low == "combo") { out = BSX_LUA_UI_COMBO; return true; }
    if (low == "input_text") { out = BSX_LUA_UI_INPUT_TEXT; return true; }
    if (low == "section") { out = BSX_LUA_UI_SECTION; return true; }
    if (low == "end_section") { out = BSX_LUA_UI_END_SECTION; return true; }
    if (low == "hud_config") { out = BSX_LUA_UI_HUD_CONFIG; return true; }
    if (low == "hotkey") { out = BSX_LUA_UI_HOTKEY; return true; }
    if (low == "color" || low == "color_picker") { out = BSX_LUA_UI_COLOR_PICKER; return true; }
    if (low == "begin_tab_bar") { out = BSX_LUA_UI_TAB_BAR; return true; }
    if (low == "tab") { out = BSX_LUA_UI_TAB_ITEM; return true; }
    if (low == "end_tab") { out = BSX_LUA_UI_END_TAB_ITEM; return true; }
    if (low == "end_tab_bar") { out = BSX_LUA_UI_END_TAB_BAR; return true; }
    if (low == "tooltip") { out = BSX_LUA_UI_TOOLTIP; return true; }
    if (low == "tree") { out = BSX_LUA_UI_TREE_NODE; return true; }
    if (low == "end_tree") { out = BSX_LUA_UI_END_TREE_NODE; return true; }
    if (low == "drag_float") { out = BSX_LUA_UI_DRAG_FLOAT; return true; }
    if (low == "multiline") { out = BSX_LUA_UI_MULTILINE; return true; }
    if (low == "begin_table") { out = BSX_LUA_UI_BEGIN_TABLE; return true; }
    if (low == "table_row") { out = BSX_LUA_UI_TABLE_ROW; return true; }
    if (low == "table_cell") { out = BSX_LUA_UI_TABLE_CELL; return true; }
    if (low == "end_table") { out = BSX_LUA_UI_END_TABLE; return true; }
    if (low == "colored_text") { out = BSX_LUA_UI_COLORED_TEXT; return true; }
    if (low == "begin_child") { out = BSX_LUA_UI_BEGIN_CHILD; return true; }
    if (low == "end_child") { out = BSX_LUA_UI_END_CHILD; return true; }
    if (low == "listbox") { out = BSX_LUA_UI_LISTBOX; return true; }
    if (low == "set_next_width") { out = BSX_LUA_UI_SET_WIDTH; return true; }
    if (low == "push_style_color") { out = BSX_LUA_UI_PUSH_STYLE_COLOR; return true; }
    if (low == "pop_style_color") { out = BSX_LUA_UI_POP_STYLE_COLOR; return true; }
    if (low == "text_wrapped") { out = BSX_LUA_UI_TEXT_WRAPPED; return true; }
    if (low == "separator_text") { out = BSX_LUA_UI_SEPARATOR_TEXT; return true; }
    if (low == "spacing") { out = BSX_LUA_UI_SPACING; return true; }
    if (low == "indent") { out = BSX_LUA_UI_INDENT; return true; }
    if (low == "unindent") { out = BSX_LUA_UI_UNINDENT; return true; }
    if (low == "begin_disabled") { out = BSX_LUA_UI_BEGIN_DISABLED; return true; }
    if (low == "end_disabled") { out = BSX_LUA_UI_END_DISABLED; return true; }
    if (low == "begin_form") { out = BSX_LUA_UI_BEGIN_FORM; return true; }
    if (low == "form_row") { out = BSX_LUA_UI_FORM_ROW; return true; }
    if (low == "end_form") { out = BSX_LUA_UI_END_FORM; return true; }
    return false;
}

template <size_t N>
void copy_sv_into_arr(std::string_view src, char (&dst)[N]) noexcept {
    std::memset(dst, 0, N);
    const size_t n = (std::min)(src.size(), N - 1);
    if (n > 0) std::memcpy(dst, src.data(), n);
}

bool read_bounded_file(const std::filesystem::path& p, size_t max_bytes, std::string& out) {
    out.clear();
    if (is_reparse_point(p)) return false;
    std::error_code ec;
    const auto sz = std::filesystem::file_size(p, ec);
    if (ec || sz == 0 || sz > max_bytes) return false;
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return false;
    out.resize(static_cast<size_t>(sz));
    ifs.read(out.data(), static_cast<std::streamsize>(sz));
    if (!ifs || static_cast<size_t>(ifs.gcount()) != static_cast<size_t>(sz)) {
        out.clear();
        return false;
    }
    // Strip optional UTF-8 BOM so externally saved files parse cleanly.
    if (out.size() >= 3 &&
        static_cast<unsigned char>(out[0]) == 0xEFu &&
        static_cast<unsigned char>(out[1]) == 0xBBu &&
        static_cast<unsigned char>(out[2]) == 0xBFu) {
        out.erase(0, 3);
    }
    return !out.empty();
}

int copy_json_out(const std::string& payload, char* out_utf8, size_t out_cap, size_t* out_len) noexcept {
    if (out_len) *out_len = payload.size();
    if (!out_utf8 && out_cap == 0) {
        return out_len ? 1 : 0;
    }
    if (!out_utf8 || out_cap == 0) {
        return 0;
    }
    if (out_cap <= payload.size()) {
        out_utf8[0] = '\0';
        return 0;
    }
    if (!payload.empty()) {
        std::memcpy(out_utf8, payload.data(), payload.size());
    }
    out_utf8[payload.size()] = '\0';
    return 1;
}

} // namespace

bool is_valid_skin_owner(std::string_view owner) noexcept {
    if (owner.empty() || owner.size() > BSX_UI_SKIN_MAX_OWNER_LEN) return false;
    if (owner == "." || owner.find("..") != std::string_view::npos) return false;
    if (owner.front() == '.' || owner.back() == '.') return false;
    for (unsigned char c : owner) {
        const bool ok = (c >= 'A' && c <= 'Z') ||
                        (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') ||
                        c == '_' || c == '.' || c == '-';
        if (!ok) return false;
    }
    return true;
}

bool is_valid_skin_asset_filename(std::string_view filename) noexcept {
    if (filename.empty() || filename.size() > 128u) return false;
    if (filename == "." || filename == ".." || filename.find("..") != std::string_view::npos) return false;
    if (filename.front() == '.' || filename.back() == '.' || filename.front() == ' ' || filename.back() == ' ') {
        return false;
    }
    for (unsigned char c : filename) {
        if (c < 0x20u || c == 0x7Fu || c == '/' || c == '\\' || c == ':' ||
            c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            return false;
        }
    }
    const size_t dot = filename.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= filename.size()) return false;
    const std::string ext = to_lower_ascii(filename.substr(dot));
    return is_allowed_image_extension(ext);
}

bool is_valid_skin_asset_ref(std::string_view owner, std::string_view ref) noexcept {
    std::string_view fname;
    return strip_skin_asset_prefix(owner, ref, fname);
}

bool resolve_skin_asset_path(const std::filesystem::path& skins_dir,
                             std::string_view owner,
                             std::string_view rel_path_utf8,
                             std::filesystem::path& out_path,
                             std::string* out_err) {
    out_path.clear();
    if (skins_dir.empty()) {
        write_err(out_err, "skin directory is empty");
        return false;
    }
    if (!is_valid_skin_owner(owner)) {
        write_err(out_err, "invalid skin owner");
        return false;
    }
    std::string_view filename;
    if (!strip_skin_asset_prefix(owner, rel_path_utf8, filename)) {
        write_err(out_err, "invalid or escaped skin asset filename");
        return false;
    }
    if (is_reparse_point_path(skins_dir)) {
        write_err(out_err, "skins directory cannot be a symlink or reparse point");
        return false;
    }
    const std::filesystem::path assets_dir = skins_dir / "assets";
    if (is_reparse_point_path(assets_dir)) {
        write_err(out_err, "skin assets directory cannot be a symlink or reparse point");
        return false;
    }
    const std::filesystem::path owner_dir = assets_dir / std::filesystem::u8path(owner);
    if (is_reparse_point_path(owner_dir)) {
        write_err(out_err, "owner assets directory cannot be a symlink or reparse point");
        return false;
    }
    return resolve_confined_asset_path(owner_dir.u8string(), filename, AssetKind::Image, out_path, out_err);
}

const char* skin_window_mode_name(UiSkinWindowMode mode) noexcept {
    switch (mode) {
    case UiSkinWindowMode::Hub: return "hub";
    case UiSkinWindowMode::Solo: return "solo";
    case UiSkinWindowMode::Inherit:
    default: return "inherit";
    }
}

const char* skin_deco_kind_name(UiSkinDecoKind kind) noexcept {
    switch (kind) {
    case UiSkinDecoKind::Image: return "image";
    case UiSkinDecoKind::NineSlice: return "nine_slice";
    case UiSkinDecoKind::Rect: return "rect";
    case UiSkinDecoKind::Line: return "line";
    case UiSkinDecoKind::Circle: return "circle";
    case UiSkinDecoKind::Arc: return "arc";
    case UiSkinDecoKind::Crosshair: return "crosshair";
    case UiSkinDecoKind::Text: return "text";
    default: return "rect";
    }
}

bool parse_skin_deco_kind(std::string_view s, UiSkinDecoKind& out) noexcept {
    const std::string low = to_lower_ascii(s);
    if (low == "image") { out = UiSkinDecoKind::Image; return true; }
    if (low == "nine_slice") { out = UiSkinDecoKind::NineSlice; return true; }
    if (low == "rect") { out = UiSkinDecoKind::Rect; return true; }
    if (low == "line") { out = UiSkinDecoKind::Line; return true; }
    if (low == "circle") { out = UiSkinDecoKind::Circle; return true; }
    if (low == "arc") { out = UiSkinDecoKind::Arc; return true; }
    if (low == "crosshair") { out = UiSkinDecoKind::Crosshair; return true; }
    if (low == "text") { out = UiSkinDecoKind::Text; return true; }
    return false;
}

const char* skin_deco_layer_name(UiSkinDecoLayer layer) noexcept {
    switch (layer) {
    case UiSkinDecoLayer::MenuBg: return "menu_bg";
    case UiSkinDecoLayer::MenuFg: return "menu_fg";
    case UiSkinDecoLayer::Hud: return "hud";
    default: return "menu_bg";
    }
}

bool parse_skin_deco_layer(std::string_view s, UiSkinDecoLayer& out) noexcept {
    const std::string low = to_lower_ascii(s);
    if (low.empty() || low == "menu_bg") { out = UiSkinDecoLayer::MenuBg; return true; }
    if (low == "menu_fg") { out = UiSkinDecoLayer::MenuFg; return true; }
    if (low == "hud") { out = UiSkinDecoLayer::Hud; return true; }
    return false;
}

const char* lua_widget_kind_name(uint32_t raw_kind) noexcept {
    switch (raw_kind) {
    case BSX_LUA_UI_TEXT: return "text";
    case BSX_LUA_UI_SEPARATOR: return "separator";
    case BSX_LUA_UI_BUTTON: return "button";
    case BSX_LUA_UI_CHECKBOX: return "checkbox";
    case BSX_LUA_UI_SLIDER: return "slider";
    case BSX_LUA_UI_SAME_LINE: return "same_line";
    case BSX_LUA_UI_PROGRESS: return "progress";
    case BSX_LUA_UI_COMBO: return "combo";
    case BSX_LUA_UI_INPUT_TEXT: return "input_text";
    case BSX_LUA_UI_SECTION: return "section";
    case BSX_LUA_UI_END_SECTION: return "end_section";
    case BSX_LUA_UI_HUD_CONFIG: return "hud_config";
    case BSX_LUA_UI_HOTKEY: return "hotkey";
    case BSX_LUA_UI_COLOR_PICKER: return "color";
    case BSX_LUA_UI_TAB_BAR: return "begin_tab_bar";
    case BSX_LUA_UI_TAB_ITEM: return "tab";
    case BSX_LUA_UI_END_TAB_ITEM: return "end_tab";
    case BSX_LUA_UI_END_TAB_BAR: return "end_tab_bar";
    case BSX_LUA_UI_TOOLTIP: return "tooltip";
    case BSX_LUA_UI_TREE_NODE: return "tree";
    case BSX_LUA_UI_END_TREE_NODE: return "end_tree";
    case BSX_LUA_UI_DRAG_FLOAT: return "drag_float";
    case BSX_LUA_UI_MULTILINE: return "multiline";
    case BSX_LUA_UI_BEGIN_TABLE: return "begin_table";
    case BSX_LUA_UI_TABLE_ROW: return "table_row";
    case BSX_LUA_UI_TABLE_CELL: return "table_cell";
    case BSX_LUA_UI_END_TABLE: return "end_table";
    case BSX_LUA_UI_COLORED_TEXT: return "colored_text";
    case BSX_LUA_UI_BEGIN_CHILD: return "begin_child";
    case BSX_LUA_UI_END_CHILD: return "end_child";
    case BSX_LUA_UI_LISTBOX: return "listbox";
    case BSX_LUA_UI_SET_WIDTH: return "set_next_width";
    case BSX_LUA_UI_PUSH_STYLE_COLOR: return "push_style_color";
    case BSX_LUA_UI_POP_STYLE_COLOR: return "pop_style_color";
    case BSX_LUA_UI_TEXT_WRAPPED: return "text_wrapped";
    case BSX_LUA_UI_SEPARATOR_TEXT: return "separator_text";
    case BSX_LUA_UI_SPACING: return "spacing";
    case BSX_LUA_UI_INDENT: return "indent";
    case BSX_LUA_UI_UNINDENT: return "unindent";
    case BSX_LUA_UI_BEGIN_DISABLED: return "begin_disabled";
    case BSX_LUA_UI_END_DISABLED: return "end_disabled";
    case BSX_LUA_UI_BEGIN_FORM: return "begin_form";
    case BSX_LUA_UI_FORM_ROW: return "form_row";
    case BSX_LUA_UI_END_FORM: return "end_form";
    default: return "unknown";
    }
}

const char* overlay_widget_kind_name(uint32_t raw_kind, bool is_native) noexcept {
    if (!is_native) return lua_widget_kind_name(raw_kind);
    switch (raw_kind) {
    case BSX_OVERLAY_UI_TEXT: return "text";
    case BSX_OVERLAY_UI_SEPARATOR: return "separator";
    case BSX_OVERLAY_UI_SAME_LINE: return "same_line";
    case BSX_OVERLAY_UI_PROGRESS: return "progress";
    case BSX_OVERLAY_UI_BUTTON: return "button";
    case BSX_OVERLAY_UI_CHECKBOX: return "checkbox";
    case BSX_OVERLAY_UI_SLIDER: return "slider";
    case BSX_OVERLAY_UI_COMBO: return "combo";
    case BSX_OVERLAY_UI_INPUT_TEXT: return "input_text";
    case BSX_OVERLAY_UI_SECTION: return "section";
    case BSX_OVERLAY_UI_END_SECTION: return "end_section";
    default: return "unknown";
    }
}

std::string_view clean_widget_visible_label(std::string_view raw_label) noexcept {
    const size_t pos = raw_label.find("##");
    return pos == std::string_view::npos ? raw_label : raw_label.substr(0, pos);
}

std::string make_widget_skin_key(const char* kind_name,
                                 std::string_view raw_label,
                                 std::map<std::string, uint32_t>& seen_counts) {
    const std::string_view kname = (kind_name && kind_name[0]) ? std::string_view(kind_name) : std::string_view("unknown");
    const std::string_view vis = clean_widget_visible_label(raw_label);
    std::string base;
    base.reserve(kname.size() + 1 + vis.size());
    base.append(kname);
    base.push_back(':');
    base.append(vis);
    const uint32_t occ = ++seen_counts[base];
    if (occ <= 1u) return base;
    return base + "#" + std::to_string(occ);
}

bool PlayerPage::load(const std::string& owner, std::string source, std::string& err) {
    if (!store.mount_json(owner.c_str(), "player_page", source.c_str(), "", nullptr, nullptr, &err)) return false;
    const auto docs = store.snapshot_for_render();
    if (docs.size() != 1 || docs[0].doc->surfaces.size() != 1) {
        err = "player_page needs exactly one surface";
        return false;
    }
    const auto& doc = *docs[0].doc;
    title = doc.surfaces.front().title.empty() ? doc.title : doc.surfaces.front().title;
    json = std::move(source);
    return true;
}

bool parse_ui_skin_json(std::string_view owner,
                        std::string_view json_utf8,
                        UiSkin& out,
                        std::string& err) {
    err.clear();
    if (!is_valid_skin_owner(owner)) {
        err = "invalid skin owner";
        return false;
    }
    if (json_utf8.empty()) {
        err = "empty skin JSON";
        return false;
    }
    if (json_utf8.size() > BSX_UI_SKIN_MAX_JSON_BYTES) {
        err = "skin JSON exceeds 64 KiB limit";
        return false;
    }

    // Strip optional UTF-8 BOM before parsing.
    if (json_utf8.size() >= 3 &&
        static_cast<unsigned char>(json_utf8[0]) == 0xEFu &&
        static_cast<unsigned char>(json_utf8[1]) == 0xBBu &&
        static_cast<unsigned char>(json_utf8[2]) == 0xBFu) {
        json_utf8.remove_prefix(3);
    }

    JsonValue root;
    if (!parse_json(json_utf8, root, err, BSX_UI_SKIN_MAX_JSON_BYTES, 16, 8192)) {
        return false;
    }
    if (!root.is_object()) {
        err = "skin root must be a JSON object";
        return false;
    }

    const auto* schema = root.find("schema");
    if (!schema || !schema->is_string() || schema->str_val != BSX_UI_SKIN_SCHEMA_V1) {
        err = "schema must be \"bsx.skin/1\"";
        return false;
    }

    if (const auto* json_owner = root.find("owner"); json_owner && !json_owner->is_null()) {
        if (!json_owner->is_string()) {
            err = "owner field must be a string";
            return false;
        }
        if (!json_owner->str_val.empty() && !is_valid_skin_owner(json_owner->str_val)) {
            err = "owner field in JSON is invalid";
            return false;
        }
        if (!json_owner->str_val.empty() && json_owner->str_val != owner) {
            err = "owner field in JSON does not match target owner";
            return false;
        }
    }

    UiSkin skin;
    skin.owner = std::string(owner);
    skin.enabled = true;

    if (const auto* en = root.find("enabled"); en && !en->is_null()) {
        if (!en->is_bool()) {
            err = "enabled must be a boolean";
            return false;
        }
        skin.enabled = en->bool_val;
    }

    if (const auto* page = root.find("player_page")) {
        skin.use_default_page = false;
        if (page->is_object()) {
            skin.player_page = std::make_shared<PlayerPage>();
            if (!skin.player_page->load(skin.owner, serialize_json(*page), err)) return false;
        } else if (!page->is_bool() || page->bool_val) {
            err = "player_page must be a bsx.ui/1 object or false";
            return false;
        }
    }

    if (const auto* win = root.find("window"); win && !win->is_null()) {
        if (!win->is_object()) {
            err = "window must be an object";
            return false;
        }
        if (const auto* mode = win->find("mode"); mode && !mode->is_null()) {
            if (!mode->is_string()) {
                err = "window.mode must be a string";
                return false;
            }
            const std::string low = to_lower_ascii(mode->str_val);
            if (low.empty() || low == "inherit") skin.window.mode = UiSkinWindowMode::Inherit;
            else if (low == "hub") skin.window.mode = UiSkinWindowMode::Hub;
            else if (low == "solo") skin.window.mode = UiSkinWindowMode::Solo;
            else {
                err = "window.mode must be \"inherit\", \"hub\", or \"solo\"";
                return false;
            }
        }
        const auto read_heading = [&](const char* key, std::string& value, size_t limit) {
            const auto* v = win->find(key);
            if (!v || v->is_null()) return true;
            if (!v->is_string() || v->str_val.size() > limit ||
                v->str_val.find_first_of("\r\n") != std::string::npos) {
                err = std::string("Invalid single-line menu field: ") + key;
                return false;
            }
            value = v->str_val;
            return true;
        };
        if (!read_heading("hub_title", skin.window.hub_title, 256) ||
            !read_heading("wordmark", skin.window.wordmark, 256) ||
            !read_heading("heading", skin.window.heading, 256) ||
            !read_heading("subtitle", skin.window.subtitle, 512) ||
            !read_heading("emblem", skin.window.emblem, 16)) return false;
        if (!read_optional_bool(*win, "show_hub_title", skin.window.show_hub_title, err)) return false;
        if (!read_optional_bool(*win, "show_brand", skin.window.show_brand, err)) return false;
        if (!read_optional_bool(*win, "show_banner", skin.window.show_banner, err)) return false;
        if (!read_optional_bool(*win, "place_hub", skin.window.place_hub, err)) return false;
        if (!read_optional_float(*win, "placement_scale", skin.window.placement_scale, 0.0f, 2.0f, err)) return false;
        if (!read_optional_float(*win, "section_min_width", skin.window.section_min_width, 0.0f, 4096.0f, err)) return false;
        const float basis = skin.window.placement_scale.value_or(0.0f);
        if (basis != 0.0f && basis < 0.85f) {
            err = "window.placement_scale must be 0 or between 0.85 and 2";
            return false;
        }
        if (skin.window.hub_title.find("##") != std::string::npos) {
            err = "Hub title cannot contain ##";
            return false;
        }
        const auto& mark = skin.window.emblem;
        if (!mark.empty() && mark != "camera" && mark != "compass" && mark != "sliders" && mark != "spark") {
            err = "Unknown window.emblem";
            return false;
        }
        if (!read_optional_float(*win, "x", skin.window.x, -1.0f, 16384.0f, err)) return false;
        if (!read_optional_float(*win, "y", skin.window.y, -1.0f, 16384.0f, err)) return false;
        if (!read_optional_float(*win, "w", skin.window.w, 0.0f, 7680.0f, err)) return false;
        if (!read_optional_float(*win, "h", skin.window.h, 0.0f, 4320.0f, err)) return false;
        if (!read_optional_float(*win, "alpha", skin.window.alpha, 0.15f, 1.0f, err)) return false;
        if (!read_optional_bool(*win, "no_title_bar", skin.window.no_title_bar, err)) return false;
        if (!read_optional_bool(*win, "resizable", skin.window.resizable, err)) return false;
        if (const auto* bg_img = win->find("bg_image"); bg_img && !bg_img->is_null()) {
            if (!bg_img->is_string()) {
                err = "window.bg_image must be a string";
                return false;
            }
            if (!bg_img->str_val.empty()) {
                if (!is_valid_skin_asset_ref(owner, bg_img->str_val)) {
                    err = "window.bg_image must be a confined image filename under assets/<owner>/";
                    return false;
                }
                skin.window.bg_image = bg_img->str_val;
            }
        }
        if (const auto* bg_fit = win->find("bg_fit"); bg_fit && !bg_fit->is_null()) {
            if (!bg_fit->is_string() || !parse_ui_image_fit(bg_fit->str_val, skin.window.bg_fit)) {
                err = "window.bg_fit must be \"stretch\", \"cover\", \"contain\", or \"tile\"";
                return false;
            }
        }
        if (!read_optional_float(*win, "bg_opacity", skin.window.bg_opacity, 0.0f, 1.0f, err)) return false;
        if (!read_optional_color(*win, "bg_tint", skin.window.bg_tint, err)) return false;
        if (const auto* ns = win->find("nine_slice"); ns && !ns->is_null()) {
            if (!parse_ui_nine_slice(*ns, skin.window.nine_slice, err)) return false;
            if (skin.window.nine_slice.active && !is_valid_skin_asset_ref(owner, skin.window.nine_slice.image)) {
                err = "window.nine_slice.image must be a confined image filename under assets/<owner>/";
                return false;
            }
        }
        if (const auto* hdr_img = win->find("header_image"); hdr_img && !hdr_img->is_null()) {
            if (!hdr_img->is_string()) {
                err = "window.header_image must be a string";
                return false;
            }
            if (!hdr_img->str_val.empty()) {
                if (!is_valid_skin_asset_ref(owner, hdr_img->str_val)) {
                    err = "window.header_image must be a confined image filename under assets/<owner>/";
                    return false;
                }
                skin.window.header_image = hdr_img->str_val;
            }
        }
        if (!read_optional_float(*win, "header_height", skin.window.header_height, 16.0f, 160.0f, err)) return false;
        if (const auto* rep = win->find("replace_default_ui"); rep && !rep->is_null()) {
            if (!rep->is_bool()) {
                err = "window.replace_default_ui must be a boolean";
                return false;
            }
            skin.window.replace_default_ui = rep->bool_val;
        }
    }

    if (const auto* st = root.find("style"); st && !st->is_null()) {
        if (!st->is_object()) {
            err = "style must be an object";
            return false;
        }
        if (!read_optional_color(*st, "window_bg", skin.style.window_bg, err)) return false;
        if (!read_optional_color(*st, "child_bg", skin.style.child_bg, err)) return false;
        if (!read_optional_color(*st, "frame_bg", skin.style.frame_bg, err)) return false;
        if (!read_optional_color(*st, "header", skin.style.header, err)) return false;
        if (!read_optional_color(*st, "border", skin.style.border, err)) return false;
        if (!read_optional_color(*st, "text", skin.style.text, err)) return false;
        if (!read_optional_color(*st, "text_muted", skin.style.text_muted, err)) return false;
        if (!read_optional_color(*st, "accent", skin.style.accent, err)) return false;
        if (!read_optional_color(*st, "title_bg", skin.style.title_bg, err)) return false;
        if (!read_optional_color(*st, "check_mark", skin.style.check_mark, err)) return false;
        if (!read_optional_color(*st, "slider_grab", skin.style.slider_grab, err)) return false;
        if (!read_optional_color(*st, "tab", skin.style.tab, err)) return false;

        if (!read_optional_float(*st, "radius", skin.style.radius, 0.0f, 24.0f, err)) return false;
        if (!read_optional_float(*st, "border_width", skin.style.border_width, 0.0f, 8.0f, err)) return false;
        if (!read_optional_float(*st, "padding_x", skin.style.padding_x, 0.0f, 48.0f, err)) return false;
        if (!read_optional_float(*st, "padding_y", skin.style.padding_y, 0.0f, 48.0f, err)) return false;
        if (!read_optional_float(*st, "spacing_x", skin.style.spacing_x, 0.0f, 48.0f, err)) return false;
        if (!read_optional_float(*st, "spacing_y", skin.style.spacing_y, 0.0f, 48.0f, err)) return false;
        if (!read_optional_float(*st, "row_divider_opacity", skin.style.row_divider_opacity, 0.0f, 1.0f, err)) return false;
        if (!read_optional_float(*st, "frame_padding_x", skin.style.frame_padding_x, 0.0f, 32.0f, err)) return false;
        if (!read_optional_float(*st, "frame_padding_y", skin.style.frame_padding_y, 0.0f, 32.0f, err)) return false;
        if (!read_optional_float(*st, "font_scale", skin.style.font_scale, 0.5f, 2.5f, err)) return false;
    }

    if (const auto* wmap = root.find("widgets"); wmap && !wmap->is_null()) {
        if (!wmap->is_object()) {
            err = "widgets must be an object";
            return false;
        }
        if (wmap->obj_val.size() > kMaxSkinWidgets) {
            err = "widgets map exceeds maximum entry count";
            return false;
        }
        for (const auto& [wkey, wval] : wmap->obj_val) {
            if (wkey.empty() || wkey.size() > kMaxWidgetKeyLen) {
                err = "invalid widget override key length";
                return false;
            }
            if (!wval.is_object()) {
                err = "widget override entry must be an object";
                return false;
            }
            UiWidgetSkin ov;
            if (const auto* hid = wval.find("hidden"); hid && !hid->is_null()) {
                if (!hid->is_bool()) {
                    err = "widget.hidden must be a boolean";
                    return false;
                }
                ov.hidden = hid->bool_val;
            }
            if (const auto* lbl = wval.find("label"); lbl && !lbl->is_null()) {
                if (!lbl->is_string()) {
                    err = "widget.label must be a string";
                    return false;
                }
                if (!lbl->str_val.empty()) {
                    if (lbl->str_val.size() > kMaxWidgetLabelLen) {
                        ov.label = lbl->str_val.substr(0, kMaxWidgetLabelLen);
                    } else {
                        ov.label = lbl->str_val;
                    }
                }
            }
            if (!read_optional_color(wval, "accent", ov.accent, err)) return false;
            if (const auto* wid = wval.find("width"); wid && !wid->is_null()) {
                if (!wid->is_number() || !std::isfinite(wid->num_val)) {
                    err = "widget.width must be a finite number";
                    return false;
                }
                const float fv = static_cast<float>(wid->num_val);
                if (fv < 0.0f) {
                    ov.width = -1.0f;
                } else if (fv > 0.0f) {
                    ov.width = std::clamp(fv, 24.0f, 2048.0f);
                }
            }
            if (const auto* hgt = wval.find("height"); hgt && !hgt->is_null()) {
                if (!hgt->is_number() || !std::isfinite(hgt->num_val)) {
                    err = "widget.height must be a finite number";
                    return false;
                }
                const float fv = static_cast<float>(hgt->num_val);
                if (fv > 0.0f) {
                    ov.height = std::clamp(fv, 16.0f, 600.0f);
                }
            }
            if (!read_optional_float(wval,"offset_x",ov.offset_x,-16384.f,16384.f,err) ||
                !read_optional_float(wval,"offset_y",ov.offset_y,-16384.f,16384.f,err)) return false;
            skin.widgets[wkey] = std::move(ov);
        }
    }

    if (const auto* decos = root.find("decorations"); decos && !decos->is_null()) {
        if (!decos->is_array()) {
            err = "decorations must be an array";
            return false;
        }
        if (decos->arr_val.size() > kMaxSkinDecorations) {
            err = "decorations array exceeds maximum count of 32";
            return false;
        }
        skin.decorations.reserve(decos->arr_val.size());
        for (size_t di = 0; di < decos->arr_val.size(); ++di) {
            const auto& dv = decos->arr_val[di];
            if (!dv.is_object()) {
                err = "decoration entry must be an object";
                return false;
            }
            UiSkinDecoration d;
            if (const auto* idv = dv.find("id"); idv && !idv->is_null()) {
                if (!idv->is_string()) {
                    err = "decoration.id must be a string";
                    return false;
                }
                d.id = idv->str_val.substr(0, 64u);
            }
            if (d.id.empty()) d.id = "deco_" + std::to_string(di);

            if (const auto* kv = dv.find("kind"); kv && !kv->is_null()) {
                if (!kv->is_string() || !parse_skin_deco_kind(kv->str_val, d.kind)) {
                    err = "invalid decoration.kind";
                    return false;
                }
            }
            if (const auto* lv = dv.find("layer"); lv && !lv->is_null()) {
                if (!lv->is_string() || !parse_skin_deco_layer(lv->str_val, d.layer)) {
                    err = "invalid decoration.layer";
                    return false;
                }
            }
            if (const auto* av = dv.find("anchor"); av && !av->is_null()) {
                if (!av->is_string() || !parse_ui_anchor(av->str_val, d.anchor)) {
                    err = "invalid decoration.anchor";
                    return false;
                }
            }
            auto read_deco_f = [&](std::string_view key, float& dst, float lo, float hi) -> bool {
                std::optional<float> tmp;
                if (!read_optional_float(dv, key, tmp, lo, hi, err)) return false;
                if (tmp) dst = *tmp;
                return true;
            };
            if (!read_deco_f("x", d.x, -8192.0f, 8192.0f)) return false;
            if (!read_deco_f("y", d.y, -8192.0f, 8192.0f)) return false;
            if (!read_deco_f("w", d.w, 0.0f, 8192.0f)) return false;
            if (!read_deco_f("h", d.h, 0.0f, 8192.0f)) return false;
            if (!read_deco_f("border_width", d.border_width, 0.0f, 32.0f)) return false;
            if (!read_deco_f("radius", d.radius, 0.0f, 4096.0f)) return false;
            if (!read_deco_f("opacity", d.opacity, 0.0f, 1.0f)) return false;
            if (!read_deco_f("font_size", d.font_size, 8.0f, 128.0f)) return false;
            if (!read_deco_f("start_angle", d.start_angle, -720.0f, 720.0f)) return false;
            if (!read_deco_f("end_angle", d.end_angle, -720.0f, 720.0f)) return false;

            if (const auto* img = dv.find("image"); img && !img->is_null()) {
                if (!img->is_string()) {
                    err = "decoration.image must be a string";
                    return false;
                }
                if (!img->str_val.empty()) {
                    if (!is_valid_skin_asset_ref(owner, img->str_val)) {
                        err = "decoration.image must be a confined image filename under assets/<owner>/";
                        return false;
                    }
                    d.image = img->str_val;
                }
            }
            if (const auto* fitv = dv.find("fit"); fitv && !fitv->is_null()) {
                if (!fitv->is_string() || !parse_ui_image_fit(fitv->str_val, d.fit)) {
                    err = "invalid decoration.fit";
                    return false;
                }
            }
            if (const auto* nsv = dv.find("nine_slice"); nsv && !nsv->is_null()) {
                if (!parse_ui_nine_slice(*nsv, d.nine_slice, err)) return false;
                if (d.nine_slice.image.empty() && !d.image.empty()) {
                    d.nine_slice.image = d.image;
                    d.nine_slice.active = true;
                }
                if (d.nine_slice.active && !is_valid_skin_asset_ref(owner, d.nine_slice.image)) {
                    err = "decoration.nine_slice.image must be a confined image filename under assets/<owner>/";
                    return false;
                }
            }
            if (!read_optional_color(dv, "color", d.color, err)) return false;
            if (!read_optional_color(dv, "border_color", d.border_color, err)) return false;
            if (const auto* tv = dv.find("text"); tv && !tv->is_null()) {
                if (!tv->is_string()) {
                    err = "decoration.text must be a string";
                    return false;
                }
                d.text = tv->str_val.size() > 256u ? tv->str_val.substr(0, 256u) : tv->str_val;
            }
            std::optional<bool> vig, vim;
            if (!read_optional_bool(dv, "visible_in_gameplay", vig, err)) return false;
            if (!read_optional_bool(dv, "visible_in_menu", vim, err)) return false;
            if (vig) d.visible_in_gameplay = *vig;
            if (vim) d.visible_in_menu = *vim;

            skin.decorations.push_back(std::move(d));
        }
    }

    skin.raw_json.assign(json_utf8.data(), json_utf8.size());
    out = std::move(skin);
    return true;
}

std::string serialize_ui_skin_json(const UiSkin& skin) {
    JsonValue root = JsonValue::make_object();
    if (skin.player_page) {
        JsonValue page;
        std::string err;
        if (parse_json(skin.player_page->json, page, err, BSX_UI_SKIN_MAX_JSON_BYTES, 16, 8192))
            root.set("player_page", std::move(page));
    } else if (!skin.use_default_page) root.set("player_page", JsonValue::make_bool(false));
    root.set("schema", JsonValue::make_string(BSX_UI_SKIN_SCHEMA_V1));
    root.set("owner", JsonValue::make_string(skin.owner));
    root.set("enabled", JsonValue::make_bool(skin.enabled));

    JsonValue win = JsonValue::make_object();
    win.set("mode", JsonValue::make_string(skin_window_mode_name(skin.window.mode)));
    if (skin.window.show_hub_title) win.set("show_hub_title", JsonValue::make_bool(*skin.window.show_hub_title));
    if (skin.window.show_brand) win.set("show_brand", JsonValue::make_bool(*skin.window.show_brand));
    if (skin.window.show_banner) win.set("show_banner", JsonValue::make_bool(*skin.window.show_banner));
    if (skin.window.place_hub) win.set("place_hub", JsonValue::make_bool(*skin.window.place_hub));
    if (!skin.window.hub_title.empty()) win.set("hub_title", JsonValue::make_string(skin.window.hub_title));
    if (!skin.window.wordmark.empty()) win.set("wordmark", JsonValue::make_string(skin.window.wordmark));
    if (!skin.window.heading.empty()) win.set("heading", JsonValue::make_string(skin.window.heading));
    if (!skin.window.subtitle.empty()) win.set("subtitle", JsonValue::make_string(skin.window.subtitle));
    if (!skin.window.emblem.empty()) win.set("emblem", JsonValue::make_string(skin.window.emblem));
    if (skin.window.section_min_width) win.set("section_min_width", JsonValue::make_number(*skin.window.section_min_width));
    if (skin.window.placement_scale) win.set("placement_scale", JsonValue::make_number(*skin.window.placement_scale));
    if (skin.window.x) win.set("x", JsonValue::make_number(*skin.window.x));
    if (skin.window.y) win.set("y", JsonValue::make_number(*skin.window.y));
    if (skin.window.w) win.set("w", JsonValue::make_number(*skin.window.w));
    if (skin.window.h) win.set("h", JsonValue::make_number(*skin.window.h));
    if (skin.window.alpha) win.set("alpha", JsonValue::make_number(*skin.window.alpha));
    if (skin.window.no_title_bar) win.set("no_title_bar", JsonValue::make_bool(*skin.window.no_title_bar));
    if (skin.window.resizable) win.set("resizable", JsonValue::make_bool(*skin.window.resizable));
    if (!skin.window.bg_image.empty()) {
        win.set("bg_image", JsonValue::make_string(skin.window.bg_image));
        win.set("bg_fit", JsonValue::make_string(ui_image_fit_name(skin.window.bg_fit)));
    }
    if (skin.window.bg_opacity) win.set("bg_opacity", JsonValue::make_number(*skin.window.bg_opacity));
    if (skin.window.bg_tint.set) win.set("bg_tint", JsonValue::make_string(color_to_hex(skin.window.bg_tint)));
    if (skin.window.nine_slice.active) win.set("nine_slice", serialize_ui_nine_slice(skin.window.nine_slice));
    if (!skin.window.header_image.empty()) win.set("header_image", JsonValue::make_string(skin.window.header_image));
    if (skin.window.header_height) win.set("header_height", JsonValue::make_number(*skin.window.header_height));
    if (skin.window.replace_default_ui) win.set("replace_default_ui", JsonValue::make_bool(true));
    root.set("window", std::move(win));

    JsonValue st = JsonValue::make_object();
    auto put_col = [&](const char* k, const UiColor& c) {
        if (c.set) st.set(k, JsonValue::make_string(color_to_hex(c)));
    };
    auto put_opt = [&](const char* k, const std::optional<float>& v) {
        if (v) st.set(k, JsonValue::make_number(*v));
    };
    put_col("window_bg", skin.style.window_bg);
    put_col("child_bg", skin.style.child_bg);
    put_col("frame_bg", skin.style.frame_bg);
    put_col("header", skin.style.header);
    put_col("border", skin.style.border);
    put_col("text", skin.style.text);
    put_col("text_muted", skin.style.text_muted);
    put_col("accent", skin.style.accent);
    put_col("title_bg", skin.style.title_bg);
    put_col("check_mark", skin.style.check_mark);
    put_col("slider_grab", skin.style.slider_grab);
    put_col("tab", skin.style.tab);
    put_opt("radius", skin.style.radius);
    put_opt("border_width", skin.style.border_width);
    put_opt("padding_x", skin.style.padding_x);
    put_opt("padding_y", skin.style.padding_y);
    put_opt("spacing_x", skin.style.spacing_x);
    put_opt("spacing_y", skin.style.spacing_y);
    put_opt("row_divider_opacity", skin.style.row_divider_opacity);
    put_opt("frame_padding_x", skin.style.frame_padding_x);
    put_opt("frame_padding_y", skin.style.frame_padding_y);
    put_opt("font_scale", skin.style.font_scale);
    root.set("style", std::move(st));

    JsonValue wmap = JsonValue::make_object();
    for (const auto& [k, ov] : skin.widgets) {
        JsonValue wv = JsonValue::make_object();
        if (ov.hidden) wv.set("hidden", JsonValue::make_bool(true));
        if (ov.label && !ov.label->empty()) wv.set("label", JsonValue::make_string(*ov.label));
        if (ov.accent.set) wv.set("accent", JsonValue::make_string(color_to_hex(ov.accent)));
        if (ov.width) wv.set("width", JsonValue::make_number(*ov.width));
        if (ov.height) wv.set("height", JsonValue::make_number(*ov.height));
        wmap.set(k, std::move(wv));
    }
    root.set("widgets", std::move(wmap));

    if (!skin.decorations.empty()) {
        JsonValue decos = JsonValue::make_array();
        decos.arr_val.reserve(skin.decorations.size());
        for (const auto& d : skin.decorations) {
            JsonValue dv = JsonValue::make_object();
            dv.set("id", JsonValue::make_string(d.id));
            dv.set("kind", JsonValue::make_string(skin_deco_kind_name(d.kind)));
            dv.set("layer", JsonValue::make_string(skin_deco_layer_name(d.layer)));
            dv.set("anchor", JsonValue::make_string(ui_anchor_name(d.anchor)));
            dv.set("x", JsonValue::make_number(d.x));
            dv.set("y", JsonValue::make_number(d.y));
            dv.set("w", JsonValue::make_number(d.w));
            dv.set("h", JsonValue::make_number(d.h));
            if (!d.image.empty()) {
                dv.set("image", JsonValue::make_string(d.image));
                dv.set("fit", JsonValue::make_string(ui_image_fit_name(d.fit)));
            }
            if (d.nine_slice.active) dv.set("nine_slice", serialize_ui_nine_slice(d.nine_slice));
            if (d.color.set) dv.set("color", JsonValue::make_string(color_to_hex(d.color)));
            if (d.border_color.set) dv.set("border_color", JsonValue::make_string(color_to_hex(d.border_color)));
            if (d.border_width != 1.0f) dv.set("border_width", JsonValue::make_number(d.border_width));
            if (d.radius != 0.0f) dv.set("radius", JsonValue::make_number(d.radius));
            if (d.opacity != 1.0f) dv.set("opacity", JsonValue::make_number(d.opacity));
            if (!d.text.empty()) dv.set("text", JsonValue::make_string(d.text));
            if (d.font_size != 14.0f) dv.set("font_size", JsonValue::make_number(d.font_size));
            dv.set("visible_in_gameplay", JsonValue::make_bool(d.visible_in_gameplay));
            dv.set("visible_in_menu", JsonValue::make_bool(d.visible_in_menu));
            if (d.kind == UiSkinDecoKind::Arc) {
                dv.set("start_angle", JsonValue::make_number(d.start_angle));
                dv.set("end_angle", JsonValue::make_number(d.end_angle));
            }
            decos.arr_val.push_back(std::move(dv));
        }
        root.set("decorations", std::move(decos));
    }
    return serialize_json(root);
}

std::filesystem::path resolve_bsx_skins_dir(const char* plugin_dir_utf8) {
    if (!plugin_dir_utf8 || !plugin_dir_utf8[0]) return {};
    std::filesystem::path p = std::filesystem::u8path(plugin_dir_utf8).lexically_normal();
    if (!p.has_filename() && p.has_parent_path()) p = p.parent_path();
    const auto parent = p.parent_path();
    if (parent.empty() || parent == p) return {};
    return parent / "ui_skins";
}

bool parse_panels_dump_json(std::string_view json,
                            std::vector<bsx_lua_ui_panel_v6>& out_panels,
                            std::map<uint64_t, std::map<uint64_t, std::vector<std::string>>>& out_lists,
                            std::string& err) {
    out_panels.clear();
    out_lists.clear();
    err.clear();
    if (json.empty()) {
        err = "empty panels JSON";
        return false;
    }
    if (json.size() >= 3 &&
        static_cast<unsigned char>(json[0]) == 0xEFu &&
        static_cast<unsigned char>(json[1]) == 0xBBu &&
        static_cast<unsigned char>(json[2]) == 0xBFu) {
        json.remove_prefix(3);
    }

    JsonValue root;
    if (!parse_json(json, root, err, 2u * 1024u * 1024u, 32, 65536)) {
        return false;
    }

    const JsonValue* panels_arr = nullptr;
    if (root.is_array()) {
        panels_arr = &root;
    } else if (root.is_object()) {
        if (const auto* okv = root.find("ok"); okv && okv->is_bool() && !okv->bool_val) {
            if (const auto* ev = root.find("error"); ev && ev->is_string() && !ev->str_val.empty()) {
                err = ev->str_val;
            } else {
                err = "panels dump reported ok=false";
            }
            return false;
        }
        panels_arr = root.find("panels");
        if (!panels_arr || !panels_arr->is_array()) {
            err = "panels JSON missing 'panels' array";
            return false;
        }
    } else {
        err = "panels JSON root must be an object or array";
        return false;
    }

    const size_t pcount = (std::min<size_t>)(panels_arr->arr_val.size(), BSX_LUA_UI_V6_MAX_PANELS);
    out_panels.reserve(pcount);

    for (size_t pi = 0; pi < pcount; ++pi) {
        const auto& pobj = panels_arr->arr_val[pi];
        if (!pobj.is_object()) {
            out_panels.clear();
            out_lists.clear();
            err = "panel entry must be a JSON object";
            return false;
        }
        out_panels.emplace_back();
        bsx_lua_ui_panel_v6& panel = out_panels.back();
        std::memset(&panel, 0, sizeof(panel));
        panel.panel_id = static_cast<uint64_t>(pi + 1);
        if (const auto* pid = pobj.find("panel_id"); pid && pid->is_number() && std::isfinite(pid->num_val) && pid->num_val >= 1.0) {
            panel.panel_id = static_cast<uint64_t>(pid->num_val);
        }
        if (const auto* ow = pobj.find("owner"); ow && ow->is_string()) {
            copy_sv_into_arr(ow->str_val, panel.owner);
        }
        if (const auto* tt = pobj.find("title"); tt && tt->is_string()) {
            copy_sv_into_arr(tt->str_val, panel.title);
        }

        const bool is_hud = pobj.find("is_hud") ? pobj.find("is_hud")->as_bool(false) : false;
        const bool hud_solo = pobj.find("hud_solo") ? pobj.find("hud_solo")->as_bool(false) : false;
        const bool hud_hide = pobj.find("hud_hide_when_closed") ? pobj.find("hud_hide_when_closed")->as_bool(false) : false;
        const float hud_alpha = pobj.find("hud_alpha") ? static_cast<float>(pobj.find("hud_alpha")->as_number(0.45)) : 0.45f;
        const float hud_x = pobj.find("hud_x") ? static_cast<float>(pobj.find("hud_x")->as_number(-1.0)) : -1.0f;
        const float hud_y = pobj.find("hud_y") ? static_cast<float>(pobj.find("hud_y")->as_number(-1.0)) : -1.0f;
        const float hud_w = pobj.find("hud_w") ? static_cast<float>(pobj.find("hud_w")->as_number(0.0)) : 0.0f;
        const float hud_h = pobj.find("hud_h") ? static_cast<float>(pobj.find("hud_h")->as_number(0.0)) : 0.0f;
        panel.hud_width = std::isfinite(hud_w) ? hud_w : 0.0f;
        panel.hud_height = std::isfinite(hud_h) ? hud_h : 0.0f;
        if (const auto* hf = pobj.find("hud_flags"); hf && hf->is_number() && std::isfinite(hf->num_val) && hf->num_val >= 0.0) {
            panel.hud_flags = static_cast<uint32_t>(hf->num_val);
        }

        if (const auto* th = pobj.find("theme"); th && th->is_object()) {
            auto load_slot = [&](const char* name, uint32_t bit, float (&dst)[4]) {
                if (const auto* cv = th->find(name)) {
                    UiColor c;
                    if (parse_ui_color(*cv, c)) {
                        dst[0] = c.r; dst[1] = c.g; dst[2] = c.b; dst[3] = c.a;
                        panel.theme_mask |= bit;
                    }
                }
            };
            load_slot("accent", BSX_LUA_UI_THEME_ACCENT, panel.theme_accent);
            load_slot("child_bg", BSX_LUA_UI_THEME_CHILD_BG, panel.theme_child_bg);
            load_slot("frame_bg", BSX_LUA_UI_THEME_FRAME_BG, panel.theme_frame_bg);
            load_slot("text", BSX_LUA_UI_THEME_TEXT, panel.theme_text);
            load_slot("border", BSX_LUA_UI_THEME_BORDER, panel.theme_border);
            load_slot("header", BSX_LUA_UI_THEME_HEADER, panel.theme_header);
            load_slot("window_bg", BSX_LUA_UI_THEME_WINDOW_BG, panel.theme_window_bg);
            load_slot("title_bg", BSX_LUA_UI_THEME_TITLE_BG, panel.theme_title_bg);
            load_slot("check_mark", BSX_LUA_UI_THEME_CHECK_MARK, panel.theme_check_mark);
            load_slot("slider_grab", BSX_LUA_UI_THEME_SLIDER_GRAB, panel.theme_slider_grab);
            load_slot("tab", BSX_LUA_UI_THEME_TAB, panel.theme_tab);
        }

        const JsonValue* warr = pobj.find("widgets");
        bool has_explicit_hud_cfg = false;
        if (warr && warr->is_array()) {
            for (const auto& wv : warr->arr_val) {
                if (!wv.is_object()) continue;
                uint32_t k = 0;
                bool ok_k = false;
                if (const auto* kv = wv.find("kind"); kv && kv->is_number() && std::isfinite(kv->num_val) && kv->num_val >= 0.0) {
                    k = static_cast<uint32_t>(kv->num_val);
                    ok_k = true;
                } else if (const auto* kn = wv.find("kind_name"); kn && kn->is_string()) {
                    ok_k = lua_widget_kind_from_name(kn->str_val, k);
                }
                if (ok_k && k == BSX_LUA_UI_HUD_CONFIG) {
                    has_explicit_hud_cfg = true;
                    break;
                }
            }
        }

        uint32_t out_wi = 0;
        if ((is_hud || hud_solo) && !has_explicit_hud_cfg && out_wi < BSX_LUA_UI_V6_MAX_WIDGETS) {
            auto& hw = panel.widgets[out_wi++];
            hw.widget_id = 0;
            hw.kind = BSX_LUA_UI_HUD_CONFIG;
            hw.bool_value = is_hud ? 1 : 0;
            hw.int_value = (hud_solo ? BSX_LUA_UI_HUD_FLAG_SOLO : 0) |
                           (hud_hide ? BSX_LUA_UI_HUD_FLAG_HIDE_WHEN_CLOSED : 0);
            hw.float_value = std::isfinite(hud_alpha) ? std::clamp(hud_alpha, 0.0f, 1.0f) : 0.45f;
            hw.min_value = std::isfinite(hud_x) ? hud_x : -1.0f;
            hw.max_value = std::isfinite(hud_y) ? hud_y : -1.0f;
            hw.color[0] = panel.hud_width;
            hw.color[1] = panel.hud_height;
            hw.color[2] = 0.0f;
            hw.color[3] = 1.0f;
        }

        if (warr && warr->is_array()) {
            for (size_t wi = 0; wi < warr->arr_val.size() && out_wi < BSX_LUA_UI_V6_MAX_WIDGETS; ++wi) {
                const auto& wv = warr->arr_val[wi];
                if (!wv.is_object()) continue;
                bsx_lua_ui_widget_v6 w{};
                w.color[0] = 1.0f; w.color[1] = 1.0f; w.color[2] = 1.0f; w.color[3] = 1.0f;
                w.widget_id = static_cast<uint64_t>(wi + 1);
                if (const auto* wid = wv.find("widget_id"); wid && wid->is_number() && std::isfinite(wid->num_val) && wid->num_val >= 1.0) {
                    w.widget_id = static_cast<uint64_t>(wid->num_val);
                }
                bool has_kind = false;
                if (const auto* kv = wv.find("kind"); kv && kv->is_number() && std::isfinite(kv->num_val) && kv->num_val >= 0.0) {
                    w.kind = static_cast<uint32_t>(kv->num_val);
                    has_kind = true;
                } else if (const auto* kn = wv.find("kind_name"); kn && kn->is_string()) {
                    has_kind = lua_widget_kind_from_name(kn->str_val, w.kind);
                }
                if (!has_kind) continue;

                std::string full_label;
                if (const auto* lv = wv.find("label"); lv && lv->is_string()) {
                    full_label = lv->str_val;
                    copy_sv_into_arr(full_label, w.label);
                }
                if (const auto* bv = wv.find("bool_value")) w.bool_value = bv->as_bool(false) ? 1 : 0;
                if (const auto* fv = wv.find("float_value"); fv && fv->is_number() && std::isfinite(fv->num_val)) {
                    w.float_value = static_cast<float>(fv->num_val);
                }
                if (const auto* minv = wv.find("min_value"); minv && minv->is_number() && std::isfinite(minv->num_val)) {
                    w.min_value = static_cast<float>(minv->num_val);
                }
                if (const auto* maxv = wv.find("max_value"); maxv && maxv->is_number() && std::isfinite(maxv->num_val)) {
                    w.max_value = static_cast<float>(maxv->num_val);
                }
                if (const auto* iv = wv.find("int_value"); iv && iv->is_number() && std::isfinite(iv->num_val)) {
                    w.int_value = static_cast<int32_t>(iv->num_val);
                }
                if (const auto* tv = wv.find("text_value"); tv && tv->is_string()) {
                    copy_sv_into_arr(tv->str_val, w.text_value);
                }
                if (const auto* cv = wv.find("color")) {
                    UiColor c;
                    if (parse_ui_color(*cv, c)) {
                        w.color[0] = c.r; w.color[1] = c.g; w.color[2] = c.b; w.color[3] = c.a;
                    }
                }
                if (const auto* flv = wv.find("flags"); flv && flv->is_number() && std::isfinite(flv->num_val) && flv->num_val >= 0.0) {
                    w.flags = static_cast<uint32_t>(flv->num_val);
                }

                std::vector<std::string> items;
                if (const auto* itv = wv.find("items"); itv && itv->is_array()) {
                    items.reserve(itv->arr_val.size());
                    for (const auto& elem : itv->arr_val) {
                        if (elem.is_string()) items.push_back(elem.str_val);
                    }
                }

                const bool is_overflow_text_kind =
                    w.kind == BSX_LUA_UI_TEXT ||
                    w.kind == BSX_LUA_UI_TOOLTIP ||
                    w.kind == BSX_LUA_UI_COLORED_TEXT ||
                    w.kind == BSX_LUA_UI_TEXT_WRAPPED;

                if (is_overflow_text_kind) {
                    if (full_label.size() >= BSX_LUA_UI_MAX_TEXT) {
                        out_lists[panel.panel_id][w.widget_id] = {std::move(full_label)};
                        w.list_count = 1u;
                        w.list_version = 1u;
                    }
                } else if (w.kind == BSX_LUA_UI_LISTBOX) {
                    w.list_count = static_cast<uint32_t>(items.size());
                    w.list_version = 1u;
                    out_lists[panel.panel_id][w.widget_id] = std::move(items);
                } else if (w.kind == BSX_LUA_UI_COMBO || w.kind == BSX_LUA_UI_BEGIN_TABLE) {
                    size_t pos = 0;
                    bool overflowed = false;
                    for (const auto& s : items) {
                        if (pos + s.size() + 2u > sizeof(w.items_nul)) {
                            overflowed = true;
                            break;
                        }
                        if (!s.empty()) std::memcpy(w.items_nul + pos, s.data(), s.size());
                        pos += s.size();
                        w.items_nul[pos++] = '\0';
                    }
                    if (pos < sizeof(w.items_nul)) w.items_nul[pos] = '\0';
                    if (overflowed) {
                        w.list_count = static_cast<uint32_t>(items.size());
                        w.list_version = 1u;
                        out_lists[panel.panel_id][w.widget_id] = std::move(items);
                    }
                }

                panel.widgets[out_wi++] = w;
            }
        }
        panel.widget_count = out_wi;
    }
    return true;
}

UiSkinStore::UiSkinStore() {
    api_.struct_size = sizeof(bsx_ui_skin_service_v1);
    api_.api_version = BSX_UI_SKIN_V1_VERSION;
    api_.context = this;

    api_.set_skin_json = [](void* ctx, const char* owner, const char* json_utf8, size_t json_len,
                            int persist, char* err_out, size_t err_cap) -> int {
        auto* self = static_cast<UiSkinStore*>(ctx);
        if (!self) {
            copy_cstr_bounded("invalid skin service context", err_out, err_cap);
            return 0;
        }
        std::string err;
        const bool ok = self->set_skin_json(owner, json_utf8, json_len, persist != 0, &err);
        if (!ok) {
            copy_cstr_bounded(err, err_out, err_cap);
        } else if (err_out && err_cap > 0) {
            err_out[0] = '\0';
        }
        return ok ? 1 : 0;
    };

    api_.clear_skin = [](void* ctx, const char* owner, int delete_file) -> int {
        auto* self = static_cast<UiSkinStore*>(ctx);
        if (!self) return 0;
        return self->clear_skin(owner, delete_file != 0) ? 1 : 0;
    };

    api_.get_skin_json = [](void* ctx, const char* owner, char* out_utf8, size_t out_cap, size_t* out_len) -> int {
        auto* self = static_cast<UiSkinStore*>(ctx);
        if (!self) {
            if (out_len) *out_len = 0;
            if (out_utf8 && out_cap > 0) out_utf8[0] = '\0';
            return 0;
        }
        std::string payload;
        if (!self->get_skin_json(owner, payload)) {
            if (out_len) *out_len = 0;
            if (out_utf8 && out_cap > 0) out_utf8[0] = '\0';
            return 0;
        }
        return copy_json_out(payload, out_utf8, out_cap, out_len);
    };

    api_.list_skins_json = [](void* ctx, char* out_utf8, size_t out_cap, size_t* out_len) -> int {
        auto* self = static_cast<UiSkinStore*>(ctx);
        if (!self) {
            if (out_len) *out_len = 0;
            if (out_utf8 && out_cap > 0) out_utf8[0] = '\0';
            return 0;
        }
        const std::string payload = self->list_skins_json();
        return copy_json_out(payload, out_utf8, out_cap, out_len);
    };
}

void UiSkinStore::set_skins_dir(const std::filesystem::path& dir) {
    std::lock_guard<std::mutex> lock(mutex_);
    skins_dir_ = dir;
    disk_stamps_.clear();
    has_polled_ = false;
}

std::filesystem::path UiSkinStore::skins_dir() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return skins_dir_;
}

bool UiSkinStore::write_skin_file_atomic_locked(const std::string& owner,
                                                const std::string& json_utf8,
                                                std::string* err_out) {
    if (skins_dir_.empty()) {
        write_err(err_out, "skin storage directory unavailable");
        return false;
    }
    if (!is_valid_skin_owner(owner)) {
        write_err(err_out, "invalid skin owner");
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(skins_dir_, ec);
    if (ec) {
        write_err(err_out, "failed to create ui_skins directory");
        return false;
    }
    if (is_reparse_point(skins_dir_)) {
        write_err(err_out, "ui_skins directory cannot be a symlink or reparse point");
        return false;
    }

    const std::filesystem::path dst = skins_dir_ / (owner + ".json");
    if (is_reparse_point(dst)) {
        write_err(err_out, "target skin file cannot be a symlink or reparse point");
        return false;
    }

    static std::atomic<uint64_t> tmp_seq{0};
    const uint64_t seq = tmp_seq.fetch_add(1, std::memory_order_relaxed);
    const std::string tmp_name = owner + ".json.tmp." +
        std::to_string(GetCurrentProcessId()) + "." + std::to_string(seq);
    const std::filesystem::path tmp = skins_dir_ / tmp_name;

    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            write_err(err_out, "failed to open temporary skin file for writing");
            return false;
        }
        ofs.write(json_utf8.data(), static_cast<std::streamsize>(json_utf8.size()));
        ofs.flush();
        if (!ofs) {
            ofs.close();
            std::filesystem::remove(tmp, ec);
            write_err(err_out, "failed to write skin JSON to temporary file");
            return false;
        }
    }

    if (!MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(tmp, ec);
        write_err(err_out, "failed to replace skin file atomically");
        return false;
    }

    const auto mtime = std::filesystem::last_write_time(dst, ec);
    if (!ec) {
        const auto fsz = std::filesystem::file_size(dst, ec);
        if (!ec) {
            disk_stamps_[owner] = {mtime, fsz};
        }
    }
    return true;
}

bool UiSkinStore::scan_disk() {
    std::lock_guard<std::mutex> scanning(scan_mutex_);
    std::filesystem::path dir;
    std::map<std::string, DiskStamp> known; // as the scan starts; loaded skins only
    {
        std::lock_guard<std::mutex> lock(mutex_);
        dir = skins_dir_;
        known = disk_stamps_;
        for (auto it = known.begin(); it != known.end();)
            it = skins_.count(it->first) ? std::next(it) : known.erase(it);
    }
    if (dir.empty()) return false;
    const auto same = [](const DiskStamp& a, const DiskStamp& b) { return a.mtime == b.mtime && a.size == b.size; };

    std::set<std::string> seen_owners;
    struct Loaded {
        std::string owner;
        DiskStamp stamp;
        UiSkin skin;
    };
    std::vector<Loaded> loaded;
    std::error_code ec;
    const bool dir_exists = std::filesystem::exists(dir, ec);
    if (!ec && dir_exists && std::filesystem::is_directory(dir, ec) && !is_reparse_point(dir)) {
        std::filesystem::directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied, ec);
        const std::filesystem::directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            const auto& entry = *it;
            std::error_code eec;
            if (!entry.is_regular_file(eec) || eec) continue;
            const auto path = entry.path();
            if (is_reparse_point(path)) continue;
            const std::string ext = to_lower_ascii(path.extension().u8string());
            if (ext != ".json") continue;
            const std::string owner = path.stem().u8string();
            if (!is_valid_skin_owner(owner)) continue;

            seen_owners.insert(owner);
            const auto mtime = std::filesystem::last_write_time(path, eec);
            if (eec) continue;
            const auto fsz = std::filesystem::file_size(path, eec);
            if (eec || fsz == 0 || fsz > BSX_UI_SKIN_MAX_JSON_BYTES) continue;
            const DiskStamp stamp{mtime, fsz};
            if (const auto prev = known.find(owner); prev != known.end() && same(prev->second, stamp)) continue;

            std::string raw;
            if (!read_bounded_file(path, BSX_UI_SKIN_MAX_JSON_BYTES, raw)) continue;
            UiSkin parsed;
            std::string perr;
            // Retain prior valid skin if file is mid-write or malformed.
            if (!parse_ui_skin_json(owner, raw, parsed, perr)) continue;
            loaded.push_back({owner, stamp, std::move(parsed)});
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (skins_dir_ != dir) return false; // set_skins_dir() while scanning: the next poll reads the new one
    // A skin saved or cleared through the service while the files were read is newer than this scan.
    const auto touched = [&](const std::string& owner) {
        const auto now = disk_stamps_.find(owner);
        const auto then = known.find(owner);
        if (now == disk_stamps_.end()) return then != known.end();
        return then != known.end() ? !same(now->second, then->second) : skins_.count(owner) != 0;
    };
    bool changed = false;
    for (auto& l : loaded) {
        if (touched(l.owner)) continue;
        l.skin.revision = revision_.fetch_add(1, std::memory_order_acq_rel) + 1;
        skins_[l.owner] = std::make_shared<const UiSkin>(std::move(l.skin));
        disk_stamps_[l.owner] = l.stamp;
        changed = true;
    }
    for (auto dit = disk_stamps_.begin(); dit != disk_stamps_.end();) {
        if (seen_owners.count(dit->first) || touched(dit->first)) {
            ++dit;
            continue;
        }
        skins_.erase(dit->first);
        dit = disk_stamps_.erase(dit);
        revision_.fetch_add(1, std::memory_order_acq_rel);
        changed = true;
    }
    return changed;
}

size_t UiSkinStore::load_all_from_disk() {
    (void)scan_disk();
    std::lock_guard<std::mutex> lock(mutex_);
    last_poll_ = std::chrono::steady_clock::now();
    has_polled_ = true;
    return skins_.size();
}

bool UiSkinStore::disk_poll_due(std::chrono::steady_clock::time_point now) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !skins_dir_.empty() && (!has_polled_ || now - last_poll_ >= kDiskPollInterval);
}

bool UiSkinStore::poll_disk_changes(std::chrono::steady_clock::time_point now, bool force) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (skins_dir_.empty()) return false;
        if (!force && has_polled_ && (now - last_poll_) < kDiskPollInterval) return false;
        last_poll_ = now;
        has_polled_ = true;
    }
    return scan_disk();
}

bool UiSkinStore::set_skin_json(const char* owner,
                                const char* json_utf8,
                                size_t json_len,
                                bool persist,
                                std::string* err_out) {
    if (!owner || !is_valid_skin_owner(owner)) {
        write_err(err_out, "invalid skin owner");
        return false;
    }
    if (!json_utf8) {
        write_err(err_out, "null skin JSON");
        return false;
    }
    if (json_len == 0) {
        const size_t limit = BSX_UI_SKIN_MAX_JSON_BYTES + 1u;
        size_t scanned = 0;
        while (scanned < limit && json_utf8[scanned] != '\0') ++scanned;
        json_len = scanned;
    }
    if (json_len == 0) {
        write_err(err_out, "empty skin JSON");
        return false;
    }
    if (json_len > BSX_UI_SKIN_MAX_JSON_BYTES) {
        write_err(err_out, "skin JSON exceeds 64 KiB limit");
        return false;
    }

    UiSkin parsed;
    std::string perr;
    if (!parse_ui_skin_json(owner, std::string_view(json_utf8, json_len), parsed, perr)) {
        write_err(err_out, perr);
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (persist) {
        std::string werr;
        if (!write_skin_file_atomic_locked(parsed.owner, parsed.raw_json, &werr)) {
            write_err(err_out, werr);
            return false;
        }
    }
    const uint64_t next_rev = revision_.fetch_add(1, std::memory_order_acq_rel) + 1;
    parsed.revision = next_rev;
    const std::string owner_key = parsed.owner;
    skins_[owner_key] = std::make_shared<const UiSkin>(std::move(parsed));
    return true;
}

bool UiSkinStore::clear_skin(const char* owner, bool delete_file) {
    if (!owner || !is_valid_skin_owner(owner)) return false;
    const std::string key(owner);
    std::lock_guard<std::mutex> lock(mutex_);
    if (delete_file && !skins_dir_.empty()) {
        const std::filesystem::path dst = skins_dir_ / (key + ".json");
        if (is_reparse_point(dst)) return false;
        std::error_code ec;
        if (std::filesystem::exists(dst, ec)) {
            if (ec) return false;
            if (!std::filesystem::remove(dst, ec) || ec) return false;
        }
    }
    disk_stamps_.erase(key);
    const size_t removed = skins_.erase(key);
    if (removed > 0 || delete_file) {
        revision_.fetch_add(1, std::memory_order_acq_rel);
    }
    return true;
}

bool UiSkinStore::get_skin_json(const char* owner, std::string& out_json) const {
    out_json.clear();
    if (!owner || !is_valid_skin_owner(owner)) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = skins_.find(owner);
    if (it == skins_.end() || !it->second) return false;
    out_json = it->second->raw_json.empty() ? serialize_ui_skin_json(*it->second) : it->second->raw_json;
    return true;
}

std::string UiSkinStore::list_skins_json() const {
    std::lock_guard<std::mutex> lock(mutex_);
    JsonValue arr = JsonValue::make_array();
    arr.arr_val.reserve(skins_.size());
    for (const auto& [owner, skin] : skins_) {
        if (!skin) continue;
        JsonValue item = JsonValue::make_object();
        item.set("owner", JsonValue::make_string(skin->owner));
        item.set("enabled", JsonValue::make_bool(skin->enabled));
        item.set("mode", JsonValue::make_string(skin_window_mode_name(skin->window.mode)));
        arr.arr_val.push_back(std::move(item));
    }
    return serialize_json(arr);
}

std::shared_ptr<const UiSkin> UiSkinStore::find(std::string_view owner) const {
    if (owner.empty()) return nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = skins_.find(owner);
    return (it != skins_.end()) ? it->second : nullptr;
}

std::vector<std::shared_ptr<const UiSkin>> UiSkinStore::snapshot_all() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::shared_ptr<const UiSkin>> out;
    out.reserve(skins_.size());
    for (const auto& [_, skin] : skins_) {
        if (skin) out.push_back(skin);
    }
    return out;
}

bool UiSkinStore::has_hud_decorations() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [_, skin] : skins_) {
        if (!skin || !skin->enabled) continue;
        for (const auto& d : skin->decorations) {
            if (d.layer == UiSkinDecoLayer::Hud) return true;
        }
    }
    return false;
}

} // namespace bsx::overlay
