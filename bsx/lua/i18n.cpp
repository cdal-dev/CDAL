// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "i18n.hpp"
#include "host_internal.hpp"
#include <bsx/locale.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace bsx::lua {
namespace {
constexpr std::size_t kMaxCatalogsPerScript = 16;
constexpr std::size_t kMaxLocaleFileBytes = 65536;
constexpr std::size_t kMaxLocaleEntries = 4096;
constexpr std::size_t kMaxFormatBytes = 4096;

// Pure ASCII C++ source with explicit UTF-8 byte escapes for MSVC codepage safety.
const CanonicalLanguage kCanonicalLanguages[kCanonicalLanguageCount] = {
    {"ENG", "English", false},
    {"GER", "Deutsch", false},
    {"FRE", "Fran\xC3\xA7""ais", false},
    {"SPA-ES", "Espa\xC3\xB1ol (Espa\xC3\xB1""a)", false},
    {"SPA-MX", "Espa\xC3\xB1ol (M\xC3\xA9xico)", false},
    {"ITA", "Italiano", false},
    {"POL", "Polski", false},
    {"POR-BR", "Portugu\xC3\xAAs (Brasil)", false},
    {"RUS", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9", false},
    {"TUR", "T\xC3\xBCrk\xC3\xA7""e", false},
    {"JPN", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", false},
    {"KOR", "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4", false},
    {"ZHO-CN", "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87", false},
    {"ZHO-TW", "\xE7\xB9\x81\xE9\xAB\x94\xE4\xB8\xAD\xE6\x96\x87", false},
    {"ARA", "\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9", true},
};

Script& self(lua_State* L) {
    void* ud = nullptr;
    lua_getallocf(L, &ud);
    return *static_cast<Script*>(ud);
}

std::string ascii_lower(std::string_view s) {
    std::string out(s.size(), '\0');
    for (std::size_t i = 0; i < s.size(); ++i) {
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    }
    return out;
}

std::string ascii_upper(std::string_view s) {
    std::string out(s.size(), '\0');
    for (std::size_t i = 0; i < s.size(); ++i) {
        out[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[i])));
    }
    return out;
}

void append_utf8_cp(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

struct LocaleJsonParser {
    std::string_view src;
    std::size_t pos = 0;
    std::string err;

    void skip_ws() noexcept {
        while (pos < src.size()) {
            const unsigned char c = static_cast<unsigned char>(src[pos]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos;
            else break;
        }
    }

    bool parse_hex4(uint32_t& out) noexcept {
        if (pos + 4 > src.size()) return false;
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = src[pos++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        out = v;
        return true;
    }

    bool parse_string(std::string& out) {
        out.clear();
        if (pos >= src.size() || src[pos] != '"') {
            err = "expected JSON string";
            return false;
        }
        ++pos;
        while (pos < src.size()) {
            const unsigned char c = static_cast<unsigned char>(src[pos++]);
            if (c == '"') return true;
            if (c < 0x20u) {
                err = "unescaped control character in JSON string";
                return false;
            }
            if (c == '\\') {
                if (pos >= src.size()) {
                    err = "unterminated JSON escape";
                    return false;
                }
                const char esc = src[pos++];
                switch (esc) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parse_hex4(cp)) {
                        err = "invalid \\u escape in JSON string";
                        return false;
                    }
                    if (cp >= 0xD800u && cp <= 0xDBFFu) {
                        if (pos + 2 <= src.size() && src[pos] == '\\' && src[pos + 1] == 'u') {
                            pos += 2;
                            uint32_t low = 0;
                            if (!parse_hex4(low) || low < 0xDC00u || low > 0xDFFFu) {
                                err = "invalid UTF-16 surrogate pair in JSON string";
                                return false;
                            }
                            cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                        } else {
                            err = "unpaired high surrogate in JSON string";
                            return false;
                        }
                    } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                        err = "unpaired low surrogate in JSON string";
                        return false;
                    }
                    if (cp == 0) {
                        err = "NUL escape not allowed in locale string";
                        return false;
                    }
                    append_utf8_cp(out, cp);
                    break;
                }
                default:
                    err = "unknown JSON escape sequence";
                    return false;
                }
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        err = "unterminated JSON string";
        return false;
    }

    bool skip_value(int depth) {
        if (depth > 16) {
            err = "JSON nesting depth exceeded";
            return false;
        }
        skip_ws();
        if (pos >= src.size()) {
            err = "unexpected end of JSON";
            return false;
        }
        const char c = src[pos];
        if (c == '"') {
            std::string tmp;
            return parse_string(tmp);
        }
        if (c == '{') {
            ++pos;
            skip_ws();
            if (pos < src.size() && src[pos] == '}') { ++pos; return true; }
            for (;;) {
                skip_ws();
                std::string k;
                if (!parse_string(k)) return false;
                skip_ws();
                if (pos >= src.size() || src[pos] != ':') { err = "expected ':'"; return false; }
                ++pos;
                if (!skip_value(depth + 1)) return false;
                skip_ws();
                if (pos < src.size() && src[pos] == ',') { ++pos; continue; }
                if (pos < src.size() && src[pos] == '}') { ++pos; return true; }
                err = "expected ',' or '}'";
                return false;
            }
        }
        if (c == '[') {
            ++pos;
            skip_ws();
            if (pos < src.size() && src[pos] == ']') { ++pos; return true; }
            for (;;) {
                if (!skip_value(depth + 1)) return false;
                skip_ws();
                if (pos < src.size() && src[pos] == ',') { ++pos; continue; }
                if (pos < src.size() && src[pos] == ']') { ++pos; return true; }
                err = "expected ',' or ']'";
                return false;
            }
        }
        if (src.compare(pos, 4, "true") == 0) { pos += 4; return true; }
        if (src.compare(pos, 5, "false") == 0) { pos += 5; return true; }
        if (src.compare(pos, 4, "null") == 0) { pos += 4; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            if (src[pos] == '-') ++pos;
            if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') { err = "invalid JSON number"; return false; }
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
            if (pos < src.size() && src[pos] == '.') {
                ++pos;
                if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') { err = "invalid JSON fraction"; return false; }
                while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
            }
            if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
                ++pos;
                if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos;
                if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') { err = "invalid JSON exponent"; return false; }
                while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
            }
            return true;
        }
        err = "unexpected token in JSON";
        return false;
    }
};

const bsx_locale_service_v1* get_locale_service(const Runtime& r) noexcept {
    if (!r.api.get_service) return nullptr;
    const auto* svc = static_cast<const bsx_locale_service_v1*>(r.api.get_service(BSX_LOCALE_SERVICE_V1));
    if (!svc || svc->struct_size < sizeof(bsx_locale_service_v1) || svc->api_version < BSX_LOCALE_VERSION) {
        return nullptr;
    }
    return svc;
}

std::string read_script_locale_file(Script& s, std::string_view dir, std::string_view code) {
    std::string rel;
    rel.reserve(dir.size() + 1 + code.size() + 5);
    rel.append(dir);
    rel.push_back('/');
    rel.append(code);
    rel.append(".json");
    if (!safe_relative_path(rel)) return {};

    if (s.locale_snapshot) {
        const std::string key = ascii_lower(rel);
        const auto it = s.locale_files.find(key);
        if (it == s.locale_files.end() || it->second.size() > kMaxLocaleFileBytes) return {};
        return it->second;
    }
    if (!s.directory) return {};
    try {
        Watchdog::HostPause pause(s.owner.watchdog);
        return s.directory->read(rel, kMaxLocaleFileBytes, true);
    } catch (const std::exception&) {
        return {};
    }
}

std::vector<std::string> build_fallback_chain(const I18nCatalog& cat, std::string_view lang) {
    std::vector<std::string> chain;
    auto push_unique = [&](std::string code) {
        if (code.empty() || code == "ENG") return;
        if (std::find(chain.begin(), chain.end(), code) == chain.end()) {
            chain.push_back(std::move(code));
        }
    };
    const std::string active = normalize_language_code(lang);
    push_unique(active);
    const auto it = cat.fallbacks.find(active);
    if (it != cat.fallbacks.end()) {
        for (const auto& fb : it->second) {
            push_unique(normalize_language_code(fb));
        }
    } else if (active == "SPA-MX") {
        push_unique("SPA-ES");
    }
    return chain;
}

void reload_catalog_for_language(Script& s, I18nCatalog& cat, std::string_view lang) {
    const std::string norm = normalize_language_code(lang);
    cat.loaded_lang = norm;
    cat.active_layers.clear();
    const auto chain = build_fallback_chain(cat, norm);
    if (cat.from_folder) {
        for (const auto& code : chain) {
            const std::string raw = read_script_locale_file(s, cat.dir, code);
            if (raw.empty()) continue;
            std::map<std::string, std::string, std::less<>> parsed;
            std::string err;
            if (parse_locale_json(raw, parsed, err)) {
                if (!parsed.empty()) cat.active_layers.push_back(std::move(parsed));
            } else {
                s.owner.log(BSX_LOG_WARN, "[" + s.folder + "] i18n: failed to parse " +
                            cat.dir + "/" + code + ".json: " + err);
            }
        }
    } else {
        for (const auto& code : chain) {
            const auto it = cat.inline_tables.find(code);
            if (it != cat.inline_tables.end() && !it->second.empty()) {
                cat.active_layers.push_back(it->second);
            }
        }
    }
}

const std::string* lookup_catalog_key(const I18nCatalog* cat, std::string_view key) noexcept {
    if (!cat) return nullptr;
    for (const auto& layer : cat->active_layers) {
        const auto it = layer.find(key);
        if (it != layer.end()) return &it->second;
    }
    const auto eng_it = cat->eng_map.find(key);
    if (eng_it != cat->eng_map.end()) return &eng_it->second;
    return nullptr;
}

bool is_var_char(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
}

void format_template_with_lua_vars(lua_State* L, std::string_view tmpl, int vars_idx, std::string& out) {
    out.clear();
    if (vars_idx <= 0 || lua_type(L, vars_idx) != LUA_TTABLE) {
        out.assign(tmpl.data(), (std::min)(tmpl.size(), kMaxFormatBytes));
        return;
    }
    out.reserve((std::min)(tmpl.size() + 32, kMaxFormatBytes));
    std::size_t i = 0;
    while (i < tmpl.size() && out.size() < kMaxFormatBytes) {
        if (tmpl[i] == '{') {
            std::size_t end = i + 1;
            while (end < tmpl.size() && end - (i + 1) < 64 && is_var_char(static_cast<unsigned char>(tmpl[end]))) {
                ++end;
            }
            if (end > i + 1 && end < tmpl.size() && tmpl[end] == '}') {
                const std::string_view name = tmpl.substr(i + 1, end - (i + 1));
                lua_pushlstring(L, name.data(), name.size());
                lua_rawget(L, vars_idx);
                const int vt = lua_type(L, -1);
                bool replaced = false;
                if (vt == LUA_TSTRING) {
                    std::size_t vlen = 0;
                    const char* vstr = lua_tolstring(L, -1, &vlen);
                    const std::size_t avail = kMaxFormatBytes - out.size();
                    out.append(vstr, (std::min)(vlen, avail));
                    replaced = true;
                } else if (vt == LUA_TNUMBER) {
                    const double num = lua_tonumber(L, -1);
                    char numbuf[64]{};
                    if (std::isfinite(num) && std::floor(num) == num &&
                        num >= -9007199254740992.0 && num <= 9007199254740992.0) {
                        std::snprintf(numbuf, sizeof numbuf, "%lld", static_cast<long long>(num));
                    } else {
                        std::snprintf(numbuf, sizeof numbuf, "%.14g", num);
                    }
                    const std::size_t vlen = std::strlen(numbuf);
                    const std::size_t avail = kMaxFormatBytes - out.size();
                    out.append(numbuf, (std::min)(vlen, avail));
                    replaced = true;
                } else if (vt == LUA_TBOOLEAN) {
                    const char* bstr = lua_toboolean(L, -1) ? "true" : "false";
                    const std::size_t vlen = std::strlen(bstr);
                    const std::size_t avail = kMaxFormatBytes - out.size();
                    out.append(bstr, (std::min)(vlen, avail));
                    replaced = true;
                }
                lua_pop(L, 1);
                if (replaced) {
                    i = end + 1;
                    continue;
                }
            }
        }
        out.push_back(tmpl[i++]);
    }
}

void push_locale_info_table(lua_State* L, const LocaleState& loc) {
    lua_createtable(L, 0, 4);
    lua_pushlstring(L, loc.code.data(), loc.code.size());
    lua_setfield(L, -2, "code");
    lua_pushlstring(L, loc.native_name.data(), loc.native_name.size());
    lua_setfield(L, -2, "native_name");
    lua_pushlstring(L, loc.source.data(), loc.source.size());
    lua_setfield(L, -2, "source");
    lua_pushboolean(L, loc.is_rtl ? 1 : 0);
    lua_setfield(L, -2, "is_rtl");
}

struct TranslatorRef {
    Script* script = nullptr;
    uint64_t generation = 0;
    std::size_t catalog_idx = 0;
};

I18nCatalog* resolve_translator(const TranslatorRef* ref) noexcept {
    if (!ref || !ref->script) return nullptr;
    auto& s = *ref->script;
    if (s.generation != ref->generation || !s.i18n) return nullptr;
    if (ref->catalog_idx >= s.i18n->catalogs.size()) return nullptr;
    return s.i18n->catalogs[ref->catalog_idx].get();
}

__declspec(noinline) int translate_with_catalog(lua_State* L, const I18nCatalog* cat, int key_idx) {
    std::size_t klen = 0;
    const char* kraw = luaL_checklstring(L, key_idx, &klen);
    const std::string_view key(kraw ? kraw : "", klen);

    int vars_idx = 0;
    std::string_view fallback;
    bool has_fallback = false;
    const int argc = lua_gettop(L);
    if (argc >= key_idx + 1 && !lua_isnil(L, key_idx + 1)) {
        const int t2 = lua_type(L, key_idx + 1);
        if (t2 == LUA_TTABLE) {
            vars_idx = key_idx + 1;
            if (argc >= key_idx + 2 && !lua_isnil(L, key_idx + 2)) {
                std::size_t flen = 0;
                const char* fraw = luaL_checklstring(L, key_idx + 2, &flen);
                fallback = std::string_view(fraw ? fraw : "", flen);
                has_fallback = true;
            }
        } else if (t2 == LUA_TSTRING) {
            std::size_t flen = 0;
            const char* fraw = lua_tolstring(L, key_idx + 1, &flen);
            fallback = std::string_view(fraw ? fraw : "", flen);
            has_fallback = true;
        } else {
            return -1; // signal argument type error cleanly to caller
        }
    }

    const std::string* found = lookup_catalog_key(cat, key);
    const std::string_view tmpl = found ? std::string_view(*found) : (has_fallback ? fallback : key);
    auto& s = self(L);
    format_template_with_lua_vars(L, tmpl, vars_idx, s.scratch);
    lua_pushlstring(L, s.scratch.data(), s.scratch.size());
    return 1;
}

__declspec(noinline) int translate_list_with_catalog(lua_State* L, const I18nCatalog* cat, int keys_idx) {
    if (lua_type(L, keys_idx) != LUA_TTABLE) return -1;
    int vars_idx = 0;
    const int argc = lua_gettop(L);
    if (argc >= keys_idx + 1 && !lua_isnil(L, keys_idx + 1)) {
        if (lua_type(L, keys_idx + 1) != LUA_TTABLE) return -2;
        vars_idx = keys_idx + 1;
    }
    const std::size_t n = lua_objlen(L, keys_idx);
    if (n > 256) return -3;
    auto& s = self(L);
    lua_createtable(L, static_cast<int>(n), 0);
    const int out_tbl = lua_gettop(L);
    for (std::size_t i = 1; i <= n; ++i) {
        lua_rawgeti(L, keys_idx, static_cast<int>(i));
        if (lua_type(L, -1) != LUA_TSTRING) {
            lua_pop(L, 2);
            return -4;
        }
        std::size_t klen = 0;
        const char* kraw = lua_tolstring(L, -1, &klen);
        const std::string_view key(kraw ? kraw : "", klen);
        const std::string* found = lookup_catalog_key(cat, key);
        const std::string_view tmpl = found ? std::string_view(*found) : key;
        format_template_with_lua_vars(L, tmpl, vars_idx, s.scratch);
        lua_pop(L, 1);
        lua_pushlstring(L, s.scratch.data(), s.scratch.size());
        lua_rawseti(L, out_tbl, static_cast<int>(i));
    }
    return 1;
}

bool arg1_is_translator_table(lua_State* L) noexcept {
    return lua_gettop(L) >= 1 && lua_type(L, 1) == LUA_TTABLE &&
           lua_rawequal(L, 1, lua_upvalueindex(2)) != 0;
}

int translator_call(lua_State* L) {
    const auto* ref = static_cast<const TranslatorRef*>(lua_touserdata(L, lua_upvalueindex(1)));
    const I18nCatalog* cat = resolve_translator(ref);
    // __call passes (table, key, ...)
    const int rc = translate_with_catalog(L, cat, 2);
    if (rc < 0) return luaL_error(L, "i18n.t expects vars table or fallback string");
    return rc;
}

int translator_t(lua_State* L) {
    const auto* ref = static_cast<const TranslatorRef*>(lua_touserdata(L, lua_upvalueindex(1)));
    const I18nCatalog* cat = resolve_translator(ref);
    const int key_idx = arg1_is_translator_table(L) ? 2 : 1;
    const int rc = translate_with_catalog(L, cat, key_idx);
    if (rc < 0) return luaL_error(L, "i18n.t expects vars table or fallback string");
    return rc;
}

int translator_list(lua_State* L) {
    const auto* ref = static_cast<const TranslatorRef*>(lua_touserdata(L, lua_upvalueindex(1)));
    const I18nCatalog* cat = resolve_translator(ref);
    const int keys_idx = arg1_is_translator_table(L) ? 2 : 1;
    const int rc = translate_list_with_catalog(L, cat, keys_idx);
    if (rc == -1) return luaL_error(L, "i18n.list expects a table of keys");
    if (rc == -2) return luaL_error(L, "i18n.list vars must be a table");
    if (rc == -3) return luaL_error(L, "i18n.list exceeds 256 items");
    if (rc == -4) return luaL_error(L, "i18n.list keys must be strings");
    return rc;
}

__declspec(noinline) int push_active_language_pair(lua_State* L) {
    auto& s = self(L);
    LocaleState loc;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        loc = query_active_locale(s.owner);
    }
    lua_pushlstring(L, loc.code.data(), loc.code.size());
    push_locale_info_table(L, loc);
    return 2;
}

