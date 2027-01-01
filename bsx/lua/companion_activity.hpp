// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/companions.h>
#include <cstddef>
#include <cstdint>

namespace bsx::lua::companions::activity {
// Scalar keys from the checked AI chart, independent of the address database.
// The chart verifier checks each named pair. Never label an unknown profile.
inline constexpr uint32_t profile = 0xa17a8f3e;
inline uint8_t classify(uint32_t chart, uint32_t pkg, uint32_t state) noexcept {
    if (chart != profile || !pkg || !state) return BSX_COMPANION_ACTIVITY_UNKNOWN;
    if (pkg == 0x5337ed67 && (state == 0xe394fff6 || state == 0x866c7489)) return BSX_COMPANION_ACTIVITY_WAIT;
    if (pkg == 0xba7da7c7) {
        if (state == 0x5eaec590) return BSX_COMPANION_ACTIVITY_PATH_CHECK;
        if (state == 0xa178304d) return BSX_COMPANION_ACTIVITY_PATH_START;
        if (state == 0xcc8bf58c) return BSX_COMPANION_ACTIVITY_PATH_MOVE;
    }
    if (pkg == 0x667d4d66 && (state == 0xe394fff6 || state == 0x6099327b || state == 0xd754be5e))
        return BSX_COMPANION_ACTIVITY_PATH_FAILURE;
    if (pkg == 0xea57d1f4 && state == 0x13503152) return BSX_COMPANION_ACTIVITY_GREETING;
    if (pkg == 0x7ab372d7 && state == 0xcf2886c8) return BSX_COMPANION_ACTIVITY_DIALOGUE;
    return BSX_COMPANION_ACTIVITY_OTHER;
}

// Inspection can copy keys from custom charts. The walking trial needs the
// verified chart before it reads the extra movement record.
enum class CursorUse { Inspect, Walk };

struct ClientCursor {
    uint32_t profile = 0, package = 0, state_key = 0, previous_package = 0, previous_state = 0;
    uint32_t state_level = 0, attribute_level = 0;
    bool fallback = false;
};

template<class Sample, class Field, class Extra>
Sample read_cursor(uintptr_t ai, CursorUse use, Field field, Extra extra) noexcept {
    constexpr uintptr_t cursor_field = 0x48, profile_field = 8, fallback_field = 0xb0;
    constexpr uintptr_t package_key = 8, state_key = 0x18, reaction = 0x58, inherited = 0x94;
    struct Pair {
        uintptr_t package = 0, state = 0;
        bool operator==(const Pair& other) const noexcept {
            return package == other.package && state == other.state;
        }
    };
    struct Cursor {
        uintptr_t profile = 0;
        Pair current{}, previous{};
        bool operator==(const Cursor& other) const noexcept {
            return profile == other.profile && current == other.current && previous == other.previous;
        }
    };
    static_assert(sizeof(Cursor) == 40 && offsetof(Cursor, current) == 8 && offsetof(Cursor, previous) == 24);
    const auto pointer = [](uintptr_t p) { return p >= 65536 && p <= UINTPTR_MAX - 0x200 && !(p & 7); };
    const auto keys = [&](const Pair& pair, uint32_t& pkg, uint32_t& key) {
        return pointer(pair.package) && pointer(pair.state) &&
            field(pair.package, package_key, pkg) && pkg && field(pair.state, state_key, key) && key;
    };
    uintptr_t cursor = 0, after = 0;
    Cursor first{}, second{};
    Sample sample{};
    if (!field(ai, cursor_field, cursor) || !pointer(cursor) || !field(cursor, profile_field, first) ||
        !pointer(first.profile) || !field(first.profile, 0, sample.profile) || !sample.profile ||
        (use == CursorUse::Walk && sample.profile != profile)) return {};
    Pair active = first.current;
    sample.fallback = !active.state;
    if (sample.fallback && !field(cursor, fallback_field, active)) return {};
    if (!keys(active, sample.package, sample.state_key) ||
        !field(active.state, reaction, sample.state_level) || sample.state_level > 6 ||
        !field(cursor, inherited, sample.attribute_level) || sample.attribute_level > 6) return {};
    if (!keys(first.previous, sample.previous_package, sample.previous_state))
        sample.previous_package = sample.previous_state = 0;
    extra(sample);
    Pair confirm{};
    uint32_t chart = 0, level = 0;
    if (!field(cursor, profile_field, second) || !(first == second) ||
        !field(second.profile, 0, chart) || chart != sample.profile ||
        (sample.fallback && (!field(cursor, fallback_field, confirm) || !(active == confirm))) ||
        !field(cursor, inherited, level) || level != sample.attribute_level ||
        !field(ai, cursor_field, after) || after != cursor) return {};
    return sample;
}

struct AiLayout { uintptr_t offset = 0, table = 0, enqueue = 0; };

inline bool object(uintptr_t p) noexcept {
    return p >= 65536 && p <= UINTPTR_MAX - 0x1000 && !(p & 7);
}

// Only inside the selected client actor's scope. Check the component links
// again before publishing. Never call a virtual method or keep a pointer.
template<class Read>
bsx_companion_ai_v3 read_ai(uintptr_t actor, uintptr_t parts, const AiLayout& layout, Read read) noexcept {
    if (!layout.offset || layout.offset > 0x1000 || !object(parts) || !object(layout.table) ||
        !layout.enqueue) return {};
    uintptr_t ai = 0;
    const auto linked = [&]() noexcept {
        uintptr_t p = 0;
        return read(parts + layout.offset, p) && p == ai && read(ai + 8, p) && p == actor &&
            read(ai, p) && p == layout.table && read(p + 51 * sizeof(uintptr_t), p) && p == layout.enqueue;
    };
    if (!read(parts + layout.offset, ai) || !object(ai) || !linked()) return {};
    const auto sample = read_cursor<ClientCursor>(ai, CursorUse::Inspect, [&](uintptr_t p, uintptr_t off, auto& v) {
        return read(p + off, v);
    }, [](auto&) {});
    if (!sample.profile || !linked()) return {};
    return {sample.profile, sample.package, sample.state_key, sample.previous_package, sample.previous_state,
            classify(sample.profile, sample.package, sample.state_key),
            classify(sample.profile, sample.previous_package, sample.previous_state),
            static_cast<uint8_t>(sample.fallback), 0};
}

// Actor::AcquirePartyScope locates the component. The formation predicate
// consumes the first occupied slot even for a zero key. It resolves that key
// only after releasing the actor lock. We stop at the key and never resolve it.
template<class Read>
bsx_companion_formation_v3 read_formation(uintptr_t actor, uintptr_t parts, Read read) noexcept {
    constexpr uintptr_t party = 0x108, first = 0x28, stride = 0x30, target = 0x28;
    uintptr_t p = 0, back = 0;
    if (!object(parts) || !read(parts + party, p) || !object(p) || !read(p + 8, back) || back != actor) return {};
    bsx_companion_formation_v3 out{};
    uint16_t tags[3]{};
    for (unsigned pass = 0; pass < 2; ++pass) {
        bool seen = false;
        for (unsigned i = 0; i < 3; ++i) {
            const auto slot = p + first + i * stride;
            uint16_t tag = 0;
            if (!read(slot, tag) || (pass && tags[i] != tag)) return {};
            tags[i] = tag;
            if (tag == UINT16_MAX) continue;
            out.occupied_mask |= static_cast<uint8_t>(1u << i);
            if (seen) continue;
            seen = true;
            uint32_t key = 0;
            if (!read(slot + target, key) || (pass && key != out.target_key)) return {};
            out.target_key = key;
        }
    }
    if (!read(p + 8, back) || back != actor || !read(parts + party, back) || back != p) return {};
    out.known = 1;
    return out;
}
} // namespace bsx::lua::companions::activity
