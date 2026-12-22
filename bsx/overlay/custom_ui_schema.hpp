// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "callback_host.hpp"
#include <bsx/custom_ui.h>
#include "../src/json.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bsx::overlay {

// The JSON reader is shared with the loader (bsx/src/json.hpp).
using json::JsonValue;
using json::parse_json;
using json::escape_json_string;
using json::serialize_json;

static_assert(BSX_CUSTOM_UI_MAX_JSON_BYTES == 256u * 1024u, "json::parse_json default limit");

inline constexpr uint64_t kMaxAssetFileBytes = 8ull * 1024ull * 1024ull;

enum class UiImageFit : uint8_t {
    Contain = 0,
    Cover,
    Stretch,
    Tile
};

bool parse_ui_image_fit(std::string_view s, UiImageFit& out) noexcept;
const char* ui_image_fit_name(UiImageFit fit) noexcept;

struct UiColor {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
    bool set = false;

    static UiColor rgba(float r_, float g_, float b_, float a_ = 1.0f) noexcept {
        return {r_, g_, b_, a_, true};
    }
    uint32_t to_u32(float alpha_mul = 1.0f) const noexcept;
};

bool parse_ui_color(const JsonValue& v, UiColor& out);
bool parse_ui_color_string(std::string_view s, UiColor& out);
std::string ui_color_to_hex(const UiColor& c);
// Foreground for filled surfaces, including titles and selected controls.
UiColor ui_ink_on(const UiColor& bg) noexcept;
// Mix toward the foreground, in sync with Designer's ui_palette.ts swatches.
constexpr float kControlFill = .16f, kControlHover = .23f, kControlPressed = .29f, kControlTrack = .24f;

struct UiNineSlice {
    std::string image;
    float l = 0.0f;
    float t = 0.0f;
    float r = 0.0f;
    float b = 0.0f;
    UiColor tint = UiColor::rgba(1.0f, 1.0f, 1.0f, 1.0f);
    bool active = false;
};

bool parse_ui_nine_slice(const JsonValue& v, UiNineSlice& out, std::string& err);
JsonValue serialize_ui_nine_slice(const UiNineSlice& ns);

struct UiTheme {
    std::string preset = "crimson_dark";
    UiColor bg;
    UiColor bg_gradient_end;
    UiColor surface;
    UiColor accent;
    UiColor accent_secondary;
    UiColor text;
    UiColor text_muted;
    UiColor border;
    float border_width = 1.0f;
    float radius = 8.0f;
    float shadow_alpha = 0.45f;
    float shadow_size = 14.0f;
    float padding = 12.0f;
    float spacing = 8.0f;
    std::string font = "default";
    float font_size = 15.0f;
    UiNineSlice nine_slice;
};

struct UiStyleOverride {
    // Per-box finishing. Corners are TL, TR, BR, BL in logical pixels.
    std::string edge;
    std::optional<std::array<float, 4>> corners;
    std::optional<float> gradient_angle;
    std::string border_edges = "trbl";
    std::string stroke_style = "solid";
    bool top_rule = true;
    UiColor hover_bg, pressed_bg, selected_bg, selected_color;
    bool shaped() const noexcept {
        return !edge.empty() || corners || gradient_angle || border_edges != "trbl" || stroke_style != "solid";
    }
    UiColor bg;
    UiColor bg_gradient_end;
    UiColor surface;
    UiColor accent;
    UiColor accent_secondary;
    UiColor text;
    UiColor text_muted;
    UiColor border;
    std::optional<float> border_width;
    std::optional<float> radius;
    std::optional<float> shadow_alpha;
    std::optional<float> shadow_size;
    std::optional<float> padding;
    std::optional<float> spacing;
    std::optional<std::string> font;
    std::optional<float> font_size;
    std::optional<float> width;
    std::optional<float> height;
    std::optional<float> min_width;
    std::optional<float> min_height;
    std::optional<float> pos_x;
    std::optional<float> pos_y;
    std::optional<float> margin;
    std::optional<int> columns;
    std::optional<float> gap;
    std::optional<float> opacity;
    std::optional<std::string> bg_gradient_dir; // "vertical" | "horizontal"
    std::optional<std::string> text_align;      // "left" | "center" | "right"
    std::string text_overflow;                // wrap, clip, ellipsis, shrink
    std::string vertical_align;               // top, center, bottom
    std::optional<UiNineSlice> nine_slice;
};

