// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "custom_ui_schema.hpp"
#include "palettes.hpp"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace bsx::overlay {

UiColor ui_ink_on(const UiColor& bg) noexcept {
    const auto linear = [](float c) {
        return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
    };
    const float l = .2126f * linear(bg.r) + .7152f * linear(bg.g) + .0722f * linear(bg.b);
    return l > .18f ? UiColor::rgba(.015f,.018f,.023f) : UiColor::rgba(1,1,1);
}

namespace {

constexpr float kPi = 3.14159265358979323846f;

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : static_cast<char>(c));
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

bool valid_identifier(std::string_view s, size_t max_len = 64) noexcept {
    if (s.empty() || s.size() > max_len) return false;
    for (unsigned char c : s) {
        if (c < 0x20u || c == 0x7Fu) return false;
    }
    return true;
}

int hex_nibble(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool parse_nine_slice(const JsonValue& v, UiNineSlice& out, std::string& err) {
    if (!v.is_object()) {
        err = "nine_slice must be an object";
        return false;
    }
    out = {};
    if (const auto* img = v.find("image"); img && img->is_string()) {
        out.image = img->str_val;
    }
    if (const auto* l = v.find("l")) out.l = static_cast<float>(l->as_number(0.0));
    else if (const auto* left = v.find("left")) out.l = static_cast<float>(left->as_number(0.0));
    if (const auto* t = v.find("t")) out.t = static_cast<float>(t->as_number(0.0));
    else if (const auto* top = v.find("top")) out.t = static_cast<float>(top->as_number(0.0));
    if (const auto* r = v.find("r")) out.r = static_cast<float>(r->as_number(0.0));
    else if (const auto* right = v.find("right")) out.r = static_cast<float>(right->as_number(0.0));
    if (const auto* b = v.find("b")) out.b = static_cast<float>(b->as_number(0.0));
    else if (const auto* bottom = v.find("bottom")) out.b = static_cast<float>(bottom->as_number(0.0));
    if (const auto* m = v.find("margins"); m && m->is_array() && m->arr_val.size() == 4) {
        out.l = static_cast<float>(m->arr_val[0].as_number(0.0));
        out.t = static_cast<float>(m->arr_val[1].as_number(0.0));
        out.r = static_cast<float>(m->arr_val[2].as_number(0.0));
        out.b = static_cast<float>(m->arr_val[3].as_number(0.0));
    }
    out.l = (std::max)(0.0f, out.l);
    out.t = (std::max)(0.0f, out.t);
    out.r = (std::max)(0.0f, out.r);
    out.b = (std::max)(0.0f, out.b);
    if (const auto* tint = v.find("tint")) {
        UiColor c;
        if (parse_ui_color(*tint, c)) out.tint = c;
    }
    out.active = !out.image.empty();
    return true;
}

// Resolve only declared paint fields. Labels, state values and image paths are
// literal data even when they start with '$'. Links always use the document
// palette, so a group can override its own fill without shifting its children.
bool read_paint(const JsonValue& v, UiColor& out, const UiTheme* theme, std::string& err) {
    if (!v.is_string() || v.str_val.empty() || v.str_val[0] != '$') return parse_ui_color(v, out);
    if (!theme) {
        err = "A theme color must be a literal, not a link";
        return false;
    }
    const auto& t = *theme;
    const auto mix = [&](float k) {
        return UiColor::rgba(t.surface.r + (t.text.r - t.surface.r) * k,
                             t.surface.g + (t.text.g - t.surface.g) * k,
                             t.surface.b + (t.text.b - t.surface.b) * k);
    };
    const auto& key = v.str_val;
    if (key == "$bg") out = t.bg;
    else if (key == "$surface") out = t.surface;
    else if (key == "$accent") out = t.accent;
    else if (key == "$accent_secondary") out = t.accent_secondary;
    else if (key == "$text") out = t.text;
    else if (key == "$text_muted") out = t.text_muted;
    else if (key == "$border") out = t.border;
    else if (key == "$control") out = mix(kControlFill);
    else if (key == "$hover") out = mix(kControlHover);
    else if (key == "$pressed") out = mix(kControlPressed);
    else if (key == "$track") out = mix(kControlTrack);
    else if (key == "$on_accent") out = ui_ink_on(t.accent);
    else if (key == "$on_text") out = ui_ink_on(t.text);
    else {
        err = "Unknown theme color " + key.substr(0, 64);
        return false;
    }
    return true;
}

bool parse_style_override(const JsonValue& obj, UiStyleOverride& out, std::string& err,
                          const UiTheme* palette = nullptr) {
    if (!obj.is_object()) {
        err = "style must be an object";
        return false;
    }
    auto read_color = [&](std::string_view key, UiColor& dst) {
        if (const auto* v = obj.find(key)) {
            UiColor c;
            if (read_paint(*v, c, palette, err)) dst = c;
        }
    };
    auto read_float = [&](std::string_view key, std::optional<float>& dst, float lo, float hi) {
        if (const auto* v = obj.find(key); v && v->is_number()) {
            const float f = static_cast<float>(v->num_val);
            if (std::isfinite(f)) dst = std::clamp(f, lo, hi);
        }
    };
    read_color("bg", out.bg);
    read_color("bg_gradient_end", out.bg_gradient_end);
    read_color("surface", out.surface);
    read_color("accent", out.accent);
    read_color("accent_secondary", out.accent_secondary);
    read_color("text", out.text);
    if (!out.text.set) read_color("color", out.text);
    read_color("text_muted", out.text_muted);
    read_color("border", out.border);
    read_float("border_width", out.border_width, 0.0f, 16.0f);
    read_float("radius", out.radius, 0.0f, 4096.0f);
    read_float("gradient_angle", out.gradient_angle, -360.0f, 360.0f);
    read_color("hover_bg", out.hover_bg);
    read_color("pressed_bg", out.pressed_bg);
    read_color("selected_bg", out.selected_bg);
    read_color("selected_color", out.selected_color);
    if (!err.empty()) return false;
    if (const auto* v = obj.find("top_rule")) out.top_rule = v->as_bool(true);
    if (const auto* v = obj.find("edge")) {
        out.edge = v->as_string();
        if (out.edge != "round" && out.edge != "square" && out.edge != "cut" && out.edge != "pill") {
            err = "edge must be round, square, cut or pill"; return false;
        }
    }
    if (const auto* v = obj.find("stroke_style")) {
        out.stroke_style = v->as_string();
        if (out.stroke_style != "solid" && out.stroke_style != "dashed" && out.stroke_style != "dotted") {
            err = "unknown stroke_style"; return false;
        }
    }
    if (const auto* v = obj.find("border_edges")) {
        if (!v->is_string() || v->str_val.size() > 4 || v->str_val.find_first_not_of("trbl") != std::string::npos) {
            err = "border_edges accepts t, r, b and l"; return false;
        }
        out.border_edges = v->str_val;
    }
    if (const auto* v = obj.find("corners")) {
        if (!v->is_array() || v->arr_val.size() != 4) {
            err = "corners requires four radii in clockwise order"; return false;
        }
        std::array<float, 4> corners{};
        for (size_t i = 0; i < corners.size(); ++i) {
            const double n = v->arr_val[i].as_number(-1);
            if (!(n >= 0.0 && n <= 4096.0)) { err = "corner radius outside 0..4096"; return false; }
            corners[i] = static_cast<float>(n);
        }
        out.corners = corners;
    }
    read_float("shadow_alpha", out.shadow_alpha, 0.0f, 1.0f);
    read_float("shadow_size", out.shadow_size, 0.0f, 64.0f);
    read_float("padding", out.padding, 0.0f, 64.0f);
    read_float("spacing", out.spacing, 0.0f, 64.0f);
    read_float("font_size", out.font_size, 8.0f, 96.0f);
    read_float("width", out.width, 0.0f, 8192.0f);
    read_float("height", out.height, 0.0f, 8192.0f);
    read_float("min_width", out.min_width, 0.0f, 4096.0f);
    read_float("min_height", out.min_height, 0.0f, 4096.0f);
    read_float("pos_x", out.pos_x, -8192.0f, 8192.0f);
    read_float("pos_y", out.pos_y, -8192.0f, 8192.0f);
    read_float("margin", out.margin, 0.0f, 64.0f);
    read_float("gap", out.gap, 0.0f, 64.0f);
    if (const auto* cols = obj.find("columns"); cols && cols->is_number() && std::isfinite(cols->num_val)) {
        out.columns = std::clamp(static_cast<int>(cols->num_val), 1, 8);
    }
    read_float("opacity", out.opacity, 0.0f, 1.0f);
    if (const auto* font = obj.find("font"); font && font->is_string() && !font->str_val.empty()) {
        out.font = font->str_val;
    }
    if (const auto* dir = obj.find("bg_gradient_dir"); dir && dir->is_string()) {
        out.bg_gradient_dir = to_lower_ascii(dir->str_val);
    }
    if (const auto* ta = obj.find("text_align"); ta && ta->is_string()) {
        out.text_align = to_lower_ascii(ta->str_val);
    }
    if (const auto* v = obj.find("text_overflow")) {
        out.text_overflow = to_lower_ascii(v->as_string());
        const auto& mode = out.text_overflow;
        if (mode != "wrap" && mode != "clip" && mode != "ellipsis" && mode != "shrink") {
            err = "style.text_overflow must be wrap, clip, ellipsis or shrink";
            return false;
        }
    }
    if (const auto* v = obj.find("vertical_align")) {
        out.vertical_align = to_lower_ascii(v->as_string());
        const auto& pos = out.vertical_align;
        if (pos != "top" && pos != "center" && pos != "bottom") {
            err = "style.vertical_align must be top, center or bottom";
            return false;
        }
    }
    if (const auto* ns = obj.find("nine_slice")) {
        UiNineSlice slice;
        if (!parse_nine_slice(*ns, slice, err)) return false;
        out.nine_slice = std::move(slice);
    }
    return true;
}

bool parse_surface_kind(std::string_view s, UiSurfaceKind& out) noexcept {
    const std::string low = to_lower_ascii(s);
    if (low == "window" || low.empty()) { out = UiSurfaceKind::Window; return true; }
    if (low == "drawer") { out = UiSurfaceKind::Drawer; return true; }
    if (low == "hud") { out = UiSurfaceKind::Hud; return true; }
    if (low == "radial") { out = UiSurfaceKind::Radial; return true; }
    if (low == "card") { out = UiSurfaceKind::Card; return true; }
    return false;
}

const char* surface_kind_name(UiSurfaceKind k) noexcept {
    switch (k) {
    case UiSurfaceKind::Window: return "window";
    case UiSurfaceKind::Drawer: return "drawer";
    case UiSurfaceKind::Hud: return "hud";
    case UiSurfaceKind::Radial: return "radial";
    case UiSurfaceKind::Card: return "card";
    default: return "window";
    }
}

bool parse_anchor(std::string_view s, UiAnchor& out) noexcept {
    const std::string low = to_lower_ascii(s);
    if (low == "top_left" || low.empty()) { out = UiAnchor::TopLeft; return true; }
    if (low == "top_center") { out = UiAnchor::TopCenter; return true; }
    if (low == "top_right") { out = UiAnchor::TopRight; return true; }
    if (low == "center_left") { out = UiAnchor::CenterLeft; return true; }
    if (low == "center") { out = UiAnchor::Center; return true; }
    if (low == "center_right") { out = UiAnchor::CenterRight; return true; }
    if (low == "bottom_left") { out = UiAnchor::BottomLeft; return true; }
    if (low == "bottom_center") { out = UiAnchor::BottomCenter; return true; }
    if (low == "bottom_right") { out = UiAnchor::BottomRight; return true; }
    return false;
}

UiEnterAnim parse_enter_anim(std::string_view s) noexcept {
    const std::string low = to_lower_ascii(s);
    if (low == "none") return UiEnterAnim::None;
    if (low == "slide_right") return UiEnterAnim::SlideRight;
    if (low == "slide_left") return UiEnterAnim::SlideLeft;
    if (low == "scale") return UiEnterAnim::Scale;
    return UiEnterAnim::Fade;
}

bool parse_node_kind(std::string_view s, UiNodeKind& out) noexcept {
    const std::string low = to_lower_ascii(s);
    if (low == "column") { out = UiNodeKind::Column; return true; }
    if (low == "row") { out = UiNodeKind::Row; return true; }
    if (low == "grid") { out = UiNodeKind::Grid; return true; }
    if (low == "stack") { out = UiNodeKind::Stack; return true; }
    if (low == "card") { out = UiNodeKind::Card; return true; }
    if (low == "tabs") { out = UiNodeKind::Tabs; return true; }
    if (low == "tab") { out = UiNodeKind::Tab; return true; }
    if (low == "section") { out = UiNodeKind::Section; return true; }
    if (low == "scroll") { out = UiNodeKind::Scroll; return true; }
    if (low == "spacer") { out = UiNodeKind::Spacer; return true; }
    if (low == "divider" || low == "separator") { out = UiNodeKind::Divider; return true; }
    if (low == "label" || low == "text") { out = UiNodeKind::Label; return true; }
    if (low == "heading") { out = UiNodeKind::Heading; return true; }
    if (low == "badge") { out = UiNodeKind::Badge; return true; }
    if (low == "button") { out = UiNodeKind::Button; return true; }
    if (low == "toggle" || low == "switch") { out = UiNodeKind::Toggle; return true; }
    if (low == "checkbox") { out = UiNodeKind::Checkbox; return true; }
    if (low == "slider") { out = UiNodeKind::Slider; return true; }
    if (low == "segmented") { out = UiNodeKind::Segmented; return true; }
    if (low == "dropdown" || low == "combo" || low == "select") { out = UiNodeKind::Dropdown; return true; }
    if (low == "listbox" || low == "list" || low == "searchable_list") { out = UiNodeKind::Listbox; return true; }
    if (low == "color" || low == "color_picker") { out = UiNodeKind::Color; return true; }
    if (low == "input" || low == "text_input") { out = UiNodeKind::Input; return true; }
    if (low == "hotkey") { out = UiNodeKind::Hotkey; return true; }
    if (low == "xy_pad" || low == "xypad") { out = UiNodeKind::XyPad; return true; }
    if (low == "ring") { out = UiNodeKind::Ring; return true; }
    if (low == "bar" || low == "progress") { out = UiNodeKind::Bar; return true; }
    if (low == "radial_menu" || low == "radial") { out = UiNodeKind::RadialMenu; return true; }
    if (low == "image") { out = UiNodeKind::Image; return true; }
    if (low == "chart") { out = UiNodeKind::Chart; return true; }
    if (low == "icon") { out = UiNodeKind::Icon; return true; }
    if (low == "shape") { out = UiNodeKind::Shape; return true; }
    return false;
}

bool parse_node_tree(const JsonValue& obj, UiNode& out, size_t& total_nodes, size_t depth, const UiTheme* palette, std::string& err) {
    if (depth > 24) {
        err = "UI node nesting exceeds maximum depth of 24";
        return false;
    }
    if (++total_nodes > BSX_CUSTOM_UI_MAX_NODES_PER_DOC) {
        err = "UI document exceeds maximum node count";
        return false;
    }
    if (!obj.is_object()) {
        err = "UI node must be an object";
        return false;
    }
    const auto* kv = obj.find("kind");
    if (!kv) kv = obj.find("type");
    if (!kv || !kv->is_string() || !parse_node_kind(kv->str_val, out.kind)) {
        err = "invalid or missing node kind";
        return false;
    }
    if (const auto* idv = obj.find("id"); idv && idv->is_string() && !idv->str_val.empty()) {
        out.id = idv->str_val;
    } else {
        out.id = "node_" + std::to_string(total_nodes);
    }

    auto read_str = [&](std::string_view key, std::string& dst) {
        if (const auto* v = obj.find(key); v && v->is_string()) dst = v->str_val;
    };
    auto read_f = [&](std::string_view key, float& dst) {
        if (const auto* v = obj.find(key); v && v->is_number() && std::isfinite(v->num_val)) {
            dst = static_cast<float>(v->num_val);
        }
    };
    auto read_b = [&](std::string_view key, bool& dst) {
        if (const auto* v = obj.find(key); v && v->is_bool()) dst = v->bool_val;
    };
    auto read_col = [&](std::string_view key, UiColor& dst) {
        if (const auto* v = obj.find(key)) {
            UiColor c;
            if (read_paint(*v, c, palette, err)) dst = c;
        }
    };

    read_str("text", out.text);
    read_str("label", out.label);
    if (out.label.empty()) read_str("center_label", out.label);
    read_str("title", out.title);
    read_str("sublabel", out.sublabel);
    read_str("placeholder", out.placeholder);
    read_str("format", out.format);
    read_str("tooltip", out.tooltip);
    read_str("bind", out.bind);
    read_str("bind_x", out.bind_x);
    read_str("bind_y", out.bind_y);
    read_str("action", out.action);
    const auto state_key = [](const std::string& key) {
        return !key.empty() && key.size() <= 96 &&
            key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.") == std::string::npos &&
            key.front() != '.' && key.back() != '.' && key.find("..") == std::string::npos &&
            std::count(key.begin(),key.end(),'.') <= 7 && key != "state";
    };
    if (out.kind == UiNodeKind::Button) {
        read_str("selected_when", out.selected_when);
        if (const auto* key = obj.find("toggle_state")) {
            if (!key->is_string() || !state_key(key->str_val)) {err = "Expected a state key to toggle";return false;}
            out.toggle_state = key->str_val;
        }
        if (const auto* step = obj.find("step_state")) {
            const auto* key = step->find("key");
            if (!key || !key->is_string() || !state_key(key->str_val)) {err = "Expected a step_state key";return false;}
            out.step_state = key->str_val;
            const auto number = [&](const char* field, double& value) {
                if (const auto* v = step->find(field)) {
                    if (!v->is_number() || !std::isfinite(v->num_val) || std::fabs(v->num_val)>1e12) return false;
                    value = v->num_val;
                }
                return true;
            };
            if (!number("by",out.increment) || !number("min",out.floor) || !number("max",out.ceiling) ||
                out.floor>out.ceiling || out.increment==0) {err="Invalid step_state range or increment";return false;}
            if (const auto* v = step->find("wrap")) out.wrap = v->as_bool(false);
        }
    }
    if (const auto* on = obj.find("set_state")) {
        if (out.kind != UiNodeKind::Button || !on->is_object() || on->obj_val.size() > 16) {
            err = "button set_state accepts up to 16 local fields"; return false;
        }
        for (const auto& entry : on->obj_val) {
            const auto& key = entry.first;
            const auto& val = entry.second;
            if (!state_key(key) || val.is_array() || val.is_object() || val.is_null() || val.str_val.size() > 256) {
                err = "set_state needs short dotted paths and boolean, numeric or text values"; return false;
            }
            out.click_values.push_back(entry);
        }
    }
    read_str("bind_widget", out.bind_widget);
    read_str("bind_widget_x", out.bind_widget_x);
    read_str("bind_widget_y", out.bind_widget_y);
    read_str("action_widget", out.action_widget);
    read_str("visible_when", out.visible_when);
    read_str("disabled_when", out.disabled_when);
    read_str("variant", out.variant);
    read_str("image", out.image_path);
    if (out.image_path.empty()) read_str("src", out.image_path);
    if (const auto* fitv = obj.find("image_fit"); fitv && fitv->is_string()) {
        (void)parse_ui_image_fit(fitv->str_val, out.image_fit);
    } else if (const auto* fitv2 = obj.find("fit"); fitv2 && fitv2->is_string()) {
        (void)parse_ui_image_fit(fitv2->str_val, out.image_fit);
    }
    if (const auto* sk = obj.find("shape"); sk && sk->is_string()) out.shape_kind = to_lower_ascii(sk->str_val);
    else if (const auto* sk2 = obj.find("shape_kind"); sk2 && sk2->is_string()) out.shape_kind = to_lower_ascii(sk2->str_val);

    read_b("filled", out.filled);
    read_b("show_value", out.show_value);
    read_b("hide_label", out.hide_label);
    read_b("glow", out.glow);
    read_b("default_open", out.default_open);
    read_b("slider_vertical", out.slider_vertical);
    read_b("dial", out.dial);
    read_str("icon", out.icon);
    read_f("icon_size", out.icon_size);
    out.icon_size = std::clamp(out.icon_size, 6.f, 512.f);
    read_f("value_size", out.value_size);
    out.value_size = std::clamp(out.value_size, 0.f, 128.f);
    if (out.kind == UiNodeKind::Chart) {
        read_str("plot", out.plot);
        if (out.plot != "area" && out.plot != "line" && out.plot != "bars" &&
            out.plot != "dots" && out.plot != "donut" && out.plot != "spokes") {
            err = "Unknown chart type";
            return false;
        }
        auto read_series = [&](const char* key, std::vector<float>& values) {
            const auto* v = obj.find(key);
            if (!v) return true;
            if (!v->is_array() || v->arr_val.size() > 128) return false;
            for (const auto& entry : v->arr_val) {
                if (!entry.is_number() || !std::isfinite(entry.num_val) || std::fabs(entry.num_val) > 1e12) return false;
                values.push_back(static_cast<float>(entry.num_val));
            }
            return true;
        };
        if (!read_series("samples", out.samples) || !read_series("compare", out.compare)) {
            err = "A series accepts up to 128 numbers in the range -1e12 to 1e12";
            return false;
        }
        if (const auto* colors = obj.find("colors")) {
            if (!colors->is_array() || colors->arr_val.size() > 128) {
                err = "A chart accepts up to 128 colors";
                return false;
            }
            for (const auto& v : colors->arr_val) {
                UiColor c;
                if (!read_paint(v, c, palette, err)) { err = "Invalid chart color"; return false; }
                out.colors.push_back(c);
            }
        }
        read_str("data_bind", out.data_bind);
        read_str("compare_bind", out.compare_bind);
        read_b("smooth", out.smooth);
        read_b("hatched", out.hatched);
        read_b("markers", out.markers);
        read_b("round_caps", out.round_caps);
        read_f("segment_gap", out.segment_gap);
        out.segment_gap = std::clamp(out.segment_gap, 0.f, 32.f);
        read_f("area_opacity", out.area_opacity);
        out.area_opacity = std::clamp(out.area_opacity, 0.f, 1.f);
        if (const auto* lines = obj.find("grid_lines"); lines && lines->is_number()) {
            out.grid_lines = static_cast<int>(std::clamp(lines->num_val, 0.0, 12.0));
        }
    }
    read_b("hidden", out.hidden);
    read_b("floating", out.floating);
    if (const auto* min = obj.find("min_column_width")) {
        if (!min->is_number() || !std::isfinite(min->num_val) || min->num_val < 0 || min->num_val > 4096) {
            err = "min_column_width must be between 0 and 4096";
            return false;
        }
        out.min_column_width = static_cast<float>(min->num_val);
    }
    read_f("flex", out.flex);
    out.flex = std::clamp(out.flex, .01f, 1000.f);
    read_f("offset_x", out.offset_x);
    read_f("offset_y", out.offset_y);
    out.offset_x = std::clamp(out.offset_x, -8192.f, 8192.f);
    out.offset_y = std::clamp(out.offset_y, -8192.f, 8192.f);
    if (out.kind == UiNodeKind::Toggle) {
        read_str("switch_style", out.switch_style);
        if (out.switch_style != "auto" && out.switch_style != "pill" && out.switch_style != "rocker" &&
            out.switch_style != "outline" && out.switch_style != "slim" && out.switch_style != "power" &&
            out.switch_style != "led") {
            err = "Unknown switch style"; return false;
        }
        read_f("switch_w", out.switch_w);
        read_f("switch_h", out.switch_h);
        out.switch_w = std::clamp(out.switch_w, 8.f, 512.f);
        out.switch_h = std::clamp(out.switch_h, 8.f, 256.f);
    }
    if (out.kind == UiNodeKind::Slider || out.kind == UiNodeKind::Ring || out.kind == UiNodeKind::Toggle) {
        read_str("thumb_src", out.thumb_src);
        read_f("thumb_size", out.thumb_size);
        out.thumb_size = std::clamp(out.thumb_size, 0.f, 64.f);
        read_col("thumb_color", out.thumb_color);
        read_b("round_caps", out.round_caps);
        read_b("reverse", out.reverse);
        read_f("response", out.response);
        out.response = std::clamp(out.response, .125f, 8.f);
        read_f("segment_gap", out.segment_gap);
        out.segment_gap = std::clamp(out.segment_gap, 0.f, 20.f);
        if (const auto* n = obj.find("segments"); n && n->is_number() && std::isfinite(n->num_val))
            out.segments = static_cast<int>(std::clamp(n->num_val, 0.0, 128.0));
    }
    if (out.kind == UiNodeKind::Ring) {
        read_str("face", out.face);
        if (const auto* n = obj.find("blades"); n && n->is_number() && std::isfinite(n->num_val))
            out.blades = static_cast<int>(std::clamp(n->num_val, 4.0, 16.0));
        read_str("pointer", out.pointer);
        if (out.face != "plain" && out.face != "iris") {
            err = "Unknown dial face"; return false;
        }
        if (out.pointer != "dot" && out.pointer != "line" && out.pointer != "needle" && out.pointer != "none") {
            err = "Unknown dial pointer"; return false;
        }
    }
    if (out.kind == UiNodeKind::Slider) {
        read_str("thumb", out.thumb);
        read_str("track_style", out.track_style);
        if (out.track_style != "solid" && out.track_style != "wave" && out.track_style != "bipolar" && out.track_style != "ruler" &&
            out.track_style != "dots" && out.track_style != "segments") {
            err = "Unknown slider track"; return false;
        }
        if (out.thumb != "auto" && out.thumb != "round" && out.thumb != "block" && out.thumb != "meter" &&
            out.thumb != "diamond" && out.thumb != "hollow" && out.thumb != "fader" && out.thumb != "line") {
            err = "Unknown slider thumb";
            return false;
        }
        read_f("track_size", out.track_size);
        out.track_size = std::clamp(out.track_size, 2.0f, 32.0f);
    }
    if (!out.slider_vertical) read_b("vertical", out.slider_vertical);
    if (!out.slider_vertical) {
        if (const auto* ori = obj.find("orientation"); ori && ori->is_string() && to_lower_ascii(ori->str_val) == "vertical") {
            out.slider_vertical = true;
        }
    }
    read_b("show_search", out.show_search);

    if (!out.style.gap && (out.kind == UiNodeKind::Grid || out.kind == UiNodeKind::Row || out.kind == UiNodeKind::Column)) {
        if (const auto* gap = obj.find("spacing"); gap && gap->is_number() && std::isfinite(gap->num_val))
            out.style.gap = static_cast<float>(std::clamp(gap->num_val, 0., 64.));
    }
    if (const auto* cols = obj.find("columns"); cols && cols->is_number()) {
        out.columns = std::clamp(static_cast<int>(cols->num_val), 1, 12);
    }
    if (const auto* tks = obj.find("ticks"); tks && tks->is_number()) {
        out.ticks = static_cast<int>(std::clamp(tks->num_val, 0.0, 128.0));
    }
    if (const auto* xv = obj.find("x"); xv && xv->is_number()) { out.x = static_cast<float>(xv->num_val); out.has_x = true; }
    if (const auto* yv = obj.find("y"); yv && yv->is_number()) { out.y = static_cast<float>(yv->num_val); out.has_y = true; }
    if (const auto* wv = obj.find("w"); wv && wv->is_number()) { out.w = static_cast<float>(wv->num_val); out.has_w = true; }
    else if (const auto* wv2 = obj.find("width"); wv2 && wv2->is_number()) { out.w = static_cast<float>(wv2->num_val); out.has_w = true; }
    if (const auto* hv = obj.find("h"); hv && hv->is_number()) { out.h = static_cast<float>(hv->num_val); out.has_h = true; }
    else if (const auto* hv2 = obj.find("height"); hv2 && hv2->is_number()) { out.h = static_cast<float>(hv2->num_val); out.has_h = true; }

    read_f("min", out.min_val);
    read_f("max", out.max_val);
    read_f("step", out.step);
    read_f("value", out.value);
    if (!obj.find("value")) {
        const auto* initial = obj.find("default_value");
        if (initial && initial->is_bool()) out.value = initial->as_bool() ? 1.0f : 0.0f;
        else read_f("default_value", out.value);
    }
    read_f("min_x", out.min_x);
    read_f("max_x", out.max_x);
    read_f("min_y", out.min_y);
    read_f("max_y", out.max_y);
    read_f("start_angle", out.start_angle);
    read_f("end_angle", out.end_angle);
    if (out.kind == UiNodeKind::Divider) out.thickness = 1.f;
    if (obj.find("thickness")) read_f("thickness", out.thickness);
    else read_f("stroke_width", out.thickness);
    read_f("radius", out.radius);
    read_f("inner_radius", out.inner_radius);
    read_f("outer_radius", out.outer_radius);
    read_f("gap_deg", out.gap_deg);
    read_f("x2", out.x2);
    read_f("y2", out.y2);

    read_col("track_color", out.track_color);
    read_col("fill_color", out.fill_color);
    if (!out.fill_color.set) read_col("fill", out.fill_color);
    if (!out.fill_color.set) read_col("tint", out.fill_color);
    read_col("fill_gradient_end", out.fill_gradient_end);
    read_col("stroke_color", out.stroke_color);
    if (!out.stroke_color.set) read_col("stroke", out.stroke_color);

    if (const auto* ns = obj.find("nine_slice")) {
        if (!parse_nine_slice(*ns, out.nine_slice, err)) return false;
        if (out.nine_slice.image.empty() && !out.image_path.empty()) {
            out.nine_slice.image = out.image_path;
            out.nine_slice.active = true;
        }
    }

    if (const auto* opts = obj.find("options"); opts && opts->is_array()) {
        out.options.reserve(opts->arr_val.size());
        for (const auto& o : opts->arr_val) {
            if (o.is_string()) out.options.push_back(o.str_val);
            else if (o.is_object()) {
                if (const auto* lbl = o.find("label"); lbl && lbl->is_string()) out.options.push_back(lbl->str_val);
            }
        }
    }

    if (const auto* items = obj.find("items"); items && items->is_array()) {
        if (out.kind == UiNodeKind::Listbox && out.options.empty()) {
            out.options.reserve(items->arr_val.size());
            for (const auto& o : items->arr_val) {
                if (o.is_string()) out.options.push_back(o.str_val);
                else if (o.is_object()) {
                    if (const auto* lbl = o.find("label"); lbl && lbl->is_string()) out.options.push_back(lbl->str_val);
                }
            }
        }
        out.radial_items.reserve(items->arr_val.size());
        size_t idx = 0;
        for (const auto& it : items->arr_val) {
            if (!it.is_object()) continue;
            UiRadialItem ri;
            if (const auto* iid = it.find("id"); iid && iid->is_string()) ri.id = iid->str_val;
            else ri.id = "item_" + std::to_string(idx);
            if (const auto* lbl = it.find("label"); lbl && lbl->is_string()) ri.label = lbl->str_val;
            if (const auto* sub = it.find("sublabel"); sub && sub->is_string()) ri.sublabel = sub->str_val;
            if (const auto* act = it.find("action"); act && act->is_string()) ri.action = act->str_val;
            if (const auto* aw = it.find("action_widget"); aw && aw->is_string()) ri.action_widget = aw->str_val;
            if (const auto* col = it.find("color")) (void)read_paint(*col, ri.color, palette, err);
            out.radial_items.push_back(std::move(ri));
            ++idx;
            if (out.radial_items.size() >= 16) break;
        }
    }

    if (const auto* pts = obj.find("points"); pts && pts->is_array()) {
        for (const auto& pt : pts->arr_val) {
            if (pt.is_array() && pt.arr_val.size() >= 2) {
                out.points.emplace_back(static_cast<float>(pt.arr_val[0].as_number(0.0)),
                                        static_cast<float>(pt.arr_val[1].as_number(0.0)));
            } else if (pt.is_object()) {
                const auto* px = pt.find("x");
                const auto* py = pt.find("y");
                out.points.emplace_back(px ? static_cast<float>(px->as_number(0.0)) : 0.0f,
                                        py ? static_cast<float>(py->as_number(0.0)) : 0.0f);
            }
            if (out.points.size() >= 64) break;
        }
    }

    for (const auto& p : out.points) {
        if (!(std::abs(p.first) <= 16384.0f && std::abs(p.second) <= 16384.0f)) {
            err = "point coordinates must be within 16384 logical pixels"; return false;
        }
    }
    if ((out.shape_kind == "bezier" && out.points.size() != 4) ||
        (out.shape_kind == "polyline" && out.points.size() < 2)) {
        err = "bezier needs four points, polyline at least two"; return false;
    }

    if (!err.empty()) return false;
    if (out.shape_kind == "polygon" && out.points.empty()) {
        // Explicit vertex lists win. A side count describes a regular polygon in the node's box.
        const auto* count = obj.find("sides");
        const int sides = static_cast<int>(std::clamp(count ? count->as_number(6.0) : 6.0, 3.0, 32.0));
        const float rx = out.has_w ? out.w * 0.5f : out.radius;
        const float ry = out.has_h ? out.h * 0.5f : out.radius;
        for (int i = 0; i < sides; ++i) {
            const float a = 2.0f * kPi * (static_cast<float>(i) / sides - 0.25f);
            out.points.emplace_back(rx * (1.0f + std::cos(a)), ry * (1.0f + std::sin(a)));
        }
    }

    if (const auto* st = obj.find("style")) {
        if (!parse_style_override(*st, out.style, err, palette)) return false;
    }

    if (const auto* ch = obj.find("children")) {
        if (!ch->is_array()) {
            err = "node.children must be an array";
            return false;
        }
        out.children.reserve(ch->arr_val.size());
        for (const auto& c : ch->arr_val) {
            UiNode child;
            if (!parse_node_tree(c, child, total_nodes, depth + 1, palette, err)) return false;
            out.children.push_back(std::move(child));
        }
    }
    return true;
}

// Safe expression lexer + recursive-descent evaluator for visible_when / disabled_when.
struct ExprTok {
    enum class Kind {
        End, Ident, Number, String, Bool, Null,
        Not, And, Or, Eq, Neq, Lt, Le, Gt, Ge, LParen, RParen, Invalid
    };
    Kind kind = Kind::End;
    std::string text;
    double num = 0.0;
    bool bval = false;
};

std::vector<ExprTok> tokenize_expr(std::string_view expr, bool& ok) {
    ok = true;
    std::vector<ExprTok> out;
    size_t i = 0;
    const size_t n = expr.size();
    while (i < n && out.size() < 128) {
        const char c = expr[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++i; continue; }
        if (c == '(') { out.push_back({ExprTok::Kind::LParen, "(", 0.0, false}); ++i; continue; }
        if (c == ')') { out.push_back({ExprTok::Kind::RParen, ")", 0.0, false}); ++i; continue; }
        if (c == '!' && i + 1 < n && expr[i + 1] == '=') { out.push_back({ExprTok::Kind::Neq, "!=", 0.0, false}); i += 2; continue; }
        if (c == '!') { out.push_back({ExprTok::Kind::Not, "!", 0.0, false}); ++i; continue; }
        if (c == '=' && i + 1 < n && expr[i + 1] == '=') { out.push_back({ExprTok::Kind::Eq, "==", 0.0, false}); i += 2; continue; }
        if (c == '&' && i + 1 < n && expr[i + 1] == '&') { out.push_back({ExprTok::Kind::And, "&&", 0.0, false}); i += 2; continue; }
        if (c == '|' && i + 1 < n && expr[i + 1] == '|') { out.push_back({ExprTok::Kind::Or, "||", 0.0, false}); i += 2; continue; }
        if (c == '<' && i + 1 < n && expr[i + 1] == '=') { out.push_back({ExprTok::Kind::Le, "<=", 0.0, false}); i += 2; continue; }
        if (c == '<') { out.push_back({ExprTok::Kind::Lt, "<", 0.0, false}); ++i; continue; }
        if (c == '>' && i + 1 < n && expr[i + 1] == '=') { out.push_back({ExprTok::Kind::Ge, ">=", 0.0, false}); i += 2; continue; }
        if (c == '>') { out.push_back({ExprTok::Kind::Gt, ">", 0.0, false}); ++i; continue; }
        if (c == '\'' || c == '"') {
            const char quote = c;
            ++i;
            std::string s;
            bool closed = false;
            while (i < n) {
                if (expr[i] == '\\' && i + 1 < n) {
                    s.push_back(expr[i + 1]);
                    i += 2;
                    continue;
                }
                if (expr[i] == quote) {
                    ++i;
                    closed = true;
                    break;
                }
                s.push_back(expr[i++]);
            }
            if (!closed) { ok = false; return {}; }
            out.push_back({ExprTok::Kind::String, std::move(s), 0.0, false});
            continue;
        }
        if ((c >= '0' && c <= '9') ||
            (c == '-' && i + 1 < n && expr[i + 1] >= '0' && expr[i + 1] <= '9')) {
            const size_t start = i;
            if (expr[i] == '-') ++i;
            while (i < n && expr[i] >= '0' && expr[i] <= '9') ++i;
            if (i < n && expr[i] == '.') {
                ++i;
                while (i < n && expr[i] >= '0' && expr[i] <= '9') ++i;
            }
            const std::string tok(expr.substr(start, i - start));
            char* endp = nullptr;
            const double val = std::strtod(tok.c_str(), &endp);
            if (!endp || static_cast<size_t>(endp - tok.c_str()) != tok.size() || !std::isfinite(val)) {
                ok = false;
                return {};
            }
            out.push_back({ExprTok::Kind::Number, tok, val, false});
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            const size_t start = i;
            while (i < n && (std::isalnum(static_cast<unsigned char>(expr[i])) || expr[i] == '_' || expr[i] == '.')) ++i;
            const std::string ident(expr.substr(start, i - start));
            if (ident == "true") out.push_back({ExprTok::Kind::Bool, ident, 1.0, true});
            else if (ident == "false") out.push_back({ExprTok::Kind::Bool, ident, 0.0, false});
            else if (ident == "null" || ident == "nil") out.push_back({ExprTok::Kind::Null, ident, 0.0, false});
            else if (ident == "and") out.push_back({ExprTok::Kind::And, ident, 0.0, false});
            else if (ident == "or") out.push_back({ExprTok::Kind::Or, ident, 0.0, false});
            else if (ident == "not") out.push_back({ExprTok::Kind::Not, ident, 0.0, false});
            else out.push_back({ExprTok::Kind::Ident, ident, 0.0, false});
            continue;
        }
        ok = false;
        return {};
    }
    if (i < n) { ok = false; return {}; }
    out.push_back({ExprTok::Kind::End, "", 0.0, false});
    return out;
}

struct ExprEval {
    const std::vector<ExprTok>& toks;
    const JsonValue& state;
    size_t pos = 0;
    bool ok = true;

    const ExprTok& cur() const noexcept { return toks[pos]; }

    static bool json_equal(const JsonValue& a, const JsonValue& b) noexcept {
        if (a.type == b.type) {
            switch (a.type) {
            case JsonValue::Type::Null: return true;
            case JsonValue::Type::Bool: return a.bool_val == b.bool_val;
            case JsonValue::Type::Number: return std::fabs(a.num_val - b.num_val) < 1e-6;
            case JsonValue::Type::String: return a.str_val == b.str_val;
            default: return false;
            }
        }
        if (a.is_bool() && b.is_number()) return (a.bool_val ? 1.0 : 0.0) == b.num_val;
        if (a.is_number() && b.is_bool()) return a.num_val == (b.bool_val ? 1.0 : 0.0);
        return false;
    }

    JsonValue parse_or(int depth) {
        if (depth > 16) { ok = false; return JsonValue::make_bool(false); }
        JsonValue left = parse_and(depth + 1);
        while (ok && cur().kind == ExprTok::Kind::Or) {
            ++pos;
            JsonValue right = parse_and(depth + 1);
            left = JsonValue::make_bool(left.truthy() || right.truthy());
        }
        return left;
    }

    JsonValue parse_and(int depth) {
        if (depth > 16) { ok = false; return JsonValue::make_bool(false); }
        JsonValue left = parse_eq(depth + 1);
        while (ok && cur().kind == ExprTok::Kind::And) {
            ++pos;
            JsonValue right = parse_eq(depth + 1);
            left = JsonValue::make_bool(left.truthy() && right.truthy());
        }
        return left;
    }

    JsonValue parse_eq(int depth) {
        if (depth > 16) { ok = false; return JsonValue::make_bool(false); }
        JsonValue left = parse_rel(depth + 1);
        while (ok && (cur().kind == ExprTok::Kind::Eq || cur().kind == ExprTok::Kind::Neq)) {
            const auto op = cur().kind;
            ++pos;
            JsonValue right = parse_rel(depth + 1);
            const bool eq = json_equal(left, right);
            left = JsonValue::make_bool(op == ExprTok::Kind::Eq ? eq : !eq);
        }
        return left;
    }

    JsonValue parse_rel(int depth) {
        if (depth > 16) { ok = false; return JsonValue::make_bool(false); }
        JsonValue left = parse_unary(depth + 1);
        while (ok && (cur().kind == ExprTok::Kind::Lt || cur().kind == ExprTok::Kind::Le ||
                      cur().kind == ExprTok::Kind::Gt || cur().kind == ExprTok::Kind::Ge)) {
            const auto op = cur().kind;
            ++pos;
            JsonValue right = parse_unary(depth + 1);
            const double a = left.as_number(0.0);
            const double b = right.as_number(0.0);
            bool res = false;
            if (op == ExprTok::Kind::Lt) res = a < b;
            else if (op == ExprTok::Kind::Le) res = a <= b;
            else if (op == ExprTok::Kind::Gt) res = a > b;
            else res = a >= b;
            left = JsonValue::make_bool(res);
        }
        return left;
    }

    JsonValue parse_unary(int depth) {
        if (depth > 16) { ok = false; return JsonValue::make_bool(false); }
        if (cur().kind == ExprTok::Kind::Not) {
            ++pos;
            return JsonValue::make_bool(!parse_unary(depth + 1).truthy());
        }
        return parse_primary(depth + 1);
    }

    JsonValue parse_primary(int depth) {
        if (depth > 16) { ok = false; return JsonValue::make_null(); }
        const ExprTok t = cur();
        switch (t.kind) {
        case ExprTok::Kind::Bool:
            ++pos;
            return JsonValue::make_bool(t.bval);
        case ExprTok::Kind::Number:
            ++pos;
            return JsonValue::make_number(t.num);
        case ExprTok::Kind::String:
            ++pos;
            return JsonValue::make_string(t.text);
        case ExprTok::Kind::Null:
            ++pos;
            return JsonValue::make_null();
        case ExprTok::Kind::Ident: {
            ++pos;
            const JsonValue* resolved = resolve_state_path(state, t.text);
            return resolved ? *resolved : JsonValue::make_null();
        }
        case ExprTok::Kind::LParen: {
            ++pos;
            JsonValue inner = parse_or(depth + 1);
            if (!ok || cur().kind != ExprTok::Kind::RParen) {
                ok = false;
                return JsonValue::make_null();
            }
            ++pos;
            return inner;
        }
        default:
            ok = false;
            return JsonValue::make_null();
        }
    }
};

CustomUiStore* store_from(void* ctx) noexcept {
    return static_cast<CustomUiStore*>(ctx);
}

} // namespace

