// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "companion_trail.hpp"
#include "companion_distance.hpp"

// Local, opt-in trial. A scheduled actor is never a timer-backed summon.
// Normal travel uses position events. A separate single-use handoff can
// catch up that same resident on a recent grounded section of the trail.
namespace bsx::lua::companions::camp {
namespace w = walk;

struct Resident {
    uint64_t world = 0, hire = 0;
    uint32_t owner = 0, actor = 0;
    uint16_t row = UINT16_MAX;
    explicit operator bool() const noexcept {
        return world && valid_number(hire) && owner && owner != UINT32_MAX && actor &&
            actor != UINT32_MAX && actor != owner && row != UINT16_MAX;
    }
    bool operator==(const Resident& b) const noexcept {
        return world == b.world && hire == b.hire && owner == b.owner && actor == b.actor && row == b.row;
    }
};

// A roster match can route a wheel gesture to FRAME, but never move anyone.
// In particular no fallback to another hire by definition or display name.
inline Resident candidate(const Snapshot& s, const RosterDetails& d, uint64_t world, bool scoped) noexcept {
    if (!world || !d.support.known || d.support.count != 1) return {};
    const auto hire = d.support.numbers[0];
    if (!w::pilot(s, d, hire)) return {};
    const auto* entry = find(s, hire);
    if (!entry || !entry->actor_key || (scoped && !entry->actor_verified)) return {};
    for (uint32_t i = 0; i < s.count; ++i) {
        const auto& other = s.entries[i];
        if (&other != entry && (other.actor_key == entry->actor_key ||
            other.active_actor_key == entry->actor_key || other.mercenary_no == hire)) return {};
    }
    return {world, hire, s.owner_key, entry->actor_key, entry->character_row};
}

struct Ticket {
    Resident id{};
    uint64_t tick = 0, revision = 0;
};

// A resident finishing a requested destination can immediately start
// its own spline. In the observed return sequence there is no SetWait
// exit between the spline exit and the idle. Missing calls, competing
// choices or a different actor invalidate this evidence.
struct Departure {
    uint64_t first = 0, last = 0, serial = 0;
    uint32_t thread = 0, index = 0;
    bool set_wait = false;
    void observe(const AiAction& action, uint64_t now, uint64_t seq, uint32_t tid) noexcept {
        constexpr AiAction steps[]{w::spline_exit, w::idle, w::wait_exit, w::check_path};
        if (action == steps[0]) {
            *this = {now,now,seq,tid,1};
        } else if (index && index < 4 && now >= last && now-first <= 350 && thread == tid &&
                   seq == serial+1) {
            last = now;
            serial = seq;
            if (index == 1 && !set_wait && action == w::set_wait_exit) set_wait = true;
            else if (action == steps[index]) ++index;
            else *this = {};
        } else *this = {};
    }
    bool fresh(uint64_t sent, uint64_t now, uint64_t seq) const noexcept {
        return !set_wait && index == 4 && thread && serial && serial == seq && sent && first > sent &&
            now >= last && now-last <= 8000;
    }
    // A pin can restart and finish at the same endpoint between two
    // frames. Only the exact five decisions after our last pin count.
    bool completed_pin(uint64_t pin, uint64_t before, uint64_t now, uint64_t seq) const noexcept {
        return pin && set_wait && index == 4 && thread && serial && serial == seq &&
            serial > before && serial-before == 5 && first >= pin && last-pin <= 350 &&
            now >= last && now-pin >= 900 && now-pin <= 1350;
    }
};

// A failed extension can strand a resident in FindActivity. Track the
// observed sequence on this ticket, never an arbitrary idle or a delay.
struct Recovery {
    enum class Phase : uint8_t { Off, Start, OnRoute, Departing, Failure, Leaving, Idle, Choosing, Greeting };
    Phase phase = Phase::Off;
    uint64_t issued = 0, serial = 0, last = 0, ticket = 0;
    uint32_t thread = 0, step = 0;
    uint64_t departure = 0;
    static constexpr uint32_t find_activity = 0x0cbf6066;
    static constexpr AiAction failed_exit{{w::idle.words[0],w::failed_path.words[1],0,0xb3d65780,0}};
    static constexpr AiAction hello{{w::idle.words[0],0xea57d1f4,0x13503152,0x05ab621b,0}};
    static constexpr AiAction hello_exit{{w::idle.words[0],0xea57d1f4,0,0xb3d65780,0}};