int lua_i18n_language(lua_State* L) {
    return push_active_language_pair(L);
}

int lua_i18n_is_rtl(lua_State* L) {
    auto& s = self(L);
    bool rtl = false;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        rtl = query_active_locale(s.owner).is_rtl;
    }
    lua_pushboolean(L, rtl ? 1 : 0);
    return 1;
}

int lua_i18n_languages(lua_State* L) {
    auto& s = self(L);
    std::vector<CanonicalLanguage> entries;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        const auto* svc = get_locale_service(s.owner);
        if (svc && svc->language_count && svc->language_at) {
            const uint32_t count = (std::min)(svc->language_count(svc->context), 64u);
            entries.reserve(count);
            for (uint32_t i = 0; i < count; ++i) {
                bsx_locale_info_v1 info{};
                info.struct_size = sizeof(info);
                if (svc->language_at(svc->context, i, &info) == BSX_OK && info.code[0]) {
                    entries.push_back({info.code, info.native_name, (info.flags & BSX_LOCALE_FLAG_RTL) != 0});
                }
            }
        }
    }
    if (!entries.empty()) {
        lua_createtable(L, static_cast<int>(entries.size()), 0);
        for (std::size_t i = 0; i < entries.size(); ++i) {
            lua_createtable(L, 0, 3);
            lua_pushstring(L, entries[i].code); lua_setfield(L, -2, "code");
            lua_pushstring(L, entries[i].native_name); lua_setfield(L, -2, "native_name");
            lua_pushboolean(L, entries[i].is_rtl ? 1 : 0); lua_setfield(L, -2, "is_rtl");
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        return 1;
    }
    lua_createtable(L, static_cast<int>(kCanonicalLanguageCount), 0);
    for (std::size_t i = 0; i < kCanonicalLanguageCount; ++i) {
        const auto& lang = kCanonicalLanguages[i];
        lua_createtable(L, 0, 3);
        lua_pushstring(L, lang.code); lua_setfield(L, -2, "code");
        lua_pushstring(L, lang.native_name); lua_setfield(L, -2, "native_name");
        lua_pushboolean(L, lang.is_rtl ? 1 : 0); lua_setfield(L, -2, "is_rtl");
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
}

int lua_i18n_t(lua_State* L) {
    auto& s = self(L);
    const I18nCatalog* cat = (s.i18n && s.i18n->last_catalog) ? s.i18n->last_catalog.get() : nullptr;
    const int rc = translate_with_catalog(L, cat, 1);
    if (rc < 0) return luaL_error(L, "i18n.t expects vars table or fallback string");
    return rc;
}

int lua_i18n_on_change(lua_State* L) {
    return register_event_callback(L, BSX_EVENT_LANGUAGE_CHANGED, 1);
}

bool parse_fallbacks_opt(lua_State* L, int opts_idx,
                         std::map<std::string, std::vector<std::string>, std::less<>>& out,
                         const char*& err_out) {
    if (opts_idx <= 0 || lua_isnil(L, opts_idx)) return true;
    if (lua_type(L, opts_idx) != LUA_TTABLE) {
        err_out = "i18n.load opts must be a table";
        return false;
    }
    lua_getfield(L, opts_idx, "fallbacks");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (lua_type(L, -1) != LUA_TTABLE) {
        lua_pop(L, 1);
        err_out = "i18n.load opts.fallbacks must be a table";
        return false;
    }
    const int fb_tbl = lua_gettop(L);
    lua_pushnil(L);
    while (lua_next(L, fb_tbl) != 0) {
        if (lua_type(L, -2) != LUA_TSTRING) {
            lua_pop(L, 3);
            err_out = "i18n.load opts.fallbacks keys must be language code strings";
            return false;
        }
        std::size_t klen = 0;
        const char* kraw = lua_tolstring(L, -2, &klen);
        const std::string code = ascii_upper(std::string_view(kraw ? kraw : "", klen));
        std::vector<std::string> targets;
        if (lua_type(L, -1) == LUA_TSTRING) {
            std::size_t vlen = 0;
            const char* vraw = lua_tolstring(L, -1, &vlen);
            targets.push_back(ascii_upper(std::string_view(vraw ? vraw : "", vlen)));
        } else if (lua_type(L, -1) == LUA_TTABLE) {
            const std::size_t n = (std::min<std::size_t>)(lua_objlen(L, -1), 16u);
            for (std::size_t i = 1; i <= n; ++i) {
                lua_rawgeti(L, -1, static_cast<int>(i));
                if (lua_type(L, -1) != LUA_TSTRING) {
                    lua_pop(L, 4);
                    err_out = "i18n.load opts.fallbacks array entries must be strings";
                    return false;
                }
                std::size_t vlen = 0;
                const char* vraw = lua_tolstring(L, -1, &vlen);
                targets.push_back(ascii_upper(std::string_view(vraw ? vraw : "", vlen)));
                lua_pop(L, 1);
            }
        } else {
            lua_pop(L, 3);
            err_out = "i18n.load opts.fallbacks values must be a code string or array of code strings";
            return false;
        }
        out[code] = std::move(targets);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return true;
}

bool parse_inline_tables(lua_State* L, int tbl_idx, I18nCatalog& cat, const char*& err_out) {
    std::size_t total_entries = 0;
    lua_pushnil(L);
    while (lua_next(L, tbl_idx) != 0) {
        if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TTABLE) {
            lua_pop(L, 2);
            err_out = "i18n.load inline table must map language codes to string tables";
            return false;
        }
        std::size_t klen = 0;
        const char* kraw = lua_tolstring(L, -2, &klen);
        const std::string code = ascii_upper(std::string_view(kraw ? kraw : "", klen));
        const int lang_tbl = lua_gettop(L);
        std::map<std::string, std::string, std::less<>> entries;
        lua_pushnil(L);
        while (lua_next(L, lang_tbl) != 0) {
            if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING) {
                if (++total_entries > kMaxLocaleEntries * 16) {
                    lua_pop(L, 4);
                    err_out = "i18n.load inline table entry limit exceeded";
                    return false;
                }
                std::size_t eklen = 0, evlen = 0;
                const char* ek = lua_tolstring(L, -2, &eklen);
                const char* ev = lua_tolstring(L, -1, &evlen);
                if (eklen > 0 && ek[0] != '@') {
                    entries.emplace(std::string(ek, eklen), std::string(ev, evlen));
                }
            }
            lua_pop(L, 1);
        }
        if (code == "ENG") cat.eng_map = entries;
        cat.inline_tables[code] = std::move(entries);
        lua_pop(L, 1);
    }
    return true;
}