bool parse_ui_image_fit(std::string_view s, UiImageFit& out) noexcept {
    const std::string low = to_lower_ascii(s);
    if (low.empty() || low == "contain") { out = UiImageFit::Contain; return true; }
    if (low == "cover") { out = UiImageFit::Cover; return true; }
    if (low == "stretch") { out = UiImageFit::Stretch; return true; }
    if (low == "tile") { out = UiImageFit::Tile; return true; }
    return false;
}

const char* ui_image_fit_name(UiImageFit fit) noexcept {
    switch (fit) {
    case UiImageFit::Cover: return "cover";
    case UiImageFit::Stretch: return "stretch";
    case UiImageFit::Tile: return "tile";
    case UiImageFit::Contain:
    default: return "contain";
    }
}

bool parse_ui_anchor(std::string_view s, UiAnchor& out) noexcept {
    return parse_anchor(s, out);
}

const char* ui_anchor_name(UiAnchor anchor) noexcept {
    switch (anchor) {
    case UiAnchor::TopLeft: return "top_left";
    case UiAnchor::TopCenter: return "top_center";
    case UiAnchor::TopRight: return "top_right";
    case UiAnchor::CenterLeft: return "center_left";
    case UiAnchor::Center: return "center";
    case UiAnchor::CenterRight: return "center_right";
    case UiAnchor::BottomLeft: return "bottom_left";
    case UiAnchor::BottomCenter: return "bottom_center";
    case UiAnchor::BottomRight: return "bottom_right";
    default: return "top_left";
    }
}