UiTheme resolve_theme_preset(std::string_view preset);
UiTheme merge_ui_style(const UiTheme& base, const UiStyleOverride& ov);

struct UiFontDef {
    std::string id;
    std::string file;
    float size = 16.0f;
};

enum class UiSurfaceKind : uint8_t { Window = 0, Drawer, Hud, Radial, Card };

enum class UiAnchor : uint8_t {
    TopLeft = 0,
    TopCenter,
    TopRight,
    CenterLeft,
    Center,
    CenterRight,
    BottomLeft,
    BottomCenter,
    BottomRight
};

bool parse_ui_anchor(std::string_view s, UiAnchor& out) noexcept;
const char* ui_anchor_name(UiAnchor anchor) noexcept;

enum class UiEnterAnim : uint8_t { None = 0, Fade, SlideRight, SlideLeft, Scale };

struct UiAnimation {
    UiEnterAnim enter = UiEnterAnim::Fade;
    float duration_ms = 180.0f;
};

enum class UiNodeKind : uint8_t {
    // Layout
    Column = 0,
    Row,
    Grid,
    Stack,
    Card,
    Tabs,
    Tab,
    Section,
    Scroll,
    Spacer,
    Divider,
    // Controls
    Label,
    Heading,
    Badge,
    Button,
    Toggle,
    Checkbox,
    Slider,
    Segmented,
    Dropdown,
    Listbox,
    Color,
    Input,
    Hotkey,
    XyPad,
    // Rings / Radials / Visuals
    Ring,
    Bar,
    RadialMenu,
    Image,
    Shape,
    Chart,
    Icon
};

struct UiRadialItem {
    std::string id;
    std::string label;
    std::string sublabel;
    UiColor color;
    std::string action;
    std::string action_widget;
};