__declspec(noinline) const char* build_catalog_from_lua(lua_State* L, std::size_t& out_idx) {
    auto& s = self(L);
    if (s.stopping) return "script is stopping";
    if (!s.i18n) s.i18n = std::make_unique<I18nState>();

    auto cat = std::make_shared<I18nCatalog>();
    const int argc = lua_gettop(L);
    bool folder_mode = true;
    std::string dir = "locales";
    int opts_idx = 0;

    if (argc >= 1 && !lua_isnil(L, 1)) {
        const int t1 = lua_type(L, 1);
        if (t1 == LUA_TSTRING) {
            std::size_t dlen = 0;
            const char* draw = lua_tolstring(L, 1, &dlen);
            dir.assign(draw ? draw : "", dlen);
            if (argc >= 2 && !lua_isnil(L, 2)) opts_idx = 2;
        } else if (t1 == LUA_TTABLE) {
            // Distinguish opts table ({ dir = "locales", fallbacks = ... }) from inline map ({ ENG = {...} }).
            lua_getfield(L, 1, "dir");
            const bool has_dir_str = lua_type(L, -1) == LUA_TSTRING;
            if (has_dir_str) {
                std::size_t dlen = 0;
                const char* draw = lua_tolstring(L, -1, &dlen);
                dir.assign(draw ? draw : "", dlen);
                opts_idx = 1;
            }
            lua_pop(L, 1);
            if (!has_dir_str) {
                folder_mode = false;
                if (argc >= 2 && !lua_isnil(L, 2)) opts_idx = 2;
            }
        } else {
            return "i18n.load expects a folder path string, inline table, or nil";
        }
    }

    const char* err = nullptr;
    if (!parse_fallbacks_opt(L, opts_idx, cat->fallbacks, err)) {
        return err;
    }

    if (folder_mode) {
        while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
        if (dir.empty() || !safe_relative_path(dir)) {
            return "i18n.load folder path must be a safe relative path inside the script folder";
        }
        const std::string lower_dir = ascii_lower(dir);
        if (lower_dir == "data" || lower_dir.compare(0, 5, "data/") == 0 || lower_dir.compare(0, 5, "data\\") == 0) {
            return "i18n.load cannot read writable data/ directory";
        }
        for (char& ch : dir) {
            if (ch == '\\') ch = '/';
        }
        for (std::size_t i = 0; i < s.i18n->catalogs.size(); ++i) {
            const auto& existing = s.i18n->catalogs[i];
            if (existing && existing->from_folder && existing->dir == dir &&
                existing->fallbacks == cat->fallbacks) {
                {
                    Watchdog::HostPause pause(s.owner.watchdog);
                    const LocaleState loc = query_active_locale(s.owner);
                    if (existing->loaded_lang != loc.code) {
                        reload_catalog_for_language(s, *existing, loc.code);
                    }
                }
                out_idx = i;
                s.i18n->last_catalog = existing;
                return nullptr;
            }
        }
        if (s.i18n->catalogs.size() >= kMaxCatalogsPerScript) {
            return "i18n catalog limit exceeded (max 16)";
        }
        cat->from_folder = true;
        cat->dir = dir;
        const std::string eng_raw = read_script_locale_file(s, cat->dir, "ENG");
        if (!eng_raw.empty()) {
            std::string perr;
            if (!parse_locale_json(eng_raw, cat->eng_map, perr)) {
                s.owner.log(BSX_LOG_WARN, "[" + s.folder + "] i18n: failed to parse " +
                            cat->dir + "/ENG.json: " + perr);
                cat->eng_map.clear();
            }
        }
    } else {
        if (s.i18n->catalogs.size() >= kMaxCatalogsPerScript) {
            return "i18n catalog limit exceeded (max 16)";
        }
        cat->from_folder = false;
        if (!parse_inline_tables(L, 1, *cat, err)) {
            return err;
        }
    }

    {
        Watchdog::HostPause pause(s.owner.watchdog);
        const LocaleState loc = query_active_locale(s.owner);
        reload_catalog_for_language(s, *cat, loc.code);
    }
    out_idx = s.i18n->catalogs.size();
    s.i18n->catalogs.push_back(cat);
    s.i18n->last_catalog = std::move(cat);
    return nullptr;
}