std::string ui_color_to_hex(const UiColor& c) {
    auto b = [](float f) -> unsigned {
        if (!std::isfinite(f)) return 0u;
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

bool parse_ui_nine_slice(const JsonValue& v, UiNineSlice& out, std::string& err) {
    return parse_nine_slice(v, out, err);
}

JsonValue serialize_ui_nine_slice(const UiNineSlice& ns) {
    JsonValue obj = JsonValue::make_object();
    obj.set("image", JsonValue::make_string(ns.image));
    obj.set("l", JsonValue::make_number(ns.l));
    obj.set("t", JsonValue::make_number(ns.t));
    obj.set("r", JsonValue::make_number(ns.r));
    obj.set("b", JsonValue::make_number(ns.b));
    if (ns.tint.set) obj.set("tint", JsonValue::make_string(ui_color_to_hex(ns.tint)));
    return obj;
}

uint32_t UiColor::to_u32(float alpha_mul) const noexcept {
    const auto to_byte = [](float f) -> uint32_t {
        if (!std::isfinite(f)) return 0u;
        return static_cast<uint32_t>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f));
    };
    const uint32_t cr = to_byte(r);
    const uint32_t cg = to_byte(g);
    const uint32_t cb = to_byte(b);
    const uint32_t ca = to_byte(a * alpha_mul);
    return (ca << 24) | (cb << 16) | (cg << 8) | cr; // IM_COL32 ABGR layout
}