    void arm(uint64_t request, uint64_t now, uint64_t seq) noexcept {
        *this = {Phase::Start,now,seq,now,request};
    }
    void observe(const AiAction& a, uint64_t now, uint64_t seq, uint32_t tid) noexcept {
        if (phase == Phase::Off) return;
        if (!tid || (thread && tid != thread) || seq != serial+1 || now < last || now-issued > 30000) {
            *this = {};
            return;
        }
        thread = tid;
        serial = seq;
        const auto elapsed = now-last;
        last = now;
        switch (phase) {
        case Phase::Start: {
            constexpr AiAction steps[]{w::spline_exit,w::set_wait_exit,w::idle,w::wait_exit,w::failed_path};
            if (now-issued > 350 || step >= 5) break;
            if (step == 4 && a == w::check_path) {
                phase = Phase::OnRoute;
                return;
            }
            if (!(a == steps[step])) break;
            if (++step == 5) phase = Phase::Failure;
            return;
        }
        // An accepted extension may reach MoveEnd, then fail while the
        // schedule tries to move away. That second path has no SetWait.
        case Phase::OnRoute:
            if (!(a == w::spline_exit)) break;
            phase = Phase::Departing;
            departure = now;
            step = 0;
            return;
        case Phase::Departing: {
            constexpr AiAction steps[]{w::idle,w::wait_exit,w::failed_path};
            if (now-departure > 350 || step >= 3 || !(a == steps[step])) break;
            if (++step == 3) phase = Phase::Failure;
            return;
        }
        case Phase::Failure:
            if (a == w::failed_path) return;
            if (a == failed_exit) { phase = Phase::Leaving; return; }
            break;
        case Phase::Leaving:
            if (a == w::idle && elapsed <= 350) { phase = Phase::Idle; return; }
            break;
        case Phase::Idle:
            if (a == w::idle) return;
            if (a == w::wait_exit) { phase = Phase::Choosing; return; }
            break;
        case Phase::Choosing:
            if (elapsed > 500) break;
            if (a == w::failed_path) { phase = Phase::Failure; return; }
            if (a == hello) { phase = Phase::Greeting; return; }
            break;
        case Phase::Greeting:
            if (a == hello_exit) { phase = Phase::Leaving; return; }
            break;
        default: break;
        }
        *this = {};
    }
    bool idle_at(const bsx_companion_ai_v3& a, uint64_t request, uint64_t now, uint64_t seq) const noexcept {
        return phase == Phase::Idle && ticket == request && serial == seq && now >= last &&
            now-last <= 500 && now-issued <= 30000 && !a.fallback && a.profile_key == w::idle.words[0] &&
            a.package_key == w::idle.words[1] && a.previous_package_key == a.package_key &&
            a.previous_state_key == w::idle.words[2] && a.state_key == find_activity;
    }
};

// A pace override belongs to one queued resident point. Never borrow a
// support timer or give the ordinary summon controller a resident key.
struct Stride {
    Ticket ticket{};
    w::Point goal{};
    w::Pace pace = w::Pace::Walk;
    uint64_t issued = 0, serial = 0;
    unsigned transitions = 0;
    void observe(const AiAction& action, uint64_t seq) noexcept {
        if (!issued) return;
        if (seq != serial+1 || ++transitions > 6 ||
            !(action == w::wait_exit || action == w::set_wait_exit || action == w::spline_exit ||
              action == w::idle || action == w::check_path || action == leave_task)) issued = 0;
        serial = seq;
    }
    static constexpr AiAction leave_task{{w::idle.words[0],0x653b6dd9,0,0xb3d65780,0}};
};

// Protected by the capture lock. Expiry or a gap in identity invalidates the
// ticket even if the same key is seen again before the next consumer frame.
// Only a manual dismissal can arm this observer. Start with the spline
// that Luke was already on, then require the native departure, failed
// schedule, failure exit and idle. An ordinary idle never grants a move.
struct HomeTrace {
    Recovery path{};
    bool walking = false;