int lua_i18n_load(lua_State* L) {
    std::size_t idx = 0;
    const char* err = build_catalog_from_lua(L, idx);
    if (err) return luaL_error(L, "%s", err);

    auto& s = self(L);
    lua_createtable(L, 0, 4);
    const int tbl = lua_gettop(L);

    auto* ref = static_cast<TranslatorRef*>(lua_newuserdata(L, sizeof(TranslatorRef)));
    ref->script = &s;
    ref->generation = s.generation;
    ref->catalog_idx = idx;
    const int ud = lua_gettop(L);

    lua_pushvalue(L, ud); lua_pushvalue(L, tbl); lua_pushcclosure(L, translator_t, 2);
    lua_setfield(L, tbl, "t");
    lua_pushvalue(L, ud); lua_pushvalue(L, tbl); lua_pushcclosure(L, translator_list, 2);
    lua_setfield(L, tbl, "list");
    lua_pushcfunction(L, lua_i18n_language);
    lua_setfield(L, tbl, "language");
    lua_pushcfunction(L, lua_i18n_is_rtl);
    lua_setfield(L, tbl, "is_rtl");

    lua_createtable(L, 0, 2);
    lua_pushvalue(L, ud); lua_pushcclosure(L, translator_call, 1);
    lua_setfield(L, -2, "__call");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, tbl);

    lua_pop(L, 1); // pop ud; tbl remains on top
    return 1;
}