bool parse_ui_color_string(std::string_view s, UiColor& out) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    if (s.empty()) return false;
    if (s[0] == '#') {
        const std::string_view hex = s.substr(1);
        if (hex.size() == 3 || hex.size() == 4) {
            const int r = hex_nibble(hex[0]);
            const int g = hex_nibble(hex[1]);
            const int b = hex_nibble(hex[2]);
            const int a = hex.size() == 4 ? hex_nibble(hex[3]) : 15;
            if (r < 0 || g < 0 || b < 0 || a < 0) return false;
            out = UiColor::rgba(r / 15.0f, g / 15.0f, b / 15.0f, a / 15.0f);
            return true;
        }
        if (hex.size() == 6 || hex.size() == 8) {
            auto pair = [&](size_t idx) -> int {
                const int hi = hex_nibble(hex[idx]);
                const int lo = hex_nibble(hex[idx + 1]);
                return (hi < 0 || lo < 0) ? -1 : ((hi << 4) | lo);
            };
            const int r = pair(0), g = pair(2), b = pair(4);
            const int a = hex.size() == 8 ? pair(6) : 255;
            if (r < 0 || g < 0 || b < 0 || a < 0) return false;
            out = UiColor::rgba(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
            return true;
        }
        return false;
    }
    const std::string low = to_lower_ascii(s);
    if (low == "transparent") {
        out = UiColor::rgba(0.0f, 0.0f, 0.0f, 0.0f);
        return true;
    }
    if (low.rfind("rgba(", 0) == 0 || low.rfind("rgb(", 0) == 0) {
        const size_t open = low.find('(');
        const size_t close = low.rfind(')');
        if (open == std::string::npos || close == std::string::npos || close <= open + 1) return false;
        const std::string inner = low.substr(open + 1, close - open - 1);
        float vals[4]{0.0f, 0.0f, 0.0f, 1.0f};
        int count = 0;
        const char* p = inner.c_str();
        while (*p && count < 4) {
            while (*p == ' ' || *p == '\t' || *p == ',') ++p;
            if (!*p) break;
            char* ep = nullptr;
            const float v = std::strtof(p, &ep);
            if (ep == p || !std::isfinite(v)) return false;
            vals[count++] = v;
            p = ep;
        }
        if (count != 3 && count != 4) return false;
        const float r = vals[0] > 1.0f ? vals[0] / 255.0f : vals[0];
        const float g = vals[1] > 1.0f ? vals[1] / 255.0f : vals[1];
        const float b = vals[2] > 1.0f ? vals[2] / 255.0f : vals[2];
        const float a = (count == 4) ? (vals[3] > 1.0f ? vals[3] / 255.0f : vals[3]) : 1.0f;
        out = UiColor::rgba(std::clamp(r, 0.0f, 1.0f), std::clamp(g, 0.0f, 1.0f),
                            std::clamp(b, 0.0f, 1.0f), std::clamp(a, 0.0f, 1.0f));
        return true;
    }
    return false;
}