struct UiNode {
    std::string id;
    UiNodeKind kind = UiNodeKind::Label;
    std::string text;
    std::string label;
    std::string title;
    std::string sublabel;
    std::string placeholder;
    std::string format;
    std::string tooltip;
    std::string bind;
    std::vector<std::pair<std::string, JsonValue>> click_values;
    std::string bind_x;
    std::string bind_y;
    std::string action;
    std::string bind_widget;
    std::string bind_widget_x;
    std::string bind_widget_y;
    std::string action_widget;
    std::string visible_when;
    std::string disabled_when;
    std::string selected_when;
    std::string toggle_state, step_state;
    double increment = 1.0, floor = 0.0, ceiling = 100.0;
    bool wrap = false;
    std::string variant = "secondary";
    std::string image_path;
    UiImageFit image_fit = UiImageFit::Contain;
    UiNineSlice nine_slice;
    std::string shape_kind = "rect";
    bool filled = true;
    bool show_value = true;
    bool hide_label = false;
    bool glow = false;
    bool default_open = true;
    bool slider_vertical = false;
    bool dial = false;  // A ring stays read-only unless explicitly opted in.
    std::string icon;
    float icon_size = 16.f;
    float value_size = 0.f;
    std::string plot = "area";
    std::vector<float> samples, compare;
    std::vector<UiColor> colors;
    std::string data_bind, compare_bind;
    int grid_lines = 0;
    bool smooth = true, hatched = false, markers = true;
    float area_opacity = .38f;
    std::string thumb = "auto";
    std::string thumb_src;
    std::string switch_style = "auto";
    float switch_w = 36.f, switch_h = 20.f;
    int blades = 8;
    float track_size = 6.0f;
    float thumb_size = 0.0f;
    UiColor thumb_color;
    std::string track_style = "solid";
    std::string face = "plain";
    std::string pointer = "dot";
    int segments = 0;
    float segment_gap = 2.0f;
    bool round_caps = false;
    float response = 1.f;
    bool reverse = false;
    bool hidden = false;
    bool floating = false;  // A root layer positioned from the content origin.
    // Offsets keep the control's original slot in a flowing layout.
    float flex = 1.0f;
    float min_column_width = 0.f; // Flow containers, in logical px. Zero keeps a fixed layout.
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    bool show_search = true;
    int columns = 2;
    int ticks = 0;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    bool has_x = false;
    bool has_y = false;
    bool has_w = false;
    bool has_h = false;
    float min_val = 0.0f;
    float max_val = 1.0f;
    float step = 0.0f;
    float value = 0.0f;
    float min_x = 0.0f;
    float max_x = 1.0f;
    float min_y = 0.0f;
    float max_y = 1.0f;
    float start_angle = -90.0f;
    float end_angle = 270.0f;
    float thickness = 8.0f;
    float radius = 48.0f;
    float inner_radius = 44.0f;
    float outer_radius = 128.0f;
    float gap_deg = 3.0f;
    float x2 = 0.0f;
    float y2 = 0.0f;
    UiColor track_color;
    UiColor fill_color;
    UiColor fill_gradient_end;
    UiColor stroke_color;
    std::vector<std::string> options;
    std::vector<UiRadialItem> radial_items;
    std::vector<std::pair<float, float>> points;
    UiStyleOverride style;
    std::vector<UiNode> children;
};

struct UiSurface {
    std::string id;
    UiSurfaceKind kind = UiSurfaceKind::Window;
    std::string title;
    UiAnchor anchor = UiAnchor::TopLeft;
    float x = 0.0f;
    float y = 0.0f;
    std::optional<float> w_pct, h_pct;
    float w = 360.0f;
    float h = 0.0f;
    bool has_w = false;
    bool has_h = false;
    float x_pct = 0.0f;
    float y_pct = 0.0f;
    bool has_x_pct = false;
    bool has_y_pct = false;
    bool draggable = true;
    bool resizable = false;
    bool interactive = true;
    bool closable = true;
    bool show_title_bar = true;
    bool default_visible = true;
    std::string hotkey;
    std::string visible_when;
    UiAnimation animation;
    UiStyleOverride style;
    std::vector<UiNode> children;
};

struct CustomUiDoc {
    std::string owner;
    std::string doc_id;
    std::string id;
    std::string title;
    std::string asset_root;
    bool replace_default_ui = false;
    UiTheme theme;
    std::vector<UiFontDef> fonts;
    std::vector<UiSurface> surfaces;
    JsonValue initial_state = JsonValue::make_object();
};

// Live retained BSX.Lua.UI/6 widget snapshot & write payload for CustomUI bind_widget / action_widget.
struct BoundWidgetSnapshot {
    uint64_t panel_id = 0;
    uint64_t widget_id = 0;
    uint32_t kind = 0;
    std::string owner;
    std::string key;
    std::string label;
    bool bool_value = false;
    float float_value = 0.0f;
    float min_value = 0.0f;
    float max_value = 1.0f;
    int32_t int_value = 0;
    std::string text_value;
    float color[4]{1.0f, 1.0f, 1.0f, 1.0f};
    std::vector<std::string> items;
};

struct BoundWidgetWrite {
    enum class Field : uint8_t {
        Action = 0,
        Bool,
        Float,
        Int,
        Text,
        Color
    };
    Field field = Field::Action;
    bool bool_value = false;
    float float_value = 0.0f;
    int32_t int_value = 0;
    std::string text_value;
    float color[4]{1.0f, 1.0f, 1.0f, 1.0f};
};

