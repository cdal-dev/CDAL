// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace bsx::overlay {

// Zero-dependency Arabic contextual shaper + simplified UAX #9 visual RTL
// reordering for Dear ImGui (which renders glyphs strictly left-to-right).
//
// Properties:
// - O(n) fast-path skip with zero allocation when no Arabic UTF-8 bytes exist.
// - Widget label helper splits ImGui `##` / `###` ID suffixes BEFORE shaping
//   so widget IDs stay invariant and are never reversed.
// - Never apply to editable InputText content buffers; apply only to display
//   strings and widget labels.

namespace bidi_detail {

inline bool has_arabic_utf8(std::string_view text) noexcept {
    const size_t n = text.size();
    for (size_t i = 0; i < n; ++i) {
        const unsigned char b = static_cast<unsigned char>(text[i]);
        // U+0600..U+06FF => 0xD8 0x80 .. 0xDB 0xBF
        if (b >= 0xD8u && b <= 0xDBu && i + 1 < n) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            if ((b1 & 0xC0u) == 0x80u) return true;
        }
        // U+FB50..U+FDFF / U+FE70..U+FEFF => 0xEF 0xAD..0xBB
        if (b == 0xEFu && i + 2 < n) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            if (b1 >= 0xADu && b1 <= 0xBBu) return true;
        }
    }
    return false;
}

inline void decode_utf8(std::string_view text, std::vector<uint32_t>& out) {
    out.clear();
    out.reserve(text.size());
    size_t i = 0;
    const size_t n = text.size();
    while (i < n) {
        const unsigned char b0 = static_cast<unsigned char>(text[i]);
        if (b0 < 0x80u) {
            out.push_back(b0);
            ++i;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1 < n) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            if ((b1 & 0xC0u) == 0x80u) {
                out.push_back((uint32_t(b0 & 0x1Fu) << 6) | uint32_t(b1 & 0x3Fu));
                i += 2;
            } else {
                out.push_back(0xFFFDu);
                ++i;
            }
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2 < n) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
                out.push_back((uint32_t(b0 & 0x0Fu) << 12) | (uint32_t(b1 & 0x3Fu) << 6) | uint32_t(b2 & 0x3Fu));
                i += 3;
            } else {
                out.push_back(0xFFFDu);
                ++i;
            }
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3 < n) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
            const unsigned char b3 = static_cast<unsigned char>(text[i + 3]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
                out.push_back((uint32_t(b0 & 0x07u) << 18) | (uint32_t(b1 & 0x3Fu) << 12) |
                              (uint32_t(b2 & 0x3Fu) << 6) | uint32_t(b3 & 0x3Fu));
                i += 4;
            } else {
                out.push_back(0xFFFDu);
                ++i;
            }
        } else {
            out.push_back(0xFFFDu);
            ++i;
        }
    }
}

inline void append_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

struct ArabicForms {
    uint16_t iso;
    uint16_t fin;
    uint16_t ini;
    uint16_t med;
};