bool parse_ui_color(const JsonValue& v, UiColor& out) {
    if (v.is_string()) return parse_ui_color_string(v.str_val, out);
    if (v.is_array() && (v.arr_val.size() == 3 || v.arr_val.size() == 4)) {
        float c[4]{0.0f, 0.0f, 0.0f, 1.0f};
        bool any_gt1 = false;
        for (size_t i = 0; i < v.arr_val.size(); ++i) {
            if (!v.arr_val[i].is_number()) return false;
            c[i] = static_cast<float>(v.arr_val[i].num_val);
            if (!std::isfinite(c[i])) return false;
            if (c[i] > 1.0f) any_gt1 = true;
        }
        const float div = any_gt1 ? 255.0f : 1.0f;
        const float a = v.arr_val.size() == 4 ? (c[3] > 1.0f ? c[3] / 255.0f : c[3]) : 1.0f;
        out = UiColor::rgba(std::clamp(c[0] / div, 0.0f, 1.0f),
                            std::clamp(c[1] / div, 0.0f, 1.0f),
                            std::clamp(c[2] / div, 0.0f, 1.0f),
                            std::clamp(a, 0.0f, 1.0f));
        return true;
    }
    return false;
}

UiTheme resolve_theme_preset(std::string_view preset) {
    while (!preset.empty() && (preset.front() == ' ' || preset.front() == '\t')) preset.remove_prefix(1);
    while (!preset.empty() && (preset.back() == ' ' || preset.back() == '\t')) preset.remove_suffix(1);
    std::string p = to_lower_ascii(preset);
    for (char& ch : p) {
        if (ch == ' ' || ch == '-') ch = '_';
    }
    // Keep file defaults and historical aliases identical across BSX,
    // the Designer and MCP. Build the small table once, outside drawing.
    static const auto presets = [] {
        std::vector<std::pair<std::string, UiTheme>> result;
        JsonValue rows;
        std::string err;
        if (parse_json(kDesignerPalettes, rows, err)) {
            for (const auto& row : rows.arr_val) {
                const auto* id = row.find("id");
                const auto* style = row.find("theme");
                UiStyleOverride patch;
                if (!id || !style || !parse_style_override(*style, patch, err)) continue;
                auto theme = merge_ui_style(UiTheme{}, patch);
                theme.preset = id->str_val;
                result.emplace_back(theme.preset, theme);
                if (const auto* aliases = row.find("aliases"))
                    for (const auto& alias : aliases->arr_val) result.emplace_back(alias.str_val, theme);
            }
        }
        return result;
    }();
    for (const auto& item : presets) if (item.first == p) return item.second;
    for (const auto& item : presets) if (item.first == "crimson_dark") return item.second;
    return UiTheme{};
}

UiTheme merge_ui_style(const UiTheme& base, const UiStyleOverride& ov) {
    UiTheme t = base;
    if (ov.bg.set) t.bg = ov.bg;
    if (ov.bg_gradient_end.set) t.bg_gradient_end = ov.bg_gradient_end;
    else if (ov.bg.set) t.bg_gradient_end = ov.bg;
    if (ov.surface.set) t.surface = ov.surface;
    if (ov.accent.set) t.accent = ov.accent;
    if (ov.accent_secondary.set) t.accent_secondary = ov.accent_secondary;
    if (ov.text.set) t.text = ov.text;
    if (ov.text_muted.set) t.text_muted = ov.text_muted;
    if (ov.border.set) t.border = ov.border;
    if (ov.border_width) t.border_width = *ov.border_width;
    if (ov.radius) t.radius = *ov.radius;
    if (ov.shadow_alpha) t.shadow_alpha = *ov.shadow_alpha;
    if (ov.shadow_size) t.shadow_size = *ov.shadow_size;
    if (ov.padding) t.padding = *ov.padding;
    if (ov.spacing) t.spacing = *ov.spacing;
    if (ov.font) t.font = *ov.font;
    if (ov.font_size) t.font_size = *ov.font_size;
    if (ov.nine_slice) t.nine_slice = *ov.nine_slice;
    return t;
}

bool parse_custom_ui_doc(std::string_view json_utf8,
                         std::string_view owner,
                         std::string_view doc_id,
                         std::string_view asset_root,
                         CustomUiDoc& out,
                         std::string& err) {
    err.clear();
    if (!valid_identifier(owner) || !valid_identifier(doc_id)) {
        err = "owner and doc_id must be non-empty strings (1..64 bytes)";
        return false;
    }
    JsonValue root;
    if (!parse_json(json_utf8, root, err)) return false;
    if (!root.is_object()) {
        err = "document root must be a JSON object";
        return false;
    }
    const auto* schema = root.find("schema");
    if (!schema || !schema->is_string() || schema->str_val != BSX_CUSTOM_UI_SCHEMA_V1) {
        err = "schema must be \"bsx.ui/1\"";
        return false;
    }
    out = {};
    out.owner = std::string(owner);
    out.doc_id = std::string(doc_id);
    out.asset_root = std::string(asset_root);
    if (const auto* idv = root.find("id"); idv && idv->is_string() && !idv->str_val.empty()) {
        out.id = idv->str_val;
    } else {
        out.id = out.doc_id;
    }
    if (const auto* tv = root.find("title"); tv && tv->is_string()) {
        out.title = tv->str_val;
    } else {
        out.title = out.id;
    }
    if (const auto* rep = root.find("replace_default_ui"); rep && !rep->is_null()) {
        if (!rep->is_bool()) {
            err = "replace_default_ui must be a boolean";
            return false;
        }
        out.replace_default_ui = rep->bool_val;
    }

    // Theme
    std::string preset = "crimson_dark";
    if (const auto* th = root.find("theme")) {
        if (!th->is_object()) {
            err = "theme must be an object";
            return false;
        }
        if (const auto* pr = th->find("preset"); pr && pr->is_string()) preset = pr->str_val;
        out.theme = resolve_theme_preset(preset);
        UiStyleOverride theme_ov;
        if (!parse_style_override(*th, theme_ov, err)) return false;
        out.theme = merge_ui_style(out.theme, theme_ov);
    } else {
        out.theme = resolve_theme_preset(preset);
    }

    // Fonts
    if (const auto* fonts = root.find("fonts")) {
        if (!fonts->is_array()) {
            err = "fonts must be an array";
            return false;
        }
        for (const auto& f : fonts->arr_val) {
            if (!f.is_object()) {
                err = "each font entry must be an object";
                return false;
            }
            const auto* fid = f.find("id");
            const auto* ffile = f.find("file");
            if (!fid || !fid->is_string() || fid->str_val.empty() ||
                !ffile || !ffile->is_string() || ffile->str_val.empty()) {
                err = "font entry requires non-empty id and file";
                return false;
            }
            UiFontDef def;
            def.id = fid->str_val;
            def.file = ffile->str_val;
            if (const auto* sz = f.find("size"); sz && sz->is_number() && std::isfinite(sz->num_val)) {
                def.size = std::clamp(static_cast<float>(sz->num_val), 8.0f, 72.0f);
            }
            out.fonts.push_back(std::move(def));
            if (out.fonts.size() >= 16) break;
        }
    }

    // Optional initial state object
    if (const auto* st = root.find("state")) {
        if (!st->is_object()) {
            err = "state must be a JSON object";
            return false;
        }
        out.initial_state = *st;
    }

    // Surfaces
    const auto* surfaces = root.find("surfaces");
    if (!surfaces || !surfaces->is_array() || surfaces->arr_val.empty()) {
        err = "surfaces must be a non-empty array";
        return false;
    }
    if (surfaces->arr_val.size() > BSX_CUSTOM_UI_MAX_SURFACES_PER_DOC) {
        err = "document exceeds maximum surface count";
        return false;
    }
    size_t total_nodes = 0;
    for (size_t si = 0; si < surfaces->arr_val.size(); ++si) {
        const auto& s_obj = surfaces->arr_val[si];
        if (!s_obj.is_object()) {
            err = "surface must be an object";
            return false;
        }
        UiSurface surf;
        if (const auto* sid = s_obj.find("id"); sid && sid->is_string() && !sid->str_val.empty()) {
            surf.id = sid->str_val;
        } else {
            surf.id = "surface_" + std::to_string(si);
        }
        if (const auto* sk = s_obj.find("kind"); sk && sk->is_string()) {
            if (!parse_surface_kind(sk->str_val, surf.kind)) {
                err = "unknown surface kind: " + sk->str_val;
                return false;
            }
        }
        // Kind-specific ergonomic defaults
        if (surf.kind == UiSurfaceKind::Hud) {
            surf.interactive = false;
            surf.draggable = false;
            surf.closable = false;
            surf.show_title_bar = false;
        } else if (surf.kind == UiSurfaceKind::Radial) {
            surf.anchor = UiAnchor::Center;
            surf.interactive = true;
            surf.draggable = false;
            surf.closable = true;
            surf.show_title_bar = false;
            surf.w = 320.0f;
            surf.h = 320.0f;
        } else if (surf.kind == UiSurfaceKind::Card) {
            surf.interactive = true;
            surf.draggable = true;
            surf.closable = false;
            surf.show_title_bar = false;
        } else if (surf.kind == UiSurfaceKind::Drawer) {
            surf.anchor = UiAnchor::CenterRight;
            surf.draggable = false;
            surf.closable = true;
            surf.show_title_bar = true;
            surf.w = 360.0f;
        }

        if (const auto* stitle = s_obj.find("title"); stitle && stitle->is_string()) surf.title = stitle->str_val;
        else surf.title = surf.id;
        if (const auto* anc = s_obj.find("anchor"); anc && anc->is_string()) {
            if (!parse_anchor(anc->str_val, surf.anchor)) {
                err = "unknown anchor: " + anc->str_val;
                return false;
            }
        }
        if (const auto* xv = s_obj.find("x"); xv && xv->is_number()) surf.x = static_cast<float>(xv->num_val);
        if (const auto* yv = s_obj.find("y"); yv && yv->is_number()) surf.y = static_cast<float>(yv->num_val);
        if (const auto* wv = s_obj.find("w"); wv && wv->is_number()) { surf.w = static_cast<float>(wv->num_val); surf.has_w = true; }
        if (const auto* hv = s_obj.find("h"); hv && hv->is_number()) { surf.h = static_cast<float>(hv->num_val); surf.has_h = true; }
        auto fraction = [&](const char* name, std::optional<float>& dst) {
            if (const auto* v = s_obj.find(name)) {
                const auto f = v->as_number(-1.);
                if (!(f > 0 && f <= 1)) { err = std::string(name) + " must be a fraction in (0,1]"; return false; }
                dst = static_cast<float>(f);
            }
            return true;
        };
        if (!fraction("w_pct", surf.w_pct) || !fraction("h_pct", surf.h_pct)) return false;
        if (const auto* xpv = s_obj.find("x_pct"); xpv && xpv->is_number()) { surf.x_pct = static_cast<float>(xpv->num_val); surf.has_x_pct = true; }
        if (const auto* ypv = s_obj.find("y_pct"); ypv && ypv->is_number()) { surf.y_pct = static_cast<float>(ypv->num_val); surf.has_y_pct = true; }
        if (const auto* dr = s_obj.find("draggable"); dr && dr->is_bool()) surf.draggable = dr->bool_val;
        if (const auto* rs = s_obj.find("resizable"); rs && rs->is_bool()) surf.resizable = rs->bool_val;
        if (const auto* it = s_obj.find("interactive"); it && it->is_bool()) surf.interactive = it->bool_val;
        if (const auto* cl = s_obj.find("closable"); cl && cl->is_bool()) surf.closable = cl->bool_val;
        if (const auto* tb = s_obj.find("show_title_bar"); tb && tb->is_bool()) surf.show_title_bar = tb->bool_val;
        if (const auto* vis = s_obj.find("visible"); vis && vis->is_bool()) surf.default_visible = vis->bool_val;
        if (const auto* hk = s_obj.find("hotkey"); hk && hk->is_string()) surf.hotkey = hk->str_val;
        if (const auto* vw = s_obj.find("visible_when"); vw && vw->is_string()) surf.visible_when = vw->str_val;

        if (const auto* anim = s_obj.find("animation"); anim && anim->is_object()) {
            if (const auto* ent = anim->find("enter"); ent && ent->is_string()) {
                surf.animation.enter = parse_enter_anim(ent->str_val);
            }
            if (const auto* dur = anim->find("duration_ms"); dur && dur->is_number() && std::isfinite(dur->num_val)) {
                surf.animation.duration_ms = std::clamp(static_cast<float>(dur->num_val), 0.0f, 2000.0f);
            }
        }
        if (const auto* st = s_obj.find("style")) {
            if (!parse_style_override(*st, surf.style, err, &out.theme)) return false;
        }
        if (const auto* ch = s_obj.find("children")) {
            if (!ch->is_array()) {
                err = "surface.children must be an array";
                return false;
            }
            surf.children.reserve(ch->arr_val.size());
            for (const auto& c : ch->arr_val) {
                UiNode node;
                if (!parse_node_tree(c, node, total_nodes, 0, &out.theme, err)) return false;
                surf.children.push_back(std::move(node));
            }
        }
        out.surfaces.push_back(std::move(surf));
    }
    return true;
}