bool parse_custom_ui_doc(std::string_view json_utf8,
                         std::string_view owner,
                         std::string_view doc_id,
                         std::string_view asset_root,
                         CustomUiDoc& out,
                         std::string& err);

// Safe condition evaluator for visible_when / disabled_when expressions.
// Supports state.<path>, !, comparisons (== != < <= > >=), &&, ||, (), bool/number/string/null literals.
bool eval_ui_condition(std::string_view expr, const JsonValue& state, bool empty_default, bool* out_valid = nullptr);

// Resolve nested dotted state path (e.g. "state.player.hp" or "player.hp") inside state object.
const JsonValue* resolve_state_path(const JsonValue& state, std::string_view path) noexcept;
void set_state_path(JsonValue& state, std::string_view path, JsonValue value);

// Safe asset path confinement strictly inside asset_root_utf8.
enum class AssetKind : uint8_t { Any = 0, Font, Image };
bool is_reparse_point_path(const std::filesystem::path& p) noexcept;
bool is_allowed_image_extension(std::string_view ext_lower) noexcept;
bool resolve_confined_asset_path(std::string_view asset_root_utf8,
                                 std::string_view rel_path_utf8,
                                 AssetKind kind,
                                 std::filesystem::path& out_path,
                                 std::string* out_err = nullptr);

// Pure layout & geometry math helpers (shared between renderer and offline tests).
struct UiRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

UiRect compute_anchor_rect(UiAnchor anchor,
                           float x, float y,
                           bool has_x_pct, float x_pct,
                           bool has_y_pct, float y_pct,
                           float w, float h,
                           float vw, float vh,
                           float scale) noexcept;

struct NineSliceQuad {
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
};

std::vector<NineSliceQuad> compute_nine_slice_quads(float x0, float y0, float x1, float y1,
                                                    float tex_w, float tex_h,
                                                    float l, float t, float r, float b);

int hit_test_radial_sector(float mouse_x, float mouse_y,
                           float cx, float cy,
                           float inner_r, float outer_r,
                           size_t item_count,
                           float start_angle_deg = -90.0f) noexcept;

// Thread-safe mounted document, state, and event store implementing BSX.CustomUI/1.
struct CustomUiEvent {
    std::string owner;
    std::string doc_id;
    std::string surface_id;
    std::string node_id;
    std::string event_kind;
    std::string payload_json;
};

struct CustomUiRenderDoc {
    std::shared_ptr<const CustomUiDoc> doc;
    JsonValue state;
    std::map<std::string, bool> surface_visible;
    std::map<std::string, std::pair<float, float>> surface_drag_offsets;
};

struct CustomUiSurfaceSummary {
    std::string owner;
    std::string doc_id;
    std::string doc_title;
    std::string surface_id;
    std::string surface_title;
    UiSurfaceKind kind = UiSurfaceKind::Window;
    bool visible = false;
    bool interactive = true;
    std::string hotkey;
};

struct CustomUiFontRequest {
    std::string key;
    std::filesystem::path path;
    float size_px = 16.0f;
};

struct CustomUiSurfaceHotkey {
    std::string owner;
    std::string doc_id;
    std::string surface_id;
    std::string chord;
};

class CustomUiStore {
public:
    CustomUiStore();
    bsx_custom_ui_service_v1* service() noexcept { return &api_; }
    void set_callback_host(const CallbackHost& host) noexcept;

    bool mount_json(const char* owner, const char* doc_id,
                    const char* json_utf8, const char* asset_root_utf8,
                    bsx_custom_ui_event_fn cb, void* user,
                    std::string* err_out = nullptr, const void* caller = nullptr);
    bool unmount(const char* owner, const char* doc_id);
    int unmount_owner(const char* owner);
    bool set_state_json(const char* owner, const char* doc_id, const char* state_json_utf8);
    bool set_surface_visible(const char* owner, const char* doc_id, const char* surface_id, bool visible);
    int get_surface_visible(const char* owner, const char* doc_id, const char* surface_id) const;
    bool toggle_surface_visible(const char* owner, const char* doc_id, const char* surface_id, bool* out_became_interactive = nullptr);
    size_t poll_events_json(const char* owner, char* out_json, size_t cap);
    size_t snapshot_docs_json(char* out_json, size_t cap) const;

