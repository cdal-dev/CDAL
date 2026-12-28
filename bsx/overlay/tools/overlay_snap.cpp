// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Headless offscreen D3D11 + Dear ImGui + UiSkin + CustomUiRenderer snapshot tool.
// Renders BSX Overlay frames offscreen (zero visible window) and encodes PNG via WIC.

#include "bidi_arabic.hpp"
#include "custom_ui_renderer.hpp"
#include "player_page.hpp"
#include "hub_chrome.hpp"
#include "custom_ui_schema.hpp"
#include "font_atlas.hpp"
#include "hotkey_capture.hpp"
#include "item_width.hpp"
#include "locale.hpp"
#include "model.hpp"
#include "overlay.hpp"
#include "theme.hpp"
#include "ui_skin.hpp"

#include <d3d11.h>
#include <dxgi.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;
using namespace bsx::overlay;

// Local WIC GUID definitions (no static windowscodecs.lib link required).
const GUID kClsidWicImagingFactory = {
    0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}
};
const GUID kGuidContainerFormatPng = {
    0x1b7cfaf4, 0x713f, 0x473c, {0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf}
};
const GUID kGuidWicPixelFormat32bppBGRA = {
    0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f}
};
const GUID kGuidWicPixelFormat32bppRGBA = {
    0xf5c7ad2d, 0x6a8d, 0x43dd, {0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9}
};

enum class SnapMode {
    Hub = 0,
    Solo = 1,
    Custom = 2
};

const char* snap_mode_name(SnapMode m) noexcept {
    switch (m) {
    case SnapMode::Solo: return "solo";
    case SnapMode::Custom: return "custom";
    case SnapMode::Hub:
    default: return "hub";
    }
}

struct SnapOptions {
    std::string panels_path;
    std::string skin_path;
    std::string custom_ui_path;
    std::string owner;
    SnapMode mode = SnapMode::Hub;
    std::optional<uint64_t> active_panel_id;
    std::string asset_root;
    std::string skins_dir;
    OverlayTheme theme = OverlayTheme::CrimsonDark;
    int ui_scale_pct = 100;
    int overlay_alpha = 96;
    int width = 1280;
    int height = 720;
    float clear_rgba[4]{0.0f, 0.0f, 0.0f, 0.0f};
    std::string language = "ENG";
    std::string out_path;
    std::string self_test_dir;
    std::string design_path;
    std::vector<ApprovalNotice> approval_notices; // self-test only
    std::vector<bsx_lua_pending_approval_v2> pending_approvals; // self-test only
    bool settings_tab = false; // self-test only
};

struct SnapResult {
    bool ok = false;
    int width = 0;
    int height = 0;
    std::string out_path;
    std::string mode;
    float window_rect[4]{0.0f, 0.0f, 0.0f, 0.0f};
    std::string error;
    // The test harness checks the original mod's destination separately
    // from custom UI events. A snapshot never dispatches into a live mod.
    std::array<uint64_t, 2> last_action{};
    JsonValue events = JsonValue::make_array();
    JsonValue items = JsonValue::make_array();
    JsonValue state = JsonValue::make_object();
    float scale = 1;
};

// Final-frame bounds, in physical viewport pixels. Capture pointers never leave this thread.
thread_local SnapResult* capture = nullptr;
thread_local void (*wrapped_text)(const char*) = nullptr; // the widget table's own, while the self-test measures it
thread_local bool (*plain_player_button)(const char*, const char*, bool, float, const float*) = nullptr; // likewise
// Game Lua callbacks do not run in a snapshot. A preset can describe their
// local effect using set_state on a button. Reflect those same values in the
// in-memory panel so its bound controls and the state inspector agree.
void simulate_action(const CustomUiRenderEnv& env, const char* owner, const UiSurface& page, const UiNode& action) {
    if (!env.write_bound_widget || !env.read_bound_widget) return;
    const auto apply = [&](const auto& self, const UiNode& n) -> void {
        for (const auto& child : n.children) self(self, child);
        if (n.bind_widget.empty() || n.bind.empty()) return;
        for (const auto& change : action.click_values) {
            if (change.first != n.bind) continue;
            BoundWidgetSnapshot widget;
            const auto* key = n.bind_widget.c_str();
            if (!env.read_bound_widget(env.user, owner, key, widget) || widget.owner != owner) continue;
            BoundWidgetWrite wr;
            if (widget.kind == BSX_LUA_UI_CHECKBOX && change.second.is_bool()) {
                wr.field = BoundWidgetWrite::Field::Bool;
                wr.bool_value = change.second.bool_val;
            } else if (widget.kind == BSX_LUA_UI_SLIDER && change.second.is_number() && widget.max_value > widget.min_value) {
                wr.field = BoundWidgetWrite::Field::Float;
                wr.float_value = std::clamp(static_cast<float>(change.second.num_val), widget.min_value, widget.max_value);
            } else if (widget.kind == BSX_LUA_UI_COMBO && change.second.is_string()) {
                const auto it = std::find(widget.items.begin(), widget.items.end(), change.second.str_val);
                if (it == widget.items.end()) continue;
                wr.field = BoundWidgetWrite::Field::Int;
                wr.int_value = static_cast<int32_t>(it - widget.items.begin());
            } else continue;
            (void)env.write_bound_widget(env.user, owner, key, wr);
        }
    };
    for (const auto& n : page.children) apply(apply, n);
}

void inspect_store(CustomUiStore& store) {
    if (!capture) return;
    const auto docs = store.snapshot_for_render();
    if (docs.empty()) return;
    capture->state = docs.front().state;
    const size_t size = store.poll_events_json(nullptr, nullptr, 0);
    if (!size || size > 256u * 1024u) return;
    std::vector<char> events(size);
    std::string err;
    if (store.poll_events_json(nullptr, events.data(), size) == size)
        parse_json(events.data(), capture->events, err);
}

void inspect_rect(const char* kind, const char* parent, const char* id, ImVec2 tl, ImVec2 br) {
    if (!capture || capture->items.arr_val.size() >= 8192) return;
    const ImVec2 origin = tl;
    const ImVec2 size{br.x - tl.x, br.y - tl.y};
    if (std::strcmp(kind, "surface") && std::strcmp(kind, "art") && std::strcmp(kind, "content")) {
        const auto* dl = ImGui::GetWindowDrawList();
        const auto lo = dl->GetClipRectMin(), hi = dl->GetClipRectMax();
        tl.x = (std::max)(lo.x, tl.x); tl.y = (std::max)(lo.y, tl.y);
        br.x = (std::min)(hi.x, br.x); br.y = (std::min)(hi.y, br.y);
    }
    if (!(br.x > tl.x && br.y > tl.y)) return;
    JsonValue item = JsonValue::make_object();
    item.set("kind", JsonValue::make_string(kind));
    item.set("parent", JsonValue::make_string(parent));
    item.set("id", JsonValue::make_string(id));
    auto rect = JsonValue::make_array();
    for (const float v : {tl.x, tl.y, br.x-tl.x, br.y-tl.y}) rect.arr_val.push_back(JsonValue::make_number(v));
    item.set("rect", std::move(rect));
    if (origin.x != tl.x || origin.y != tl.y || size.x != br.x-tl.x || size.y != br.y-tl.y) {
        auto full = JsonValue::make_array();
        for (const float v : {origin.x,origin.y,size.x,size.y}) full.arr_val.push_back(JsonValue::make_number(v));
        item.set("full", std::move(full));
    }
    capture->items.arr_val.push_back(std::move(item));
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char c : sv) {
        out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : static_cast<char>(c));
    }
    return out;
}

std::string format_owner_display_name(std::string_view owner) {
    if (owner.empty()) return "Mod";
    bool has_upper = false;
    bool has_space = false;
    for (unsigned char c : owner) {
        if (c >= 'A' && c <= 'Z') has_upper = true;
        if (c == ' ') has_space = true;
    }
    if (has_upper || has_space) return std::string(owner);
    std::string out;
    out.reserve(owner.size());
    bool cap_next = true;
    for (unsigned char c : owner) {
        if (c == '_' || c == '-') {
            out.push_back(' ');
            cap_next = true;
        } else if (cap_next && c >= 'a' && c <= 'z') {
            out.push_back(static_cast<char>(c - 32));
            cap_next = false;
        } else {
            out.push_back(static_cast<char>(c));
            cap_next = false;
        }
    }
    return out;
}

bool read_file_utf8(const std::filesystem::path& path, std::string& out, std::string& err) {
    out.clear();
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        err = "cannot open file: " + path.u8string();
        return false;
    }
    const auto sz = in.tellg();
    if (sz < 0 || sz > 16 * 1024 * 1024) {
        err = "file size out of bounds: " + path.u8string();
        return false;
    }
    out.resize(static_cast<size_t>(sz));
    in.seekg(0, std::ios::beg);
    if (sz > 0) {
        in.read(out.data(), static_cast<std::streamsize>(sz));
        if (!in) {
            err = "failed to read file: " + path.u8string();
            out.clear();
            return false;
        }
    }
    if (out.size() >= 3 &&
        static_cast<unsigned char>(out[0]) == 0xEFu &&
        static_cast<unsigned char>(out[1]) == 0xBBu &&
        static_cast<unsigned char>(out[2]) == 0xBFu) {
        out.erase(0, 3);
    }
    return true;
}

std::string_view trim_ascii(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return sv;
}

// Strip optional BSX_UI_DUMP_JSON: prefix when someone pipes bsx-lua-run stdout directly into a file.
std::string_view extract_panels_json_payload(std::string_view raw) noexcept {
    constexpr std::string_view kPrefix = "BSX_UI_DUMP_JSON:";
    const size_t pos = raw.find(kPrefix);
    if (pos != std::string_view::npos) {
        std::string_view tail = raw.substr(pos + kPrefix.size());
        const size_t nl = tail.find_first_of("\r\n");
        if (nl != std::string_view::npos) tail = tail.substr(0, nl);
        return trim_ascii(tail);
    }
    return trim_ascii(raw);
}

bool parse_int_arg(std::string_view s, int& out) noexcept {
    int v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size()) return false;
    out = v;
    return true;
}

bool parse_u64_arg(std::string_view s, uint64_t& out) noexcept {
    uint64_t v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size()) return false;
    out = v;
    return true;
}

bool parse_bg_arg(std::string_view s, float out_rgba[4]) {
    const std::string low = to_lower_ascii(trim_ascii(s));
    if (low.empty() || low == "transparent" || low == "none" || low == "clear") {
        out_rgba[0] = 0.0f;
        out_rgba[1] = 0.0f;
        out_rgba[2] = 0.0f;
        out_rgba[3] = 0.0f;
        return true;
    }
    if (low == "dark") {
        out_rgba[0] = 11.0f / 255.0f;
        out_rgba[1] = 14.0f / 255.0f;
        out_rgba[2] = 20.0f / 255.0f;
        out_rgba[3] = 1.0f;
        return true;
    }
    UiColor c;
    if (!parse_ui_color_string(low, c)) return false;
    // Store premultiplied clear color matching ImGui_ImplDX11_RenderDrawData blend equation.
    const float a = std::clamp(c.a, 0.0f, 1.0f);
    out_rgba[0] = std::clamp(c.r, 0.0f, 1.0f) * a;
    out_rgba[1] = std::clamp(c.g, 0.0f, 1.0f) * a;
    out_rgba[2] = std::clamp(c.b, 0.0f, 1.0f) * a;
    out_rgba[3] = a;
    return true;
}

void print_snap_json(const SnapResult& r) {
    char rect_buf[128]{};
    std::snprintf(rect_buf, sizeof rect_buf, "[%.1f,%.1f,%.1f,%.1f]",
                  static_cast<double>(r.window_rect[0]),
                  static_cast<double>(r.window_rect[1]),
                  static_cast<double>(r.window_rect[2]),
                  static_cast<double>(r.window_rect[3]));
    std::string out = "BSX_OVERLAY_SNAP_JSON:{\"ok\":";
    out += (r.ok ? "true" : "false");
    out += ",\"width\":";
    out += std::to_string(r.width);
    out += ",\"height\":";
    out += std::to_string(r.height);
    out += ",\"out\":\"";
    out += escape_json_string(r.out_path);
    out += "\",\"mode\":\"";
    out += escape_json_string(r.mode);
    out += "\",\"window_rect\":";
    out += rect_buf;
    out += ",\"layout\":{\"version\":1,\"scale\":" + std::to_string(r.scale) +
        ",\"events\":" + serialize_json(r.events) + ",\"items\":" + serialize_json(r.items) + ",\"state\":" + serialize_json(r.state) + "}";
    if (!r.ok && !r.error.empty()) {
        out += ",\"error\":\"";
        out += escape_json_string(r.error);
        out += "\"";
    }
    out += "}";
    std::cout << out << "\n";
    std::cout.flush();
}

