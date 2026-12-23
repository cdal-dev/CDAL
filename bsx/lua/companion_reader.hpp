// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/companions.h>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace bsx::lua::companions {
using Snapshot = bsx_companion_snapshot_v1;
using Entry = bsx_companion_v1;
using Member = bsx_companion_member_v1;

inline bool valid_number(uint64_t n) noexcept { return n && n != UINT64_MAX; }

inline const Entry* find(const Snapshot& s, uint64_t number) noexcept {
    if (!valid_number(number) || s.count > BSX_COMPANIONS_MAX) return nullptr;
    for (uint32_t i = 0; i < s.count; ++i)
        if (s.entries[i].mercenary_no == number) return &s.entries[i];
    return nullptr;
}

// The game builds whose companion code was compared with the layouts below.
// An ID resolving on a new build says nothing about the fields behind it, so
// add a build only after that comparison (docs/agents/MAINTAINER_NOTES.md).
inline bool checked_build(const char* build, std::initializer_list<const char*> list) noexcept {
    if (build) for (const auto* known : list) if (!std::strcmp(build, known)) return true;
    return false;
}
inline bool roster_checked(const char* build) noexcept {
    return checked_build(build, {"1.0.0.3999", "1.0.0.4014", "1.0.0.4090"});
}
inline bool client_ai_checked(const char* build) noexcept {
    return checked_build(build, {"1.0.0.4014", "1.0.0.4090"});
}

// Everything below runs under an existing owner scope and try-read lock.
// FindMainByGroup walks a contiguous array of owned record pointers. This
// is not the hash table traversal in FindByMercenaryNo. Never publish a pointer.
namespace layout {
constexpr uintptr_t owned = 0x18, support = 0xa8, active = 0xb8, called = 0xe8, called_count = called + 8;
constexpr uintptr_t row = 0x24, number = 0x28, actor_key = 0x50, occupation = 0xec;
constexpr uintptr_t operation_node = 0x56;
constexpr uintptr_t member_component = 0x118, member_owner = 0x18, member_number = 0x20;
constexpr uintptr_t member_stride = 0x20;
}
struct Span {
    uintptr_t base;
    uint32_t count, capacity;
    bool valid(uint32_t limit, uintptr_t stride) const noexcept {
        return count <= limit && count <= capacity && (!count ||
            (base && !(base & 7) && base <= UINTPTR_MAX - stride * count));
    }
    bool same(const Span& rhs) const noexcept {
        return base == rhs.base && count == rhs.count && capacity == rhs.capacity;
    }
};

// Optional detail for the inspector. Preserve the C service's snapshot layout.
struct CalledKeys {
    uint32_t keys[BSX_COMPANIONS_ACTIVE_MAX]{};
    bool known = false;
};

struct SupportHires {
    uint64_t numbers[BSX_COMPANIONS_ACTIVE_MAX]{};
    uint32_t count = 0;
    bool known = false;
};

// Optional observation from the same locked copy, on reviewed layouts only.
// The operation flag and its FactionNodeInfo row have separate meanings.
// Neither establishes an original camp job or availability.
struct OperationNode {
    uint16_t node = UINT16_MAX;
    bool known = false;
};
struct OperationRows {
    uint64_t number{}; // Nonzero limits observation to one full hire number and row.
    uint16_t row = UINT16_MAX;
    uint32_t count{};
    OperationNode rows[BSX_COMPANIONS_MAX]{};

    OperationNode at(uint32_t index) const noexcept {
        return index < count && index < BSX_COMPANIONS_MAX ? rows[index] : OperationNode{};
    }
};
struct RosterDetails {
    CalledKeys called{};
    SupportHires support{};
    OperationRows operations{};
    bool inspect = false;
    bsx_companion_ai_v3 ai{};
    bsx_companion_formation_v3 formation{};
};

// IsHyosiMercenary searches a separate array of full hire numbers.
// Check it against the same locked owned snapshot. An unreadable or
// inconsistent registration list must never look like an empty one.
template<class Read>
void copy_support(uintptr_t clan, const Snapshot& owned, SupportHires& out, Read read) noexcept {
    out = {};
    Span before{}, after{};
    if (!clan || clan > UINTPTR_MAX - 0x100 || !read(clan + layout::support, before) ||
        !before.valid(BSX_COMPANIONS_ACTIVE_MAX, sizeof(uint64_t)) || before.count > owned.count) return;
    for (uint32_t i = 0; i < before.count; ++i) {
        auto& n = out.numbers[i];
        if (!read(before.base + i * sizeof n, n) || !find(owned, n)) return;
        for (uint32_t j = 0; j < i; ++j) if (out.numbers[j] == n) return;
    }
    if (!read(clan + layout::support, after) || !before.same(after)) return;
    out.count = before.count;
    out.known = true;
}