// A chart sample can be read by a label and written by a slider. Only
// address existing elements. A typo must never grow or replace the array.
static bool sample_index(std::string_view seg, size_t count, size_t& index) noexcept {
    if (seg.empty() || seg.size() > 8) return false;
    index = 0;
    for (char c : seg) {
        if (c < '0' || c > '9') return false;
        index = index*10 + static_cast<size_t>(c-'0');
    }
    return index < count;
}

const JsonValue* resolve_state_path(const JsonValue& state, std::string_view path) noexcept {
    if (path.empty()) return nullptr;
    if (path.rfind("state.", 0) == 0) path.remove_prefix(6);
    if (path.empty()) return &state;
    const JsonValue* cur = &state;
    while (!path.empty() && cur) {
        const size_t dot = path.find('.');
        const std::string_view seg = dot == std::string_view::npos ? path : path.substr(0, dot);
        if (cur->is_array()) {
            size_t index = 0;
            if (!sample_index(seg, cur->arr_val.size(), index)) return nullptr;
            cur = &cur->arr_val[index];
        } else {
            cur = cur->find(seg);
        }
        if (dot == std::string_view::npos) break;
        path.remove_prefix(dot + 1);
    }
    return cur;
}

void set_state_path(JsonValue& state, std::string_view path, JsonValue value) {
    if (path.empty()) return;
    if (path.rfind("state.", 0) == 0) path.remove_prefix(6);
    if (path.empty()) return;
    if (!state.is_object()) state = JsonValue::make_object();
    JsonValue* cur = &state;
    while (true) {
        const size_t dot = path.find('.');
        const bool last = dot == std::string_view::npos;
        const auto seg = path.substr(0, dot);
        if (cur->is_array()) {
            size_t index = 0;
            if (!sample_index(seg, cur->arr_val.size(), index)) return;
            auto& item = cur->arr_val[index];
            if (last) {
                item = std::move(value);
                return;
            }
            if (!item.is_array() && !item.is_object()) return;
            cur = &item;
        } else {
            if (last) {
                cur->set(std::string(seg), std::move(value));
                return;
            }
            JsonValue* next = cur->find_mut(seg);
            if (!next || (!next->is_object() && !next->is_array())) {
                cur->set(std::string(seg), JsonValue::make_object());
                next = cur->find_mut(seg);
            }
            cur = next;
        }
        path.remove_prefix(dot + 1);
    }
}

bool eval_ui_condition(std::string_view expr, const JsonValue& state, bool empty_default, bool* out_valid) {
    while (!expr.empty() && (expr.front() == ' ' || expr.front() == '\t')) expr.remove_prefix(1);
    while (!expr.empty() && (expr.back() == ' ' || expr.back() == '\t')) expr.remove_suffix(1);
    if (expr.empty()) {
        if (out_valid) *out_valid = true;
        return empty_default;
    }
    bool tok_ok = false;
    const auto toks = tokenize_expr(expr, tok_ok);
    if (!tok_ok || toks.empty()) {
        if (out_valid) *out_valid = false;
        return false;
    }
    ExprEval ev{toks, state, 0, true};
    const JsonValue res = ev.parse_or(0);
    const bool valid = ev.ok && ev.cur().kind == ExprTok::Kind::End;
    if (out_valid) *out_valid = valid;
    return valid && res.truthy();
}

bool is_reparse_point_path(const std::filesystem::path& p) noexcept {
    if (p.empty()) return false;
    const DWORD attrs = GetFileAttributesW(p.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

bool is_allowed_image_extension(std::string_view ext_lower) noexcept {
    return ext_lower == ".png" || ext_lower == ".jpg" || ext_lower == ".jpeg" ||
           ext_lower == ".bmp" || ext_lower == ".webp";
}

bool resolve_confined_asset_path(std::string_view asset_root_utf8,
                                 std::string_view rel_path_utf8,
                                 AssetKind kind,
                                 std::filesystem::path& out_path,
                                 std::string* out_err) {
    out_path.clear();
    if (asset_root_utf8.empty() || rel_path_utf8.empty()) {
        write_err(out_err, "asset root and relative path must be non-empty");
        return false;
    }
    for (unsigned char c : rel_path_utf8) {
        if (c < 0x20u || c == 0x7Fu || c == ':' || c == '*' || c == '?' || c == '"' ||
            c == '<' || c == '>' || c == '|') {
            write_err(out_err, "illegal character in asset path");
            return false;
        }
    }
    if (rel_path_utf8.front() == '/' || rel_path_utf8.front() == '\\') {
        write_err(out_err, "absolute asset paths are forbidden");
        return false;
    }
    // Reject any ".." or "." or empty segment lexically across both slash types.
    size_t pos = 0;
    while (pos <= rel_path_utf8.size()) {
        size_t next = rel_path_utf8.find_first_of("/\\", pos);
        const std::string_view seg = (next == std::string_view::npos)
            ? rel_path_utf8.substr(pos)
            : rel_path_utf8.substr(pos, next - pos);
        if (seg.empty() || seg == "." || seg == "..") {
            write_err(out_err, "path traversal or empty segment is forbidden");
            return false;
        }
        if (next == std::string_view::npos) break;
        pos = next + 1;
    }

    std::error_code ec;
    const std::filesystem::path root = std::filesystem::u8path(asset_root_utf8);
    const std::filesystem::path rel = std::filesystem::u8path(rel_path_utf8);
    if (rel.is_absolute() || rel.has_root_name() || rel.has_root_directory()) {
        write_err(out_err, "asset path must be relative");
        return false;
    }

    if (kind != AssetKind::Any) {
        const std::string ext = to_lower_ascii(rel.extension().u8string());
        if (kind == AssetKind::Font) {
            if (ext != ".ttf" && ext != ".otf" && ext != ".ttc") {
                write_err(out_err, "unsupported font extension");
                return false;
            }
        } else if (kind == AssetKind::Image) {
            if (!is_allowed_image_extension(ext)) {
                write_err(out_err, "unsupported image extension");
                return false;
            }
        }
    }

    // Reject symlinks/junctions/reparse points on root and every existing segment before canonicalization.
    if (is_reparse_point_path(root)) {
        write_err(out_err, "asset root cannot be a symlink or reparse point");
        return false;
    }
    {
        std::filesystem::path walk = root;
        for (const auto& part : rel) {
            walk /= part;
            if (is_reparse_point_path(walk)) {
                write_err(out_err, "symlinks and reparse points are forbidden in asset paths");
                return false;
            }
        }
    }

    const std::filesystem::path root_canon = std::filesystem::weakly_canonical(root, ec);
    if (ec || root_canon.empty()) {
        write_err(out_err, "cannot canonicalize asset root");
        return false;
    }
    const std::filesystem::path candidate = std::filesystem::weakly_canonical(root_canon / rel, ec);
    if (ec || candidate.empty()) {
        write_err(out_err, "cannot canonicalize candidate asset path");
        return false;
    }

    // Strict case-insensitive component prefix check on Windows.
    auto r_it = root_canon.begin();
    auto c_it = candidate.begin();
    for (; r_it != root_canon.end(); ++r_it, ++c_it) {
        if (c_it == candidate.end()) {
            write_err(out_err, "resolved path escaped asset root");
            return false;
        }
        const std::string rs = to_lower_ascii(r_it->u8string());
        const std::string cs = to_lower_ascii(c_it->u8string());
        if (rs != cs) {
            write_err(out_err, "resolved path escaped asset root");
            return false;
        }
    }
    if (c_it == candidate.end()) {
        write_err(out_err, "asset path cannot refer to root directory itself");
        return false;
    }

    if (is_reparse_point_path(candidate)) {
        write_err(out_err, "asset file cannot be a symlink or reparse point");
        return false;
    }
    if (std::filesystem::exists(candidate, ec) && !ec) {
        if (!std::filesystem::is_regular_file(candidate, ec) || ec) {
            write_err(out_err, "asset path must refer to a regular file");
            return false;
        }
        const auto sz = std::filesystem::file_size(candidate, ec);
        if (ec || sz > kMaxAssetFileBytes) {
            write_err(out_err, "asset file exceeds 8 MiB limit");
            return false;
        }
    }

    out_path = candidate;
    return true;
}

UiRect compute_anchor_rect(UiAnchor anchor,
                           float x, float y,
                           bool has_x_pct, float x_pct,
                           bool has_y_pct, float y_pct,
                           float w, float h,
                           float vw, float vh,
                           float scale) noexcept {
    const float s = (std::isfinite(scale) && scale > 0.1f) ? scale : 1.0f;
    const float safe_vw = (std::isfinite(vw) && vw > 0.0f) ? vw : 1920.0f;
    const float safe_vh = (std::isfinite(vh) && vh > 0.0f) ? vh : 1080.0f;
    const float sw = (w > 0.0f && std::isfinite(w)) ? (w * s) : (320.0f * s);
    const float sh = (h > 0.0f && std::isfinite(h)) ? (h * s) : 0.0f;

    float base_x = 0.0f;
    float base_y = 0.0f;
    switch (anchor) {
    case UiAnchor::TopLeft:
        base_x = 0.0f; base_y = 0.0f; break;
    case UiAnchor::TopCenter:
        base_x = (safe_vw - sw) * 0.5f; base_y = 0.0f; break;
    case UiAnchor::TopRight:
        base_x = safe_vw - sw; base_y = 0.0f; break;
    case UiAnchor::CenterLeft:
        base_x = 0.0f; base_y = (safe_vh - sh) * 0.5f; break;
    case UiAnchor::Center:
        base_x = (safe_vw - sw) * 0.5f; base_y = (safe_vh - sh) * 0.5f; break;
    case UiAnchor::CenterRight:
        base_x = safe_vw - sw; base_y = (safe_vh - sh) * 0.5f; break;
    case UiAnchor::BottomLeft:
        base_x = 0.0f; base_y = safe_vh - sh; break;
    case UiAnchor::BottomCenter:
        base_x = (safe_vw - sw) * 0.5f; base_y = safe_vh - sh; break;
    case UiAnchor::BottomRight:
        base_x = safe_vw - sw; base_y = safe_vh - sh; break;
    }

    const float ox = (has_x_pct ? (safe_vw * x_pct) : 0.0f) + x * s;
    const float oy = (has_y_pct ? (safe_vh * y_pct) : 0.0f) + y * s;
    const float final_x = std::clamp(base_x + ox, -sw * 0.5f, (std::max)(0.0f, safe_vw - 32.0f));
    const float final_y = std::clamp(base_y + oy, 0.0f, (std::max)(0.0f, safe_vh - 32.0f));
    return {final_x, final_y, sw, sh};
}

std::vector<NineSliceQuad> compute_nine_slice_quads(float x0, float y0, float x1, float y1,
                                                    float tex_w, float tex_h,
                                                    float l, float t, float r, float b) {
    std::vector<NineSliceQuad> quads;
    const float w = x1 - x0;
    const float h = y1 - y0;
    if (w <= 0.0f || h <= 0.0f || tex_w <= 0.0f || tex_h <= 0.0f) return quads;

    const float ul = std::clamp(l / tex_w, 0.0f, 0.5f);
    const float ur = std::clamp(r / tex_w, 0.0f, 0.5f);
    const float vt = std::clamp(t / tex_h, 0.0f, 0.5f);
    const float vb = std::clamp(b / tex_h, 0.0f, 0.5f);

    float dl = (std::max)(0.0f, l);
    float dr = (std::max)(0.0f, r);
    if (dl + dr > w && (dl + dr) > 0.0f) {
        const float k = w / (dl + dr);
        dl *= k;
        dr *= k;
    }
    float dt = (std::max)(0.0f, t);
    float db = (std::max)(0.0f, b);
    if (dt + db > h && (dt + db) > 0.0f) {
        const float k = h / (dt + db);
        dt *= k;
        db *= k;
    }

    const float xs[4] = {x0, x0 + dl, x1 - dr, x1};
    const float ys[4] = {y0, y0 + dt, y1 - db, y1};
    const float us[4] = {0.0f, ul, 1.0f - ur, 1.0f};
    const float vs[4] = {0.0f, vt, 1.0f - vb, 1.0f};

    quads.reserve(9);
    for (int row = 0; row < 3; ++row) {
        if (ys[row + 1] <= ys[row]) continue;
        for (int col = 0; col < 3; ++col) {
            if (xs[col + 1] <= xs[col]) continue;
            quads.push_back({xs[col], ys[row], xs[col + 1], ys[row + 1],
                             us[col], vs[row], us[col + 1], vs[row + 1]});
        }
    }
    return quads;
}

int hit_test_radial_sector(float mouse_x, float mouse_y,
                           float cx, float cy,
                           float inner_r, float outer_r,
                           size_t item_count,
                           float start_angle_deg) noexcept {
    if (item_count == 0 || outer_r <= inner_r || outer_r <= 0.0f) return -1;
    const float dx = mouse_x - cx;
    const float dy = mouse_y - cy;
    const float dist = std::sqrt(dx * dx + dy * dy);
    if (dist < inner_r || dist > outer_r) return -1;
    float angle = std::atan2(dy, dx) * (180.0f / kPi) - start_angle_deg;
    while (angle < 0.0f) angle += 360.0f;
    while (angle >= 360.0f) angle -= 360.0f;
    const float slice = 360.0f / static_cast<float>(item_count);
    const int idx = static_cast<int>(std::floor(angle / slice));
    return std::clamp(idx, 0, static_cast<int>(item_count) - 1);
}

// CustomUiStore implementation
CustomUiStore::CustomUiStore() {
    api_.struct_size = sizeof(bsx_custom_ui_service_v1);
    api_.api_version = BSX_CUSTOM_UI_API_VERSION;
    api_.context = this;
    api_.mount_json = [](void* ctx, const char* owner, const char* doc_id,
                         const char* json_utf8, const char* asset_root_utf8,
                         bsx_custom_ui_event_fn cb, void* user,
                         char* err_buf, size_t err_cap) -> int {
        auto* s = store_from(ctx);
        if (!s) {
            copy_cstr_bounded("invalid CustomUI context", err_buf, err_cap);
            return 0;
        }
        std::string err;
        const bool ok = s->mount_json(owner, doc_id, json_utf8, asset_root_utf8, cb, user, &err, BSX_OVERLAY_CALLER());
        if (!ok) copy_cstr_bounded(err, err_buf, err_cap);
        else if (err_buf && err_cap > 0) err_buf[0] = '\0';
        return ok ? 1 : 0;
    };
    api_.unmount = [](void* ctx, const char* owner, const char* doc_id) -> int {
        auto* s = store_from(ctx);
        return (s && s->unmount(owner, doc_id)) ? 1 : 0;
    };
    api_.unmount_owner = [](void* ctx, const char* owner) -> int {
        auto* s = store_from(ctx);
        return s ? s->unmount_owner(owner) : 0;
    };
    api_.set_state_json = [](void* ctx, const char* owner, const char* doc_id,
                             const char* state_json_utf8) -> int {
        auto* s = store_from(ctx);
        return (s && s->set_state_json(owner, doc_id, state_json_utf8)) ? 1 : 0;
    };
    api_.set_surface_visible = [](void* ctx, const char* owner, const char* doc_id,
                                  const char* surface_id, uint8_t visible) -> int {
        auto* s = store_from(ctx);
        return (s && s->set_surface_visible(owner, doc_id, surface_id, visible != 0)) ? 1 : 0;
    };
    api_.get_surface_visible = [](void* ctx, const char* owner, const char* doc_id,
                                  const char* surface_id) -> int {
        auto* s = store_from(ctx);
        return s ? s->get_surface_visible(owner, doc_id, surface_id) : -1;
    };
    api_.poll_events_json = [](void* ctx, const char* owner, char* out_json, size_t cap) -> size_t {
        auto* s = store_from(ctx);
        return s ? s->poll_events_json(owner, out_json, cap) : 0u;
    };
    api_.snapshot_docs_json = [](void* ctx, char* out_json, size_t cap) -> size_t {
        auto* s = store_from(ctx);
        return s ? s->snapshot_docs_json(out_json, cap) : 0u;
    };
}

void CustomUiStore::set_callback_host(const CallbackHost& host) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    host_ = host;
}

CustomUiStore::MountedDoc* CustomUiStore::find_doc_locked(std::string_view owner, std::string_view doc_id) {
    for (auto& d : docs_) {
        if (d.doc && d.doc->owner == owner && d.doc->doc_id == doc_id) return &d;
    }
    return nullptr;
}

const CustomUiStore::MountedDoc* CustomUiStore::find_doc_locked(std::string_view owner, std::string_view doc_id) const {
    for (const auto& d : docs_) {
        if (d.doc && d.doc->owner == owner && d.doc->doc_id == doc_id) return &d;
    }
    return nullptr;
}

void CustomUiStore::recompute_flags_locked() noexcept {
    bool any_vis = false;
    bool any_inter = false;
    for (const auto& md : docs_) {
        if (!md.doc) continue;
        for (const auto& surf : md.doc->surfaces) {
            const auto vit = md.surface_visible.find(surf.id);
            const bool explicit_vis = vit != md.surface_visible.end() ? vit->second : surf.default_visible;
            if (!explicit_vis) continue;
            if (!eval_ui_condition(surf.visible_when, md.state, true)) continue;
            any_vis = true;
            if (surf.interactive) any_inter = true;
        }
    }
    has_visible_.store(any_vis, std::memory_order_relaxed);
    has_interactive_.store(any_inter, std::memory_order_relaxed);
}

void CustomUiStore::push_event_locked(const CustomUiEvent& ev, bool has_cb) {
    if (poll_queue_.size() >= BSX_CUSTOM_UI_MAX_EVENTS) {
        poll_queue_.pop_front();
    }
    poll_queue_.push_back(ev);
    if (has_cb) {
        if (callback_queue_.size() >= BSX_CUSTOM_UI_MAX_EVENTS) {
            callback_queue_.pop_front();
        }
        callback_queue_.push_back(ev);
    }
}

std::vector<void*> CustomUiStore::pending_plugins_locked() const {
    std::vector<void*> plugins;
    for (const auto& ev : callback_queue_) {
        const auto* md = find_doc_locked(ev.owner, ev.doc_id);
        if (md && md->callback && std::find(plugins.begin(), plugins.end(), md->plugin) == plugins.end())
            plugins.push_back(md->plugin);
    }
    return plugins;
}

void CustomUiStore::request_dispatch() {
    std::vector<void*> plugins;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        plugins = pending_plugins_locked();
    }
    requests_.ask(host_, plugins);
}

