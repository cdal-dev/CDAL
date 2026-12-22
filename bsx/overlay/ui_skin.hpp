// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "custom_ui_schema.hpp"
#include <bsx/lua_service.h>
#include <bsx/ui_skin.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bsx::overlay {

enum class OverlayStyleVar : int {
    WindowRounding = 0,
    ChildRounding = 1,
    FrameRounding = 2,
    PopupRounding = 3,
    GrabRounding = 4,
    TabRounding = 5,
    ScrollbarRounding = 6,
    WindowBorderSize = 7,
    ChildBorderSize = 8,
    FrameBorderSize = 9,
    WindowPadding = 10,
    FramePadding = 11,
    ItemSpacing = 12
};

// Internal overlay-only color targets extending BSX_LUA_UI_COLOR_* (0..18).
inline constexpr int kOverlayColorTitleBg = 19;
inline constexpr int kOverlayColorFrameBgHovered = 20;
inline constexpr int kOverlayColorFrameBgActive = 21;
inline constexpr int kOverlayColorPopupBg = 22;
inline constexpr int kOverlayColorSeparator = 23;
inline constexpr int kOverlayColorPlotHistogram = 24;

inline constexpr size_t kMaxSkinDecorations = 32u;

enum class UiSkinWindowMode : uint8_t {
    Inherit = 0,
    Hub = 1,
    Solo = 2
};

enum class UiSkinDecoKind : uint8_t {
    Image = 0,
    NineSlice,
    Rect,
    Line,
    Circle,
    Arc,
    Crosshair,
    Text
};

enum class UiSkinDecoLayer : uint8_t {
    MenuBg = 0,
    MenuFg,
    Hud
};

struct UiSkinDecoration {
    std::string id;
    UiSkinDecoKind kind = UiSkinDecoKind::Rect;
    UiSkinDecoLayer layer = UiSkinDecoLayer::MenuBg;
    UiAnchor anchor = UiAnchor::TopLeft;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    std::string image;
    UiImageFit fit = UiImageFit::Contain;
    UiNineSlice nine_slice;
    UiColor color;
    UiColor border_color;
    float border_width = 1.0f;
    float radius = 0.0f;
    float opacity = 1.0f;
    std::string text;
    float font_size = 14.0f;
    bool visible_in_gameplay = true;
    bool visible_in_menu = true;
    float start_angle = -90.0f;
    float end_angle = 180.0f;
};

struct UiSkinWindow {
    // Optional masthead in the player's mod library. Empty fields inherit the mod's identity.
    std::string heading, subtitle, emblem, hub_title, wordmark;
    std::optional<bool> show_hub_title, show_brand, show_banner, place_hub;
    // Geometry is in pixels at the authoring scale. A zero value fixes it to
    // physical pixels, which preserves older independent windows.
    std::optional<float> placement_scale;
    std::optional<float> section_min_width; // Original panels, logical pixels. Zero keeps one column.
    float placement_factor(float scale, bool in_hub = false) const {
        const float basis = placement_scale.value_or(in_hub ? 1.0f : 0.0f);
        return basis > 0.0f ? scale / basis : 1.0f;
    }
    UiSkinWindowMode mode = UiSkinWindowMode::Inherit;
    std::optional<float> x;
    std::optional<float> y;
    std::optional<float> w;
    std::optional<float> h;
    std::optional<float> alpha;
    std::optional<bool> no_title_bar;
    std::optional<bool> resizable;
    std::string bg_image;
    UiImageFit bg_fit = UiImageFit::Cover;
    std::optional<float> bg_opacity;
    UiColor bg_tint;
    UiNineSlice nine_slice;
    std::string header_image;
    std::optional<float> header_height;
    bool replace_default_ui = false;
};

struct UiSkinStyle {
    UiColor window_bg;
    UiColor child_bg;
    UiColor frame_bg;
    UiColor header;
    UiColor border;
    UiColor text;
    UiColor text_muted;
    UiColor accent;
    UiColor title_bg;
    UiColor check_mark;
    UiColor slider_grab;
    UiColor tab;

    std::optional<float> radius;
    std::optional<float> border_width;
    std::optional<float> padding_x;
    std::optional<float> padding_y;
    std::optional<float> spacing_x;
    std::optional<float> spacing_y;
    std::optional<float> row_divider_opacity;
    std::optional<float> frame_padding_x;
    std::optional<float> frame_padding_y;
    std::optional<float> font_scale;
};

struct UiWidgetSkin {
    bool hidden = false;
    std::optional<std::string> label;
    UiColor accent;
    std::optional<float> width;
    std::optional<float> height;
    std::optional<float> offset_x, offset_y;
};

// One embedded surface, with isolated state. It is never registered with the Lua service.
struct PlayerPage {
    CustomUiStore store;
    std::string title;
    std::string json;
    bool load(const std::string& owner, std::string source, std::string& err);
};