// Presentation Forms-B table for U+0621..U+064A.
// fin != 0 means right-joining; ini != 0 means left-joining (dual when both).
inline constexpr ArabicForms kArabicForms[0x064Au - 0x0621u + 1u] = {
    {0xFE80u, 0x0000u, 0x0000u, 0x0000u}, // 0621 HAMZA
    {0xFE81u, 0xFE82u, 0x0000u, 0x0000u}, // 0622 ALEF WITH MADDA ABOVE
    {0xFE83u, 0xFE84u, 0x0000u, 0x0000u}, // 0623 ALEF WITH HAMZA ABOVE
    {0xFE85u, 0xFE86u, 0x0000u, 0x0000u}, // 0624 WAW WITH HAMZA ABOVE
    {0xFE87u, 0xFE88u, 0x0000u, 0x0000u}, // 0625 ALEF WITH HAMZA BELOW
    {0xFE89u, 0xFE8Au, 0xFE8Bu, 0xFE8Cu}, // 0626 YEH WITH HAMZA ABOVE
    {0xFE8Du, 0xFE8Eu, 0x0000u, 0x0000u}, // 0627 ALEF
    {0xFE8Fu, 0xFE90u, 0xFE91u, 0xFE92u}, // 0628 BEH
    {0xFE93u, 0xFE94u, 0x0000u, 0x0000u}, // 0629 TEH MARBUTA
    {0xFE95u, 0xFE96u, 0xFE97u, 0xFE98u}, // 062A TEH
    {0xFE99u, 0xFE9Au, 0xFE9Bu, 0xFE9Cu}, // 062B THEH
    {0xFE9Du, 0xFE9Eu, 0xFE9Fu, 0xFEA0u}, // 062C JEEM
    {0xFEA1u, 0xFEA2u, 0xFEA3u, 0xFEA4u}, // 062D HAH
    {0xFEA5u, 0xFEA6u, 0xFEA7u, 0xFEA8u}, // 062E KHAH
    {0xFEA9u, 0xFEAAu, 0x0000u, 0x0000u}, // 062F DAL
    {0xFEABu, 0xFEACu, 0x0000u, 0x0000u}, // 0630 THAL
    {0xFEADu, 0xFEAEu, 0x0000u, 0x0000u}, // 0631 REH
    {0xFEAFu, 0xFEB0u, 0x0000u, 0x0000u}, // 0632 ZAIN
    {0xFEB1u, 0xFEB2u, 0xFEB3u, 0xFEB4u}, // 0633 SEEN
    {0xFEB5u, 0xFEB6u, 0xFEB7u, 0xFEB8u}, // 0634 SHEEN
    {0xFEB9u, 0xFEBAu, 0xFEBBu, 0xFEBCu}, // 0635 SAD
    {0xFEBDu, 0xFEBEu, 0xFEBFu, 0xFEC0u}, // 0636 DAD
    {0xFEC1u, 0xFEC2u, 0xFEC3u, 0xFEC4u}, // 0637 TAH
    {0xFEC5u, 0xFEC6u, 0xFEC7u, 0xFEC8u}, // 0638 ZAH
    {0xFEC9u, 0xFECAu, 0xFECBu, 0xFECCu}, // 0639 AIN
    {0xFECDu, 0xFECEu, 0xFECFu, 0xFED0u}, // 063A GHAIN
    {0x0000u, 0x0000u, 0x0000u, 0x0000u}, // 063B
    {0x0000u, 0x0000u, 0x0000u, 0x0000u}, // 063C
    {0x0000u, 0x0000u, 0x0000u, 0x0000u}, // 063D
    {0x0000u, 0x0000u, 0x0000u, 0x0000u}, // 063E
    {0x0000u, 0x0000u, 0x0000u, 0x0000u}, // 063F
    {0x0640u, 0x0640u, 0x0640u, 0x0640u}, // 0640 TATWEEL
    {0xFED1u, 0xFED2u, 0xFED3u, 0xFED4u}, // 0641 FEH
    {0xFED5u, 0xFED6u, 0xFED7u, 0xFED8u}, // 0642 QAF
    {0xFED9u, 0xFEDAu, 0xFEDBu, 0xFEDCu}, // 0643 KAF
    {0xFEDDu, 0xFEDEu, 0xFEDFu, 0xFEE0u}, // 0644 LAM
    {0xFEE1u, 0xFEE2u, 0xFEE3u, 0xFEE4u}, // 0645 MEEM
    {0xFEE5u, 0xFEE6u, 0xFEE7u, 0xFEE8u}, // 0646 NOON
    {0xFEE9u, 0xFEEAu, 0xFEEBu, 0xFEECu}, // 0647 HEH
    {0xFEEDu, 0xFEEEu, 0x0000u, 0x0000u}, // 0648 WAW
    {0xFEEFu, 0xFEF0u, 0x0000u, 0x0000u}, // 0649 ALEF MAKSURA
    {0xFEF1u, 0xFEF2u, 0xFEF3u, 0xFEF4u}, // 064A YEH
};