bool CustomUiStore::mount_json(const char* owner, const char* doc_id,
                               const char* json_utf8, const char* asset_root_utf8,
                               bsx_custom_ui_event_fn cb, void* user,
                               std::string* err_out, const void* caller) {
    if (!owner || !owner[0] || !doc_id || !doc_id[0] || !json_utf8 || !json_utf8[0]) {
        write_err(err_out, "owner, doc_id, and json_utf8 are required");
        return false;
    }
    auto parsed = std::make_shared<CustomUiDoc>();
    std::string parse_err;
    if (!parse_custom_ui_doc(json_utf8, owner, doc_id,
                             asset_root_utf8 ? asset_root_utf8 : "",
                             *parsed, parse_err)) {
        write_err(err_out, parse_err);
        return false;
    }
    void* plugin = host_.owner_of ? host_.owner_of(host_.user, cb ? code_address(cb) : caller) : nullptr;

    std::lock_guard<std::mutex> lock(mutex_);
    MountedDoc* existing = find_doc_locked(owner, doc_id);
    if (!existing && docs_.size() >= BSX_CUSTOM_UI_MAX_DOCS) {
        write_err(err_out, "maximum mounted CustomUI document limit reached");
        return false;
    }
    const bool had_fonts = existing && existing->doc && !existing->doc->fonts.empty();
    const bool has_fonts = !parsed->fonts.empty();

    MountedDoc next;
    next.doc = parsed;
    next.state = parsed->initial_state.is_object() ? parsed->initial_state : JsonValue::make_object();
    next.callback = cb;
    next.user = user;
    next.plugin = plugin;
    for (const auto& s : parsed->surfaces) {
        next.surface_visible[s.id] = s.default_visible;
        if (existing) {
            const auto dit = existing->surface_drag_offsets.find(s.id);
            if (dit != existing->surface_drag_offsets.end()) {
                next.surface_drag_offsets[s.id] = dit->second;
            }
        }
    }
    if (existing) {
        *existing = std::move(next);
    } else {
        docs_.push_back(std::move(next));
    }
    if (had_fonts || has_fonts) {
        font_generation_.fetch_add(1, std::memory_order_release);
    }
    hotkeys_dirty_.store(true, std::memory_order_release);
    recompute_flags_locked();
    return true;
}

bool CustomUiStore::unmount(const char* owner, const char* doc_id) {
    if (!owner || !owner[0] || !doc_id || !doc_id[0]) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = docs_.begin(); it != docs_.end(); ++it) {
        if (it->doc && it->doc->owner == owner && it->doc->doc_id == doc_id) {
            const bool had_fonts = !it->doc->fonts.empty();
            docs_.erase(it);
            if (had_fonts) font_generation_.fetch_add(1, std::memory_order_release);
            hotkeys_dirty_.store(true, std::memory_order_release);
            recompute_flags_locked();
            return true;
        }
    }
    return false;
}

