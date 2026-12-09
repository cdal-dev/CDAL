// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "locale.hpp"
#include "service.h"
#include <imgui.h>
#include <Windows.h>
#include <KnownFolders.h>
#include <Objbase.h>
#include <ShlObj.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <initializer_list>

namespace bsx::overlay {

inline std::filesystem::path resolve_windows_fonts_dir() {
    PWSTR known = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Fonts, 0, nullptr, &known)) && known) {
        std::filesystem::path p(known);
        CoTaskMemFree(known);
        if (!p.empty()) return p;
    }
    wchar_t win_dir[MAX_PATH]{};
    const UINT wlen = GetWindowsDirectoryW(win_dir, MAX_PATH);
    if (wlen > 0 && wlen < MAX_PATH - 16) {
        return std::filesystem::path(win_dir) / L"Fonts";
    }
    return std::filesystem::path(L"C:\\Windows\\Fonts");
}

struct FontCandidate {
    const wchar_t* filename;
    int font_no;
};

namespace font_detail {

// Base pan-European + Cyrillic + Arabic (Base + Presentation Forms A/B) ranges.
// ~1,100 glyphs at 16 px (~0.5 MB in the atlas), covering all 11 non-CJK languages
// with zero GPU atlas rebuild when switching among them.
inline constexpr ImWchar kBaseUiRanges[] = {
    0x0020, 0x017F, // Basic Latin, Latin-1 Supplement, Latin Extended-A (POL, TUR, etc.)
    0x0400, 0x04FF, // Cyrillic (RUS)
    0x0600, 0x06FF, // Arabic Base + digits + punctuation (ARA)
    0x2010, 0x205E, // General punctuation
    0xFB50, 0xFDFF, // Arabic Presentation Forms-A
    0xFE70, 0xFEFF, // Arabic Presentation Forms-B (contextual + Lam-Alef ligatures)
    0
};

inline constexpr ImWchar kDrawExtendedRanges[] = {
    0x0020, 0x017F,
    0x0400, 0x04FF,
    0x2010, 0x205E,
    0
};

inline constexpr ImWchar kDrawLatinRanges[] = {
    0x0020, 0x017F,
    0x2010, 0x205E,
    0
};

// Exact codepoints for the 4 CJK native language names shown in the Language selector
// so JPN/KOR/ZHO-CN/ZHO-TW never display as "???" on Base or non-matching CJK profiles.
inline constexpr ImWchar kNativeNameJpnRanges[] = {
    0x65E5, 0x65E5, 0x672C, 0x672C, 0x8A9E, 0x8A9E, 0
};
inline constexpr ImWchar kNativeNameKorRanges[] = {
    0xAD6D, 0xAD6D, 0xC5B4, 0xC5B4, 0xD55C, 0xD55C, 0
};
inline constexpr ImWchar kNativeNameZhoCnRanges[] = {
    0x4E2D, 0x4E2D, 0x4F53, 0x4F53, 0x6587, 0x6587, 0x7B80, 0x7B80, 0
};
inline constexpr ImWchar kNativeNameZhoTwRanges[] = {
    0x4E2D, 0x4E2D, 0x6587, 0x6587, 0x7E41, 0x7E41, 0x9AD4, 0x9AD4, 0
};

inline bool load_font_file_memory(const std::filesystem::path& full, void*& mem_out, size_t& size_out) {
    mem_out = nullptr;
    size_out = 0;
    HANDLE fh = CreateFileW(full.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (fh == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER fsz{};
    const bool sized = GetFileSizeEx(fh, &fsz) && fsz.QuadPart > 100 && fsz.QuadPart <= 64LL * 1024 * 1024;
    if (!sized) {
        CloseHandle(fh);
        return false;
    }
    const size_t total = static_cast<size_t>(fsz.QuadPart);
    void* mem = ImGui::MemAlloc(total);
    if (!mem) {
        CloseHandle(fh);
        return false;
    }
    size_t done = 0;
    bool read_ok = true;
    while (done < total) {
        const DWORD chunk = static_cast<DWORD>((std::min)(total - done, size_t{1u << 20}));
        DWORD got = 0;
        if (!ReadFile(fh, static_cast<uint8_t*>(mem) + done, chunk, &got, nullptr) || got == 0) {
            read_ok = false;
            break;
        }
        done += got;
    }
    CloseHandle(fh);
    if (!read_ok) {
        ImGui::MemFree(mem);
        return false;
    }
    mem_out = mem;
    size_out = total;
    return true;
}

inline ImFont* add_ttf_from_path(ImFontAtlas* atlas, const std::filesystem::path& full,
                                 float px, int font_no, const ImWchar* ranges,
                                 bool merge_mode, int oversample_h, int oversample_v,
                                 bool pixel_snap_h) {
    if (font_no < 0) return nullptr;
    void* mem = nullptr;
    size_t total = 0;
    if (!load_font_file_memory(full, mem, total)) return nullptr;
    // Validate TTC font index before queuing so an invalid FontNo falls through to the next candidate.
    if (font_no > 0) {
        const auto* bytes = static_cast<const uint8_t*>(mem);
        bool valid_idx = false;
        if (total >= 12 && bytes[0] == 't' && bytes[1] == 't' && bytes[2] == 'c' && bytes[3] == 'f') {
            const uint32_t num_fonts = (uint32_t(bytes[8]) << 24) | (uint32_t(bytes[9]) << 16) |
                                       (uint32_t(bytes[10]) << 8) | uint32_t(bytes[11]);
            valid_idx = static_cast<uint32_t>(font_no) < num_fonts;
        }
        if (!valid_idx) {
            ImGui::MemFree(mem);
            return nullptr;
        }
    }
    ImFontConfig cfg;
    cfg.FontNo = font_no;
    cfg.MergeMode = merge_mode;
    cfg.OversampleH = oversample_h;
    cfg.OversampleV = oversample_v;
    cfg.PixelSnapH = pixel_snap_h;
    cfg.FontDataOwnedByAtlas = true;
    return atlas->AddFontFromMemoryTTF(mem, static_cast<int>(total), px, &cfg, ranges);
}

inline ImFont* add_first_candidate(ImFontAtlas* atlas, const std::filesystem::path& fonts_dir,
                                   float px, std::initializer_list<FontCandidate> candidates,
                                   const ImWchar* ranges, bool merge_mode,
                                   int oversample_h, int oversample_v, bool pixel_snap_h) {
    for (const auto& c : candidates) {
        if (ImFont* f = add_ttf_from_path(atlas, fonts_dir / c.filename, px, c.font_no,
                                          ranges, merge_mode, oversample_h, oversample_v, pixel_snap_h)) {
            return f;
        }
    }
    return nullptr;
}

inline void build_cjk_ranges(ImFontAtlas* atlas, FontProfile profile, ImVector<ImWchar>& out_ranges) {
    out_ranges.clear();
    if (profile == FontProfile::Base) return;
    ImFontGlyphRangesBuilder builder;
    const uint32_t* catalog_cps = nullptr;
    switch (profile) {
    case FontProfile::Jpn:
        builder.AddRanges(atlas->GetGlyphRangesJapanese());
        catalog_cps = i18n_data::kCatalogCodepointsJpn;
        break;
    case FontProfile::Kor:
        builder.AddRanges(atlas->GetGlyphRangesKorean());
        catalog_cps = i18n_data::kCatalogCodepointsKor;
        break;
    case FontProfile::ZhoCn:
        builder.AddRanges(atlas->GetGlyphRangesChineseSimplifiedCommon());
        catalog_cps = i18n_data::kCatalogCodepointsZhoCn;
        break;
    case FontProfile::ZhoTw:
        builder.AddRanges(atlas->GetGlyphRangesChineseFull());
        catalog_cps = i18n_data::kCatalogCodepointsZhoTw;
        break;
    case FontProfile::Base:
    default:
        return;
    }
    if (catalog_cps) {
        for (size_t i = 0; catalog_cps[i] != 0u; ++i) {
            if (catalog_cps[i] <= 0xFFFFu) {
                builder.AddChar(static_cast<ImWchar>(catalog_cps[i]));
            }
        }
    }
    builder.BuildRanges(&out_ranges);
}

} // namespace font_detail

// Build BSX Overlay's ImFontAtlas for the requested FontProfile.
// `cjk_ranges_storage` must stay alive until after `atlas->Build()` / `ImGui_ImplDX12_CreateDeviceObjects()`.
inline void build_overlay_font_atlas(ImFontAtlas* atlas, FontProfile profile,
                                     const char* plugin_dir_utf8,
                                     std::array<ImFont*, BSX_LUA_FONT_COUNT>& out_fonts,
                                     ImVector<ImWchar>& cjk_ranges_storage) {
    out_fonts.fill(nullptr);
    atlas->Clear();
    // Keep atlas height compact so total texture stays <= 4096x4096 across all 5 profiles.
    atlas->TexDesiredWidth = (profile == FontProfile::Kor || profile == FontProfile::ZhoTw) ? 4096 : 2048;

    const std::filesystem::path fonts_dir = resolve_windows_fonts_dir();

    // 1. Primary UI font (slot 0): Segoe UI -> Arial -> Tahoma -> ProggyClean fallback.
    ImFont* ui_font = font_detail::add_first_candidate(
        atlas, fonts_dir, 16.0f,
        {{L"segoeui.ttf", 0}, {L"arial.ttf", 0}, {L"tahoma.ttf", 0}},
        font_detail::kBaseUiRanges, false, 2, 1, true);
    if (!ui_font) {
        ui_font = atlas->AddFontDefault();
    }

    // 2. On-demand CJK merge into primary UI font only for the active CJK profile.
    font_detail::build_cjk_ranges(atlas, profile, cjk_ranges_storage);
    if (profile != FontProfile::Base && !cjk_ranges_storage.empty()) {
        if (profile == FontProfile::Jpn) {
            (void)font_detail::add_first_candidate(
                atlas, fonts_dir, 16.0f,
                {{L"YuGothM.ttc", 1}, {L"YuGothM.ttc", 0}, {L"YuGothR.ttc", 1}, {L"YuGothR.ttc", 0},
                 {L"meiryo.ttc", 0}, {L"msgothic.ttc", 1}, {L"msgothic.ttc", 0}},
                cjk_ranges_storage.Data, true, 1, 1, true);
        } else if (profile == FontProfile::Kor) {
            (void)font_detail::add_first_candidate(
                atlas, fonts_dir, 16.0f,
                {{L"malgun.ttf", 0}, {L"gulim.ttc", 0}},
                cjk_ranges_storage.Data, true, 1, 1, true);
        } else if (profile == FontProfile::ZhoCn) {
            (void)font_detail::add_first_candidate(
                atlas, fonts_dir, 16.0f,
                {{L"msyh.ttc", 1}, {L"msyh.ttc", 0}, {L"simhei.ttf", 0}},
                cjk_ranges_storage.Data, true, 1, 1, true);
        } else if (profile == FontProfile::ZhoTw) {
            (void)font_detail::add_first_candidate(
                atlas, fonts_dir, 16.0f,
                {{L"msjh.ttc", 1}, {L"msjh.ttc", 0}, {L"mingliub.ttc", 0}},
                cjk_ranges_storage.Data, true, 1, 1, true);
        }
    }
    // 2b. Merge the 12 CJK native language-name glyphs across all profiles so the
    // Language selector never renders "???" before switching to a CJK profile.
    if (profile != FontProfile::Jpn) {
        (void)font_detail::add_first_candidate(
            atlas, fonts_dir, 16.0f,
            {{L"YuGothM.ttc", 1}, {L"YuGothM.ttc", 0}, {L"YuGothR.ttc", 1}, {L"YuGothR.ttc", 0},
             {L"meiryo.ttc", 0}, {L"msgothic.ttc", 1}, {L"msgothic.ttc", 0}},
            font_detail::kNativeNameJpnRanges, true, 1, 1, true);
    }
    if (profile != FontProfile::Kor) {
        (void)font_detail::add_first_candidate(
            atlas, fonts_dir, 16.0f,
            {{L"malgun.ttf", 0}, {L"gulim.ttc", 0}},
            font_detail::kNativeNameKorRanges, true, 1, 1, true);
    }
    if (profile != FontProfile::ZhoCn) {
        (void)font_detail::add_first_candidate(
            atlas, fonts_dir, 16.0f,
            {{L"msyh.ttc", 1}, {L"msyh.ttc", 0}, {L"simhei.ttf", 0}},
            font_detail::kNativeNameZhoCnRanges, true, 1, 1, true);
    }
    if (profile != FontProfile::ZhoTw) {
        (void)font_detail::add_first_candidate(
            atlas, fonts_dir, 16.0f,
            {{L"msjh.ttc", 1}, {L"msjh.ttc", 0}, {L"mingliub.ttc", 0}},
            font_detail::kNativeNameZhoTwRanges, true, 1, 1, true);
    }
    out_fonts[BSX_LUA_FONT_DEFAULT] = ui_font;

    // 3. 16 foreground bsx.draw fonts with OversampleH=1, V=1 to stay compact in VRAM.
    // Missing CJK/Arabic glyphs automatically fall back to draw_fonts[0] at draw time.
    auto load_draw = [&](float px, std::initializer_list<const wchar_t*> names, const ImWchar* ranges) -> ImFont* {
        for (const wchar_t* name : names) {
            if (ImFont* f = font_detail::add_ttf_from_path(atlas, fonts_dir / name, px, 0, ranges, false, 1, 1, false)) {
                return f;
            }
        }
        return ui_font;
    };
    out_fonts[BSX_LUA_FONT_SANS] = load_draw(24.0f, {L"segoeui.ttf", L"arial.ttf"}, font_detail::kDrawExtendedRanges);
    out_fonts[BSX_LUA_FONT_BOLD] = load_draw(24.0f, {L"segoeuib.ttf", L"arialbd.ttf"}, font_detail::kDrawExtendedRanges);
    out_fonts[BSX_LUA_FONT_IMPACT] = load_draw(24.0f, {L"impact.ttf", L"bahnschrift.ttf", L"arialbd.ttf"}, font_detail::kDrawLatinRanges);
    out_fonts[BSX_LUA_FONT_SERIF] = load_draw(24.0f, {L"georgiab.ttf", L"cambriab.ttf", L"timesbd.ttf"}, font_detail::kDrawExtendedRanges);
    out_fonts[BSX_LUA_FONT_MONO] = load_draw(22.0f, {L"consolab.ttf", L"lucon.ttf"}, font_detail::kDrawExtendedRanges);
    out_fonts[BSX_LUA_FONT_CONDENSED] = load_draw(24.0f, {L"ARIALNB.TTF", L"bahnschrift.ttf", L"FRAMDCN.TTF"}, font_detail::kDrawLatinRanges);
    out_fonts[BSX_LUA_FONT_BLACK] = load_draw(24.0f, {L"ariblk.ttf", L"seguibl.ttf", L"arialbd.ttf"}, font_detail::kDrawLatinRanges);
    out_fonts[BSX_LUA_FONT_FANTASY] = load_draw(24.0f, {L"palab.ttf", L"ANTQUAB.TTF", L"georgiab.ttf"}, font_detail::kDrawLatinRanges);
    out_fonts[BSX_LUA_FONT_CINEMATIC] = load_draw(24.0f, {L"constanb.ttf", L"sylfaen.ttf", L"cambriab.ttf"}, font_detail::kDrawLatinRanges);
    out_fonts[BSX_LUA_FONT_GOTHIC] = load_draw(24.0f, {L"GOTHICB.TTF", L"Candarab.ttf", L"segoeui.ttf"}, font_detail::kDrawLatinRanges);
    out_fonts[BSX_LUA_FONT_TACTICAL] = load_draw(24.0f, {L"trebucbd.ttf", L"tahomabd.ttf", L"segoeuib.ttf"}, font_detail::kDrawLatinRanges);
    out_fonts[BSX_LUA_FONT_DISPLAY] = load_draw(22.0f, {L"COPRGTB.TTF", L"CASTELAR.TTF", L"FELIXTI.TTF"}, font_detail::kDrawLatinRanges);
    out_fonts[BSX_LUA_FONT_MEDIEVAL] = load_draw(24.0f, {L"OLDENGL.TTF", L"ANTQUAB.TTF", L"palab.ttf"}, font_detail::kDrawLatinRanges);
    out_fonts[BSX_LUA_FONT_WIDE] = load_draw(22.0f, {L"verdanab.ttf", L"tahomabd.ttf", L"arialbd.ttf"}, font_detail::kDrawExtendedRanges);
    out_fonts[BSX_LUA_FONT_CLEAN] = load_draw(24.0f, {L"seguisb.ttf", L"calibrib.ttf", L"segoeui.ttf"}, font_detail::kDrawExtendedRanges);

    ImFont* custom_font = nullptr;
    if (plugin_dir_utf8 && plugin_dir_utf8[0]) {
        std::error_code ec;
        const auto bsx_dir = std::filesystem::u8path(plugin_dir_utf8).parent_path();
        if (!bsx_dir.empty()) {
            const auto custom_path = bsx_dir / L"fonts" / L"custom.ttf";
            if (std::filesystem::is_regular_file(custom_path, ec)) {
                custom_font = font_detail::add_ttf_from_path(atlas, custom_path, 24.0f, 0,
                                                             font_detail::kDrawExtendedRanges, false, 1, 1, false);
            }
        }
    }
    out_fonts[BSX_LUA_FONT_CUSTOM] = custom_font ? custom_font
        : load_draw(24.0f, {L"bahnschrift.ttf", L"seguisb.ttf", L"segoeui.ttf"}, font_detail::kDrawExtendedRanges);
}

// Free CPU-side TTF source buffers and unpacked atlas bitmaps after GPU upload
// without calling ImFontAtlas::ClearInputData(). In ImGui 1.91.9b, ClearInputData()
// clears CustomRects and resets PackIdMouseCursors to -1, causing ImGui::RenderMouseCursor()
// to access-violate whenever io.MouseDrawCursor is true (the normal in-game overlay state
// while the OS cursor is hidden).
inline void release_font_atlas_cpu_buffers(ImFontAtlas* atlas,
                                           ImVector<ImWchar>& cjk_ranges_storage) noexcept {
    if (!atlas) return;
    for (ImFontConfig& cfg : atlas->Sources) {
        if (cfg.FontData && cfg.FontDataOwnedByAtlas) {
            ImGui::MemFree(cfg.FontData);
            cfg.FontData = nullptr;
            cfg.FontDataSize = 0;
            cfg.FontDataOwnedByAtlas = false;
        }
        cfg.GlyphRanges = nullptr;
    }
    atlas->ClearTexData();
    cjk_ranges_storage.clear();
}

inline bool font_has_all_glyphs(const ImFont* font, const char* utf8) noexcept {
    if (!font || !utf8) return true;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8);
    while (*p) {
        uint32_t cp = 0;
        if (*p < 0x80u) {
            cp = *p++;
        } else if ((*p & 0xE0u) == 0xC0u && p[1]) {
            cp = (uint32_t(p[0] & 0x1Fu) << 6) | uint32_t(p[1] & 0x3Fu);
            p += 2;
        } else if ((*p & 0xF0u) == 0xE0u && p[1] && p[2]) {
            cp = (uint32_t(p[0] & 0x0Fu) << 12) | (uint32_t(p[1] & 0x3Fu) << 6) | uint32_t(p[2] & 0x3Fu);
            p += 3;
        } else if ((*p & 0xF8u) == 0xF0u && p[1] && p[2] && p[3]) {
            cp = (uint32_t(p[0] & 0x07u) << 18) | (uint32_t(p[1] & 0x3Fu) << 12) |
                 (uint32_t(p[2] & 0x3Fu) << 6) | uint32_t(p[3] & 0x3Fu);
            p += 4;
        } else {
            ++p;
            continue;
        }
        if (cp <= 0x20u || cp > 0xFFFFu) continue;
        if (!const_cast<ImFont*>(font)->FindGlyphNoFallback(static_cast<ImWchar>(cp))) {
            return false;
        }
    }
    return true;
}

} // namespace bsx::overlay