std::string sanitize_mod_name(std::string_view raw) {
    std::string out;
    const std::size_t n = (std::min)(raw.size(), std::size_t(127));
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        out.push_back(c < 32 ? ' ' : static_cast<char>(c));
    }
    return out;
}
} // namespace

const CanonicalLanguage* canonical_languages() noexcept {
    return kCanonicalLanguages;
}

const CanonicalLanguage* find_canonical_language(std::string_view code) noexcept {
    if (code.empty() || code.size() >= BSX_LOCALE_MAX_CODE) return nullptr;
    for (std::size_t i = 0; i < kCanonicalLanguageCount; ++i) {
        const char* target = kCanonicalLanguages[i].code;
        std::size_t j = 0;
        while (j < code.size() && target[j] != '\0') {
            const char a = static_cast<char>(std::toupper(static_cast<unsigned char>(code[j])));
            if (a != target[j]) break;
            ++j;
        }
        if (j == code.size() && target[j] == '\0') return &kCanonicalLanguages[i];
    }
    return nullptr;
}

std::string normalize_language_code(std::string_view raw) {
    if (const auto* lang = find_canonical_language(raw)) return lang->code;
    return "ENG";
}

bool parse_locale_json(std::string_view bytes,
                       std::map<std::string, std::string, std::less<>>& out,
                       std::string& error_out) {
    out.clear();
    error_out.clear();
    if (bytes.size() > kMaxLocaleFileBytes) {
        error_out = "locale JSON exceeds 64 KiB limit";
        return false;
    }
    if (bytes.size() >= 3 &&
        static_cast<unsigned char>(bytes[0]) == 0xEFu &&
        static_cast<unsigned char>(bytes[1]) == 0xBBu &&
        static_cast<unsigned char>(bytes[2]) == 0xBFu) {
        bytes.remove_prefix(3);
    }
    LocaleJsonParser p{bytes, 0, {}};
    p.skip_ws();
    if (p.pos >= bytes.size() || bytes[p.pos] != '{') {
        error_out = "locale JSON must be a top-level object";
        return false;
    }
    ++p.pos;
    p.skip_ws();
    if (p.pos < bytes.size() && bytes[p.pos] == '}') {
        ++p.pos;
        p.skip_ws();
        if (p.pos != bytes.size()) {
            error_out = "trailing data after locale JSON object";
            return false;
        }
        return true;
    }
    std::size_t count = 0;
    for (;;) {
        p.skip_ws();
        std::string key;
        if (!p.parse_string(key)) { error_out = p.err; return false; }
        p.skip_ws();
        if (p.pos >= bytes.size() || bytes[p.pos] != ':') {
            error_out = "expected ':' in locale JSON";
            return false;
        }
        ++p.pos;
        p.skip_ws();
        if (!key.empty() && key[0] == '@') {
            // Ignore metadata blocks such as "@source" hashes.
            if (!p.skip_value(0)) { error_out = p.err; return false; }
        } else {
            if (p.pos < bytes.size() && bytes[p.pos] == '"') {
                std::string val;
                if (!p.parse_string(val)) { error_out = p.err; return false; }
                if (++count > kMaxLocaleEntries) {
                    error_out = "locale JSON exceeds 4096 entries";
                    return false;
                }
                out[std::move(key)] = std::move(val);
            } else {
                error_out = "locale JSON value must be a string";
                return false;
            }
        }
        p.skip_ws();
        if (p.pos < bytes.size() && bytes[p.pos] == ',') { ++p.pos; continue; }
        if (p.pos < bytes.size() && bytes[p.pos] == '}') { ++p.pos; break; }
        error_out = "expected ',' or '}' in locale JSON";
        return false;
    }
    p.skip_ws();
    if (p.pos != bytes.size()) {
        error_out = "trailing data after locale JSON object";
        return false;
    }
    return true;
}