    void arm(uint64_t request, uint64_t now, uint64_t seq) noexcept {
        walking = false;
        path.arm(request,now,seq);
        path.phase = Recovery::Phase::OnRoute;
    }
    void observe(const AiAction& a, uint64_t now, uint64_t seq, uint32_t tid) noexcept {
        if (!path.ticket) return;
        if (!walking) {
            path.observe(a,now,seq,tid);
            // Do not wait out an interaction or adopt another job.
            if (path.phase == Recovery::Phase::Choosing) *this = {};
            return;
        }
        // Movement can restart before the optional path check is seen.
        // Never extend a leg on a missing or competing selection.
        if (tid != path.thread || seq != path.serial+1 || now < path.last ||
            !(a == w::spline_exit || a == w::set_wait_exit || a == w::idle ||
              a == w::wait_exit || a == w::check_path)) {
            *this = {};
            return;
        }
        path.last = now;
        path.serial = seq;
    }
};

struct Gate {
    // A known resident still consumes the input when a stricter check
    // refuses movement. Falling through would call the native summoner.
    bool resident_slot = false;
    Resident offer{};
    Ticket pending{};
    Departure departure{};
    Recovery recovery{};
    HomeTrace home{};
    Stride stride{};
    uint64_t revision = 0, until = 0;
    uint32_t pace_applied = 0;
    void observe(const Snapshot& s, const RosterDetails& d, const Capture& c,
                 uint64_t world, uint64_t now) noexcept {
        const auto* entry = d.support.known && d.support.count == 1 && s.count <= BSX_COMPANIONS_MAX ?
            find(s,d.support.numbers[0]) : nullptr;
        resident_slot = !c.trial.hire && entry && entry->actor_key && entry->character_key == w::pilot_definition;
        const auto next = !c.trial.hire && !c.loading && now < c.log_until && now < c.roster_until ?
            candidate(s, d, world, false) : Resident{};
        if (!(next == offer) || now >= until) {
            ++revision;
            pending = {};
            departure = {};
            recovery = {};
            home = {};
            stride = {};
            pace_applied = 0;
        }
        offer = next;
        until = c.roster_until;
    }
    bool matches(const Capture& c, const Ticket& request, uint64_t world, uint64_t now) const noexcept {
        if (!offer || !(request.id == offer) || request.revision != revision || offer.world != world ||
            !request.tick || now < request.tick || now >= until || c.trial.hire || c.trial.tick ||
            c.trial.actor || c.watch_count != 1 || c.watch_owner != offer.owner) return false;
        const auto* seen = c.support_match(offer.actor, now);
        return seen && seen->number == offer.hire;
    }
    bool arm(const Capture& c, const QuickSlot& slot, uint64_t world, uint64_t now) noexcept {
        const Ticket next{offer, now, revision};
        // FRAME will take its own verified scope before any event. Allow the
        // first inspector pass to arrive just after the wheel closes.
        if (!offer || offer.world != world || now >= until || !w::dedicated(slot) ||
            !slot.visible || !slot.select_enabled || !slot.cached_open || slot.skip_action ||
            c.loading || now >= c.log_until || now >= c.roster_until || c.trial.hire ||
            c.watch_count != 1 || c.watch_owner != offer.owner || c.watched[0].number != offer.hire ||
            c.watched[0].actor != offer.actor) return false;
        if (!pending.tick) pending = next;
        return true;
    }
};

// Reviewed profile and action pair. Group work, sleep, interaction, a
// transition between tasks, another path and fallback cursors cannot start.
inline constexpr uint32_t routine = 0x653b6dd9, working = 0x615cc83c;
inline bool scheduled(const bsx_companion_ai_v3& a) noexcept {
    return a.profile_key == w::idle.words[0] && !a.fallback && a.package_key == routine &&
           a.state_key == working;
}
inline bool schedule_failed(const bsx_companion_ai_v3& a) noexcept {
    constexpr uint32_t schedule_wait = 0xb120dac3; // Main_FailFindPathPackage.ScheduleFailWait
    return !a.fallback && a.profile_key == w::idle.words[0] &&
        a.package_key == w::failed_path.words[1] && a.state_key == schedule_wait &&
        a.previous_package_key == a.package_key && a.previous_state_key == w::failed_path.words[2];
}
inline bool empty_slots(const bsx_companion_formation_v3& f) noexcept {
    return f.known && !f.occupied_mask && !f.target_key;
}

// A native Wait can begin and end between two FRAME samples. The end
// of our own spline is usable only with the exact preceding MovePath,
// actual approach and a destination that still matches under the lock.
inline constexpr uint32_t move_end = 0x9fbc6855;
inline bool approach(const bsx_companion_ai_v3& a) noexcept {
    return a.package_key == w::check_path.words[1] && (a.state_key == w::moving_state ||
        (a.state_key == move_end && a.previous_package_key == a.package_key &&
         a.previous_state_key == w::moving_state));
}

// A point on the owner's path is not a collision test. Use the existing
// FRAME query at the intended centre and around the feet. Do not ground
// a passenger against a terrain heightmap through a bridge or a platform.
// Use the terrain filters of the BSX static surface query, and the
// ground with small objects before them. Only
// a clean miss can try another filter. A hit always has veto power.
struct GroundHit {
    bool found = false;
    uint32_t actor = 0;
    w::Point point{};
    float normal = 0, fraction = 1;
};

// Numbers of the game's physics layers, from CDAL. 0 is not known.
struct GroundLayers {
    uint32_t terrain = 0, terrain_ignore_small = 0, landscape = 0;
    bool ready() const noexcept { return terrain && terrain_ignore_small && landscape; }
};

struct GroundProbe {
    GroundLayers layers{};
    uint32_t casts = 0, layer = 0;
    float delta = 0;
    template<class Ray>
    const char* read(w::Point site, float& height, float& normal, Ray cast) {
        delta = 0;
        if (!layers.ready()) return "unavailable";
        const uint32_t filters[]{layers.terrain,layers.terrain_ignore_small,layers.landscape};
        for (auto filter : filters) {
            GroundHit hit{};
            layer = filter;
            ++casts;
            if (!cast(site,filter,hit)) return "unavailable";
            if (!hit.found) continue;
            if (hit.actor) return "occupied";
            if (!std::isfinite(hit.fraction) || hit.fraction < 0.f || hit.fraction > 1.f ||
                !w::finite(hit.point) || std::abs(site.x-hit.point.x) > .1f ||
                std::abs(site.z-hit.point.z) > .1f) return "off-site";
            height = hit.point.y;
            normal = hit.normal;
            delta = height-site.y;
            return nullptr;
        }
        return "unsupported";
    }
};
struct Surface {
    uint32_t samples = 0;
    float floor = 0, bottom = 0, top = 0;
    const char* refused = nullptr;
    template<class Ray>
    bool check(w::Point site, Ray cast) {
        constexpr float span = .55f;
        constexpr w::Point offsets[]{{},{span,0,0},{-span,0,0},{0,0,span},{0,0,-span}};
        *this = {};
        for (const auto& off : offsets) {
            const w::Point at{site.x+off.x,site.y,site.z+off.z};
            float height = 0, normal = 0;
            ++samples;
            refused = cast(at,height,normal);
            if (refused) return false;
            if (!std::isfinite(normal) || normal < .85f || normal > 1.01f) refused = "slope";
            else if (!std::isfinite(height) || std::abs(height-site.y) > .55f) refused = "height";
            if (refused) return false;
            if (!off.x && !off.z) floor = bottom = top = height;
            bottom = (std::min)(bottom,height);
            top = (std::max)(top,height);
            if (top-bottom > .30f) { refused = "edge"; return false; }
        }
        // Keep the measured trail and the actual contact close. Raising
        // the request slightly avoids placement inside the collision mesh.
        return true;
    }
    float arrival(float sampled) const noexcept { return (std::max)(sampled,top)+.35f; }
};

inline bool falling(const bsx_companion_ai_v3& a) noexcept {
    return a.package_key == 0x9abb4fc6 && a.state_key == 0x6085e280; // CommonFallPackage.FallStart
}

// No handles cross threads. A different AI decision, world, assignment,
// release or stale frame invalidates even a request already in the queue.
struct CatchUp {
    Ticket ticket{};
    uint64_t issued = 0, sampled = 0, serial = 0;
    w::Point owner{}, actor{}, destination{};
    float floor = 0, raised = 0, bottom = 0, top = 0;
    // A server success can move X/Z while the first observed Y is
    // still the old one. That height must also clear the whole footprint.
    // Avoid large drops as well. Never substitute a guessed vertical lift.
    bool level(double y) const noexcept {
        return std::isfinite(y) && std::isfinite(destination.y) && std::isfinite(floor) &&
            std::isfinite(bottom) && std::isfinite(top) && bottom <= floor && floor <= top &&
            top-bottom <= .30f && std::abs(top-destination.y) <= .55f &&
            std::abs(bottom-destination.y) <= .55f &&
            y >= (std::max)(destination.y,top) && y-bottom <= .55 && y-destination.y <= .55;
    }
    static constexpr float threshold = 24.f;
    static constexpr uint64_t timeout = 250;
    bool valid(uint64_t now) const noexcept {
        if (!ticket.id || !ticket.tick || !serial || !sampled || sampled < ticket.tick ||
            issued < sampled || now < issued || now-sampled > timeout ||
            !w::finite(owner) || !w::finite(actor) || !w::finite(destination)) return false;
        const float gap = w::distance(owner,actor);
        return gap >= threshold && gap <= 90.f && w::flat(owner,destination) >= w::Trail::stop &&
            w::distance(owner,destination) <= 5.f && std::abs(owner.y-destination.y) <= .6f &&
            level(actor.y) && std::isfinite(raised) &&
            std::abs(raised-((std::max)(top,destination.y)+.35f)) <= .001f;
    }
    template<class Probe>
    bool live(const Probe& p, uint64_t now) const noexcept {
        return valid(now) && p.controls.load() && p.walk_ready.load() && p.distance_ready.load() && !p.distance_actor.load() &&
            p.camp_ticket.load() == ticket.tick && p.camp_actor.load() == ticket.id.actor &&
            p.camp_ended.load() != ticket.id.actor && p.camp_serial.load() == serial &&
            p.generation.load() == ticket.id.world;
    }
};

// Caller has acquired the server actor by key. Repeat the class and
// full hire identity around the final roster check, outside the probe lock.
template<class Read, class Authorize, class Live, class Move>
const char* apply_transfer(const CatchUp& r, const DistanceTables& tables, uintptr_t actor,
                           Read read, Authorize authorize, Live live, Move move) noexcept {
    if (!live()) return "expired";
    uintptr_t table = 0;
    if (!read(actor,table)) return "actor";
    const auto type = tables.classify(table);
    if (type != DistanceActor::Normal && type != DistanceActor::ChildOnly)
        return "actor-class";
    const auto identify = [&]() noexcept {
        float radius = 0;
        DistanceActor found{};
        return server_hire_identity(tables,actor,r.ticket.id,type,found,radius,read);
    };
    const auto check = identify();
    if (check != DistanceDecision::None) return distance_label(check);
    if (!authorize() || identify() != DistanceDecision::None ||
        !live()) return "changed";
    auto pos = r.destination;
    pos.y = r.raised;
    return move(actor,pos) ? "accepted" : "rejected";
}

// Independent of the owner's rolling trail. Remember only observed
// positions of this resident, including the original work position.
// A transfer, an excessive step or a full buffer cannot become a shortcut.
struct HomeRoute {
    std::array<w::Point,1024> points{};
    size_t count = 0;
    bool broken = false, armed = false, failed = false;
    uint64_t sent = 0;
    w::Point goal{}, from{};
    unsigned legs = 0;
    static constexpr float handoff = 7.f;

