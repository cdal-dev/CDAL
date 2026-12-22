// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "companion_capture.hpp"
#include <cmath>
#include <cstddef>

namespace bsx::lua::companions::walk {
// These are keys and a node ordinal in the verified game data. They are
// independent of CDAL IDs. Match the entire dispatch, including the state.
// WaitPackage.InitLogic.OnFirstUpdate[49] runs only without top aggro.
inline constexpr AiAction idle{{0xa17a8f3e, 0x5337ed67, 0xe394fff6, 0x05ab621b, 49}};
// Main_FailFindPathPackage.InitLogic.OnFirstUpdate[0]. A server
// selection immediately after our transition can authorize recovery
// only. The client must still be in the matching package at dispatch.
inline constexpr AiAction failed_path{{0xa17a8f3e, 0x667d4d66, 0xe394fff6, 0x05ab621b, 0}};
inline constexpr uint32_t sudden_stop = 0x6099327b, failed_wait = 0xd754be5e, wait_state = 0x866c7489;
// CommonSplineMovePackage.CheckPath.OnFirstUpdate. Only a recent
// submission can claim this selection. Every subsequent selection revokes it.
inline constexpr AiAction check_path{{0xa17a8f3e, 0xba7da7c7, 0x5eaec590, 0x05ab621b, 8}};
inline constexpr AiAction wait_exit{{idle.words[0], idle.words[1], 0, 0xb3d65780, 0}};
inline constexpr AiAction set_wait_exit{{idle.words[0], 0x9906b543, 0, 0xb3d65780, 0}};
inline constexpr AiAction spline_exit{{idle.words[0], check_path.words[1], 0, 0xb3d65780, 2}};
inline constexpr uint32_t starting_state = 0xa178304d; // MovePathStart
inline constexpr uint32_t moving_state = 0xcc8bf58c; // MovePath
enum class Pace : uint32_t { Walk = 2, Jog = 3, Run = 4, Sprint = 5 };
inline constexpr uint32_t walk_key = 0x716c4a4a, jog_key = 0xae076887;
inline constexpr uint32_t destination_event = 0x0409b248; // OnEvadeBlockedArea
inline constexpr uint16_t destination_index = 232; // checked against the game event table
inline constexpr uint32_t pilot_definition = 661; // Luke, in addition to the full live hire match.

struct Identity {
    uint64_t world = 0, wheel = 0, hire = 0;
    uint32_t owner = 0, actor = 0, uid = 0;
    uint16_t row = UINT16_MAX;