uint64_t query_locale_revision(const Runtime& r) noexcept {
    const auto* svc = get_locale_service(r);
    if (!svc || !svc->revision) return 0;
    try {
        return svc->revision(svc->context);
    } catch (...) {
        return 0;
    }
}

LocaleState query_active_locale(const Runtime& r) {
    LocaleState out;
    const auto* svc = get_locale_service(r);
    if (!svc || !svc->snapshot) return out;
    bsx_locale_snapshot_v1 snap{};
    snap.struct_size = sizeof(snap);
    try {
        if (svc->snapshot(svc->context, &snap) != BSX_OK) return out;
    } catch (...) {
        return out;
    }
    out.revision = snap.revision;
    const auto* canon = find_canonical_language(snap.code);
    out.code = canon ? canon->code : "ENG";
    out.native_name = snap.native_name[0] ? std::string(snap.native_name)
                                          : std::string(canon ? canon->native_name : "English");
    out.is_rtl = ((snap.flags & BSX_LOCALE_FLAG_RTL) != 0) || (canon && canon->is_rtl);
    if (snap.source == BSX_LOCALE_SOURCE_GAME) out.source = "game";
    else if (snap.source == BSX_LOCALE_SOURCE_OVERRIDE) out.source = "override";
    else out.source = "default";
    return out;
}