template <class Match> int CustomUiStore::unmount_if(Match match) {
    std::lock_guard<std::mutex> lock(mutex_);
    int removed = 0;
    bool had_fonts = false;
    for (auto it = docs_.begin(); it != docs_.end();) {
        if (it->doc && match(*it)) {
            if (!it->doc->fonts.empty()) had_fonts = true;
            it = docs_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    if (removed > 0) {
        if (had_fonts) font_generation_.fetch_add(1, std::memory_order_release);
        hotkeys_dirty_.store(true, std::memory_order_release);
        recompute_flags_locked();
    }
    return removed;
}

int CustomUiStore::unmount_owner(const char* owner) {
    if (!owner || !owner[0]) return 0;
    return unmount_if([owner](const MountedDoc& md) { return md.doc->owner == owner; });
}

int CustomUiStore::unmount_plugin(void* plugin) {
    if (!plugin) return 0;
    const int removed = unmount_if([plugin](const MountedDoc& md) { return md.plugin == plugin; });
    requests_.done(plugin);
    return removed;
}

bool CustomUiStore::set_state_json(const char* owner, const char* doc_id, const char* state_json_utf8) {
    if (!owner || !owner[0] || !doc_id || !doc_id[0] || !state_json_utf8) return false;
    JsonValue patch;
    std::string err;
    if (!parse_json(state_json_utf8, patch, err) || !patch.is_object()) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    auto* md = find_doc_locked(owner, doc_id);
    if (!md) return false;
    if (!md->state.is_object()) md->state = JsonValue::make_object();
    for (auto& [k, v] : patch.obj_val) {
        md->state.set(k, std::move(v));
    }
    recompute_flags_locked();
    return true;
}

bool CustomUiStore::set_surface_visible(const char* owner, const char* doc_id, const char* surface_id, bool visible) {
    if (!owner || !owner[0] || !doc_id || !doc_id[0] || !surface_id || !surface_id[0]) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    auto* md = find_doc_locked(owner, doc_id);
    if (!md || !md->doc) return false;
    auto it = md->surface_visible.find(surface_id);
    if (it == md->surface_visible.end()) return false;
    it->second = visible;
    recompute_flags_locked();
    return true;
}

int CustomUiStore::get_surface_visible(const char* owner, const char* doc_id, const char* surface_id) const {
    if (!owner || !owner[0] || !doc_id || !doc_id[0] || !surface_id || !surface_id[0]) return -1;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* md = find_doc_locked(owner, doc_id);
    if (!md || !md->doc) return -1;
    auto it = md->surface_visible.find(surface_id);
    if (it == md->surface_visible.end()) return -1;
    if (!it->second) return 0;
    for (const auto& surf : md->doc->surfaces) {
        if (surf.id == surface_id) {
            return eval_ui_condition(surf.visible_when, md->state, true) ? 1 : 0;
        }
    }
    return 0;
}

bool CustomUiStore::toggle_surface_visible(const char* owner, const char* doc_id, const char* surface_id,
                                           bool* out_became_interactive) {
    if (out_became_interactive) *out_became_interactive = false;
    if (!owner || !owner[0] || !doc_id || !doc_id[0] || !surface_id || !surface_id[0]) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    auto* md = find_doc_locked(owner, doc_id);
    if (!md || !md->doc) return false;
    auto it = md->surface_visible.find(surface_id);
    if (it == md->surface_visible.end()) return false;
    it->second = !it->second;
    if (it->second && out_became_interactive) {
        for (const auto& s : md->doc->surfaces) {
            if (s.id == surface_id && s.interactive) {
                *out_became_interactive = true;
                break;
            }
        }
    }
    recompute_flags_locked();
    return true;
}

size_t CustomUiStore::poll_events_json(const char* owner, char* out_json, size_t cap) {
    const std::string_view filter = owner ? std::string_view(owner) : std::string_view();
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<size_t> matched;
    matched.reserve(poll_queue_.size());
    for (size_t i = 0; i < poll_queue_.size(); ++i) {
        if (filter.empty() || poll_queue_[i].owner == filter) matched.push_back(i);
    }
    if (matched.empty()) {
        if (out_json && cap > 0) out_json[0] = '\0';
        return 0u;
    }
    std::string buf = "[";
    for (size_t k = 0; k < matched.size(); ++k) {
        if (k > 0) buf.push_back(',');
        const auto& ev = poll_queue_[matched[k]];
        buf += "{\"owner\":\"";
        buf += escape_json_string(ev.owner);
        buf += "\",\"doc\":\"";
        buf += escape_json_string(ev.doc_id);
        buf += "\",\"surface\":\"";
        buf += escape_json_string(ev.surface_id);
        buf += "\",\"node\":\"";
        buf += escape_json_string(ev.node_id);
        buf += "\",\"kind\":\"";
        buf += escape_json_string(ev.event_kind);
        buf += "\",\"payload\":";
        buf += ev.payload_json.empty() ? "null" : ev.payload_json;
        buf.push_back('}');
    }
    buf.push_back(']');
    const size_t required = buf.size() + 1;
    if (!out_json || cap < required) {
        return required;
    }
    std::memcpy(out_json, buf.data(), buf.size());
    out_json[buf.size()] = '\0';

    // Drain matched events in reverse index order or rebuild deque.
    if (filter.empty()) {
        poll_queue_.clear();
    } else {
        std::deque<CustomUiEvent> remaining;
        for (auto& ev : poll_queue_) {
            if (ev.owner != filter) remaining.push_back(std::move(ev));
        }
        poll_queue_.swap(remaining);
    }
    return required;
}

size_t CustomUiStore::snapshot_docs_json(char* out_json, size_t cap) const {
    std::string buf;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        buf = "[";
        bool first = true;
        for (const auto& md : docs_) {
            if (!md.doc) continue;
            if (!first) buf.push_back(',');
            first = false;
            buf += "{\"owner\":\"";
            buf += escape_json_string(md.doc->owner);
            buf += "\",\"doc_id\":\"";
            buf += escape_json_string(md.doc->doc_id);
            buf += "\",\"id\":\"";
            buf += escape_json_string(md.doc->id);
            buf += "\",\"title\":\"";
            buf += escape_json_string(md.doc->title);
            buf += "\",\"surfaces\":[";
            for (size_t si = 0; si < md.doc->surfaces.size(); ++si) {
                const auto& surf = md.doc->surfaces[si];
                if (si > 0) buf.push_back(',');
                const auto vit = md.surface_visible.find(surf.id);
                const bool vis = (vit != md.surface_visible.end() ? vit->second : surf.default_visible) &&
                                 eval_ui_condition(surf.visible_when, md.state, true);
                buf += "{\"id\":\"";
                buf += escape_json_string(surf.id);
                buf += "\",\"title\":\"";
                buf += escape_json_string(surf.title);
                buf += "\",\"kind\":\"";
                buf += surface_kind_name(surf.kind);
                buf += "\",\"visible\":";
                buf += vis ? "true" : "false";
                buf += ",\"interactive\":";
                buf += surf.interactive ? "true" : "false";
                buf += ",\"hotkey\":\"";
                buf += escape_json_string(surf.hotkey);
                buf += "\"}";
            }
            buf += "]}";
        }
        buf += "]";
    }
    const size_t required = buf.size() + 1;
    copy_cstr_bounded(buf, out_json, cap);
    return required;
}

void CustomUiStore::apply_bound_value(const std::string& owner, const std::string& doc_id,
                                      const std::string& surface_id, const std::string& node_id,
                                      const std::string& bind_path, const JsonValue& value,
                                      const std::string& event_kind) {
    std::vector<void*> plugins;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* md = find_doc_locked(owner, doc_id);
        if (!md) return;
        if (!bind_path.empty()) {
            set_state_path(md->state, bind_path, value);
        }
        JsonValue payload = JsonValue::make_object();
        if (!bind_path.empty()) payload.set("bind", JsonValue::make_string(bind_path));
        payload.set("value", value);
        CustomUiEvent ev{owner, doc_id, surface_id, node_id, event_kind, serialize_json(payload)};
        push_event_locked(ev, md->callback != nullptr);
        recompute_flags_locked();
        plugins = pending_plugins_locked();
    }
    requests_.ask(host_, plugins);
}

void CustomUiStore::apply_xy_value(const std::string& owner, const std::string& doc_id,
                                   const std::string& surface_id, const std::string& node_id,
                                   const std::string& bind_x, const std::string& bind_y,
                                   float vx, float vy) {
    std::vector<void*> plugins;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* md = find_doc_locked(owner, doc_id);
        if (!md) return;
        if (!bind_x.empty()) set_state_path(md->state, bind_x, JsonValue::make_number(vx));
        if (!bind_y.empty()) set_state_path(md->state, bind_y, JsonValue::make_number(vy));
        JsonValue payload = JsonValue::make_object();
        if (!bind_x.empty()) payload.set("bind_x", JsonValue::make_string(bind_x));
        if (!bind_y.empty()) payload.set("bind_y", JsonValue::make_string(bind_y));
        payload.set("x", JsonValue::make_number(vx));
        payload.set("y", JsonValue::make_number(vy));
        CustomUiEvent ev{owner, doc_id, surface_id, node_id, "change", serialize_json(payload)};
        push_event_locked(ev, md->callback != nullptr);
        recompute_flags_locked();
        plugins = pending_plugins_locked();
    }
    requests_.ask(host_, plugins);
}

void CustomUiStore::emit_event(const std::string& owner, const std::string& doc_id,
                               const std::string& surface_id, const std::string& node_id,
                               const std::string& event_kind, const std::string& payload_json) {
    std::vector<void*> plugins;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* md = find_doc_locked(owner, doc_id);
        const bool has_cb = md && md->callback != nullptr;
        CustomUiEvent ev{owner, doc_id, surface_id, node_id, event_kind,
                         payload_json.empty() ? "{}" : payload_json};
        push_event_locked(ev, has_cb);
        plugins = pending_plugins_locked();
    }
    requests_.ask(host_, plugins);
}

void CustomUiStore::set_surface_drag_offset(const std::string& owner, const std::string& doc_id,
                                            const std::string& surface_id, float dx, float dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
    std::lock_guard<std::mutex> lock(mutex_);
    auto* md = find_doc_locked(owner, doc_id);
    if (!md) return;
    md->surface_drag_offsets[surface_id] = {dx, dy};
}

void CustomUiStore::close_closable_interactive_surfaces() {
    std::vector<void*> plugins;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        bool changed = false;
        for (auto& md : docs_) {
            if (!md.doc) continue;
            for (const auto& s : md.doc->surfaces) {
                if (!s.interactive || !s.closable) continue;
                auto it = md.surface_visible.find(s.id);
                if (it != md.surface_visible.end() && it->second) {
                    it->second = false;
                    changed = true;
                    CustomUiEvent ev{md.doc->owner, md.doc->doc_id, s.id, "", "close", "{\"reason\":\"escape\"}"};
                    push_event_locked(ev, md.callback != nullptr);
                }
            }
        }
        if (changed) {
            recompute_flags_locked();
            plugins = pending_plugins_locked();
        }
    }
    requests_.ask(host_, plugins);
}

bool CustomUiStore::has_pending_callbacks() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return !callback_queue_.empty();
}

void CustomUiStore::dispatch_pending() {
    requests_.all_done(); // also of owners whose calls were removed meanwhile
    std::vector<void*> plugins;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        plugins = pending_plugins_locked();
    }
    for (void* plugin : plugins) dispatch_pending(plugin);
}

void CustomUiStore::dispatch_pending(void* plugin) {
    requests_.done(plugin);
    std::vector<CustomUiEvent> batch;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::deque<CustomUiEvent> rest;
        for (auto& ev : callback_queue_) {
            const auto* md = find_doc_locked(ev.owner, ev.doc_id);
            if (!md || !md->callback) continue; // unmounted since: nobody to tell
            if (md->plugin == plugin) batch.push_back(std::move(ev));
            else rest.push_back(std::move(ev));
        }
        callback_queue_.swap(rest);
    }
    struct Call {
        const CustomUiEvent& ev;
        bsx_custom_ui_event_fn cb = nullptr;
        void* user = nullptr;
        void run() {
            cb(user, ev.doc_id.c_str(), ev.surface_id.c_str(),
               ev.node_id.c_str(), ev.event_kind.c_str(), ev.payload_json.c_str());
        }
    };
    for (const auto& ev : batch) {
        Call call{ev};
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto* md = find_doc_locked(ev.owner, ev.doc_id);
            if (!md || !md->callback || md->plugin != plugin) continue;
            call.cb = md->callback;
            call.user = md->user;
        }
        if (plugin || !host_.guard) {
            // The loader is running this as the plugin's own deferred call. Let a fault or
            // exception reach it: it names that plugin and switches it off.
            call.run();
            continue;
        }
        if (host_.guard(host_.user, ev.owner.c_str(), [](void* c) { static_cast<Call*>(c)->run(); }, &call)) continue;
        // It broke once and nobody can switch the .asi off: keep its page, stop calling it.
        std::lock_guard<std::mutex> lock(mutex_);
        if (auto* md = find_doc_locked(ev.owner, ev.doc_id)) md->callback = nullptr;
    }
}

std::vector<CustomUiRenderDoc> CustomUiStore::snapshot_for_render() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<CustomUiRenderDoc> out;
    out.reserve(docs_.size());
    for (const auto& md : docs_) {
        if (!md.doc) continue;
        out.push_back({md.doc, md.state, md.surface_visible, md.surface_drag_offsets});
    }
    return out;
}

std::vector<CustomUiSurfaceSummary> CustomUiStore::list_surfaces(std::string_view owner_filter) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<CustomUiSurfaceSummary> out;
    for (const auto& md : docs_) {
        if (!md.doc) continue;
        if (!owner_filter.empty() && md.doc->owner != owner_filter) continue;
        for (const auto& s : md.doc->surfaces) {
            const auto vit = md.surface_visible.find(s.id);
            const bool vis = vit != md.surface_visible.end() ? vit->second : s.default_visible;
            out.push_back({md.doc->owner, md.doc->doc_id, md.doc->title,
                           s.id, s.title, s.kind, vis, s.interactive, s.hotkey});
        }
    }
    return out;
}

std::vector<CustomUiFontRequest> CustomUiStore::collect_custom_fonts() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<CustomUiFontRequest> out;
    for (const auto& md : docs_) {
        if (!md.doc || md.doc->asset_root.empty()) continue;
        for (const auto& f : md.doc->fonts) {
            std::filesystem::path resolved;
            if (!resolve_confined_asset_path(md.doc->asset_root, f.file, AssetKind::Font, resolved)) {
                continue;
            }
            const std::string key = md.doc->owner + "/" + md.doc->doc_id + ":" + f.id;
            bool dup = false;
            for (const auto& existing : out) {
                if (existing.key == key) { dup = true; break; }
            }
            if (!dup) {
                out.push_back({key, std::move(resolved), f.size});
                if (out.size() >= 16) return out;
            }
        }
    }
    return out;
}

bool CustomUiStore::owner_replaces_default_ui(std::string_view owner) const {
    if (owner.empty()) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& md : docs_) {
        if (md.doc && md.doc->owner == owner && md.doc->replace_default_ui) {
            return true;
        }
    }
    return false;
}

std::vector<CustomUiSurfaceHotkey> CustomUiStore::collect_surface_hotkeys() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<CustomUiSurfaceHotkey> out;
    for (const auto& md : docs_) {
        if (!md.doc) continue;
        for (const auto& s : md.doc->surfaces) {
            if (!s.hotkey.empty()) {
                out.push_back({md.doc->owner, md.doc->doc_id, s.id, s.hotkey});
            }
        }
    }
    return out;
}

} // namespace bsx::overlay
