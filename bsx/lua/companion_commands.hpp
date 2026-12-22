// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "companion_capture.hpp"

namespace bsx::lua::companions {
// Scalar inputs only. The consumer must recheck the owner, hire, assignment
// and world on its own thread before requesting an operation.
struct Request {
    uint64_t epoch, requester, number, started;
    uint32_t owner, actor, command, assignment;
    uint16_t row;
    uint8_t expected_type;
};

struct Orders {
    uint8_t standby = 0, follow = 0;
    bool known() const noexcept { return standby != follow; }
};

// A single temporary companion per runtime. A pre-existing follower or a
// member acquired by a different script must never be released by this API.
struct Session {
    uint32_t next = 0, ticket = 0, status = 0;
    uint64_t sequence = 0;
    Request last{};
    Request joined{};
    static constexpr uint64_t timeout_ms = 3000;

    void invalidate() noexcept {
        ticket = status = 0;
        last = joined = {};
    }

    // A definition can be re-used by the native spawn path. A changed
    // actor during a join must never give this caller control over it.
    enum class Membership { Missing, Waiting, Same, Conflict };
    Membership confirm(const Snapshot& s, const Entry& e) const noexcept {
        if (s.active_count > BSX_COMPANIONS_ACTIVE_MAX) return Membership::Conflict;
        const bsx_companion_member_v1* row = nullptr;
        for (uint32_t i = 0; i < s.active_count; ++i) {
            const auto& m = s.active[i];
            if (m.mercenary_no != last.number && m.character_row != last.row &&
                (!last.actor || m.actor_key != last.actor)) continue;
            if (row || m.mercenary_no != last.number || m.character_row != last.row)
                return Membership::Conflict;
            row = &m;
        }
        if (!e.accompanying) return row || e.active_actor_key ? Membership::Waiting : Membership::Missing;
        if (last.command == BSX_COMPANION_RELEASE) return Membership::Waiting;
        if ((e.actor_key && e.actor_key != last.actor) ||
            (e.active_actor_key && e.active_actor_key != last.actor) ||
            (row && row->actor_key && row->actor_key != last.actor)) return Membership::Conflict;
        if (!row || !e.actor_key || !e.active_actor_key || !row->actor_key || row->fixed || e.fixed ||
            e.accompany_type != last.expected_type || row->accompany_type != last.expected_type)
            return Membership::Waiting;
        return Membership::Same;
    }

    void observe(const Snapshot& s, uint64_t epoch, uint64_t now) noexcept {
        if (!ticket) return;
        if (epoch != last.epoch || s.owner_key != last.owner) { invalidate(); return; }
        if (status == BSX_COMPANION_PENDING && now - last.started >= timeout_ms)
            status = BSX_COMPANION_EXPIRED;
        if (s.sequence <= sequence) return;
        sequence = s.sequence;
        const auto* e = find(s, last.number);
        if (!e || !e->membership_known) return; // lost sight of the hire is not release
        if (e->character_row != last.row) { invalidate(); return; }
        const auto membership = confirm(s, *e);
        if (membership == Membership::Conflict) { invalidate(); return; }
        if (membership == Membership::Waiting) return;
        if (membership == Membership::Missing) joined = {};
        if (status == BSX_COMPANION_RELEASED_UNCONFIRMED && membership == Membership::Missing &&
            now - last.started < timeout_ms && e->assignment_known && e->assignment == last.assignment)
            status = BSX_COMPANION_OBSERVED;
        if (status != BSX_COMPANION_PENDING) return;
        if (last.command == BSX_COMPANION_RELEASE) {
            if (membership != Membership::Missing) return;
            if (!e->assignment_known || e->assignment != last.assignment) {
                status = BSX_COMPANION_RELEASED_UNCONFIRMED;
                return;
            }
        } else {
            if (membership != Membership::Same) return;
            if (last.command == BSX_COMPANION_JOIN) joined = last;
        }
        status = BSX_COMPANION_OBSERVED;
    }

    template<class Send>
    const char* submit(const Snapshot& s, const Entry& e, uint32_t command, uint64_t requester,
                       uint64_t epoch, uint64_t now, Orders orders, Send send) {
        observe(s, epoch, now);
        if (command < BSX_COMPANION_JOIN || command > BSX_COMPANION_RELEASE) return "invalid companion command";
        if (!requester || !s.owner_key || !valid_number(e.mercenary_no) || !e.membership_known ||
            e.character_row == UINT16_MAX) return "companion identity or membership unavailable";
        if (status == BSX_COMPANION_PENDING) return "companion request pending";
        if (e.fixed) return "companion order is fixed";
        if (command == BSX_COMPANION_JOIN) {
            if (joined.number || e.accompanying) return "already accompanying or a temporary hire is active";
            if (!orders.known()) return "native order mapping unavailable";
            if (!e.actor_verified || !e.actor_key) return "join requires a live owned actor";
            if (!e.character_key) return "character definition unavailable";
            if (s.called_count) return "join could clear called mercenaries";
            // Bit 5 remained set on Oongka throughout the observed cycle.
            // An independent assignment and eligibility check is still mandatory.
            constexpr uint8_t observed_flag = 1u << 5;
            if ((e.occupation_mask & ~observed_flag) || !e.assignment_known || !e.eligible)
                return "camp role busy or recruit eligibility unverified";
        } else {
            if (!e.accompanying || joined.number != e.mercenary_no || joined.requester != requester ||
                joined.row != e.character_row || joined.owner != s.owner_key || joined.epoch != epoch)
                return "not this caller's temporary companion";
            if (command != BSX_COMPANION_RELEASE && (!orders.known() || !e.actor_verified))
                return "native order mapping or actor unavailable";
        }
        // Add compares resolved definition keys. Remove uses a character row.
        for (uint32_t i = 0; i < s.count; ++i)
            if (s.entries[i].mercenary_no != e.mercenary_no &&
                (s.entries[i].character_row == e.character_row || (command == BSX_COMPANION_JOIN &&
                (!s.entries[i].character_key || s.entries[i].character_key == e.character_key))))
                return "ambiguous character definition";
        for (uint32_t i = 0; i < s.active_count; ++i)
            if (s.active[i].character_row == e.character_row && s.active[i].mercenary_no != e.mercenary_no)
                return "conflicting companion entry";
        const uint8_t order = command == BSX_COMPANION_STANDBY ? orders.standby : orders.follow;
        if ((command == BSX_COMPANION_STANDBY || command == BSX_COMPANION_FOLLOW) && e.accompany_type == order)
            return "already in requested order";
        const Request request{epoch, requester, e.mercenary_no, now, s.owner_key, e.actor_key, command,
            command == BSX_COMPANION_JOIN ? e.assignment : joined.assignment, e.character_row, order};
        if (const char* reason = send(request)) return reason;
        last = request;
        sequence = s.sequence;
        status = BSX_COMPANION_PENDING;
        if (++next == 0) ++next;
        ticket = next;
        return nullptr;
    }
};
} // namespace bsx::lua::companions
