// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "locale.hpp"
#include "model.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>

namespace bsx::overlay {
namespace {

bool eq_ci(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string format_lang_label(size_t idx) {
    return std::string(locale_native_name(idx)) + " (" + locale_code(idx) + ")";
}

} // namespace

size_t locale_index_from_code(std::string_view code) noexcept {
    for (size_t i = 0; i < i18n_data::kLocaleCount; ++i) {
        if (eq_ci(code, i18n_data::kLocales[i].code)) return i;
    }
    return 0u;
}

bool is_valid_locale_code(std::string_view code) noexcept {
    for (size_t i = 0; i < i18n_data::kLocaleCount; ++i) {
        if (eq_ci(code, i18n_data::kLocales[i].code)) return true;
    }
    return false;
}

const char* locale_code(size_t index) noexcept {
    return i18n_data::kLocales[index < i18n_data::kLocaleCount ? index : 0u].code;
}

const char* locale_native_name(size_t index) noexcept {
    return i18n_data::kLocales[index < i18n_data::kLocaleCount ? index : 0u].native_name;
}

bool locale_is_rtl(size_t index) noexcept {
    return i18n_data::kLocales[index < i18n_data::kLocaleCount ? index : 0u].is_rtl;
}

FontProfile font_profile_for_locale(size_t index) noexcept {
    const std::string_view code = locale_code(index);
    if (code == "JPN") return FontProfile::Jpn;
    if (code == "KOR") return FontProfile::Kor;
    if (code == "ZHO-CN") return FontProfile::ZhoCn;
    if (code == "ZHO-TW") return FontProfile::ZhoTw;
    return FontProfile::Base;
}

uint32_t probe_codepoint_for_locale(size_t index) noexcept {
    const std::string_view code = locale_code(index);
    if (code == "ENG") return 0u;
    if (code == "GER" || code == "FRE" || code == "ITA" ||
        code == "SPA-ES" || code == "SPA-MX" || code == "POR-BR") return 0x00E9u; // 'e' acute
    if (code == "POL") return 0x0142u; // 'l' with stroke
    if (code == "TUR") return 0x011Fu; // 'g' breve
    if (code == "RUS") return 0x0414u; // Cyrillic De
    if (code == "JPN") return 0x3042u; // Hiragana A
    if (code == "KOR") return 0xD55Cu; // Hangul Han
    if (code == "ZHO-CN") return 0x7B80u; // Jian
    if (code == "ZHO-TW") return 0x7E41u; // Fan
    if (code == "ARA") return 0xFE8Eu; // Arabic Presentation Form Alef Final
    return 0u;
}

const char* tr(size_t lang_idx, StrId id) noexcept {
    return i18n_data::lookup(lang_idx, id);
}

std::string tr_fmt(size_t lang_idx, StrId id,
                   std::initializer_list<std::pair<std::string_view, std::string_view>> vars) {
    const std::string_view tmpl = tr(lang_idx, id);
    std::string out;
    out.reserve(tmpl.size() + 32);
    size_t i = 0;
    while (i < tmpl.size()) {
        if (tmpl[i] == '{') {
            const size_t close = tmpl.find('}', i + 1);
            if (close != std::string_view::npos) {
                const std::string_view name = tmpl.substr(i + 1, close - (i + 1));
                bool replaced = false;
                for (const auto& [k, v] : vars) {
                    if (k == name) {
                        out.append(v);
                        replaced = true;
                        break;
                    }
                }
                if (replaced) {
                    i = close + 1;
                    continue;
                }
            }
        }
        out.push_back(tmpl[i]);
        ++i;
    }
    return out;
}

const bsx_locale_service_v1* locale_service(const bsx_interface& api) noexcept {
    if (!api.get_service) return nullptr;
    const auto* s = static_cast<const bsx_locale_service_v1*>(api.get_service(BSX_LOCALE_SERVICE_V1));
    return (s && s->struct_size >= sizeof(*s) && s->api_version >= BSX_LOCALE_VERSION &&
            s->revision && s->snapshot) ? s : nullptr;
}

const bsx_locale_control_service_v1* locale_control_service(const bsx_interface& api) noexcept {
    if (!api.get_service) return nullptr;
    const auto* s = static_cast<const bsx_locale_control_service_v1*>(
        api.get_service(BSX_LOCALE_CONTROL_SERVICE_V1));
    return (s && s->struct_size >= sizeof(*s) && s->api_version >= BSX_LOCALE_CONTROL_VERSION &&
            s->set_override) ? s : nullptr;
}

bool sync_locale(const bsx_interface& api, LocaleState& state, bool force_refresh) {
    state.control_available = (locale_control_service(api) != nullptr);
    const auto* svc = locale_service(api);
    if (!svc) return false;
    if (force_refresh && svc->refresh) {
        (void)svc->refresh(svc->context);
    }
    const uint64_t rev = svc->revision(svc->context);
    if (!force_refresh && state.last_revision != 0 && rev == state.last_revision) {
        return false;
    }
    bsx_locale_snapshot_v1 snap{};
    snap.struct_size = sizeof(snap);
    snap.api_version = BSX_LOCALE_VERSION;
    if (svc->snapshot(svc->context, &snap) != BSX_OK) {
        return false;
    }
    const size_t prev_idx = state.active_index;
    const size_t next_idx = locale_index_from_code(snap.code);
    state.last_revision = snap.revision;
    state.active_index = next_idx;
    if (!state.reshade_glyph_fallback) {
        state.display_index = next_idx;
    }
    state.source = snap.source;
    state.is_rtl = ((snap.flags & BSX_LOCALE_FLAG_RTL) != 0) || locale_is_rtl(next_idx);
    state.active_code = snap.code[0] ? std::string(snap.code) : std::string(locale_code(next_idx));
    state.active_native = snap.native_name[0] ? std::string(snap.native_name)
                                              : std::string(locale_native_name(next_idx));
    state.game_code = snap.game_code[0] ? std::string(snap.game_code) : std::string("ENG");
    state.override_code = snap.override_code[0] ? std::string(snap.override_code) : std::string("auto");
    if (prev_idx != next_idx) {
        state.reshade_glyph_fallback = false;
        state.reshade_fallback_logged = false;
        state.display_index = next_idx;
        return true;
    }
    return false;
}

void apply_startup_overlay_language_compat(const bsx_interface& api,
                                           std::string_view overlay_ini_language,
                                           LocaleState& state) {
    if (state.startup_compat_checked) return;
    state.startup_compat_checked = true;
    (void)sync_locale(api, state, false);
    if (overlay_ini_language.empty() || eq_ci(overlay_ini_language, "auto")) return;
    if (!is_valid_locale_code(overlay_ini_language)) return;
    if (!eq_ci(state.override_code, "auto")) return;
    const auto* ctrl = locale_control_service(api);
    if (!ctrl) return;
    const std::string canonical(locale_code(locale_index_from_code(overlay_ini_language)));
    char err[256]{};
    if (ctrl->set_override(ctrl->context, api.self, canonical.c_str(), 0u, err, sizeof(err)) == BSX_OK) {
        (void)sync_locale(api, state, false);
    }
}

bool apply_language_selection(const bsx_interface& api,
                              const std::string& overlay_ini_path,
                              std::string& config_overlay_language,
                              std::string_view code_or_auto,
                              LocaleState& state) {
    const bool is_auto = code_or_auto.empty() || eq_ci(code_or_auto, "auto");
    if (!is_auto && !is_valid_locale_code(code_or_auto)) return false;
    const std::string target = is_auto
        ? std::string("auto")
        : std::string(locale_code(locale_index_from_code(code_or_auto)));

    const auto* ctrl = locale_control_service(api);
    if (!ctrl) {
        state.notice = tr(state.display_index, StrId::OverlayLangUnavail);
        return false;
    }
    char err[256]{};
    const bsx_result rc = ctrl->set_override(ctrl->context, api.self, target.c_str(), 1u, err, sizeof(err));
    (void)sync_locale(api, state, false);

    // Clear stale [Overlay] Language in BSX.Overlay.dll.ini if one was explicitly configured,
    // so [BSX] Language in bsx.ini remains the single source of truth on restart.
    if (!config_overlay_language.empty() && !eq_ci(config_overlay_language, "auto")) {
        if (save_overlay_ini_key(overlay_ini_path, "Language", "auto")) {
            config_overlay_language = "auto";
        }
    }

    const std::string active_lbl = format_lang_label(state.active_index);
    if (rc == BSX_OK) {
        state.notice = is_auto
            ? tr_fmt(state.display_index, StrId::OverlayLangSetAuto, {{"lang", active_lbl}})
            : tr_fmt(state.display_index, StrId::OverlayLangSet, {{"lang", active_lbl}});
        return true;
    }
    if (err[0]) {
        state.notice = tr_fmt(state.display_index, StrId::OverlayLangSaveFailed,
                              {{"lang", active_lbl}, {"err", err}});
    } else {
        state.notice = tr(state.display_index, StrId::OverlayLangUnavail);
    }
    return false;
}

} // namespace bsx::overlay