template<class Read>
void copy_called(uintptr_t clan, uint32_t count, CalledKeys& out, Read read) noexcept {
    out = {};
    if (!count) { out.known = true; return; }
    if (!clan || clan > UINTPTR_MAX - 0x100 || count > BSX_COMPANIONS_ACTIVE_MAX) return;
    uintptr_t base = 0, after = 0;
    uint32_t n = 0;
    if (!read(clan + layout::called, base) || !base || (base & 3) ||
        base > UINTPTR_MAX - count * sizeof(uint32_t)) return;
    for (uint32_t i = 0; i < count; ++i)
        if (!read(base + i * sizeof(uint32_t), out.keys[i])) return;
    out.known = read(clan + layout::called, after) && base == after &&
        read(clan + layout::called_count, n) && count == n;
}

template<class Read>
bool copy_clan(uintptr_t clan, uintptr_t tag_offset, Snapshot& out, Read read, const char** why = nullptr,
               CalledKeys* called_keys = nullptr, OperationRows* operations = nullptr) noexcept {
    if (operations) operations->count = 0;
    const auto stage = [why](const char* reason) { if (why) *why = reason; };
    Span owned{}, active{}, end{};
    stage("invalid or oversized owned roster");
    if (!clan || clan > UINTPTR_MAX - 0x100 || !out.owner_key ||
        !read(clan + layout::owned, owned) || !owned.valid(BSX_COMPANIONS_MAX, sizeof(uintptr_t))) return false;
    stage("invalid or oversized active roster");
    if (!read(clan + layout::active, active) || !active.valid(BSX_COMPANIONS_ACTIVE_MAX, layout::member_stride))
        return false;
    stage("called roster unavailable");
    if (!read(clan + layout::called_count, out.called_count)) return false;
    if (called_keys) copy_called(clan, out.called_count, *called_keys, read);
    stage("invalid or duplicate active companion");
    for (uint32_t i = 0; i < active.count; ++i) {
        const auto p = active.base + i * layout::member_stride;
        auto& m = out.active[i];
        if (!read(p, m.character_row) || m.character_row == UINT16_MAX ||
            !read(p + 4, m.actor_key) || !read(p + 8, m.accompany_type) ||
            !read(p + 0x10, m.mercenary_no) || !read(p + 0x18, m.fixed) || m.fixed > 1)
            return false;
        for (uint32_t j = 0; j < i; ++j) {
            const auto& other = out.active[j];
            if ((valid_number(m.mercenary_no) && m.mercenary_no == other.mercenary_no) ||
                (m.actor_key && m.actor_key == other.actor_key)) return false;
        }
    }
    out.active_count = active.count;
    out.count = 0;
    for (uint32_t i = 0; i < owned.count; ++i) {
        stage("invalid or duplicate owned mercenary");
        uintptr_t p = 0;
        Entry e{};
        uint8_t flags[6]{};
        if (!read(owned.base + i * sizeof p, p) || !p || (p & 7) || p > UINTPTR_MAX - 0x1000 ||
            !read(p + layout::row, e.character_row) || e.character_row == UINT16_MAX ||
            !read(p + layout::number, e.mercenary_no) || !valid_number(e.mercenary_no) ||
            !read(p + layout::actor_key, e.actor_key) || !read(p + tag_offset, e.summon_tag) ||
            !read(p + layout::occupation, flags) || find(out, e.mercenary_no)) return false;
        for (unsigned j = 0; j < 6; ++j)
            if (flags[j]) e.occupation_mask |= static_cast<uint8_t>(1u << j);
        if (operations) {
            auto& field = operations->rows[out.count];
            field = {};
            if (!operations->number || (e.mercenary_no == operations->number && e.character_row == operations->row)) {
                uint16_t node = UINT16_MAX;
                if (read(p + layout::operation_node, node)) field = {node, true};
            }
        }
        e.membership_known = 1;
        stage("active and owned mercenary identities disagree");
        for (uint32_t j = 0; j < active.count; ++j) {
            const auto& m = out.active[j];
            if (m.mercenary_no == e.mercenary_no) {
                if (m.character_row != e.character_row ||
                    (e.actor_key && m.actor_key && e.actor_key != m.actor_key)) return false;
                e.accompanying = 1;
                e.active_actor_key = m.actor_key;
                e.accompany_type = m.accompany_type;
                e.fixed = m.fixed;
            } else if (e.actor_key && m.actor_key == e.actor_key) {
                e.membership_known = 0;
            } else if (!valid_number(m.mercenary_no) && m.character_row == e.character_row) {
                e.membership_known = 0;
            }
        }
        out.entries[out.count++] = e;
    }
    stage("roster changed during copy");
    uint32_t called = 0;
    if (!read(clan + layout::called_count, called) || called != out.called_count ||
        !read(clan + layout::active, end) || !end.same(active) ||
        !read(clan + layout::owned, end) || !end.same(owned)) return false;
    if (operations) operations->count = out.count;
    return true;
}

struct Selection {
    uint64_t number;
    uint32_t key, owner;
    uint16_t row;
};