inline bool is_arabic_tashkeel(uint32_t cp) noexcept {
    return (cp >= 0x0610u && cp <= 0x061Au) ||
           (cp >= 0x064Bu && cp <= 0x065Fu) ||
           cp == 0x0670u ||
           (cp >= 0x06D6u && cp <= 0x06EDu);
}

inline const ArabicForms* arabic_forms(uint32_t cp) noexcept {
    if (cp < 0x0621u || cp > 0x064Au) return nullptr;
    const auto& f = kArabicForms[cp - 0x0621u];
    return f.iso ? &f : nullptr;
}

inline bool joins_left(uint32_t cp) noexcept {
    const auto* f = arabic_forms(cp);
    return f && f->ini != 0;
}

inline bool joins_right(uint32_t cp) noexcept {
    const auto* f = arabic_forms(cp);
    return f && f->fin != 0;
}

inline bool lam_alef_ligature(uint32_t alef, uint16_t& iso_out, uint16_t& fin_out) noexcept {
    switch (alef) {
    case 0x0622u: iso_out = 0xFEF5u; fin_out = 0xFEF6u; return true;
    case 0x0623u: iso_out = 0xFEF7u; fin_out = 0xFEF8u; return true;
    case 0x0625u: iso_out = 0xFEF9u; fin_out = 0xFEFAu; return true;
    case 0x0627u: iso_out = 0xFEFBu; fin_out = 0xFEFCu; return true;
    default: return false;
    }
}

inline void shape_arabic_line(const std::vector<uint32_t>& in, std::vector<uint32_t>& out) {
    std::vector<uint32_t> clean;
    clean.reserve(in.size());
    for (uint32_t cp : in) {
        if (!is_arabic_tashkeel(cp)) clean.push_back(cp);
    }
    out.clear();
    out.reserve(clean.size());
    const size_t n = clean.size();
    bool prev_joined_left = false;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t cp = clean[i];
        // Mandatory Lam-Alef ligatures (U+0644 + U+0622/0623/0625/0627).
        if (cp == 0x0644u && i + 1 < n) {
            uint16_t lig_iso = 0, lig_fin = 0;
            if (lam_alef_ligature(clean[i + 1], lig_iso, lig_fin)) {
                out.push_back(prev_joined_left ? lig_fin : lig_iso);
                prev_joined_left = false;
                ++i;
                continue;
            }
        }
        const auto* f = arabic_forms(cp);
        if (!f) {
            out.push_back(cp);
            prev_joined_left = false;
            continue;
        }
        const bool next_joins_right = (i + 1 < n) && joins_right(clean[i + 1]);
        const bool connect_prev = prev_joined_left && f->fin != 0;
        const bool connect_next = next_joins_right && f->ini != 0;
        if (connect_prev && connect_next && f->med != 0) out.push_back(f->med);
        else if (connect_prev && f->fin != 0) out.push_back(f->fin);
        else if (connect_next && f->ini != 0) out.push_back(f->ini);
        else out.push_back(f->iso);
        prev_joined_left = (f->ini != 0);
    }
}

enum class BidiClass : uint8_t { R, L, EN, N };

inline bool is_rtl_codepoint(uint32_t cp) noexcept {
    // Arabic script, Arabic Supplement/Extended, Presentation Forms-A/B.
    // Exclude Arabic-Indic digits (0660..0669) which are numeric (LTR).
    if (cp >= 0x0660u && cp <= 0x0669u) return false;
    return (cp >= 0x0600u && cp <= 0x06FFu) ||
           (cp >= 0x0750u && cp <= 0x077Fu) ||
           (cp >= 0x08A0u && cp <= 0x08FFu) ||
           (cp >= 0xFB50u && cp <= 0xFDFFu) ||
           (cp >= 0xFE70u && cp <= 0xFEFFu);
}

inline bool is_digit_cp(uint32_t cp) noexcept {
    return (cp >= '0' && cp <= '9') || (cp >= 0x0660u && cp <= 0x0669u);
}