// Encodes premultiplied RGBA8 framebuffer pixels to a straight-alpha PNG file using WIC.
bool write_png_from_premul_rgba_wic(const std::filesystem::path& out_path,
                                    uint32_t width,
                                    uint32_t height,
                                    const uint8_t* src_data,
                                    uint32_t src_row_pitch,
                                    bool src_is_premultiplied,
                                    std::string& err) {
    if (width == 0 || height == 0 || !src_data || src_row_pitch < width * 4u) {
        err = "invalid framebuffer dimensions for PNG encode";
        return false;
    }
    std::error_code ec;
    if (out_path.has_parent_path()) {
        std::filesystem::create_directories(out_path.parent_path(), ec);
    }

    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(kClsidWicImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IWICImagingFactory),
                                  reinterpret_cast<void**>(factory.GetAddressOf()));
    if (FAILED(hr) || !factory) {
        err = "WIC imaging factory unavailable";
        return false;
    }

    ComPtr<IWICStream> stream;
    hr = factory->CreateStream(&stream);
    if (FAILED(hr) || !stream) {
        err = "WIC CreateStream failed";
        return false;
    }
    hr = stream->InitializeFromFilename(out_path.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) {
        err = "WIC InitializeFromFilename failed: " + out_path.u8string();
        return false;
    }

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(kGuidContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr) || !encoder) {
        err = "WIC CreateEncoder(PNG) failed";
        return false;
    }
    hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (FAILED(hr)) {
        err = "WIC encoder Initialize failed";
        return false;
    }

    ComPtr<IWICBitmapFrameEncode> frame;
    hr = encoder->CreateNewFrame(&frame, nullptr);
    if (FAILED(hr) || !frame) {
        err = "WIC CreateNewFrame failed";
        return false;
    }
    hr = frame->Initialize(nullptr);
    if (FAILED(hr)) {
        err = "WIC frame Initialize failed";
        return false;
    }
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) {
        err = "WIC frame SetSize failed";
        return false;
    }

    // WIC's PNG encoder natively accepts 32bppBGRA on all Windows versions.
    WICPixelFormatGUID fmt = kGuidWicPixelFormat32bppBGRA;
    hr = frame->SetPixelFormat(&fmt);
    if (FAILED(hr)) {
        err = "WIC frame SetPixelFormat failed";
        return false;
    }
    const bool want_bgra = (IsEqualGUID(fmt, kGuidWicPixelFormat32bppBGRA) != FALSE);
    const bool want_rgba = (IsEqualGUID(fmt, kGuidWicPixelFormat32bppRGBA) != FALSE);
    if (!want_bgra && !want_rgba) {
        err = "WIC PNG encoder negotiated an unsupported pixel format";
        return false;
    }

    const uint32_t dst_stride = width * 4u;
    std::vector<uint8_t> pixels(static_cast<size_t>(dst_stride) * static_cast<size_t>(height));
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* src_row = src_data + static_cast<size_t>(y) * static_cast<size_t>(src_row_pitch);
        uint8_t* dst_row = pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(dst_stride);
        for (uint32_t x = 0; x < width; ++x) {
            const uint8_t* sp = src_row + x * 4u;
            uint8_t* dp = dst_row + x * 4u;
            uint8_t r = sp[0];
            uint8_t g = sp[1];
            uint8_t b = sp[2];
            const uint8_t a = sp[3];
            if (src_is_premultiplied) {
                if (a == 0u) {
                    r = 0u;
                    g = 0u;
                    b = 0u;
                } else if (a < 255u) {
                    const uint32_t half = static_cast<uint32_t>(a) / 2u;
                    r = static_cast<uint8_t>((std::min<uint32_t>)(255u, (uint32_t(r) * 255u + half) / a));
                    g = static_cast<uint8_t>((std::min<uint32_t>)(255u, (uint32_t(g) * 255u + half) / a));
                    b = static_cast<uint8_t>((std::min<uint32_t>)(255u, (uint32_t(b) * 255u + half) / a));
                }
            }
            if (want_bgra) {
                dp[0] = b;
                dp[1] = g;
                dp[2] = r;
                dp[3] = a;
            } else {
                dp[0] = r;
                dp[1] = g;
                dp[2] = b;
                dp[3] = a;
            }
        }
    }

    hr = frame->WritePixels(height, dst_stride, static_cast<UINT>(pixels.size()), pixels.data());
    if (FAILED(hr)) {
        err = "WIC frame WritePixels failed";
        return false;
    }
    hr = frame->Commit();
    if (FAILED(hr)) {
        err = "WIC frame Commit failed";
        return false;
    }
    hr = encoder->Commit();
    if (FAILED(hr)) {
        err = "WIC encoder Commit failed";
        return false;
    }
    return true;
}

// Lightweight bsx_lua_ui_service_v6 shim backed by parsed dump panels + overflow lists.
struct SnapLuaUiShim {
    const std::vector<bsx_lua_ui_panel_v6>* panels = nullptr;
    const std::map<uint64_t, std::map<uint64_t, std::vector<std::string>>>* lists = nullptr;
    bsx_lua_ui_service_v6 service{};

    void init(const std::vector<bsx_lua_ui_panel_v6>* p,
              const std::map<uint64_t, std::map<uint64_t, std::vector<std::string>>>* l) {
        panels = p;
        lists = l;
        service = {};
        service.struct_size = sizeof(service);
        service.api_version = BSX_LUA_UI_V6_VERSION;
        service.context = this;
        service.snapshot = [](void* ctx, bsx_lua_ui_panel_v6* out, size_t cap) -> size_t {
            const auto* self = static_cast<const SnapLuaUiShim*>(ctx);
            if (!self || !self->panels) return 0u;
            const size_t total = self->panels->size();
            if (out && cap > 0) {
                const size_t n = (std::min)(total, cap);
                for (size_t i = 0; i < n; ++i) out[i] = (*self->panels)[i];
            }
            return total;
        };
        service.submit_action = [](void*, uint64_t, uint64_t, uint32_t, uint8_t, float,
                                   int32_t, const char*, const float*) -> int { return 1; };
        service.copy_list_items = [](void* ctx, uint64_t panel_id, uint64_t widget_id,
                                     uint32_t* out_version, char* out_buf, size_t out_cap,
                                     size_t* out_bytes) -> int {
            const auto* self = static_cast<const SnapLuaUiShim*>(ctx);
            if (!self || !self->lists) return 0;
            const auto pit = self->lists->find(panel_id);
            if (pit == self->lists->end()) return 0;
            const auto wit = pit->second.find(widget_id);
            if (wit == pit->second.end()) return 0;

            std::string packed;
            for (const auto& entry : wit->second) {
                packed.append(entry);
                packed.push_back('\0');
            }
            if (packed.empty()) packed.push_back('\0');
            packed.push_back('\0');

            if (out_version) *out_version = 1u;
            if (out_bytes) *out_bytes = packed.size();
            if (!out_buf || out_cap == 0) return 1;
            const size_t n = (std::min)(out_cap, packed.size());
            std::memcpy(out_buf, packed.data(), n);
            return out_cap >= packed.size() ? 1 : 0;
        };
    }
};

thread_local SnapLuaUiShim* tls_ui_shim = nullptr;
thread_local bool tls_clamp_item_widths = false;
thread_local float tls_hud_vw = 1280.0f;
thread_local float tls_hud_vh = 720.0f;
thread_local bool tls_select_panel_now = false;
thread_local std::string tls_target_tab_suffix_hub;
thread_local std::string tls_target_tab_suffix_solo;
thread_local SkinRenderEnv tls_skin_env{};
thread_local float tls_solo_rect[4]{0.0f, 0.0f, 0.0f, 0.0f};
thread_local bool tls_solo_rect_valid = false;

struct ScopedItemWidthClamp {
    bool prev;
    explicit ScopedItemWidthClamp(bool enable) noexcept : prev(tls_clamp_item_widths) {
        tls_clamp_item_widths = enable;
    }
    ~ScopedItemWidthClamp() noexcept { tls_clamp_item_widths = prev; }
};

void fit_labeled_item_width(const char* label) {
    if (!tls_clamp_item_widths || !label || !label[0]) return;
    const float label_w = ImGui::CalcTextSize(label, nullptr, true, -1.0f).x;
    if (label_w <= 0.0f) return;
    const float avail_x = ImGui::GetContentRegionAvail().x;
    const float planned_w = ImGui::CalcItemWidth();
    const float fitted = fit_labeled_width(planned_w, avail_x, label_w, ImGui::GetStyle().ItemInnerSpacing.x);
    if (fitted < planned_w) ImGui::SetNextItemWidth(fitted);
}

bool ends_with(std::string_view str, std::string_view suffix) noexcept {
    return !suffix.empty() && str.size() >= suffix.size() &&
           str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0;
}

struct OffscreenTextureCache {
    ID3D11Device* device = nullptr;
    struct Entry {
        std::string path;
        uint32_t width = 0;
        uint32_t height = 0;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srv;
        bool failed = false;
    };
    std::vector<Entry> entries;

    CustomUiTextureRef resolve(const char* resolved_utf8_path) {
        if (!resolved_utf8_path || !resolved_utf8_path[0] || !device) return {};
        for (const auto& e : entries) {
            if (e.path == resolved_utf8_path) {
                if (e.failed || !e.srv) return {};
                return {reinterpret_cast<ImTextureID>(e.srv.Get()),
                        static_cast<float>(e.width), static_cast<float>(e.height)};
            }
        }
        if (entries.size() >= BSX_CUSTOM_UI_MAX_TEXTURES) return {};

        uint32_t w = 0, h = 0;
        std::vector<uint8_t> rgba;
        const std::filesystem::path fpath = std::filesystem::u8path(resolved_utf8_path);
        if (!decode_image_rgba_wic(fpath, w, h, rgba) || w == 0 || h == 0 ||
            rgba.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
            entries.push_back({resolved_utf8_path, 0, 0, nullptr, nullptr, true});
            return {};
        }

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA init_data{};
        init_data.pSysMem = rgba.data();
        init_data.SysMemPitch = w * 4u;

        ComPtr<ID3D11Texture2D> tex;
        if (FAILED(device->CreateTexture2D(&desc, &init_data, &tex)) || !tex) {
            entries.push_back({resolved_utf8_path, 0, 0, nullptr, nullptr, true});
            return {};
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc{};
        srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Texture2D.MipLevels = 1;
        ComPtr<ID3D11ShaderResourceView> srv;
        if (FAILED(device->CreateShaderResourceView(tex.Get(), &srv_desc, &srv)) || !srv) {
            entries.push_back({resolved_utf8_path, 0, 0, nullptr, nullptr, true});
            return {};
        }

        ID3D11ShaderResourceView* raw = srv.Get();
        entries.push_back({resolved_utf8_path, w, h, std::move(tex), std::move(srv), false});
        return {reinterpret_cast<ImTextureID>(raw), static_cast<float>(w), static_cast<float>(h)};
    }
};

struct SnapRenderContext {
    App* app = nullptr;
    OffscreenTextureCache* tex_cache = nullptr;
    std::array<ImFont*, BSX_LUA_FONT_COUNT>* draw_fonts = nullptr;
    std::map<std::string, ImFont*>* custom_fonts = nullptr;