void setup_i18n_module(lua_State* L, int bsx_table) {
    const int abs = bsx_table > 0 ? bsx_table : lua_gettop(L) + bsx_table + 1;
    lua_newtable(L);
    lua_pushcfunction(L, lua_i18n_language);  lua_setfield(L, -2, "language");
    lua_pushcfunction(L, lua_i18n_is_rtl);    lua_setfield(L, -2, "is_rtl");
    lua_pushcfunction(L, lua_i18n_languages); lua_setfield(L, -2, "languages");
    lua_pushcfunction(L, lua_i18n_load);      lua_setfield(L, -2, "load");
    lua_pushcfunction(L, lua_i18n_t);         lua_setfield(L, -2, "t");
    lua_pushcfunction(L, lua_i18n_on_change); lua_setfield(L, -2, "on_change");
    lua_setfield(L, abs, "i18n");
}

void cleanup_i18n(Script& s) noexcept {
    s.i18n.reset();
}

void sync_initial_locale(Runtime& r) {
    const LocaleState loc = query_active_locale(r);
    r.has_locale_obs = true;
    r.last_locale_revision = loc.revision;
    r.current_locale = loc;
}

void refresh_script_localized_name(Script& s) {
    std::string next_name;
    const std::string& active = s.owner.current_locale.code;
    std::vector<std::string> candidates;
    if (!active.empty() && active != "ENG") {
        candidates.push_back(active);
        if (active == "SPA-MX") candidates.push_back("SPA-ES");
    }
    candidates.push_back("ENG");
    for (const auto& code : candidates) {
        const std::string raw = read_script_locale_file(s, "locales", code);
        if (raw.empty()) continue;
        std::map<std::string, std::string, std::less<>> parsed;
        std::string err;
        if (!parse_locale_json(raw, parsed, err)) continue;
        const auto it = parsed.find("_mod_name");
        if (it != parsed.end() && !it->second.empty()) {
            next_name = sanitize_mod_name(it->second);
            break;
        }
    }
    s.localized_name = std::move(next_name);
}

