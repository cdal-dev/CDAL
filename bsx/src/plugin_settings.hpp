// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/settings.h>
#include "json.hpp"
#include "settings.hpp"
#include "../lua/hotkey.hpp"

#include <charconv>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The settings a C++ plugin describes with BSX_PLUGIN_SETTINGS: reading the description and
// checking a value against it. CDAL Companion has the same rules in
// studio/core/src/plugin_settings.rs; both run bsx/tests/plugin_settings.json.
namespace bsx::plugin_settings {

inline constexpr std::size_t kMaxBytes = 65536, kMaxItems = 120, kMaxLabel = 127, kMaxName = 63,
                             kMaxValue = 191, kMaxChoices = 254;

struct Item {
    bsx_setting_type type = BSX_SETTING_TEXT;
    std::string label, section, key, fallback; // fallback: the default as INI text
    double min = 0, max = 10, step = 0;
    std::vector<std::string> choices;
    bool open = false;
    bool stored() const noexcept { return type >= BSX_SETTING_CHECKBOX; }
};
struct Page {
    std::string title;
    std::vector<Item> items;
    const Item* find(std::string_view section, std::string_view key) const noexcept {
        for (const auto& item : items)
            if (item.stored() && item.section == section && item.key == key) return &item;
        return nullptr;
    }
};

inline bool plain(std::string_view s) noexcept {
    for (const unsigned char c : s) if (c < 32 || c == 127) return false;
    return true;
}
inline bool utf8(std::string_view s) noexcept {
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const std::size_t n = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
        if (!n || i + n > s.size()) return false;
        for (std::size_t k = 1; k < n; ++k)
            if ((static_cast<unsigned char>(s[i + k]) & 0xc0) != 0x80) return false;
        i += n;
    }
    return true;
}
// At most six decimals and no trailing zeros, so 5 stays "5" and config_int can read it.
inline std::string number_text(double n) {
    char text[64];
    std::snprintf(text, sizeof text, "%.6f", n);
    std::string s(text);
    s.erase(s.find_last_not_of('0') + 1);
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s == "-0" ? "0" : s;
}
inline bool number(std::string_view s, double& out) noexcept {
    if (s.empty() || s.size() > 32 || s.find_first_not_of("0123456789.-") != s.npos) return false;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out, std::chars_format::fixed);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size() && std::isfinite(out);
}

inline std::string expected(const Item& item) {
    switch (item.type) {
    case BSX_SETTING_CHECKBOX: return "1 or 0";
    case BSX_SETTING_SLIDER:
        return "a number " + number_text(item.min) + ".." + number_text(item.max);
    case BSX_SETTING_COMBO: return "a number 1.." + std::to_string(item.choices.size());
    case BSX_SETTING_HOTKEY: return "a key such as F8 or Ctrl+Shift+T, or nothing for none";
    case BSX_SETTING_COLOR: return "a color such as #FF8800FF";
    default: return "text of at most " + std::to_string(kMaxValue) + " bytes on one line";
    }
}

// The value as it goes into the INI file, or nothing when it does not fit the item. A slider value
// between two steps moves to the nearest one.
inline std::optional<std::string> check(const Item& item, std::string_view raw) {
    const auto text = settings::trim(std::string(raw));
    if (text.size() > kMaxValue || !plain(text) || !utf8(text)) return std::nullopt;
    switch (item.type) {
    case BSX_SETTING_CHECKBOX: {
        const auto v = settings::lower(text);
        if (v == "1" || v == "true" || v == "on" || v == "yes") return "1";
        if (v == "0" || v == "false" || v == "off" || v == "no") return "0";
        return std::nullopt;
    }
    case BSX_SETTING_SLIDER: {
        double n = 0;
        if (!number(text, n) || n < item.min || n > item.max) return std::nullopt;
        if (item.step > 0 && n != item.max)
            n = (std::min)(item.min + std::round((n - item.min) / item.step) * item.step, item.max);
        return number_text(n);
    }
    case BSX_SETTING_COMBO: {
        std::int32_t n = 0;
        if (!settings::integer(text, n) || n < 1 || static_cast<std::size_t>(n) > item.choices.size()) return std::nullopt;
        return std::to_string(n);
    }
    case BSX_SETTING_HOTKEY: {
        lua::KeyChord chord;
        if (!text.empty() && !lua::parse_hotkey(text, chord)) return std::nullopt;
        return text;
    }
    case BSX_SETTING_COLOR: {
        if ((text.size() != 7 && text.size() != 9) || text[0] != '#' ||
            text.find_first_not_of("0123456789abcdefABCDEF", 1) != text.npos) return std::nullopt;
        std::string out = text;
        for (auto& c : out) if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
        return out.size() == 7 ? out + "FF" : out;
    }
    case BSX_SETTING_INPUT_TEXT: return text;
    default: return std::nullopt;
    }
}