inline bool is_ltr_strong_cp(uint32_t cp) noexcept {
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) return true;
    if (cp >= 0x00C0u && cp <= 0x052Fu) return true; // Latin Ext, Greek, Cyrillic
    if (cp >= 0x3040u && cp <= 0x9FFFu) return true; // Kana, CJK
    if (cp >= 0xAC00u && cp <= 0xD7AFu) return true; // Hangul
    return false;
}

inline bool is_ltr_token_bridge(uint32_t cp) noexcept {
    return cp == '.' || cp == '/' || cp == '-' || cp == '_' || cp == '+' || cp == ':' || cp == '\\';
}

inline uint32_t mirror_bracket(uint32_t cp) noexcept {
    switch (cp) {
    case '(': return ')';
    case ')': return '(';
    case '[': return ']';
    case ']': return '[';
    case '{': return '}';
    case '}': return '{';
    case '<': return '>';
    case '>': return '<';
    case 0x00ABu: return 0x00BBu;
    case 0x00BBu: return 0x00ABu;
    default: return cp;
    }
}

// 1 when the first strong character is right-to-left, -1 when it is left-to-right, 0 without one.
inline int first_strong_direction(const std::vector<uint32_t>& cps) noexcept {
    for (uint32_t cp : cps) {
        if (is_rtl_codepoint(cp)) return 1;
        if (is_ltr_strong_cp(cp)) return -1;
    }
    return 0;
}

// `paragraph` is the direction of the paragraph a wrapped line belongs to. 0 takes it from the line itself.
inline void reorder_visual_line(std::vector<uint32_t>& cps, int paragraph = 0) {
    const size_t n = cps.size();
    if (n <= 1) return;

    std::vector<BidiClass> cls(n, BidiClass::N);
    bool has_rtl = false;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t cp = cps[i];
        if (is_rtl_codepoint(cp)) {
            cls[i] = BidiClass::R;
            has_rtl = true;
        } else if (is_ltr_strong_cp(cp)) {
            cls[i] = BidiClass::L;
        } else if (is_digit_cp(cp)) {
            cls[i] = BidiClass::EN;
        } else {
            cls[i] = BidiClass::N;
        }
    }
    if (!has_rtl && paragraph <= 0) return;
    const int first_strong = paragraph ? paragraph : first_strong_direction(cps);

    // Keep technical LTR tokens intact (BSX.Lua.Console/1, settings.ini, F1-F12, Shift+F10, 1/3, 50%).
    for (size_t i = 0; i < n; ++i) {
        if (cls[i] != BidiClass::N) continue;
        const uint32_t cp = cps[i];
        const bool prev_l = i > 0 && (cls[i - 1] == BidiClass::L || cls[i - 1] == BidiClass::EN);
        const bool next_l = i + 1 < n && (cls[i + 1] == BidiClass::L || cls[i + 1] == BidiClass::EN);
        if (is_ltr_token_bridge(cp) && prev_l && next_l) {
            cls[i] = (cls[i - 1] == BidiClass::EN && cls[i + 1] == BidiClass::EN) ? BidiClass::EN : BidiClass::L;
        } else if (cp == '%' && i > 0 && cls[i - 1] == BidiClass::EN) {
            cls[i] = BidiClass::EN;
        }
    }

    const uint8_t base = (first_strong >= 0) ? 1u : 0u;
    std::vector<uint8_t> level(n, base);
    for (size_t i = 0; i < n; ++i) {
        if (cls[i] == BidiClass::R) level[i] = 1u;
        else if (cls[i] == BidiClass::L || cls[i] == BidiClass::EN) level[i] = (base == 1u) ? 2u : 0u;
    }

    // Resolve neutral runs between matching directional neighbors; otherwise base level.
    auto strong_dir = [&](size_t idx) -> int {
        if (cls[idx] == BidiClass::R) return 1;
        if (cls[idx] == BidiClass::L || cls[idx] == BidiClass::EN) return -1;
        return 0;
    };
    size_t i = 0;
    while (i < n) {
        if (cls[i] != BidiClass::N) { ++i; continue; }
        size_t j = i;
        while (j < n && cls[j] == BidiClass::N) ++j;
        const int prev_d = (i > 0) ? strong_dir(i - 1) : (base ? 1 : -1);
        const int next_d = (j < n) ? strong_dir(j) : (base ? 1 : -1);
        uint8_t resolved = base;
        if (prev_d == 1 && next_d == 1) resolved = 1u;
        else if (prev_d == -1 && next_d == -1) resolved = (base == 1u) ? 2u : 0u;
        for (size_t k = i; k < j; ++k) level[k] = resolved;
        i = j;
    }

    // Mirror paired brackets on odd (RTL) embedding levels.
    for (size_t k = 0; k < n; ++k) {
        if (level[k] & 1u) cps[k] = mirror_bracket(cps[k]);
    }

    // UAX #9 L2: reverse contiguous runs at each level from max (2) down to 1.
    for (uint8_t lvl = 2u; lvl >= 1u; --lvl) {
        size_t start = 0;
        while (start < n) {
            while (start < n && level[start] < lvl) ++start;
            size_t end = start;
            while (end < n && level[end] >= lvl) ++end;
            if (end > start + 1) {
                std::reverse(cps.begin() + static_cast<std::ptrdiff_t>(start),
                             cps.begin() + static_cast<std::ptrdiff_t>(end));
            }
            start = end;
        }
    }
}

