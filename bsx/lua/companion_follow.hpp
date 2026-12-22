// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstdint>
#include <string>

namespace bsx::lua::companions {
// These counters describe one paired summon. Only scalars leave the callbacks.
// The chart condition convention is 0 for pass, 1 for fail, 2 for indeterminate.
// The virtual actor predicate itself returns an ordinary bool.
enum class FollowCheck : uint8_t { Role, Formation, Resolved, Leader, Accompany, Order };
struct FollowPath {
    uint32_t argument = UINT32_MAX, parent = UINT32_MAX, outer = UINT32_MAX;
    uint16_t operation = 0, outer_operation = 0;
};
struct FollowSites {
    uintptr_t dispatch = 0, and_return = 0, or_return = 0, not_return = 0;
    uintptr_t user = 0, clan = 0;
    uintptr_t client_ai = 0, client_user = 0;
};
struct FollowTally {
    uint16_t pass = 0, fail = 0, other = 0;
    void note(uint8_t raw) noexcept {
        auto& count = raw == 0 ? pass : raw == 1 ? fail : other;
        if (count < UINT16_MAX) ++count;
    }
    std::string text() const {
        return std::to_string(pass) + "/" + std::to_string(fail) + "/" + std::to_string(other);
    }
};
struct FollowCounts {
    FollowTally role, member597, exclude235, role317, formation, leader597, accompany, order;
    FollowTally receiver_owner, receiver_other, receiver_user;
    uint16_t resolved_owner = 0, resolved_user = 0, resolved_other = 0, user_without_ai = 0;
    uint32_t last_resolved = 0;
    uint32_t last_receiver = 0;
    uint16_t unmatched_dispatch = 0;

    void note(FollowCheck k, const FollowPath& p, uint8_t result) noexcept {
        switch (k) {
        case FollowCheck::Role:
            role.note(result);
            if (p.argument == 1 && p.operation == 304 && p.parent == 597) member597.note(result);
            if (p.argument == 3 && p.operation == 306 && p.parent == 235) exclude235.note(result);
            if (p.argument == 1 && p.operation == 304 && p.parent == 317 &&
                p.outer_operation == 305 && p.outer == 377) role317.note(result);
            break;
        case FollowCheck::Formation:
            formation.note(result);
            if (p.argument == 0 && p.operation == 304 && p.parent == 597) leader597.note(result);
            break;
        case FollowCheck::Accompany: accompany.note(result); break;
        case FollowCheck::Order: order.note(result); break;
        case FollowCheck::Resolved: case FollowCheck::Leader: break;
        }
    }
    void resolved(uint32_t key, uint32_t owner, bool user, bool has_ai) noexcept {
        if (!key || key == UINT32_MAX || !owner) return;
        const auto increment = [](uint16_t& count) { if (count < UINT16_MAX) ++count; };
        last_resolved = key;
        increment(key == owner ? resolved_owner : resolved_other);
        if (key == owner && user) {
            increment(resolved_user);
            if (!has_ai) increment(user_without_ai);
        }
    }
    void receiver(uint32_t key, uint32_t owner, bool user, uint8_t raw) noexcept {
        if (!key || key == UINT32_MAX || !owner || raw > 1) return;
        last_receiver = key;
        (key == owner ? receiver_owner : receiver_other).note(raw ^ 1);
        if (user && key == owner) receiver_user.note(raw ^ 1);
    }
    std::string fields(const std::string& p) const {
        return p + "role=" + role.text() + p + "role597=" + member597.text() +
            p + "role235=" + exclude235.text() + p + "role317in377=" + role317.text() +
            p + "formation=" + formation.text() + p + "leader597=" + leader597.text() +
            p + "accompany=" + accompany.text() + p + "order_check=" + order.text() +
            p + "owner_virtual=" + receiver_owner.text() + p + "owner_user_virtual=" + receiver_user.text() +
            p + "other_virtual=" + receiver_other.text() + p + "last_receiver=" + std::to_string(last_receiver) +
            p + "resolved_owner=" + std::to_string(resolved_owner) + p + "resolved_user=" + std::to_string(resolved_user) +
            p + "resolved_other=" + std::to_string(resolved_other) + p + "last_resolved=" + std::to_string(last_resolved) +
            p + "user_without_ai=" + std::to_string(user_without_ai) +
            p + "unmatched_dispatch=" + std::to_string(unmatched_dispatch);
    }
};

struct FollowStats : FollowCounts {
    bool enabled = false;
    FollowCounts client{};
    uint8_t owner_mask = 0;
    bool owner_sample = false, owner_party = false;
    uint32_t owner_target = 0;
    uint64_t owner_tick = 0;

