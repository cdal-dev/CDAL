// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "companion_walk.hpp"
#include <algorithm>
#include <array>
#include <string_view>

namespace bsx::lua::companions::walk {
inline bool finite(Point p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
inline float flat(Point a, Point b) noexcept { return std::hypot(a.x - b.x, a.z - b.z); }
inline float distance(Point a, Point b) noexcept { return std::hypot(flat(a,b), a.y - b.y); }

// The server's HideEnd selection immediately precedes the one-shot skill
// application. Both observations must be on the same thread and summon.
inline constexpr AiAction hide_end{{2709163838u,2463008832u,3417340869u,1363133695u,0}};
// Session settings. Snapshot them at the actual wheel action. Rejected wheel
// attempts, a pending cooldown or a load never consume a preference.
struct Timing {
    uint64_t stay = SupportWindow::manual_ms;
    uint32_t wait = 0;
    static constexpr uint32_t native = UINT32_MAX;
    void cycle_stay() noexcept {
        stay = stay == SupportWindow::manual_ms ? 120000 : stay == 120000 ? 300000 : SupportWindow::manual_ms;
    }
    void cycle_wait() noexcept {
        wait = wait == 0 ? 10 : wait == 10 ? 30 : wait == 30 ? 60 : wait == 60 ? native : 0;
    }
    bool override_stay() const noexcept { return stay == SupportWindow::manual_ms || stay == 300000; }
    bool override_wait() const noexcept { return wait == 0 || wait == 10 || wait == 30 || wait == 60; }
};
struct ManualArm {
    uint64_t world = 0, hire = 0, armed = 0;
    uint32_t owner = 0;
    uint64_t wheel = 0, selected = 0, serial = 0;
    uint32_t actor = 0, thread = 0;
    Timing timing{};
    bool spent = false;
    bool wheel_match(const Capture& c, uint64_t generation, uint64_t now) const noexcept {
        const auto& t = c.trial;
        return armed && world == generation && !c.loading && now < c.log_until && now < c.roster_until &&
            t.owner == owner && owner && owner != UINT32_MAX && owner == c.watch_owner &&
            t.hire == hire && valid_number(hire) && t.tick == armed && now >= t.tick &&
            now-t.tick <= 8000 && t.row != UINT16_MAX && !t.timer_seen && !t.window.closed && !t.window.sent;
    }
    bool matches(const Capture& c, uint64_t generation, uint64_t now) const noexcept {
        const auto& t = c.trial;
        return timing.override_stay() && wheel_match(c,generation,now) &&
            t.actor && t.actor != owner && c.watch_count == 1 && c.watched[0].number == hire &&
            c.support_match(t.actor, now);
    }
    bool accepts(const Capture& c, uint64_t generation, uint64_t now, uint64_t sequence, uint32_t tid,
                 const TimerSample& t, uint64_t clock) const noexcept {
        return matches(c,generation,now) && wheel == c.trial.tick && actor == c.trial.actor &&
            selected && selected >= wheel && now >= selected && now-selected <= 100 && thread && thread == tid &&
            serial && serial == sequence && t.actor_a == actor && t.actor_b == actor && t.level == 1 &&
            !t.index && t.row != UINT16_MAX && t.uid && t.uid != UINT32_MAX && t.start &&
            t.start <= INT64_MAX-SupportWindow::manual_ms && t.end == t.start+120000 &&
            clock >= t.start && clock-t.start <= 100;
    }
};

// Both cooldown writers consume the same local twice, once in the existing
// owner scope and again in the update to the wheel. Inspect the scoped owner
// and its sole support slot here. No pointer is retained by the controller.
struct DeadlineFrame {
    bool second = false;
    uintptr_t bottom = 0, top = 0, sp = 0, bp = 0, clan = 0;
    uint64_t saved = 0; // RBX holds duration on the first path, start on the second
    uintptr_t slot() const noexcept { return second ? bp+0x20 : sp+0x78; }
    template<class Read>
    const char* check(const ManualArm& arm, uintptr_t clan_table, uintptr_t character_table,
                      uintptr_t user_table, uint64_t clock, uint64_t& original, uint64_t& revised,
                      Read read) const noexcept {
        constexpr uintptr_t clan_component = 0x110, prior = 0xd8;
        if (!bottom || sp < bottom || sp >= top || top-sp < 0x128 || (sp&15) || bp != sp+0x100)
            return "frame";
        const auto scope = second ? bp-0x60 : sp+0x60;
        const auto field = [&](uintptr_t p,uintptr_t off,auto& out) {
            return p && p <= UINTPTR_MAX-off-sizeof out && read(p+off,out);
        };
        uintptr_t held = 0, actor = 0, parts = 0, value = 0;
        uint32_t owner = 0;
        // The game takes the lock on the clan's character. The session user
        // is a different object, even when only one person is playing.
        if (!clan_table || !field(clan,0,value) || value != clan_table) return "clan-type";
        if (!field(clan,8,actor) || !field(actor,0,value)) return "owner-read";
        if (value == user_table) return "session-user";
        if (!character_table || !user_table || value != character_table) return "character-type";
        if (!field(actor,0x60,owner) || owner != arm.owner) return "owner-key";
        if (!field(actor,0x68,parts) || !field(parts,clan_component,value) || value != clan)
            return "clan-link";
        if (!read(scope,held) || !held || !field(actor,8,value) || held != value) return "scope";
        uint32_t active = 0, called = 0;
        Span support{}, again{};
        uint64_t hire = 0, old = 0;
        if (!field(clan,layout::support,support) || !support.valid(1,sizeof hire) || support.count != 1 ||
            !read(support.base,hire) || hire != arm.hire) return "registration";
        if (!field(clan,layout::active+8,active) || active) return "active-party";
        if (!field(clan,layout::called_count,called) || called) return "called-party";
        if (!field(clan,layout::support,again) || !support.same(again) ||
            !read(support.base,hire) || hire != arm.hire) return "registration-changed";
        // This local trial knows the tested 120 + 10 settings. Never subtract
        // a guessed interval from a different configuration or an old deadline.
        constexpr uint64_t total = 130000;
        if (!clock || !read(slot(),original) || original <= total || original > INT64_MAX ||
            !arm.timing.override_wait()) return "time";
        if (!field(clan,prior,old) || old > clock) return "prior-deadline";
        const uint64_t start = original-total;
        if (saved != (second ? start : 120000)) return "duration";
        if (clock < start || clock-start > 1000) return "clock";
        if (!read(scope,value) || value != held || !field(clan,8,value) || value != actor ||
            !field(actor,0,value) || value != character_table || !field(actor,0x60,owner) || owner != arm.owner ||
            !field(actor,0x68,value) || value != parts || !field(parts,clan_component,value) || value != clan ||
            !read(slot(),old) || old != original) return "changed";
        // Keep the immediate expiry that allowed repeated live summons.
        // The client completion message is handled separately.
        revised = start + uint64_t{arm.timing.wait} * 1000;
        return nullptr;
    }
};

struct DeadlineReport {
    uint64_t wheel = 0, hire = 0, original = 0, revised = 0;
    uint32_t owner = 0, seconds = 0;
    const char* status = nullptr;
    bool second = false;
    bool silent = false;
    bool quiet(uint64_t now, uint32_t key, uint64_t number, uint64_t deadline) const noexcept {
        return status && std::string_view(status) == "selected" && !seconds && !silent &&
            wheel && now >= wheel && now - wheel < 8000 && owner && owner == key && hire == number &&
            revised && revised == deadline && original - revised == 130000;
    }
};

// The dedicated support position still has a main-group row. Only its
// confirm action is redirected. A wheel close is a separate callback.
inline bool dedicated(const QuickSlot& s) noexcept {
    return s.support == 1 && s.group == 0 && !s.self && s.row == UINT16_MAX;
}
inline bool confirm(const QuickSlot& s) noexcept { return dedicated(s) && s.input == 3; }
enum class Submit { Send, Close, Busy, Present, Leaving, Unavailable };
// An observation can outlive the five-second authorization window. None
// of these fields authorizes a game action. No lock or pointer is retained.
struct Selection {
    enum Stage : uint32_t { None, OwnerLock, OwnerHeld, Limit, Record, ActorLock, ActorHeld,
                            ActorUnlock, ActorFree, OwnerUnlock, Count, Spawn, Returned };
    Stage last = None;
    uint32_t seen = 0, tid = 0, limit = UINT32_MAX, actor = UINT32_MAX, result = UINT32_MAX;
    uint32_t missed = 0, rejected = 0, next = 0;
    uint64_t since = 0, event = 0, entered = 0, completed = 0;
    bool sent = false, verified = false, found = false;
    int same_lock = -1;
    const char* label() const noexcept {
        constexpr const char* names[] = {"none","owner-lock","owner-held","limit","record",
            "actor-lock","actor-held","actor-unlock","actor-free","owner-unlock",
            "count","spawn-return","returned"};
        return names[last];
    }
    bool mark(Stage at, uint32_t thread, uint64_t ticket, uint64_t now) noexcept {
        if (!thread || at==None || (tid && (tid!=thread || ticket!=event)) ||
            (last!=None && at<=last)) {
            ++rejected;
            return false;
        }
        tid = thread;
        event = ticket;
        last = at;
        seen |= 1u << at;
        since = now;
        return true;
    }
    bool followup(uint64_t elapsed, bool appeared) noexcept {
        if (!next || elapsed < next || appeared || elapsed > 90000) return false;
        next = elapsed < 15000 ? 15000 : elapsed < 30000 ? 30000 : elapsed < 60000 ? 60000 : 0;
        return true;
    }
};
struct Wheel {
    Selection path{};
    uint64_t world = 0, tick = 0, hire = 0, pressed = 0;
    uint32_t owner = 0, thread = 0, server_thread = 0;
    bool from_input = false, client = false, dispatch = false, server = false, counted = false;
    bool spawned = false, reported = false, paired = false;
    uint64_t client_left = 0, server_left = 0;
    uint32_t candidates = 0, limit = 0, result = 0, created = 0;

    bool fresh(uint64_t generation, uint64_t now) const noexcept {
        return world == generation && tick && now >= tick && now-tick < 5000;
    }
    Submit begin(const QuickSlot& s, const Capture& c, bool pilot, bool input, uint64_t generation,
                 uint64_t now, uint32_t tid, uint32_t ended) noexcept {
        if (!dedicated(s)) return Submit::Unavailable;
        if (!input && pressed) {
            const auto prior = pressed;
            pressed = 0;
            if (now >= prior && now-prior < 15000) return Submit::Close;
        }
        if (input) pressed = now;
        const auto& t = c.trial;
        if (!pilot || !generation || !tid || !now || c.loading || now >= c.log_until ||
            now >= c.roster_until || !t.owner || t.owner != c.watch_owner || c.watch_count > 1 ||
            !valid_number(t.hire) || (c.watch_count && c.watched[0].number != t.hire) || t.row == UINT16_MAX ||
            !s.visible || !s.cached_open || !s.select_enabled || s.skip_action) return Submit::Unavailable;
        if (t.actor || c.watch_count)
            return ended && (ended == t.actor || (c.watch_count && ended == c.watched[0].actor)) ?
                Submit::Leaving : Submit::Present;
        if (fresh(generation,now) && owner == t.owner && hire == t.hire && !paired &&
            (now-tick < 500 || (dispatch && !reported))) return Submit::Busy;
        *this = {};
        world = generation; tick = now; hire = t.hire; owner = t.owner; thread = tid;
        from_input = input;
        if (input) pressed = now;
        return Submit::Send;
    }
};

// Slot 71 supplies its own stack record, not a pointer into a live array.
// Validate the win64 frame including the owner, out argument and RBP.
struct Incoming {
    uintptr_t stack, top, sp, bp, out, args, component, saved_component;
    template<class Read>
    bool local(uintptr_t actor, Read read) const noexcept {
        uintptr_t record = 0, owner = 0;
        return actor && component && component == saved_component && stack && sp >= stack &&
            sp < top && top-sp >= 0x1d8 && (sp & 15) == 8 && bp == sp+0x108 &&
            out == sp+0x64 && args == sp+0x68 && read(args,record) && record == sp+0x88 &&
            read(args+16,owner) && owner == actor;
    }
    uintptr_t deadline() const noexcept { return sp + 0x88 + 0x120; }
};

enum class Order { Recall, Dismiss };

// Scope belongs to the caller. A matching UID alone is insufficient even
// on the selected actor. Confirm the full skill payload and stable storage.
template<class Read>
bool same_effect(uintptr_t component, TimerTables tables, const TimerSample& expected, Read read) noexcept {
    constexpr uintptr_t storage = 0x58, size = 0x60, stride = 0x150, uid = 0x130;
    uintptr_t entries = 0, again = 0;
    uint32_t count = 0, confirm_count = 0;
    if (!component || component > UINTPTR_MAX-size || !read(component+storage,entries) || !entries ||
        !read(component+size,count) || !count || count > 256 || entries > UINTPTR_MAX-count*stride)
        return false;
    uintptr_t found = 0;
    for (uint32_t i=0; i<count; ++i) {
        const auto row = entries+i*stride;
        uint32_t id = 0;
        if (!read(row+uid,id)) return false;
        if (id == expected.uid) {
            if (found) return false;
            found = row;
        }
    }
    TimerSample a{}, b{};
    return found && timer_record(found,tables,a,read) && a == expected &&
        read(component+storage,again) && entries == again &&
        read(component+size,confirm_count) && count == confirm_count &&
        timer_record(found,tables,b,read) && b == expected;
}

struct Request {
    Identity id{};
    Order kind{};
    uint64_t issued = 0;
    Signal idle_signal{};
    Point destination{};
    // Recall consumes a live position and a checked idle or path failure. Dismissal
    // uses no destination, but rechecks the exact effect at execution.
    uint64_t timeout() const noexcept { return kind == Order::Dismiss ? 2000 : 250; }
    bool valid(const Capture& c, uint64_t generation, uint64_t now, uint64_t serial) const noexcept {
        if (!id || !issued || now < issued || now-issued > timeout() || !(id == current(c,generation,now))) return false;
        if (kind == Order::Dismiss) return true;
        return kind == Order::Recall && finite(destination) && idle_signal.id == id && !idle_signal.moving &&
            idle_signal.valid(c,generation,now,serial);
    }
};

// Frame-owned, one summon only. All goals are positions observed on this
// player's trail. The game's own navigator decides how to reach each one.
enum class Outcome : uint8_t {
    Goal, Queued, Busy, Expired, Roster, Cutscene, ControlChanged, Actor, Riding, Inactive, Combat,
    QueueBusy, Layout, Rejected, Fault, Missing, Near, Far, ShortTrail, Backoff, Blocked,
    Disconnected, NoLeg, Airborne, RecallQueued, PathFailed, Behind
};
enum class Route : uint8_t { Normal, Straight, Corner, Detour, Rejoin, CatchUp };
inline constexpr uint32_t run_key = 0xc0b36113, sprint_key = 0xd9be2b53;
inline uint32_t movement_key(Pace pace) noexcept {
    if (pace == Pace::Sprint) return sprint_key;
    return pace == Pace::Run ? run_key : pace == Pace::Jog ? jog_key : walk_key;
}

// Hysteresis applies only between adjacent accepted legs. Never run
// through a bend or ask for a faster gait for a short final approach.
inline Pace pace_for(float gap, float leg, Route route, Pace previous) noexcept {
    if (!std::isfinite(gap) || !std::isfinite(leg) || route == Route::Corner ||
        route == Route::Detour || leg < 3.f || gap < (previous == Pace::Walk ? 4.5f : 4.f))
        return Pace::Walk;
    if (leg >= 4.5f && gap >= (previous == Pace::Sprint ? 6.5f : 7.5f)) return Pace::Sprint;
    if (gap >= (previous == Pace::Run || previous == Pace::Sprint ? 4.5f : 5.f)) return Pace::Run;
    return Pace::Jog;
}
struct Plan {
    Outcome why;
    Point target{};
    Route route = Route::Normal;
    // Counts describe the rejected ordinary candidates on this one decision.
    unsigned short_step = 0, too_close = 0, slope_limit = 0, no_gain = 0;
    explicit operator bool() const noexcept { return why == Outcome::Goal; }
    const Point& operator*() const noexcept { return target; }
    const Point* operator->() const noexcept { return &target; }
};

class Trail {
    // Keep enough of a sprint to extend from the hire's own section
    // even after the player has run past the distance cleanup radius.
    static constexpr size_t capacity = 256;
    std::array<Point, capacity> points_{};
    size_t count_ = 0, write_ = 0;
    uint64_t sample_tick_ = 0, sent_game_ = 0;
    uint64_t sequence_ = 0, requested_ = 0, reached_ = 0, unsafe_through_ = 0;
    Point from_{}, previous_goal_{}, last_{};
    unsigned attempts_ = 0;
    float best_ = 0;
    bool can_turn_ = false, followed_ = false;

    Point at(size_t i) const noexcept { return points_[(write_ + capacity - count_ + i) % capacity]; }
    void push(Point p) noexcept {
        ++sequence_;
        points_[write_] = p;
        write_ = (write_ + 1) % capacity;
        if (count_ < capacity) ++count_;
    }

    uint64_t ordinal(size_t i) const noexcept { return sequence_ - count_ + i + 1; }
    static bool slope(Point a, Point b) noexcept {
        return std::abs(a.y - b.y) <= (std::max)(1.f, flat(a,b));
    }
    // Extended steps need an uninterrupted, nearly straight corridor. A
    // short chord alone could cut through a bend or skip a loop.
    bool straight(size_t first, size_t last, Point actor, float length) const noexcept {
        const auto end = at(last);
        const float span = distance(actor,end);
        if (span < shortest || length > span + 0.6f) return false;
        const Point dir{(end.x-actor.x)/span, (end.y-actor.y)/span, (end.z-actor.z)/span};
        float prior = -0.01f;
        for (size_t j = first; j < last; ++j) {
            const auto v = at(j);
            const float along = (v.x-actor.x)*dir.x + (v.y-actor.y)*dir.y + (v.z-actor.z)*dir.z;
            if (along < prior || along > span ||
                distance(v, {actor.x+dir.x*along,actor.y+dir.y*along,actor.z+dir.z*along}) > 0.85f)
                return false;
            prior = along;
        }
        return true;
    }

    // Permit one lateral step only after arrival. Require a second, ordinary
    // step along this same recorded trail that would close the original gap.
    // Never queue that future step. The next idle must replan and revalidate.
    void around_bend(size_t first, size_t goal, float approach, Point actor, Point owner,
                     float gap, Plan& result) const noexcept {
        if (!can_turn_ || gap < max_leg || approach > 0.6f || advance(actor) < 1.f ||
            distance(actor, previous_goal_) > 0.6f) return;
        float leg = approach;
        for (size_t i = first+1; i < goal; ++i) {
            const auto p = at(i);
            leg += distance(at(i-1), p);
            if (leg > corner_leg || flat(owner,p) < stop) break;
            const float offset = distance(owner,p);
            if (offset > gap+1.25f || !slope(actor,p)) break;
            if (!straight(first,i,actor,leg)) continue;
            float next = 0;
            for (size_t j = i+1; j <= goal; ++j) {
                const auto q = at(j);
                next += distance(at(j-1),q);
                if (next > max_leg || flat(owner,q) < stop || distance(actor,q) < shortest) break;
                const float step = distance(p,q);
                if (step >= shortest && step <= offset && slope(p,q) &&
                    distance(owner,q)+1.f <= (std::min)(gap,offset)) {
                    result.why = Outcome::Goal;
                    result.target = p;
                    result.route = Route::Corner;
                    break;
                }
            }
        }
    }

    // At a bend a valid point on the player's path may temporarily
    // increase the gap. Follow a short, straight piece of that path if
    // a later sample on the same stretch provides a way back in.
    void detour(size_t first, size_t goal, float approach, Point actor, Point owner,
                float gap, Plan& result) const noexcept {
        if (!requested_ || ordinal(first) < requested_ || approach > 1.25f || gap < 8.f ||
            distance(actor, previous_goal_) > 0.9f || advance(actor) < 1.f) return;
        size_t turn = first;
        float length = approach;
        for (size_t i = first+1; i <= goal; ++i) {
            const auto p = at(i);
            length += distance(at(i-1), p);
            if (length > 36.f || flat(owner,p) < stop || !slope(at(i-1),p)) break;
            if (turn != first && distance(owner,p)+1.f <= gap && distance(at(turn),p) >= shortest) {
                result.why = Outcome::Goal;
                result.route = Route::Detour;
                result.target = at(turn);
                return;
            }
            if (length <= corner_leg && distance(actor,p) >= shortest && slope(actor,p) &&
                distance(owner,p) <= gap + 4.f && straight(first,i,actor,length))
                turn = i;
        }
    }

    // Two distinct idle rejections allow the game's navigator to try a
    // later recorded point. Never manufacture a point, cross the player,
    // or use this to recover a disconnected or unobserved route.
    void rejoin(size_t first, size_t goal, Point actor, Point owner, float gap, Plan& result) const noexcept {
        if (gap < 8.f || !requested_ || requested_ != reached_ || ordinal(first) < reached_ ||
            distance(actor, previous_goal_) > 1.25f || distance(actor,at(first)) > 1.25f ||
            advance(actor) < 1.f) return;
        float best = gap - 2.f;
        for (size_t i = first+1; i <= goal; ++i) {
            const auto p = at(i);
            const auto leg = distance(actor,p), offset = distance(owner,p);
            if (flat(owner,p) < stop) break;
            if (leg < shortest || leg > 30.f || offset > best ||
                !slope(actor,p) || std::abs(p.y-actor.y) > 4.f) continue;
            const auto dx = p.x-actor.x, dz = p.z-actor.z;
            const float length2 = dx*dx + dz*dz;
            if (length2 < 1.f) continue;
            const float t = std::clamp(((owner.x-actor.x)*dx + (owner.z-actor.z)*dz)/length2, 0.f, 1.f);
            if (flat(owner, {actor.x+t*dx, actor.y, actor.z+t*dz}) < stop) continue;
            result.why = Outcome::Goal;
            result.route = Route::Rejoin;
            result.target = p;
            best = offset;
        }
    }

public:
    static constexpr float stop = 2.5f, shortest = 1.75f, start = stop + shortest;
    static constexpr float max_leg = 12.f, corner_leg = 8.f, straight_leg = 18.f;
    static constexpr float catch_up_gap = 26.f, catch_up_leg = 26.f, ordinary_gap = 60.f;
    static constexpr unsigned max_attempts = 4;
    void break_path() noexcept {
        count_ = 0;
        sample_tick_ = requested_ = reached_ = 0;
        can_turn_ = followed_ = false;
    }
    size_t size() const noexcept { return count_; }
    // At the first usable idle the player can already be well beyond
    // a normal leg. Require the uninterrupted trail to start near Luke.
    bool began_near(Point actor) const noexcept {
        return count_ >= 8 && ordinal(0) > unsafe_through_ && distance(at(0),actor) <= 6.f;
    }
    // Choose a point actually occupied while grounded on this continuous
    // section of the player's trail. Never guess a height across a drop.
    void interrupt_landing() noexcept { unsafe_through_ = sequence_; }
    bool landing(Point owner, Point& target, float behind = 2.2f) const noexcept {
        if (!finite(owner)) return false;
        float length = 0;
        auto last = owner;
        for (size_t i=count_; i>0; --i) {
            if (ordinal(i-1) <= unsafe_through_) break;
            const auto p = at(i-1);
            const auto step = distance(last,p);
            length += step;
            if (!finite(p) || step > 2.5f || length > 5.f || std::abs(p.y-owner.y) > 0.6f) break;
            if (flat(owner,p) >= behind) { target = p; return true; }
            last = p;
        }
        return false;
    }
    // Keep only the uninterrupted suffix beginning at a confirmed landing.
    // Replacing it with a single owner sample can leave no destination
    // between Luke and the player when they stop right after the transfer.
    bool contains_landing(Point target) const noexcept {
        return count_ && ordinal(0) > unsafe_through_ && distance(at(0),target) <= .001f;
    }
    bool resume_landing(Point target) noexcept {
        if (!finite(target)) return false;
        for (size_t i=count_; i>0; --i) {
            if (ordinal(i-1) <= unsafe_through_) break;
            if (distance(at(i-1),target) > .001f) continue;
            count_ -= i-1;
            requested_ = reached_ = sent_game_ = 0;
            best_ = 0;
            attempts_ = 0;
            previous_goal_ = from_ = {};
            can_turn_ = followed_ = false;
            return true;
        }
        return false;
    }
    unsigned attempts() const noexcept { return attempts_; }

    float advance(Point actor) const noexcept {
        return sent_game_ ? distance(from_, previous_goal_) - distance(actor, previous_goal_) : 0.f;
    }
    float peak() const noexcept { return best_; }
    void progress(Point actor) noexcept {
        if (!finite(actor)) return;
        best_ = (std::max)(best_, advance(actor));
        if (requested_ && best_ >= 1.f) followed_ = true;
        if (requested_ && distance(actor, previous_goal_) <= 0.9f)
            reached_ = (std::max)(reached_, requested_);
    }
    // Snapshot ticks measure continuity only. Retry intervals below use
    // the server game clock sampled on the verified idle decision.
    bool sample(uint64_t tick, Point owner) noexcept {
        if (!finite(owner) || !tick || tick < sample_tick_) { break_path(); return false; }
        if (count_ && tick == sample_tick_) return true;
        if (count_) {
            const Point head = at(count_-1);
            const uint64_t elapsed = tick - sample_tick_;
            const float step = flat(head, owner);
            // A paused or busy frame with no displacement keeps its path.
            // Any large discontinuity requires a new contiguous trail.
            const float allowed = elapsed > 500 ? 2.f : 0.8f + 0.015f * float(elapsed);
            if (distance(last_, owner) > allowed || !slope(owner, head)) break_path();
            else if (step >= 1.f) push(owner);
        }
        if (!count_) push(owner);
        last_ = owner;
        sample_tick_ = tick;
        return true;
    }

    Plan plan(uint64_t game, Point owner, Point actor, bool moving = false, bool recover = false,
              bool short_only = false) const noexcept {
        if (!count_ || !game || !finite(owner) || !finite(actor)) return {Outcome::Missing};
        if (game < sent_game_ || (!moving && game == sent_game_)) return {Outcome::Backoff};
        const float gap = distance(owner, actor);
        if (gap < start) return {Outcome::Near};
        const bool distant = gap > ordinary_gap;
        // Past the normal radius only continue an already moving hire
        // on his own unbroken trail. Never jump to the player's position.
        if (distant && (!followed_ || !requested_ || requested_ < ordinal(0))) return {Outcome::Far};
        if (distance(owner, at(count_-1)) > 2.f) return {Outcome::Missing};
        if (sent_game_ && !moving) {
            const bool stuck = (std::max)(best_, advance(actor)) < 1.f;
            if (stuck && attempts_ >= max_attempts) return {Outcome::Blocked};
            const uint64_t retry_ms = stuck ? (uint64_t{1500} << attempts_) : 16;
            if (game - sent_game_ < retry_ms) return {Outcome::Backoff};
        }

        // First leave a few metres of trail behind the player. On a loop,
        // prefer the later sample when two points are equally close.
        size_t goal = count_-1;
        float back = distance(owner, at(goal));
        while (back < stop && goal) { back += distance(at(goal), at(goal-1)); --goal; }
        if (back < stop) return {Outcome::ShortTrail};
        size_t attach = count_;
        float closest = max_leg;
        for (size_t i = 0; i <= goal; ++i) {
            if (ordinal(i) < reached_) continue;
            const float d = distance(actor, at(i));
            if (d <= closest && slope(actor, at(i))) { closest = d; attach = i; }
        }
        if (attach == count_) return {Outcome::Disconnected};
        if (distant && closest > 3.f) return {Outcome::Far};
        // Include the approach to the trail. Never jump over a corner by
        // measuring only the straight line from the recruit to the player.
        float leg = closest;
        Plan best{Outcome::NoLeg};
        const bool extend = !short_only && gap >= 16.f && closest <= 2.f;
        const float limit = !extend ? max_leg : gap >= catch_up_gap ? catch_up_leg : straight_leg;
        for (size_t i = attach; i <= goal; ++i) {
            if (i != attach) leg += distance(at(i-1), at(i));
            if (leg > limit) break;
            const auto p = at(i);
            const float d = distance(actor, p);
            // Avoid crossing the player to reach an old trail point when
            // they double back toward a stationary recruit.
            const bool longer = leg > max_leg;
            if (longer && (!best || !straight(attach,i,actor,leg))) break;
            if (d < shortest) { ++best.short_step; continue; }
            if (flat(owner,p) < stop) { ++best.too_close; continue; }
            if (!slope(actor,p)) { ++best.slope_limit; continue; }
            if (d > gap || distance(owner,p)+1.f > gap) { ++best.no_gain; continue; }
            best.why = Outcome::Goal;
            best.target = p;
            best.route = leg > straight_leg ? Route::CatchUp : longer ? Route::Straight : Route::Normal;
        }
        if (!best && !moving) around_bend(attach,goal,closest,actor,owner,gap,best);
        if (!best && !moving && can_turn_) detour(attach,goal,closest,actor,owner,gap,best);
        if (!best && !moving && recover && !distant) rejoin(attach,goal,actor,owner,gap,best);
        return best;
    }

    Point last_goal() const noexcept { return previous_goal_; }
    // Replace a destination only on an approach to it. The next leg
    // must pass the old goal, continue forward and gain meaningful ground.
    // Corners and reversals are handled normally after the next idle.
    Plan extend(uint64_t game, Point owner, Point actor, Pace pace, bool short_only = false) const noexcept {
        const auto remaining = distance(actor, previous_goal_);
        const float lead = pace == Pace::Sprint ? 12.f : pace == Pace::Run ? 9.f : pace == Pace::Jog ? 6.f : 3.5f;
        // A two-unit initial step used to have no possible overlap:
        // 1.25 units of progress plus 0.8 remaining exceeded the leg.
        const bool start_step = pace == Pace::Walk && distance(from_, previous_goal_) < 3.f;
        if (!sent_game_ || !can_turn_ || advance(actor) < (start_step ? 1.f : 1.25f) ||
            remaining < (start_step ? 0.5f : 0.8f) || remaining > lead || flat(owner, previous_goal_) < stop + 3.f)
            return {Outcome::Backoff};
        const auto next = plan(game, owner, actor, true, false, short_only);
        if (!next || distance(*next, owner) + 2.5f > distance(previous_goal_, owner) ||
            distance(*next, actor) < remaining + 3.f) return {Outcome::NoLeg};
        const float span = distance(*next, actor);
        const float along = ((previous_goal_.x-actor.x)*(next->x-actor.x) +
            (previous_goal_.y-actor.y)*(next->y-actor.y) +
            (previous_goal_.z-actor.z)*(next->z-actor.z)) / span;
        if (along < remaining * 0.9f || remaining*remaining - along*along > 1.44f)
            return {Outcome::NoLeg};
        return next;
    }

    // An unavailable scope, rejected key or a nonzero game result never
    // counts as a failed walk. Only successful submissions start backoff.
    void sent(uint64_t game, Point actor, Point goal, Route route = Route::Normal) noexcept {
        attempts_ = sent_game_ && (std::max)(best_, advance(actor)) < 1.f ?
            (std::min)(attempts_ + 1, max_attempts) : 1;
        best_ = 0;
        previous_goal_ = goal;
        requested_ = 0;
        for (size_t i = count_; i > 0; --i) {
            if (distance(at(i-1), goal) <= 0.001f) {
                requested_ = ordinal(i-1);
                break;
            }
        }
        can_turn_ = route != Route::Corner && route != Route::Rejoin;
        sent_game_ = game;
        from_ = actor;
    }
};

// Track submissions separately from subsequent distance changes. A busy
// read can retry within this one signal. A queue submission never retries.
struct Recall {
    Point here{}, there{}, goal{};
    uint64_t since = 0, last = 0, sent = 0, accepted = 0;
    static constexpr uint64_t retry = 3000;
    static constexpr float limit = 20.f;
    static constexpr uint64_t settle(float gap) noexcept { return gap >= 30.f ? 16 : 30; }
    // Missing ground contact invalidates the quiet interval, even for
    // a short jump. Keep the last request and arrival check intact.
    void interrupt() noexcept { since = last = 0; }
    void sample(uint64_t now, Point player, Point actor) noexcept {
        if (!finite(player) || !finite(actor)) { interrupt(); return; }
        // Measure the recruit's stall independently of the player's run.
        // The destination still has to pass the grounded trail check.
        if (!last || now < last || now-last > 200 || distance(here,player)>2.5f || distance(there,actor)>0.016f) {
            since = now;
            there = actor;
        }
        here = player;
        last = now;
    }
    bool eligible(uint64_t now, Outcome reason, const Trail& path, Point player, Point actor, Point& target) const noexcept {
        const float gap = distance(player,actor);
        if (!since || now != last || now < since || now-since < settle(gap) ||
            (sent && (now < sent || now-sent < retry)) || !std::isfinite(gap) ||
            gap < 14.f || gap > 180.f) return false;
        const bool broken = reason == Outcome::PathFailed || (reason == Outcome::Behind && gap >= limit) ||
            reason == Outcome::Disconnected || reason == Outcome::Far ||
            reason == Outcome::Blocked || reason == Outcome::NoLeg ||
            (reason == Outcome::Backoff && path.attempts() >= 2 && now-since >= 2200);
        return broken && path.landing(player,target);
    }
    bool arrived(uint64_t now, Point actor) const noexcept {
        return sent && accepted >= sent && now >= accepted && now-accepted <= 2500 &&
            finite(actor) && distance(actor,goal) <= 2.f;
    }
};

struct Session {
    Recall recall{};
    Identity id{};
    Identity finished{};
    Trail trail{};
    uint64_t consumed = 0, last_check = 0, last_busy = 0, sent_tick = 0, last_report = 0;
    uint64_t recruit_tick = 0, held_idle = 0, air_idle = 0;
    Point last_recruit{};
    unsigned queue_samples = 0;
    uint16_t owner_row = UINT16_MAX;
    uint32_t offers = 0, queued = 0, closer = 0;
    bool progress_reported = false, delayed_reported = false;
    Outcome previous = Outcome::Missing;
    bool stopped = false;
    bool disabled = false;
    Pace pace = Pace::Walk;
    uint64_t stride = 0, last_approach = 0;
    bool transition_bound = false, last_redirect = false;
    unsigned no_leg = 0;
    uint64_t first_miss = 0;
    bool recover(const Signal& s) const noexcept {
        return !s.moving && ready(s) && no_leg >= 2 && s.game_ms > first_miss &&
            s.game_ms - first_miss >= 1000;
    }
    bool bind_stride(const Signal& s, uint64_t now) noexcept {
        if (!s.moving || !queued || !ready(s) || s.tick < sent_tick || s.tick - sent_tick > Signal::freshness ||
            now < s.tick || now - s.tick > Signal::max_stride) return false;
        // A conditional CheckPath may arrive one frame after the four
        // wait transitions. Only the immediately adjacent selection wins.
        if ((!stride || (transition_bound && !s.transition && s.serial == stride+1)) &&
            now - s.tick <= Signal::freshness) {
            stride = s.serial;
            transition_bound = s.transition;
        }
        return stride == s.serial;
    }

    void start(Identity next) noexcept {
        const bool latch = disabled;
        const auto check = last_check;
        const auto ended = id ? id : finished;
        *this = {};
        id = next;
        finished = ended;
        stopped = bool(next) && next == ended;
        last_check = check;
        disabled = latch;
    }
    // A long gap cannot distinguish a jump from normal movement. Do
    // latch implausibly large displacement between adjacent observations.
    bool continuous(uint64_t tick, Point actor) noexcept {
        if (!finite(actor) || !tick) return false;
        if (recall.arrived(tick, actor)) {
            recall.accepted = 0;
            recruit_tick = stride = last_approach = sent_tick = 0;
            progress_reported = delayed_reported = transition_bound = last_redirect = false;
            no_leg = 0;
            pace = Pace::Walk;
            trail = {};
        }
        if (queued && recruit_tick && tick > recruit_tick && tick - recruit_tick <= 500 &&
            distance(last_recruit, actor) > 3.f + 0.03f * float(tick - recruit_tick)) {
            disabled = true;
            return false;
        }
        last_recruit = actor;
        recruit_tick = tick;
        trail.progress(actor);
        return true;
    }
    bool sample_due(uint64_t now) const noexcept {
        constexpr uint64_t at[]{50, 200, 1000, 1800, 3000, 5000};
        return queued && sent_tick && now > sent_tick && queue_samples < std::size(at) &&
            now - sent_tick >= at[queue_samples];
    }
    // A row of zero is a valid controlled character. Never transfer an
    // existing trail to another character that shares the player key.
    bool control(uint16_t row) noexcept {
        if (stopped || disabled || !id || row == UINT16_MAX) return false;
        if (owner_row == UINT16_MAX) owner_row = row;
        if (owner_row != row) stopped = true;
        return !stopped;
    }
    bool ready(const Signal& s) const noexcept {
        return !disabled && !stopped && id && s.id == id && s.serial && consumed != s.serial;
    }
    // Sample independently of the next idle event. Entering a movement
    // package may itself stop idle callbacks. Progress is an observation.
    bool observe(uint64_t now, Point actor) noexcept {
        if (!queued || !sent_tick || now <= sent_tick || stopped || disabled || !finite(actor)) return false;
        trail.progress(actor);
        if (!progress_reported && trail.peak() >= 1.f) {
            progress_reported = true;
            ++closer;
            return true;
        }
        if (progress_reported || delayed_reported || now - sent_tick < 2500) return false;
        delayed_reported = true;
        return true;
    }
    bool finish(const Signal& s, Outcome outcome, Point actor, Point goal, Route route = Route::Normal) noexcept {
        if (!ready(s)) return false;
        if (outcome == Outcome::Busy || outcome == Outcome::Missing) {
            if (s.serial == last_busy) return false;
            last_busy = s.serial;
            return true;
        }
        consumed = s.serial;
        ++offers;
        if (!s.moving && outcome == Outcome::NoLeg) {
            if (!no_leg || s.game_ms < first_miss) {
                first_miss = s.game_ms;
                no_leg = 0;
            }
            ++no_leg;
        } else no_leg = 0;
        if (outcome == Outcome::Queued) {
            last_redirect = s.moving;
            stride = last_approach = 0;
            transition_bound = false;
            trail.sent(s.game_ms, actor, goal, route);
            sent_tick = (std::max)(s.tick, last_check);
            queue_samples = 0;
            progress_reported = delayed_reported = false;
            ++queued;
        }
        if (outcome == Outcome::Layout || outcome == Outcome::Fault) disabled = true;
        if (outcome == Outcome::Rejected || outcome == Outcome::Roster || outcome == Outcome::ControlChanged)
            stopped = true;
        if (outcome == Outcome::Cutscene) trail.break_path();
        const bool changed = previous != outcome;
        previous = outcome;
        return offers <= 2 || changed || outcome == Outcome::Queued || offers % 5 == 0;
    }
};
} // namespace bsx::lua::companions::walk