    ImFont* resolve_font(const char* key) const noexcept {
        if (!key || !key[0]) return nullptr;
        if (custom_fonts) {
            if (const auto it = custom_fonts->find(key); it != custom_fonts->end()) {
                return it->second;
            }
        }
        const int slot = builtin_custom_font_slot(key);
        if (draw_fonts && slot >= 0 && static_cast<size_t>(slot) < draw_fonts->size()) {
            return (*draw_fonts)[static_cast<size_t>(slot)];
        }
        return nullptr;
    }
};

WidgetsV1 make_snap_widgets_table() {
    WidgetsV1 ui{
        [](const char* text) { ImGui::TextUnformatted(shape_imgui_text(text).c_str()); },
        [] { ImGui::Separator(); },
        [](const char* label) { return ImGui::CollapsingHeader(shape_imgui_label(label).c_str(), ImGuiTreeNodeFlags_DefaultOpen); },
        [](char* data, size_t size) { return ImGui::InputText("##console", data, size, ImGuiInputTextFlags_EnterReturnsTrue); },
        [](const char* label) { return ImGui::Button(shape_imgui_label(label).c_str()); },
        [](const char* label, bool* value) { return ImGui::Checkbox(shape_imgui_label(label).c_str(), value); },
        [](const char* label, float* value, float lo, float hi) {
            const auto s = shape_imgui_label(label);
            fit_labeled_item_width(s.c_str());
            return ImGui::SliderFloat(s.c_str(), value, lo, hi, "%.2f");
        },
        [](int id) { ImGui::PushID(id); },
        [] { ImGui::PopID(); },
        [] { ImGui::SameLine(0.0f, -1.0f); },
        [](float frac, const char* ov) {
            const auto s = shape_imgui_text(ov);
            ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), (ov && ov[0]) ? s.c_str() : nullptr);
        },
        [](const char* label, int* cur, const char* items_nul) {
            const auto s = shape_imgui_label(label);
            const auto si = shape_imgui_items_nul(items_nul);
            fit_labeled_item_width(s.c_str());
            return ImGui::Combo(s.c_str(), cur, si.c_str(), -1);
        },
        [](const char* label, char* data, size_t size) {
            const auto s = shape_imgui_label(label);
            fit_labeled_item_width(s.c_str());
            return ImGui::InputText(s.c_str(), data, size, ImGuiInputTextFlags_EnterReturnsTrue);
        },
        [](const char* label, bool default_open) {
            return ImGui::CollapsingHeader(shape_imgui_label(label).c_str(),
                                           default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        },
        nullptr,
        [](char* data, size_t size, bool (*)(char*, size_t, int, void*), void*) {
            return ImGui::InputText("##console", data, size, ImGuiInputTextFlags_EnterReturnsTrue);
        },
        [](char* out, size_t cap, bool* cancelled, bool* cleared) {
            return poll_imgui_hotkey_capture(
                ImGui::GetIO(), [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); },
                out, cap, cancelled, cleared);
        },
        [](const char* label, float col[4]) {
            const auto s = shape_imgui_label(label);
            fit_labeled_item_width(s.c_str());
            return ImGui::ColorEdit4(s.c_str(), col, 0);
        },
        [](const char* str_id) { return ImGui::BeginTabBar(str_id, 0); },
        [] { ImGui::EndTabBar(); },
        [](const char* label) {
            ImGuiTabItemFlags flags = 0;
            if (tls_select_panel_now && label) {
                const std::string_view sv(label);
                if (ends_with(sv, tls_target_tab_suffix_hub) || ends_with(sv, tls_target_tab_suffix_solo)) {
                    flags |= ImGuiTabItemFlags_SetSelected;
                }
            }
            return ImGui::BeginTabItem(shape_imgui_label(label).c_str(), nullptr, flags);
        },
        [] { ImGui::EndTabItem(); },
        [](const char* str_id, float w, float h, bool border) {
            return ImGui::BeginChild(str_id, ImVec2(w, h),
                                     border ? ImGuiChildFlags_Borders : ImGuiChildFlags_None, 0);
        },
        [] { ImGui::EndChild(); },
        [](const char* label, bool selected) {
            return ImGui::Selectable(shape_imgui_label(label).c_str(), selected, 0, ImVec2(0, 0));
        },
        [](float w) { ImGui::SetNextItemWidth(w); },
        [] { return ImGui::IsItemHovered(0); },
        [] { return ImGui::BeginTooltip(); },
        [] { ImGui::EndTooltip(); },
        [](const char* label, bool default_open) {
            return ImGui::TreeNodeEx(shape_imgui_label(label).c_str(),
                                     default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        },
        [] { ImGui::TreePop(); },
        [](const char* label, float* v, float speed, float vmin, float vmax) {
            const auto s = shape_imgui_label(label);
            fit_labeled_item_width(s.c_str());
            return ImGui::DragFloat(s.c_str(), v, speed, vmin, vmax, "%.2f", 0);
        },
        [](const char* label, char* buf, size_t cap, float h) {
            const auto s = shape_imgui_label(label);
            fit_labeled_item_width(s.c_str());
            return ImGui::InputTextMultiline(s.c_str(), buf, cap, ImVec2(0.0f, h), 0, nullptr, nullptr);
        },
        [](const char* str_id, int columns) {
            return ImGui::BeginTable(str_id, columns,
                                     ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp,
                                     ImVec2(0.0f, 0.0f), 0.0f);
        },
        [] { ImGui::EndTable(); },
        [] { ImGui::TableNextRow(0, 0.0f); },
        [] { return ImGui::TableNextColumn(); },
        [](const char* label) { ImGui::TableSetupColumn(shape_imgui_label(label).c_str(), 0, 0.0f, 0); },
        [] { ImGui::TableHeadersRow(); },
        [](const char* text, const float col[4]) {
            const auto s = shape_imgui_text(text);
            if (col) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(col[0], col[1], col[2], col[3]));
                ImGui::TextUnformatted(s.c_str());
                ImGui::PopStyleColor(1);
            } else {
                ImGui::TextUnformatted(s.c_str());
            }
        },
        [](int idx, const float col[4]) {
            if (col) ImGui::PushStyleColor(map_overlay_style_color(idx), ImVec4(col[0], col[1], col[2], col[3]));
            else ImGui::PushStyleColor(map_overlay_style_color(idx), ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        },
        [](int count) { ImGui::PopStyleColor(count); },
        [](const char* label, char* data, size_t size) {
            const auto s = shape_imgui_label(label);
            fit_labeled_item_width(s.c_str());
            return ImGui::InputText(s.c_str(), data, size, 0);
        },
        [](const char* label, const char* preview) {
            const auto s = shape_imgui_label(label);
            const auto sp = shape_imgui_text(preview);
            fit_labeled_item_width(s.c_str());
            return ImGui::BeginCombo(s.c_str(), sp.c_str(), 0);
        },
        [] { ImGui::EndCombo(); },
        [] { ImGui::SetKeyboardFocusHere(0); },
        [](const char* label, int* v, int vmin, int vmax, const char* fmt) {
            const auto s = shape_imgui_label(label);
            fit_labeled_item_width(s.c_str());
            return ImGui::SliderInt(s.c_str(), v, vmin, vmax, (fmt && fmt[0]) ? fmt : "%d");
        },
        [](const char* text) {
            draw_wrapped_text(text);
        },
        [](const char* label) { ImGui::SeparatorText(shape_imgui_label(label).c_str()); },
        [] { ImGui::Spacing(); },
        [](float w) { ImGui::Indent(w); },
        [](float w) { ImGui::Unindent(w); },
        [](bool disabled) { ImGui::BeginDisabled(disabled); },
        [] { ImGui::EndDisabled(); },
        [](const char* str_id, float label_width) {
            const bool ok = ImGui::BeginTable(str_id, 2,
                ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings,
                ImVec2(0.0f, 0.0f), 0.0f);
            if (ok) {
                if (label_width > 0.0f) {
                    ImGui::TableSetupColumn("##fl", ImGuiTableColumnFlags_WidthFixed, label_width);
                    ImGui::TableSetupColumn("##fc", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                } else {
                    ImGui::TableSetupColumn("##fl", ImGuiTableColumnFlags_WidthStretch, 0.38f);
                    ImGui::TableSetupColumn("##fc", ImGuiTableColumnFlags_WidthStretch, 0.62f);
                }
            }
            return ok;
        },
        [](int idx, float val) { ImGui::PushStyleVar(map_overlay_style_var(idx), val); },
        [](int idx, float x, float y) { ImGui::PushStyleVar(map_overlay_style_var(idx), ImVec2(x, y)); },
        [](int count) { if (count > 0) ImGui::PopStyleVar(count); },
        [](float scale) { ImGui::SetWindowFontScale(scale > 0.0f ? scale : 1.0f); },
        [](const char* label, float w, float h) {
            return ImGui::Button(shape_imgui_label(label).c_str(), ImVec2(w, h));
        },
        [](float frac, float w, float h, const char* ov) {
            const auto s = shape_imgui_text(ov);
            ImGui::ProgressBar(frac, ImVec2(w, h), (ov && ov[0]) ? s.c_str() : nullptr);
        },
        [](float h) {
            const float font_h = ImGui::GetFontSize();
            const float pad_y = (std::max)(2.0f, (h - font_h) * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, pad_y));
        },
        [] { ImGui::PopStyleVar(1); },
        [](const UiSkin* skin) {
            if (!skin) return;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (!dl) return;
            ImVec2 p0 = dl->GetClipRectMin();
            ImVec2 p1 = dl->GetClipRectMax();
            if (p1.x <= p0.x + 1.0f || p1.y <= p0.y + 1.0f) {
                p0 = ImGui::GetWindowPos();
                const ImVec2 wsz = ImGui::GetWindowSize();
                p1 = ImVec2(p0.x + wsz.x, p0.y + wsz.y);
            }
            const float rad = skin->style.radius.value_or(0.0f) * tls_skin_env.ui_scale;
            draw_skin_backdrop(dl, *skin, tls_skin_env, p0, p1, rad);
        },
        [](const UiSkin* skin) -> bool {
            if (!skin) return false;
            return draw_skin_header_image(*skin, tls_skin_env, ImGui::GetContentRegionAvail().x);
        },
        [](const UiSkin* skin, UiSkinDecoLayer layer) {
            if (!skin) return;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (!dl) return;
            ImVec2 p0 = dl->GetClipRectMin();
            ImVec2 p1 = dl->GetClipRectMax();
            if (p1.x <= p0.x + 1.0f || p1.y <= p0.y + 1.0f) {
                p0 = ImGui::GetWindowPos();
                const ImVec2 wsz = ImGui::GetWindowSize();
                p1 = ImVec2(p0.x + wsz.x, p0.y + wsz.y);
            }
            draw_skin_decorations(dl, *skin, layer, tls_skin_env, p0, p1);
        },
        draw_player_header
    };
    return ui;
}

bool create_offscreen_d3d11(UINT width, UINT height,
                            ComPtr<ID3D11Device>& device,
                            ComPtr<ID3D11DeviceContext>& ctx,
                            ComPtr<ID3D11Texture2D>& rt_tex,
                            ComPtr<ID3D11RenderTargetView>& rtv,
                            ComPtr<ID3D11Texture2D>& staging_tex,
                            std::string& err) {
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    static constexpr D3D_FEATURE_LEVEL kLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };
    auto try_create = [&](D3D_DRIVER_TYPE driver) -> HRESULT {
        D3D_FEATURE_LEVEL achieved{};
        HRESULT hr = D3D11CreateDevice(
            nullptr, driver, nullptr, flags,
            kLevels, static_cast<UINT>(std::size(kLevels)), D3D11_SDK_VERSION,
            &device, &achieved, &ctx);
        if (hr == E_INVALIDARG) {
            hr = D3D11CreateDevice(
                nullptr, driver, nullptr, flags,
                kLevels + 1, static_cast<UINT>(std::size(kLevels) - 1), D3D11_SDK_VERSION,
                &device, &achieved, &ctx);
        }
        return hr;
    };

    HRESULT hr = try_create(D3D_DRIVER_TYPE_HARDWARE);
    if (FAILED(hr) || !device || !ctx) {
        device.Reset();
        ctx.Reset();
        hr = try_create(D3D_DRIVER_TYPE_WARP);
    }
    if (FAILED(hr) || !device || !ctx) {
        err = "D3D11CreateDevice failed (hardware and WARP)";
        return false;
    }

    D3D11_TEXTURE2D_DESC rt_desc{};
    rt_desc.Width = width;
    rt_desc.Height = height;
    rt_desc.MipLevels = 1;
    rt_desc.ArraySize = 1;
    rt_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rt_desc.SampleDesc.Count = 1;
    rt_desc.Usage = D3D11_USAGE_DEFAULT;
    rt_desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(device->CreateTexture2D(&rt_desc, nullptr, &rt_tex)) || !rt_tex) {
        err = "CreateTexture2D (render target) failed";
        return false;
    }
    if (FAILED(device->CreateRenderTargetView(rt_tex.Get(), nullptr, &rtv)) || !rtv) {
        err = "CreateRenderTargetView failed";
        return false;
    }

    D3D11_TEXTURE2D_DESC st_desc = rt_desc;
    st_desc.Usage = D3D11_USAGE_STAGING;
    st_desc.BindFlags = 0;
    st_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&st_desc, nullptr, &staging_tex)) || !staging_tex) {
        err = "CreateTexture2D (staging readback) failed";
        return false;
    }
    return true;
}

bool compute_visible_windows_union(float out_rect[4]) noexcept {
    ImGuiContext* g = GImGui;
    if (!g) return false;
    bool found = false;
    float min_x = FLT_MAX;
    float min_y = FLT_MAX;
    float max_x = -FLT_MAX;
    float max_y = -FLT_MAX;
    for (int i = 0; i < g->Windows.Size; ++i) {
        ImGuiWindow* win = g->Windows[i];
        if (!win || !win->WasActive || win->Hidden || win->IsFallbackWindow) continue;
        if (win->Flags & ImGuiWindowFlags_ChildWindow) continue;
        if (win->Size.x <= 1.0f || win->Size.y <= 1.0f) continue;
        min_x = (std::min)(min_x, win->Pos.x);
        min_y = (std::min)(min_y, win->Pos.y);
        max_x = (std::max)(max_x, win->Pos.x + win->Size.x);
        max_y = (std::max)(max_y, win->Pos.y + win->Size.y);
        found = true;
    }
    if (!found) return false;
    out_rect[0] = min_x;
    out_rect[1] = min_y;
    out_rect[2] = (std::max)(0.0f, max_x - min_x);
    out_rect[3] = (std::max)(0.0f, max_y - min_y);
    return true;
}