    std::string text() const {
        if (!enabled) return {};
        std::string out = fields(" ") + client.fields(" client_");
        if (owner_sample)
            out += " owner_party=" + std::to_string(owner_party) + " owner_mask=" + std::to_string(owner_mask) +
                   " owner_target=" + std::to_string(owner_target) + " owner_tick=" + std::to_string(owner_tick);
        return out;
    }
};

// Only the passive condition probes accept client AI. The action and
// removal probes still require the server slot. Both condition handles
// must point back to the component that owns the matching actor.
enum class FollowSide : uint8_t { Unknown, Client, Server };
template<class Read>
FollowSide follow_subject(uintptr_t context, uint32_t target, const FollowSites& sites,
                          uintptr_t server_slot, Read read) noexcept {
    constexpr uintptr_t handle = 0x68, owner = 8, key = 0x60, parts = 0x68, ai = 0x58;
    const auto at = [&](uintptr_t p, uintptr_t offset, auto& value) {
        return p && p <= UINTPTR_MAX - offset && read(p + offset, value);
    };
    uintptr_t h = 0, back = 0, table = 0, actor = 0, components = 0;
    uint32_t id = 0;
    if (!target || target == UINT32_MAX || !at(context, handle, h) || !at(h, 0, back) || back != context ||
        !at(context, owner, actor) || !at(actor, key, id) || id != target ||
        !at(context, 0, table) || !table || !at(actor, parts, components) ||
        !at(components, ai, back) || back != context) return FollowSide::Unknown;
    if (table == sites.client_ai) return FollowSide::Client;
    return server_slot && at(table, 66 * sizeof(uintptr_t), back) && back == server_slot ?
        FollowSide::Server : FollowSide::Unknown;
}

// The caller is the game's condition evaluator. Its 5th argument is a chart
// operand index. Only recognize parents whose exact call returns also match.
template<class Read>
bool follow_path(const FollowSites& sites, uintptr_t sp, uintptr_t bottom, uintptr_t top,
                 FollowCheck k, FollowPath& out, Read read) noexcept {
    constexpr uintptr_t evaluator_ret = 0x80, operand = 0xa8;
    const auto frame = k == FollowCheck::Role ? 0x78u : k == FollowCheck::Accompany ? 0x28u :
                       k == FollowCheck::Order ? 0xb8u : 0xa8u;
    if (!sites.dispatch || sp < bottom || sp >= top || top - sp <= frame || (sp & 7)) return false;
    const auto at = [&](uintptr_t p, uintptr_t offset, auto& value) {
        return p >= bottom && p < top && top - p >= offset + sizeof value && read(p + offset, value);
    };
    uintptr_t entry = sp + frame, pc = 0;
    out = {};
    if (!at(entry, 0, pc) || pc != sites.dispatch || !at(entry, operand, out.argument) ||
        out.argument == UINT32_MAX) return false;
    for (unsigned depth = 0; depth < 2; ++depth) {
        if (!at(entry, evaluator_ret, pc) || !pc) break;
        const uint16_t op = pc == sites.and_return ? 304 : pc == sites.or_return ? 305 :
                            pc == sites.not_return ? 306 : 0;
        const auto next = op == 305 ? 0xd0u : 0xc0u;
        uint32_t arg = UINT32_MAX;
        if (!op || !at(entry, next, pc) || pc != sites.dispatch ||
            !at(entry, next + operand, arg) || arg == UINT32_MAX) break;
        if (depth == 0) { out.operation = op; out.parent = arg; }
        else { out.outer_operation = op; out.outer = arg; }
        entry += next;
    }
    return true;
}

// The game already resolved and locked this actor. At the early site RBX
// can be null. Count that case only on a verified server user whose own AI
// slot is also empty. The later virtual call requires both AI backlinks.
template<class Read>
bool follow_receiver(uintptr_t ai, uintptr_t held, const FollowSites& sites, uint32_t& key,
                     bool& user, Read read, bool early = false, FollowSide side = FollowSide::Server) noexcept {
    constexpr uintptr_t owner = 8, actor_key = 0x60, components = 0x68, ai_slot = 0x58;
    const auto at = [&](uintptr_t p, uintptr_t offset, auto& value) {
        return p && p <= UINTPTR_MAX - offset && read(p + offset, value);
    };
    uintptr_t vt = 0, back = 0, parts = 0;
    uint32_t again = 0;
    const auto user_table = side == FollowSide::Client ? sites.client_user : sites.user;
    if (side == FollowSide::Unknown || !held || !at(held, 0, vt) || !vt ||
        (ai ? (!at(ai, owner, back) || back != held) : (!early || vt != user_table)) ||
        !at(held, actor_key, key) || !key || key == UINT32_MAX || !at(held, components, parts) ||
        !at(parts, ai_slot, back) || back != ai || !at(held, 0, back) || back != vt ||
        !at(held, actor_key, again) || again != key) return false;
    user = vt == user_table;
    return true;
}
} // namespace bsx::lua::companions
