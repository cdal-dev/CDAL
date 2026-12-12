// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "settings.hpp"
#include <atomic>
#include <string_view>
#include <utility>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

// The loader's language control and Lua's capability approvals both edit
// bsx.ini. Keep its encoding and first-key rules separate from plugin INIs.
namespace bsx::core_ini {
inline std::string encode_utf16le_with_bom(std::string_view utf8) {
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

// Edit only the value so casing, comments and other lines survive the update.
inline void set(std::string& raw, const std::string& key, const std::string& value, const std::string& nl) {
    const auto target = settings::lower(key);
    bool in_bsx = false;
    std::size_t insert = std::string::npos;
    for (std::size_t pos = 0; pos < raw.size();) {
        const auto start = pos;
        const auto end = raw.find('\n', pos);
        pos = end == raw.npos ? raw.size() : end + 1;
        const auto line = settings::trim(raw.substr(start, end - start));
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[') {
            in_bsx = line.size() >= 3 && line.size() <= 258 && line.back() == ']' &&
                     settings::lower(settings::trim(line.substr(1, line.size() - 2))) == "bsx";
            if (in_bsx && insert == raw.npos) insert = pos;
            continue;
        }
        if (!in_bsx || line.find('\0') != line.npos) continue;
        const auto eq = line.find('=');
        if (eq == line.npos || settings::lower(settings::trim(line.substr(0, eq))) != target) continue;
        auto begin = raw.find('=', start) + 1;
        auto last = raw.find_first_of(";#\r\n", begin);
        if (last == raw.npos) last = raw.size();
        while (last > begin && (raw[last - 1] == ' ' || raw[last - 1] == '\t')) --last;
        while (begin < last && (raw[begin] == ' ' || raw[begin] == '\t')) ++begin;
        raw.replace(begin, last - begin, value);
        return;
    }
    if (insert == raw.npos || insert == raw.size()) {
        if (!raw.empty() && raw.back() != '\n') raw += nl;
        if (insert == raw.npos) raw += "[BSX]" + nl;
        insert = raw.size();
    }
    raw.insert(insert, key + "=" + value + nl);
}

inline bool save(const std::filesystem::path& ini_path,
                 const std::vector<std::pair<std::string, std::string>>& updates, std::string& err) {
    err.clear();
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

    for (const auto& [key, value] : updates) set(raw, key, value, nl);

    std::string final_bytes = was_utf16le ? encode_utf16le_with_bom(raw) : std::move(raw);
    if (had_utf8_bom) final_bytes.insert(0, "\xEF\xBB\xBF");
    if (final_bytes.size() > 65536) {
        err = "updated bsx.ini exceeds 65536 bytes";
        return false;
    }

    if (ini_path.has_parent_path()) {
        std::filesystem::create_directories(ini_path.parent_path(), ec);
        if (ec) {
            err = "cannot create bsx.ini directory: " + ec.message();
            return false;
        }
    }

    static std::atomic<std::uint64_t> serial{0};
    const auto seq = serial.fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(_WIN32)
    const unsigned long pid = static_cast<unsigned long>(::GetCurrentProcessId());
#else
    const unsigned long pid = static_cast<unsigned long>(::getpid());
#endif
    auto tmp = ini_path;
    tmp += ".tmp." + std::to_string(pid) + "." + std::to_string(seq);
#if defined(_WIN32)
    tmp += "." + std::to_string(::GetCurrentThreadId());
#endif

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            err = "cannot create temporary bsx.ini";
            return false;
        }
        if (!final_bytes.empty()) {
            out.write(final_bytes.data(), static_cast<std::streamsize>(final_bytes.size()));
        }
        out.close();
        if (!out) {
            err = "cannot write temporary bsx.ini";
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
}  // namespace bsx::core_ini