    bool operator==(const Identity& b) const noexcept {
        return world == b.world && wheel == b.wheel && hire == b.hire && owner == b.owner &&
            actor == b.actor && uid == b.uid && row == b.row;
    }
    explicit operator bool() const noexcept {
        return world && wheel && valid_number(hire) && owner && owner != UINT32_MAX &&
            actor && actor != UINT32_MAX && actor != owner && uid && uid != UINT32_MAX && row != UINT16_MAX;
    }
};

// Call under the capture lock. No request or action log can authorize a move.
// Require the still-active wheel trial, including both halves of the timer.
inline Identity current(const Capture& c, uint64_t world, uint64_t now, const char** why = nullptr) noexcept {
    const auto unavailable = [why](const char* reason) {
        if (why) *why = reason;
        return Identity{};
    };
    const auto& t = c.trial;
    const auto& w = t.window;
    const Identity id{world, t.tick, t.hire, t.owner, t.actor, w.request.uid, t.row};
    if (c.loading || now < t.tick || now >= c.log_until || now >= c.roster_until)
        return unavailable("poll");
    if (c.watch_count != 1 || c.watch_owner != id.owner || c.watched[0].actor != id.actor ||
        c.watched[0].number != id.hire || now >= c.watched[0].verified_until)
        return unavailable("verification");
    if (w.closed) return unavailable("closed");
    if (!t.timer_seen || !w.applied) return unavailable("timer");
    if (!id || w.request.actor_a != id.actor || w.request.actor_b != id.actor)
        return unavailable("identity");
    if (w.actor_type != DistanceActor::ChildOnly) return unavailable("server-type");
    if (!w.active(now, w.last_game)) return unavailable("time");
    return id;
}

inline bool pilot(const Snapshot& s, const RosterDetails& details, uint64_t hire) noexcept {
    const auto& support = details.support;
    if (!s.owner_key || !s.count || s.count > BSX_COMPANIONS_MAX || !valid_number(hire) ||
        s.active_count || s.called_count || !details.called.known || !support.known ||
        support.count != 1 || support.numbers[0] != hire || details.operations.count != s.count) return false;
    const auto* entry = find(s, hire);
    if (!entry || !entry->membership_known || entry->accompanying || entry->active_actor_key ||
        entry->character_key != pilot_definition || entry->occupation_mask != 0x22 ||
        entry->summon_tag != UINT16_MAX) return false;
    const auto op = details.operations.at(static_cast<uint32_t>(entry - s.entries));
    return op.known && op.node == UINT16_MAX;
}

inline bool roster(const Identity& id, const Snapshot& s, const RosterDetails& details) noexcept {
    if (!id || s.owner_key != id.owner || !pilot(s, details, id.hire)) return false;
    const auto* entry = find(s, id.hire);
    if (!entry || !entry->actor_verified || entry->actor_key != id.actor || entry->character_row != id.row)
        return false;
    for (uint32_t i = 0; i < s.count; ++i) {
        const auto& e = s.entries[i];
        if (&e != entry && (e.actor_key == id.actor || e.mercenary_no == id.hire)) return false;
    }
    return true;
}

// CheckPath node 8 is conditional. Track the preceding destination
// transition independently of the pace lookup, which may finish first.
// One contiguous sequence on the same actor can arm one approach.
struct DestinationStart {
    static constexpr uint64_t window = 350;
    Identity id{};
    uint64_t issued = 0, serial = 0;
    unsigned index = 0;
    bool leaving_spline = false, spline_left = false;
    bool observe(const Identity& current_id, uint64_t now, uint64_t next, const AiAction& action) noexcept {
        constexpr AiAction chain[]{wait_exit, set_wait_exit, idle, wait_exit};
        if (!id) return false;
        if (!(current_id == id) || now < issued || now-issued > window || !next || next != serial+1 ||
            index >= sizeof(chain)/sizeof(chain[0])) {
            *this = {};
            return false;
        }
        serial = next;
        if (leaving_spline) {
            leaving_spline = false;
            if (action == spline_exit) {
                spline_left = true;
                return false;
            }
        }
        // A live redirect leaves the spline instead of leaving Wait.
        // Only a request made during verified movement can take this
        // branch. Keep the SetWait exit, idle and last Wait exit exact.
        if (spline_left && index == 0 && action == set_wait_exit) ++index;
        if (!(action == chain[index])) {
            *this = {};
            return false;
        }
        if (++index < sizeof(chain)/sizeof(chain[0])) return false;
        *this = {};
        return true;
    }
};

struct Signal {
    Identity id{};
    uint64_t serial = 0, tick = 0, game_ms = 0;
    static constexpr uint64_t freshness = DestinationStart::window;
    static constexpr uint64_t quiet_end = 20000;
    bool moving = false, transition = false, redirected = false;
    uint64_t failed_start = 0;
    bool standing = false, landing = false;
    static constexpr uint64_t failure_window = 6000, standing_window = 2150, landing_window = 6000;
    // Reserve more time on the server clock than the longest allowed
    // overlap. Never substitute the frame thread's clock for server time.
    static constexpr uint64_t max_stride = 9000, reserve = 15000;