struct UiSkin {
    std::string owner;
    bool enabled = true;
    bool use_default_page = true;
    std::shared_ptr<PlayerPage> player_page;
    UiSkinWindow window;
    UiSkinStyle style;
    std::map<std::string, UiWidgetSkin> widgets;
    std::vector<UiSkinDecoration> decorations;
    std::string raw_json;
    uint64_t revision = 0;
};

// Strict single-segment owner validation: [A-Za-z0-9_.-], 1..63 chars, no "..", no separators.
bool is_valid_skin_owner(std::string_view owner) noexcept;

// Strict skin asset path confinement under <skins_dir>/assets/<owner>/.
// Canonical rel_path is "<filename>" (single filename, allowed extension .png/.jpg/.jpeg/.bmp/.webp).
// Also accepts "assets/<owner>/<filename>" when <owner> matches the skin's owner exactly.
bool is_valid_skin_asset_filename(std::string_view filename) noexcept;
bool is_valid_skin_asset_ref(std::string_view owner, std::string_view ref) noexcept;
bool resolve_skin_asset_path(const std::filesystem::path& skins_dir,
                             std::string_view owner,
                             std::string_view rel_path_utf8,
                             std::filesystem::path& out_path,
                             std::string* out_err = nullptr);

const char* skin_window_mode_name(UiSkinWindowMode mode) noexcept;
const char* skin_deco_kind_name(UiSkinDecoKind kind) noexcept;
bool parse_skin_deco_kind(std::string_view s, UiSkinDecoKind& out) noexcept;
const char* skin_deco_layer_name(UiSkinDecoLayer layer) noexcept;
bool parse_skin_deco_layer(std::string_view s, UiSkinDecoLayer& out) noexcept;
const char* lua_widget_kind_name(uint32_t raw_kind) noexcept;
const char* overlay_widget_kind_name(uint32_t raw_kind, bool is_native) noexcept;
std::string_view clean_widget_visible_label(std::string_view raw_label) noexcept;
std::string make_widget_skin_key(const char* kind_name,
                                 std::string_view raw_label,
                                 std::map<std::string, uint32_t>& seen_counts);

bool parse_ui_skin_json(std::string_view owner,
                        std::string_view json_utf8,
                        UiSkin& out,
                        std::string& err);

std::string serialize_ui_skin_json(const UiSkin& skin);

// Resolves <BSX_dir>/ui_skins from BSX plugin_dir_utf8 (<BSX_dir>/plugins).
// Returns empty path when plugin_dir_utf8 has no valid parent directory.
std::filesystem::path resolve_bsx_skins_dir(const char* plugin_dir_utf8);

// Parses bsx-lua-run --dump-ui-json (or live ui_panels JSON, or bare JSON panel array)
// into bsx_lua_ui_panel_v6 structs + per-(panel_id, widget_id) overflow/listbox item lists.
bool parse_panels_dump_json(std::string_view json,
                            std::vector<bsx_lua_ui_panel_v6>& out_panels,
                            std::map<uint64_t, std::map<uint64_t, std::vector<std::string>>>& out_lists,
                            std::string& err);

class UiSkinStore {
public:
    UiSkinStore();

    bsx_ui_skin_service_v1* service() noexcept { return &api_; }

    void set_skins_dir(const std::filesystem::path& dir);
    std::filesystem::path skins_dir() const;

    // Auto-loads all valid <skins_dir>/<owner>.json files into memory.
    size_t load_all_from_disk();

    // Polls <skins_dir> for added, modified, or deleted *.json files at most
    // once every 500 ms (unless force == true). Returns true if any skin changed.
    // Reads the files without the store's lock, so find() never waits for the disk.
    bool disk_poll_due(std::chrono::steady_clock::time_point now) const;
    bool poll_disk_changes(std::chrono::steady_clock::time_point now, bool force = false);

    bool set_skin_json(const char* owner,
                       const char* json_utf8,
                       size_t json_len,
                       bool persist,
                       std::string* err_out = nullptr);

    bool clear_skin(const char* owner, bool delete_file);

    bool get_skin_json(const char* owner, std::string& out_json) const;
    std::string list_skins_json() const;

    std::shared_ptr<const UiSkin> find(std::string_view owner) const;
    std::vector<std::shared_ptr<const UiSkin>> snapshot_all() const;
    bool has_hud_decorations() const;

    uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }

private:
    struct DiskStamp {
        std::filesystem::file_time_type mtime{};
        uintmax_t size = 0;
    };

    bool write_skin_file_atomic_locked(const std::string& owner,
                                       const std::string& json_utf8,
                                       std::string* err_out);
    bool scan_disk();

    std::mutex scan_mutex_; // one scan at a time; taken before mutex_
    mutable std::mutex mutex_;
    std::filesystem::path skins_dir_;
    std::map<std::string, std::shared_ptr<const UiSkin>, std::less<>> skins_;
    std::map<std::string, DiskStamp> disk_stamps_;
    std::chrono::steady_clock::time_point last_poll_{};
    bool has_polled_ = false;
    std::atomic<uint64_t> revision_{0};
    bsx_ui_skin_service_v1 api_{};
};

} // namespace bsx::overlay