void poll_locale_events(Runtime& r) {
    const uint64_t rev = query_locale_revision(r);
    if (r.has_locale_obs && rev == r.last_locale_revision) return;
    const LocaleState next = query_active_locale(r);
    if (!r.has_locale_obs) {
        r.has_locale_obs = true;
        r.last_locale_revision = next.revision;
        r.current_locale = next;
        return;
    }
    r.last_locale_revision = next.revision;
    const std::string prev_code = r.current_locale.code;
    const bool code_changed = (next.code != prev_code);
    const bool source_changed = (next.source != r.current_locale.source);
    r.current_locale = next;
    if (!code_changed && !source_changed) return;

    bool status_dirty = false;
    for (auto& s : r.scripts) {
        if (!s) continue;
        if (code_changed && s->i18n) {
            for (auto& cat : s->i18n->catalogs) {
                if (cat) reload_catalog_for_language(*s, *cat, next.code);
            }
        }
        if (code_changed) {
            const std::string before = s->localized_name;
            refresh_script_localized_name(*s);
            if (s->localized_name != before) status_dirty = true;
        }
    }
    if (status_dirty) r.publish_status();

    if (!code_changed) return;

    Event ev{};
    ev.type = BSX_EVENT_LANGUAGE_CHANGED;
    const auto copy_arr = [](auto& dst, std::string_view src) {
        const auto n = (std::min)(dst.size() - 1, src.size());
        if (n) std::memcpy(dst.data(), src.data(), n);
        dst[n] = 0;
    };
    copy_arr(ev.tag_text, next.code);
    copy_arr(ev.sub_text, prev_code);
    copy_arr(ev.path, next.native_name);
    ev.cur_bool0 = next.is_rtl;
    if (next.source == "game") ev.stage = BSX_LOCALE_SOURCE_GAME;
    else if (next.source == "override") ev.stage = BSX_LOCALE_SOURCE_OVERRIDE;
    else ev.stage = BSX_LOCALE_SOURCE_DEFAULT;
    r.record_event_spy(ev);
    for (auto& s : r.scripts) {
        if (s) r.emit(*s, ev);
    }
}
} // namespace bsx::lua