    void sample(w::Point p) noexcept {
        if (broken) return;
        if (!w::finite(p)) { broken = true; return; }
        if (count) {
            const auto prior = points[count-1];
            const float length = w::distance(prior,p);
            if (length < 1.f) return;
            if (length > 4.f || std::abs(prior.y-p.y) > (std::max)(1.f,w::flat(prior,p))) {
                broken = true;
                return;
            }
        }
        if (count == points.size()) { broken = true; return; }
        points[count++] = p;
    }
    // Return the size of the remaining prefix. Its last sample is the
    // next goal. Commit only after the client accepted the request.
    size_t next(w::Point actor) const noexcept {
        if (broken || count < 2 || !w::finite(actor)) return 0;
        auto prev = points[count-1];
        float walked = w::distance(actor,prev);
        if (walked > (sent ? 2.5f : 4.f)) return 0;
        size_t best = 0;
        for (auto i=count-1; i>0; --i) {
            const auto point = points[i-1];
            const float span = w::distance(actor,point);
            walked += w::distance(prev,point);
            if (walked > w::Trail::max_leg || (best && walked > span+0.65f)) break;
            if (span >= w::Trail::shortest && span <= w::Trail::max_leg &&
                std::abs(point.y-actor.y) <= (std::max)(1.f,w::flat(actor,point))) best = i;
            prev = point;
        }
        return best;
    }
};

struct Session {
    HomeRoute back{};
    Ticket request{};
    uint64_t next = 0, stable = 0, sent = 0, returning = 0, last_read = 0;
    uint64_t ready_at = 0, endpoint_at = 0;
    w::Point endpoint{};
    uint64_t failed_departure = 0;
    bool return_blocked = false;
    static constexpr float arrival_radius = 1.6f;
    uint16_t owner_row = UINT16_MAX;
    uint32_t attempts = 0;
    uint64_t last_arrival = 0, paused = 0, next_retry = 0;
    uint32_t failures = 0;
    bool warned = false, waiting = false, saw_route = false, pinned = false, landed = false;
    uint64_t still = 0, last_pin = 0, transfer = 0, accepted = 0, ground = 0;
    w::Point landing{}, prior_goal{};
    uint64_t pin_serial = 0, next_surface = 0, close_tick = 0, next_sample = 0;
    bool transfers_off = false;
    bool rejoined = false;
    w::Point rejoin_origin{};
    w::Pace last_pace = w::Pace::Walk;
    float floor = 0;
    void interrupt() noexcept {
        ground = still = endpoint_at = 0;
        trail.interrupt_landing();
    }
    w::Point home{}, origin{}, from{}, goal{}, last_step{};
    uint64_t stepped = 0;
    bool advanced = false;
    const char* last_reason = nullptr;
    uint32_t last_state = 0, reports = 0;
    w::Trail trail{};
    bool following = false, left_schedule = false, moved = false, reached = false;
    bool started() const noexcept { return request.tick != 0; }
    void release(uint64_t now) noexcept {
        if (!returning) { returning = now; stable = next = 0; }
    }
    // Bound each point relative to the live actor. A hill or crossing
    // the camp perimeter must not impose a deadline on the whole walk.
    bool safe_leg(w::Point player, w::Point actor, w::Point point) const noexcept {
        return w::finite(player) && w::finite(actor) && w::finite(point) &&
            w::distance(point,actor) <= w::Trail::max_leg &&
            std::abs(point.y-actor.y) <= (std::max)(1.f,w::flat(point,actor)) &&
            w::flat(player,point) >= w::Trail::stop;
    }
    // Refresh only our exact reached endpoint, once per observed
    // MoveEnd. Do not start a fresh leg or infer motion from a renewal.
    bool hold(uint64_t now, const bsx_companion_ai_v3& a, w::Point player, w::Point actor,
              bool renewed) const noexcept {
        return following && !returning && (!pinned || renewed) && advanced && reached && left_schedule &&
            approach(a) && ((landed && a.state_key == w::moving_state) ||
            (a.state_key == move_end && still && now-still >= 250 && now-stepped >= 600)) &&
            (!last_pin || now-last_pin >= 900) && w::distance(actor,goal) <= (landed ? 1.5f : .25f) &&
            w::distance(player,goal) <= (landed || (renewed && transfer && last_pin >= transfer &&
                w::distance(goal,landing) <= .001f) ? 10.f : 4.5f) && safe_leg(player,actor,goal);
    }
    bool turning_home(const bsx_companion_ai_v3& a, w::Point actor, w::Point player,
                      const Departure& path, uint64_t now, uint64_t seq) const noexcept {
        if (!following || returning || !last_arrival || last_arrival > path.first ||
            !advanced || !reached || !left_schedule || !path.fresh(sent,now,seq) ||
            a.fallback || a.profile_key != w::idle.words[0] || a.package_key != w::check_path.words[1] ||
            a.state_key != w::moving_state || a.previous_package_key != a.package_key ||
            (a.previous_state_key != w::starting_state && a.previous_state_key != w::check_path.words[2]))
            return false;
        // Never redirect just because another path started. Wait for
        // physical separation from both the goal and the player, with
        // progress toward the place where this walk started.
        return w::distance(actor,goal) >= w::Trail::shortest &&
               w::distance(actor,home)+1.f <= w::distance(goal,home) &&
               w::distance(player,actor) >= w::Trail::start &&
               w::distance(player,actor) >= w::distance(player,goal)+1.f;
    }
    bool retry(const Recovery& recovery, const bsx_companion_ai_v3& a, uint64_t now, uint64_t seq,
               w::Point actor, w::Point player) const noexcept {
        if (!following || returning || paused || !sent || !moved || !left_schedule ||
            recovery.issued < sent || !recovery.idle_at(a,request.tick,now,seq)) return false;
        if (recovery.departure) {
            // The player need not come back to a stationary arrival.
            // Require a sampled MoveEnd before the failed departure,
            // then a fresh idle on the same actor in the same place.
            return failed_departure == recovery.departure && advanced && reached &&
                endpoint_at > sent && endpoint_at <= recovery.departure &&
                recovery.departure-endpoint_at <= 350 && w::distance(actor,endpoint) <= .35f &&
                w::distance(actor,goal) <= arrival_radius && w::distance(actor,player) <= CatchUp::threshold;
        }
        return !advanced && rejoined && w::distance(actor,from) <= 1.f &&
            w::distance(actor,player) <= w::Trail::max_leg && w::flat(player,rejoin_origin) >= 2.f;
    }
    w::Pace pace(const w::Plan& plan, float gap, float length, bool correction) const noexcept {
        if (plan.route != w::Route::Normal || length < 3.f || gap < 5.f) return w::Pace::Walk;
        if (!correction && sent && moved) {
            if (length >= 5.5f && gap >= 8.f) return w::Pace::Sprint;
            if (length >= 4.f && gap >= 6.5f) return w::Pace::Run;
        }
        if (!correction && length >= 6.f && gap >= 10.f) return w::Pace::Run;
        return w::Pace::Jog;
    }
    bool allowed(const bsx_companion_ai_v3& a, bool extending) const noexcept {
        if (!following || returning || (!scheduled(a) && !sent)) return false;
        if (!sent || scheduled(a)) return !extending;
        if (a.profile_key != w::idle.words[0] || a.fallback || !advanced || !left_schedule) return false;
        if (extending) return approach(a) && (a.state_key == w::moving_state || reached);
        return reached && a.package_key == w::idle.words[1] && a.state_key == w::wait_state;
    }
    w::Plan next_leg(uint64_t now, w::Point player, w::Point actor, bool extending) const noexcept {
        if (!extending) {
            const auto leg = trail.plan(now,player,actor,false,false,true);
            // While the player is still walking, avoid a two-unit first
            // destination that can finish before the next approach sample.
            if (!sent && leg && w::flat(origin,home) < w::Trail::stop &&
                w::distance(actor,*leg) < 5.f && now-stepped < 600 &&
                (!ready_at || now < ready_at || now-ready_at < 1800))
                return {w::Outcome::ShortTrail};
            return leg;
        }
        const float remaining = w::distance(actor,goal);
        if (!reached || remaining > arrival_radius)
            return trail.extend(now,player,actor,last_pace == w::Pace::Sprint ? w::Pace::Jog : w::Pace::Walk,true);

        // At arrival the vector from the actor to the old goal can be
        // zero or point backwards. Check the original direction instead.
        // Preserve the stride while walking. Once the player stops, allow
        // a last, shorter approach with the same trail and standoff checks.
        const float gain = now-stepped >= 600 ? w::Trail::shortest : 3.f;
        const auto leg = trail.plan(now,player,actor,true,false,true);
        if (!leg || leg.route != w::Route::Normal ||
            w::distance(player,*leg) + gain > w::distance(player,goal))
            return {w::Outcome::NoLeg};
        const float span = w::flat(goal,*leg), prior = w::flat(from,goal);
        const float dot = (goal.x-from.x)*(leg->x-goal.x) + (goal.z-from.z)*(leg->z-goal.z);
        // Change direction only after reaching the previous point.
        // On approach keep the forward cone so a turn cannot cut the corner.
        if (span < gain || prior < 1.f || (remaining > 0.85f && dot < 0.9f*span*prior))
            return {w::Outcome::NoLeg};
        return leg;
    }
};
} // namespace bsx::lua::companions::camp
