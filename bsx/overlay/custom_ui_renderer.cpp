// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "custom_ui_renderer.hpp"
#include "bidi_arabic.hpp"
#include "ui_help.hpp"
#include "hotkey_capture.hpp"
#include "font_atlas.hpp"
#include "custom_ui_icons.hpp"
#include <bsx/lua_service.h>
#include <imgui_internal.h>
#include <Windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace bsx::overlay {

namespace {

using Microsoft::WRL::ComPtr;

constexpr float kPi = 3.14159265358979323846f;

// Define WIC GUIDs locally so BSX.Overlay never links windowscodecs.lib.
const GUID kClsidWicImagingFactory = {
    0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}
};
const GUID kGuidWicPixelFormat32bppRGBA = {
    0xf5c7ad2d, 0x6a8d, 0x43dd, {0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9}
};

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : static_cast<char>(c));
    }
    return out;
}

std::string shape_str(const char* s) {
    const auto shaped = shape_imgui_text(s);
    return std::string(shaped.c_str());
}

// Single-line fitting uses the active atlas and the same glyph advances as
// the game. CalcTextSizeA returns a UTF-8 character boundary in remaining.
void fit_caption(ImFont* font, std::string& caption, float& px, float width,
                 const std::string& mode, float scale) {
    if (mode.empty() || mode == "wrap" || caption.empty()) return;
    if (width <= 0) { caption.clear(); return; }
    for (char& c : caption) if (c == '\n' || c == '\r') c = ' ';
    if (mode == "clip") return;
    const auto measure = [&](const char* str) { return font->CalcTextSizeA(px, FLT_MAX, 0.f, str).x; };
    const float natural = measure(caption.c_str());
    if (natural <= width) return;
    if (mode == "shrink") {
        const float minimum = (std::min)(px, 11.f * scale);
        px = (std::max)(minimum, px * (width / natural));
        if (measure(caption.c_str()) <= width + .01f) return;
    }
    const char* dots = "...";
    const float remaining_width = width - measure(dots);
    const char* remaining = nullptr;
    if (remaining_width > 0) {
        font->CalcTextSizeA(px, remaining_width, 0.f, caption.c_str(), nullptr, &remaining);
    }
    caption.resize(remaining ? static_cast<size_t>(remaining - caption.c_str()) : 0);
    caption.append(dots);
}

float align_vertical(const UiStyleOverride& style) noexcept {
    return style.vertical_align == "top" ? 0.f : style.vertical_align == "bottom" ? 1.f : .5f;
}

float ease_out_cubic(float t) noexcept {
    const float c = std::clamp(t, 0.0f, 1.0f);
    const float inv = 1.0f - c;
    return 1.0f - inv * inv * inv;
}

UiColor lerp_color(const UiColor& a, const UiColor& b, float t) noexcept {
    const float k = std::clamp(t, 0.0f, 1.0f);
    return UiColor::rgba(
        a.r + (b.r - a.r) * k,
        a.g + (b.g - a.g) * k,
        a.b + (b.b - a.b) * k,
        a.a + (b.a - a.a) * k);
}

ImVec4 to_imvec4(const UiColor& c, float alpha_mul = 1.0f) noexcept {
    return ImVec4(std::clamp(c.r, 0.0f, 1.0f),
                  std::clamp(c.g, 0.0f, 1.0f),
                  std::clamp(c.b, 0.0f, 1.0f),
                  std::clamp(c.a * alpha_mul, 0.0f, 1.0f));
}

// Shade vertex colors along a linear gradient while preserving AA fringe alpha.
void shade_verts_linear_gradient(ImDrawList* dl, int vtx_start, int vtx_end,
                                 const ImVec2& p0, const ImVec2& p1,
                                 const UiColor& c0, const UiColor& c1,
                                 float alpha_mul) noexcept {
    if (!dl || vtx_end <= vtx_start) return;
    const float dx = p1.x - p0.x;
    const float dy = p1.y - p0.y;
    const float len_sq = dx * dx + dy * dy;
    if (len_sq < 1e-4f) return;
    const float inv_len_sq = 1.0f / len_sq;
    ImDrawVert* verts = dl->VtxBuffer.Data;
    for (int i = vtx_start; i < vtx_end; ++i) {
        const float px = verts[i].pos.x - p0.x;
        const float py = verts[i].pos.y - p0.y;
        const float t = std::clamp((px * dx + py * dy) * inv_len_sq, 0.0f, 1.0f);
        const UiColor g = lerp_color(c0, c1, t);
        const uint32_t orig_a = (verts[i].col >> 24) & 0xFFu;
        const float aa_factor = static_cast<float>(orig_a) / 255.0f;
        verts[i].col = g.to_u32(alpha_mul * aa_factor);
    }
}

void draw_gradient_rect_filled(ImDrawList* dl, const ImVec2& p0, const ImVec2& p1,
                               const UiColor& c0, const UiColor& c1,
                               float radius, bool horizontal, float alpha_mul) noexcept {
    if (!dl) return;
    const int vtx_start = dl->VtxBuffer.Size;
    dl->AddRectFilled(p0, p1, IM_COL32(255, 255, 255, 255), radius);
    const int vtx_end = dl->VtxBuffer.Size;
    const ImVec2 g1 = horizontal ? ImVec2(p1.x, p0.y) : ImVec2(p0.x, p1.y);
    shade_verts_linear_gradient(dl, vtx_start, vtx_end, p0, g1, c0, c1, alpha_mul);
}

void shade_box(ImDrawList* dl, int first, ImVec2 a, ImVec2 b, float angle,
               UiColor from, UiColor to, float alpha) {
    const float t = angle * kPi / 180.f;
    const float dx = std::cos(t), dy = std::sin(t);
    const float span = (std::abs(dx) * (b.x - a.x) + std::abs(dy) * (b.y - a.y)) * .5f;
    const ImVec2 c((a.x + b.x) * .5f, (a.y + b.y) * .5f);
    shade_verts_linear_gradient(dl, first, dl->VtxBuffer.Size,
        {c.x - dx * span, c.y - dy * span}, {c.x + dx * span, c.y + dy * span}, from, to, alpha);
}

// One clockwise contour controls the gradient, optional texture UVs and stroke.
// Split arcs at their midpoint so adjacent edge masks meet without overlapping.
void draw_box(ImDrawList* dl, ImVec2 a, ImVec2 b, const UiStyleOverride& st, float s,
              float radius, UiColor from, UiColor to, float alpha, UiColor border,
              float width, float default_angle, ImTextureID image = 0) {
    const float w = b.x - a.x, h = b.y - a.y;
    if (w <= 0 || h <= 0) return;
    const float limit = (std::min)(w, h) * .5f;
    std::array<ImVec2, 40> points{};
    std::array<int, 4> starts{};
    int count = 0;
    for (int i = 0; i < 4; ++i) {
        float r = st.corners ? (*st.corners)[i] * s : radius;
        if (st.edge == "pill") r = limit;
        if (st.edge == "square") r = 0;
        r = std::clamp(r, 0.f, limit);
        const int steps = r < .5f ? 0 : st.edge == "cut" ? 2 : 8;
        const float x = i == 0 || i == 3 ? a.x : b.x;
        const float y = i < 2 ? a.y : b.y;
        const float ox = x == a.x ? r : -r, oy = y == a.y ? r : -r;
        for (int j = 0; j <= steps; ++j) {
            ImVec2 p(x, y);
            if (steps == 2) {
                const float f = static_cast<float>(i % 2 ? 2 - j : j) * .5f;
                p = {x + ox * f, y + oy * (1.f - f)};
            } else if (steps > 2) {
                const float ang = kPi + (i + static_cast<float>(j) / steps) * kPi * .5f;
                p = {x + ox + std::cos(ang) * r, y + oy + std::sin(ang) * r};
            }
            if (!count || std::abs(p.x - points[count - 1].x) + std::abs(p.y - points[count - 1].y) > .01f)
                points[count++] = p;
            if (j == steps / 2) starts[i] = count - 1;
        }
    }
    if (count > 3 && std::abs(points[0].x - points[count-1].x) + std::abs(points[0].y - points[count-1].y) < .01f) --count;
    if (from.a > 0 || to.a > 0) {
        const int first = dl->VtxBuffer.Size;
        if (image) dl->PushTextureID(image);
        dl->AddConvexPolyFilled(points.data(), count, IM_COL32_WHITE);
        if (image) {
            for (int i = first; i < dl->VtxBuffer.Size; ++i) {
                auto& v = dl->VtxBuffer[i];
                v.uv = {std::clamp((v.pos.x - a.x) / w, 0.f, 1.f), std::clamp((v.pos.y - a.y) / h, 0.f, 1.f)};
            }
            dl->PopTextureID();
        }
        shade_box(dl, first, a, b, st.gradient_angle.value_or(default_angle), from, to, alpha);
    }
    if (width <= .05f || border.a <= 0 || st.border_edges.empty()) return;
    const auto ink = border.to_u32(alpha);
    if (st.stroke_style == "solid" && st.border_edges == "trbl") {
        dl->AddPolyline(points.data(), count, ink, ImDrawFlags_Closed, width);
        return;
    }
    const bool dotted = st.stroke_style == "dotted";
    const float pitch = (std::max)({(dotted ? 4.f : 10.f) * s, width * 2.5f, (w + h) / 200.f});
    float phase = 0.f;
    for (int edge = 0; edge < 4; ++edge) {
        if (st.border_edges.find("trbl"[edge]) == std::string::npos) continue;
        const int end = edge == 3 ? starts[0] + count : starts[edge + 1];
        for (int i = starts[edge]; i < end; ++i) {
            auto p = points[i % count], q = points[(i + 1) % count];
            if (st.stroke_style == "solid") { dl->AddLine(p, q, ink, width); continue; }
            const float dx = q.x - p.x, dy = q.y - p.y, len = std::sqrt(dx*dx + dy*dy);
            if (len <= .001f) continue;
            const auto at = [&](float k) { return ImVec2(p.x + dx*k/len, p.y + dy*k/len); };
            for (float j = -phase; j < len; j += pitch) {
                if (dotted) {
                    if (j >= 0.f) dl->AddCircleFilled(at(j), width * .5f, ink, 8);
                } else if (j + pitch * .6f > 0.f) {
                    dl->AddLine(at((std::max)(j,0.f)), at((std::min)(j + pitch * .6f,len)), ink, width);
                }
            }
            phase = std::fmod(phase + len, pitch);
        }
    }
}

void draw_soft_shadow(ImDrawList* dl, const ImVec2& p0, const ImVec2& p1,
                      float radius, float shadow_size, float shadow_alpha,
                      float alpha_mul) noexcept {
    if (!dl || shadow_size <= 0.5f || shadow_alpha <= 0.005f || alpha_mul <= 0.005f) return;
    constexpr int kRings = 5;
    for (int i = kRings; i >= 1; --i) {
        const float frac = static_cast<float>(i) / static_cast<float>(kRings);
        const float expand = shadow_size * frac;
        const float falloff = (1.0f - frac * 0.82f);
        const float ring_a = shadow_alpha * falloff * falloff * 0.36f * alpha_mul;
        if (ring_a <= 0.002f) continue;
        const uint32_t col = IM_COL32(0, 0, 0, static_cast<int>(std::clamp(ring_a, 0.0f, 1.0f) * 255.0f));
        dl->AddRectFilled(ImVec2(p0.x - expand, p0.y - expand * 0.65f + expand * 0.25f),
                          ImVec2(p1.x + expand, p1.y + expand * 1.15f),
                          col, radius + expand * 0.5f);
    }
}

void draw_nine_slice_image(ImDrawList* dl, ImTextureID tex, float tex_w, float tex_h,
                           const ImVec2& p0, const ImVec2& p1,
                           const UiNineSlice& ns, float alpha_mul) {
    if (!dl || !tex || tex_w <= 0.0f || tex_h <= 0.0f) return;
    const auto quads = compute_nine_slice_quads(p0.x, p0.y, p1.x, p1.y, tex_w, tex_h,
                                                ns.l, ns.t, ns.r, ns.b);
    const uint32_t tint = ns.tint.set ? ns.tint.to_u32(alpha_mul)
                                      : UiColor::rgba(1.0f, 1.0f, 1.0f, 1.0f).to_u32(alpha_mul);
    for (const auto& q : quads) {
        dl->AddImage(tex, ImVec2(q.x0, q.y0), ImVec2(q.x1, q.y1),
                     ImVec2(q.u0, q.v0), ImVec2(q.u1, q.v1), tint);
    }
}

void draw_annular_sector(ImDrawList* dl, const ImVec2& center,
                         float inner_r, float outer_r,
                         float a0_rad, float a1_rad,
                         uint32_t fill_col, uint32_t border_col, float border_w) noexcept {
    if (!dl || outer_r <= inner_r || a1_rad <= a0_rad) return;
    constexpr int kSteps = 18;
    const float da = (a1_rad - a0_rad) / static_cast<float>(kSteps);
    for (int i = 0; i < kSteps; ++i) {
        const float t0 = a0_rad + da * static_cast<float>(i);
        const float t1 = t0 + da;
        const float c0 = std::cos(t0), s0 = std::sin(t0);
        const float c1 = std::cos(t1), s1 = std::sin(t1);
        const ImVec2 pi0(center.x + c0 * inner_r, center.y + s0 * inner_r);
        const ImVec2 po0(center.x + c0 * outer_r, center.y + s0 * outer_r);
        const ImVec2 po1(center.x + c1 * outer_r, center.y + s1 * outer_r);
        const ImVec2 pi1(center.x + c1 * inner_r, center.y + s1 * inner_r);
        dl->AddQuadFilled(pi0, po0, po1, pi1, fill_col);
    }
    if (border_w > 0.1f && (border_col >> 24) != 0u) {
        dl->PathClear();
        dl->PathArcTo(center, outer_r, a0_rad, a1_rad, kSteps);
        dl->PathStroke(border_col, 0, border_w);
    }
}

void draw_gradient_arc(ImDrawList* dl, const ImVec2& center, float radius,
                       float start_rad, float end_rad, float thickness,
                       const UiColor& c0, const UiColor& c1, float alpha_mul) noexcept {
    if (!dl || radius <= 1.0f || std::fabs(end_rad - start_rad) < 1e-4f) return;
    const float sweep = end_rad - start_rad;
    const int steps = std::clamp(static_cast<int>(std::ceil(std::fabs(sweep) *
        std::sqrt(radius * 1.5f))), 2, 320);
    // A single continuous strip avoids the repeated antialias seam of a
    // series of independent short strokes, especially at high DPI.
    constexpr int lanes = 4;
    const float half = thickness * .5f, aa = (std::min)(half, .55f);
    const float offsets[lanes] = {-half-aa, -half+aa, half-aa, half+aa};
    const auto uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(18 * steps, lanes * (steps + 1));
    for (int i = 0; i <= steps; ++i) {
        const float frac = static_cast<float>(i) / steps;
        const float angle = start_rad + sweep*frac;
        const float dx = std::cos(angle), dy = std::sin(angle);
        const auto color = lerp_color(c0, c1, frac).to_u32(alpha_mul);
        const auto base = dl->_VtxCurrentIdx;
        for (int lane = 0; lane < lanes; ++lane) {
            const float rad = (std::max)(0.f, radius + offsets[lane]);
            const auto col = lane == 0 || lane == 3 ? color & ~IM_COL32_A_MASK : color;
            dl->PrimWriteVtx({center.x + dx*rad, center.y + dy*rad}, uv, col);
        }
        if (i > 0) for (int k = 0; k < lanes-1; ++k) {
            const auto a = static_cast<ImDrawIdx>(base + k - lanes), b = static_cast<ImDrawIdx>(base + k);
            dl->PrimWriteIdx(a); dl->PrimWriteIdx(b); dl->PrimWriteIdx(static_cast<ImDrawIdx>(b+1));
            dl->PrimWriteIdx(a); dl->PrimWriteIdx(static_cast<ImDrawIdx>(b+1)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(a+1));
        }
    }
}

std::string format_number_safe(std::string_view fmt, float value) {
    char buf[64]{};
    // Allow only safe numeric printf-style formats (no %s/%n/%p injection).
    if (!fmt.empty() && fmt.size() < 24 && fmt.find('%') != std::string_view::npos) {
        size_t percent_count = 0;
        bool valid_spec = true;
        bool saw_float_spec = false;
        for (size_t i = 0; i < fmt.size(); ++i) {
            if (fmt[i] != '%') continue;
            if (i + 1 < fmt.size() && fmt[i + 1] == '%') { ++i; continue; }
            ++percent_count;
            ++i;
            while (i < fmt.size() && (fmt[i] == '+' || fmt[i] == '-' || fmt[i] == ' ' || fmt[i] == '0')) ++i;
            while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') ++i;
            if (i < fmt.size() && fmt[i] == '.') {
                ++i;
                while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') ++i;
            }
            if (i < fmt.size() && (fmt[i] == 'f' || fmt[i] == 'g' || fmt[i] == 'F' || fmt[i] == 'G')) {
                saw_float_spec = true;
            } else {
                valid_spec = false;
                break;
            }
        }
        if (valid_spec && percent_count == 1 && saw_float_spec) {
            const std::string safe_fmt(fmt);
            std::snprintf(buf, sizeof buf, safe_fmt.c_str(), static_cast<double>(value));
            return buf;
        }
    }
    std::snprintf(buf, sizeof buf, "%.2f", static_cast<double>(value));
    return buf;
}

std::string format_meter_value(std::string_view fmt, float value, float lo, float hi) {
    // A unit interval with an explicit percent suffix is a normalized ratio.
    if (lo == 0.f && hi == 1.f && fmt.find("%%") != std::string_view::npos) value *= 100.f;
    return format_number_safe(fmt, value);
}

std::string color_to_hex_rgba(const float col[4]) {
    auto b = [](float f) -> unsigned {
        return static_cast<unsigned>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f));
    };
    char buf[16]{};
    std::snprintf(buf, sizeof buf, "#%02X%02X%02X%02X", b(col[0]), b(col[1]), b(col[2]), b(col[3]));
    return buf;
}

bool contains_ci_local(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (hay.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            unsigned char a = static_cast<unsigned char>(hay[i + j]);
            unsigned char b = static_cast<unsigned char>(needle[j]);
            if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a + 32);
            if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b + 32);
            if (a != b) { ok = false; break; }
        }
        if (ok) return true;
    }
    return false;
}

void split_listbox_entry(std::string_view raw, std::string& out_cat, std::string& out_label) {
    out_cat.clear();
    out_label.clear();
    size_t sep = raw.find('\x1F');
    if (sep == std::string_view::npos) sep = raw.find('|');
    if (sep != std::string_view::npos && sep > 0 && sep + 1 < raw.size()) {
        out_cat.assign(raw.substr(0, sep));
        out_label.assign(raw.substr(sep + 1));
    } else {
        out_label.assign(raw);
    }
}

CustomUiTextureRef resolve_skin_texture(const SkinRenderEnv& env,
                                        std::string_view owner,
                                        std::string_view rel_path) {
    if (!env.resolve_texture || env.skins_dir.empty() || owner.empty() || rel_path.empty()) return {};
    std::filesystem::path resolved;
    if (!resolve_skin_asset_path(env.skins_dir, owner, rel_path, resolved)) return {};
    const std::string u8 = resolved.u8string();
    return env.resolve_texture(env.user, u8.c_str());
}

void compute_deco_bounds(const UiSkinDecoration& d,
                         ImVec2 bounds_min, ImVec2 bounds_max,
                         float scale,
                         ImVec2& out_p0, ImVec2& out_p1) noexcept {
    const float s = (std::isfinite(scale) && scale > 0.1f) ? scale : 1.0f;
    const float bw = (std::max)(0.0f, bounds_max.x - bounds_min.x);
    const float bh = (std::max)(0.0f, bounds_max.y - bounds_min.y);
    const float dw = d.w > 0.0f ? (d.w * s) : (d.radius > 0.0f ? (d.radius * 2.0f * s) : 0.0f);
    const float dh = d.h > 0.0f ? (d.h * s) : (d.radius > 0.0f ? (d.radius * 2.0f * s) : 0.0f);

    float bx = bounds_min.x;
    float by = bounds_min.y;
    switch (d.anchor) {
    case UiAnchor::TopLeft:
        bx = bounds_min.x; by = bounds_min.y; break;
    case UiAnchor::TopCenter:
        bx = bounds_min.x + (bw - dw) * 0.5f; by = bounds_min.y; break;
    case UiAnchor::TopRight:
        bx = bounds_max.x - dw; by = bounds_min.y; break;
    case UiAnchor::CenterLeft:
        bx = bounds_min.x; by = bounds_min.y + (bh - dh) * 0.5f; break;
    case UiAnchor::Center:
        bx = bounds_min.x + (bw - dw) * 0.5f; by = bounds_min.y + (bh - dh) * 0.5f; break;
    case UiAnchor::CenterRight:
        bx = bounds_max.x - dw; by = bounds_min.y + (bh - dh) * 0.5f; break;
    case UiAnchor::BottomLeft:
        bx = bounds_min.x; by = bounds_max.y - dh; break;
    case UiAnchor::BottomCenter:
        bx = bounds_min.x + (bw - dw) * 0.5f; by = bounds_max.y - dh; break;
    case UiAnchor::BottomRight:
        bx = bounds_max.x - dw; by = bounds_max.y - dh; break;
    }
    out_p0 = ImVec2(bx + d.x * s, by + d.y * s);
    out_p1 = ImVec2(out_p0.x + dw, out_p0.y + dh);
}

