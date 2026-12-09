// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct lua_State;

namespace bsx::lua {
struct Runtime;
struct Script;

struct CanonicalLanguage {
    const char* code;
    const char* native_name;
    bool is_rtl;
};

struct LocaleState {
    uint64_t revision = 0;
    std::string code = "ENG";
    std::string native_name = "English";
    std::string source = "default"; // "default" | "game" | "override"
    bool is_rtl = false;
};

struct I18nCatalog {
    bool from_folder = false;
    std::string dir;
    std::map<std::string, std::vector<std::string>, std::less<>> fallbacks;
    std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>> inline_tables;
    std::map<std::string, std::string, std::less<>> eng_map;
    std::vector<std::map<std::string, std::string, std::less<>>> active_layers;
    std::string loaded_lang;
};

struct I18nState {
    std::vector<std::shared_ptr<I18nCatalog>> catalogs;
    std::shared_ptr<I18nCatalog> last_catalog;
};

constexpr std::size_t kCanonicalLanguageCount = 15;
const CanonicalLanguage* canonical_languages() noexcept;
const CanonicalLanguage* find_canonical_language(std::string_view code) noexcept;
std::string normalize_language_code(std::string_view raw);

bool parse_locale_json(std::string_view bytes,
                       std::map<std::string, std::string, std::less<>>& out,
                       std::string& error_out);

LocaleState query_active_locale(const Runtime& r);
uint64_t query_locale_revision(const Runtime& r) noexcept;

void setup_i18n_module(lua_State* L, int bsx_table);
void cleanup_i18n(Script& s) noexcept;
void sync_initial_locale(Runtime& r);
void refresh_script_localized_name(Script& s);
void poll_locale_events(Runtime& r);
} // namespace bsx::lua