    static Signal from(const Capture& c, uint64_t world, uint64_t now, uint64_t clock,
                       uint64_t serial, uint32_t actor, const AiAction& action,
                       DestinationStart* start = nullptr, const Signal* previous = nullptr) noexcept {
        const auto id = current(c, world, now);
        const auto& w = c.trial.window;
        const bool from_spline = start && start->spline_left;
        const bool transition = start && start->observe(id.actor == actor ? id : Identity{}, now, serial, action);
        const bool path = transition || action == check_path;
        uint64_t failed = 0;
        if (action == failed_path && previous && previous->id == id && previous->serial &&
            previous->serial+1 == serial && now >= previous->tick && clock >= previous->game_ms) {
            if (previous->moving && previous->transition && now-previous->tick <= freshness)
                failed = previous->tick;
            else if (previous->failed_start && now >= previous->failed_start &&
                     now-previous->failed_start <= failure_window)
                failed = previous->failed_start; // repeated failure never renews the window
        }
        const auto margin = quiet_end + (path || failed ? reserve : 0);
        if (!id || id.actor != actor || !serial || (!path && !failed && !(action == idle)) || !w.active(now, clock) ||
            SupportWindow::duration(w.request) <= margin ||
            clock - w.started_game >= SupportWindow::duration(w.request) - margin) return {};
        return {id, serial, now, clock, path, transition, transition && from_spline, failed};
    }

    bool valid(const Capture& c, uint64_t world, uint64_t now, uint64_t latest) const noexcept {
        if (failed_start && (moving || standing || tick < failed_start || now < failed_start ||
                            now-failed_start > failure_window)) return false;
        if ((standing && moving) || (landing && !standing)) return false;
        const auto limit = moving ? max_stride : failed_start ? failure_window :
            landing ? landing_window : standing ? standing_window : freshness;
        if (!id || serial != latest || !serial || now < tick || now - tick > limit ||
            !(id == current(c, world, now))) return false;
        const auto& w = c.trial.window;
        const auto duration = SupportWindow::duration(w.request);
        const auto margin = quiet_end + (moving || standing || failed_start ? reserve : 0);
        return duration > margin && game_ms >= w.started_game && w.last_game >= w.started_game &&
            game_ms - w.started_game < duration - margin && w.last_game - w.started_game < duration - quiet_end;
    }
};

// Stack storage for the game's own constructor. Preserve the default scale,
// rotation, reference frame and every other field. No resource-owning fields
// are supplied. Slot 51 copies this event before returning.
struct EventKey { uint32_t index = UINT16_MAX, hash = destination_event, tail = UINT32_MAX; };
struct Point { float x = 0, y = 0, z = 0; };

// One private destination. Only the expected server transitions may
// intervene between the frame and construction of this path. All access
// is under the capture lock. A lost selection creates a serial gap.
struct PaceTicket {
    Identity id{};
    uint64_t issued = 0, serial = 0;
    Point target{};
    Pace pace = Pace::Walk;
    unsigned transitions = 0;
    const char* status = "none";
    bool pending = false;

    void cancel(const char* reason) noexcept { pending = false; status = reason; }
    void observe(uint64_t next, const AiAction& action) noexcept {
        if (!pending) return;
        if (next != serial+1 || ++transitions > 6 ||
            !(action == wait_exit || action == set_wait_exit || action == spline_exit ||
              action == idle || action == check_path)) cancel("selection");
        else serial = next;
    }
};
struct alignas(8) Event {
    EventKey key{};
    uint16_t resolved = UINT16_MAX;
    uint16_t pad = 0;
    uint64_t count = 0;
    uint32_t source = 0, other = 0, parent = 0;
    float scale[3]{}, rotation[4]{};
    Point point{};
    uint8_t has_point = 0;
    uint8_t rest[0xb8 - 0x4d]{};

    bool prepare(const EventKey& expected, uint32_t owner, Point goal) noexcept {
        if (!owner || owner == UINT32_MAX || expected.hash != destination_event ||
            key.hash != expected.hash || key.tail != expected.tail || resolved != destination_index ||
            count != 1 || parent || other || has_point ||
            scale[0] != 1 || scale[1] != 1 || scale[2] != 1 ||
            rotation[0] || rotation[1] || rotation[2] || rotation[3] != 1 ||
            !std::isfinite(goal.x) || !std::isfinite(goal.y) || !std::isfinite(goal.z)) return false;
        source = owner;
        point = goal;
        has_point = 1;
        return true;
    }
};
static_assert(sizeof(EventKey) == 12 && sizeof(Event) == 0xb8 && offsetof(Event, resolved) == 0xc &&
              offsetof(Event, source) == 0x18 && offsetof(Event, parent) == 0x20 &&
              offsetof(Event, point) == 0x40 && offsetof(Event, has_point) == 0x4c);
} // namespace bsx::lua::companions::walk