void draw_crosshair_primitive(ImDrawList* dl, ImVec2 center, float arm, float thick,
                              uint32_t col, uint32_t outline_col, bool has_outline, float scale) noexcept {
    if (!dl) return;
    const float s = (std::isfinite(scale) && scale > 0.1f) ? scale : 1.0f;
    const float a = (std::max)(4.0f * s, arm);
    const float gap = (std::max)(2.0f * s, a * 0.28f);
    const float t = (std::max)(1.0f, thick);
    auto stroke_arm = [&](ImVec2 q0, ImVec2 q1) {
        if (has_outline) dl->AddLine(q0, q1, outline_col, t + 2.0f * s);
        dl->AddLine(q0, q1, col, t);
    };
    stroke_arm(ImVec2(center.x - a, center.y), ImVec2(center.x - gap, center.y));
    stroke_arm(ImVec2(center.x + gap, center.y), ImVec2(center.x + a, center.y));
    stroke_arm(ImVec2(center.x, center.y - a), ImVec2(center.x, center.y - gap));
    stroke_arm(ImVec2(center.x, center.y + gap), ImVec2(center.x, center.y + a));
    const float dot_r = (std::max)(1.2f * s, t * 0.65f);
    if (has_outline) dl->AddCircleFilled(center, dot_r + 1.0f * s, outline_col, 12);
    dl->AddCircleFilled(center, dot_r, col, 12);
}

} // namespace

void draw_fitted_image(ImDrawList* dl,
                       const CustomUiTextureRef& tex,
                       ImVec2 p0, ImVec2 p1,
                       UiImageFit fit,
                       uint32_t tint_col,
                       float rounding) {
    if (!dl || tex.id == 0) return;
    const float dst_w = p1.x - p0.x;
    const float dst_h = p1.y - p0.y;
    if (dst_w <= 0.5f || dst_h <= 0.5f) return;
    const float tex_w = tex.width > 0.5f ? tex.width : dst_w;
    const float tex_h = tex.height > 0.5f ? tex.height : dst_h;

    auto emit = [&](ImVec2 q0, ImVec2 q1, ImVec2 uv0, ImVec2 uv1) {
        if (rounding > 0.5f) {
            dl->AddImageRounded(tex.id, q0, q1, uv0, uv1, tint_col, rounding);
        } else {
            dl->AddImage(tex.id, q0, q1, uv0, uv1, tint_col);
        }
    };

    switch (fit) {
    case UiImageFit::Stretch:
        emit(p0, p1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f));
        break;
    case UiImageFit::Cover: {
        const float dst_ar = dst_w / dst_h;
        const float tex_ar = tex_w / tex_h;
        ImVec2 uv0(0.0f, 0.0f), uv1(1.0f, 1.0f);
        if (tex_ar > dst_ar) {
            const float vis = std::clamp(dst_ar / tex_ar, 0.01f, 1.0f);
            const float pad = (1.0f - vis) * 0.5f;
            uv0.x = pad;
            uv1.x = 1.0f - pad;
        } else if (dst_ar > tex_ar) {
            const float vis = std::clamp(tex_ar / dst_ar, 0.01f, 1.0f);
            const float pad = (1.0f - vis) * 0.5f;
            uv0.y = pad;
            uv1.y = 1.0f - pad;
        }
        emit(p0, p1, uv0, uv1);
        break;
    }
    case UiImageFit::Contain: {
        const float scale = (std::min)(dst_w / tex_w, dst_h / tex_h);
        const float rw = tex_w * scale;
        const float rh = tex_h * scale;
        const ImVec2 q0(p0.x + (dst_w - rw) * 0.5f, p0.y + (dst_h - rh) * 0.5f);
        const ImVec2 q1(q0.x + rw, q0.y + rh);
        emit(q0, q1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f));
        break;
    }
    case UiImageFit::Tile: {
        const float tw = (std::max)(8.0f, tex_w);
        const float th = (std::max)(8.0f, tex_h);
        const int cols = (std::min)(64, static_cast<int>(std::ceil(dst_w / tw)));
        const int rows = (std::min)(64, static_cast<int>(std::ceil(dst_h / th)));
        dl->PushClipRect(p0, p1, true);
        for (int r = 0; r < rows; ++r) {
            const float y0 = p0.y + static_cast<float>(r) * th;
            const float y1 = (std::min)(p1.y, y0 + th);
            const float v1 = (y1 - y0) / th;
            for (int c = 0; c < cols; ++c) {
                const float x0 = p0.x + static_cast<float>(c) * tw;
                const float x1 = (std::min)(p1.x, x0 + tw);
                const float u1 = (x1 - x0) / tw;
                dl->AddImage(tex.id, ImVec2(x0, y0), ImVec2(x1, y1),
                             ImVec2(0.0f, 0.0f), ImVec2(u1, v1), tint_col);
            }
        }
        dl->PopClipRect();
        break;
    }
    }
}

void draw_skin_backdrop(ImDrawList* dl,
                        const UiSkin& skin,
                        const SkinRenderEnv& env,
                        ImVec2 p0, ImVec2 p1,
                        float rounding) {
    if (!dl || !skin.enabled || p1.x <= p0.x + 1.0f || p1.y <= p0.y + 1.0f) return;
    const float op = std::clamp(skin.window.bg_opacity.value_or(1.0f), 0.0f, 1.0f);
    if (op <= 0.002f) return;

    if (!skin.window.bg_image.empty()) {
        const CustomUiTextureRef tex = resolve_skin_texture(env, skin.owner, skin.window.bg_image);
        if (tex.id != 0) {
            const UiColor tint_c = skin.window.bg_tint.set
                ? skin.window.bg_tint
                : UiColor::rgba(1.0f, 1.0f, 1.0f, 1.0f);
            draw_fitted_image(dl, tex, p0, p1, skin.window.bg_fit, tint_c.to_u32(op), rounding);
        }
    }
    if (skin.window.nine_slice.active) {
        const CustomUiTextureRef ns_tex = resolve_skin_texture(env, skin.owner, skin.window.nine_slice.image);
        if (ns_tex.id != 0) {
            draw_nine_slice_image(dl, ns_tex.id, ns_tex.width, ns_tex.height,
                                  p0, p1, skin.window.nine_slice, op);
        }
    }
}

bool draw_skin_header_image(const UiSkin& skin,
                            const SkinRenderEnv& env,
                            float avail_w) {
    if (!skin.enabled || skin.window.header_image.empty()) return false;
    const CustomUiTextureRef tex = resolve_skin_texture(env, skin.owner, skin.window.header_image);
    if (tex.id == 0) return false;
    const float s = (std::isfinite(env.ui_scale) && env.ui_scale > 0.1f) ? env.ui_scale : 1.0f;
    const float w = avail_w > 1.0f ? avail_w : (std::max)(32.0f, ImGui::GetContentRegionAvail().x);
    const float h = std::clamp(skin.window.header_height.value_or(48.0f), 16.0f, 160.0f) * s;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    const float rad = skin.style.radius.value_or(0.0f) * s;
    draw_fitted_image(ImGui::GetWindowDrawList(), tex, p0, p1, UiImageFit::Cover,
                      IM_COL32(255, 255, 255, 255), rad);
    ImGui::Dummy(ImVec2(w, h));
    return true;
}

void draw_skin_decorations(ImDrawList* dl,
                           const UiSkin& skin,
                           UiSkinDecoLayer layer,
                           const SkinRenderEnv& env,
                           ImVec2 bounds_min, ImVec2 bounds_max) {
    if (!dl || !skin.enabled || skin.decorations.empty()) return;
    if (bounds_max.x <= bounds_min.x + 1.0f || bounds_max.y <= bounds_min.y + 1.0f) return;
    const float s = (std::isfinite(env.ui_scale) && env.ui_scale > 0.1f) ? env.ui_scale : 1.0f;
    const bool clip = (layer != UiSkinDecoLayer::Hud);
    if (clip) dl->PushClipRect(bounds_min, bounds_max, true);

    for (const auto& d : skin.decorations) {
        if (d.layer != layer) continue;
        if (env.menu_open && !d.visible_in_menu) continue;
        if (!env.menu_open && !d.visible_in_gameplay) continue;
        const float alpha = std::clamp(d.opacity, 0.0f, 1.0f);
        if (alpha <= 0.002f) continue;

        ImVec2 p0, p1;
        compute_deco_bounds(d, bounds_min, bounds_max, s, p0, p1);
        if (env.inspect) env.inspect("art", "", d.id.c_str(), p0, p1);
        const ImVec2 center((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
        const float dw = p1.x - p0.x;
        const float dh = p1.y - p0.y;
        const UiColor white = UiColor::rgba(1.0f, 1.0f, 1.0f, 1.0f);

        switch (d.kind) {
        case UiSkinDecoKind::Image: {
            const CustomUiTextureRef tex = resolve_skin_texture(env, skin.owner, d.image);
            if (tex.id != 0) {
                const UiColor tint = d.color.set ? d.color : white;
                draw_fitted_image(dl, tex, p0, p1, d.fit, tint.to_u32(alpha), d.radius * s);
            }
            break;
        }
        case UiSkinDecoKind::NineSlice: {
            UiNineSlice ns = d.nine_slice;
            if (ns.image.empty()) ns.image = d.image;
            const CustomUiTextureRef tex = resolve_skin_texture(env, skin.owner, ns.image);
            if (tex.id != 0) {
                if (!ns.tint.set && d.color.set) ns.tint = d.color;
                draw_nine_slice_image(dl, tex.id, tex.width, tex.height, p0, p1, ns, alpha);
            }
            break;
        }
        case UiSkinDecoKind::Rect: {
            const float rad = d.radius * s;
            if (d.color.set) {
                dl->AddRectFilled(p0, p1, d.color.to_u32(alpha), rad);
            }
            if (d.border_color.set && d.border_width > 0.05f) {
                dl->AddRect(p0, p1, d.border_color.to_u32(alpha), rad, 0, d.border_width * s);
            }
            break;
        }
        case UiSkinDecoKind::Line: {
            const UiColor col = d.color.set ? d.color : (d.border_color.set ? d.border_color : white);
            dl->AddLine(p0, p1, col.to_u32(alpha), (std::max)(1.0f, d.border_width * s));
            break;
        }
        case UiSkinDecoKind::Circle: {
            const float r = d.radius > 0.0f ? (d.radius * s) : ((std::min)(dw, dh) * 0.5f);
            if (r > 0.5f) {
                if (d.color.set) dl->AddCircleFilled(center, r, d.color.to_u32(alpha), 40);
                if (d.border_color.set && d.border_width > 0.05f) {
                    dl->AddCircle(center, r, d.border_color.to_u32(alpha), 40, d.border_width * s);
                }
            }
            break;
        }
        case UiSkinDecoKind::Arc: {
            const float r = d.radius > 0.0f ? (d.radius * s) : ((std::min)(dw, dh) * 0.5f);
            if (r > 0.5f) {
                const UiColor col = d.color.set ? d.color : (d.border_color.set ? d.border_color : white);
                dl->PathClear();
                dl->PathArcTo(center, r, d.start_angle * (kPi / 180.0f), d.end_angle * (kPi / 180.0f), 32);
                dl->PathStroke(col.to_u32(alpha), 0, (std::max)(1.0f, d.border_width * s));
            }
            break;
        }
        case UiSkinDecoKind::Crosshair: {
            const float arm = d.radius > 0.0f ? (d.radius * s) : ((std::min)(dw, dh) * 0.5f);
            const UiColor col = d.color.set ? d.color : white;
            draw_crosshair_primitive(dl, center, arm, (std::max)(1.0f, d.border_width * s),
                                     col.to_u32(alpha),
                                     d.border_color.set ? d.border_color.to_u32(alpha) : 0u,
                                     d.border_color.set, s);
            break;
        }
        case UiSkinDecoKind::Text: {
            if (!d.text.empty()) {
                ImFont* font = ImGui::GetFont();
                const float px = std::clamp(d.font_size, 8.0f, 128.0f) * s;
                const UiColor col = d.color.set ? d.color : white;
                const std::string shaped = shape_str(d.text.c_str());
                if (d.border_color.set) {
                    dl->AddText(font, px, ImVec2(p0.x + 1.0f, p0.y + 1.0f),
                                d.border_color.to_u32(alpha), shaped.c_str());
                }
                dl->AddText(font, px, p0, col.to_u32(alpha), shaped.c_str());
            }
            break;
        }
        }
    }

    if (clip) dl->PopClipRect();
}

void draw_all_skin_hud_decorations(ImDrawList* dl,
                                   const UiSkinStore& store,
                                   const SkinRenderEnv& env,
                                   float viewport_w, float viewport_h) {
    if (!dl || viewport_w <= 1.0f || viewport_h <= 1.0f) return;
    const auto skins = store.snapshot_all();
    const ImVec2 bmin(0.0f, 0.0f);
    const ImVec2 bmax(viewport_w, viewport_h);
    for (const auto& skin : skins) {
        if (!skin || !skin->enabled) continue;
        draw_skin_decorations(dl, *skin, UiSkinDecoLayer::Hud, env, bmin, bmax);
    }
}

int builtin_custom_font_slot(std::string_view name) noexcept {
    const std::string low = to_lower_ascii(name);
    if (low.empty() || low == "default") return BSX_LUA_FONT_DEFAULT;
    if (low == "sans") return BSX_LUA_FONT_SANS;
    if (low == "bold") return BSX_LUA_FONT_BOLD;
    if (low == "impact") return BSX_LUA_FONT_IMPACT;
    if (low == "serif") return BSX_LUA_FONT_SERIF;
    if (low == "mono" || low == "monospace") return BSX_LUA_FONT_MONO;
    if (low == "condensed") return BSX_LUA_FONT_CONDENSED;
    if (low == "black") return BSX_LUA_FONT_BLACK;
    if (low == "fantasy") return BSX_LUA_FONT_FANTASY;
    if (low == "cinematic") return BSX_LUA_FONT_CINEMATIC;
    if (low == "gothic") return BSX_LUA_FONT_GOTHIC;
    if (low == "tactical") return BSX_LUA_FONT_TACTICAL;
    if (low == "display") return BSX_LUA_FONT_DISPLAY;
    if (low == "medieval") return BSX_LUA_FONT_MEDIEVAL;
    if (low == "wide") return BSX_LUA_FONT_WIDE;
    if (low == "clean") return BSX_LUA_FONT_CLEAN;
    if (low == "custom") return BSX_LUA_FONT_CUSTOM;
    return -1;
}

namespace {

bool verify_image_magic_bytes(const uint8_t* hdr, size_t n, std::string_view lower_ext) noexcept {
    if (lower_ext == ".png") {
        static constexpr uint8_t kPng[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
        return n >= 8 && std::memcmp(hdr, kPng, 8) == 0;
    }
    if (lower_ext == ".jpg" || lower_ext == ".jpeg") {
        return n >= 3 && hdr[0] == 0xFF && hdr[1] == 0xD8 && hdr[2] == 0xFF;
    }
    if (lower_ext == ".bmp") {
        return n >= 2 && hdr[0] == 'B' && hdr[1] == 'M';
    }
    if (lower_ext == ".webp") {
        return n >= 12 &&
            hdr[0] == 'R' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == 'F' &&
            hdr[8] == 'W' && hdr[9] == 'E' && hdr[10] == 'B' && hdr[11] == 'P';
    }
    return false;
}

} // namespace

bool decode_image_rgba_wic(const std::filesystem::path& file_path,
                           uint32_t& out_width,
                           uint32_t& out_height,
                           std::vector<uint8_t>& out_rgba,
                           std::string* out_err) {
    out_width = 0;
    out_height = 0;
    out_rgba.clear();
    if (file_path.empty()) {
        if (out_err) *out_err = "empty image path";
        return false;
    }
    if (is_reparse_point_path(file_path)) {
        if (out_err) *out_err = "image file cannot be a symlink or reparse point";
        return false;
    }
    const std::string ext = to_lower_ascii(file_path.extension().u8string());
    if (!is_allowed_image_extension(ext)) {
        if (out_err) *out_err = "unsupported image extension";
        return false;
    }
    {
        HANDLE h = CreateFileW(file_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            if (out_err) *out_err = "image path must refer to a regular file";
            return false;
        }
        struct HandleGuard {
            HANDLE handle = INVALID_HANDLE_VALUE;
            ~HandleGuard() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
        } hg{h};
        BY_HANDLE_FILE_INFORMATION fi{};
        if (!GetFileInformationByHandle(h, &fi) ||
            (fi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
            if (out_err) *out_err = "image path must refer to a regular non-reparse file";
            return false;
        }
        const uint64_t sz = (static_cast<uint64_t>(fi.nFileSizeHigh) << 32) | fi.nFileSizeLow;
        if (sz == 0 || sz > kMaxAssetFileBytes) {
            if (out_err) *out_err = "image file is empty or exceeds 8 MiB limit";
            return false;
        }
        uint8_t hdr[12]{};
        DWORD got = 0;
        if (!ReadFile(h, hdr, sizeof(hdr), &got, nullptr) ||
            !verify_image_magic_bytes(hdr, static_cast<size_t>(got), ext)) {
            if (out_err) *out_err = "image file header does not match its extension";
            return false;
        }
    }

    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool did_init = SUCCEEDED(com_hr);
    if (FAILED(com_hr) && com_hr != RPC_E_CHANGED_MODE) {
        if (out_err) *out_err = "COM initialization failed";
        return false;
    }
    struct ComGuard {
        bool active = false;
        ~ComGuard() { if (active) CoUninitialize(); }
    } com_guard{did_init};

    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(kClsidWicImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IWICImagingFactory),
                                  reinterpret_cast<void**>(factory.GetAddressOf()));
    if (FAILED(hr) || !factory) {
        if (out_err) *out_err = "WIC imaging factory unavailable";
        return false;
    }

    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromFilename(file_path.c_str(), nullptr, GENERIC_READ,
                                            WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder) {
        if (out_err) *out_err = "failed to decode image file";
        return false;
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr) || !frame) {
        if (out_err) *out_err = "failed to read image frame";
        return false;
    }

    UINT w = 0, h = 0;
    hr = frame->GetSize(&w, &h);
    if (FAILED(hr) || w == 0 || h == 0 ||
        w > BSX_CUSTOM_UI_MAX_TEXTURE_DIM || h > BSX_CUSTOM_UI_MAX_TEXTURE_DIM) {
        if (out_err) *out_err = "image dimensions out of bounds (max 2048x2048)";
        return false;
    }

    ComPtr<IWICFormatConverter> conv;
    hr = factory->CreateFormatConverter(&conv);
    if (FAILED(hr) || !conv) {
        if (out_err) *out_err = "failed to create WIC format converter";
        return false;
    }

    hr = conv->Initialize(frame.Get(), kGuidWicPixelFormat32bppRGBA,
                          WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) {
        if (out_err) *out_err = "failed to convert image to 32bpp RGBA";
        return false;
    }

    const UINT stride = w * 4u;
    const size_t total = static_cast<size_t>(stride) * static_cast<size_t>(h);
    out_rgba.resize(total);
    hr = conv->CopyPixels(nullptr, stride, static_cast<UINT>(total), out_rgba.data());
    if (FAILED(hr)) {
        out_rgba.clear();
        if (out_err) *out_err = "failed to copy RGBA image pixels";
        return false;
    }
    out_width = static_cast<uint32_t>(w);
    out_height = static_cast<uint32_t>(h);
    return true;
}

struct CustomUiRenderer::RenderCtx {
    CustomUiStore& store;
    const CustomUiRenderEnv& env;
    const CustomUiRenderDoc* rdoc = nullptr;
    const UiSurface* surface = nullptr;
    float alpha = 1.0f;
    float scale = 1.0f;
    bool surface_interactive = true;

    CustomUiTextureRef resolve_asset_texture(const std::string& rel_path) const {
        if (!env.resolve_texture || !rdoc || !rdoc->doc || rel_path.empty()) return {};
        std::filesystem::path resolved;
        if (env.skins_dir) {
            if (!resolve_skin_asset_path(*env.skins_dir, rdoc->doc->owner, rel_path, resolved)) return {};
        } else if (!resolve_confined_asset_path(rdoc->doc->asset_root, rel_path, AssetKind::Image, resolved)) {
            return {};
        }
        const std::string u8 = resolved.u8string();
        return env.resolve_texture(env.user, u8.c_str());
    }

    ImFont* resolve_theme_font(const std::string& font_name) const {
        if (!env.resolve_font || !rdoc || !rdoc->doc || font_name.empty()) return nullptr;
        const std::string doc_key = rdoc->doc->owner + "/" + rdoc->doc->doc_id + ":" + font_name;
        if (ImFont* f = env.resolve_font(env.user, doc_key.c_str())) return f;
        return env.resolve_font(env.user, font_name.c_str());
    }

    std::string node_key(const std::string& nid) const {
        return rdoc->doc->owner + "|" + rdoc->doc->doc_id + "|" + surface->id + "|" + nid;
    }

    bool read_widget(const std::string& spec, BoundWidgetSnapshot& out) const {
        if (!env.read_bound_widget || spec.empty() || !rdoc || !rdoc->doc) return false;
        return env.read_bound_widget(env.user, rdoc->doc->owner.c_str(), spec.c_str(), out);
    }

    bool write_widget(const std::string& spec, const BoundWidgetWrite& write) const {
        if (!env.write_bound_widget || spec.empty() || !rdoc || !rdoc->doc) return false;
        return env.write_bound_widget(env.user, rdoc->doc->owner.c_str(), spec.c_str(), write);
    }
};

void CustomUiRenderer::reset_runtime_state() noexcept {
    surface_enter_t_.clear();
    surface_was_visible_.clear();
    anim_t_.clear();
    active_tabs_.clear();
    section_open_.clear();
    input_buffers_.clear();
    input_synced_.clear();
    listbox_filters_.clear();
    listbox_cat_idx_.clear();
    capturing_hotkey_key_.clear();
    dragging_surface_ = false;
    dragging_surface_key_.clear();
}

float CustomUiRenderer::step_anim(const std::string& key, float target, float speed, float dt) {
    auto it = anim_t_.find(key);
    if (it == anim_t_.end()) {
        anim_t_[key] = target;
        return target;
    }
    const float k = 1.0f - std::exp(-speed * std::clamp(dt, 0.001f, 0.1f));
    it->second += (target - it->second) * k;
    if (std::fabs(it->second - target) < 0.002f) it->second = target;
    return it->second;
}

void CustomUiRenderer::render_page(CustomUiStore& store, const CustomUiRenderEnv& env) {
    const auto docs = store.snapshot_for_render();
    if (docs.empty() || docs.front().doc->surfaces.empty()) return;
    const auto& rdoc = docs.front();
    const auto& surface = rdoc.doc->surfaces.front();
    const auto theme = merge_ui_style(rdoc.doc->theme, surface.style);
    const float s = env.ui_scale;
    RenderCtx ctx{store, env, &rdoc, &surface, 1.0f, s, env.interactive_allowed && surface.interactive};
    ImGui::PushID(rdoc.doc->owner.c_str());
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme.spacing * s, theme.spacing * s});
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text, 1.0f));
    // A page is sized by its host. Use its own paper and padding so that
    // changing a light page inside a dark hub never puts dark text on the hub.
    auto* dl = ImGui::GetWindowDrawList();
    const auto p0 = ImGui::GetCursorScreenPos();
    const float w = (std::max)(16.f, ImGui::GetContentRegionAvail().x);
    const float pad = (std::min)(theme.padding * s, (w - 16.f) * .5f);
    ImDrawListSplitter layers;
    layers.Split(dl, 2);
    layers.SetCurrentChannel(dl, 1);
    ImGui::SetCursorScreenPos({p0.x + pad, p0.y + pad});
    ImGui::BeginGroup();
    if (!ctx.surface_interactive) ImGui::BeginDisabled();
    render_layers(ctx, theme, w - pad * 2);
    if (!ctx.surface_interactive) ImGui::EndDisabled();
    ImGui::EndGroup();
    const float height = (std::max)(24.f * s, ImGui::GetItemRectMax().y - p0.y + pad);
    const ImVec2 p1{p0.x + w, p0.y + height};
    layers.SetCurrentChannel(dl, 0);
    if (surface.kind != UiSurfaceKind::Radial) {
        const auto texture = theme.nine_slice.active
            ? ctx.resolve_asset_texture(theme.nine_slice.image) : CustomUiTextureRef{};
        if (texture.id) {
            draw_nine_slice_image(dl, texture.id, texture.width, texture.height, p0, p1, theme.nine_slice, 1.f);
        } else {
            const bool horizontal = surface.style.bg_gradient_dir.value_or("vertical") == "horizontal";
            draw_box(dl, p0, p1, surface.style, s, theme.radius * s, theme.bg, theme.bg_gradient_end,
                     1.f, theme.border, theme.border_width * s, horizontal ? 0.f : 90.f);
        }
    }
    layers.Merge(dl);
    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy({w, height});
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