    // Renderer interaction mutations (thread-safe).
    void apply_bound_value(const std::string& owner, const std::string& doc_id,
                           const std::string& surface_id, const std::string& node_id,
                           const std::string& bind_path, const JsonValue& value,
                           const std::string& event_kind = "change");
    void apply_xy_value(const std::string& owner, const std::string& doc_id,
                        const std::string& surface_id, const std::string& node_id,
                        const std::string& bind_x, const std::string& bind_y,
                        float vx, float vy);
    void emit_event(const std::string& owner, const std::string& doc_id,
                    const std::string& surface_id, const std::string& node_id,
                    const std::string& event_kind, const std::string& payload_json);
    void set_surface_drag_offset(const std::string& owner, const std::string& doc_id,
                                 const std::string& surface_id, float dx, float dy);
    void close_closable_interactive_surfaces();

    // Frame dispatch for registered C callbacks.
    void dispatch_pending(void* plugin); // one plugin's calls; null: the calls no plugin owns
    void dispatch_pending();             // all of them
    void request_dispatch();             // FRAME: ask again where an earlier request was refused
    int unmount_plugin(void* plugin);    // it was switched off: its documents go
    bool has_pending_callbacks() const noexcept;

    // Fast lock-free queries for DetachedRenderer / DX12 Renderer / App::is_interactive().
    bool has_visible_surface() const noexcept { return has_visible_.load(std::memory_order_relaxed); }
    bool has_interactive_surface() const noexcept { return has_interactive_.load(std::memory_order_relaxed); }
    uint64_t font_generation() const noexcept { return font_generation_.load(std::memory_order_acquire); }
    bool consume_hotkeys_dirty() noexcept { return hotkeys_dirty_.exchange(false, std::memory_order_acq_rel); }
    bool owner_replaces_default_ui(std::string_view owner) const;

    std::vector<CustomUiRenderDoc> snapshot_for_render() const;
    std::vector<CustomUiSurfaceSummary> list_surfaces(std::string_view owner_filter = "") const;
    std::vector<CustomUiFontRequest> collect_custom_fonts() const;
    std::vector<CustomUiSurfaceHotkey> collect_surface_hotkeys() const;

private:
    struct MountedDoc {
        std::shared_ptr<const CustomUiDoc> doc;
        JsonValue state = JsonValue::make_object();
        std::map<std::string, bool> surface_visible;
        std::map<std::string, std::pair<float, float>> surface_drag_offsets;
        bsx_custom_ui_event_fn callback = nullptr;
        void* user = nullptr;
        void* plugin = nullptr; // owns the document and its callback
    };

    MountedDoc* find_doc_locked(std::string_view owner, std::string_view doc_id);
    const MountedDoc* find_doc_locked(std::string_view owner, std::string_view doc_id) const;
    void recompute_flags_locked() noexcept;
    void push_event_locked(const CustomUiEvent& ev, bool has_cb);
    std::vector<void*> pending_plugins_locked() const;
    template <class Match> int unmount_if(Match match);

    mutable std::mutex mutex_;
    std::vector<MountedDoc> docs_;
    std::deque<CustomUiEvent> poll_queue_;
    std::deque<CustomUiEvent> callback_queue_;
    CallbackHost host_;
    DispatchRequests requests_;
    std::atomic<bool> has_visible_{false};
    std::atomic<bool> has_interactive_{false};
    std::atomic<uint64_t> font_generation_{0};
    std::atomic<bool> hotkeys_dirty_{false};
    bsx_custom_ui_service_v1 api_{};
};

} // namespace bsx::overlay