inline bool select(Snapshot& s, const Selection& t) noexcept {
    if (!t.key || t.key == s.owner_key || !t.owner || t.owner != s.owner_key ||
        !valid_number(t.number) || s.count > BSX_COMPANIONS_MAX) return false;
    Entry* selected = nullptr;
    for (uint32_t i = 0; i < s.count; ++i) {
        auto& e = s.entries[i];
        if (e.mercenary_no != t.number) {
            if (e.actor_key == t.key || e.active_actor_key == t.key) return false;
            continue;
        }
        if (selected || e.character_row != t.row || (e.actor_key && e.actor_key != t.key) ||
            (e.active_actor_key && e.active_actor_key != t.key)) return false;
        selected = &e;
    }
    if (!selected) return false;
    selected->actor_key = t.key;
    selected->actor_verified = 1;
    return true;
}

using HireStatus = bsx_companion_status_v2;
static_assert(sizeof(HireStatus) == 64, "BSX.Companions/2 status layout");

// One selection rule for Lua, tickets and both C services. A key selects only
// the record that this snapshot's scoped lookup verified. A number selects the
// owned record, loaded or not. With both, the verified actor must be that hire.
enum class Located : uint8_t { Found, Absent, Ambiguous, Mismatch };

inline Located locate_hire(const Snapshot& s, uint32_t key, uint64_t number, const Entry*& out) noexcept {
    out = nullptr;
    if (s.count > BSX_COMPANIONS_MAX || (key ? key == s.owner_key : !valid_number(number))) return Located::Absent;
    const Entry* hit = nullptr;
    bool shared = false;
    for (uint32_t i = 0; i < s.count; ++i) {
        const auto& e = s.entries[i];
        if (key ? e.actor_verified && e.actor_key == key : e.mercenary_no == number) {
            if (hit) return Located::Ambiguous;
            hit = &e;
        } else if (key && (e.actor_key == key || e.active_actor_key == key)) {
            shared = true;
        }
    }
    if (!hit || !valid_number(hit->mercenary_no)) return Located::Absent;
    if (shared) return Located::Ambiguous;
    if (key) {
        for (uint32_t i = 0; i < s.count; ++i)
            if (&s.entries[i] != hit && s.entries[i].mercenary_no == hit->mercenary_no) return Located::Ambiguous;
        if (number && hit->mercenary_no != number) return Located::Mismatch;
    }
    out = hit;
    return Located::Found;
}

// A registration list is evidence only when every number is a distinct owned
// hire. Anything else leaves registration unknown, which is not empty.
inline bool support_verified(const Snapshot& s, const SupportHires& list) noexcept {
    if (!list.known || list.count > BSX_COMPANIONS_ACTIVE_MAX || list.count > s.count) return false;
    for (uint32_t i = 0; i < list.count; ++i) {
        if (!find(s, list.numbers[i])) return false;
        for (uint32_t j = 0; j < i; ++j)
            if (list.numbers[j] == list.numbers[i]) return false;
    }
    return true;
}

// Copy what one snapshot established about one owned record. Pass a support
// list only after support_verified, and the key only if this snapshot's scoped
// lookup used it. Unknown stays zero. Nothing here is inferred from the
// occupation flags, and nothing here establishes eligibility.
inline void describe_hire(const Snapshot& s, const Entry& e, const SupportHires* support,
                          uint32_t verified, HireStatus& out) noexcept {
    out = {};
    out.struct_size = sizeof out;
    out.owner_key = s.owner_key;
    out.sequence = s.sequence;
    out.mercenary_no = e.mercenary_no;
    out.actor_key = e.actor_key;
    out.active_actor_key = e.active_actor_key;
    out.character_key = e.character_key;
    out.called_count = s.called_count;
    out.character_row = e.character_row;
    out.summon_tag = e.summon_tag;
    out.owned = 1;
    out.occupation_mask = e.occupation_mask;
    if (e.membership_known) {
        out.membership = static_cast<uint8_t>(e.accompanying ? BSX_COMPANION_ACCOMPANYING
                                                             : BSX_COMPANION_NOT_ACCOMPANYING);
        if (e.accompanying) {
            out.accompany_type = e.accompany_type;
            out.fixed = static_cast<uint8_t>(e.fixed != 0);
        }
    }
    if (verified && e.actor_verified && e.actor_key == verified) {
        out.actor_state = static_cast<uint8_t>(BSX_COMPANION_ACTOR_VERIFIED);
        out.verified_actor_key = verified;
    } else if (!e.actor_key && !e.active_actor_key) {
        out.actor_state = static_cast<uint8_t>(BSX_COMPANION_ACTOR_UNLOADED);
    }
    if (support && support->count <= BSX_COMPANIONS_ACTIVE_MAX) {
        out.support_known = 1;
        for (uint32_t i = 0; i < support->count; ++i)
            if (support->numbers[i] == e.mercenary_no) out.support_registered = 1;
    }
    if (e.assignment_known) {
        out.assignment_known = 1;
        out.assignment = e.assignment;
        out.eligible = static_cast<uint8_t>(e.eligible != 0);
    }
}
} // namespace bsx::lua::companions