void CustomUiRenderer::render(CustomUiStore& store, const CustomUiRenderEnv& env) {
    const auto docs = store.snapshot_for_render();
    if (docs.empty()) {
        capturing_hotkey_key_.clear();
        return;
    }
    const float safe_scale = (std::isfinite(env.ui_scale) && env.ui_scale > 0.1f) ? env.ui_scale : 1.0f;
    RenderCtx rctx{store, env, nullptr, nullptr, 1.0f, safe_scale, true};

    for (const auto& rdoc : docs) {
        if (!rdoc.doc) continue;
        rctx.rdoc = &rdoc;
        for (const auto& surf : rdoc.doc->surfaces) {
            const std::string skey = rdoc.doc->owner + "|" + rdoc.doc->doc_id + "|" + surf.id;
            const auto vit = rdoc.surface_visible.find(surf.id);
            const bool explicit_vis = vit != rdoc.surface_visible.end() ? vit->second : surf.default_visible;
            const bool cond_vis = eval_ui_condition(surf.visible_when, rdoc.state, true);
            const bool vis_now = explicit_vis && cond_vis;
            if (!vis_now) {
                surface_was_visible_[skey] = false;
                surface_enter_t_[skey] = 0.0f;
                continue;
            }
            const bool was_vis = surface_was_visible_[skey];
            if (!was_vis) {
                surface_was_visible_[skey] = true;
                surface_enter_t_[skey] = (surf.animation.enter == UiEnterAnim::None ||
                                          surf.animation.duration_ms <= 1.0f) ? 1.0f : 0.0f;
            }
            rctx.surface = &surf;
            render_surface(rctx, rdoc, surf);
        }
    }
}

void CustomUiRenderer::render_surface(RenderCtx& rctx, const CustomUiRenderDoc& rdoc, const UiSurface& surf) {
    const std::string skey = rdoc.doc->owner + "|" + rdoc.doc->doc_id + "|" + surf.id;
    const float dur_sec = (std::max)(0.001f, surf.animation.duration_ms / 1000.0f);
    float& raw_t = surface_enter_t_[skey];
    if (raw_t < 1.0f) {
        raw_t = (std::min)(1.0f, raw_t + std::clamp(rctx.env.dt, 0.001f, 0.1f) / dur_sec);
    }
    const float eased = ease_out_cubic(raw_t);
    const UiTheme theme = merge_ui_style(rdoc.doc->theme, surf.style);
    const float opacity = surf.style.opacity.value_or(1.0f);
    const float anim_alpha = (surf.animation.enter == UiEnterAnim::None) ? 1.0f : eased;
    rctx.alpha = std::clamp(opacity * anim_alpha, 0.0f, 1.0f);
    rctx.surface_interactive = surf.interactive && rctx.env.interactive_allowed;

    // Width and height fractions refer to physical viewport pixels. Anchor
    // resolution below scales logical pixels, so undo that factor exactly once.
    const float base_w = surf.w_pct ? *surf.w_pct * rctx.env.viewport_w / rctx.scale : surf.has_w ? surf.w : (surf.kind == UiSurfaceKind::Radial ? 320.0f : 360.0f);
    const float base_h = surf.h_pct ? *surf.h_pct * rctx.env.viewport_h / rctx.scale : surf.has_h ? surf.h : (surf.kind == UiSurfaceKind::Radial ? 320.0f : 0.0f);
    UiRect rect = compute_anchor_rect(surf.anchor, surf.x, surf.y,
                                      surf.has_x_pct, surf.x_pct,
                                      surf.has_y_pct, surf.y_pct,
                                      base_w, base_h,
                                      rctx.env.viewport_w, rctx.env.viewport_h, rctx.scale);

    float drag_dx = 0.0f, drag_dy = 0.0f;
    if (const auto dit = rdoc.surface_drag_offsets.find(surf.id); dit != rdoc.surface_drag_offsets.end()) {
        drag_dx = dit->second.first;
        drag_dy = dit->second.second;
    }

    float anim_dx = 0.0f;
    float anim_scale = 1.0f;
    if (surf.animation.enter == UiEnterAnim::SlideRight) {
        anim_dx = (1.0f - eased) * 48.0f * rctx.scale;
    } else if (surf.animation.enter == UiEnterAnim::SlideLeft) {
        anim_dx = -(1.0f - eased) * 48.0f * rctx.scale;
    } else if (surf.animation.enter == UiEnterAnim::Scale) {
        anim_scale = 0.90f + 0.10f * eased;
    }

    const float pos_x = rect.x + drag_dx + anim_dx;
    const float pos_y = rect.y + drag_dy;
    const float win_w = rect.w * anim_scale;
    const float win_h = rect.h > 0.0f ? (rect.h * anim_scale) : 0.0f;

    ImGui::SetNextWindowPos(ImVec2(pos_x, pos_y), ImGuiCond_Always);
    if (win_h > 0.0f) {
        ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
    } else {
        ImGui::SetNextWindowSizeConstraints(ImVec2(win_w, 40.0f * rctx.scale),
                                            ImVec2(win_w, rctx.env.viewport_h * 0.92f));
    }

    ImGuiWindowFlags wflags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
    if (win_h <= 0.0f) wflags |= ImGuiWindowFlags_AlwaysAutoResize;
    if (!rctx.surface_interactive) {
        wflags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;
    } else {
        wflags |= ImGuiWindowFlags_NoMove; // custom drag handled cleanly below
    }

    const float pad = theme.padding * rctx.scale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(theme.spacing * rctx.scale, theme.spacing * rctx.scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.f,1.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text, rctx.alpha));

    ImFont* custom_font = rctx.resolve_theme_font(theme.font);
    if (custom_font) ImGui::PushFont(custom_font);

    const std::string win_id = "##bsx_cui_" + skey;
    if (ImGui::Begin(win_id.c_str(), nullptr, wflags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        const ImVec2 p1(wpos.x + wsz.x, wpos.y + wsz.y);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        if (rctx.env.inspect) rctx.env.inspect("surface", "", surf.id.c_str(), wpos, p1);

        // Radial surfaces render transparent canvas (the wheel itself is the visual).
        if (surf.kind != UiSurfaceKind::Radial) {
            const float rad = theme.radius * rctx.scale;
            draw_soft_shadow(dl, wpos, p1, rad, theme.shadow_size * rctx.scale, theme.shadow_alpha, rctx.alpha);
            const CustomUiTextureRef ns_tex = theme.nine_slice.active
                ? rctx.resolve_asset_texture(theme.nine_slice.image)
                : CustomUiTextureRef{};
            if (ns_tex.id != 0) {
                draw_nine_slice_image(dl, ns_tex.id, ns_tex.width, ns_tex.height,
                                      wpos, p1, theme.nine_slice, rctx.alpha);
            } else {
                const bool horiz = surf.style.bg_gradient_dir.value_or("vertical") == "horizontal";
                draw_box(dl, wpos, p1, surf.style, rctx.scale, rad, theme.bg, theme.bg_gradient_end, rctx.alpha,
                         theme.border, theme.border_width * rctx.scale, horiz ? 0.f : 90.f);
            }
            // Subtle accent top highlight bar on windows and drawers.
            if (surf.style.top_rule && surf.show_title_bar && (surf.kind == UiSurfaceKind::Window || surf.kind == UiSurfaceKind::Drawer)) {
                const bool sharp_surf = (theme.radius <= 4.0f);
                const float bar_h = (sharp_surf ? 2.0f : 2.5f) * rctx.scale;
                const float bar_inset = surf.style.shaped() ? (std::min)(wsz.x * .5f, surf.style.edge == "pill" ? wsz.y * .5f :
                    surf.style.corners ? (std::max)((*surf.style.corners)[0], (*surf.style.corners)[1]) * rctx.scale : rad) :
                    (sharp_surf ? 0.0f : rad * 0.5f);
                const float bar_rad = sharp_surf ? 0.0f : (bar_h * 0.5f);
                draw_gradient_rect_filled(dl, ImVec2(wpos.x + bar_inset, wpos.y),
                                          ImVec2(p1.x - bar_inset, wpos.y + bar_h),
                                          theme.accent, theme.accent_secondary, bar_rad, true, rctx.alpha);
            }
        }

        // Custom title bar + dragging + close button
        if (surf.show_title_bar) {
            const float tb_h = 26.0f * rctx.scale;
            const ImVec2 tb_p0 = ImGui::GetCursorScreenPos();
            const float tb_w = (std::max)(40.0f, ImGui::GetContentRegionAvail().x);
            const float close_sz = surf.closable ? (20.0f * rctx.scale) : 0.0f;
            const std::string title_shaped = shape_str(surf.title.c_str());

            dl->AddText(ImVec2(tb_p0.x, tb_p0.y + (tb_h - ImGui::GetTextLineHeight()) * 0.5f),
                        theme.text.to_u32(rctx.alpha), title_shaped.c_str());

            // Drag handle over title area
            if (rctx.surface_interactive && surf.draggable) {
                ImGui::SetCursorScreenPos(tb_p0);
                ImGui::InvisibleButton("##title_drag", ImVec2((std::max)(16.0f, tb_w - close_sz - 6.0f * rctx.scale), tb_h));
                if (ImGui::IsItemActivated()) {
                    dragging_surface_ = true;
                    dragging_surface_key_ = skey;
                    drag_start_mouse_ = ImGui::GetIO().MousePos;
                    drag_start_offset_ = ImVec2(drag_dx, drag_dy);
                }
                if (dragging_surface_ && dragging_surface_key_ == skey) {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                        const ImVec2 m = ImGui::GetIO().MousePos;
                        const float ndx = drag_start_offset_.x + (m.x - drag_start_mouse_.x);
                        const float ndy = drag_start_offset_.y + (m.y - drag_start_mouse_.y);
                        rctx.store.set_surface_drag_offset(rdoc.doc->owner, rdoc.doc->doc_id, surf.id, ndx, ndy);
                    } else {
                        dragging_surface_ = false;
                        dragging_surface_key_.clear();
                    }
                }
            } else {
                ImGui::SetCursorScreenPos(tb_p0);
                ImGui::Dummy(ImVec2((std::max)(16.0f, tb_w - close_sz), tb_h));
            }

            if (surf.closable && rctx.surface_interactive) {
                const ImVec2 cb_p0(tb_p0.x + tb_w - close_sz, tb_p0.y + (tb_h - close_sz) * 0.5f);
                const ImVec2 cb_p1(cb_p0.x + close_sz, cb_p0.y + close_sz);
                ImGui::SetCursorScreenPos(cb_p0);
                const bool clicked = ImGui::InvisibleButton("##surface_close", ImVec2(close_sz, close_sz));
                const bool hov = ImGui::IsItemHovered();
                const float ht = step_anim(skey + ":close_hov", hov ? 1.0f : 0.0f, 14.0f, rctx.env.dt);
                if (ht > 0.01f) {
                    const float close_rad = (std::min)(theme.radius * rctx.scale, 4.0f * rctx.scale);
                    dl->AddRectFilled(cb_p0, cb_p1, theme.accent.to_u32(0.35f * ht * rctx.alpha), close_rad);
                }
                const float ins = 5.0f * rctx.scale;
                const uint32_t xcol = lerp_color(theme.text_muted, theme.text, ht).to_u32(rctx.alpha);
                dl->AddLine(ImVec2(cb_p0.x + ins, cb_p0.y + ins), ImVec2(cb_p1.x - ins, cb_p1.y - ins), xcol, 1.6f * rctx.scale);
                dl->AddLine(ImVec2(cb_p1.x - ins, cb_p0.y + ins), ImVec2(cb_p0.x + ins, cb_p1.y - ins), xcol, 1.6f * rctx.scale);
                if (clicked) {
                    rctx.store.set_surface_visible(rdoc.doc->owner.c_str(), rdoc.doc->doc_id.c_str(), surf.id.c_str(), false);
                    rctx.store.emit_event(rdoc.doc->owner, rdoc.doc->doc_id, surf.id, "", "close", "{\"reason\":\"button\"}");
                }
            }

            // Title separator rule
            const ImVec2 sep_p0(tb_p0.x, tb_p0.y + tb_h + 2.0f * rctx.scale);
            dl->AddLine(sep_p0, ImVec2(tb_p0.x + tb_w, sep_p0.y), theme.border.to_u32(0.6f * rctx.alpha), 1.0f);
            ImGui::SetCursorScreenPos(ImVec2(tb_p0.x, sep_p0.y + theme.spacing * rctx.scale));
        }

        // Render child tree (drawer and window bodies auto-scroll vertically so tall content never clips).
        const bool use_body_scroll =
            (surf.kind == UiSurfaceKind::Drawer || surf.kind == UiSurfaceKind::Window);
        if (use_body_scroll) {
            const float sb_rad = (std::min)(theme.radius * rctx.scale, 6.0f * rctx.scale);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, to_imvec4(theme.bg, 0.35f * rctx.alpha));
            ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, to_imvec4(theme.border, 0.85f * rctx.alpha));
            ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, to_imvec4(theme.accent, 0.78f * rctx.alpha));
            ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, to_imvec4(theme.accent, 0.96f * rctx.alpha));
            ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, sb_rad);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

            ImGuiWindowFlags scroll_flags = ImGuiWindowFlags_None;
            if (!rctx.surface_interactive) {
                scroll_flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav;
            }
            bool body_open = false;
            if (win_h > 0.0f) {
                body_open = ImGui::BeginChild("##cui_scroll", ImVec2(0.0f, 0.0f),
                                              ImGuiChildFlags_None, scroll_flags);
            } else {
                const float used_h = (std::max)(0.0f, ImGui::GetCursorScreenPos().y - wpos.y);
                const float max_body_h = (std::max)(48.0f * rctx.scale,
                                                    rctx.env.viewport_h * 0.92f - used_h - pad);
                ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f),
                                                    ImVec2(FLT_MAX, max_body_h));
                body_open = ImGui::BeginChild("##cui_scroll", ImVec2(0.0f, 0.0f),
                                              ImGuiChildFlags_AutoResizeY, scroll_flags);
            }
            if (body_open) {
                const float content_w = (std::max)(40.0f, ImGui::GetContentRegionAvail().x);
                render_layers(rctx, theme, content_w);
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(5);
        } else {
            const float content_w = (std::max)(40.0f, ImGui::GetContentRegionAvail().x);
            render_layers(rctx, theme, content_w);
        }
    }
    ImGui::End();

    if (custom_font) ImGui::PopFont();
    ImGui::PopStyleColor(1);
    ImGui::PopStyleVar(4);
}

void CustomUiRenderer::render_layers(RenderCtx& ctx, const UiTheme& theme, float content_w) {
    const auto origin = ImGui::GetCursorScreenPos();
    if (ctx.env.inspect) {
        const auto h = (std::max)(1.f, ImGui::GetContentRegionAvail().y);
        ctx.env.inspect("content", ctx.surface->id.c_str(), "", origin, {origin.x + content_w, origin.y + h});
    }
    // ImGui resolves overlapping items in submission order when the entire
    // sibling set opts in. A previous frame of hover identifies the front
    // control. Keep plain flow layouts on the normal immediate hover path.
    const bool layered = std::any_of(ctx.surface->children.begin(), ctx.surface->children.end(),
        [](const UiNode& n) { return n.floating || n.offset_x != 0.f || n.offset_y != 0.f; });
    if (layered) ImGui::PushItemFlag(ImGuiItemFlags_AllowOverlap, true);
    for (const auto& child : ctx.surface->children) {
        if (!child.floating) {
            render_node(ctx, child, theme, false, content_w);
            continue;
        }
        // Free layers retain document z-order and share the same clipped,
        // scrollable content origin as the surrounding automatic layout.
        const auto cursor = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos({origin.x + child.x * ctx.scale, origin.y + child.y * ctx.scale});
        ImGui::BeginGroup();
        render_node(ctx, child, theme, false, content_w);
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos(cursor);
    }
    if (layered) ImGui::PopItemFlag();
}

#include "custom_ui_chart.inl"

