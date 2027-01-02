// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

// The wanted component of one actor: its state byte and one record for each faction that wants it.
// Evidence and limits are in docs/research/THEFT_DETECTION.md, "The player's own copy".
namespace bsx::lua::wanted_state {

inline constexpr uint32_t max_records = 64;

// Builds whose client code was read: the client actor gets its own component in this slot, and the server's
// wanted packets write it under the actor's write lock. Add a build only after reading the same code on it.
inline bool proven(std::string_view build) noexcept {
    return build == "1.0.0.3999" || build == "1.0.0.4014" || build == "1.0.0.4090";
}

struct Layout {
    uint32_t component = 0, state = 0, records = 0, count = 0;
    uint32_t key = 0, crime = 0, price = 0;
};

struct Record {
    uint32_t faction_key = 0;
    uint8_t crime_type = 0;
    int64_t price = 0;
    bool operator==(const Record& o) const noexcept {
        return faction_key == o.faction_key && crime_type == o.crime_type && price == o.price;
    }
};

struct Sample {
    uint8_t state = 0;
    std::vector<Record> records;  // highest price first
};

// The three game functions that read these fields: ConditionData_WantedState::Evaluate (3453),
// Actor::GetWantedCrimeType (3176) and Actor::GetWantedPrice (3451). Every step must be there, in order,
// and the three must agree, or there is no layout.
struct Code { const unsigned char* data = nullptr; std::size_t size = 0; };

class Cursor {
    Code c_;
    std::size_t at_ = 0;
public:
    explicit Cursor(Code c) noexcept : c_(c) {}
    // Hex bytes, with ?? for the ones to copy into `out` (little-endian, in order).
    bool next(std::string_view pattern, uint32_t* out, std::size_t outs) noexcept {
        unsigned char want[32]{};
        bool any[32]{};
        std::size_t n = 0;
        const auto nibble = [](char ch) { return ch <= '9' ? ch - '0' : ch - 'A' + 10; };
        for (std::size_t i = 0; i + 1 < pattern.size() && n < 32; i += 3, ++n) {
            any[n] = pattern[i] == '?';
            if (!any[n]) want[n] = static_cast<unsigned char>(nibble(pattern[i]) * 16 + nibble(pattern[i + 1]));
        }
        for (; c_.data && at_ + n <= c_.size; ++at_) {
            std::size_t i = 0;
            while (i < n && (any[i] || c_.data[at_ + i] == want[i])) ++i;
            if (i != n) continue;
            std::size_t field = 0;
            for (i = 0; i < n && field < outs;) {
                if (!any[i]) { ++i; continue; }
                uint32_t v = 0, shift = 0;
                for (; i < n && any[i]; ++i, shift += 8) v |= static_cast<uint32_t>(c_.data[at_ + i]) << shift;
                out[field++] = v;
            }
            at_ += n;
            return field == outs;
        }
        return false;
    }
};

inline bool decode(Code state, Code crime, Code price, Layout& out) noexcept {
    out = {};
    uint32_t s[2]{}, c_component = 0, c_list[2]{}, c_key = 0, c_value = 0;
    uint32_t p_component = 0, p_list[2]{}, p_key = 0, p_value = 0;
    Cursor a(state), b(crime), d(price);
    if (!a.next("48 8B 43 68 48 8B 88 ?? ?? ?? ?? 0F B6 47 18 38 41 ??", s, 2) ||
        !b.next("48 8B 99 ?? ?? ?? ??", &c_component, 1) ||
        !b.next("48 8B 43 ?? 8B 4B ?? 48 C1 E1 06", c_list, 2) ||
        !b.next("39 50 ??", &c_key, 1) || !b.next("0F B6 58 ??", &c_value, 1) ||
        !d.next("48 8B 98 ?? ?? ?? ??", &p_component, 1) ||
        !d.next("48 8B 43 ?? 8B 4B ?? 48 C1 E1 06", p_list, 2) ||
        !d.next("39 50 ??", &p_key, 1) || !d.next("48 8B 78 ??", &p_value, 1))
        return false;
    if (s[0] != c_component || s[0] != p_component || c_list[0] != p_list[0] || c_list[1] != p_list[1] ||
        c_list[1] != c_list[0] + 8 || c_key != p_key || !s[0] || s[0] > 0x1000 || (s[0] & 7) ||
        c_key > 0x3C || c_value > 0x3F || p_value > 0x38)
        return false;
    out = {s[0], s[1], c_list[0], c_list[1], c_key, c_value, p_value};
    return true;
}

// The caller holds the actor's shared read lock. Nothing here allocates: records go to `buf`.
// `read(address, dest)` copies sizeof dest bytes and returns false for unreadable memory.
template<class Read>
bool sample(const Layout& l, std::uintptr_t actor, std::uintptr_t components, uint8_t& state,
            Record (&buf)[max_records], uint32_t& count, Read&& read) noexcept {
    constexpr std::uintptr_t component_owner = 8, stride = 0x40;
    std::uintptr_t component = 0, owner = 0, list = 0;
    uint32_t n = 0;
    count = 0;
    if (!read(components + l.component, component) || !component ||
        !read(component + component_owner, owner) || owner != actor ||
        !read(component + l.state, state) || !read(component + l.count, n) || n > max_records)
        return false;
    if (n && (!read(component + l.records, list) || !list)) return false;
    for (uint32_t i = 0; i < n; ++i) {
        const auto at = list + i * stride;
        if (!read(at + l.key, buf[i].faction_key) || !read(at + l.crime, buf[i].crime_type) ||
            !read(at + l.price, buf[i].price))
            return false;
    }
    count = n;
    return true;
}

inline void order(std::vector<Record>& records) {
    std::sort(records.begin(), records.end(), [](const Record& a, const Record& b) {
        return a.price != b.price ? a.price > b.price : a.faction_key < b.faction_key;
    });
}

struct Change {
    uint8_t state = 0, previous_state = 0;
    bool has_record = false;
    Record record;  // price 0 when the faction's record is gone
    int64_t previous_price = 0;
};

// One change for each faction record that differs, or a single one when only the state did. Only the first
// carries the state change.
inline std::vector<Change> compare(const Sample& before, const Sample& now) {
    std::vector<Change> out;
    const auto find = [](const Sample& s, uint32_t key) -> const Record* {
        for (const auto& r : s.records) if (r.faction_key == key) return &r;
        return nullptr;
    };
    const auto add = [&](const Record& r, int64_t previous_price) {
        out.push_back({now.state, out.empty() ? before.state : now.state, true, r, previous_price});
    };
    for (const auto& r : now.records) {
        const auto* old = find(before, r.faction_key);
        if (!old || !(*old == r)) add(r, old ? old->price : 0);
    }
    for (const auto& r : before.records)
        if (!find(now, r.faction_key)) add({r.faction_key, r.crime_type, 0}, r.price);
    if (out.empty() && before.state != now.state) out.push_back({now.state, before.state, false, {}, 0});
    return out;
}

} // namespace bsx::lua::wanted_state
