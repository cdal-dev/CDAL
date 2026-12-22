// "Name >=1.2 <2": the version rules in bsx_plugin_info and script.json. The loader and the Lua host
// share this; python/cdal_tools/version_rules.py and studio/core/src/version_rules.rs read the same
// syntax, and bsx/tests/version_rules.tsv holds the cases all three must agree on.
//
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bsx {

using VersionNumber = std::array<std::uint32_t, 4>;  // missing parts are 0: "1.2" is 1.2.0.0

struct VersionRule {
    std::string name;
    std::string min, below;  // ">=min", "<below"; "" when not given
    bool ranged() const { return !min.empty() || !below.empty(); }
};

enum class VersionMatch { Yes, No, Unknown };  // Unknown: the installed version isn't a number

inline std::string_view trim_blanks(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

// The leading numbers of "1.2.0", "v1.2" or "1.2-beta"; only the numbers count. rest: what follows them.
inline std::optional<VersionNumber> parse_version(std::string_view text, std::string_view* rest = nullptr) {
    text = trim_blanks(text);
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
    VersionNumber out{};
    std::size_t part = 0, at = 0;
    for (;;) {
        std::uint64_t n = 0;
        const std::size_t start = at;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
            n = n * 10 + static_cast<unsigned>(text[at++] - '0');
            if (n > 0xFFFFFFFFu) return std::nullopt;
        }
        if (at == start) {
            if (!part) return std::nullopt;
            --at;  // the dot before it belongs to the rest
            break;
        }
        out[part++] = static_cast<std::uint32_t>(n);
        if (part == out.size() || at == text.size() || text[at] != '.') break;
        ++at;
    }
    if (rest) *rest = text.substr(at);
    return out;
}

// Reads a rule; on failure returns nullopt. A name can't hold '<' or '>'.
inline std::optional<VersionRule> parse_version_rule(std::string_view text) {
    VersionRule rule;
    auto at = text.find_first_of("<>");
    rule.name = trim_blanks(text.substr(0, at));
    if (rule.name.empty()) return std::nullopt;
    while (at != text.npos) {
        const bool min = text[at] == '>';
        if (min && text.substr(at, 2) != ">=") return std::nullopt;
        text.remove_prefix(at + (min ? 2 : 1));
        at = text.find_first_of("<>");
        const auto version = trim_blanks(text.substr(0, at));
        std::string_view rest;
        auto& slot = min ? rule.min : rule.below;
        if (!slot.empty() || !parse_version(version, &rest) || !rest.empty()) return std::nullopt;
        slot = version;
    }
    if (!rule.min.empty() && !rule.below.empty() && *parse_version(rule.min) >= *parse_version(rule.below))
        return std::nullopt;
    return rule;
}

inline constexpr const char* kVersionRuleSyntax = "expected Name, Name >=1.2, Name <2 or Name >=1.2 <2";

inline VersionMatch match_version(const VersionRule& rule, std::string_view installed) {
    if (!rule.ranged()) return VersionMatch::Yes;
    const auto v = parse_version(installed);
    if (!v) return VersionMatch::Unknown;
    if (!rule.min.empty() && *v < *parse_version(rule.min)) return VersionMatch::No;
    if (!rule.below.empty() && *v >= *parse_version(rule.below)) return VersionMatch::No;
    return VersionMatch::Yes;
}

// "Core 1.2 or newer", "Core older than 2", "Core 1.2 or newer, but older than 2".
inline std::string describe(const VersionRule& rule) {
    std::string out = rule.name;
    if (!rule.min.empty()) out += " " + rule.min + " or newer";
    if (!rule.below.empty()) out += std::string(rule.min.empty() ? "" : ", but") + " older than " + rule.below;
    return out;
}
inline std::string installed_version(std::string_view installed) {
    return installed.empty() ? "its version is not stated" : "version " + std::string(installed) + " is installed";
}

}  // namespace bsx