void CustomUiRenderer::render_node(RenderCtx& rctx, const UiNode& node,
                                   const UiTheme& inherited_theme,
                                   bool parent_disabled, float avail_w, bool fit_cell) {
    const auto& state = rctx.rdoc->state;
    if (node.hidden || !eval_ui_condition(node.visible_when, state, true)) return;
    const bool inactive = parent_disabled || eval_ui_condition(node.disabled_when, state, false);
    const bool disabled = inactive || !rctx.surface_interactive;
    // Keep passive controls in the layout. Skipping InvisibleButton used to
    // collapse rows on Pin & Play, leaving siblings outside their parent.
    const auto hit = [&](const char* id, const ImVec2& size) {
        if (disabled) { ImGui::Dummy(size); return false; }
        return ImGui::InvisibleButton(id, size);
    };

    const UiTheme theme = merge_ui_style(inherited_theme, node.style);
    const float s = rctx.scale;
    const bool sharp = (theme.radius <= 4.0f);
    const float node_alpha = std::clamp(rctx.alpha * node.style.opacity.value_or(1.0f) * (inactive ? 0.55f : 1.0f), 0.0f, 1.0f);
    const std::string nkey = rctx.node_key(node.id);
    const float margin_px = node.style.margin.has_value() ? (*node.style.margin * s) : 0.0f;
    const float requested_w = node.has_w ? (node.w * s) : (node.style.width ? (*node.style.width * s) : avail_w);
    const float raw_target_w = fit_cell ? (std::min)(requested_w, avail_w) : requested_w;
    const float target_w = (std::max)(node.kind == UiNodeKind::Divider ? 1.f : 16.f, raw_target_w - margin_px * 2.f);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImFont* node_font = nullptr;
    if (node.style.font && !node.style.font->empty()) {
        node_font = rctx.resolve_theme_font(*node.style.font);
    }
    if (node_font) ImGui::PushFont(node_font);
    ImGui::PushID(node.id.c_str());
    const bool overlapping = node.kind == UiNodeKind::Stack ||
        std::any_of(node.children.begin(),node.children.end(),
            [](const UiNode& n) {return n.offset_x != 0.f || n.offset_y != 0.f;});
    if (overlapping) ImGui::PushItemFlag(ImGuiItemFlags_AllowOverlap, true);

    // Shift the actual controls, including hit tests and children. Keep their
    // slot in the parent intact, including a SameLine sibling or a nested card.
    const bool offset = node.offset_x != 0.0f || node.offset_y != 0.0f;
    const auto slot = ImGui::GetCursorScreenPos();
    // EndGroup grows CursorMaxPos even if a later Dummy restores the slot.
    // Preserve this one layout measurement so parent rows and cards cannot
    // expand around a translated child. Keep input, clipping and nav intact.
    auto* layout = offset ? ImGui::GetCurrentWindow() : nullptr;
    const auto extent = layout ? layout->DC.CursorMaxPos : ImVec2{};
    if (offset) {
        ImGui::SetCursorScreenPos({slot.x + node.offset_x * s, slot.y + node.offset_y * s});
        ImGui::BeginGroup();
    }
    if (margin_px > 0.5f) {
        ImGui::Dummy(ImVec2(0.0f, margin_px));
        ImGui::Indent(margin_px);
    }

    int field_colors = 0;
    if (node.kind == UiNodeKind::Dropdown || node.kind == UiNodeKind::Listbox ||
        node.kind == UiNodeKind::Input || node.kind == UiNodeKind::Color) {
        const auto paint = [&](ImGuiCol slot, const UiColor& color) {
            ImGui::PushStyleColor(slot, to_imvec4(color, node_alpha));
            ++field_colors;
        };
        const auto field = lerp_color(theme.surface, theme.text, .10f);
        const auto hover = lerp_color(theme.surface, theme.text, kControlFill);
        const auto down = lerp_color(field, theme.accent, .18f);
        paint(ImGuiCol_Border, node.style.border.set ? theme.border : lerp_color(theme.surface, theme.text, .36f));
        paint(ImGuiCol_Text, theme.text);
        paint(ImGuiCol_TextDisabled, theme.text_muted);
        paint(ImGuiCol_PopupBg, theme.bg);
        paint(ImGuiCol_FrameBg, field);
        paint(ImGuiCol_FrameBgHovered, hover);
        paint(ImGuiCol_FrameBgActive, down);
        paint(ImGuiCol_Button, lerp_color(theme.surface, theme.text, kControlFill));
        paint(ImGuiCol_ButtonHovered, hover);
        paint(ImGuiCol_ButtonActive, down);
        paint(ImGuiCol_Header, down);
        paint(ImGuiCol_HeaderHovered, hover);
        paint(ImGuiCol_HeaderActive, down);
        paint(ImGuiCol_CheckMark, theme.accent);
        paint(ImGuiCol_TextSelectedBg, down);
    }
    const ImVec2 start = rctx.env.inspect ? ImGui::GetCursorScreenPos() : ImVec2{};
    auto maybe_tooltip = [&]() {
        if (!node.tooltip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            show_help_text(node.tooltip.c_str());
        }
    };

    switch (node.kind) {
    case UiNodeKind::Column: {
        const bool custom_gap = node.style.gap.has_value();
        if (custom_gap) {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(theme.spacing * s, *node.style.gap * s));
        }
        ImGui::BeginGroup();
        for (const auto& ch : node.children) {
            render_node(rctx, ch, theme, inactive, target_w, fit_cell);
        }
        ImGui::EndGroup();
        if (custom_gap) ImGui::PopStyleVar();
        break;
    }

    case UiNodeKind::Row: {
        ImGui::BeginGroup();
        const auto visible = [&](const UiNode& ch) {
            return !ch.hidden && eval_ui_condition(ch.visible_when, state, true);
        };
        // Measure the visible cells each frame. Keep the same ID path, including
        // while a slider is active, regardless of which line it ends up on.
        if (node.min_column_width > 0) {
            const float gap = node.style.gap.value_or(theme.spacing) * s;
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            float y = origin.y, bottom = y;
            struct Cell { const UiNode* child; float basis; float grow; bool rule; };
            std::vector<Cell> line;
            float used = 0, grow = 0;
            auto flush = [&]() {
                if (line.empty()) return;
                const float extra = grow > 0 ? (std::max)(0.f, target_w - used) / grow : 0.f;
                float x = origin.x;
                for (const Cell& cell : line) {
                    const float cw = cell.basis + extra * cell.grow;
                    ImGui::SetCursorScreenPos({std::floor(x), y});
                    ImGui::BeginGroup();
                    render_node(rctx, *cell.child, theme, inactive, cw, true);
                    ImGui::EndGroup();
                    bottom = (std::max)(bottom, ImGui::GetItemRectMax().y);
                    x += cw + gap;
                }
                line.clear();
                used = grow = 0.f;
                y = bottom + gap;
            };
            for (const auto& ch : node.children) {
                if (!visible(ch)) continue;
                const bool rule = ch.kind == UiNodeKind::Divider && ch.slider_vertical;
                const bool fixed = rule || ch.has_w || ch.style.width.has_value();
                const float basis = (std::min)(target_w, s * (ch.has_w ? ch.w :
                    ch.style.width.value_or(rule ? 8.f : (std::max)({16.f, node.min_column_width, ch.style.min_width.value_or(0.f)}))));
                if (!line.empty() && used + gap + basis > target_w) {
                    // A vertical separator belongs between two cells on the same line.
                    if (line.back().rule) {
                        used -= line.back().basis + gap;
                        line.pop_back();
                    }
                    flush();
                }
                if (line.empty() && rule) continue;
                used += basis + (line.empty() ? 0.f : gap);
                line.push_back({&ch, basis, fixed ? 0.f : ch.flex, rule});
                grow += line.back().grow;
            }
            flush();
            ImGui::SetCursorScreenPos(origin);
            ImGui::Dummy({target_w, bottom - origin.y});
            ImGui::EndGroup();
            break;
        }
        const size_t cnt = std::count_if(node.children.begin(), node.children.end(), visible);
        const float gap = node.style.gap.value_or(theme.spacing) * s;
        float remaining = target_w - gap * static_cast<float>(cnt > 1 ? cnt - 1 : 0);
        float weight = 0.f;
        for (const auto& ch : node.children) {
            if (!visible(ch)) continue;
            if (ch.has_w || ch.style.width) remaining -= (ch.has_w ? ch.w : *ch.style.width) * s;
            else if (ch.kind == UiNodeKind::Divider && ch.slider_vertical) remaining -= 8.f*s;
            else weight += ch.flex;
        }
        const float cell_w = weight > 0 ? remaining / weight : 0;
        bool first = true;
        for (const auto& child : node.children) {
            if (!visible(child)) continue;
            if (!first) ImGui::SameLine(0.0f, gap);
            first = false;
            ImGui::BeginGroup();
            const float cw = child.has_w ? (child.w * s) : (child.style.width ? (*child.style.width * s) : (std::max)(16.f,cell_w * child.flex));
            render_node(rctx, child, theme, inactive, cw);
            ImGui::EndGroup();
        }
        ImGui::EndGroup();
        break;
    }

    case UiNodeKind::Grid: {
        int cols = std::clamp(node.style.columns.value_or(node.columns), 1, 8);
        const float gap = node.style.gap.value_or(theme.spacing) * s;
        const bool responsive = node.min_column_width > 0;
        if (responsive) {
            const float min_w = (std::max)(16.f, node.min_column_width) * s;
            while (cols > 1 && cols * min_w + gap * (cols - 1) > target_w) --cols;
        }
        const float col_w = (std::max)(16.0f, (target_w - gap * (cols - 1)) / cols);
        ImGui::BeginGroup();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        int col = 0;
        float y = origin.y, bottom = y;
        for (const auto& ch : node.children) {
            if (ch.hidden || !eval_ui_condition(ch.visible_when, state, true)) continue;
            float x = origin.x + (col_w + gap) * col;
            if (ch.kind == UiNodeKind::Ring) {
                const float radius = std::clamp(ch.radius, 12.0f, 1024.0f);
                const float box = (radius + std::clamp(ch.thickness, 2.0f, radius) + 2.0f) * 2.0f * s;
                x += (std::max)(0.f, std::floor((col_w - box) * .5f));
            }
            ImGui::SetCursorScreenPos({std::floor(x), y});
            ImGui::BeginGroup();
            render_node(rctx, ch, theme, inactive, col_w, responsive || fit_cell);
            ImGui::EndGroup();
            bottom = (std::max)(bottom, ImGui::GetItemRectMax().y);
            if (++col == cols) {
                col = 0;
                y = bottom + gap;
            }
        }
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy({target_w, bottom - origin.y});
        ImGui::EndGroup();
        break;
    }

    case UiNodeKind::Stack: {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const float sh = node.has_h ? (node.h * s) : (node.style.height ? (*node.style.height * s) : 160.0f * s);
        ImGui::Dummy(ImVec2(target_w, sh));
        const ImVec2 after = ImGui::GetCursorScreenPos();
        for (const auto& ch : node.children) {
            const float ox = ch.style.pos_x.has_value() ? (*ch.style.pos_x * s) : (ch.has_x ? ch.x * s : 0.0f);
            const float oy = ch.style.pos_y.has_value() ? (*ch.style.pos_y * s) : (ch.has_y ? ch.y * s : 0.0f);
            ImGui::SetCursorScreenPos(ImVec2(origin.x + ox, origin.y + oy));
            const float cw = ch.has_w ? (ch.w * s) : (ch.style.width ? (*ch.style.width * s) : target_w);
            render_node(rctx, ch, theme, inactive, cw);
        }
        ImGui::SetCursorScreenPos(after);
        break;
    }

    case UiNodeKind::Card: {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float pad = theme.padding * s;
        const float rad = theme.radius * s;
        // Measure children before painting the background. The first frame
        // and a frame after changing a layout must agree with the snapshot.
        ImDrawListSplitter layers;
        layers.Split(dl, 2);
        layers.SetCurrentChannel(dl, 1);
        ImGui::SetCursorScreenPos(ImVec2(p0.x + pad, p0.y + pad));
        ImGui::BeginGroup();
        const float inner_w = (std::max)(24.0f, target_w - pad * 2.0f);
        if (!node.title.empty()) {
            const std::string t = shape_str(node.title.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.accent, node_alpha));
            ImGui::TextUnformatted(t.c_str());
            ImGui::PopStyleColor();
        }
        for (const auto& ch : node.children) {
            render_node(rctx, ch, theme, inactive, inner_w, fit_cell);
        }
        ImGui::EndGroup();
        const float actual_h = (std::max)(node.has_h ? node.h * s : 24.0f * s,
                                          (ImGui::GetItemRectMax().y - p0.y) + pad);
        layers.SetCurrentChannel(dl, 0);
        const ImVec2 p1(p0.x + target_w, p0.y + actual_h);
        draw_soft_shadow(dl, p0, p1, rad, theme.shadow_size * 0.6f * s, theme.shadow_alpha * 0.7f, node_alpha);
        const UiNineSlice& active_ns = node.nine_slice.active ? node.nine_slice : theme.nine_slice;
        const CustomUiTextureRef ns_tex = active_ns.active
            ? rctx.resolve_asset_texture(active_ns.image)
            : CustomUiTextureRef{};
        if (ns_tex.id != 0) {
            draw_nine_slice_image(dl, ns_tex.id, ns_tex.width, ns_tex.height, p0, p1, active_ns, node_alpha);
        } else {
            const UiColor c0 = node.style.bg.set ? theme.bg : theme.surface;
            const UiColor c1 = node.style.bg_gradient_end.set ? theme.bg_gradient_end : c0;
            const bool horiz = node.style.bg_gradient_dir.value_or("vertical") == "horizontal";
            draw_box(dl, p0, p1, node.style, s, rad, c0, c1, node_alpha,
                     theme.border, theme.border_width * s, horiz ? 0.f : 90.f);
        }

        layers.Merge(dl);
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + actual_h));
        ImGui::Dummy(ImVec2(target_w, 0.0f));
        break;
    }

    case UiNodeKind::Tabs: {
        if (node.children.empty()) break;
        int& active = active_tabs_[nkey];
        if (active < 0 || active >= static_cast<int>(node.children.size())) active = 0;

        const ImVec2 bar_p0 = ImGui::GetCursorScreenPos();
        const float bar_h = 28.0f * s;
        const float rad = (std::min)(theme.radius * s, bar_h * 0.5f);
        const float tab_inset = sharp ? (1.0f * s) : (2.0f * s);
        const float tab_inner_rad = sharp ? (std::max)(0.0f, rad - 1.0f * s) : (std::max)(2.0f, rad - 2.0f * s);
        dl->AddRectFilled(bar_p0, ImVec2(bar_p0.x + target_w, bar_p0.y + bar_h),
                          theme.surface.to_u32(0.85f * node_alpha), rad);
        if (sharp && theme.border_width > 0.05f) {
            dl->AddRect(bar_p0, ImVec2(bar_p0.x + target_w, bar_p0.y + bar_h),
                        theme.border.to_u32(0.75f * node_alpha), rad, 0, theme.border_width * s);
        }

        const float tab_w = target_w / static_cast<float>(node.children.size());
        for (size_t i = 0; i < node.children.size(); ++i) {
            const auto& tab = node.children[i];
            const bool is_sel = (static_cast<int>(i) == active);
            const ImVec2 tp0(bar_p0.x + tab_w * static_cast<float>(i) + tab_inset, bar_p0.y + tab_inset);
            const ImVec2 tp1(bar_p0.x + tab_w * static_cast<float>(i + 1) - tab_inset, bar_p0.y + bar_h - tab_inset);
            ImGui::SetCursorScreenPos(tp0);
            ImGui::PushID(static_cast<int>(i));
            const bool clicked = hit("##tab_btn", ImVec2((std::max)(8.0f, tp1.x - tp0.x), tp1.y - tp0.y));
            const bool hov = !disabled && ImGui::IsItemHovered();
            ImGui::PopID();
            if (rctx.env.inspect) rctx.env.inspect("node", rctx.surface->id.c_str(), tab.id.c_str(), tp0, tp1);
            if (clicked) {
                active = static_cast<int>(i);
                rctx.store.emit_event(rctx.rdoc->doc->owner,
                                      rctx.rdoc->doc->doc_id, rctx.surface->id, node.id, "tab",
                                      "{\"index\":" + std::to_string(active) + ",\"tab_id\":\"" + escape_json_string(tab.id) + "\"}");
            }
            const float st = step_anim(nkey + ":tab_" + std::to_string(i), is_sel ? 1.0f : (hov ? 0.35f : 0.0f), 16.0f, rctx.env.dt);
            if (st > 0.01f) {
                draw_gradient_rect_filled(dl, tp0, tp1, theme.accent, theme.accent_secondary,
                                          tab_inner_rad, true, st * node_alpha);
            }
            const std::string tlbl = shape_str((!tab.title.empty() ? tab.title : (!tab.label.empty() ? tab.label : tab.id)).c_str());
            const ImVec2 tsz = ImGui::CalcTextSize(tlbl.c_str());
            const ImVec2 text_pos(tp0.x + ((tp1.x - tp0.x) - tsz.x) * 0.5f, tp0.y + ((tp1.y - tp0.y) - tsz.y) * 0.5f);
            const auto on_tab = node.style.selected_color.set ? node.style.selected_color : ui_ink_on(theme.accent);
            dl->AddText(text_pos, (is_sel ? on_tab : lerp_color(theme.text_muted, theme.text, st)).to_u32(node_alpha), tlbl.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(bar_p0.x, bar_p0.y + bar_h + theme.spacing * s));
        if (active >= 0 && active < static_cast<int>(node.children.size())) {
            const auto& tab = node.children[static_cast<size_t>(active)];
            for (const auto& ch : tab.children) {
                render_node(rctx, ch, theme, inactive, target_w, fit_cell);
            }
        }
        break;
    }

    case UiNodeKind::Tab: {
        for (const auto& ch : node.children) {
            render_node(rctx, ch, theme, inactive, target_w, fit_cell);
        }
        break;
    }

    case UiNodeKind::Section: {
        if (section_open_.find(nkey) == section_open_.end()) section_open_[nkey] = node.default_open;
        bool& open = section_open_[nkey];
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float hh = 24.0f * s;
        const ImVec2 p1(p0.x + target_w, p0.y + hh);
        const bool clicked = hit("##sec_hdr", ImVec2(target_w, hh));
        const bool hov = !disabled && ImGui::IsItemHovered();
        if (clicked) open = !open;
        const float ht = step_anim(nkey + ":hov", hov ? 1.0f : 0.0f, 14.0f, rctx.env.dt);
        const float sec_rad = (std::min)(theme.radius * s, hh * 0.5f);
        dl->AddRectFilled(p0, p1, lerp_color(theme.surface, theme.accent, ht * 0.25f).to_u32(0.8f * node_alpha), sec_rad);
        if (sharp && theme.border_width > 0.05f) {
            dl->AddRect(p0, p1, theme.border.to_u32(0.65f * node_alpha), sec_rad, 0, theme.border_width * s);
        }
        const std::string hdr = std::string(open ? "v " : "> ") + shape_str((!node.title.empty() ? node.title : node.label).c_str());
        dl->AddText(ImVec2(p0.x + 8.0f * s, p0.y + (hh - ImGui::GetTextLineHeight()) * 0.5f),
                    theme.text.to_u32(node_alpha), hdr.c_str());
        if (open) {
            ImGui::Indent(8.0f * s);
            for (const auto& ch : node.children) {
                render_node(rctx, ch, theme, inactive, (std::max)(24.0f, target_w - 8.0f * s), fit_cell);
            }
            ImGui::Unindent(8.0f * s);
        }
        break;
    }

    case UiNodeKind::Scroll: {
        const float sh = node.has_h ? (node.h * s) : (node.style.height ? (*node.style.height * s) : 180.0f * s);
        const std::string cid = "##scroll_" + node.id;
        if (ImGui::BeginChild(cid.c_str(), ImVec2(target_w, sh), ImGuiChildFlags_None)) {
            const float cw = (std::max)(24.0f, ImGui::GetContentRegionAvail().x);
            for (const auto& ch : node.children) {
                render_node(rctx, ch, theme, inactive, cw);
            }
        }
        ImGui::EndChild();
        break;
    }

    case UiNodeKind::Spacer: {
        const float sw = node.has_w ? (node.w * s) : 4.0f * s;
        const float sh = node.has_h ? (node.h * s) : 10.0f * s;
        ImGui::Dummy(ImVec2(sw, sh));
        break;
    }

    case UiNodeKind::Divider: {
        const auto origin = ImGui::GetCursorScreenPos();
        const bool vertical = node.slider_vertical;
        const float thickness = (std::max)(1.f, std::round(std::clamp(node.thickness, .5f, 16.f) * s));
        const float width = vertical && !node.has_w && !node.style.width ? 8.f*s : target_w;
        const float length = vertical ? (node.has_h ? node.h : node.style.height.value_or(32.f))*s : width;
        const float span = (std::max)(1.f, length);
        const float inset = std::clamp(node.style.padding.value_or(0.f)*s, 0.f, span*.5f);
        float px = node.style.font_size ? *node.style.font_size*s : ImGui::GetFontSize();
        auto caption = vertical ? std::string{} : shape_str(node.label.c_str());
        if (!caption.empty()) fit_caption(ImGui::GetFont(),caption,px,span-2*inset,"ellipsis",s);
        const float across = (std::max)({thickness, vertical ? width :
            (node.has_h ? node.h : node.style.height.value_or(8.f))*s, caption.empty() ? 0.f : px});
        const auto color = node.stroke_color.set ? node.stroke_color : theme.border;
        const auto ink = color.to_u32(node_alpha * (node.stroke_color.set || node.style.border.set ? 1.f : .75f));
        const float edge = std::floor((vertical ? origin.x : origin.y)+(across-thickness)*.5f);
        const auto point = [&](float u, float v) {
            return vertical ? ImVec2(edge+v,origin.y+u) : ImVec2(origin.x+u,edge+v);
        };
        const auto rule = [&](float a, float b) {
            if (a >= b) return;
            if (node.style.stroke_style == "solid") {
                dl->AddRectFilled(point(a,0),point(b,thickness),ink);
                return;
            }
            const bool dots = node.style.stroke_style == "dotted";
            const float pitch = (std::max)({(dots ? 4.f : 10.f)*s, thickness*2.5f, (b-a)/512.f});
            for (float u=a; u<b; u+=pitch) {
                if (dots) {
                    if (u+thickness <= b) dl->AddCircleFilled(point(u+thickness*.5f,thickness*.5f),thickness*.5f,ink);
                } else dl->AddRectFilled(point(u,0),point((std::min)(b,u+pitch*.6f),thickness),ink);
            }
        };
        if (caption.empty()) rule(inset,span-inset);
        else {
            const float text_w = ImGui::GetFont()->CalcTextSizeA(px,FLT_MAX,0,caption.c_str()).x;
            const float x = (span-text_w)*.5f;
            rule(inset,x-8*s);
            rule(span-x+8*s,span-inset);
            const ImVec4 clip(origin.x,origin.y,origin.x+span,origin.y+across);
            dl->AddText(ImGui::GetFont(),px,{origin.x+x,origin.y+(across-px)*.5f},
                (node.style.text.set ? theme.text : theme.text_muted).to_u32(node_alpha),caption.c_str(),nullptr,0,&clip);
        }
        ImGui::Dummy(vertical ? ImVec2(across,span) : ImVec2(span,across));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Label:
    case UiNodeKind::Heading: {
        std::string txt = !node.text.empty() ? node.text : node.label;
        BoundWidgetSnapshot bw;
        if (!node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw)) {
            if (bw.kind == BSX_LUA_UI_SLIDER || bw.kind == BSX_LUA_UI_DRAG_FLOAT || bw.kind == BSX_LUA_UI_PROGRESS) {
                txt = format_number_safe(node.format, bw.float_value);
            } else if (bw.kind == BSX_LUA_UI_CHECKBOX) {
                txt = bw.bool_value ? "ON" : "OFF";
            } else if (!bw.text_value.empty()) {
                txt = bw.text_value;
            } else if (!bw.label.empty()) {
                txt = bw.label;
            }
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) txt = bv->str_val;
                else if (bv->is_number()) txt = format_number_safe(node.format, static_cast<float>(bv->num_val));
                else if (bv->is_bool()) txt = bv->bool_val ? "true" : "false";
            }
        }
        std::string shaped = shape_str(txt.c_str());
        const UiColor col = node.kind == UiNodeKind::Heading && !node.style.text.set ? theme.accent : theme.text;
        if (node.style.text_align || node.style.font_size || !node.style.text_overflow.empty() ||
            !node.style.vertical_align.empty()) {
            const auto p0 = ImGui::GetCursorScreenPos();
            auto* font = ImGui::GetFont();
            float px = node.style.font_size ? *node.style.font_size*s :
                ImGui::GetFontSize()*(node.kind == UiNodeKind::Heading ? 1.25f : 1.f);
            const auto& mode = node.style.text_overflow;
            const bool wrap = mode.empty() || mode == "wrap";
            fit_caption(font, shaped, px, target_w, mode, s);
            const bool ready = wrap && wrap_for_font(txt, target_w, font, px, shaped);
            const float wrap_width = wrap && !ready ? target_w : 0.f;
            const auto sz = font->CalcTextSizeA(px, FLT_MAX, wrap_width, shaped.c_str());
            const float factor = node.style.text_align == "center" ? .5f : node.style.text_align == "right" ? 1.f : 0.f;
            const float bh = !node.has_h ? sz.y : wrap ? (std::max)(sz.y,node.h*s) : node.h*s;
            const ImVec4 clip(p0.x,p0.y,p0.x+target_w,p0.y+bh);
            dl->AddText(font, px, {p0.x + (target_w-sz.x)*factor,p0.y+(bh-sz.y)*align_vertical(node.style)},
                        col.to_u32(node_alpha), shaped.c_str(), nullptr, wrap_width, wrap ? nullptr : &clip);
            ImGui::Dummy({target_w,bh});
        } else if (node.kind == UiNodeKind::Heading) {
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImFont* f = ImGui::GetFont();
            const float px = (std::max)(ImGui::GetFontSize() * 1.25f, theme.font_size * 1.2f * s);
            dl->AddText(f, px, p0, col.to_u32(node_alpha), shaped.c_str());
            const ImVec2 sz = f ? f->CalcTextSizeA(px, FLT_MAX, 0.0f, shaped.c_str()) : ImGui::CalcTextSize(shaped.c_str());
            ImGui::Dummy(ImVec2((std::min)(target_w, sz.x), sz.y + 2.0f * s));
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(col, node_alpha));
            draw_wrapped_text(txt.c_str(), target_w);
            ImGui::PopStyleColor();
        }
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Badge: {
        std::string txt = !node.text.empty() ? node.text : node.label;
        BoundWidgetSnapshot bw;
        if (!node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw)) {
            if (bw.kind == BSX_LUA_UI_SLIDER || bw.kind == BSX_LUA_UI_DRAG_FLOAT || bw.kind == BSX_LUA_UI_PROGRESS) {
                txt = format_number_safe(node.format, bw.float_value);
            } else if (bw.kind == BSX_LUA_UI_CHECKBOX) {
                txt = bw.bool_value ? "ON" : "OFF";
            } else if (!bw.text_value.empty()) {
                txt = bw.text_value;
            } else if (!bw.label.empty()) {
                txt = bw.label;
            }
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) txt = bv->str_val;
                else if (bv->is_number()) txt = format_number_safe(node.format, static_cast<float>(bv->num_val));
            }
        }
        const std::string shaped = shape_str(txt.c_str());
        const ImVec2 tsz = ImGui::CalcTextSize(shaped.c_str());
        const float px = 8.0f * s;
        const float py = 3.0f * s;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + tsz.x + px * 2.0f, p0.y + tsz.y + py * 2.0f);
        const UiColor bg = node.fill_color.set ? node.fill_color : theme.accent;
        const float badge_rad = sharp ? (std::min)(theme.radius * s, (p1.y - p0.y) * 0.5f) : ((p1.y - p0.y) * 0.5f);
        if (node.style.shaped() || node.style.bg.set || node.style.border.set || node.style.border_width) {
            draw_box(dl,p0,p1,node.style,s,theme.radius*s,theme.bg,theme.bg_gradient_end,node_alpha,theme.border,theme.border_width*s,0.f);
        } else {
            dl->AddRectFilled(p0, p1, bg.to_u32(0.24f * node_alpha), badge_rad);
            dl->AddRect(p0, p1, bg.to_u32(0.75f * node_alpha), badge_rad, 0, 1.0f * s);
        }
        dl->AddText(ImVec2(p0.x + px, p0.y + py), theme.text.to_u32(node_alpha), shaped.c_str());
        ImGui::Dummy(ImVec2(p1.x - p0.x, p1.y - p0.y));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Button: {
        std::string raw_lbl = !node.label.empty() ? node.label : node.text;
        const std::string& target_act_widget = !node.action_widget.empty() ? node.action_widget : node.bind_widget;
        if (raw_lbl.empty() && !target_act_widget.empty()) {
            BoundWidgetSnapshot bw;
            if (rctx.read_widget(target_act_widget, bw) && !bw.label.empty()) raw_lbl = bw.label;
        }
        if (raw_lbl.empty()) raw_lbl = node.id;
        std::string lbl = shape_str(raw_lbl.c_str());
        const float bh = node.has_h ? (node.h * s) : (node.style.height ? (*node.style.height * s) : (30.0f * s));
        const ImVec2 tsz = ImGui::CalcTextSize(lbl.c_str());
        const float bw = node.has_w ? (node.w * s) : (std::max)(tsz.x + 24.0f * s, (std::min)(target_w, target_w));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + bw, p0.y + bh);

        const bool clicked = ImGui::InvisibleButton("##btn", ImVec2((std::max)(1.f,bw), (std::max)(1.f,bh))) && !disabled;
        const bool hov = !disabled && ImGui::IsItemHovered();
        const bool act = !disabled && ImGui::IsItemActive();
        const float ht = step_anim(nkey + ":hov", act ? 1.0f : (hov ? 0.65f : 0.0f), 16.0f, rctx.env.dt);

        const std::string var = to_lower_ascii(node.variant);
        const float rad = (std::min)(theme.radius * s, bh * 0.5f);
        const float btn_bw = (theme.border_width > 0.05f ? theme.border_width : 1.0f) * s;
        const bool selected = !node.selected_when.empty() && eval_ui_condition(node.selected_when,state,false);
        auto text_color = theme.text;
        if (selected) {
            text_color = node.style.selected_color.set ? node.style.selected_color :
                ui_ink_on(node.style.selected_bg.set ? node.style.selected_bg : theme.accent);
        } else if (!node.style.text.set) {
            if (node.style.bg.set && theme.bg.a > .85f) text_color = ui_ink_on(theme.bg);
            else if (var == "primary") text_color = ui_ink_on(theme.accent);
            else if (var == "danger") text_color = UiColor::rgba(1,1,1);
        }
        if (selected || node.style.shaped() || node.style.bg.set || node.style.hover_bg.set || node.style.pressed_bg.set ||
            node.style.border.set || node.style.border_width || !node.image_path.empty()) {
            const bool primary = var == "primary", ghost = var == "ghost";
            UiColor base = primary ? theme.accent : ghost ? UiColor::rgba(0,0,0,0) :
                var == "danger" ? UiColor::rgba(.75f,.15f,.2f) :
                lerp_color(theme.surface, theme.text, kControlFill);
            const auto tex = node.image_path.empty() ? CustomUiTextureRef{} : rctx.resolve_asset_texture(node.image_path);
            if (tex.id) base = UiColor::rgba(1,1,1);
            if (node.style.bg.set) base = theme.bg;
            UiColor end = node.style.bg_gradient_end.set ? theme.bg_gradient_end :
                primary && !tex.id && !node.style.bg.set ? theme.accent_secondary : base;
            if (selected) base = end = node.style.selected_bg.set ? node.style.selected_bg : theme.accent;
            if (act && node.style.pressed_bg.set && !selected) base = end = node.style.pressed_bg;
            else if (hov && node.style.hover_bg.set && !selected) base = end = node.style.hover_bg;
            else {
                const auto light = selected || primary ? ui_ink_on(text_color) : theme.accent;
                base = lerp_color(base, light, ht * .25f);
                end = lerp_color(end, light, ht * .25f);
            }
            draw_box(dl, p0, p1, node.style, s, rad, base, end, node_alpha, theme.border,
                     theme.border_width*s, 0.f, tex.id);
        } else if (var == "primary") {
            const UiColor c0 = lerp_color(theme.accent, ui_ink_on(text_color), ht * 0.16f);
            const UiColor c1 = lerp_color(theme.accent_secondary, theme.accent, ht * 0.4f);
            draw_gradient_rect_filled(dl, p0, p1, c0, c1, rad, true, node_alpha);
            if (sharp && theme.border_width > 0.05f) {
                dl->AddRect(p0, p1, lerp_color(theme.accent, UiColor::rgba(1.0f, 1.0f, 1.0f, 1.0f), ht * 0.25f).to_u32(0.85f * node_alpha), rad, 0, btn_bw);
            }
        } else if (var == "danger") {
            const UiColor d0 = UiColor::rgba(0.84f, 0.20f, 0.24f, 1.0f);
            const UiColor d1 = UiColor::rgba(0.64f, 0.12f, 0.16f, 1.0f);
            draw_gradient_rect_filled(dl, p0, p1, lerp_color(d0, UiColor::rgba(1.0f, 0.35f, 0.38f, 1.0f), ht * 0.5f),
                                      d1, rad, true, node_alpha);
        } else if (var == "ghost") {
            if (ht > 0.01f) {
                dl->AddRectFilled(p0, p1, theme.accent.to_u32(0.22f * ht * node_alpha), rad);
            }
            dl->AddRect(p0, p1, lerp_color(theme.border, theme.accent, ht).to_u32(0.6f * node_alpha), rad, 0, btn_bw);
        } else {
            const float amount = act ? kControlPressed : kControlFill + (kControlHover - kControlFill)*ht;
            const auto bg = lerp_color(theme.surface, theme.text, amount);
            const auto edge = lerp_color(theme.surface, theme.text, .38f);
            dl->AddRectFilled(p0, p1, bg.to_u32(node_alpha), rad);
            dl->AddRect(p0, p1, lerp_color(edge, theme.accent, ht).to_u32(node_alpha), rad, 0, btn_bw);
        }
        if (!node.hide_label || !node.icon.empty()) {
            float size = node.style.font_size ? *node.style.font_size*s : ImGui::GetFontSize();
            const float side = node.icon.empty() ? 0.f : (std::min)({node.icon_size*s, bh, bw});
            const bool caption = !node.hide_label && !lbl.empty();
            const float gap = side>0 && caption ? 7.f*s : 0.f;
            const float available = bw - 20.f*s - side - gap;
            if (caption) fit_caption(ImGui::GetFont(), lbl, size, available, node.style.text_overflow, s);
            float wrap_width = node.style.text_overflow=="wrap" ? (std::max)(1.f,available) : 0.f;
            if (caption && wrap_width > 0 && wrap_for_font(raw_lbl, wrap_width, ImGui::GetFont(), size, lbl)) wrap_width = 0.f;
            const auto dim = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, wrap_width, lbl.c_str());
            const float v = align_vertical(node.style);
            const float width = side + gap + (caption ? dim.x : 0.f);
            const float tx = node.style.text_align == "left" ? 10.f*s :
                node.style.text_align == "right" ? bw - width - 10.f*s : (bw-width)*.5f;
            dl->PushClipRect(p0,p1,true);
            if (side > 0) draw_ui_icon(dl,node.icon,{p0.x+tx,p0.y+(bh-side)*v},side,
                (node.fill_color.set ? node.fill_color : text_color).to_u32(node_alpha));
            if (caption) dl->AddText(ImGui::GetFont(), size, {p0.x+tx+side+gap,p0.y+(bh-dim.y)*v},
                                     text_color.to_u32(node_alpha),lbl.c_str(),nullptr,wrap_width);
            dl->PopClipRect();
        }

        if (clicked) {
            // Compute relative changes against the frame's immutable state.
            // Assignments below can still reset the same path explicitly.
            const auto set = [&](const std::string& path, JsonValue next) {
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                    rctx.surface->id, node.id, path, next, "change");
            };
            if (!node.toggle_state.empty()) {
                const auto* value = resolve_state_path(state,node.toggle_state);
                set(node.toggle_state, JsonValue::make_bool(!value || !value->truthy()));
            }
            if (!node.step_state.empty()) {
                const auto* value = resolve_state_path(state,node.step_state);
                double next = (value ? value->as_number(node.floor) : node.floor)+node.increment;
                if (node.wrap && next>node.ceiling) next=node.floor;
                else if (node.wrap && next<node.floor) next=node.ceiling;
                set(node.step_state, JsonValue::make_number(std::clamp(next,node.floor,node.ceiling)));
            }
            for (const auto& change : node.click_values) {
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                    rctx.surface->id, node.id, change.first, change.second, "change");
            }
            if (!target_act_widget.empty()) {
                BoundWidgetWrite wr;
                wr.field = BoundWidgetWrite::Field::Action;
                (void)rctx.write_widget(target_act_widget, wr);
                if (rctx.env.simulate_action && !node.click_values.empty()) {
                    rctx.env.simulate_action(rctx.env, rctx.rdoc->doc->owner.c_str(), *rctx.surface, node);
                }
            }
            JsonValue pay = JsonValue::make_object();
            if (!node.action.empty()) pay.set("action", JsonValue::make_string(node.action));
            if (!target_act_widget.empty()) pay.set("action_widget", JsonValue::make_string(target_act_widget));
            pay.set("label", JsonValue::make_string(raw_lbl));
            rctx.store.emit_event(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                  rctx.surface->id, node.id, "click", serialize_json(pay));
        }
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Toggle: {
        bool val = node.value != 0.0f;
        std::string raw_lbl = node.label;
        BoundWidgetSnapshot bw;
        const bool bound_mod = !node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw);
        if (bound_mod) {
            val = bw.bool_value;
            if (raw_lbl.empty()) raw_lbl = bw.label;
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) val = bv->as_bool(val);
        }
        const bool fixed = node.switch_style == "power" || node.switch_style == "led";
        const float pill_h = (std::min)(target_w, node.switch_h*s);
        const float pill_w = fixed ? pill_h : (std::min)(target_w, (std::max)(pill_h,node.switch_w*s));
        const float row_h = (std::max)(pill_h, node.has_h ? node.h*s : ImGui::GetTextLineHeight() + 4.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const bool clicked = hit("##toggle", ImVec2(target_w, row_h));
        if (clicked) {
            val = !val;
            if (!node.bind_widget.empty()) {
                BoundWidgetWrite wr;
                wr.field = BoundWidgetWrite::Field::Bool;
                wr.bool_value = val;
                (void)rctx.write_widget(node.bind_widget, wr);
            }
            if (!node.bind.empty() || node.bind_widget.empty()) {
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                             rctx.surface->id, node.id, node.bind,
                                             JsonValue::make_bool(val), "change");
            }
        }
        const float anim = step_anim(nkey + ":val", val ? 1.0f : 0.0f, 16.0f, rctx.env.dt);
        const bool hover = !disabled && ImGui::IsItemHovered();
        const auto track_off = node.track_color.set ? node.track_color : theme.surface;
        const auto track_on = node.fill_color.set ? node.fill_color : theme.accent;
        const auto knob_col = node.thumb_color.set ? node.thumb_color : UiColor::rgba(.98f,.98f,.99f,1);
        const auto track_col = lerp_color(track_off,track_on,anim);
        const float radius = pill_h*.5f;
        const float cx = p0.x + target_w - radius, cy = p0.y + row_h*.5f;
        const float left = p0.x + target_w - pill_w;
        if (!node.hide_label && left > p0.x+4*s) {
            const std::string lbl = shape_str(raw_lbl.c_str());
            const float size = node.style.font_size ? *node.style.font_size*s : ImGui::GetFontSize();
            dl->PushClipRect(p0,{left-4*s,p0.y+row_h},true);
            dl->AddText(ImGui::GetFont(),size,{p0.x,cy-size*.5f},theme.text.to_u32(node_alpha),lbl.c_str());
            dl->PopClipRect();
        }
        const float stroke_w = node.style.border_width.value_or(1.f)*s;
        const auto edge = (node.style.border.set ? theme.border : lerp_color(theme.border,track_on,anim)).to_u32(node_alpha);
        if (fixed) {
            const ImVec2 c(cx,cy);
            if (node.switch_style == "power") {
                const auto ink = lerp_color(theme.text_muted,knob_col,anim).to_u32(node_alpha);
                dl->AddCircleFilled(c,radius,track_col.to_u32(node_alpha),32);
                if (stroke_w>0) dl->AddCircle(c,radius,edge,32,stroke_w);
                const float weight = (std::max)(1.f,radius*.14f);
                dl->PathArcTo(c,radius*.51f,-kPi*.31f,kPi*1.31f,24);
                dl->PathStroke(ink,0,weight);
                dl->AddLine({cx,cy-radius*.63f},{cx,cy},ink,weight);
            } else {
                dl->AddCircleFilled(c,radius,theme.bg.to_u32(node_alpha),32);
                if (stroke_w>0) dl->AddCircle(c,radius,edge,32,stroke_w);
                dl->AddCircleFilled(c,radius*.58f,track_col.to_u32(node_alpha),32);
                if (anim>.01f) dl->AddCircleFilled(c,radius*.88f,track_on.to_u32(.20f*anim*node_alpha),32);
            }
            if (hover) dl->AddCircle(c,radius+2*s,theme.text.to_u32(.45f*node_alpha),32,s);
        } else {
            const bool square = node.switch_style=="rocker" || (node.switch_style=="auto" && sharp);
            const bool outlined = node.switch_style=="outline";
            const bool slim = node.switch_style=="slim";
            const float half = slim ? radius*.28f : radius;
            const float corner = square ? (std::min)(theme.radius*s,half*.36f) : half;
            const ImVec2 a(left,cy-half), b(left+pill_w,cy+half);
            if (!outlined) dl->AddRectFilled(a,b,track_col.to_u32(node_alpha),corner);
            if (outlined || (stroke_w > 0 && !slim)) dl->AddRect(a,b,outlined ?
                lerp_color(theme.text_muted,track_on,anim).to_u32(node_alpha) : edge,corner,0,outlined ? (std::max)(s,stroke_w) : stroke_w);
            const float kr = node.thumb_size>0 ? (node.thumb_size*.5f*s) :
                slim ? radius*.8f : (std::max)(1.f,radius-(square?2.f:2.5f)*s);
            const float x = left+radius+anim*(pill_w-pill_h);
            const auto ink = outlined || slim ? lerp_color(theme.text_muted,
                node.thumb_color.set ? knob_col : track_on,anim) : knob_col;
            const auto cap = rctx.resolve_asset_texture(node.thumb_src);
            if (hover) dl->AddCircleFilled({x,cy},kr+4*s,ink.to_u32(.14f*node_alpha));
            if (cap.id) {
                draw_fitted_image(dl,cap,{x-kr,cy-kr},{x+kr,cy+kr},UiImageFit::Contain,
                    (node.thumb_color.set ? ink : UiColor::rgba(1,1,1,1)).to_u32(node_alpha),0);
            } else if (square) {
                dl->AddRectFilled({x-kr,cy-kr},{x+kr,cy+kr},ink.to_u32(node_alpha),corner*.67f);
                if (node.switch_style=="rocker") {
                    for(int i=-1;i<=1;++i) dl->AddLine({x+i*kr*.32f,cy-kr*.4f},
                        {x+i*kr*.32f,cy+kr*.4f},theme.bg.to_u32(node_alpha*.5f),s);
                }
            } else {
                dl->AddCircleFilled({x,cy+s},kr,IM_COL32(0,0,0,static_cast<int>(80*node_alpha)));
                dl->AddCircleFilled({x,cy},kr,ink.to_u32(node_alpha));
            }
        }
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Checkbox: {
        bool val = node.value != 0.0f;
        std::string raw_lbl = node.label;
        BoundWidgetSnapshot bw;
        if (!node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw)) {
            val = bw.bool_value;
            if (raw_lbl.empty()) raw_lbl = bw.label;
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) val = bv->as_bool(val);
        }
        const float box_sz = 18.0f * s;
        const float row_h = (std::max)(node.has_h ? node.h * s : box_sz + 4.0f * s, ImGui::GetTextLineHeight() + 4.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const bool clicked = hit("##checkbox", ImVec2(target_w, row_h));
        const bool hov = !disabled && ImGui::IsItemHovered();
        if (clicked) {
            val = !val;
            if (!node.bind_widget.empty()) {
                BoundWidgetWrite wr;
                wr.field = BoundWidgetWrite::Field::Bool;
                wr.bool_value = val;
                (void)rctx.write_widget(node.bind_widget, wr);
            }
            if (!node.bind.empty() || node.bind_widget.empty()) {
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                             rctx.surface->id, node.id, node.bind,
                                             JsonValue::make_bool(val), "change");
            }
        }
        const float anim = step_anim(nkey + ":chk", val ? 1.0f : 0.0f, 18.0f, rctx.env.dt);
        const float ht = step_anim(nkey + ":chov", hov ? 1.0f : 0.0f, 16.0f, rctx.env.dt);
        const ImVec2 bp0(p0.x, p0.y + (row_h - box_sz) * 0.5f);
        const ImVec2 bp1(bp0.x + box_sz, bp0.y + box_sz);
        const float brad = (std::min)(theme.radius * s, 4.0f * s);
        const UiColor bg = lerp_color(lerp_color(theme.surface, theme.accent, ht * 0.16f), theme.accent, anim);
        const UiColor bdr = lerp_color(theme.border, theme.accent, (std::max)(anim, ht * 0.8f));
        dl->AddRectFilled(bp0, bp1, bg.to_u32(node_alpha), brad);
        dl->AddRect(bp0, bp1, bdr.to_u32(node_alpha), brad, 0, (std::max)(1.0f, theme.border_width) * s);
        if (anim > 0.05f) {
            const uint32_t ck_col = ui_ink_on(theme.accent).to_u32(anim * node_alpha);
            const ImVec2 c0(bp0.x + box_sz * 0.22f, bp0.y + box_sz * 0.52f);
            const ImVec2 c1(bp0.x + box_sz * 0.43f, bp0.y + box_sz * 0.74f);
            const ImVec2 c2(bp0.x + box_sz * 0.78f, bp0.y + box_sz * 0.28f);
            dl->AddLine(c0, c1, ck_col, 2.0f * s);
            dl->AddLine(c1, c2, ck_col, 2.0f * s);
        }
        const std::string lbl = shape_str(raw_lbl.c_str());
        dl->AddText(ImVec2(bp1.x + 8.0f * s, p0.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f),
                    theme.text.to_u32(node_alpha), lbl.c_str());
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Icon: {
        const auto p = ImGui::GetCursorScreenPos();
        const float h = node.has_h ? (std::max)(4.f,node.h*s) : node.icon_size*s;
        const float w = node.has_w ? target_w : node.icon_size*s;
        const float side = (std::min)(w,h);
        draw_ui_icon(dl, node.icon, {p.x+(w-side)*.5f,p.y+(h-side)*.5f}, side,
                     (node.fill_color.set ? node.fill_color : theme.text).to_u32(node_alpha));
        ImGui::Dummy({w,h});
        maybe_tooltip();
        break;
    }
    case UiNodeKind::Chart: {
        const int chosen = draw_chart(dl, node, theme, state, target_w, s, node_alpha, disabled, rctx.resolve_theme_font("#readout"));
        if (chosen >= 0) {
            rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                rctx.surface->id, node.id, node.bind, JsonValue::make_number(chosen), "change");
        }
        maybe_tooltip();
        break;
    }
    case UiNodeKind::Ring:
    case UiNodeKind::Slider: {
        float lo = node.min_val;
        float hi = node.max_val > lo ? node.max_val : (lo + 1.0f);
        float val = std::clamp(node.value, lo, hi);
        std::string raw_lbl = node.label;
        BoundWidgetSnapshot bw;
        if (!node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw)) {
            if (bw.max_value > bw.min_value) {
                lo = bw.min_value;
                hi = bw.max_value;
            }
            val = std::clamp(bw.float_value, lo, hi);
            if (raw_lbl.empty()) raw_lbl = bw.label;
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                val = std::clamp(static_cast<float>(bv->as_number(val)), lo, hi);
            }
        }

        // The inverse must also drive the thumb, active arc and bipolar zero.
        const auto to_position = [&](float v) {
            const float norm = std::clamp((v - lo) / (hi - lo), 0.f, 1.f);
            const float t = node.response == 1.f ? norm : std::pow(norm, 1.f / node.response);
            return node.reverse ? 1.f - t : t;
        };
        const auto commit_fraction = [&](float t) {
            t = std::clamp(node.reverse ? 1.f - t : t, 0.f, 1.f);
            const float amount = node.response == 1.f ? t : std::pow(t, node.response);
            float next = lo + amount * (hi - lo);
            if (node.step > 0.0f && t > 0.0f && t < 1.0f)
                next = lo + std::round((next - lo) / node.step) * node.step;
            next = std::clamp(next, lo, hi);
            if (!std::isfinite(next) || std::fabs(next - val) < 1e-6f) return;
            if (!node.bind_widget.empty()) {
                BoundWidgetWrite wr;
                wr.field = BoundWidgetWrite::Field::Float;
                wr.float_value = next;
                if (!rctx.write_widget(node.bind_widget, wr)) return;
            }
            val = next;
            if (!node.bind.empty() || node.bind_widget.empty()) {
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                             rctx.surface->id, node.id, node.bind,
                                             JsonValue::make_number(val), "change");
            }
        };
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const UiColor tr_col = node.track_color.set ? node.track_color : theme.surface;
        const UiColor f0 = node.fill_color.set ? node.fill_color : theme.accent;
        const UiColor f1 = node.fill_gradient_end.set ? node.fill_gradient_end :
            (node.kind == UiNodeKind::Ring ? f0 : theme.accent_secondary);
        const auto edge = theme.border.to_u32(node_alpha);
        const float border = node.style.border_width.value_or(node.kind == UiNodeKind::Slider && sharp ? 1.0f : 0.0f) * s;
        const auto tex = rctx.resolve_asset_texture(node.image_path);
        if (node.kind == UiNodeKind::Ring) {
            const float r = std::clamp(node.radius, 12.0f, 1024.0f) * s;
            const float th = std::clamp(node.thickness * s, 2.0f, r);
            const float box = (r + th) * 2.0f + 4.0f * s;
            const ImVec2 center(p0.x + box * 0.5f, p0.y + box * 0.5f);
            const float a0 = std::fmod(node.start_angle, 360.0f) * (kPi / 180.0f);
            const float sweep = std::clamp(node.end_angle - node.start_angle, -360.0f, 360.0f) * (kPi / 180.0f);
            auto polar = [&](float angle, float rad) {
                return ImVec2(center.x + rad * std::cos(angle), center.y + rad * std::sin(angle));
            };
            const bool can_turn = node.dial && !disabled && std::fabs(sweep) > 0.001f;
            if (can_turn) {
                (void)ImGui::InvisibleButton("##dial", {box, box});
                if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    const auto m = ImGui::GetIO().MousePos;
                    const float dx = m.x - center.x, dy = m.y - center.y;
                    if (dx * dx + dy * dy > 9*s*s) {
                        const float angle = std::atan2(dy, dx);
                        const float turn = 2.0f * kPi;
                        const float delta = std::fmod((angle - a0) * (sweep < 0 ? -1.0f : 1.0f) + 2*turn, turn);
                        const float arc = std::fabs(sweep);
                        // Clamp the unpainted gap to its nearest endpoint.
                        commit_fraction(delta <= arc ? delta / arc : (delta - arc < turn - delta ? 1.0f : 0.0f));
                    }
                }
            } else ImGui::Dummy({box, box});
            const float norm = to_position(val);
            const float af = a0 + sweep * norm;
            const bool iris = !tex.id && node.face == "iris";
            const float inner = (std::max)(1.0f, r - th*0.5f - border - (node.ticks > 0 ? 6*s : 0));
            if (tex.id) {
                dl->AddImageRounded(tex.id, {center.x-inner,center.y-inner}, {center.x+inner,center.y+inner},
                                    {0,0}, {1,1}, UiColor::rgba(1,1,1,1).to_u32(node_alpha), inner);
            } else if (iris) {
                // A regular polygon forms the opening. Each moving blade runs
                // from one edge of the opening to the outer barrel.
                const float sector = (2*kPi)/node.blades;
                const float phase = norm*sector - kPi*.5f;
                const float rim = inner*.94f;
                const float opening = rim*(.73f-.59f*norm);
                dl->AddCircleFilled(center,inner,theme.bg.to_u32(node_alpha),64);
                for (int i=0;i<node.blades;++i) {
                    const float a=phase+sector*i, b=a+sector;
                    const float twist=sector*(.55f+norm*.3f);
                    const auto main=lerp_color(theme.surface,f0,.15f);
                    dl->AddQuadFilled(polar(a,opening),polar(a+twist,rim),polar(b+twist,rim),polar(b,opening),
                                      main.to_u32(node_alpha));
                    dl->AddLine(polar(a,opening),polar(a+twist,rim),theme.bg.to_u32(node_alpha),
                                (std::max)(1.f,inner*.027f));
                    dl->AddLine(polar(a,opening),polar(b,opening),f0.to_u32(.8f*node_alpha),s);
                }
            }
            const auto arc = [&](float from, float to, float weight, UiColor first, UiColor last) {
                if (std::fabs(to - from) * r < 0.15f) return;
                draw_gradient_arc(dl, center, r, from, to, weight, first, last, node_alpha);
                if (node.round_caps && std::fabs(to - from) < 2 * kPi - 0.001f) {
                    dl->AddCircleFilled(polar(from, r), weight * .5f, first.to_u32(node_alpha));
                    dl->AddCircleFilled(polar(to, r), weight * .5f, last.to_u32(node_alpha));
                }
            };
            const int count = (std::max)(1, node.segments);
            const float gap = count > 1 ? (std::min)(.94f, (node.segment_gap*s + (node.round_caps ? th : 0.f)) *
                count / (std::max)(.01f, r*std::fabs(sweep))) : 0.f;
            if (node.glow && norm > .002f) {
                draw_gradient_arc(dl, center, r, a0, af, th * 1.9f, f0, f1, 0.16f * node_alpha);
                draw_gradient_arc(dl, center, r, a0, af, th * 1.35f, f0, f1, 0.28f * node_alpha);
            }
            for (int i = 0; i < count; ++i) {
                const float begin = (i + gap*.5f) / count, end = (i + 1 - gap*.5f) / count;
                const float from = a0 + sweep * begin, to = a0 + sweep * end;
                if (border > 0) arc(from, to, th + 2*border, theme.border, theme.border);
                arc(from, to, th, tr_col, tr_col);
                if (norm > begin) {
                    const float fill = (std::min)(end, norm);
                    arc(from, a0 + sweep*fill, th, lerp_color(f0, f1, begin/norm), lerp_color(f0, f1, fill/norm));
                }
            }
            for (int tick = 0; node.ticks > 0 && tick <= node.ticks; ++tick) {
                const float a = a0 + sweep * tick / node.ticks;
                dl->AddLine(polar(a, r - th*0.5f - 2*s), polar(a, r - th*0.5f - (tick%4 ? 4 : 6)*s),
                            theme.text_muted.to_u32(node_alpha), 1.2f*s);
            }
            const auto pointer_color = node.thumb_color.set ? node.thumb_color : theme.text;
            if (node.dial && node.pointer != "none") {
                const auto cap = rctx.resolve_asset_texture(node.thumb_src);
                if (cap.id) {
                    const auto at = polar(af,r);
                    const float size = node.thumb_size > 0 ? node.thumb_size*.5f*s : th*.75f + 2*s;
                    draw_fitted_image(dl,cap,{at.x-size,at.y-size},{at.x+size,at.y+size},UiImageFit::Contain,
                        (node.thumb_color.set ? pointer_color : UiColor::rgba(1,1,1,1)).to_u32(node_alpha),0);
                } else if (node.pointer == "dot") {
                    const float size = node.thumb_size > 0 ? node.thumb_size*.5f*s : th*.55f + 2*s;
                    dl->AddCircleFilled(polar(af, r), size, f0.to_u32(node_alpha));
                    dl->AddCircleFilled(polar(af, r), size*.64f, pointer_color.to_u32(node_alpha));
                } else {
                    const float len = (node.pointer == "needle" ? 0.0f : .52f) * inner;
                    const float end = iris ? inner*.88f : r + th*.5f + 1*s;
                    const float pen = std::clamp(node.thumb_size > 0 ? node.thumb_size : 2.5f, 1.f, 12.f) * s;
                    const auto col = pointer_color.to_u32(node_alpha);
                    dl->AddLine(polar(af, len), polar(af, end), col, pen);
                    dl->AddCircleFilled(polar(af, len), node.pointer == "needle" ? pen*1.6f : pen*.5f, col);
                    dl->AddCircleFilled(polar(af, end), pen*.5f, col);
                }
            }
            const auto label = shape_str(node.hide_label ? "" : raw_lbl.c_str());
            const auto ink = theme.text;
            if (node.show_value) {
                const std::string vstr = node.format.empty()
                    ? (std::to_string(static_cast<int>(std::lround((val - lo) * 100.0f / (hi - lo)))) + "%")
                    : format_meter_value(node.format, val, lo, hi);
                const float size = (node.value_size > 0 ? node.value_size*s : ImGui::GetFontSize());
                auto* font = node.value_size >= 20 ? rctx.resolve_theme_font("#readout") : nullptr;
                if (!font || !font_has_all_glyphs(font,vstr.c_str())) font = ImGui::GetFont();
                const auto text_size = font->CalcTextSizeA(size, FLT_MAX, 0, vstr.c_str());
                const float shift = label.empty() ? 0.f : node.style.font_size.value_or(13.f)*s*.6f;
                dl->AddText(font, size, {center.x-text_size.x*.5f, center.y-size*.5f-shift},
                            ink.to_u32(node_alpha), vstr.c_str());
            }
            if (!label.empty()) {
                const float size = node.style.font_size ? *node.style.font_size*s : ImGui::GetFontSize();
                auto* font = ImGui::GetFont();
                const auto text_size = font->CalcTextSizeA(size, FLT_MAX, 0, label.c_str());
                const float shift = node.show_value ? (node.value_size > 0 ? node.value_size*s : ImGui::GetFontSize())*.55f : 0.f;
                dl->AddText(font, size, {center.x-text_size.x*.5f, center.y-size*.5f+shift},
                            theme.text_muted.to_u32(node_alpha), label.c_str());
            }
            maybe_tooltip();
            break;
        }

        const bool vert = node.slider_vertical;
        const bool block = node.thumb == "block" || (node.thumb == "auto" && sharp);
        const bool meter = node.thumb == "meter";
        const float label_size = node.style.font_size ? *node.style.font_size*s : ImGui::GetFontSize();
        const float value_size = node.value_size > 0 ? node.value_size*s : label_size;
        const float text_h = (std::max)(node.hide_label ? 0.f : label_size,node.show_value ? value_size : 0.f);
        const float track = node.track_size * s;
        const float knob = node.thumb_size > 0 ? (std::max)(2.f,node.thumb_size*.5f)*s : (std::max)(7.5f*s, track*0.5f + 2*s);
        const float inset = meter ? 0.0f : (block ? 4*s : knob);
        const float w = vert && !node.has_w ? (std::min)(target_w, 48*s) : target_w;
        const float above = (!node.hide_label || (!vert && node.show_value)) ? text_h+5*s : 0;
        const float below = vert && node.show_value ? text_h+3*s : 0;
        const float h = (std::max)(vert ? 48*s : (std::max)(2*knob,track),
            node.has_h ? node.h*s - above - below : (vert ? 135*s : 2*knob));
        const ImVec2 corner(p0.x, p0.y + above);
        const ImVec2 mid(corner.x+w/2, corner.y+h/2);
        const float length = (std::max)(1.0f, (vert ? h : w) - 2*inset);
        const auto at = [&](float t, float offset) {
            return vert ? ImVec2(mid.x+offset,mid.y+(0.5f-t)*length)
                        : ImVec2(mid.x+(t-0.5f)*length,mid.y+offset);
        };
        const auto tl = at(vert ? 1.0f : 0.0f, -track/2), br = at(vert ? 0.0f : 1.0f, track/2);
        ImGui::SetCursorScreenPos(corner);
        (void)ImGui::InvisibleButton("##slider", {w,h});
        const bool active = !disabled && ImGui::IsItemActive();
        const bool hover = !disabled && ImGui::IsItemHovered();
        if (active && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const auto mouse = ImGui::GetIO().MousePos;
            commit_fraction((vert ? br.y-mouse.y : mouse.x-tl.x) / length);
        }
        const float norm = to_position(val);
        const float rad = (std::min)(theme.radius*s, track/2);
        const auto tip = at(norm, 0.0f);
        const auto tc = tr_col.to_u32(node_alpha);
        const bool bipolar = node.track_style == "bipolar";
        const float neutral = bipolar ? (lo < 0 && hi > 0 ? to_position(0.f) : .5f) : 0;
        const float begin = (std::min)(neutral, norm), end = (std::max)(neutral, norm);
        const auto draw_band = [&](float t0, float t1, bool lit) {
            if (t1 <= t0) return;
            const auto a = at(vert ? t1 : t0, -track/2), b = at(vert ? t0 : t1, track/2);
            const float rounding = (std::min)(rad, (t1-t0)*length*.5f);
            if (!lit) {
                dl->AddRectFilled(a, b, tc, rounding);
                return;
            }
            const float denom = (std::max)(.0001f, end - begin);
            const auto c0 = lerp_color(f0, f1, (t0-begin)/denom), c1 = lerp_color(f0, f1, (t1-begin)/denom);
            draw_gradient_rect_filled(dl, a, b, vert ? c1 : c0, vert ? c0 : c1, rounding, !vert, node_alpha);
            if (tex.id) {
                dl->PushClipRect(a,b,true);
                draw_fitted_image(dl,tex,tl,br,node.image_fit,UiColor::rgba(1,1,1,1).to_u32(node_alpha),rad);
                dl->PopClipRect();
            }
        };
        if (node.track_style == "ruler") {
            const int count = node.segments > 1 ? node.segments : 40;
            const float pen = std::clamp(length/count - node.segment_gap*s, .7f, 2.f*s);
            const float baseline = track*.5f;
            for (int i=0;i<=count;++i) {
                const float t=static_cast<float>(i)/count;
                const float span = i%10==0 ? track : i%5==0 ? track*.69f : track*.4f;
                const auto ink = t<=norm ? lerp_color(f0,f1,t).to_u32(node_alpha) : tc;
                dl->AddLine(at(t,baseline),at(t,baseline-span),ink,pen);
            }
        } else if (node.track_style == "wave" || node.track_style == "segments" || node.track_style == "dots") {
            const int count = node.segments > 1 ? node.segments : 28;
            const float cell = length / count;
            const float gap = (std::min)(cell*.92f, node.segment_gap*s);
            for (int i = 0; i < count; ++i) {
                const float t0 = (i*cell + .5f*gap) / length, t1 = ((i+1)*cell - .5f*gap) / length;
                const float pct = (i + .5f)/count;
                if (node.track_style == "segments") {
                    draw_band(t0, t1, false);
                    draw_band(t0, (std::min)(t1, norm), true);
                    continue;
                }
                const auto color = pct <= norm ? lerp_color(f0, f1, pct).to_u32(node_alpha) : tc;
                const float wid = (std::max)(1.f, (std::min)(cell - gap, track));
                if (node.track_style == "dots") {
                    dl->AddCircleFilled(at(pct,0), wid/2, color, 12);
                } else {
                    const float amp = .3f + .7f*std::fabs(std::sin(i*.67f)*.6f + std::cos(i*1.73f)*.4f);
                    const float half = (std::max)(.1f, .5f * (amp*track - wid));
                    dl->AddLine(at(pct,-half), at(pct,half), color, wid);
                    dl->AddCircleFilled(at(pct,-half), wid/2, color, 10);
                    dl->AddCircleFilled(at(pct,half), wid/2, color, 10);
                }
            }
        } else {
            draw_band(0, 1, false);
            if ((end-begin)*length > .5f) draw_band(begin, end, true);
            if (border > 0) dl->AddRect(tl, br, edge, rad, 0, border);
            if (bipolar) dl->AddLine(at(neutral,-track/2-3*s),at(neutral,track/2+3*s),
                                     theme.text_muted.to_u32(node_alpha),1.25f*s);
        }
        for (int i = 1; i < node.ticks; ++i) {
            const float pct = static_cast<float>(i)/node.ticks;
            dl->AddLine(at(pct,-track/2), at(pct,track/2), theme.surface.to_u32(0.9f*node_alpha), 1.5f*s);
        }
        if (!meter) {
            const float ht = step_anim(nkey + ":hov", active ? 1.0f : (hover ? 0.55f : 0.0f), 16.0f, rctx.env.dt);
            if (ht > 0.05f) dl->AddCircleFilled(tip, knob+4*s*ht, f0.to_u32(0.23f*ht*node_alpha));
            const auto ink = (node.thumb_color.set ? node.thumb_color : theme.text).to_u32(node_alpha);
            const auto cap_image = rctx.resolve_asset_texture(node.thumb_src);
            if (cap_image.id) {
                draw_fitted_image(dl,cap_image,{tip.x-knob,tip.y-knob},{tip.x+knob,tip.y+knob},UiImageFit::Contain,
                    node.thumb_color.set ? ink : UiColor::rgba(1,1,1,1).to_u32(node_alpha),0);
            } else if (node.thumb == "fader") {
                const float hw = vert ? knob : knob * .46f;
                const float hh = vert ? knob * .46f : knob;
                dl->AddRectFilled({tip.x-hw,tip.y-hh}, {tip.x+hw,tip.y+hh}, ink, knob*.35f);
                const ImVec2 stroke = vert ? ImVec2(knob*.48f,0) : ImVec2(0,knob*.48f);
                dl->AddLine({tip.x-stroke.x,tip.y-stroke.y}, {tip.x+stroke.x,tip.y+stroke.y},
                            theme.bg.to_u32(node_alpha*.8f), 1.5f*s);
            } else if (node.thumb == "hollow") {
                dl->AddCircleFilled(tip, knob, theme.bg.to_u32(node_alpha));
                dl->AddCircle(tip, knob - s, ink, 32, 2.5f*s);
            } else if (node.thumb == "diamond") {
                dl->AddQuadFilled({tip.x,tip.y-knob},{tip.x+knob,tip.y},
                                  {tip.x,tip.y+knob},{tip.x-knob,tip.y},ink);
            } else if (block || node.thumb == "line") {
                const float span = node.thumb == "line" ? 1.6f*s : 4*s;
                const auto half = vert ? ImVec2(knob,span) : ImVec2(span,knob);
                dl->AddRectFilled({tip.x-half.x,tip.y-half.y},{tip.x+half.x,tip.y+half.y},
                                   ink, (std::min)(rad,3*s));
            } else {
                dl->AddCircleFilled(tip, knob, ink);
                dl->AddCircle(tip, knob, f0.to_u32(node_alpha), 0, 1.5f*s);
            }
        }
        const auto label = shape_str(raw_lbl.c_str());
        const auto value = format_meter_value(node.format, val, lo, hi);
        auto* font = ImGui::GetFont();
        auto* numbers = node.value_size >= 20 ? rctx.resolve_theme_font("#readout") : nullptr;
        if (!numbers || !font_has_all_glyphs(numbers,value.c_str())) numbers = font;
        const auto sz = numbers->CalcTextSizeA(value_size, FLT_MAX, 0, value.c_str());
        const auto lsz = font->CalcTextSizeA(label_size, FLT_MAX, 0, label.c_str());
        const float value_y = vert ? corner.y+h+3*s : p0.y+(text_h-value_size)*.5f;
        if (!node.hide_label) dl->AddText(font,label_size,{vert ? mid.x-lsz.x/2 : p0.x,p0.y+(text_h-label_size)*.5f},
                                          theme.text.to_u32(node_alpha),label.c_str());
        if (node.show_value) dl->AddText(numbers,value_size,{vert ? mid.x-sz.x/2 : p0.x+w-sz.x,value_y},
                                          theme.text_muted.to_u32(node_alpha),value.c_str());
        maybe_tooltip();
        if (vert && node.show_value) { ImGui::SetCursorScreenPos({p0.x,value_y}); ImGui::Dummy({w,text_h}); }
        break;
    }

    case UiNodeKind::Segmented: {
        BoundWidgetSnapshot bw;
        const bool bound_mod = !node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw);
        const std::vector<std::string>& opts = (bound_mod && !bw.items.empty()) ? bw.items : node.options;
        if (opts.empty()) break;
        int cur_idx = 0;
        std::string cur = opts[0];
        if (bound_mod) {
            cur_idx = std::clamp(bw.int_value, 0, static_cast<int>(opts.size()) - 1);
            cur = opts[static_cast<size_t>(cur_idx)];
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) {
                    cur = bv->str_val;
                    for (size_t i = 0; i < opts.size(); ++i) {
                        if (opts[i] == cur) { cur_idx = static_cast<int>(i); break; }
                    }
                } else if (bv->is_number()) {
                    const int idx = static_cast<int>(bv->num_val);
                    if (idx >= 0 && idx < static_cast<int>(opts.size())) {
                        cur_idx = idx;
                        cur = opts[static_cast<size_t>(idx)];
                    }
                }
            }
        }
        const std::string& hdr_lbl = !node.label.empty() ? node.label : (bound_mod ? bw.label : node.label);
        if (!hdr_lbl.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
            ImGui::TextUnformatted(shape_imgui_text(hdr_lbl.c_str()).c_str());
            ImGui::PopStyleColor();
        }
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float h = 28.0f * s;
        const float rad = (std::min)(theme.radius * s, h * 0.5f);
        const float seg_inset = sharp ? (1.0f * s) : (2.0f * s);
        const float seg_inner_rad = sharp ? (std::max)(0.0f, rad - 1.0f * s) : (std::max)(2.0f, rad - 2.0f * s);
        const float seg_bw = (theme.border_width > 0.05f ? theme.border_width : 1.0f) * s;
        dl->AddRectFilled(p0, ImVec2(p0.x + target_w, p0.y + h), theme.surface.to_u32(node_alpha), rad);
        dl->AddRect(p0, ImVec2(p0.x + target_w, p0.y + h), theme.border.to_u32(0.75f * node_alpha), rad, 0, seg_bw);
        const float seg_w = target_w / static_cast<float>(opts.size());
        for (size_t i = 0; i < opts.size(); ++i) {
            const bool sel = (static_cast<int>(i) == cur_idx);
            const ImVec2 sp0(p0.x + seg_w * static_cast<float>(i) + seg_inset, p0.y + seg_inset);
            const ImVec2 sp1(p0.x + seg_w * static_cast<float>(i + 1) - seg_inset, p0.y + h - seg_inset);
            ImGui::SetCursorScreenPos(sp0);
            ImGui::PushID(static_cast<int>(i));
            const bool clicked = hit("##seg", ImVec2((std::max)(8.0f, sp1.x - sp0.x), sp1.y - sp0.y));
            ImGui::PopID();
            if (clicked) {
                cur_idx = static_cast<int>(i);
                cur = opts[i];
                if (!node.bind_widget.empty()) {
                    BoundWidgetWrite wr;
                    wr.field = BoundWidgetWrite::Field::Int;
                    wr.int_value = cur_idx;
                    (void)rctx.write_widget(node.bind_widget, wr);
                }
                if (!node.bind.empty() || node.bind_widget.empty()) {
                    rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                                 rctx.surface->id, node.id, node.bind,
                                                 JsonValue::make_string(cur), "change");
                }
            }
            const float st = step_anim(nkey + ":s_" + std::to_string(i), sel ? 1.0f : 0.0f, 16.0f, rctx.env.dt);
            if (st > 0.01f) {
                draw_gradient_rect_filled(dl, sp0, sp1, theme.accent, theme.accent_secondary,
                                          seg_inner_rad, true, st * node_alpha);
            }
            const auto on_segment = node.style.selected_color.set ? node.style.selected_color :
                node.style.text.set ? theme.text : ui_ink_on(theme.accent);
            const std::string olbl = shape_str(opts[i].c_str());
            const ImVec2 osz = ImGui::CalcTextSize(olbl.c_str());
            dl->AddText(ImVec2(sp0.x + ((sp1.x - sp0.x) - osz.x) * 0.5f, sp0.y + ((sp1.y - sp0.y) - osz.y) * 0.5f),
                        lerp_color(theme.text_muted, on_segment, st).to_u32(node_alpha), olbl.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + h));
        ImGui::Dummy(ImVec2(target_w, 0.0f));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Dropdown: {
        BoundWidgetSnapshot bw;
        const bool bound_mod = !node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw);
        const std::vector<std::string>& opts = (bound_mod && !bw.items.empty()) ? bw.items : node.options;
        int cur_idx = 0;
        std::string cur = opts.empty() ? "" : opts[0];
        if (bound_mod && !opts.empty()) {
            cur_idx = std::clamp(bw.int_value, 0, static_cast<int>(opts.size()) - 1);
            cur = opts[static_cast<size_t>(cur_idx)];
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) {
                    cur = bv->str_val;
                    for (size_t i = 0; i < opts.size(); ++i) {
                        if (opts[i] == cur) { cur_idx = static_cast<int>(i); break; }
                    }
                } else if (bv->is_number()) {
                    const int idx = static_cast<int>(bv->num_val);
                    if (idx >= 0 && idx < static_cast<int>(opts.size())) {
                        cur_idx = idx;
                        cur = opts[static_cast<size_t>(idx)];
                    }
                }
            }
        }
        const std::string& hdr_lbl = !node.label.empty() ? node.label : (bound_mod ? bw.label : node.label);
        if (!hdr_lbl.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
            ImGui::TextUnformatted(shape_imgui_text(hdr_lbl.c_str()).c_str());
            ImGui::PopStyleColor();
        }
        ImGui::SetNextItemWidth(target_w);
        ImGui::BeginDisabled(disabled);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, theme.radius * s);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, theme.radius * s);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, theme.border_width * s);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, to_imvec4(theme.surface, node_alpha));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, to_imvec4(theme.bg, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(theme.border, node_alpha));
        if (ImGui::BeginCombo("##dd", shape_imgui_text(cur.c_str()).c_str())) {
            for (size_t i = 0; i < opts.size(); ++i) {
                const bool sel = (static_cast<int>(i) == cur_idx);
                if (ImGui::Selectable(shape_imgui_text(opts[i].c_str()).c_str(), sel)) {
                    if (!node.bind_widget.empty()) {
                        BoundWidgetWrite wr;
                        wr.field = BoundWidgetWrite::Field::Int;
                        wr.int_value = static_cast<int32_t>(i);
                        (void)rctx.write_widget(node.bind_widget, wr);
                    }
                    if (!node.bind.empty() || node.bind_widget.empty()) {
                        rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                                     rctx.surface->id, node.id, node.bind,
                                                     JsonValue::make_string(opts[i]), "change");
                    }
                }
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(3);
        ImGui::EndDisabled();
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Listbox: {
        BoundWidgetSnapshot bw;
        const bool bound_mod = !node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw);
        const std::vector<std::string>& raw_items = (bound_mod && !bw.items.empty()) ? bw.items : node.options;
        int selected_idx = -1;
        if (bound_mod) {
            selected_idx = bw.int_value;
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_number()) {
                    selected_idx = static_cast<int>(bv->num_val);
                } else if (bv->is_string()) {
                    for (size_t i = 0; i < raw_items.size(); ++i) {
                        if (raw_items[i] == bv->str_val) { selected_idx = static_cast<int>(i); break; }
                    }
                }
            }
        }

        struct ParsedLbRow {
            std::string cat;
            std::string label;
            int raw_idx = 0;
        };
        std::vector<ParsedLbRow> rows;
        rows.reserve(raw_items.size());
        std::vector<std::string> categories;
        for (size_t i = 0; i < raw_items.size(); ++i) {
            ParsedLbRow row;
            row.raw_idx = static_cast<int>(i);
            split_listbox_entry(raw_items[i], row.cat, row.label);
            if (!row.cat.empty() &&
                std::find(categories.begin(), categories.end(), row.cat) == categories.end()) {
                categories.push_back(row.cat);
            }
            rows.push_back(std::move(row));
        }
        std::sort(categories.begin(), categories.end());

        const std::string& hdr_lbl = !node.label.empty() ? node.label : (bound_mod ? bw.label : node.label);
        std::string& flt_str = listbox_filters_[nkey];
        int& cat_idx = listbox_cat_idx_[nkey];
        if (cat_idx < 0 || cat_idx > static_cast<int>(categories.size())) cat_idx = 0;

        ImGui::BeginDisabled(disabled);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, theme.radius * s);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, theme.border_width * s);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, to_imvec4(theme.surface, node_alpha));
        ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(theme.border, node_alpha));

        if (node.show_search) {
            char fbuf[128]{};
            const size_t fn = (std::min)(flt_str.size(), sizeof(fbuf) - 1);
            if (fn) std::memcpy(fbuf, flt_str.data(), fn);
            ImGui::SetNextItemWidth(target_w);
            const char* hint = node.placeholder.empty() ? "Search..." : node.placeholder.c_str();
            if (ImGui::InputTextWithHint("##lb_flt", hint, fbuf, sizeof(fbuf))) {
                flt_str = fbuf;
            }
        }
        if (categories.size() > 1) {
            const std::string preview = (cat_idx == 0) ? "All" : categories[static_cast<size_t>(cat_idx - 1)];
            ImGui::SetNextItemWidth(target_w);
            if (ImGui::BeginCombo("##lb_cat", shape_imgui_text(preview.c_str()).c_str())) {
                if (ImGui::Selectable("All", cat_idx == 0)) cat_idx = 0;
                for (size_t ci = 0; ci < categories.size(); ++ci) {
                    const int iv = static_cast<int>(ci + 1);
                    if (ImGui::Selectable(shape_imgui_text(categories[ci].c_str()).c_str(), cat_idx == iv)) {
                        cat_idx = iv;
                    }
                }
                ImGui::EndCombo();
            }
        }
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);

        const std::string wanted_cat = (cat_idx > 0 && static_cast<size_t>(cat_idx - 1) < categories.size())
            ? categories[static_cast<size_t>(cat_idx - 1)] : std::string{};
        std::vector<const ParsedLbRow*> matches;
        matches.reserve(rows.size());
        for (const auto& r : rows) {
            if (!wanted_cat.empty() && r.cat != wanted_cat) continue;
            if (node.show_search && !flt_str.empty() &&
                !contains_ci_local(r.label, flt_str) && !contains_ci_local(r.cat, flt_str)) {
                continue;
            }
            matches.push_back(&r);
        }

        if (!hdr_lbl.empty()) {
            const std::string count_txt = shape_str(hdr_lbl.c_str()) + " (" +
                std::to_string(matches.size()) + "/" + std::to_string(rows.size()) + ")";
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
            ImGui::TextUnformatted(count_txt.c_str());
            ImGui::PopStyleColor();
        }

        const float list_h = node.has_h ? (node.h * s)
            : (node.style.height ? (*node.style.height * s) : (180.0f * s));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme.radius * s);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, theme.border_width * s);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, to_imvec4(theme.surface, 0.85f * node_alpha));
        ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(theme.border, node_alpha));
        const std::string cid = "##lb_box_" + node.id;
        if (ImGui::BeginChild(cid.c_str(), ImVec2(target_w, (std::max)(48.0f * s, list_h)), ImGuiChildFlags_Borders)) {
            if (matches.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
                ImGui::TextUnformatted("No matching items");
                ImGui::PopStyleColor();
            } else {
                for (const auto* rp : matches) {
                    ImGui::PushID(rp->raw_idx);
                    const std::string row_txt = (wanted_cat.empty() && !rp->cat.empty())
                        ? ("[" + shape_str(rp->cat.c_str()) + "] " + shape_str(rp->label.c_str()))
                        : shape_str(rp->label.c_str());
                    if (ImGui::Selectable(row_txt.c_str(), selected_idx == rp->raw_idx)) {
                        selected_idx = rp->raw_idx;
                        if (!node.bind_widget.empty()) {
                            BoundWidgetWrite wr;
                            wr.field = BoundWidgetWrite::Field::Int;
                            wr.int_value = rp->raw_idx;
                            (void)rctx.write_widget(node.bind_widget, wr);
                        }
                        if (!node.bind.empty() || node.bind_widget.empty()) {
                            rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                                         rctx.surface->id, node.id, node.bind,
                                                         JsonValue::make_number(static_cast<double>(rp->raw_idx)), "change");
                        }
                    }
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
        ImGui::EndDisabled();
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Color: {
        UiColor col = node.fill_color.set ? node.fill_color : theme.accent;
        std::string raw_lbl = node.label;
        BoundWidgetSnapshot bw;
        if (!node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw)) {
            col = UiColor::rgba(bw.color[0], bw.color[1], bw.color[2], bw.color[3]);
            if (raw_lbl.empty()) raw_lbl = bw.label;
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) (void)parse_ui_color(*bv, col);
        }
        float rgba[4]{col.r, col.g, col.b, col.a};
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float sw_w = 42.0f * s;
        const float row_h = 24.0f * s;
        dl->AddText(ImVec2(p0.x, p0.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f),
                    theme.text.to_u32(node_alpha), shape_imgui_text(raw_lbl.c_str()).c_str());
        const ImVec2 sp0(p0.x + target_w - sw_w, p0.y + 2.0f * s);
        const ImVec2 sp1(p0.x + target_w, p0.y + row_h - 2.0f * s);
        const float sw_rad = (std::min)(theme.radius * s, 4.0f * s);
        dl->AddRectFilled(sp0, sp1, col.to_u32(node_alpha), sw_rad);
        dl->AddRect(sp0, sp1, theme.border.to_u32(node_alpha), sw_rad, 0, 1.0f * s);
        ImGui::SetCursorScreenPos(sp0);
        if (hit("##swatch", ImVec2(sw_w, row_h - 4.0f * s))) {
            ImGui::OpenPopup("##color_pop");
        }
        if (ImGui::BeginPopup("##color_pop")) {
            if (ImGui::ColorPicker4("##cp4", rgba, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf)) {
                if (!node.bind_widget.empty()) {
                    BoundWidgetWrite wr;
                    wr.field = BoundWidgetWrite::Field::Color;
                    for (int ci = 0; ci < 4; ++ci) wr.color[ci] = rgba[ci];
                    (void)rctx.write_widget(node.bind_widget, wr);
                }
                if (!node.bind.empty() || node.bind_widget.empty()) {
                    rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                                 rctx.surface->id, node.id, node.bind,
                                                 JsonValue::make_string(color_to_hex_rgba(rgba)), "change");
                }
            }
            ImGui::EndPopup();
        }
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + row_h));
        ImGui::Dummy(ImVec2(target_w, 0.0f));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Input: {
        std::string cur = node.text;
        std::string raw_lbl = node.label;
        BoundWidgetSnapshot bw;
        if (!node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw)) {
            cur = bw.text_value;
            if (raw_lbl.empty()) raw_lbl = bw.label;
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) cur = bv->str_val;
            }
        }
        if (input_synced_[nkey] != cur) {
            input_buffers_[nkey] = cur;
            input_synced_[nkey] = cur;
        }
        char buf[256]{};
        const auto& src = input_buffers_[nkey];
        const size_t n = (std::min)(src.size(), sizeof(buf) - 1);
        if (n) std::memcpy(buf, src.data(), n);
        if (!raw_lbl.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
            ImGui::TextUnformatted(shape_imgui_text(raw_lbl.c_str()).c_str());
            ImGui::PopStyleColor();
        }
        ImGui::SetNextItemWidth(target_w);
        ImGui::BeginDisabled(disabled);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, theme.radius * s);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, theme.border_width * s);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, to_imvec4(theme.surface, node_alpha));
        ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(theme.border, node_alpha));
        const bool changed = ImGui::InputTextWithHint("##inp", node.placeholder.c_str(), buf, sizeof(buf));
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
        ImGui::EndDisabled();
        if (changed) {
            input_buffers_[nkey] = buf;
            input_synced_[nkey] = buf;
            if (!node.bind_widget.empty()) {
                BoundWidgetWrite wr;
                wr.field = BoundWidgetWrite::Field::Text;
                wr.text_value = buf;
                (void)rctx.write_widget(node.bind_widget, wr);
            }
            if (!node.bind.empty() || node.bind_widget.empty()) {
                rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                             rctx.surface->id, node.id, node.bind,
                                             JsonValue::make_string(buf), "change");
            }
        }
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Hotkey: {
        std::string cur = node.text;
        std::string raw_lbl = node.label;
        BoundWidgetSnapshot bw;
        if (!node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw)) {
            cur = bw.text_value;
            if (raw_lbl.empty()) raw_lbl = bw.label;
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) {
                if (bv->is_string()) cur = bv->str_val;
            }
        }
        const bool is_cap = (capturing_hotkey_key_ == nkey);
        if (is_cap && !disabled) {
            char out_chord[64]{};
            bool cancelled = false, cleared = false;
            if (poll_imgui_hotkey_capture(ImGui::GetIO(),
                                          [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); },
                                          out_chord, sizeof(out_chord), &cancelled, &cleared)) {
                capturing_hotkey_key_.clear();
                if (!node.bind_widget.empty()) {
                    BoundWidgetWrite wr;
                    wr.field = BoundWidgetWrite::Field::Text;
                    wr.text_value = out_chord;
                    (void)rctx.write_widget(node.bind_widget, wr);
                }
                if (!node.bind.empty() || node.bind_widget.empty()) {
                    rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                                 rctx.surface->id, node.id, node.bind,
                                                 JsonValue::make_string(out_chord), "change");
                }
                cur = out_chord;
            } else if (cancelled) {
                capturing_hotkey_key_.clear();
            } else if (cleared) {
                capturing_hotkey_key_.clear();
                if (!node.bind_widget.empty()) {
                    BoundWidgetWrite wr;
                    wr.field = BoundWidgetWrite::Field::Text;
                    wr.text_value.clear();
                    (void)rctx.write_widget(node.bind_widget, wr);
                }
                if (!node.bind.empty() || node.bind_widget.empty()) {
                    rctx.store.apply_bound_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                                 rctx.surface->id, node.id, node.bind,
                                                 JsonValue::make_string(""), "change");
                }
                cur.clear();
            }
        }
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float row_h = 26.0f * s;
        const float btn_w = (std::min)(120.0f * s, target_w * 0.5f);
        dl->AddText(ImVec2(p0.x, p0.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f),
                    theme.text.to_u32(node_alpha), shape_imgui_text(raw_lbl.c_str()).c_str());
        const ImVec2 bp0(p0.x + target_w - btn_w, p0.y);
        const ImVec2 bp1(p0.x + target_w, p0.y + row_h);
        ImGui::SetCursorScreenPos(bp0);
        if (hit("##hk", ImVec2(btn_w, row_h))) {
            capturing_hotkey_key_ = is_cap ? "" : nkey;
        }
        const UiColor bg = is_cap ? theme.accent : theme.surface;
        const float hk_rad = (std::min)(theme.radius * s, 4.0f * s);
        dl->AddRectFilled(bp0, bp1, bg.to_u32(is_cap ? 0.35f * node_alpha : node_alpha), hk_rad);
        dl->AddRect(bp0, bp1, (is_cap ? theme.accent : theme.border).to_u32(node_alpha), hk_rad, 0, 1.0f * s);
        const std::string display = is_cap ? "Press key..." : (cur.empty() ? "None" : cur);
        const ImVec2 dsz = ImGui::CalcTextSize(display.c_str());
        dl->AddText(ImVec2(bp0.x + (btn_w - dsz.x) * 0.5f, bp0.y + (row_h - dsz.y) * 0.5f),
                    theme.text.to_u32(node_alpha), display.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + row_h));
        ImGui::Dummy(ImVec2(target_w, 0.0f));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::XyPad: {
        float xlo = node.min_x, xhi = node.max_x > xlo ? node.max_x : (xlo + 1.0f);
        float ylo = node.min_y, yhi = node.max_y > ylo ? node.max_y : (ylo + 1.0f);
        float vx = (xlo + xhi) * 0.5f;
        float vy = (ylo + yhi) * 0.5f;
        BoundWidgetSnapshot bwx, bwy;
        if (!node.bind_widget_x.empty() && rctx.read_widget(node.bind_widget_x, bwx)) {
            if (bwx.max_value > bwx.min_value) { xlo = bwx.min_value; xhi = bwx.max_value; }
            vx = bwx.float_value;
        } else if (!node.bind_x.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind_x)) vx = static_cast<float>(bv->as_number(vx));
        }
        if (!node.bind_widget_y.empty() && rctx.read_widget(node.bind_widget_y, bwy)) {
            if (bwy.max_value > bwy.min_value) { ylo = bwy.min_value; yhi = bwy.max_value; }
            vy = bwy.float_value;
        } else if (!node.bind_y.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind_y)) vy = static_cast<float>(bv->as_number(vy));
        }
        vx = std::clamp(vx, xlo, xhi);
        vy = std::clamp(vy, ylo, yhi);

        if (!node.label.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(theme.text_muted, node_alpha));
            ImGui::TextUnformatted(shape_imgui_text(node.label.c_str()).c_str());
            ImGui::PopStyleColor();
        }
        const float pad_w = node.has_w ? (node.w * s) : target_w;
        const float pad_h = node.has_h ? (node.h * s) : (132.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + pad_w, p0.y + pad_h);
        (void)ImGui::InvisibleButton("##xypad", ImVec2(pad_w, pad_h));
        if (!disabled && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const ImVec2 m = ImGui::GetIO().MousePos;
            const float nx = std::clamp((m.x - p0.x) / (std::max)(1.0f, pad_w), 0.0f, 1.0f);
            const float ny = 1.0f - std::clamp((m.y - p0.y) / (std::max)(1.0f, pad_h), 0.0f, 1.0f);
            const float next_x = xlo + nx * (xhi - xlo);
            const float next_y = ylo + ny * (yhi - ylo);
            if (std::fabs(next_x - vx) > 1e-4f || std::fabs(next_y - vy) > 1e-4f) {
                vx = next_x;
                vy = next_y;
                if (!node.bind_widget_x.empty()) {
                    BoundWidgetWrite wrx;
                    wrx.field = BoundWidgetWrite::Field::Float;
                    wrx.float_value = vx;
                    (void)rctx.write_widget(node.bind_widget_x, wrx);
                }
                if (!node.bind_widget_y.empty()) {
                    BoundWidgetWrite wry;
                    wry.field = BoundWidgetWrite::Field::Float;
                    wry.float_value = vy;
                    (void)rctx.write_widget(node.bind_widget_y, wry);
                }
                if (!node.bind_x.empty() || !node.bind_y.empty() ||
                    (node.bind_widget_x.empty() && node.bind_widget_y.empty())) {
                    rctx.store.apply_xy_value(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                              rctx.surface->id, node.id,
                                              node.bind_x, node.bind_y, vx, vy);
                }
            }
        }
        const float rad = theme.radius * s;
        dl->AddRectFilled(p0, p1, theme.surface.to_u32(node_alpha), rad);
        dl->AddRect(p0, p1, theme.border.to_u32(node_alpha), rad, 0, 1.0f * s);
        for (int g = 1; g <= 3; ++g) {
            const float f = static_cast<float>(g) * 0.25f;
            const float gx = p0.x + pad_w * f;
            const float gy = p0.y + pad_h * f;
            dl->AddLine(ImVec2(gx, p0.y + 2.0f), ImVec2(gx, p1.y - 2.0f), theme.border.to_u32(0.28f * node_alpha), 1.0f);
            dl->AddLine(ImVec2(p0.x + 2.0f, gy), ImVec2(p1.x - 2.0f, gy), theme.border.to_u32(0.28f * node_alpha), 1.0f);
        }
        const float px = p0.x + ((vx - xlo) / (xhi - xlo)) * pad_w;
        const float py = p1.y - ((vy - ylo) / (yhi - ylo)) * pad_h;
        dl->AddLine(ImVec2(px, p0.y + 2.0f), ImVec2(px, p1.y - 2.0f), theme.accent.to_u32(0.35f * node_alpha), 1.0f);
        dl->AddLine(ImVec2(p0.x + 2.0f, py), ImVec2(p1.x - 2.0f, py), theme.accent.to_u32(0.35f * node_alpha), 1.0f);
        if (sharp) {
            const float half = 4.5f * s;
            const float mrad = (std::min)(theme.radius * s, 2.0f * s);
            dl->AddRectFilled(ImVec2(px - half, py - half), ImVec2(px + half, py + half),
                              UiColor::rgba(0.98f, 0.98f, 1.0f, 1.0f).to_u32(node_alpha), mrad);
            dl->AddRect(ImVec2(px - half, py - half), ImVec2(px + half, py + half),
                        theme.accent.to_u32(node_alpha), mrad, 0, 1.5f * s);
        } else {
            dl->AddCircleFilled(ImVec2(px, py), 10.0f * s, theme.accent.to_u32(0.25f * node_alpha));
            dl->AddCircleFilled(ImVec2(px, py), 5.5f * s, UiColor::rgba(0.98f, 0.98f, 1.0f, 1.0f).to_u32(node_alpha));
            dl->AddCircle(ImVec2(px, py), 5.5f * s, theme.accent.to_u32(node_alpha), 0, 1.6f * s);
        }
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Bar: {
        float lo = node.min_val;
        float hi = node.max_val > lo ? node.max_val : (lo + 1.0f);
        float val = node.value;
        BoundWidgetSnapshot bw;
        if (!node.bind_widget.empty() && rctx.read_widget(node.bind_widget, bw)) {
            if (bw.max_value > bw.min_value) { lo = bw.min_value; hi = bw.max_value; }
            val = bw.float_value;
        } else if (!node.bind.empty()) {
            if (const auto* bv = resolve_state_path(state, node.bind)) val = static_cast<float>(bv->as_number(val));
        }
        const float norm = std::clamp((val - lo) / (hi - lo), 0.0f, 1.0f);
        const float bh = node.has_h ? (node.h * s) : (16.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        float y = p0.y;
        if (!node.label.empty() || node.show_value) {
            if (!node.label.empty()) {
                dl->AddText(ImVec2(p0.x, y), theme.text.to_u32(node_alpha), shape_imgui_text(node.label.c_str()).c_str());
            }
            if (node.show_value) {
                const std::string vs = node.format.empty()
                    ? (std::to_string(static_cast<int>(std::lround(norm * 100.0f))) + "%")
                    : format_meter_value(node.format, val, lo, hi);
                const ImVec2 vsz = ImGui::CalcTextSize(vs.c_str());
                dl->AddText(ImVec2(p0.x + target_w - vsz.x, y), theme.text_muted.to_u32(node_alpha), vs.c_str());
            }
            y += ImGui::GetTextLineHeight() + 3.0f * s;
        }
        const ImVec2 bp0(p0.x, y);
        const ImVec2 bp1(p0.x + target_w, y + bh);
        const float rad = (std::min)(theme.radius * s, bh * 0.5f);
        const UiColor tr_col = node.track_color.set ? node.track_color : theme.surface;
        const UiColor f0 = node.fill_color.set ? node.fill_color : theme.accent;
        const UiColor f1 = node.fill_gradient_end.set ? node.fill_gradient_end : theme.accent_secondary;
        dl->AddRectFilled(bp0, bp1, tr_col.to_u32(node_alpha), rad);
        if (norm > 0.002f) {
            const float fw = sharp ? (std::max)(2.0f * s, target_w * norm) : (std::max)(bh * 0.5f, target_w * norm);
            draw_gradient_rect_filled(dl, bp0, ImVec2(bp0.x + (std::min)(target_w, fw), bp1.y), f0, f1, rad, true, node_alpha);
        }
        if (node.ticks > 1) {
            for (int t = 1; t < node.ticks; ++t) {
                const float tx = bp0.x + target_w * (static_cast<float>(t) / static_cast<float>(node.ticks));
                dl->AddLine(ImVec2(tx, bp0.y + 2.0f), ImVec2(tx, bp1.y - 2.0f),
                            theme.bg.to_u32(0.55f * node_alpha), 1.0f * s);
            }
        }
        dl->AddRect(bp0, bp1, theme.border.to_u32(0.75f * node_alpha), rad, 0, 1.0f * s);
        ImGui::Dummy(ImVec2(target_w, (bp1.y - p0.y) + 2.0f * s));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::RadialMenu: {
        const size_t cnt = node.radial_items.size();
        const float inner_r = (std::max)(12.0f, node.inner_radius * s);
        const float outer_r = (std::max)(inner_r + 16.0f * s, node.outer_radius * s);
        const float box = (outer_r + 16.0f * s) * 2.0f;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 center(p0.x + box * 0.5f, p0.y + box * 0.5f);

        (void)ImGui::InvisibleButton("##radial", ImVec2(box, box));
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const int hovered = (!disabled && cnt > 0)
            ? hit_test_radial_sector(mouse.x, mouse.y, center.x, center.y, inner_r, outer_r + 10.0f * s, cnt, node.start_angle)
            : -1;

        if (cnt > 0) {
            const float slice_deg = 360.0f / static_cast<float>(cnt);
            const float half_gap = (std::min)(node.gap_deg * 0.5f, slice_deg * 0.25f);
            for (size_t i = 0; i < cnt; ++i) {
                const auto& item = node.radial_items[i];
                const bool is_hov = (static_cast<int>(i) == hovered);
                const float ht = step_anim(nkey + ":r_" + std::to_string(i), is_hov ? 1.0f : 0.0f, 16.0f, rctx.env.dt);
                const float deg0 = node.start_angle + slice_deg * static_cast<float>(i) + half_gap;
                const float deg1 = node.start_angle + slice_deg * static_cast<float>(i + 1) - half_gap;
                const float a0 = deg0 * (kPi / 180.0f);
                const float a1 = deg1 * (kPi / 180.0f);
                const float r_out = outer_r + 7.0f * s * ht;
                const UiColor item_accent = item.color.set ? item.color : theme.accent;
                const UiColor fill = lerp_color(theme.bg, item_accent, 0.22f + 0.58f * ht);
                const UiColor bdr = lerp_color(theme.border, item_accent, 0.4f + 0.6f * ht);
                draw_annular_sector(dl, center, inner_r, r_out, a0, a1,
                                    fill.to_u32(0.92f * node_alpha), bdr.to_u32(node_alpha), (1.2f + 1.2f * ht) * s);

                const float mid_rad = (a0 + a1) * 0.5f;
                const float label_r = (inner_r + r_out) * 0.5f;
                const std::string lbl = shape_str(item.label.c_str());
                const ImVec2 lsz = ImGui::CalcTextSize(lbl.c_str());
                dl->AddText(ImVec2(center.x + std::cos(mid_rad) * label_r - lsz.x * 0.5f,
                                   center.y + std::sin(mid_rad) * label_r - lsz.y * 0.5f),
                            theme.text.to_u32(node_alpha), lbl.c_str());
            }
        }
        dl->AddCircleFilled(center, inner_r - 3.0f * s, theme.bg.to_u32(0.92f * node_alpha), 40);
        dl->AddCircle(center, inner_r - 3.0f * s, theme.border.to_u32(0.85f * node_alpha), 40, 1.4f * s);
        const std::string center_title = (hovered >= 0 && static_cast<size_t>(hovered) < cnt)
            ? shape_str(node.radial_items[static_cast<size_t>(hovered)].label.c_str())
            : shape_str((!node.label.empty() ? node.label : rctx.surface->title).c_str());
        const std::string center_sub = (hovered >= 0 && static_cast<size_t>(hovered) < cnt)
            ? shape_str(node.radial_items[static_cast<size_t>(hovered)].sublabel.c_str())
            : shape_str(node.sublabel.c_str());
        const ImVec2 ctsz = ImGui::CalcTextSize(center_title.c_str());
        dl->AddText(ImVec2(center.x - ctsz.x * 0.5f, center.y - ctsz.y * (center_sub.empty() ? 0.5f : 0.95f)),
                    theme.text.to_u32(node_alpha), center_title.c_str());
        if (!center_sub.empty()) {
            const ImVec2 cssz = ImGui::CalcTextSize(center_sub.c_str());
            dl->AddText(ImVec2(center.x - cssz.x * 0.5f, center.y + 2.0f * s),
                        theme.text_muted.to_u32(node_alpha), center_sub.c_str());
        }

        if (!disabled && hovered >= 0 && static_cast<size_t>(hovered) < cnt &&
            ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            const auto& it = node.radial_items[static_cast<size_t>(hovered)];
            if (!it.action_widget.empty()) {
                BoundWidgetWrite wr;
                wr.field = BoundWidgetWrite::Field::Action;
                (void)rctx.write_widget(it.action_widget, wr);
            }
            JsonValue pay = JsonValue::make_object();
            pay.set("item_id", JsonValue::make_string(it.id));
            pay.set("label", JsonValue::make_string(it.label));
            pay.set("index", JsonValue::make_number(static_cast<double>(hovered)));
            if (!it.action.empty()) pay.set("action", JsonValue::make_string(it.action));
            if (!it.action_widget.empty()) pay.set("action_widget", JsonValue::make_string(it.action_widget));
            rctx.store.emit_event(rctx.rdoc->doc->owner, rctx.rdoc->doc->doc_id,
                                  rctx.surface->id, node.id, "select", serialize_json(pay));
        }
        break;
    }

    case UiNodeKind::Image: {
        const float iw = node.has_w ? (node.w * s) : target_w;
        const float ih = node.has_h ? (node.h * s) : (node.style.height ? (*node.style.height * s) : (96.0f * s));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + iw, p0.y + ih);
        const std::string path = !node.image_path.empty() ? node.image_path : node.nine_slice.image;
        const CustomUiTextureRef tex = rctx.resolve_asset_texture(path);
        if (tex.id != 0) {
            if (node.nine_slice.active) {
                draw_nine_slice_image(dl, tex.id, tex.width, tex.height, p0, p1, node.nine_slice, node_alpha);
            } else {
                const uint32_t tint = node.fill_color.set ? node.fill_color.to_u32(node_alpha)
                                                          : UiColor::rgba(1.0f, 1.0f, 1.0f, 1.0f).to_u32(node_alpha);
                draw_fitted_image(dl, tex, p0, p1, node.image_fit, tint, theme.radius * s);
            }
        } else {
            dl->AddRectFilled(p0, p1, theme.surface.to_u32(0.6f * node_alpha), theme.radius * s);
            dl->AddRect(p0, p1, theme.border.to_u32(0.75f * node_alpha), theme.radius * s, 0, 1.0f * s);
            const std::string ph = path.empty() ? "[image]" : path;
            dl->AddText(ImVec2(p0.x + 6.0f * s, p0.y + 6.0f * s), theme.text_muted.to_u32(node_alpha), ph.c_str());
        }
        ImGui::Dummy(ImVec2(iw, ih));
        maybe_tooltip();
        break;
    }

    case UiNodeKind::Shape: {
        const float sw = node.has_w ? (node.w * s) : (node.radius * 2.0f * s);
        const float sh = node.has_h ? (node.h * s) : (node.radius * 2.0f * s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + sw, p0.y + sh);
        const ImVec2 center((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
        const UiColor f0 = node.fill_color.set ? node.fill_color : theme.accent;
        const UiColor f1 = node.fill_gradient_end.set ? node.fill_gradient_end : f0;
        const UiColor sc = node.stroke_color.set ? node.stroke_color : theme.border;
        const float th = (std::max)(1.0f, node.thickness * s);
        const auto pen = !node.filled && node.stroke_color.set ? sc : f0;

        if (node.shape_kind == "circle") {
            const float r = node.radius > 0.0f ? (node.radius * s) : ((std::min)(sw, sh) * 0.5f);
            if (node.filled) dl->AddCircleFilled(center, r, f0.to_u32(node_alpha), 40);
            if (node.stroke_color.set || !node.filled) dl->AddCircle(center, r, sc.to_u32(node_alpha), 40, th);
        } else if (node.shape_kind == "glow_ring") {
            const float r = node.radius > 0.0f ? (node.radius * s) : ((std::min)(sw, sh) * 0.5f);
            dl->AddCircle(center, r, pen.to_u32(0.18f * node_alpha), 48, th * 2.4f);
            dl->AddCircle(center, r, pen.to_u32(0.35f * node_alpha), 48, th * 1.5f);
            dl->AddCircle(center, r, pen.to_u32(node_alpha), 48, th);
        } else if (node.shape_kind == "arc") {
            const float r = node.radius > 0.0f ? (node.radius * s) : ((std::min)(sw, sh) * 0.5f);
            draw_gradient_arc(dl, center, r, node.start_angle * (kPi / 180.0f),
                              node.end_angle * (kPi / 180.0f), th, pen, node.fill_gradient_end.set ? f1 : pen, node_alpha);
        } else if (node.shape_kind == "line") {
            const ImVec2 lp1(p0.x + (node.x2 != 0.0f ? node.x2 * s : sw),
                             p0.y + (node.y2 != 0.0f ? node.y2 * s : 0.0f));
            dl->AddLine(p0, lp1, (node.stroke_color.set ? sc : f0).to_u32(node_alpha), th);
        } else if (node.shape_kind == "crosshair") {
            const float arm = node.radius > 0.0f ? (node.radius * s) : ((std::min)(sw, sh) * 0.5f);
            draw_crosshair_primitive(dl, center, arm, th, f0.to_u32(node_alpha),
                                     node.stroke_color.set ? sc.to_u32(node_alpha) : 0u,
                                     node.stroke_color.set, s);
        } else if (node.shape_kind == "frame") {
            const float rad = theme.radius * s;
            if (node.filled && node.fill_color.set) {
                draw_gradient_rect_filled(dl, p0, p1, f0, f1, rad, false, node_alpha);
            }
            dl->AddRect(p0, p1, sc.to_u32(0.65f * node_alpha), rad, 0, th);
            const float c_len = (std::min)((std::min)(sw, sh) * 0.25f, 14.0f * s);
            const uint32_t acc = pen.to_u32(node_alpha);
            const float c_th = (std::max)(th, 2.0f * s);
            // Four ornamental corner brackets
            dl->AddLine(p0, ImVec2(p0.x + c_len, p0.y), acc, c_th);
            dl->AddLine(p0, ImVec2(p0.x, p0.y + c_len), acc, c_th);
            dl->AddLine(ImVec2(p1.x, p0.y), ImVec2(p1.x - c_len, p0.y), acc, c_th);
            dl->AddLine(ImVec2(p1.x, p0.y), ImVec2(p1.x, p0.y + c_len), acc, c_th);
            dl->AddLine(ImVec2(p0.x, p1.y), ImVec2(p0.x + c_len, p1.y), acc, c_th);
            dl->AddLine(ImVec2(p0.x, p1.y), ImVec2(p0.x, p1.y - c_len), acc, c_th);
            dl->AddLine(p1, ImVec2(p1.x - c_len, p1.y), acc, c_th);
            dl->AddLine(p1, ImVec2(p1.x, p1.y - c_len), acc, c_th);
        } else if (node.shape_kind == "bezier" || node.shape_kind == "polyline" || node.shape_kind == "polygon") {
            std::vector<ImVec2> pts;
            for (const auto& pt : node.points) pts.emplace_back(p0.x + pt.first * s, p0.y + pt.second * s);
            const auto line = (node.stroke_color.set ? sc : f0).to_u32(node_alpha);
            if (node.shape_kind == "bezier" && pts.size() == 4) {
                dl->AddBezierCubic(pts[0], pts[1], pts[2], pts[3], line, th);
            } else if (node.shape_kind == "polyline" && pts.size() >= 2) {
                dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), line, 0, th);
            } else if (pts.size() >= 3) {
                if (node.filled) {
                    const int first = dl->VtxBuffer.Size;
                    dl->AddConcavePolyFilled(pts.data(), static_cast<int>(pts.size()), IM_COL32_WHITE);
                    shade_box(dl, first, p0, p1, node.style.gradient_angle.value_or(90.f), f0, f1, node_alpha);
                }
                if (node.stroke_color.set || !node.filled)
                    dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), sc.to_u32(node_alpha), ImDrawFlags_Closed, th);
            }
        } else {
            const auto clear = UiColor::rgba(0,0,0,0);
            draw_box(dl, p0, p1, node.style, s, theme.radius*s, node.filled ? f0 : clear, node.filled ? f1 : clear,
                     node_alpha, sc, node.stroke_color.set || !node.filled ? th : 0.f, 90.f);
        }
        ImGui::Dummy(ImVec2((std::max)(4.0f, sw), (std::max)(4.0f, sh)));
        maybe_tooltip();
        break;
    }
    }

    if (rctx.env.inspect) {
        // Composite controls may finish with a zero-height Dummy. Include the
        // space they actually consumed, without introducing extra ImGui groups.
        const ImVec2 end = ImGui::GetCursorScreenPos();
        ImVec2 br = ImGui::GetItemRectMax();
        const bool group = !node.children.empty();
        if (group || br.x <= start.x) br.x = start.x + target_w;
        if (group || br.y <= start.y || node.kind == UiNodeKind::Slider) {
            br.y = (std::max)(start.y + s, end.y - ImGui::GetStyle().ItemSpacing.y);
        }
        rctx.env.inspect(group ? "group" : "node", rctx.surface->id.c_str(), node.id.c_str(), start, br);
    }
    if (margin_px > 0.5f) {
        ImGui::Unindent(margin_px);
        ImGui::Dummy(ImVec2(0.0f, margin_px));
    }

    if (offset) {
        ImGui::EndGroup();
        const auto size = ImGui::GetItemRectSize();
        layout->DC.CursorMaxPos = extent;
        ImGui::SetCursorScreenPos(slot);
        ImGui::Dummy(size);
    }
    if (field_colors) ImGui::PopStyleColor(field_colors);
    if (overlapping) ImGui::PopItemFlag();
    ImGui::PopID();
    if (node_font) ImGui::PopFont();
}

} // namespace bsx::overlay