inline std::string shape_plain_utf8(std::string_view text) {
    std::string result;
    result.reserve(text.size() + text.size() / 2);
    std::vector<uint32_t> raw_line, shaped_line;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t nl = text.find('\n', pos);
        const size_t end = (nl == std::string_view::npos) ? text.size() : nl;
        const std::string_view segment = text.substr(pos, end - pos);
        if (!segment.empty() && has_arabic_utf8(segment)) {
            decode_utf8(segment, raw_line);
            shape_arabic_line(raw_line, shaped_line);
            reorder_visual_line(shaped_line);
            for (uint32_t cp : shaped_line) append_utf8(result, cp);
        } else {
            result.append(segment);
        }
        if (nl == std::string_view::npos) break;
        result.push_back('\n');
        pos = nl + 1;
    }
    return result;
}

} // namespace bidi_detail

// Breaks Arabic text into lines no wider than `width` and puts each line in visual order. The lines are cut
// from the logical text: ImGui wraps from the start of the string it gets, and in a paragraph that is already
// in visual order that start is the end of the sentence. measure(const char*) returns the width of shaped text.
// Returns false, and leaves `out` alone, for text without Arabic: ImGui wraps that correctly.
template<class Measure>
inline bool wrap_arabic(std::string_view text, float width, Measure measure, std::string& out) {
    using namespace bidi_detail;
    if (!(width > 0.0f) || !has_arabic_utf8(text)) return false;
    out.clear();
    out.reserve(text.size() + text.size() / 2);
    std::vector<uint32_t> raw, cps, line;
    std::string probe;
    const auto blank = [](uint32_t cp) { return cp == ' ' || cp == '\t'; };
    // A space ends every joined run and the measured fonts have no kerning, so words can be measured one by one.
    const auto span = [&](size_t from, size_t to) {
        probe.clear();
        for (size_t i = from; i < to; ++i) append_utf8(probe, cps[i]);
        return from < to ? static_cast<float>(measure(probe.c_str())) : 0.0f;
    };
    for (size_t pos = 0;;) {
        const size_t nl = text.find('\n', pos);
        decode_utf8(text.substr(pos, nl == std::string_view::npos ? nl : nl - pos), raw);
        shape_arabic_line(raw, cps);
        const int direction = first_strong_direction(cps);
        const size_t n = cps.size();
        const auto emit = [&](size_t from, size_t to, bool more) {
            line.assign(cps.begin() + static_cast<std::ptrdiff_t>(from), cps.begin() + static_cast<std::ptrdiff_t>(to));
            reorder_visual_line(line, direction);
            for (uint32_t cp : line) append_utf8(out, cp);
            if (more) out.push_back('\n');
        };
        size_t first = 0, last = 0; // the current line is [first, last)
        float used = 0.0f;
        for (;;) {
            size_t word = last;
            while (word < n && blank(cps[word])) ++word;
            if (word == n) break;
            size_t end = word;
            while (end < n && !blank(cps[end])) ++end;
            const float gap = span(last, word);
            const float advance = gap + span(word, end);
            if (used + advance <= width) {
                used += advance;
                last = end;
            } else if (last > first) {
                emit(first, last, true);
                first = last = word;
                used = 0.0f;
            } else {
                // One word is wider than the line. Cut it where the line is full, after one character at least.
                size_t cut = word + 1;
                while (cut < end && gap + span(word, cut + 1) <= width) ++cut;
                size_t next = cut;
                while (next < n && blank(cps[next])) ++next;
                emit(first, cut, next < n); // spaces at the end of the text need no line of their own
                first = last = next;
                used = 0.0f;
            }
        }
        emit(first, last, false);
        if (nl == std::string_view::npos) return true;
        out.push_back('\n');
        pos = nl + 1;
    }
}

