// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

// Changes one value in an INI file and keeps every other line as it was. Used for the settings
// of C++ plugins (loader) and of Lua scripts (BSX.Lua). bsx.ini has its own rules: core_ini.hpp.
namespace bsx::ini_edit {

inline std::string trim_ini_ws(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return std::string(s);
}

inline bool valid_ini_token(std::string_view s, bool allow_empty, std::size_t max_len, bool is_key, bool is_section) noexcept {
    if ((!allow_empty && s.empty()) || s.size() > max_len) return false;
    for (unsigned char c : s) {
        if (c < 32 || c == 127) return false;
        if (is_key && c == '=') return false;
        if (is_section && (c == '[' || c == ']')) return false;
    }
    if (is_key && !s.empty() && (s.front() == ';' || s.front() == '#')) return false;
    return true;
}

inline std::string update_ini_entry(std::string_view bytes, std::string_view target_section,
                             std::string_view target_key, std::string_view target_value) {
    const bool bom = bytes.substr(0, 3) == "\xEF\xBB\xBF";
    if (bom) bytes.remove_prefix(3);
    const std::string nl = bytes.find("\r\n") != bytes.npos ? "\r\n" : "\n";
    struct Line { std::string raw; std::string trimmed; };
    std::vector<Line> lines;
    std::size_t pos = 0;
    while (pos < bytes.size()) {
        const auto e = bytes.find('\n', pos);
        std::string_view raw_line = e == bytes.npos ? bytes.substr(pos) : bytes.substr(pos, e - pos);
        if (!raw_line.empty() && raw_line.back() == '\r') raw_line.remove_suffix(1);
        lines.push_back({std::string(raw_line), trim_ini_ws(raw_line)});
        if (e == bytes.npos) break;
        pos = e + 1;
    }
    std::string cur_section;
    int match_idx = -1;
    int section_end_idx = -1;
    bool seen_section = target_section.empty();
    for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
        const auto& t = lines[static_cast<std::size_t>(i)].trimmed;
        if (t.empty() || t.front() == ';' || t.front() == '#') {
            if (cur_section == target_section && !target_section.empty()) section_end_idx = i + 1;
            continue;
        }
        if (t.front() == '[' && t.back() == ']') {
            cur_section = trim_ini_ws(t.substr(1, t.size() - 2));
            if (cur_section == target_section) { seen_section = true; section_end_idx = i + 1; }
            continue;
        }
        const auto eq = t.find('=');
        if (eq != t.npos) {
            const auto k = trim_ini_ws(t.substr(0, eq));
            if (cur_section == target_section) {
                section_end_idx = i + 1;
                if (k == target_key) match_idx = i;
            }
        }
    }
    const std::string entry_line = std::string(target_key) + "=" + std::string(target_value);
    if (match_idx >= 0) {
        lines[static_cast<std::size_t>(match_idx)].raw = entry_line;
    } else if (seen_section) {
        // Without an entry before the first [section] yet, the start of the file is the only
        // place that belongs to no section.
        lines.insert(lines.begin() + (std::max)(section_end_idx, 0), {entry_line, entry_line});
    } else {
        if (!lines.empty() && !lines.back().raw.empty()) lines.push_back({"", ""});
        const std::string sec_line = "[" + std::string(target_section) + "]";
        lines.push_back({sec_line, sec_line});
        lines.push_back({entry_line, entry_line});
    }
    std::string out = bom ? "\xEF\xBB\xBF" : "";
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out += lines[i].raw;
        out += nl;
    }
    return out;
}

} // namespace bsx::ini_edit