SnapResult run_snapshot(const SnapOptions& opt) {
    SnapResult res;
    res.mode = snap_mode_name(opt.mode);
    res.out_path = opt.out_path;

    if (opt.out_path.empty()) {
        res.error = "missing required --out <out.png>";
        return res;
    }
    JsonValue design = JsonValue::make_object();
    if (!opt.design_path.empty()) {
        std::string raw;
        if (!read_file_utf8(std::filesystem::u8path(opt.design_path), raw, res.error) ||
            !parse_json(raw, design, res.error) || !design.is_object()) {
            if (res.error.empty()) res.error = "Invalid designer inputs";
            return res;
        }
    }
    const auto* gestures = design.find("gestures");
    const int count = gestures && gestures->is_array()
        ? static_cast<int>((std::min)(gestures->arr_val.size(), size_t{24})) : 0;
    const int width = std::clamp(opt.width, 320, 7680);
    const int height = std::clamp(opt.height, 240, 4320);
    res.width = width;
    res.height = height;

    // 1. Parse optional panels dump JSON.
    std::vector<bsx_lua_ui_panel_v6> panels;
    std::map<uint64_t, std::map<uint64_t, std::vector<std::string>>> lists;
    if (!opt.panels_path.empty()) {
        std::string raw;
        if (!read_file_utf8(std::filesystem::u8path(opt.panels_path), raw, res.error)) {
            return res;
        }
        const std::string_view payload = extract_panels_json_payload(raw);
        if (!payload.empty()) {
            std::string parse_err;
            if (!parse_panels_dump_json(payload, panels, lists, parse_err)) {
                res.error = "failed to parse --panels JSON: " + parse_err;
                return res;
            }
        }
    }

    // Determine effective owner.
    std::string owner = opt.owner;
    if (owner.empty()) {
        for (const auto& p : panels) {
            if (p.owner[0]) {
                owner = p.owner;
                break;
            }
        }
    }
    if (owner.empty()) owner = "preview";

    // 2. Hydrate App state.
    App snap_app{};
    snap_app.config.theme = opt.theme;
    if (const auto* v = design.find("advanced")) snap_app.config.show_dev_tabs = v->as_bool();
    if (const auto* v = design.find("alpha")) snap_app.config.overlay_alpha =
        static_cast<int>(std::clamp(v->as_number(96), 50.0, 100.0));
    else snap_app.config.overlay_alpha = std::clamp(opt.overlay_alpha, 50, 100);
    snap_app.config.ui_scale_pct = opt.ui_scale_pct;
    snap_app.last_viewport_w = static_cast<float>(width);
    snap_app.last_viewport_h = static_cast<float>(height);

    const size_t lang_idx = is_valid_locale_code(opt.language) ? locale_index_from_code(opt.language) : 0u;
    snap_app.locale.active_index = lang_idx;
    snap_app.locale.display_index = lang_idx;
    snap_app.locale.active_code = locale_code(lang_idx);
    snap_app.locale.active_native = locale_native_name(lang_idx);
    snap_app.locale.game_code = snap_app.locale.active_code;
    snap_app.locale.is_rtl = locale_is_rtl(lang_idx);

    snap_app.model.versions = tr_fmt(lang_idx, StrId::VersionsBar, {
        {"bsx_ver", "0.9.0"},
        {"api_ver", "3"},
        {"cdal_ver", "0.11.0"},
        {"db_build", "preview"}
    });
    snap_app.model.console_available = true;
    snap_app.model.settings_available = true;
    snap_app.approval_notices = opt.approval_notices;
    snap_app.model.pending_approvals_v2 = opt.pending_approvals;
    for (const auto& pa : opt.pending_approvals) snap_app.model.approved_scripts.push_back(pa.folder);

    SnapLuaUiShim ui_shim{};
    ui_shim.init(&panels, &lists);
    tls_ui_shim = &ui_shim;
    struct ShimGuard {
        ~ShimGuard() { tls_ui_shim = nullptr; }
    } shim_guard;

    snap_app.api.api_version = 3;
    snap_app.api.bsx_version = "0.9.0";
    snap_app.api.get_service = [](const char* name) -> void* {
        if (tls_ui_shim && name && std::strcmp(name, BSX_LUA_UI_SERVICE_V6) == 0) {
            return &tls_ui_shim->service;
        }
        return nullptr;
    };

    hydrate_app_panels_from_dump(snap_app, panels, lists);

    // Populate script_rows so the Hub left sidebar shows every mod with real active state.
    std::set<std::string> row_owners;
    for (const auto& p : snap_app.model.script_panels) {
        if (p.owner[0] && row_owners.insert(p.owner).second) {
            snap_app.model.script_rows.push_back({p.owner, format_owner_display_name(p.owner), "on", true, false});
        }
    }
    if (row_owners.insert(owner).second) {
        snap_app.model.script_rows.push_back({owner, format_owner_display_name(owner), "on", true, false});
    }

    if (const auto* v = design.find("name"); v && v->is_string() && !v->str_val.empty()) {
        for (auto& row : snap_app.model.script_rows) if (row.folder == owner) row.name = v->str_val;
    }
    if (const auto* mods = design.find("mods"); mods && mods->is_array()) {
        for (const auto& entry : mods->arr_val) {
            if (row_owners.size() >= 128) break;
            const auto* key = entry.find("owner");
            const auto* name = entry.find("name");
            if (!key || !name || !key->is_string() || !name->is_string() ||
                !is_valid_skin_owner(key->str_val) || name->str_val.size() > 256 ||
                !row_owners.insert(key->str_val).second) continue;
            snap_app.model.script_rows.push_back({key->str_val, name->str_val, "on", true, false});
        }
    }
    // Load skins directory + optional --skin JSON.
    std::filesystem::path skins_dir;
    if (!opt.skins_dir.empty()) {
        skins_dir = std::filesystem::u8path(opt.skins_dir);
    } else if (!opt.skin_path.empty()) {
        skins_dir = std::filesystem::u8path(opt.skin_path).parent_path();
    }
    if (const auto* saved = design.find("useSavedLayout"); saved && saved->as_bool() && !opt.skins_dir.empty()) {
        // Read settings only. Never set hud_ini_path or overlay_ini_path on the preview App.
        const auto hud = load_hud_state((skins_dir.parent_path() / "plugins" / "BSX.Overlay.hud.ini").u8string());
        snap_app.window_geometry = hud.window;
        snap_app.favorite_mods = hud.favorites;
        snap_app.hud_positions = hud.positions;
        snap_app.hud_sizes = hud.sizes;
        snap_app.mod_hotkeys = hud.mod_hotkeys;
        if (hud.play_owners.count(owner)) snap_app.play_owners.insert(owner);
    }
    if (!skins_dir.empty()) {
        snap_app.ui_skins.set_skins_dir(skins_dir);
    }
    if (!opt.skin_path.empty()) {
        std::string skin_raw;
        if (!read_file_utf8(std::filesystem::u8path(opt.skin_path), skin_raw, res.error)) {
            return res;
        }
        std::string skin_err;
        if (!snap_app.ui_skins.set_skin_json(owner.c_str(), skin_raw.data(), skin_raw.size(), false, &skin_err)) {
            res.error = "failed to load --skin JSON: " + skin_err;
            return res;
        }
    }

    // Load optional --custom-ui JSON.
    bool custom_mounted = false;
    if (!opt.custom_ui_path.empty()) {
        std::string cui_raw;
        if (!read_file_utf8(std::filesystem::u8path(opt.custom_ui_path), cui_raw, res.error)) {
            return res;
        }
        std::string asset_root = opt.asset_root;
        if (asset_root.empty()) {
            asset_root = std::filesystem::u8path(opt.custom_ui_path).parent_path().u8string();
        }
        std::string cui_err;
        if (!snap_app.custom_ui.mount_json(owner.c_str(), "preview", cui_raw.c_str(),
                                           asset_root.c_str(), nullptr, nullptr, &cui_err)) {
            res.error = "failed to mount --custom-ui JSON: " + cui_err;
            return res;
        }
        custom_mounted = true;
        if (const auto* v = design.find("state"); v && v->is_object()) {
            if (!snap_app.custom_ui.set_state_json(owner.c_str(), "preview", serialize_json(*v).c_str())) {
                res.error = "Invalid preview state";
                return res;
            }
        }
        if (const auto* v = design.find("visibility"); v && v->is_object()) {
            for (const auto& entry : v->obj_val) {
                if (entry.second.is_bool())
                    snap_app.custom_ui.set_surface_visible(owner.c_str(), "preview", entry.first.c_str(), entry.second.as_bool());
            }
        } else if (opt.mode == SnapMode::Custom && !snap_app.custom_ui.has_visible_surface()) {
            const auto surfaces = snap_app.custom_ui.list_surfaces(owner);
            if (!surfaces.empty()) {
                (void)snap_app.custom_ui.set_surface_visible(surfaces.front().owner.c_str(),
                                                             surfaces.front().doc_id.c_str(),
                                                             surfaces.front().surface_id.c_str(),
                                                             true);
            }
        }
    }

    // Configure Hub / Solo / Custom mode flags cleanly.
    if (opt.mode == SnapMode::Hub) {
        snap_app.open.store(true, std::memory_order_relaxed);
        snap_app.play_through.store(false, std::memory_order_relaxed);
        snap_app.active_tab = opt.settings_tab ? 5 : 1;
        snap_app.mods_stacked_view = false;
        snap_app.structured_ui = true;
        snap_app.selected_mod_owner = owner;
        snap_app.hub_owners.insert(owner);
    } else if (opt.mode == SnapMode::Solo) {
        snap_app.open.store(false, std::memory_order_relaxed);
        snap_app.play_through.store(false, std::memory_order_relaxed);
        if (const auto* v = design.find("playing"); v && v->as_bool())
            snap_app.play_owners.insert(owner);
        snap_app.solo_owners.insert(owner);
        snap_app.open_solo_owners.insert(owner);
    } else {
        snap_app.open.store(false, std::memory_order_relaxed);
        snap_app.play_through.store(false, std::memory_order_relaxed);
    }
    snap_app.sync_surface_flags();
    if (snap_app.pinned_solo_visible && !(design.find("playing") && design.find("playing")->as_bool()))
        snap_app.toggle_pinned_focus(); // Saved placement opens for editing unless explicitly previewing Play.

    // 3. Create offscreen D3D11 device + texture + RTV + staging texture.
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Texture2D> rt_tex;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11Texture2D> staging_tex;
    if (!create_offscreen_d3d11(static_cast<UINT>(width), static_cast<UINT>(height),
                                device, ctx, rt_tex, rtv, staging_tex, res.error)) {
        return res;
    }

    // 4. Initialize Dear ImGui context + font atlas + DX11 backend (no Win32 HWND).
    ImGuiContext* imgui_ctx = ImGui::CreateContext();
    if (!imgui_ctx) {
        res.error = "ImGui::CreateContext failed";
        return res;
    }
    ImGui::SetCurrentContext(imgui_ctx);
    struct ImGuiCleanup {
        ImGuiContext* ctx = nullptr;
        bool dx11_inited = false;
        ~ImGuiCleanup() {
            if (ctx) {
                ImGui::SetCurrentContext(ctx);
                if (dx11_inited) ImGui_ImplDX11_Shutdown();
                ImGui::DestroyContext(ctx);
            }
        }
    } imgui_cleanup{imgui_ctx, false};

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
    io.DeltaTime = 1.0f / 60.0f;

    const auto* dpi = design.find("dpi");
    const UINT target_dpi = dpi ? static_cast<UINT>(std::clamp(dpi->as_number(96), 48.0, 480.0)) : 96u;
    const float ui_scale = resolve_ui_scale(snap_app.config.ui_scale_pct, target_dpi, static_cast<float>(height));
    res.scale = ui_scale;
    snap_app.current_ui_scale = ui_scale;
    apply_bsx_style(ImGui::GetStyle(), snap_app.config.theme, ui_scale,
                    static_cast<float>(snap_app.config.overlay_alpha) / 100.0f);

    std::array<ImFont*, BSX_LUA_FONT_COUNT> draw_fonts{};
    std::map<std::string, ImFont*> custom_fonts;
    ImVector<ImWchar> font_cjk_ranges;
    const auto cfonts = snap_app.custom_ui.collect_custom_fonts();
    const auto plugins = opt.skins_dir.empty() ? std::string{} :
        (std::filesystem::u8path(opt.skins_dir).parent_path() / "plugins").u8string();
    build_overlay_font_atlas(io.Fonts, font_profile_for_locale(snap_app.locale.display_index),
                             plugins.c_str(), draw_fonts, font_cjk_ranges, ui_scale, &cfonts, &custom_fonts);
    io.FontDefault = draw_fonts[0];

    if (!ImGui_ImplDX11_Init(device.Get(), ctx.Get())) {
        res.error = "ImGui_ImplDX11_Init failed";
        return res;
    }
    imgui_cleanup.dx11_inited = true;
    if (!ImGui_ImplDX11_CreateDeviceObjects()) {
        res.error = "ImGui_ImplDX11_CreateDeviceObjects failed";
        return res;
    }
    release_font_atlas_cpu_buffers(io.Fonts, font_cjk_ranges);

    OffscreenTextureCache tex_cache{};
    tex_cache.device = device.Get();
    SnapRenderContext render_ctx{&snap_app, &tex_cache, &draw_fonts, &custom_fonts};
    CustomUiRenderer custom_ui_renderer;
    PlayerPageHost page_host;

    tls_skin_env = {};
    tls_skin_env.skins_dir = skins_dir;
    tls_skin_env.ui_scale = ui_scale;
    tls_skin_env.menu_open = (opt.mode != SnapMode::Custom);
    tls_skin_env.user = &render_ctx;
    tls_skin_env.resolve_font = [](void* u, const char* key) {
        return static_cast<SnapRenderContext*>(u)->resolve_font(key);
    };
    tls_skin_env.resolve_texture = [](void* u, const char* path) -> CustomUiTextureRef {
        return static_cast<SnapRenderContext*>(u)->tex_cache->resolve(path);
    };

    tls_target_tab_suffix_hub.clear();
    tls_target_tab_suffix_solo.clear();
    if (opt.active_panel_id.has_value()) {
        const std::string id_str = std::to_string(*opt.active_panel_id);
        snap_app.selected_panel[owner] = "lua" + id_str;
        tls_target_tab_suffix_hub = "##mp_" + id_str;
        tls_target_tab_suffix_solo = "##sp_" + id_str;
    }

    WidgetsV1 ui = make_snap_widgets_table();
    ui.inspect_item = [](uint64_t panel, const char* key) {
        if (capture) inspect_rect("widget", std::to_string(panel).c_str(), key,
                                  ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    };
    const bool self_measure = !opt.approval_notices.empty() || !opt.pending_approvals.empty() || opt.settings_tab;
    if (self_measure) {
        wrapped_text = ui.text_wrapped;
        ui.text_wrapped = [](const char* text) {
            wrapped_text(text);
            inspect_rect("wrapped", "", text, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        };
    }
    tls_skin_env.inspect = inspect_rect;
    tls_skin_env.simulate_action = simulate_action;
    install_player_controls(ui);
    if (self_measure) {
        plain_player_button = ui.player_button;
        ui.player_button = [](const char* label, const char* tag, bool active, float scale, const float* tint) {
            const bool pressed = plain_player_button(label, tag, active, scale, tint);
            if (!std::strcmp(tag, "text")) inspect_rect("text_button", "", label, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            return pressed;
        };
    }
    ui.title_font = draw_fonts[BSX_LUA_FONT_CLEAN];
    page_host.attach(ui, tls_skin_env);
    struct CaptureGuard { ~CaptureGuard() { capture = nullptr; } } guard;
    const float vw = static_cast<float>(width);
    const float vh = static_cast<float>(height);
    const float bg_alpha = static_cast<float>(snap_app.config.overlay_alpha) / 100.0f;

    float main_win_rect[4]{0.0f, 0.0f, 0.0f, 0.0f};
    bool main_win_valid = false;

    // 5. Run warmup frames so auto-sizing, tab selection, and enter animations settle,
    //    then render the final frame into the offscreen D3D11 RTV.
    const int warmup_frames = (opt.mode == SnapMode::Custom) ? 6 : opt.mode == SnapMode::Solo ? 4 : 2;
    // A small bounded input tape exercises the real ImGui controls in this isolated
    // App. No script, live service, HWND, game configuration or event dispatch.
    // A named gesture resolves against the settled layout immediately before it.
    // Keep coordinates fixed during a drag even if the widget changes its bounds.
    const int stride = 5;
    SnapResult probe;
    ImVec2 drag_begin{}, drag_end{};
    const auto* hover = design.find("hover");
    const bool hold = hover && hover->is_array() && hover->arr_val.size() == 2 &&
        hover->arr_val[0].is_number() && hover->arr_val[1].is_number();
    const int total_frames = warmup_frames + stride * count + (count || hold ? 4 : 1);
    io.ConfigInputTrickleEventQueue = false;

    for (int frame_idx = 0; frame_idx < total_frames; ++frame_idx) {
        const bool is_final = (frame_idx == total_frames - 1);
        const float dt = (!is_final && opt.mode == SnapMode::Custom) ? 0.1f : (1.0f / 60.0f);

        tls_select_panel_now = (frame_idx == 0 && opt.active_panel_id.has_value());
        tls_solo_rect_valid = false;
        main_win_valid = false;

        ImGui_ImplDX11_NewFrame();
        io.DisplaySize = ImVec2(vw, vh);
        io.DeltaTime = dt;
        const int frame = frame_idx - warmup_frames;
        const bool measure = frame >= -1 && (frame+1) % stride == 0 && (frame+1) / stride < count &&
            gestures->arr_val[static_cast<size_t>((frame+1) / stride)].find("target");
        if (measure) probe.items.arr_val.clear();
        capture = is_final ? &res : measure ? &probe : nullptr;
        page_host.inspect_store = is_final ? inspect_store : nullptr;
        io.MousePos = ImVec2(-FLT_MAX, -FLT_MAX);
        io.MouseDown[0] = false;
        if (hold && frame >= count * stride) {
            io.MousePos = ImVec2(float(hover->arr_val[0].as_number()), float(hover->arr_val[1].as_number()));
        }
        if (frame >= 0 && frame < count * stride && frame % stride < 4) {
            const auto& g = gestures->arr_val[static_cast<size_t>(frame / stride)];
            const auto sample = [&](const char* key) {
                const auto* v = g.find(key);
                return v ? static_cast<float>(std::clamp(v->as_number(), -8192.0, 8192.0)) : 0.0f;
            };
            const int step = frame % stride;
            if (step == 0) {
                if (const auto* target = g.find("target")) {
                    const JsonValue* box = nullptr;
                    for (const auto& item : probe.items.arr_val) {
                        if (item.find("id")->str_val != target->str_val) continue;
                        const auto* parent = g.find("parent");
                        if (parent && item.find("parent")->str_val != parent->str_val) continue;
                        if (box) { res.error = "Ambiguous target, specify parent: " + target->str_val; return res; }
                        box = item.find("rect");
                    }
                    if (!box || box->arr_val.size() != 4) {
                        res.error = "Preview target is hidden or missing: " + target->str_val;
                        return res;
                    }
                    const auto relative = [&](const char* key, ImVec2 fallback) {
                        const auto* v = g.find(key);
                        if (!v || v->arr_val.size()!=2) return fallback;
                        return ImVec2(static_cast<float>(std::clamp(v->arr_val[0].as_number(.5),0.,1.)),
                                      static_cast<float>(std::clamp(v->arr_val[1].as_number(.5),0.,1.)));
                    };
                    const auto point = [&](ImVec2 uv) {
                        const auto& b = box->arr_val;
                        return ImVec2(static_cast<float>(b[0].num_val + .5 + uv.x * (std::max)(0., b[2].num_val-1.)),
                                      static_cast<float>(b[1].num_val + .5 + uv.y * (std::max)(0., b[3].num_val-1.)));
                    };
                    const auto from = relative("from", ImVec2(.5f,.5f));
                    drag_begin = point(from);
                    drag_end = point(relative("to",from));
                } else {
                    drag_begin = ImVec2(sample("x"),sample("y"));
                    drag_end = ImVec2(g.find("x2") ? sample("x2") : drag_begin.x,
                                      g.find("y2") ? sample("y2") : drag_begin.y);
                }
            }
            const float wheel = sample("wheel");
            io.MousePos = step < 2 ? drag_begin : drag_end;
            io.MouseDown[0] = !wheel && (step == 1 || step == 2);
            if (wheel && step == 1) io.MouseWheel = std::clamp(wheel, -10.0f, 10.0f);
        }
        ImGui::NewFrame();
        forward_nested_wheel();

        if (snap_app.ui_skins.has_hud_decorations()) {
            draw_all_skin_hud_decorations(ImGui::GetBackgroundDrawList(), snap_app.ui_skins, tls_skin_env, vw, vh);
        }

        if (opt.mode == SnapMode::Hub) {
            bool open_flag = true;
            ImGui::SetNextWindowBgAlpha(bg_alpha);
            const HubChrome chrome(snap_app);
            chrome.position(snap_app, vw, vh, ui_scale);
            const bool begun = chrome.begin(snap_app, &open_flag, 0);
            if (begun) {
                const ImVec2 wpos = ImGui::GetWindowPos();
                const ImVec2 wsz = ImGui::GetWindowSize();
                main_win_rect[0] = wpos.x;
                main_win_rect[1] = wpos.y;
                main_win_rect[2] = wsz.x;
                main_win_rect[3] = wsz.y;
                main_win_valid = true;

                chrome.header(snap_app, ui_scale);
                ScopedItemWidthClamp clamp(true);
                contents(snap_app, ui);
            }
            ImGui::End();
        }

        if (opt.mode == SnapMode::Solo || (opt.mode == SnapMode::Hub && snap_app.has_hud.load(std::memory_order_relaxed))) {
            auto begin_hud_v2 = [](const HudWindowSpec& spec, float* out_x, float* out_y,
                                   float* out_w, float* out_h) -> bool {
                ImGui::SetNextWindowBgAlpha(spec.alpha);
                const ImGuiCond pcond = spec.force_pos ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
                const ImGuiCond scond = spec.force_size ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
                const float safe_x = spec.x >= 0.0f ? (std::min)(spec.x, (std::max)(0.0f, tls_hud_vw - 80.0f)) : 24.0f;
                const float safe_y = spec.y >= 0.0f ? (std::min)(spec.y, (std::max)(0.0f, tls_hud_vh - 48.0f)) : 24.0f;
                ImGui::SetNextWindowPos(ImVec2(safe_x, safe_y), pcond);
                const bool explicit_size = spec.w >= 120.0f || spec.h >= 60.0f;
                if (explicit_size) {
                    const float req_w = spec.w > 0.0f ? spec.w : 420.0f;
                    const float req_h = spec.h > 0.0f ? spec.h : 320.0f;
                    const float cw = (std::min)(req_w, tls_hud_vw > 0.0f ? tls_hud_vw : req_w);
                    const float ch = (std::min)(req_h, tls_hud_vh > 0.0f ? tls_hud_vh : req_h);
                    ImGui::SetNextWindowSize(ImVec2(cw, ch), scond);
                }
                ImGuiWindowFlags flags = ImGuiWindowFlags_NoFocusOnAppearing;
                if (spec.no_title_bar) flags |= ImGuiWindowFlags_NoTitleBar;
                if (spec.mod_window) flags |= ImGuiWindowFlags_NoCollapse;
                if (!spec.interactive) {
                    if (!spec.mod_window) flags |= ImGuiWindowFlags_NoTitleBar;
                    flags |= ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav;
                } else if (!spec.resizable) {
                    flags |= ImGuiWindowFlags_NoResize;
                }
                if (!spec.resizable && !explicit_size) {
                    flags |= ImGuiWindowFlags_AlwaysAutoResize;
                }
                const auto shaped = shape_imgui_label(spec.title);
                const bool ok = ImGui::Begin(shaped.c_str(), spec.interactive ? spec.open_flag : nullptr, flags);
                if (ok) {
                    tls_clamp_item_widths = explicit_size;
                    const ImVec2 pos = ImGui::GetWindowPos();
                    const ImVec2 sz = ImGui::GetWindowSize();
                    if (out_x && out_y) {
                        *out_x = pos.x;
                        *out_y = pos.y;
                    }
                    if (out_w && out_h) {
                        *out_w = sz.x;
                        *out_h = sz.y;
                    }
                    if (!tls_solo_rect_valid) {
                        tls_solo_rect[0] = pos.x;
                        tls_solo_rect[1] = pos.y;
                        tls_solo_rect[2] = sz.x;
                        tls_solo_rect[3] = sz.y;
                        tls_solo_rect_valid = true;
                    }
                }
                return ok;
            };
            auto end_hud = [] {
                tls_clamp_item_widths = false;
                ImGui::End();
            };
            tls_hud_vw = vw;
            tls_hud_vh = vh;
            draw_hud_panels_v2(snap_app, ui, begin_hud_v2, end_hud);
        }

        if (custom_mounted && (opt.mode == SnapMode::Custom || snap_app.custom_ui.has_visible_surface())) {
            CustomUiRenderEnv env{};
            env.viewport_w = vw;
            env.viewport_h = vh;
            env.ui_scale = ui_scale;
            env.dt = dt;
            env.interactive_allowed = true;
            env.inspect = inspect_rect;
            env.simulate_action = simulate_action;
            env.user = &render_ctx;
            env.resolve_font = [](void* u, const char* key) -> ImFont* {
                return static_cast<SnapRenderContext*>(u)->resolve_font(key);
            };
            env.resolve_texture = [](void* u, const char* path) -> CustomUiTextureRef {
                return static_cast<SnapRenderContext*>(u)->tex_cache->resolve(path);
            };
            env.read_bound_widget = [](void* u, const char* default_owner, const char* spec,
                                       BoundWidgetSnapshot& out) -> bool {
                const auto* rc = static_cast<const SnapRenderContext*>(u);
                return rc && rc->app && read_app_bound_widget(*rc->app, default_owner, spec, out);
            };
            env.write_bound_widget = [](void* u, const char* default_owner, const char* spec,
                                        const BoundWidgetWrite& write) -> bool {
                auto* rc = static_cast<SnapRenderContext*>(u);
                return rc && rc->app && write_app_bound_widget(*rc->app, default_owner, spec, write);
            };
            custom_ui_renderer.draw_all(snap_app.custom_ui, env);
        }

        ImGui::Render();

        if (is_final) {
            if (opt.mode == SnapMode::Hub && main_win_valid) {
                for (int i = 0; i < 4; ++i) res.window_rect[i] = main_win_rect[i];
            } else if (opt.mode == SnapMode::Solo && tls_solo_rect_valid) {
                for (int i = 0; i < 4; ++i) res.window_rect[i] = tls_solo_rect[i];
            } else {
                (void)compute_visible_windows_union(res.window_rect);
            }

            ID3D11RenderTargetView* target = rtv.Get();
            ctx->OMSetRenderTargets(1, &target, nullptr);
            ctx->ClearRenderTargetView(target, opt.clear_rgba);

            if (ImDrawData* dd = ImGui::GetDrawData(); dd && dd->DisplaySize.x > 0.0f && dd->DisplaySize.y > 0.0f) {
                ImGui_ImplDX11_RenderDrawData(dd);
            }
            ctx->Flush();
        }
    }

    if (custom_mounted) inspect_store(snap_app.custom_ui);
    // 6. Readback staging texture and encode PNG via WIC.
    ctx->CopyResource(staging_tex.Get(), rt_tex.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    const HRESULT map_hr = ctx->Map(staging_tex.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(map_hr) || !mapped.pData) {
        res.error = "ID3D11DeviceContext::Map(staging) failed";
        return res;
    }

    std::string png_err;
    const bool wrote = write_png_from_premul_rgba_wic(
        std::filesystem::u8path(opt.out_path),
        static_cast<uint32_t>(width),
        static_cast<uint32_t>(height),
        static_cast<const uint8_t*>(mapped.pData),
        mapped.RowPitch,
        true,
        png_err);
    ctx->Unmap(staging_tex.Get(), 0);

    if (!wrote) {
        res.error = png_err;
        return res;
    }

    if (!snap_app.pending_ui.empty()) {
        const auto& action = snap_app.pending_ui.back();
        res.last_action = {action.panel_id, action.widget_id};
    }
    res.ok = true;
    return res;
}

bool write_text_file(const std::filesystem::path& path, std::string_view text) {
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

bool verify_png_file(const std::filesystem::path& path, uint32_t expect_w, uint32_t expect_h,
                     size_t& out_nonzero_pixels, std::string& err) {
    out_nonzero_pixels = 0;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        err = "PNG file missing: " + path.u8string();
        return false;
    }
    uint8_t sig[8]{};
    in.read(reinterpret_cast<char*>(sig), 8);
    static constexpr uint8_t kPngMagic[8]{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (!in || std::memcmp(sig, kPngMagic, 8) != 0) {
        err = "invalid PNG magic bytes: " + path.u8string();
        return false;
    }

    // A render target can exceed the 2048px asset limit. Decode only our output,
    // verify its exact dimensions before allocating pixels, and keep asset caps intact.
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> convert;
    UINT w = 0, h = 0;
    if (FAILED(CoCreateInstance(kClsidWicImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) ||
        w != expect_w || h != expect_h || w > 7680 || h > 4320) {
        err = "invalid rendered PNG or unexpected dimensions";
        return false;
    }
    std::vector<uint8_t> rgba(w * h * 4);
    if (FAILED(factory->CreateFormatConverter(&convert)) ||
        FAILED(convert->Initialize(frame.Get(), kGuidWicPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                   nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(convert->CopyPixels(nullptr, w * 4, static_cast<UINT>(rgba.size()), rgba.data()))) {
        err = "failed to read back rendered pixels";
        return false;
    }
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        if (rgba[i + 3] > 0u && (rgba[i] > 0u || rgba[i + 1] > 0u || rgba[i + 2] > 0u)) {
            ++out_nonzero_pixels;
        }
    }
    if (out_nonzero_pixels < 500u) {
        err = "PNG has too few non-zero pixels (" + std::to_string(out_nonzero_pixels) + ")";
        return false;
    }
    return true;
}

// Exercise the actual native palettes, including hovered/pressed controls
// that are easy to miss in a still preview.
bool readable_control_palettes() {
    auto luminance = [](ImVec4 c) {
        auto linear = [](float v) { return v <= .04045f ? v / 12.92f : std::pow((v+.055f)/1.055f, 2.4f); };
        return .2126f*linear(c.x) + .7152f*linear(c.y) + .0722f*linear(c.z);
    };
    auto contrast = [&](ImVec4 a, ImVec4 b) {
        const float x = luminance(a), y = luminance(b);
        return ((std::max)(x,y)+.05f)/((std::min)(x,y)+.05f);
    };
    for (auto id : {OverlayTheme::CrimsonDark, OverlayTheme::SlateNeutral,
                    OverlayTheme::HighContrast, OverlayTheme::ObsidianGold}) {
        const auto p = bsx_palette(id);
        const auto ink = ui_ink_on(UiColor::rgba(p.check_mark.x, p.check_mark.y, p.check_mark.z));
        if (contrast(p.check_mark, {ink.r,ink.g,ink.b,1}) < 4.5f ||
            p.frame_border_size < 1.f || contrast(p.child_bg,p.button) < 1.4f ||
            contrast(p.frame_bg,p.text_disabled) < 4.5f ||
            contrast(p.child_bg,p.muted_text) < 4.5f) return false;
        for (auto fill : {p.button,p.button_hovered,p.button_active,p.frame_bg,p.frame_bg_hovered,
                          p.frame_bg_active,p.header,p.header_hovered,p.header_active,p.tab,p.tab_hovered,p.tab_selected})
            if (contrast(fill,p.text) < 4.5f) return false;
    }
    return true;
}

int run_self_test(const std::string& dir_utf8) {
    if (!readable_control_palettes()) {
        std::cerr << "Native control palette contrast regression\\n";
        return 1;
    }
    const auto parent = std::filesystem::u8path(dir_utf8);
    const auto root = parent / ("snap-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
    if (ec || !std::filesystem::create_directory(root, ec)) return 1;
    struct TestFiles {
        std::filesystem::path dir;
        ~TestFiles() { std::error_code ignored; std::filesystem::remove_all(dir, ignored); }
    } files{root};
    std::filesystem::create_directories(root / "skins" / "assets" / "demo_mod", ec);
    std::filesystem::create_directories(root / "mod" / "assets", ec);

    // Generate a 32x32 bordered RGBA test texture via WIC.
    std::vector<uint8_t> tex(32u * 32u * 4u, 0u);
    for (uint32_t y = 0; y < 32u; ++y) {
        for (uint32_t x = 0; x < 32u; ++x) {
            uint8_t* p = tex.data() + (y * 32u + x) * 4u;
            const bool border = (x < 4u || x >= 28u || y < 4u || y >= 28u);
            p[0] = border ? 240u : 28u;
            p[1] = border ? 75u : 34u;
            p[2] = border ? 96u : 46u;
            p[3] = 255u;
        }
    }
    std::string err;
    if (!write_png_from_premul_rgba_wic(root / "skins" / "assets" / "demo_mod" / "frame.png",
                                        32u, 32u, tex.data(), 32u * 4u, false, err) ||
        !write_png_from_premul_rgba_wic(root / "mod" / "assets" / "frame.png",
                                        32u, 32u, tex.data(), 32u * 4u, false, err)) {
        std::cerr << "self-test failed to write fixture texture: " << err << "\n";
        return 1;
    }

    const std::string panels_json = R"JSON({
        "ok": true,
        "source": "offline",
        "panels": [
            {
                "panel_id": 1,
                "owner": "demo_mod",
                "title": "Camera & Studio",
                "is_hud": false,
                "widgets": [
                    {"widget_id": 10, "kind": 9, "kind_name": "section", "key": "section:Camera", "label": "Camera", "bool_value": true},
                    {"widget_id": 11, "kind": 3, "kind_name": "checkbox", "key": "checkbox:Free Camera", "label": "Free Camera", "bool_value": true},
                    {"widget_id": 12, "kind": 4, "kind_name": "slider", "key": "slider:Field of View", "label": "Field of View", "float_value": 65.0, "min_value": 20.0, "max_value": 120.0},
                    {"widget_id": 13, "kind": 7, "kind_name": "combo", "key": "combo:Lighting", "label": "Lighting", "int_value": 1, "items": ["Noon", "Golden Hour", "Night"]},
                    {"widget_id": 14, "kind": 2, "kind_name": "button", "key": "button:Reset Camera", "label": "Reset Camera"},
                    {"widget_id": 15, "kind": 10, "kind_name": "end_section", "key": "end_section:", "label": ""}
                ]
            },
            {
                "panel_id": 2,
                "owner": "demo_mod",
                "title": "Pose Catalog",
                "is_hud": false,
                "widgets": [
                    {"widget_id": 19, "kind": 30, "kind_name": "listbox", "key": "listbox:Pose Pack", "label": "Pose Pack", "int_value": 0, "float_value": 84.0, "items": ["Favorites", "All"]},
                    {"widget_id": 20, "kind": 30, "kind_name": "listbox", "key": "listbox:Pose Catalog", "label": "Pose Catalog", "bool_value": true, "int_value": 0, "float_value": 180.0, "items": ["Sitting\u001fCrouch Idle", "Combat\u001fSword Ready", "Emote\u001fSalute"]}
                ]
            }
        ]
    })JSON";

    const std::string skin_json = R"JSON({
        "schema": "bsx.skin/1",
        "enabled": true,
        "window": {
            "mode": "inherit",
            "bg_image": "frame.png",
            "bg_fit": "cover",
            "bg_opacity": 0.25,
            "nine_slice": {"image": "frame.png", "l": 6, "t": 6, "r": 6, "b": 6},
            "header_image": "frame.png",
            "header_height": 36
        },
        "style": {
            "accent": "#F04B60",
            "radius": 3
        },
        "widgets": {
            "button:Reset Camera": {"height": 32}
        },
        "decorations": [
            {"id": "hud_cross", "kind": "crosshair", "layer": "hud", "anchor": "center", "x": 0, "y": 0, "w": 24, "h": 24, "color": "#F04B60FF"},
            {"id": "fg_badge", "kind": "rect", "layer": "menu_fg", "anchor": "top_right", "x": -12, "y": 12, "w": 16, "h": 16, "color": "#F04B60CC"}
        ]
    })JSON";

    const std::string custom_ui_json = R"JSON({
        "schema": "bsx.ui/1",
        "id": "demo_custom",
        "title": "Demo Custom UI",
        "surfaces": [
            {
                "id": "main",
                "kind": "window",
                "title": "Demo Mod Menu",
                "anchor": "center",
                "w": 420,
                "h": 340,
                "default_visible": true,
                "children": [
                    {"id": "img1", "kind": "image", "image": "assets/frame.png", "w": 64, "h": 32, "image_fit": "contain"},
                    {"id": "cb1", "kind": "checkbox", "label": "Free Camera", "bind_widget": "demo_mod::checkbox:Free Camera"},
                    {"id": "sl1", "kind": "slider", "label": "FOV", "bind_widget": "demo_mod::slider:Field of View"},
                    {"id": "lb1", "kind": "listbox", "label": "Pose Catalog", "bind_widget": "demo_mod::listbox:Pose Catalog", "show_search": true, "h": 110},
                    {"id": "sh1", "kind": "shape", "shape": "crosshair", "w": 28, "h": 28}
                ]
            }
        ]
    })JSON";

    const auto panels_file = root / "panels.json";
    const auto skin_file = root / "skin.json";
    const auto cui_file = root / "mod" / "ui.json";
    if (!write_text_file(panels_file, panels_json) ||
        !write_text_file(skin_file, skin_json) ||
        !write_text_file(cui_file, custom_ui_json)) {
        std::cerr << "self-test failed to write fixture JSON files\n";
        return 1;
    }

    struct Case {
        SnapMode mode;
        const char* name;
        std::optional<uint64_t> active_panel;
    };
    const Case cases[] = {
        {SnapMode::Hub, "hub", 2u},
        {SnapMode::Solo, "solo", 1u},
        {SnapMode::Custom, "custom", std::nullopt}
    };

    for (const auto& c : cases) {
        SnapOptions o{};
        o.panels_path = panels_file.u8string();
        o.skin_path = skin_file.u8string();
        o.custom_ui_path = (c.mode == SnapMode::Custom) ? cui_file.u8string() : std::string{};
        o.owner = "demo_mod";
        o.mode = c.mode;
        o.active_panel_id = c.active_panel;
        o.asset_root = (root / "mod").u8string();
        o.skins_dir = (root / "skins").u8string();
        o.width = 960;
        o.height = 600;
        o.out_path = (root / (std::string(c.name) + ".png")).u8string();

        const SnapResult r = run_snapshot(o);
        if (!r.ok) {
            std::cerr << "self-test mode=" << c.name << " failed: " << r.error << "\n";
            return 1;
        }
        if (r.window_rect[2] < 50.0f || r.window_rect[3] < 50.0f) {
            std::cerr << "self-test mode=" << c.name << " invalid window_rect\n";
            return 1;
        }
        size_t nonzero = 0;
        if (!verify_png_file(std::filesystem::u8path(o.out_path), 960u, 600u, nonzero, err)) {
            std::cerr << "self-test mode=" << c.name << " PNG verify failed: " << err << "\n";
            return 1;
        }
        std::cout << "PASS overlay_snap " << c.name
                  << " rect=(" << r.window_rect[0] << "," << r.window_rect[1]
                  << " " << r.window_rect[2] << "x" << r.window_rect[3]
                  << ") nonzero_px=" << nonzero << "\n";
    }

    // A pin changes the input owner, never the positions of Camera Studio's
    // switches or the content beneath them. Test both narrow and wide layouts
    // through the same rendering and input paths as Designer.
    {
        const auto page_file = root / "pin.json";
        const auto play_file = root / "play.json";
        const std::string page = R"JSON({"schema":"bsx.skin/1","enabled":true,"window":{"mode":"solo"},
          "player_page":{"schema":"bsx.ui/1","id":"photo","surfaces":[{"id":"main","kind":"card",
            "interactive":true,"children":[{"kind":"row","id":"modes","children":[
              {"kind":"toggle","id":"free_cam","bind":"free","label":"Free camera","h":26},
              {"kind":"toggle","id":"freeze","bind":"freeze","label":"Freeze world","h":26}]},
              {"kind":"slider","id":"fov","bind":"fov","label":"Field of view"}]}]}})JSON";
        if (!write_text_file(page_file, page) ||
            !write_text_file(play_file, R"({"playing":true,"gestures":[{"target":"free_cam"}]})")) return 1;
        SnapOptions o{};
        o.mode = SnapMode::Solo;
        o.owner = "demo_mod";
        o.width = 3440; o.height = 1440;
        o.panels_path = panels_file.u8string();
        o.skin_path = page_file.u8string();
        o.out_path = (root / "edit.png").u8string();
        const auto edit = run_snapshot(o);
        o.design_path = play_file.u8string();
        o.out_path = (root / "play.png").u8string();
        const auto play = run_snapshot(o);
        const auto bounds = [](const SnapResult& frame, const std::string& id) {
            for (const auto& item : frame.items.arr_val) {
                if (const auto* key = item.find("id"); key && key->str_val == id) {
                    if (const auto* r = item.find("rect"); r && r->arr_val.size() == 4) {
                        return std::array<double,4>{r->arr_val[0].num_val,r->arr_val[1].num_val,
                                                    r->arr_val[2].num_val,r->arr_val[3].num_val};
                    }
                }
            }
            return std::array<double,4>{};
        };
        for (const auto* id : {"free_cam", "freeze", "fov"}) {
            const auto before = bounds(edit,id);
            if (!edit.ok || !play.ok || !play.events.arr_val.empty() || before[3] < 16 ||
                before != bounds(play,id) || edit.scale != 1 || play.scale != 1) {
                std::cerr << "Pin & Play changed " << id << " " << edit.error << " " << play.error
                          << " " << serialize_json(edit.items) << " -> " << serialize_json(play.items) << "\n";
                return 1;
            }
        }
        o.design_path.clear();
        o.active_panel_id = 2;
        o.out_path = (root / "browser.png").u8string();
        const auto wide = run_snapshot(o);
        const auto packs = bounds(wide,"listbox:Pose Pack"), poses = bounds(wide,"listbox:Pose Catalog");
        o.width = 660; o.height = 1000;
        o.out_path = (root / "stacked.png").u8string();
        const auto narrow = run_snapshot(o);
        const auto top = bounds(narrow,"listbox:Pose Pack"), bottom = bounds(narrow,"listbox:Pose Catalog");
        if (!wide.ok || !narrow.ok || packs[0]+packs[2] > poses[0] || packs[1] != poses[1] ||
            poses[3] < 360 || top[3] < 100 || top[1]+top[3] > bottom[1] || bottom[3] < 160) {
            std::cerr << "Responsive lists failed " << serialize_json(wide.items)
                      << " -> " << serialize_json(narrow.items) << "\n";
            return 1;
        }

        // Drag the native resize grip in a single ImGui session. Check the
        // controls themselves, not just the bounds of their layout container.
        const auto flow_file = root / "flow.json", drag_file = root / "resize.json";
        if (!write_text_file(flow_file, R"JSON({
          "schema":"bsx.skin/1","enabled":true,
          "window":{"mode":"solo","x":12,"y":12,"w":996,"h":876,"resizable":true},
          "player_page":{"schema":"bsx.ui/1","id":"flow","surfaces":[{"id":"main","kind":"card",
            "interactive":true,"children":[
              {"kind":"grid","id":"layout","columns":3,"min_column_width":292,"style":{"gap":12},"children":[
                {"kind":"button","id":"one","label":"A","h":32},
                {"kind":"button","id":"hidden","hidden":true},
                {"kind":"button","id":"two","label":"B","h":49},
                {"kind":"button","id":"three","label":"C","h":38}]},
              {"kind":"row","id":"settings","min_column_width":310,"children":[
                {"kind":"slider","id":"angle","label":"Angle","bind":"angle","flex":2},
                {"kind":"slider","id":"zoom","label":"Zoom","bind":"zoom"}]}]}]}})JSON")) return 1;
        o.width = 1020; o.height = 900;
        o.skin_path = flow_file.u8string();
        o.active_panel_id.reset();
        o.out_path = (root / "flow.png").u8string();
        const auto resize = [&](const std::string& moves) {
            if (!write_text_file(drag_file, R"({"gestures":[)" + moves + "]}")) return SnapResult{};
            o.design_path = drag_file.u8string();
            return run_snapshot(o);
        };
        const std::string shrink = R"({"x":1004,"y":884,"x2":604,"y2":884})";
        const std::string restore = shrink + R"(,{"x":604,"y":884,"x2":1004,"y2":884})";
        const auto full = resize(""), mid = resize(R"({"x":1004,"y":884,"x2":804,"y2":884})");
        const auto compact = resize(shrink), again = resize(restore);
        o.ui_scale_pct = 125;
        const auto scaled = resize("");
        o.ui_scale_pct = 100;
        const auto beside = [&](const SnapResult& r, const std::string& a, const std::string& b) {
            const auto one = bounds(r,a), two = bounds(r,b);
            return r.ok && one[2] > 0 && two[2] > 0 && one[1] == two[1] && one[0]+one[2] <= two[0];
        };
        const auto below = [&](const SnapResult& r, const std::string& a, const std::string& b) {
            const auto one = bounds(r,a), two = bounds(r,b);
            return r.ok && one[3] > 0 && two[3] > 0 && one[0] == two[0] && one[1]+one[3] <= two[1];
        };
        if (!beside(full,"two","three") || !beside(full,"angle","zoom") ||
            bounds(full,"angle")[2] <= bounds(full,"zoom")[2] || bounds(full,"hidden")[2] > 0 ||
            !beside(mid,"one","two") || !below(mid,"one","three") ||
            bounds(mid,"three")[1] < bounds(mid,"two")[1]+49+11 ||
            !below(compact,"one","two") || !below(compact,"two","three") || !below(compact,"angle","zoom") ||
            !beside(scaled,"one","two") || !below(scaled,"one","three") ||
            !again.ok || bounds(again,"zoom") != bounds(full,"zoom") || bounds(again,"three") != bounds(full,"three")) {
            std::cerr << "Responsive controls failed " << serialize_json(full.items) << " -> "
                      << serialize_json(mid.items) << " -> " << serialize_json(compact.items) << " -> "
                      << serialize_json(again.items) << " scaled " << serialize_json(scaled.items) << "\n";
            return 1;
        }

        // Original mod tabs share the same resizing path. A user-collapsed
        // section must stay closed when it moves between columns.
        std::string groups = panels_json;
        const auto pos = groups.find("\"widget_id\": 15");
        if (pos == std::string::npos) return 1;
        groups.insert(groups.find('}',pos)+1, R"JSON(,
          {"widget_id":16,"kind":9,"kind_name":"section","label":"Optics"},
          {"widget_id":17,"kind":2,"kind_name":"button","label":"Focus"},
          {"widget_id":18,"kind":10,"kind_name":"end_section","label":""})JSON");
        const auto group_file = root / "sections.json";
        if (!write_text_file(group_file, groups)) return 1;
        o.panels_path = group_file.u8string();
        o.active_panel_id = 1;
        const auto columns = resize(""), folded = resize(shrink);
        const auto closed = resize(R"({"target":"section:Optics"},)" + restore);
        if (!beside(columns,"section:Camera","section:Optics") || bounds(columns,"button:Focus")[3] == 0 ||
            !below(folded,"section:Camera","section:Optics") || !below(folded,"section:Optics","button:Focus") ||
            !beside(closed,"section:Camera","section:Optics") ||
            bounds(closed,"button:Focus")[3] != 0) {
            std::cerr << "Responsive sections failed " << serialize_json(columns.items) << " -> "
                      << serialize_json(folded.items) << " -> " << serialize_json(closed.items) << "\n";
            return 1;
        }

        // A new header can also close the previous section implicitly. An
        // explicit end still returns shared actions to the full panel width.
        const auto first_end = groups.rfind('{',pos);
        groups.erase(first_end, groups.find(',',groups.find('}',pos))+1-first_end);
        const auto final_end = groups.find("\"widget_id\":18");
        if (final_end == std::string::npos) return 1;
        groups.insert(groups.find('}',final_end)+1, R"JSON(,
          {"widget_id":19,"kind":2,"kind_name":"button","label":"Apply all"})JSON");
        if (!write_text_file(group_file, groups)) return 1;
        const auto implicit = resize("");
        if (!beside(implicit,"section:Camera","section:Optics") ||
            !below(implicit,"button:Reset Camera","button:Apply all")) {
            std::cerr << "Implicit headers or footer failed " << serialize_json(implicit.items) << "\n";
            return 1;
        }

        // A flat panel can mix settings with tooltips. Keep the tooltip in
        // its control's cell and honor the explicit one-column override.
        const auto first_widget = groups.find("\"widget_id\": 10");
        if (first_widget == std::string::npos) return 1;
        const auto begin = groups.rfind('{',first_widget);
        groups.replace(begin, groups.find('}',groups.find("\"widget_id\":19"))+1-begin, R"JSON(
          {"widget_id":11,"kind":3,"kind_name":"checkbox","label":"Free Camera"},
          {"widget_id":12,"kind":18,"kind_name":"tooltip","label":"Toggle the camera"},
          {"widget_id":13,"kind":3,"kind_name":"checkbox","label":"Focus lock"},
          {"widget_id":14,"kind":4,"kind_name":"slider","label":"Zoom","min_value":1,"max_value":10},
          {"widget_id":15,"kind":7,"kind_name":"combo","label":"Light","items":["Day","Night"]})JSON");
        if (!write_text_file(group_file, groups)) return 1;
        const auto flat = resize(""), single = resize(shrink), expanded = resize(restore);
        const std::string toggle = R"({"target":"checkbox:Focus lock"})";
        const std::array<uint64_t, 2> destination{1, 13};
        const auto across = resize(toggle), stacked = resize(shrink + "," + toggle);
        if (!across.ok || !stacked.ok || across.last_action != destination || stacked.last_action != destination) {
            std::cerr << "Reflow changed the checkbox destination " << across.last_action[1]
                      << " -> " << stacked.last_action[1] << "\n";
            return 1;
        }
        if (!write_text_file(flow_file,R"JSON({"schema":"bsx.skin/1","enabled":true,
          "window":{"mode":"solo","x":12,"y":12,"w":996,"h":876,"section_min_width":0}})JSON")) return 1;
        const auto fixed = resize("");
        if (!beside(flat,"checkbox:Free Camera","checkbox:Focus lock") ||
            !beside(flat,"slider:Zoom","combo:Light") || !below(single,"checkbox:Free Camera","checkbox:Focus lock") ||
            bounds(expanded,"slider:Zoom") != bounds(flat,"slider:Zoom") ||
            !below(fixed,"checkbox:Free Camera","checkbox:Focus lock")) {
            std::cerr << "Automatic settings failed " << serialize_json(flat.items) << " -> "
                      << serialize_json(single.items) << " fixed " << serialize_json(fixed.items) << "\n";
            return 1;
        }
    }

    // A tall settings section below two lists must stay reachable after
    // the wheel is released. The clipped bounds also catch a snap back.
    {
        const auto wheel_file = root / "wheel.json", detail_file = root / "detail.json";
        std::string tall = panels_json;
        const auto marker = tall.find("Salute");
        if (marker == std::string::npos) return 1;
        std::string rows;
        for (int i=0; i<10; ++i)
            rows += R"(,{"kind":2,"kind_name":"button","label":"Detail )" + std::to_string(i) +
                R"(","widget_id":)" + std::to_string(21+i) + "}";
        tall.insert(tall.find('}',marker)+1,rows);
        std::string catalog;
        for (int i=0; i<30; ++i) catalog += ",\"Pose " + std::to_string(i) + "\"";
        tall.insert(tall.find(']',marker),catalog);
        if (!write_text_file(detail_file,tall)) return 1;
        SnapOptions o{};
        o.mode = SnapMode::Hub;
        o.owner = "demo_mod";
        o.width = 1080; o.height = 1000;
        o.panels_path = detail_file.u8string();
        o.active_panel_id = 2;
        o.out_path = (root / "wheel.png").u8string();
        const auto start = run_snapshot(o);
        const auto y = [](const SnapResult& r) {
            for (const auto& item : r.items.arr_val) {
                if (item.find("id")->str_val == "button:Detail 0") return item.find("rect")->arr_val[1].num_val;
            }
            return -1.;
        };
        const auto spin = [&](const std::string& moves) {
            if (!write_text_file(wheel_file, "{\"gestures\":[" + moves + "]}")) return SnapResult{};
            o.design_path = wheel_file.u8string();
            return run_snapshot(o);
        };
        const std::string step = R"({"target":"button:Detail 0","wheel":-1})";
        const std::string list = R"({"target":"listbox:Pose Catalog","wheel":-10})";
        const auto down = spin(step);
        const auto back = spin(step + R"(,{"target":"button:Detail 0","wheel":1})");
        const auto inner = spin(list);
        const auto past = spin(list + "," + list + "," + list);
        if (!start.ok || !down.ok || !back.ok || !inner.ok || !past.ok || y(start) < 0 ||
            y(down) < 0 || y(down) >= y(start) || y(back) != y(start) ||
            y(inner) != y(start) || y(past) >= y(start)) {
            std::cerr << "Panel wheel failed " << y(start) << " -> " << y(down) << " -> " << y(back)
                      << " nested " << y(inner) << " -> " << y(past) << " " << past.error << "\n";
            return 1;
        }
    }

    // Replay pointer input against measured native bounds, including a real bound widget.
    // Using fractional positions catches drift when DPI and physical viewport size differ.
    const std::string controls = R"JSON({
        "schema":"bsx.ui/1", "id":"instrument", "surfaces":[{"id":"test","kind":"window",
        "title":"Lens","anchor":"center","w":400,"h":400,"children":[
          {"kind":"ring","id":"dial","dial":true,"bind":"angle","step":5,"radius":48,
           "face":"plain","pointer":"line","start_angle":135,"end_angle":405,"bind_widget":"demo_mod::slider:Field of View"},
          {"kind":"slider","id":"level","bind":"amount","min":0,"max":100,"step":1,
           "thumb":"meter","src":"assets/frame.png","track_size":12,"ticks":10},
          {"kind":"slider","id":"fader","bind":"gain","min":0,"max":1,"step":0.01,
           "slider_vertical":true,"h":130,"thumb":"fader","track_style":"ruler"}
        ]}]})JSON";
    const auto design_file = root / "input.json";
    const auto home_file = root / "home.json";
    if (!write_text_file(home_file, R"({"schema":"bsx.skin/1","player_page":)" + controls + "}") ||
        !write_text_file(cui_file, controls)) return 1;
    for (auto mode : {SnapMode::Custom, SnapMode::Hub}) {
        SnapOptions o{};
        o.mode = mode;
        o.owner = "demo_mod";
        o.width = mode == SnapMode::Custom ? 3840 : 2560;
        o.height = mode == SnapMode::Custom ? 2160 : 1440;
        o.ui_scale_pct = 0;
        o.panels_path = panels_file.u8string();
        if (mode == SnapMode::Custom) o.custom_ui_path = cui_file.u8string();
        else o.skin_path = home_file.u8string();
        o.asset_root = (root / "mod").u8string();
        o.out_path = (root / "controls.png").u8string();
        const auto initial = run_snapshot(o);
        auto tape = JsonValue::make_array();
        for (const auto& item : initial.items.arr_val) {
            const auto* id = item.find("id");
            const auto* rect = item.find("rect");
            if (!id || !rect || rect->arr_val.size() != 4) continue;
            const bool dial = id->str_val == "dial", vertical = id->str_val == "fader";
            if (!dial && !vertical && id->str_val != "level") continue;
            const auto& box = rect->arr_val;
            auto gesture = JsonValue::make_object();
            auto sample = [&](const char* x, const char* y, double u, double v) {
                gesture.set(x, JsonValue::make_number(box[0].num_val + u * box[2].num_val));
                gesture.set(y, JsonValue::make_number(box[1].num_val + v * box[3].num_val));
            };
            sample("x", "y", vertical ? .5 : .25, dial ? .5 : .8);
            sample("x2", "y2", dial || vertical ? .5 : .75, dial ? .1 : vertical ? .25 : .8);
            if (vertical) {
                JsonValue named;
                std::string input_error;
                if (!parse_json(R"({"target":"fader","from":[0.5,0.8],"to":[0.5,0.25]})", named, input_error)) return 1;
                gesture = std::move(named);
            }
            tape.arr_val.push_back(std::move(gesture));
        }
        if (!initial.ok || initial.scale <= 1 || tape.arr_val.size() != 3 ||
            !write_text_file(design_file, "{\"gestures\":" + serialize_json(tape) + "}")) {
            std::cerr << "missing controls: " << initial.error << " " << serialize_json(initial.items) << "\n";
            return 1;
        }
        o.design_path = design_file.u8string();
        const auto result = run_snapshot(o);
        auto value = [&](const char* name) {
            const auto* v = result.state.find(name);
            return v ? v->as_number(-1) : -1;
        };
        size_t nonzero = 0;
        if (!result.ok || result.events.arr_val.empty() || value("angle") != 70 || std::abs(value("amount") - 75) > 1 ||
            value("gain") < .70 || value("gain") > 1 ||
            !verify_png_file(std::filesystem::u8path(o.out_path), o.width, o.height, nonzero, err)) {
            std::cerr << "native input failed: " << result.error << " " << serialize_json(result.state) << " " << err << "\n";
            return 1;
        }
    }

    // Check an overlap and the exposed part of the back button at the
    // same physical coordinates on both native drawing paths.
    const std::string layers = R"JSON({"schema":"bsx.ui/1","id":"overlap","surfaces":[
      {"id":"canvas","title":"Canvas","anchor":"center","kind":"card","w":480,"h":330,"interactive":true,"children":[
      {"kind":"button","id":"below","label":"Behind","floating":true,"x":64,"y":52,"w":240,"h":100,"set_state":{"hit":"below"}},
      {"kind":"button","id":"above","label":"Above","floating":true,"x":130,"y":84,"w":240,"h":100,"set_state":{"hit":"above"}},
      {"kind":"chart","id":"bars","plot":"bars","samples":[20,50,45,65],"bind":"sample","markers":true,
       "hatched":true,"floating":true,"x":10,"y":194,"w":184,"h":96},
      {"kind":"chart","id":"donut","plot":"donut","samples":[50,50],"bind":"slice",
       "thickness":18,"floating":true,"x":212,"y":194,"w":96,"h":96},
      {"kind":"button","id":"next","icon":"plus","label":"Step","floating":true,"x":324,"y":218,"w":96,"h":32,
       "step_state":{"key":"page","by":1,"min":0,"max":1,"wrap":true},"toggle_state":"enabled","selected_when":"state.enabled"}
      ]}]})JSON";
    if (!write_text_file(cui_file,layers) ||
        !write_text_file(home_file, R"({"schema":"bsx.skin/1","player_page":)" + layers + "}")) return 1;
    for (auto mode : {SnapMode::Custom, SnapMode::Hub}) {
        SnapOptions o{};
        o.mode=mode; o.owner="demo_mod"; o.width=1600; o.height=900;
        o.panels_path=panels_file.u8string();
        if (mode==SnapMode::Custom) o.custom_ui_path=cui_file.u8string();
        else o.skin_path=home_file.u8string();
        o.design_path=design_file.u8string();
        o.out_path=(root / "overlap.png").u8string();
        if (!write_text_file(design_file,R"({"gestures":[{"target":"bars","from":[0.05,0.6],"to":[0.92,0.4]},
                {"target":"donut","from":[0.10,0.5]},{"target":"next"},{"target":"next"}]})")) return 1;
        const auto chart_result = run_snapshot(o);
        const auto& state = chart_result.state;
        if (!chart_result.ok || !state.find("slice") || state.find("slice")->as_number()!=1 ||
            !state.find("sample") || state.find("sample")->as_number()!=3 ||
            !state.find("enabled") || state.find("enabled")->as_bool() ||
            !state.find("page") || state.find("page")->as_number()!=0) {
            std::cerr << "chart selection or toggle failed " << chart_result.error << " " << serialize_json(state) << "\n";
            return 1;
        }
        for (const bool covered : {true,false}) {
            const auto click = covered ? R"({"gestures":[{"target":"below","from":[0.7,0.65]}]})"
                                       : R"({"gestures":[{"target":"below","from":[0.1,0.4]}]})";
            if (!write_text_file(design_file,click)) return 1;
            const auto result=run_snapshot(o);
            const auto* hit=result.state.find("hit");
            if (!result.ok || !hit || hit->str_val!=(covered ? "above" : "below")) {
                std::cerr << "wrong layer hit: " << result.error << " " << serialize_json(result.state) << "\n";
                return 1;
            }
        }
    }

    // A long reason after an approval stays inside the window, at any width, scale and script.
    {
        std::string why = "off: ";
        while (why.size() < 150) why += "param\xC3\xA8tre refus\xC3\xA9 ";
        struct NoticeCase { const char* language; int width, height, scale; };
        for (const auto& c : {NoticeCase{"FRE", 1280, 720, 100}, NoticeCase{"FRE", 640, 720, 100},
                              NoticeCase{"FRE", 640, 900, 175}, NoticeCase{"FRE", 1280, 1080, 175}, NoticeCase{"JPN", 640, 720, 150}}) {
            const size_t lang = locale_index_from_code(c.language);
            ApprovalNotice n;
            n.folder = "demo_mod";
            n.phase = ApprovalNotice::Phase::Inactive;
            n.text = tr_fmt(lang, StrId::NoticeApprovedInactive, {{"folder", n.folder}, {"state", why}});
            n.detail = tr_fmt(lang, StrId::NoticeApprovedRestart, {{"folder", n.folder}});
            SnapOptions o{};
            o.owner = "demo_mod"; o.language = c.language;
            o.width = c.width; o.height = c.height; o.ui_scale_pct = c.scale;
            o.panels_path = panels_file.u8string();
            o.approval_notices = {n};
            o.out_path = (root / ("notice-" + std::string(c.language) + "-" + std::to_string(c.width) + "-" + std::to_string(c.scale) + ".png")).u8string();
            const auto r = run_snapshot(o);
            std::array<double, 4> text{}, detail{};
            for (const auto& item : r.items.arr_val) {
                const auto* id = item.find("id");
                const auto* rect = item.find("rect");
                if (!id || !rect || rect->arr_val.size() != 4 || item.find("full")) continue; // "full": part of it was clipped
                auto* out = id->str_val == n.text ? &text : id->str_val == n.detail ? &detail : nullptr;
                if (out) for (size_t i = 0; i < 4; ++i) (*out)[i] = rect->arr_val[i].num_val;
            }
            const double line = 10.0 * r.scale; // less than one line of text
            if (!r.ok || std::abs(r.scale * 100 - c.scale) > 1 || text[2] <= 0 || detail[2] <= 0 || text[3] < 2 * line || detail[1] < text[1] + text[3] ||
                text[0] < r.window_rect[0] || text[0] + text[2] > r.window_rect[0] + r.window_rect[2] ||
                detail[0] + detail[2] > r.window_rect[0] + r.window_rect[2]) {
                std::cerr << "approval notice clipped: " << c.language << " " << c.width << " at " << c.scale << "% " << r.error << " "
                          << serialize_json(r.items) << "\n";
                return 1;
            }
        }
    }

    // A script that waits for approval, and the texts in Settings: nothing is cut off at the window's right edge,
    // and the plain buttons move to a new row when they don't fit. Settings can end below the fold, so only its first
    // texts count.
    for (const bool settings : {false, true}) {
        for (const char* language : {"ENG", "FRE", "JPN", "ARA"}) {
            for (const int width : {1280, 560}) {
                SnapOptions o{};
                o.owner = "demo_mod"; o.language = language;
                o.width = width; o.height = 1600; o.ui_scale_pct = 175;
                o.panels_path = panels_file.u8string();
                o.settings_tab = settings;
                if (!settings) {
                    bsx_lua_pending_approval_v2 pa{};
                    strcpy_s(pa.folder, "demo_mod");
                    strcpy_s(pa.name, "A demonstration script with a rather long name");
                    strcpy_s(pa.summary, "Approve script hash, Gameplay & World Changes, Live Game Reads");
                    pa.changes = 1;
                    pa.missing_caps_mask = BSX_LUA_CAP_SERVER_COMMANDS | BSX_LUA_CAP_SNAPSHOT_PROVIDER;
                    o.pending_approvals = {pa};
                }
                o.out_path = (root / (std::string(settings ? "settings-" : "approval-") + language + "-" + std::to_string(width) + ".png")).u8string();
                const auto r = run_snapshot(o);
                size_t texts = 0, buttons = 0;
                bool cut = false;
                for (const auto& item : r.items.arr_val) {
                    const auto* kind = item.find("kind");
                    if (!kind || (kind->str_val != "wrapped" && kind->str_val != "text_button")) continue;
                    ++(kind->str_val == "wrapped" ? texts : buttons);
                    const auto* rect = item.find("full") ? item.find("full") : item.find("rect");
                    cut = cut || rect->arr_val[0].num_val + rect->arr_val[2].num_val > r.window_rect[0] + r.window_rect[2];
                }
                if (!r.ok || cut || texts < (settings ? 2u : 3u) || buttons < (settings ? 1u : 2u)) {
                    std::cerr << (settings ? "settings" : "approval") << " text cut off: " << language << " " << width << " texts "
                              << texts << " buttons " << buttons << " " << r.error << " " << serialize_json(r.items) << "\n";
                    return 1;
                }
            }
        }
    }

    std::cout << "BSX_OVERLAY_SNAP_SELF_TEST_OK\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct ComGuard {
        bool active = false;
        ~ComGuard() { if (active) CoUninitialize(); }
    } com_guard{SUCCEEDED(com_hr)};

    SnapOptions opt{};
    auto fail_cli = [&](const std::string& msg) -> int {
        SnapResult r{};
        r.ok = false;
        r.mode = snap_mode_name(opt.mode);
        r.error = msg;
        print_snap_json(r);
        return 1;
    };

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        auto need_val = [&](std::string_view& val) -> bool {
            if (i + 1 >= argc) return false;
            val = argv[++i];
            return true;
        };
        std::string_view val;
        if (arg == "--panels") {
            if (!need_val(val)) return fail_cli("--panels requires a file path");
            opt.panels_path = std::string(val);
        } else if (arg == "--skin") {
            if (!need_val(val)) return fail_cli("--skin requires a file path");
            opt.skin_path = std::string(val);
        } else if (arg == "--custom-ui") {
            if (!need_val(val)) return fail_cli("--custom-ui requires a file path");
            opt.custom_ui_path = std::string(val);
        } else if (arg == "--owner") {
            if (!need_val(val)) return fail_cli("--owner requires a value");
            opt.owner = std::string(val);
        } else if (arg == "--mode") {
            if (!need_val(val)) return fail_cli("--mode requires hub|solo|custom");
            const std::string low = to_lower_ascii(val);
            if (low == "hub") opt.mode = SnapMode::Hub;
            else if (low == "solo") opt.mode = SnapMode::Solo;
            else if (low == "custom") opt.mode = SnapMode::Custom;
            else return fail_cli("invalid --mode (expected hub|solo|custom)");
        } else if (arg == "--active-panel") {
            if (!need_val(val)) return fail_cli("--active-panel requires a panel id");
            uint64_t pid = 0;
            if (!parse_u64_arg(val, pid)) return fail_cli("invalid --active-panel integer");
            opt.active_panel_id = pid;
        } else if (arg == "--asset-root") {
            if (!need_val(val)) return fail_cli("--asset-root requires a directory");
            opt.asset_root = std::string(val);
        } else if (arg == "--skins-dir") {
            if (!need_val(val)) return fail_cli("--skins-dir requires a directory");
            opt.skins_dir = std::string(val);
        } else if (arg == "--theme") {
            if (!need_val(val)) return fail_cli("--theme requires a value");
            opt.theme = parse_theme(val);
        } else if (arg == "--ui-scale") {
            if (!need_val(val)) return fail_cli("--ui-scale requires an integer");
            int sc = 100;
            if (!parse_int_arg(val, sc)) return fail_cli("invalid --ui-scale integer");
            opt.ui_scale_pct = sc;
        } else if (arg == "--overlay-alpha") {
            if (!need_val(val)) return fail_cli("--overlay-alpha requires an integer");
            int al = 96;
            if (!parse_int_arg(val, al)) return fail_cli("invalid --overlay-alpha integer");
            opt.overlay_alpha = std::clamp(al, 50, 100);
        } else if (arg == "--width") {
            if (!need_val(val)) return fail_cli("--width requires an integer");
            int w = 1280;
            if (!parse_int_arg(val, w)) return fail_cli("invalid --width integer");
            opt.width = w;
        } else if (arg == "--height") {
            if (!need_val(val)) return fail_cli("--height requires an integer");
            int h = 720;
            if (!parse_int_arg(val, h)) return fail_cli("invalid --height integer");
            opt.height = h;
        } else if (arg == "--bg") {
            if (!need_val(val)) return fail_cli("--bg requires transparent|dark|#RRGGBB|#RRGGBBAA");
            if (!parse_bg_arg(val, opt.clear_rgba)) return fail_cli("invalid --bg color");
        } else if (arg == "--language") {
            if (!need_val(val)) return fail_cli("--language requires a locale code");
            opt.language = std::string(val);
        } else if (arg == "--design") {
            if (!need_val(val)) return fail_cli("--design requires an input file");
            opt.design_path = std::string(val);
        } else if (arg == "--out") {
            if (!need_val(val)) return fail_cli("--out requires a PNG path");
            opt.out_path = std::string(val);
        } else if (arg == "--self-test") {
            if (!need_val(val)) return fail_cli("--self-test requires a scratch directory");
            opt.self_test_dir = std::string(val);
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: bsx-overlay-snap --panels <panels.json> [--skin <skin.json>] [--custom-ui <ui.json>]\n"
                         "       [--owner <owner>] [--mode hub|solo|custom] [--active-panel <id>]\n"
                         "       [--asset-root <dir>] [--skins-dir <dir>]\n"
                         "       [--theme crimson_dark|obsidian_gold|slate_neutral|high_contrast]\n"
                         "       [--ui-scale 100] [--width 1280] [--height 720] [--bg transparent|dark|#RRGGBB]\n"
                         "       [--language ENG] [--design inputs.json] --out <out.png>\n";
            return 0;
        } else {
            return fail_cli("unknown argument: " + std::string(arg));
        }
    }

    if (!opt.self_test_dir.empty()) {
        return run_self_test(opt.self_test_dir);
    }

    const SnapResult result = run_snapshot(opt);
    print_snap_json(result);
    return result.ok ? 0 : 1;
}
