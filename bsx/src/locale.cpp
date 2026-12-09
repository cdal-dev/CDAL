// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "locale.hpp"
#include "settings.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <guiddef.h>
#else
#include <unistd.h>
#endif

namespace bsx {
namespace locale {
namespace {

// Exact canonical codes and UTF-8 native names matching Crimson Desert and Crimson FastLoad.
// Hex escapes keep identical UTF-8 bytes independent of compiler source codepage.
constexpr LanguageEntry kLanguages[kLanguageCount] = {
    {"ENG", "English", 0u},
    {"GER", "Deutsch", 0u},
    {"FRE", "Fran\xC3\xA7" "ais", 0u},
    {"SPA-ES", "Espa\xC3\xB1ol (Espa\xC3\xB1" "a)", 0u},
    {"SPA-MX", "Espa\xC3\xB1ol (M\xC3\xA9xico)", 0u},
    {"ITA", "Italiano", 0u},
    {"POL", "Polski", 0u},
    {"POR-BR", "Portugu\xC3\xAAs (Brasil)", 0u},
    {"RUS", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9", 0u},
    {"TUR", "T\xC3\xBCrk\xC3\xA7" "e", 0u},
    {"JPN", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", 0u},
    {"KOR", "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4", 0u},
    {"ZHO-CN", "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87", 0u},
    {"ZHO-TW", "\xE7\xB9\x81\xE9\xAB\x94\xE4\xB8\xAD\xE6\x96\x87", 0u},
    {"ARA", "\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9", BSX_LOCALE_FLAG_RTL},
};

std::string_view trim_sv(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
        s.remove_suffix(1);
    return s;
}

bool iequals_ascii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        const unsigned char la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca + ('a' - 'A')) : ca;
        const unsigned char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb + ('a' - 'A')) : cb;
        if (la != lb) return false;
    }
    return true;
}

bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool has_closing_engine_option_save(std::string_view xml) noexcept {
    constexpr std::string_view kTag = "</EngineOptionSave";
    std::size_t pos = 0;
    while ((pos = xml.find(kTag, pos)) != std::string_view::npos) {
        std::size_t i = pos + kTag.size();
        while (i < xml.size() && is_space(xml[i])) ++i;
        if (i < xml.size() && xml[i] == '>') return true;
        pos += kTag.size();
    }
    return false;
}

std::string encode_utf16le_with_bom(std::string_view utf8) {
    std::string out;
    out.reserve(2 + utf8.size() * 2);
    out.push_back(static_cast<char>(0xFF));
    out.push_back(static_cast<char>(0xFE));
    auto emit_u16 = [&](std::uint16_t u) {
        out.push_back(static_cast<char>(u & 0xFFu));
        out.push_back(static_cast<char>((u >> 8) & 0xFFu));
    };
    std::size_t i = 0;
    while (i < utf8.size()) {
        const unsigned char b0 = static_cast<unsigned char>(utf8[i]);
        std::uint32_t cp = 0;
        if (b0 < 0x80u) {
            cp = b0;
            ++i;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1 < utf8.size()) {
            cp = ((b0 & 0x1Fu) << 6) | (static_cast<unsigned char>(utf8[i + 1]) & 0x3Fu);
            i += 2;
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2 < utf8.size()) {
            cp = ((b0 & 0x0Fu) << 12) |
                 ((static_cast<unsigned char>(utf8[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(utf8[i + 2]) & 0x3Fu);
            i += 3;
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3 < utf8.size()) {
            cp = ((b0 & 0x07u) << 18) |
                 ((static_cast<unsigned char>(utf8[i + 1]) & 0x3Fu) << 12) |
                 ((static_cast<unsigned char>(utf8[i + 2]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(utf8[i + 3]) & 0x3Fu);
            i += 4;
        } else {
            cp = 0xFFFDu;
            ++i;
        }
        if (cp <= 0xFFFFu) {
            emit_u16(static_cast<std::uint16_t>(cp));
        } else {
            cp -= 0x10000u;
            emit_u16(static_cast<std::uint16_t>(0xD800u + (cp >> 10)));
            emit_u16(static_cast<std::uint16_t>(0xDC00u + (cp & 0x3FFu)));
        }
    }
    return out;
}

std::atomic<std::uint64_t> g_tmp_serial{0};

}  // namespace

const LanguageEntry* find_language(std::string_view code) noexcept {
    code = trim_sv(code);
    for (const auto& entry : kLanguages) {
        if (iequals_ascii(code, entry.code)) return &entry;
    }
    return nullptr;
}

const LanguageEntry& language_by_index(std::uint32_t index) noexcept {
    return kLanguages[index < kLanguageCount ? index : 0u];
}

bool is_valid_language_setting(std::string_view value) noexcept {
    value = trim_sv(value);
    return iequals_ascii(value, "auto") || find_language(value) != nullptr;
}

std::string normalize_language_setting(std::string_view value) {
    value = trim_sv(value);
    if (iequals_ascii(value, "auto")) return "auto";
    if (const auto* e = find_language(value)) return e->code;
    return {};
}

std::filesystem::path default_game_option_file() {
#if defined(_WIN32)
    std::filesystem::path local_app_data;
    // Dynamically resolve SHGetKnownFolderPath(FOLDERID_LocalAppData) + CoTaskMemFree
    // to avoid adding static shell32/ole32 DLL imports to BSX.asi.
    static constexpr GUID kFolderIdLocalAppData = {
        0xF1B32785u, 0x6FBAu, 0x4FCFu, {0x9Du, 0x55u, 0x7Bu, 0x8Eu, 0x7Fu, 0x15u, 0x70u, 0x91u}
    };
    using KnownFolderFn = HRESULT(WINAPI*)(const GUID*, DWORD, HANDLE, wchar_t**);
    using CoTaskMemFreeFn = void(WINAPI*)(void*);
    HMODULE shell = ::GetModuleHandleW(L"shell32.dll");
    bool shell_loaded = false;
    if (!shell) {
        shell = ::LoadLibraryExW(L"shell32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        shell_loaded = shell != nullptr;
    }
    HMODULE ole = ::GetModuleHandleW(L"ole32.dll");
    bool ole_loaded = false;
    if (!ole) {
        ole = ::LoadLibraryExW(L"ole32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        ole_loaded = ole != nullptr;
    }
    if (shell && ole) {
        const auto get_known = reinterpret_cast<KnownFolderFn>(
            reinterpret_cast<void (*)()>(::GetProcAddress(shell, "SHGetKnownFolderPath")));
        const auto free_mem = reinterpret_cast<CoTaskMemFreeFn>(
            reinterpret_cast<void (*)()>(::GetProcAddress(ole, "CoTaskMemFree")));
        if (get_known && free_mem) {
            wchar_t* wide_path = nullptr;
            if (SUCCEEDED(get_known(&kFolderIdLocalAppData, 0, nullptr, &wide_path)) && wide_path) {
                if (*wide_path) local_app_data = std::filesystem::path(wide_path);
                free_mem(wide_path);
            }
        }
    }
    if (ole_loaded) ::FreeLibrary(ole);
    if (shell_loaded) ::FreeLibrary(shell);

    if (local_app_data.empty()) {
        const DWORD needed = ::GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
        if (needed > 1 && needed <= 32768) {
            std::wstring buf(needed, L'\0');
            const DWORD got = ::GetEnvironmentVariableW(L"LOCALAPPDATA", buf.data(), needed);
            if (got > 0 && got < needed) {
                buf.resize(got);
                local_app_data = std::filesystem::path(buf);
            }
        }
    }
    if (local_app_data.empty()) return {};
    return local_app_data / L"Pearl Abyss" / L"CD" / L"save" / L"user_engine_option_save.xml";
#else
    return {};
#endif
}

XmlParseResult parse_game_option_xml(std::string_view xml) {
    if (xml.size() >= 3 && xml.compare(0, 3, "\xEF\xBB\xBF") == 0) xml.remove_prefix(3);
    if (!has_closing_engine_option_save(xml)) return {XmlParseStatus::Incomplete, {}, false};

    std::size_t i = 0;
    const std::size_t n = xml.size();
    while (i < n) {
        const std::size_t lt = xml.find('<', i);
        if (lt == std::string_view::npos) break;
        i = lt + 1;
        if (i >= n) break;

        // Skip comments <!-- ... -->
        if (i + 2 < n && xml[i] == '!' && xml[i + 1] == '-' && xml[i + 2] == '-') {
            const std::size_t end = xml.find("-->", i + 3);
            if (end == std::string_view::npos) break;
            i = end + 3;
            continue;
        }
        // Skip processing instructions <? ... ?>
        if (xml[i] == '?') {
            const std::size_t end = xml.find("?>", i + 1);
            if (end == std::string_view::npos) break;
            i = end + 2;
            continue;
        }
        // Skip closing tags </...> and declarations <!...>
        if (xml[i] == '/' || xml[i] == '!') {
            const std::size_t end = xml.find('>', i + 1);
            if (end == std::string_view::npos) break;
            i = end + 1;
            continue;
        }

        // Start or self-closing tag: skip tag name.
        while (i < n && !is_space(xml[i]) && xml[i] != '>' && xml[i] != '/') ++i;

        std::string_view attr_name_val;
        std::string_view attr_value_val;
        bool has_name = false;
        bool has_value = false;

        while (i < n) {
            while (i < n && is_space(xml[i])) ++i;
            if (i >= n) break;
            if (xml[i] == '>') { ++i; break; }
            if (xml[i] == '/') {
                ++i;
                if (i < n && xml[i] == '>') ++i;
                break;
            }
            const std::size_t key_start = i;
            while (i < n && !is_space(xml[i]) && xml[i] != '=' && xml[i] != '>' && xml[i] != '/') ++i;
            const std::string_view key = xml.substr(key_start, i - key_start);
            while (i < n && is_space(xml[i])) ++i;
            if (i >= n || xml[i] != '=') {
                if (key.empty() && i < n) ++i;
                continue;
            }
            ++i; // consume '='
            while (i < n && is_space(xml[i])) ++i;
            if (i >= n) break;
            std::string_view val;
            if (xml[i] == '"' || xml[i] == '\'') {
                const char q = xml[i++];
                const std::size_t val_start = i;
                const std::size_t q_end = xml.find(q, i);
                if (q_end == std::string_view::npos) { i = n; break; }
                val = xml.substr(val_start, q_end - val_start);
                i = q_end + 1;
            } else {
                const std::size_t val_start = i;
                while (i < n && !is_space(xml[i]) && xml[i] != '>' && xml[i] != '/') ++i;
                val = xml.substr(val_start, i - val_start);
            }
            if (key == "Name") {
                attr_name_val = val;
                has_name = true;
            } else if (key == "_value") {
                attr_value_val = val;
                has_value = true;
            }
        }

        if (has_name && attr_name_val == "_textLanguage" && has_value) {
            if (const auto* entry = find_language(attr_value_val)) {
                return {XmlParseStatus::Complete, entry->code, true};
            }
            return {XmlParseStatus::Complete, {}, false};
        }
    }

    // Complete XML without _textLanguage means the template default (ENG).
    return {XmlParseStatus::Complete, "ENG", true};
}

bool save_bsx_ini_language(const std::filesystem::path& ini_path, std::string_view value, std::string& err) {
    err.clear();
    if (ini_path.empty()) {
        err = "bsx.ini path is not configured";
        return false;
    }
    const std::string normalized = normalize_language_setting(value);
    if (normalized.empty()) {
        err = "invalid language value";
        return false;
    }

    std::string raw;
    bool existed = false;
    bool was_utf16le = false;
    bool had_utf8_bom = false;

    std::error_code ec;
    if (std::filesystem::exists(ini_path, ec)) {
        if (ec) {
            err = "cannot inspect bsx.ini: " + ec.message();
            return false;
        }
        const auto sz = std::filesystem::file_size(ini_path, ec);
        if (ec || sz > 65536) {
            err = "bsx.ini is unreadable or exceeds 65536 bytes";
            return false;
        }
        std::ifstream in(ini_path, std::ios::binary);
        if (!in) {
            err = "cannot open bsx.ini for reading";
            return false;
        }
        raw.resize(static_cast<std::size_t>(sz));
        if (sz > 0 && !in.read(raw.data(), static_cast<std::streamsize>(raw.size()))) {
            err = "cannot read complete bsx.ini";
            return false;
        }
        existed = true;
    } else if (ec) {
        err = "cannot inspect bsx.ini: " + ec.message();
        return false;
    }

    if (existed && raw.size() >= 2 && raw.compare(0, 2, "\xFF\xFE") == 0) {
        was_utf16le = true;
        if (!settings::core_utf16(raw)) {
            err = "bsx.ini contains invalid UTF-16LE";
            return false;
        }
    } else if (existed && raw.size() >= 3 && raw.compare(0, 3, "\xEF\xBB\xBF") == 0) {
        had_utf8_bom = true;
        raw.erase(0, 3);
    }

#if defined(_WIN32)
    const std::string default_nl = "\r\n";
#else
    const std::string default_nl = "\n";
#endif
    const std::string nl = !existed ? default_nl : (raw.find("\r\n") != std::string::npos ? "\r\n" : "\n");

    std::vector<std::string> lines;
    std::size_t pos = 0;
    while (pos < raw.size()) {
        const std::size_t e = raw.find('\n', pos);
        std::string_view sv = (e == std::string::npos) ? std::string_view(raw).substr(pos)
                                                       : std::string_view(raw).substr(pos, e - pos);
        if (!sv.empty() && sv.back() == '\r') sv.remove_suffix(1);
        lines.emplace_back(sv);
        if (e == std::string::npos) break;
        pos = e + 1;
    }

    std::string cur_section;
    int first_match_idx = -1;
    int first_bsx_insert_idx = -1;
    bool seen_bsx = false;
    bool in_first_bsx = false;

    for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
        const std::string_view sv = trim_sv(lines[static_cast<std::size_t>(i)]);
        if (sv.empty() || sv.front() == ';' || sv.front() == '#') {
            continue;
        }
        if (sv.front() == '[' && sv.back() == ']' && sv.size() >= 3) {
            cur_section = std::string(trim_sv(sv.substr(1, sv.size() - 2)));
            if (iequals_ascii(cur_section, "BSX")) {
                if (!seen_bsx) {
                    seen_bsx = true;
                    in_first_bsx = true;
                    first_bsx_insert_idx = i + 1;
                } else {
                    in_first_bsx = false;
                }
            } else {
                in_first_bsx = false;
            }
            continue;
        }
        const std::size_t eq = sv.find('=');
        if (eq != std::string_view::npos && iequals_ascii(cur_section, "BSX")) {
            if (in_first_bsx) first_bsx_insert_idx = i + 1;
            const std::string_view key = trim_sv(sv.substr(0, eq));
            if (iequals_ascii(key, "Language") && first_match_idx < 0) {
                first_match_idx = i;
            }
        }
    }

    if (first_match_idx >= 0) {
        // Preserve any trailing inline ; or # comment on the matched line.
        const std::string& old_line = lines[static_cast<std::size_t>(first_match_idx)];
        const std::size_t eq = old_line.find('=');
        std::string suffix;
        if (eq != std::string::npos) {
            const std::size_t cmt = old_line.find_first_of(";#", eq + 1);
            if (cmt != std::string::npos) {
                // Keep preceding horizontal whitespace before the inline comment.
                std::size_t ws = cmt;
                while (ws > eq + 1 && (old_line[ws - 1] == ' ' || old_line[ws - 1] == '\t')) --ws;
                suffix = old_line.substr(ws);
            }
        }
        lines[static_cast<std::size_t>(first_match_idx)] = "Language=" + normalized + suffix;
    } else if (seen_bsx && first_bsx_insert_idx >= 0 && first_bsx_insert_idx <= static_cast<int>(lines.size())) {
        lines.insert(lines.begin() + first_bsx_insert_idx, "Language=" + normalized);
    } else {
        if (!lines.empty() && !lines.back().empty()) lines.emplace_back();
        lines.emplace_back("[BSX]");
        lines.emplace_back("Language=" + normalized);
    }

    std::string body;
    body.reserve(raw.size() + 32);
    for (const auto& l : lines) {
        body += l;
        body += nl;
    }

    std::string final_bytes;
    if (was_utf16le) {
        final_bytes = encode_utf16le_with_bom(body);
    } else {
        if (had_utf8_bom) final_bytes = "\xEF\xBB\xBF";
        final_bytes += body;
    }

    if (ini_path.has_parent_path()) {
        std::filesystem::create_directories(ini_path.parent_path(), ec);
        if (ec) {
            err = "cannot create bsx.ini directory: " + ec.message();
            return false;
        }
    }

    const auto seq = g_tmp_serial.fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(_WIN32)
    const unsigned long pid = static_cast<unsigned long>(::GetCurrentProcessId());
#else
    const unsigned long pid = static_cast<unsigned long>(::getpid());
#endif
    auto tmp = ini_path;
    tmp += ".tmp." + std::to_string(pid) + "." + std::to_string(seq);

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            err = "cannot create temporary bsx.ini";
            return false;
        }
        if (!final_bytes.empty()) {
            out.write(final_bytes.data(), static_cast<std::streamsize>(final_bytes.size()));
        }
        out.flush();
        if (!out) {
            err = "cannot write temporary bsx.ini";
            out.close();
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }

#if defined(_WIN32)
    if (!::MoveFileExW(tmp.c_str(), ini_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD last_err = ::GetLastError();
        std::filesystem::remove(tmp, ec);
        err = "MoveFileExW failed with error " + std::to_string(last_err);
        return false;
    }
    return true;
#else
    std::filesystem::rename(tmp, ini_path, ec);
    if (ec) {
        const std::string msg = ec.message();
        std::filesystem::remove(tmp, ec);
        err = "rename failed: " + msg;
        return false;
    }
    return true;
#endif
}

}  // namespace locale

namespace {

template <std::size_t N>
void copy_cstr(char (&dst)[N], std::string_view src) noexcept {
    const std::size_t n = (std::min)(N - 1, src.size());
    if (n > 0) std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

void write_err(char* err_out, std::size_t err_cap, std::string_view msg) noexcept {
    if (!err_out || err_cap == 0) return;
    const std::size_t n = (std::min)(err_cap - 1, msg.size());
    if (n > 0) std::memcpy(err_out, msg.data(), n);
    err_out[n] = '\0';
}

enum class FileReadOutcome { Unchanged, Missing, TransientError, Loaded };

FileReadOutcome read_option_file_if_changed(const std::filesystem::path& path, bool force,
                                            bool has_stamp, std::uint64_t cached_mtime, std::uint64_t cached_size,
                                            std::uint64_t& out_mtime, std::uint64_t& out_size,
                                            std::string& out_bytes) {
    out_bytes.clear();
    if (path.empty()) return FileReadOutcome::Missing;
#if defined(_WIN32)
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        const DWORD e = ::GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return FileReadOutcome::Missing;
        return FileReadOutcome::TransientError;
    }
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) return FileReadOutcome::Missing;
    const std::uint64_t mtime =
        (static_cast<std::uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
        static_cast<std::uint64_t>(data.ftLastWriteTime.dwLowDateTime);
    const std::uint64_t size =
        (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) |
        static_cast<std::uint64_t>(data.nFileSizeLow);
    if (!force && has_stamp && mtime == cached_mtime && size == cached_size) return FileReadOutcome::Unchanged;
    if (size == 0 || size > (1u << 20)) return FileReadOutcome::TransientError;

    const HANDLE h = ::CreateFileW(path.c_str(), GENERIC_READ,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD e = ::GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return FileReadOutcome::Missing;
        return FileReadOutcome::TransientError;
    }
    LARGE_INTEGER fsz{};
    bool ok = ::GetFileSizeEx(h, &fsz) && fsz.QuadPart > 0 && fsz.QuadPart <= (1LL << 20);
    if (ok) {
        out_bytes.resize(static_cast<std::size_t>(fsz.QuadPart));
        DWORD total = 0;
        while (total < out_bytes.size()) {
            DWORD got = 0;
            if (!::ReadFile(h, out_bytes.data() + total,
                            static_cast<DWORD>(out_bytes.size() - total), &got, nullptr)) {
                ok = false;
                break;
            }
            if (got == 0) break;
            total += got;
        }
        out_bytes.resize(total);
    }
    ::CloseHandle(h);
    if (!ok || out_bytes.empty()) return FileReadOutcome::TransientError;
    out_mtime = mtime;
    out_size = size;
    return FileReadOutcome::Loaded;
#else
    std::error_code ec;
    const auto status = std::filesystem::status(path, ec);
    if (ec) {
        if (ec == std::errc::no_such_file_or_directory) return FileReadOutcome::Missing;
        return FileReadOutcome::TransientError;
    }
    if (!std::filesystem::is_regular_file(status)) return FileReadOutcome::Missing;
    const auto ftime = std::filesystem::last_write_time(path, ec);
    if (ec) return FileReadOutcome::TransientError;
    const auto fsize = std::filesystem::file_size(path, ec);
    if (ec) return FileReadOutcome::TransientError;
    const auto mtime = static_cast<std::uint64_t>(ftime.time_since_epoch().count());
    const auto size = static_cast<std::uint64_t>(fsize);
    if (!force && has_stamp && mtime == cached_mtime && size == cached_size) return FileReadOutcome::Unchanged;
    if (size == 0 || size > (1u << 20)) return FileReadOutcome::TransientError;

    std::ifstream in(path, std::ios::binary);
    if (!in) return FileReadOutcome::TransientError;
    out_bytes.resize(static_cast<std::size_t>(size));
    in.read(out_bytes.data(), static_cast<std::streamsize>(out_bytes.size()));
    const auto got = in.gcount();
    if (got <= 0) return FileReadOutcome::TransientError;
    out_bytes.resize(static_cast<std::size_t>(got));
    out_mtime = mtime;
    out_size = size;
    return FileReadOutcome::Loaded;
#endif
}

}  // namespace

LocaleManager::LocaleManager(Options options) : options_(std::move(options)) {
    option_file_ = options_.option_file;
    if (option_file_.empty() && options_.use_default_option_file) {
        option_file_ = locale::default_game_option_file();
    }
    const std::string normalized = locale::normalize_language_setting(options_.initial_setting);
    override_code_ = normalized.empty() ? "auto" : normalized;

    service_.struct_size = sizeof(bsx_locale_service_v1);
    service_.api_version = BSX_LOCALE_VERSION;
    service_.context = this;
    service_.revision = &LocaleManager::api_revision;
    service_.snapshot = &LocaleManager::api_snapshot;
    service_.refresh = &LocaleManager::api_refresh;
    service_.language_count = &LocaleManager::api_language_count;
    service_.language_at = &LocaleManager::api_language_at;

    control_service_.struct_size = sizeof(bsx_locale_control_service_v1);
    control_service_.api_version = BSX_LOCALE_CONTROL_VERSION;
    control_service_.context = this;
    control_service_.set_override = &LocaleManager::api_set_override;

    const std::uint64_t now = now_ms();
    last_poll_ms_.store(now, std::memory_order_relaxed);
    refresh_xml_locked(true);
    recompute_locked();
    revision_.store(1u, std::memory_order_release);
}

std::uint64_t LocaleManager::now_ms() const noexcept {
    if (options_.clock_ms) {
        try { return options_.clock_ms(); } catch (...) {}
    }
#if defined(_WIN32)
    return static_cast<std::uint64_t>(::GetTickCount64());
#else
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
#endif
}

void LocaleManager::emit_log(bsx_log_level level, const std::string& msg) const {
    if (!options_.log) return;
    try { options_.log(level, msg); } catch (...) {}
}

bool LocaleManager::refresh_xml_locked(bool force) {
    std::uint64_t mtime = 0;
    std::uint64_t size = 0;
    std::string bytes;
    const FileReadOutcome outcome = read_option_file_if_changed(
        option_file_, force, has_file_stamp_, file_mtime_, file_size_, mtime, size, bytes);
    if (outcome == FileReadOutcome::Unchanged || outcome == FileReadOutcome::TransientError) {
        return false;
    }
    if (outcome == FileReadOutcome::Missing) {
        const bool changed = has_file_stamp_ || game_from_xml_ || game_code_ != "ENG";
        has_file_stamp_ = false;
        file_mtime_ = 0;
        file_size_ = 0;
        game_code_ = "ENG";
        game_from_xml_ = false;
        return changed;
    }
    const auto parsed = locale::parse_game_option_xml(bytes);
    if (parsed.status == locale::XmlParseStatus::Incomplete) {
        // Keep previous cached stamp and language so the next poll retries cleanly.
        return false;
    }
    has_file_stamp_ = true;
    file_mtime_ = mtime;
    file_size_ = size;
    const std::string next_game = parsed.known && !parsed.code.empty() ? parsed.code : std::string("ENG");
    const bool next_from_xml = parsed.known;
    const bool changed = (next_game != game_code_) || (next_from_xml != game_from_xml_);
    game_code_ = next_game;
    game_from_xml_ = next_from_xml;
    return changed;
}

bool LocaleManager::recompute_locked() {
    std::string next_code = "ENG";
    std::uint32_t next_source = BSX_LOCALE_SOURCE_DEFAULT;
    if (override_code_ != "auto") {
        next_code = override_code_;
        next_source = BSX_LOCALE_SOURCE_OVERRIDE;
    } else if (game_from_xml_) {
        next_code = game_code_;
        next_source = BSX_LOCALE_SOURCE_GAME;
    } else {
        next_code = "ENG";
        next_source = BSX_LOCALE_SOURCE_DEFAULT;
    }

    std::uint32_t next_index = 0;
    std::uint32_t next_flags = 0;
    for (std::uint32_t i = 0; i < locale::kLanguageCount; ++i) {
        const auto& e = locale::language_by_index(i);
        if (next_code == e.code) {
            next_index = i;
            next_flags = e.flags;
            break;
        }
    }

    const bool changed = (next_code != active_code_) || (next_source != active_source_) ||
                         (next_flags != active_flags_) || (next_index != active_index_);
    active_code_ = std::move(next_code);
    active_source_ = next_source;
    active_flags_ = next_flags;
    active_index_ = next_index;
    return changed;
}

void LocaleManager::poll_if_due() {
    const std::uint64_t now = now_ms();
    const std::uint64_t last = last_poll_ms_.load(std::memory_order_relaxed);
    if (options_.poll_interval_ms > 0 && now >= last && (now - last) < options_.poll_interval_ms) return;
    refresh_internal(false, now);
}

void LocaleManager::refresh_internal(bool force, std::uint64_t now) {
    std::string log_line;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::uint64_t last = last_poll_ms_.load(std::memory_order_relaxed);
        if (!force && options_.poll_interval_ms > 0 && now >= last && (now - last) < options_.poll_interval_ms) {
            return;
        }
        last_poll_ms_.store(now, std::memory_order_relaxed);
        const std::string prev_active = active_code_;
        const bool xml_changed = refresh_xml_locked(force);
        const bool active_changed = recompute_locked();
        if (xml_changed || active_changed) {
            revision_.fetch_add(1u, std::memory_order_release);
            if (active_code_ != prev_active) {
                log_line = "Locale: game language changed to " + active_code_;
            }
        }
    }
    if (!log_line.empty()) emit_log(BSX_LOG_INFO, log_line);
}

std::uint64_t LocaleManager::revision() {
    poll_if_due();
    return revision_.load(std::memory_order_acquire);
}

bsx_result LocaleManager::snapshot(bsx_locale_snapshot_v1* out) {
    if (!out || out->struct_size < sizeof(bsx_locale_snapshot_v1)) return BSX_E_ARGS;
    poll_if_due();
    std::lock_guard<std::mutex> lock(mutex_);
    const auto& entry = locale::language_by_index(active_index_);
    out->api_version = BSX_LOCALE_VERSION;
    out->revision = revision_.load(std::memory_order_acquire);
    out->source = active_source_;
    out->flags = active_flags_;
    copy_cstr(out->code, active_code_);
    copy_cstr(out->native_name, entry.native_name);
    copy_cstr(out->game_code, game_code_);
    copy_cstr(out->override_code, override_code_);
    return BSX_OK;
}

bsx_result LocaleManager::refresh() {
    refresh_internal(true, now_ms());
    return BSX_OK;
}

bsx_result LocaleManager::language_at(std::uint32_t index, bsx_locale_info_v1* out) const noexcept {
    if (!out || out->struct_size < sizeof(bsx_locale_info_v1)) return BSX_E_ARGS;
    if (index >= locale::kLanguageCount) return BSX_E_NOT_FOUND;
    const auto& entry = locale::language_by_index(index);
    out->flags = entry.flags;
    copy_cstr(out->code, entry.code);
    copy_cstr(out->native_name, entry.native_name);
    return BSX_OK;
}

bsx_result LocaleManager::set_override(bsx_plugin* self, const char* code_or_auto, std::uint8_t persist,
                                       char* err_out, std::size_t err_cap) {
    write_err(err_out, err_cap, {});
    if (!self) {
        write_err(err_out, err_cap, "caller plugin handle is required");
        return BSX_E_ARGS;
    }
    if (options_.allow_control && !options_.allow_control(self)) {
        write_err(err_out, err_cap, "caller plugin is not active");
        return BSX_E_ARGS;
    }
    if (!code_or_auto) {
        write_err(err_out, err_cap, "language code is required");
        return BSX_E_ARGS;
    }
    const std::string normalized = locale::normalize_language_setting(code_or_auto);
    if (normalized.empty()) {
        write_err(err_out, err_cap, "unknown language code; expected auto or one of the 15 game codes");
        return BSX_E_ARGS;
    }

    std::string log_line;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (persist) {
            std::string io_err;
            if (!locale::save_bsx_ini_language(options_.ini_path, normalized, io_err)) {
                write_err(err_out, err_cap, io_err);
                return BSX_E_UNAVAILABLE;
            }
        }
        const bool override_changed = (override_code_ != normalized);
        override_code_ = normalized;
        bool xml_changed = false;
        if (override_code_ == "auto") {
            const std::uint64_t now = now_ms();
            last_poll_ms_.store(now, std::memory_order_relaxed);
            xml_changed = refresh_xml_locked(true);
        }
        const bool active_changed = recompute_locked();
        if (override_changed || xml_changed || active_changed) {
            revision_.fetch_add(1u, std::memory_order_release);
            log_line = "Locale: setting=" + override_code_ + ", active=" + active_code_;
        }
    }
    if (!log_line.empty()) emit_log(BSX_LOG_INFO, log_line);
    return BSX_OK;
}

std::string LocaleManager::summary() {
    std::lock_guard<std::mutex> lock(mutex_);
    const char* src = active_source_ == BSX_LOCALE_SOURCE_OVERRIDE ? "override"
                    : active_source_ == BSX_LOCALE_SOURCE_GAME ? "game"
                    : "default";
    return "Locale: " + active_code_ + " (source=" + src + ", setting=" + override_code_ +
           ", game=" + game_code_ + ")";
}

std::uint64_t LocaleManager::api_revision(void* context) {
    return context ? static_cast<LocaleManager*>(context)->revision() : 0u;
}

bsx_result LocaleManager::api_snapshot(void* context, bsx_locale_snapshot_v1* out) {
    return context ? static_cast<LocaleManager*>(context)->snapshot(out) : BSX_E_ARGS;
}

bsx_result LocaleManager::api_refresh(void* context) {
    return context ? static_cast<LocaleManager*>(context)->refresh() : BSX_E_ARGS;
}

std::uint32_t LocaleManager::api_language_count(void* context) {
    return context ? static_cast<LocaleManager*>(context)->language_count() : 0u;
}

bsx_result LocaleManager::api_language_at(void* context, std::uint32_t index, bsx_locale_info_v1* out) {
    return context ? static_cast<LocaleManager*>(context)->language_at(index, out) : BSX_E_ARGS;
}

bsx_result LocaleManager::api_set_override(void* context, bsx_plugin* self,
                                           const char* code_or_auto, std::uint8_t persist,
                                           char* err_out, std::size_t err_cap) {
    if (!context) {
        write_err(err_out, err_cap, "locale control context is null");
        return BSX_E_ARGS;
    }
    return static_cast<LocaleManager*>(context)->set_override(self, code_or_auto, persist, err_out, err_cap);
}

}  // namespace bsx