// Reads a description. On failure err says which item and why. An item type this version does not
// know is left out with a note, so a plugin made for a later BSX still gets a page.
inline bool parse(std::string_view text, Page& page, std::string& err, std::vector<std::string>* notes = nullptr) {
    page = {};
    if (text.size() > kMaxBytes) { err = "longer than " + std::to_string(kMaxBytes) + " bytes"; return false; }
    json::JsonValue root;
    if (!json::parse_json(text, root, err, kMaxBytes, 8, 8192)) return false;
    if (!root.is_object()) { err = "not a JSON object"; return false; }
    const auto text_field = [](const json::JsonValue& from, const char* name, std::string& out, std::size_t limit) {
        const auto* v = from.find(name);
        if (!v) return true;
        if (!v->is_string() || v->str_val.size() > limit || !plain(v->str_val) || !utf8(v->str_val)) return false;
        out = v->str_val; return true;
    };
    const auto section_ok = [](const std::string& s) {
        return !s.empty() && s == settings::trim(s) && s.find_first_of("[]") == s.npos;
    };
    std::string section = "Main";
    if (!text_field(root, "title", page.title, kMaxLabel)) { err = "\"title\" must be text of at most 127 bytes"; return false; }
    if (!text_field(root, "section", section, kMaxName) || !section_ok(section)) {
        err = "\"section\" must be an INI section name of 1 to 63 bytes"; return false;
    }
    const auto* items = root.find("items");
    if (!items || !items->is_array() || items->arr_val.empty() || items->arr_val.size() > kMaxItems) {
        err = "\"items\" must be a list of 1 to " + std::to_string(kMaxItems) + " items"; return false;
    }
    static constexpr const char* names[] = {"", "section", "separator", "text", "checkbox", "slider",
                                            "combo", "hotkey", "input_text", "color"};
    std::size_t index = 0;
    for (const auto& row : items->arr_val) {
        ++index;
        const auto fail = [&](const std::string& why) {
            err = "item " + std::to_string(index) + ": " + why; return false;
        };
        const auto* type = row.is_object() ? row.find("type") : nullptr;
        if (!type || !type->is_string()) return fail("needs a \"type\"");
        Item item; int kind = 0;
        for (int i = 1; i < 10; ++i) if (type->str_val == names[i]) kind = i;
        if (!kind) {
            if (notes) notes->push_back("item " + std::to_string(index) + " left out: this BSX has no type \"" +
                                        type->str_val.substr(0, 32) + "\"");
            continue;
        }
        item.type = static_cast<bsx_setting_type>(kind);
        item.section = section;
        if (!text_field(row, "label", item.label, kMaxLabel)) return fail("\"label\" must be text of at most 127 bytes");
        if (const auto* open = row.find("open")) item.open = open->as_bool();
        if (!item.stored()) {
            if (item.type != BSX_SETTING_SEPARATOR && item.label.empty()) return fail("needs a \"label\"");
            page.items.push_back(std::move(item)); continue;
        }
        if (!text_field(row, "key", item.key, kMaxName) || item.key.empty() || item.key != settings::trim(item.key) ||
            item.key.find('=') != item.key.npos || item.key.find_first_of(";#[") == 0)
            return fail("\"key\" must be an INI key of 1 to 63 bytes");
        if (!text_field(row, "section", item.section, kMaxName) || !section_ok(item.section))
            return fail("\"section\" must be an INI section name of 1 to 63 bytes");
        if (page.find(item.section, item.key)) return fail("[" + item.section + "] " + item.key + " is already described");
        if (item.label.empty()) item.label = item.key;
        const auto numeric = [&](const char* name, double& out) {
            const auto* v = row.find(name);
            if (!v) return true;
            if (!v->is_number() || std::fabs(v->num_val) > 1e9) return false;
            out = v->num_val; return true;
        };
        if (item.type == BSX_SETTING_SLIDER) {
            if (!numeric("min", item.min) || !numeric("max", item.max) || !numeric("step", item.step) ||
                item.min >= item.max || item.step < 0 || item.step > item.max - item.min || (item.step > 0 && item.step < 1e-6))
                return fail("\"min\", \"max\" and \"step\" must be numbers with min below max");
        }
        if (item.type == BSX_SETTING_COMBO) {
            const auto* list = row.find("items");
            std::size_t bytes = 0;
            if (list && list->is_array()) for (const auto& choice : list->arr_val) {
                if (!choice.is_string() || choice.str_val.empty() || !plain(choice.str_val) || !utf8(choice.str_val)) { bytes = 0; break; }
                bytes += choice.str_val.size() + 1;
                item.choices.push_back(choice.str_val);
            }
            if (!bytes || bytes > kMaxChoices)
                return fail("\"items\" must be a list of texts, together at most 254 bytes");
        }
        const auto* fallback = row.find("default");
        std::string value;
        if (!fallback) value = item.type == BSX_SETTING_CHECKBOX ? "0" : item.type == BSX_SETTING_SLIDER ? number_text(item.min) :
                               item.type == BSX_SETTING_COMBO ? "1" : item.type == BSX_SETTING_COLOR ? "#FFFFFFFF" : "";
        else if (fallback->is_bool() && item.type == BSX_SETTING_CHECKBOX) value = fallback->bool_val ? "1" : "0";
        else if (fallback->is_number() && (item.type == BSX_SETTING_SLIDER || item.type == BSX_SETTING_COMBO)) value = number_text(fallback->num_val);
        else if (fallback->is_string() && item.type >= BSX_SETTING_HOTKEY) value = fallback->str_val;
        else return fail("\"default\" must be " + expected(item));
        const auto checked = check(item, value);
        if (!checked) return fail("\"default\" must be " + expected(item));
        item.fallback = *checked;
        page.items.push_back(std::move(item));
    }
    return true;
}
} // namespace bsx::plugin_settings
