// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/bsx.h>
#include <bsx/locale.h>
#include "locale_tables.inc"
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace bsx::overlay {

using StrId = i18n_data::StrId;

enum class FontProfile : uint8_t {
    Base = 0, // ENG, GER, FRE, SPA-ES, SPA-MX, ITA, POL, POR-BR, RUS, TUR, ARA
    Jpn = 1,
    Kor = 2,
    ZhoCn = 3,
    ZhoTw = 4
};

struct LocaleState {
    size_t active_index = 0;          // 0..kLocaleCount-1 (0 = ENG)
    size_t display_index = 0;         // active_index, or 0 (ENG) when ReShade font lacks glyphs
    uint64_t last_revision = 0;
    uint32_t source = BSX_LOCALE_SOURCE_DEFAULT;
    bool is_rtl = false;
    bool control_available = false;
    bool reshade_glyph_fallback = false;
    bool reshade_fallback_logged = false;
    bool startup_compat_checked = false;
    std::string active_code = "ENG";
    std::string active_native = "English";
    std::string game_code = "ENG";
    std::string override_code = "auto";
    std::string pending_override_code;
    std::string notice;
};

size_t locale_index_from_code(std::string_view code) noexcept;
bool is_valid_locale_code(std::string_view code) noexcept;
const char* locale_code(size_t index) noexcept;
const char* locale_native_name(size_t index) noexcept;
bool locale_is_rtl(size_t index) noexcept;
FontProfile font_profile_for_locale(size_t index) noexcept;
uint32_t probe_codepoint_for_locale(size_t index) noexcept;

const char* tr(size_t lang_idx, StrId id) noexcept;
std::string tr_fmt(size_t lang_idx, StrId id,
                   std::initializer_list<std::pair<std::string_view, std::string_view>> vars);

const bsx_locale_service_v1* locale_service(const bsx_interface& api) noexcept;
const bsx_locale_control_service_v1* locale_control_service(const bsx_interface& api) noexcept;

// Sync Overlay's cached LocaleState from BSX.Locale/1. Returns true if active language changed.
bool sync_locale(const bsx_interface& api, LocaleState& state, bool force_refresh = false);

// Compatibility bridge: if [BSX] Language is "auto" and [Overlay] Language in
// BSX.Overlay.dll.ini was explicitly set to a valid code, apply it non-persistently.
void apply_startup_overlay_language_compat(const bsx_interface& api,
                                           std::string_view overlay_ini_language,
                                           LocaleState& state);

// Apply user's selection from the Overlay Language dropdown ("auto" or canonical code).
// Persists [BSX] Language=... via BSX.Locale.Control/1 and clears stale [Overlay] Language
// if one was previously configured in BSX.Overlay.dll.ini.
bool apply_language_selection(const bsx_interface& api,
                              const std::string& overlay_ini_path,
                              std::string& config_overlay_language,
                              std::string_view code_or_auto,
                              LocaleState& state);

} // namespace bsx::overlay