struct ShapedUtf8 {
    const char* raw = nullptr;
    std::string owned;
    const char* c_str() const noexcept {
        return !owned.empty() ? owned.c_str() : (raw ? raw : "");
    }
};

// Shape raw display text (TextUnformatted, DrawList::AddText, toasts).
// Does NOT treat `##` specially.
inline ShapedUtf8 shape_imgui_text(const char* text) {
    if (!text || !text[0]) return {text, {}};
    const std::string_view sv(text);
    if (!bidi_detail::has_arabic_utf8(sv)) return {text, {}};
    return {text, bidi_detail::shape_plain_utf8(sv)};
}

// Shape an ImGui widget label (`Button`, `Begin`, `CollapsingHeader`, `BeginTabItem`,
// `Checkbox`, `SliderFloat`, `InputText` label, etc.). Preserves `##...` / `###...`
// ID suffixes untouched.
inline ShapedUtf8 shape_imgui_label(const char* label) {
    if (!label || !label[0]) return {label, {}};
    const std::string_view sv(label);
    const size_t id_pos = sv.find("##");
    const std::string_view visible = (id_pos == std::string_view::npos) ? sv : sv.substr(0, id_pos);
    if (visible.empty() || !bidi_detail::has_arabic_utf8(visible)) return {label, {}};
    std::string out = bidi_detail::shape_plain_utf8(visible);
    if (id_pos != std::string_view::npos) out.append(sv.substr(id_pos));
    return {label, std::move(out)};
}

// Shape a double-NUL-terminated ImGui::Combo items buffer item-by-item.
inline ShapedUtf8 shape_imgui_items_nul(const char* items_nul) {
    if (!items_nul || !items_nul[0]) return {items_nul, {}};
    size_t scan = 0;
    bool any_arabic = false;
    while (items_nul[scan] != '\0') {
        const size_t len = std::strlen(items_nul + scan);
        if (!any_arabic && bidi_detail::has_arabic_utf8({items_nul + scan, len})) any_arabic = true;
        scan += len + 1;
    }
    if (!any_arabic) return {items_nul, {}};
    std::string out;
    out.reserve(scan + scan / 2 + 2);
    size_t pos = 0;
    while (items_nul[pos] != '\0') {
        const size_t len = std::strlen(items_nul + pos);
        const std::string_view item(items_nul + pos, len);
        if (bidi_detail::has_arabic_utf8(item)) out.append(bidi_detail::shape_plain_utf8(item));
        else out.append(item);
        out.push_back('\0');
        pos += len + 1;
    }
    out.push_back('\0');
    return {items_nul, std::move(out)};
}

} // namespace bsx::overlay
