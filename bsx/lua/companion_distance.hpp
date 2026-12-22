// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "companion_capture.hpp"

namespace bsx::lua::companions {
// Private trial. All pointers below are local to the collection pass. The
// collector still owns its actor scope and takes its usual release branch.
struct DistanceTables {
    uintptr_t normal = 0, child = 0, status = 0, logout = 0;
    static constexpr uintptr_t logout_slot = 0x110;
    static constexpr uintptr_t entry_actor = 8, key = 0x60, parts = 0x68;
    static constexpr uintptr_t status_slot = 0x20, back = 8, row = 0x30, dead = 0x293, radius = 0x498;

    DistanceActor classify(uintptr_t vt) const noexcept {
        if (!vt) return DistanceActor::Unread;
        return vt == normal ? DistanceActor::Normal :
               vt == child ? DistanceActor::ChildOnly : DistanceActor::Other;
    }

    template<class Read>
    bool matches_logout(uintptr_t table, Read read) const noexcept {
        uintptr_t entry = 0;
        return table && logout && table <= UINTPTR_MAX - logout_slot &&
            read(table + logout_slot, entry) && entry == logout;
    }
    template<class Read>
    bool valid(Read read) const noexcept {
        return normal != child && status && status != normal && status != child &&
            matches_logout(normal, read) && matches_logout(child, read);
    }
};

// Shared server identity check only. Callers independently establish
// authority from a live effect or a freshly verified resident ticket.
template<class Id, class Read>
DistanceDecision server_hire_identity(const DistanceTables& tables, uintptr_t actor, const Id& trial,
                                      DistanceActor expected, DistanceActor& type, float& radius, Read read) noexcept {
    using D = DistanceTables;
    using Result = DistanceDecision;
    uintptr_t vt = 0, parts = 0, status = 0, member = 0, p = 0;
    uint32_t owner = 0, key = 0;
    uint64_t number = 0;
    uint16_t row = UINT16_MAX;
    uint8_t dead = 1;
    float value = 0;
    if (!actor || actor > UINTPTR_MAX - D::parts || !read(actor, vt) || !vt)
        return Result::Actor;
    // The base ServerActor table also uses DoLogout. Never admit an actor
    // just because it has this slot, or infer its type from the actor key.
    type = tables.classify(vt);
    if (type == DistanceActor::Other || tables.normal == tables.child) return Result::Type;
    if (expected == DistanceActor::Unread || expected == DistanceActor::Other)
        return Result::RequestType;
    if (type != expected) return Result::Changed;
    if (!tables.matches_logout(vt, read)) return Result::LogoutSlot;
    if (!read(actor + D::key, key) || key != trial.actor) return Result::Key;
    if (!read(actor + D::parts, parts) || !parts || parts > UINTPTR_MAX - layout::member_component)
        return Result::Parts;
    if (!read(parts + D::status_slot, status) || !status || status > UINTPTR_MAX - D::radius ||
        !tables.status || !read(status, p) || p != tables.status || !read(status + D::back, p) || p != actor)
        return Result::Status;
    if (!read(status + D::row, row) || row != trial.row) return Result::Row;
    if (!read(status + D::dead, dead) || dead) return Result::DeadFlag;
    if (!read(status + D::radius, value) || !(value > 0 && value <= 1000)) return Result::Radius;
    if (!read(parts + layout::member_component, member) || !member || member > UINTPTR_MAX - layout::member_number ||
        !read(member + D::back, p) || p != actor) return Result::Member;
    if (!read(member + layout::member_owner, owner) || owner != trial.owner) return Result::Owner;
    if (!read(member + layout::member_number, number) || number != trial.hire) return Result::Hire;
    if (!read(member + layout::member_owner, owner) || owner != trial.owner ||
        !read(member + layout::member_number, number) || number != trial.hire ||
        !read(parts + layout::member_component, p) || p != member ||
        !read(status + D::row, row) || row != trial.row || !read(status + D::dead, dead) || dead ||
        !read(parts + D::status_slot, p) || p != status || !read(actor + D::parts, p) || p != parts ||
        !read(actor + D::key, key) || key != trial.actor || !read(actor, p) || p != vt)
        return Result::Changed;
    radius = value;
    return Result::None;
}

template<class Read>
DistanceDecision distance_identity(const DistanceTables& tables, uintptr_t actor, const Capture::WheelTrial& trial,
                                   DistanceActor& type, float& radius, Read read) noexcept {
    return server_hire_identity(tables,actor,trial,trial.window.actor_type,type,radius,read);
}

// Read-only evidence for CheckMyLeaderDoFormation. The pass already holds
// the actor lock. Never resolve a target, take another lock or call an order.
struct FormationFrame {
    uintptr_t sp, bp, scope, status;
    static constexpr uintptr_t frame = 0x168, ret = 0x68, saved_actor = 0x48, local_scope = 0x78;
    static constexpr uintptr_t actor_lock = 8, retained = 8;
    static constexpr uintptr_t party = 0x108, first = 0x28, stride = 0x30, target = 0x28;
};

template<class Read>
bool formation_sample(const FormationFrame& f, uintptr_t after, const DistanceTables& tables,
                      const Capture::WheelTrial& t, CaptureRecord& r, Read read,
                      const FollowSites* owner_sites = nullptr) noexcept {
    using F = FormationFrame;
    using D = DistanceTables;
    const auto at = [&](uintptr_t p, uintptr_t offset, auto& value) {
        return p && p <= UINTPTR_MAX - offset && read(p + offset, value);
    };
    uintptr_t a = 0, p = 0, held = 0, parts = 0, party = 0;
    uint8_t retained = 0;
    if (!after || f.bp < F::local_scope || f.sp > UINTPTR_MAX - F::frame ||
        f.bp > UINTPTR_MAX - F::ret || f.sp + F::frame != f.bp + F::ret ||
        f.scope != f.bp - F::local_scope || !at(f.bp, F::ret, p) || p != after ||
        !at(f.bp, F::saved_actor, a) || !a || !at(f.status, 0, p) || p != tables.status ||
        !at(f.status, D::back, p) || p != a || !at(f.scope, F::retained, retained) || retained != 1 ||
        !at(f.scope, 0, held) || !held || !at(a, F::actor_lock, p) || held != p) return false;
    float radius = 0;
    DistanceActor type{};
    if (!at(a, D::parts, parts) || !at(parts, D::status_slot, p) || p != f.status ||
        !at(parts, F::party, party)) return false;
    if (owner_sites) {
        // Independent pass for the summoner. Never inspect a second actor
        // under the recruit's lock or infer the resolved leader from this.
        constexpr uintptr_t clan_slot = 0x110;
        uint32_t key = 0;
        uintptr_t clan = 0;
        if (!t.owner || !owner_sites->clan || !at(a, D::key, key) || key != t.owner || key == t.actor ||
            !at(parts, clan_slot, clan) || !at(clan, 0, p) || p != owner_sites->clan ||
            !at(clan, D::back, p) || p != a || !at(a, D::key, key) || key != t.owner) return false;
    } else if (distance_identity(tables, a, t, type, radius, read) != DistanceDecision::None) return false;
    r.formation_component = party != 0;
    r.formation_slots = 0;
    r.formation_key = 0;
    if (!party) return true;
    if (!at(party, D::back, p) || p != a) return false;
    for (unsigned i = 0; i < 3; ++i) {
        const auto off = F::first + F::stride * i;
        uint16_t slot = UINT16_MAX;
        if (!at(party, off, slot)) return false;
        if (slot == UINT16_MAX) continue;
        // The game stops on the first occupied slot even if its key is zero.
        if (!r.formation_slots && !at(party, off + F::target, r.formation_key)) return false;
        r.formation_slots |= static_cast<uint8_t>(1u << i);
    }
    return at(parts, F::party, p) && p == party && at(party, D::back, p) && p == a;
}

// Caller holds the capture lock. Return true only for newly queued evidence.
// A repeated deferral still needs every check, even when it emits no log.
template<class Read>
bool check_distance(Capture& c, const DistanceTables& tables, uintptr_t entry, uint64_t now,
                    uint64_t game_ms, uint32_t thread, uintptr_t& result, Read read) noexcept {
    using D = DistanceTables;
    auto& t = c.trial;
    auto& w = t.window;
    const auto al = static_cast<uint8_t>(result);
    if (al > 1 || !thread || c.loading || now >= c.log_until || now >= c.roster_until ||
        !t.tick || !t.owner || !valid_number(t.hire) || !t.actor || t.actor == t.owner ||
        t.row == UINT16_MAX || !w.applied || now < w.applied || w.closed ||
        t.owner != c.watch_owner || c.watch_count != 1 || c.watched[0].number != t.hire ||
        c.watched[0].actor != t.actor || !entry || entry > UINTPTR_MAX - D::entry_actor) return false;
    uintptr_t actor = 0, again = 0;
    uint32_t key = 0;
    if (!read(entry + D::entry_actor, actor) || !actor || actor > UINTPTR_MAX - D::key ||
        !read(actor + D::key, key) || key != t.actor) return false;
    float radius = 0;
    using Result = DistanceDecision;
    DistanceActor type{};
    auto decision = now >= c.watched[0].verified_until ? Result::Stale :
        distance_identity(tables, actor, t, type, radius, read);
    if (decision == Result::None && (!read(entry + D::entry_actor, again) || again != actor))
        decision = Result::Changed;
    const bool clock_ok = w.started_game && game_ms >= w.started_game && game_ms >= w.last_game;
    if (decision == Result::None && !clock_ok) decision = Result::Clock;
    const bool verified = decision == Result::None;
    const bool active = w.active(now, game_ms);
    if (clock_ok) w.last_game = game_ms;
    if (!verified || !active) w.closed = true;
    if (verified) decision = !active ? Result::Elapsed : al ? Result::Deferred : Result::Inside;
    if (c.size == Capture::capacity) return false;
    // Only the boolean result consumed by TEST AL, AL. Never skip a call,
    // modify a stored threshold or redirect control flow out of the scope.
    if (decision == Result::Deferred) result &= ~uintptr_t{0xff};
    const auto bit = static_cast<uint8_t>(verified ? 1u << static_cast<unsigned>(decision) : 1u);
    // One deferral sample per 30 seconds of game time, even on a long summon.
    if (decision == Result::Deferred) {
        const auto interval = static_cast<uint16_t>((game_ms - w.started_game) / 30000);
        if ((w.reported & bit) && interval == w.deferred_interval) return false;
        w.deferred_interval = interval;
    } else if (w.reported & bit) return false;
    w.reported |= bit;
    CaptureRecord record{};
    record.kind = CaptureKind::SupportDistance;
    record.tick = now;
    record.call.owner = t.owner;
    record.call.thread = thread;
    record.actors[0] = key;
    record.numbers[0] = t.hire;
    record.wheel_tick = t.tick;
    record.distance_radius = radius;
    record.distance_decision = decision;
    record.distance_actor = type;
    record.distance_result = al;
    record.distance_elapsed_ms = now - w.applied;
    record.distance_duration_ms = SupportWindow::duration(w.request);
    if (clock_ok) record.distance_game_ms = game_ms - w.started_game;
    c.append(record);
    return true;
}
} // namespace bsx::lua::companions
