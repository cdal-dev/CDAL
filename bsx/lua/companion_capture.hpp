// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "companion_reader.hpp"
#include "companion_follow.hpp"
#include <iterator>
#include <string>

namespace bsx::lua::companions {
struct Observation {
    uint32_t sequence, owner, thread, count;
    uint16_t rows[BSX_COMPANIONS_ACTIVE_MAX];
    uint8_t types[BSX_COMPANIONS_ACTIVE_MAX];
    uint8_t mode;
    bool server;
};
struct Trace { Observation add, remove; };

// The bounded diagnostic queue is separate from the current world's Lua
// observations. It has no actor pointers, tickets, or authority to issue orders.
enum class CaptureKind {
    Add, Remove, LoadRequest, SaveLoad, Ready, Stop, SupportUnlock, SupportEligibility,
    SlotRefresh, SlotAction, SlotInput, SupportLogout, SupportLogoutCall,
    SupportUnspawnSend, SupportUnspawnCost, SupportAiLogout, SupportAiSelect,
    TimerRequest, TimerApply, TimerRemove, SupportDistance, SupportFormation
};
struct QuickSlot {
    uint16_t row = UINT16_MAX;
    uint8_t support = 0, cached_open = 0;
    // Sampled only for the support control on input or wheel close.
    uint16_t group = UINT16_MAX;
    uint8_t input = 0, self = 0, select_enabled = 0, skip_action = 0, visible = 0;
    bool operator==(const QuickSlot& b) const noexcept {
        return row == b.row && support == b.support && cached_open == b.cached_open &&
               group == b.group && input == b.input && self == b.self && select_enabled == b.select_enabled &&
               skip_action == b.skip_action && visible == b.visible;
    }
};

// All three methods take the control in RCX. Read only scalar fields while the
// caller owns it. In particular, Slot168 has not refreshed cached_open yet.
template<class Read>
bool copy_quick_slot(uintptr_t control, uintptr_t expected, QuickSlot& out, Read read,
                     CaptureKind kind = CaptureKind::SlotRefresh, uint8_t input = 0) noexcept {
    constexpr uintptr_t row = 0x180, support = 0x1a8, cached_open = 0x1ad;
    if (!control || !expected || control > UINTPTR_MAX - cached_open) return false;
    uintptr_t element = 0;
    auto sample = [&](QuickSlot& value) {
        uintptr_t vt = 0;
        if (!read(control, vt) || vt != expected || !read(control + row, value.row) ||
            !read(control + support, value.support) || value.support > 1 ||
            !read(control + cached_open, value.cached_open) || value.cached_open > 1) return false;
        if (!value.support || kind == CaptureKind::SlotRefresh) return true;
        constexpr uintptr_t group = 0x17c, self = 0x17e, select = 0x1aa, skip = 0x1ac;
        if (!read(control + group, value.group) || !read(control + self, value.self) || value.self > 1 ||
            !read(control + select, value.select_enabled) || value.select_enabled > 1 ||
            !read(control + skip, value.skip_action) || value.skip_action > 1) return false;
        if (kind == CaptureKind::SlotInput) value.input = input;
        if (kind != CaptureKind::SlotAction || value.skip_action) return true;
        // Slot170 checks this child only after the skip flag. Never retain it.
        constexpr uintptr_t child = 0x148, shown = 0xbc;
        uintptr_t p = 0;
        if (!read(control + child, p) || !p || p > UINTPTR_MAX - shown ||
            (element && p != element) || !read(p + shown, value.visible)) return false;
        element = p;
        return true;
    };
    QuickSlot first{}, again{};
    if (!sample(first) || !sample(again) || !(first == again)) return false;
    out = first;
    return true;
}
struct SupportCheck {
    uint32_t subject = 0, other = 0;
    uint8_t result = 2;
};
struct LogoutHints {
    uint32_t caller = 0, cost = 0, dispatch = 0, origin = 0;
};
struct UnspawnHints {
    uint32_t caller = 0, origin = 0, parent80 = 0, parentA0 = 0, member = 0;
};
struct AiAction {
    uint32_t words[5]{};
    bool operator==(const AiAction& other) const noexcept {
        for (size_t i = 0; i < std::size(words); ++i)
            if (words[i] != other.words[i]) return false;
        return true;
    }
};

// 5272 gets its AI component through the execution context, before the
// game obtains a scope. Never follow the mutable clan or AI program here.
// Check the receiver against server slot 66 and the actor's back link.
template<class Read>
uint32_t ai_actor(uintptr_t context, uintptr_t server_slot, Read read, uintptr_t handle = 0x70) noexcept {
    constexpr uintptr_t owner = 8, key = 0x60, components = 0x68;
    constexpr uintptr_t ai = 0x58, slot = 66 * sizeof(uintptr_t);
    auto field = [&](uintptr_t p, uintptr_t off, auto& out) {
        return p && p <= UINTPTR_MAX - off && read(p + off, out);
    };
    uintptr_t h = 0, component = 0, table = 0, target = 0, actor = 0, parts = 0, again = 0;
    uint32_t id = 0;
    if (!server_slot || !field(context, handle, h) || !field(h, 0, component) ||
        !field(component, 0, table) || !field(table, slot, target) || target != server_slot ||
        !field(component, owner, actor) || !field(actor, key, id) || !id ||
        !field(actor, components, parts) || !field(parts, ai, again) || again != component ||
        !field(h, 0, again) || again != component) return 0;
    return id;
}

template<class Read>
bool action_words(uintptr_t block, AiAction& out, Read read) noexcept {
    AiAction first{}, second{};
    if (!block || block > UINTPTR_MAX - sizeof first.words ||
        !read(block, first.words) || !read(block, second.words) ||
        !(first == second)) return false;
    out = first;
    return true;
}
template<class Read>
bool ai_action(uintptr_t frame, AiAction& out, Read read) noexcept {
    constexpr uintptr_t current = 0x3ac;
    return frame && frame <= UINTPTR_MAX - current && action_words(frame + current, out, read);
}
// 5270 receives a selector in R8. Its direct caller reads five consecutive
// words and keeps the actor key in another local. Check the caller's stack
// bounds and identity before copying only those words.
template<class Read>
bool ai_selection(uintptr_t block, uintptr_t bottom, uintptr_t top, uint32_t key,
                  AiAction& out, Read read) noexcept {
    constexpr uintptr_t actor = 0x120; // caller RBP+D0 relative to RBP-50
    uint32_t id = 0;
    if (!key || !bottom || block < bottom || block >= top || top - block < actor + sizeof id ||
        !read(block + actor, id) || id != key) return false;
    return action_words(block, out, read);
}

// Scalar evidence only. A server application request is not a successful
// application. Both clocks are in game milliseconds, not GetTickCount64.
struct TimerSample {
    static constexpr uint32_t skill = 52051; // installed Active_MercenaryTimer key
    uint64_t start = 0, end = 0;
    uint32_t uid = 0, index = 0, level = 0, actor_a = 0, actor_b = 0;
    uint16_t row = UINT16_MAX;
    // Diagnostic arithmetic only. Model one extra interval on the incoming
    // record before scheduling. Never edit a stored record or reapply a buff.
    uint64_t preview_end(uint32_t key) const noexcept {
        constexpr uint64_t interval = 30000;
        if (!key || key == UINT32_MAX || actor_a != key || actor_b != key || row == UINT16_MAX ||
            uid != UINT32_MAX || level != 1 || index || !start || start > INT64_MAX - 2*interval ||
            end != start + interval) return 0;
        return end + interval;
    }
    bool operator==(const TimerSample& other) const noexcept {
        return start == other.start && end == other.end && uid == other.uid && row == other.row &&
            index == other.index && level == other.level && actor_a == other.actor_a && actor_b == other.actor_b;
    }
};
enum class DistanceActor : uint8_t { Unread, Normal, ChildOnly, Other };
inline const char* distance_actor_label(DistanceActor type) noexcept {
    switch (type) {
    case DistanceActor::Normal: return "normal";
    case DistanceActor::ChildOnly: return "child-only";
    case DistanceActor::Other: return "other";
    default: return "unread";
    }
}
// One server request and its matching receipt define a single interval.
// PC ticks control freshness. The skill timestamps share the game's clock.
struct SupportWindow {
    static constexpr uint64_t min_ms = 30000, max_ms = 300000;
    // A single, explicitly armed private trial may use the session backstop.
    // Never admit a longer data-pack duration as an ordinary wheel interval.
    static constexpr uint64_t manual_ms = 12ull * 60 * 60 * 1000;
    TimerSample request{};
    uint64_t sent = 0, applied = 0; // PC ticks for pairing and diagnostic latency only
    uint64_t started_game = 0, last_game = 0;
    bool closed = false;
    uint8_t reported = 0;
    uint16_t deferred_interval = 0;
    DistanceActor actor_type{};
    bool manual = false;

    static uint64_t duration(const TimerSample& t) noexcept {
        if (!t.start || t.end <= t.start || t.end > INT64_MAX) return 0;
        const auto ms = t.end - t.start;
        // Stock and the whole-second settings accepted by support_duration.py.
        return (ms >= min_ms && ms <= max_ms && ms % 1000 == 0) || ms == manual_ms ? ms : 0;
    }

    void note(CaptureKind kind, const TimerSample& t, uint32_t actor,
              uint64_t since_wheel, uint64_t now) noexcept {
        if (closed) return;
        if (!actor || actor == UINT32_MAX || t.actor_a != actor || t.actor_b != actor ||
            t.level != 1 || t.index || !t.uid || t.uid == UINT32_MAX ||
            !duration(t) || (duration(t) == manual_ms) != manual ||
            !now || since_wheel > 8000) { closed = true; return; }
        if (kind == CaptureKind::TimerRequest && t.row != UINT16_MAX && !sent) {
            request = t;
            sent = now;
            return;
        }
        // Client acknowledgements have no row. Both probes validated the skill key.
        auto expected = request;
        expected.row = UINT16_MAX;
        if (kind == CaptureKind::TimerApply && sent && !applied && now >= sent &&
            now - sent <= 2000 && t == expected) applied = now;
        else closed = true;
    }
    bool paired(uint64_t now) const noexcept {
        const auto ms = duration(request);
        return !closed && applied && now >= applied && ms && (ms == manual_ms) == manual;
    }
    // Both samples are from the same native millisecond getter at server
    // sites. Compare differences, never a PC tick or a biased client timestamp.
    bool active(uint64_t now, uint64_t game_ms) const noexcept {
        return paired(now) && started_game && game_ms >= started_game && game_ms >= last_game &&
            game_ms - started_game < duration(request);
    }
};

struct TimerTables {
    uintptr_t server = 0, manager_slot = 0, manager_vt = 0;
};
template<class Read>
uint32_t skill_actor(uintptr_t component, uintptr_t expected, Read read, uintptr_t* actor_table = nullptr) noexcept {
    constexpr uintptr_t owner = 8, key = 0x60, components = 0x68, skill = 0xf0;
    uintptr_t vt = 0, actor = 0, parts = 0, again = 0;
    uint32_t id = 0;
    if (!component || component > UINTPTR_MAX - owner ||
        (expected && (!read(component, vt) || vt != expected)) ||
        !read(component + owner, actor) || !actor || actor > UINTPTR_MAX - components ||
        !read(actor + key, id) || !id || !read(actor + components, parts) || !parts ||
        parts > UINTPTR_MAX - skill || !read(parts + skill, again) || again != component) return 0;
    // Optional evidence from the server request. An unreadable table must
    // leave the ordinary timer observation intact. No actor pointer escapes.
    if (actor_table) {
        uintptr_t table = 0;
        *actor_table = read(actor, table) && read(component + owner, again) && again == actor ? table : 0;
    }
    return id;
}
template<class Read>
bool timer_record(uintptr_t r, TimerTables tables, TimerSample& v, Read read) noexcept {
    constexpr uintptr_t skill_row = 0xe8, buff_row = 0xea, start = 0x118, end = 0x120;
    constexpr uintptr_t uid = 0x130, index = 0x134, actor_a = 0x138, actor_b = 0x13c, level = 0x144;
    constexpr uintptr_t entries = 0x18, count = 0x20, stride = 0x30, row_ptr = 0x20;
    uintptr_t manager = 0, vt = 0, rows = 0, data = 0;
    uint16_t buff = 0, key = 0;
    uint32_t size = 0;
    if (!tables.manager_slot || !tables.manager_vt || !r || r > UINTPTR_MAX - 0x150 ||
        !read(r + buff_row, buff) || buff != UINT16_MAX ||
        !read(r + skill_row, v.row) || v.row == UINT16_MAX ||
        !read(tables.manager_slot, manager) || !manager || manager > UINTPTR_MAX - count ||
        !read(manager, vt) || vt != tables.manager_vt || !read(manager + count, size) ||
        size > 65536 || v.row >= size || !read(manager + entries, rows) || !rows ||
        rows > UINTPTR_MAX - size * stride || !read(rows + v.row * stride + row_ptr, data) ||
        !data || !read(data, key) || key != TimerSample::skill) return false;
    return read(r + start, v.start) && read(r + end, v.end) && read(r + uid, v.uid) &&
        read(r + index, v.index) && read(r + level, v.level) &&
        read(r + actor_a, v.actor_a) && read(r + actor_b, v.actor_b);
}
template<class Read>
bool timer_request(uintptr_t args, TimerTables tables, TimerSample& v, Read read) noexcept {
    uintptr_t record = 0;
    return args && read(args,record) && timer_record(record,tables,v,read);
}
template<class Read>
bool timer_ack(uintptr_t wire, TimerSample& v, Read read) noexcept {
    constexpr uintptr_t level = 8, index = 0xc, uid = 0x10, actor_a = 0x14, actor_b = 0x18;
    constexpr uintptr_t start = 0x38, end = 0x40;
    uint32_t skill = 0;
    return wire && wire <= UINTPTR_MAX - end - sizeof v.end &&
        read(wire, skill) && skill == TimerSample::skill &&
        read(wire + start, v.start) && read(wire + end, v.end) && read(wire + uid, v.uid) &&
        read(wire + index, v.index) && read(wire + level, v.level) &&
        read(wire + actor_a, v.actor_a) && read(wire + actor_b, v.actor_b);
}
enum class DistanceDecision : uint8_t {
    None, Inside, Deferred, Elapsed, Stale, Clock, Actor, Type, RequestType, LogoutSlot, Key, Parts, Status, Row,
    DeadFlag, Radius, Member, Owner, Hire, Changed
};
inline const char* distance_label(DistanceDecision d) noexcept {
    using D = DistanceDecision;
    switch (d) {
    case D::Inside: return "inside";
    case D::Deferred: return "deferred";
    case D::Elapsed: return "elapsed";
    case D::Stale: return "unverified check=freshness";
    case D::Clock: return "unverified check=game-clock";
    case D::Actor: return "unverified check=actor";
    case D::Type: return "unverified check=actor-type";
    case D::RequestType: return "unverified check=request-type";
    case D::LogoutSlot: return "unverified check=logout-slot";
    case D::Key: return "unverified check=key";
    case D::Parts: return "unverified check=components";
    case D::Status: return "unverified check=status";
    case D::Row: return "unverified check=row";
    case D::DeadFlag: return "unverified check=dead-flag";
    case D::Radius: return "unverified check=radius";
    case D::Member: return "unverified check=member";
    case D::Owner: return "unverified check=owner";
    case D::Hire: return "unverified check=hire";
    case D::Changed: return "unverified check=stability";
    default: return "unverified";
    }
}
struct CaptureRecord {
    CaptureKind kind{};
    uint64_t tick = 0;
    uint32_t serial = 0;
    uint32_t return_rva = 0;
    uint8_t logout_reason = 0;
    DistanceDecision distance_decision{};
    DistanceActor distance_actor{};
    uint8_t distance_result = 0;
    uint64_t distance_elapsed_ms = 0;
    uint64_t distance_duration_ms = 0;
    uint64_t distance_game_ms = 0;
    float distance_radius = 0;
    uint8_t formation_slots = 0;
    bool formation_component = false;
    uint32_t formation_key = 0;
    FollowStats follow{};
    LogoutHints hints{};
    UnspawnHints unspawn{};
    AiAction action{};
    TimerSample timer{};
    const char* stay_check = nullptr; // static diagnostic label, no game pointer
    uint64_t preview_end = 0;
    uint64_t wheel_tick = 0;
    bool loading = false;
    SupportCheck check{};
    QuickSlot slot{};
    Observation call{};
    uint32_t actors[BSX_COMPANIONS_ACTIVE_MAX]{};
    uint64_t numbers[BSX_COMPANIONS_ACTIVE_MAX]{};
    uint8_t fixed[BSX_COMPANIONS_ACTIVE_MAX]{};
};

// Keep only an image-relative return site. A chained or unreadable caller
// is unknown. This is diagnostic evidence, never a lookup or hook target.
template<class Read>
uint32_t return_site(uintptr_t stack, uintptr_t base, uint32_t size, Read read) noexcept {
    uintptr_t pc = 0;
    if (!stack || !base || !size || !read(stack, pc) || pc <= base || pc - base >= size) return 0;
    return static_cast<uint32_t>(pc - base);
}

template<class Read>
auto stack_sites(uintptr_t stack, uintptr_t bottom, uintptr_t top, uintptr_t base,
                 uint32_t size, Read read) noexcept {
    return [=](uintptr_t offset) -> uint32_t {
        if (!stack || stack < bottom || stack >= top || offset >= top - stack ||
            top - stack - offset < sizeof(uintptr_t)) return 0;
        return return_site(stack + offset, base, size, read);
    };
}

// At entry to the body of 6214 the forwarding jump has preserved the
// caller's return address at [RSP]. Read it before any function hook runs.
// Only the optional outer hints depend on the inspected Win64 frame sizes.
template<class Read>
LogoutHints logout_hints(uintptr_t stack, uintptr_t bottom, uintptr_t top, uintptr_t base,
                         uint32_t size, Read read) noexcept {
    const auto at = stack_sites(stack, bottom, top, base, size, read);
    LogoutHints hints{};
    hints.caller = at(0);
    if (!hints.caller) return hints;
    // The timer handler needs only two sites. A third has meaning only
    // after proving the allocation fallback offline.
    constexpr uintptr_t helper = 0x1e0, cost = helper + 0x50, dispatch = cost + 0x50;
    hints.cost = at(helper);
    if (hints.cost) hints.dispatch = at(cost);
    if (hints.dispatch) hints.origin = at(dispatch);
    return hints;
}

// The dispatcher also handles many unrelated messages. The sender saves the
// hire in RBX. Check the actual wire fields before accepting the event owner.
template<class Read>
bool unspawn_message(uintptr_t event, uint64_t hire, uint32_t& owner, Read read) noexcept {
    constexpr uintptr_t owner_key = 0x50, length = 0x68, data = 0x70;
    constexpr uint16_t unspawn = 0x80f, bytes = 11;
    uintptr_t payload = 0;
    uint32_t key = 0;
    uint16_t size = 0, type = 0;
    uint8_t marker = 0;
    uint64_t number = 0;
    if (!(event && event <= UINTPTR_MAX - data && hire && hire != UINT64_MAX &&
        read(event + length, size) && size == bytes && read(event + owner_key, key) && key &&
        read(event + data, payload) && payload && payload <= UINTPTR_MAX - bytes &&
        read(payload, type) && type == unspawn && read(payload + 2, marker) && marker == 0xff &&
        read(payload + 3, number) && number == hire)) return false;
    owner = key;
    return true;
}

template<class Site>
UnspawnHints unspawn_hints(bool sending, Site at) noexcept {
    UnspawnHints h{};
    h.caller = at(0);
    if (!sending || !h.caller) return h;
    // The sender frame is 0x50 including the return address. Only interpret
    // the outer slots after checking the actual call instruction offline.
    constexpr uintptr_t sender = 0x50, clan = 0x80, member = 0x80, actor = 0xa0;
    h.origin = at(sender);
    if (h.origin) {
        h.parent80 = at(sender + clan);
        h.parentA0 = at(sender + actor);
        if (h.parent80) h.member = at(sender + clan + member);
    }
    return h;
}

// CheckGamePlayVariable receives a row ordinal. Only the resolved definition
// key identifies the interaction gate. Never assume a fixed row or load it.
template<class Read>
bool support_variable(uintptr_t cell, uint16_t index, Read read) noexcept {
    constexpr uint32_t support_key = 1000036; // GamePlayVariableInfo, GameContentOpen_Hyosi
    constexpr uintptr_t stride = 0x30;
    uintptr_t table = 0, dir = 0, row = 0, again = 0;
    uint32_t count = 0, key = 0;
    if (!cell || !read(cell, table) || !table || table > UINTPTR_MAX - 0x28 ||
        !read(table + 0x20, count) || count > UINT16_MAX || index >= count ||
        !read(table + 0x18, dir) || !dir || dir > UINTPTR_MAX - count * stride) return false;
    const auto entry = dir + index * stride + 0x20;
    return read(entry, row) && row && read(row, key) && key == support_key &&
           read(entry, again) && again == row && read(table + 0x18, again) && again == dir &&
           read(cell, again) && again == table;
}

// Input is the caller's span, not the mutable clan storage. An empty add
// span is significant. The native path can resolve the separate called list.
template<class Read>
bool copy_arguments(CaptureRecord& record, uintptr_t span, Read read) noexcept {
    auto& e = record.call;
    const bool add = record.kind == CaptureKind::Add;
    const uintptr_t stride = add ? layout::member_stride : sizeof(uint16_t);
    uintptr_t base = 0;
    if (!span || span > UINTPTR_MAX - 12 || !read(span, base) || !read(span + 8, e.count) ||
        e.count > BSX_COMPANIONS_ACTIVE_MAX || (e.count && (!base || base > UINTPTR_MAX - stride * e.count)))
        return false;
    for (uint32_t i = 0; i < e.count; ++i) {
        const auto p = base + stride * i;
        if (!read(p, e.rows[i])) return false;
        if (add && (!read(p + 4, record.actors[i]) || !read(p + 8, e.types[i]) ||
                    !read(p + 0x10, record.numbers[i]) || !read(p + 0x18, record.fixed[i]))) return false;
    }
    return true;
}

// Serialize these operations under the probe lock. Hook writers use try-lock.
// Only explicit diagnostic polling may bridge a load. Regular Lua visibility
// always expires in two seconds and resets on every boundary.
struct Capture {
    static constexpr uint32_t capacity = 16;
    static constexpr uint64_t poll_ms = 2000, load_ms = 30000;
    uint64_t live_until = 0, log_until = 0;
    uint32_t head = 0, size = 0, serial = 0, overwritten = 0;
    bool loading = false;
    Trace live{};
    CaptureRecord pending[capacity]{};
    struct RecentCheck {
        uint64_t tick{};
        CaptureKind kind{};
        SupportCheck check{};
    };
    RecentCheck recent[16]{};
    uint32_t cursor = 0;
    struct RecentSlot {
        uint64_t tick{};
        CaptureKind kind{};
        QuickSlot slot{};
    };
    RecentSlot slots[32]{};
    uint32_t slot_cursor = 0;
    struct WatchedHire {
        uint64_t number = 0, verified_until = 0;
        uint32_t actor = 0;
    };
    WatchedHire watched[BSX_COMPANIONS_ACTIVE_MAX]{};
    uint32_t watch_owner = 0, watch_count = 0;
    uint64_t roster_until = 0;
    // Diagnostic correlation only. An idle registration at camp or after
    // loading must never be treated as evidence of a wheel summon.
    struct WheelTrial {
        uint64_t hire = 0, tick = 0;
        uint32_t owner = 0, actor = 0;
        uint16_t row = UINT16_MAX;
        bool timer_seen = false;
        SupportWindow window{};
        uint64_t formation_tick = 0;
        FollowStats follow{};
    } trial{};

    uint64_t until() const noexcept { return live_until > log_until ? live_until : log_until; }
    bool follow_verified(uint32_t key, uint64_t now) const noexcept {
        return !loading && key && now < log_until && now < roster_until && trial.tick &&
            trial.actor == key && trial.owner == watch_owner && trial.owner != key && watch_count == 1 &&
            watched[0].actor == key && watched[0].number == trial.hire && now < watched[0].verified_until &&
            trial.window.paired(now) && trial.window.started_game && trial.follow.enabled;
    }
    void poll(uint64_t now, bool diagnostics, Trace& out) noexcept {
        if (now >= live_until) live = {};
        if (diagnostics && now >= log_until) clear_checks();
        live_until = now + poll_ms;
        if (diagnostics) log_until = live_until;
        out = live;
    }
    void clear_checks() noexcept {
        trial = {};
        watch_owner = watch_count = 0;
        for (auto& item : recent) item = {};
        cursor = 0;
        for (auto& item : slots) item = {};
        slot_cursor = 0;
    }
    // list() supplies current registrations. Only a separate verified actor
    // lookup for this owner and full hire number can arm a logout sample.
    void roster(const Snapshot& s, const SupportHires& support, uint64_t now) noexcept {
        const auto old_count = watch_owner == s.owner_key && now < roster_until ? watch_count : 0u;
        const auto previous = trial;
        trial = {};
        watch_owner = watch_count = 0;
        if (loading || now >= log_until || !s.owner_key || !support.known ||
            support.count > BSX_COMPANIONS_ACTIVE_MAX || s.count > BSX_COMPANIONS_MAX) return;
        WatchedHire next[BSX_COMPANIONS_ACTIVE_MAX]{};
        for (uint32_t i = 0; i < support.count; ++i) {
            const auto* e = find(s, support.numbers[i]);
            if (!e || !e->actor_key || e->actor_key == s.owner_key) continue;
            bool ambiguous = false;
            for (uint32_t j = 0; j < s.count; ++j)
                if (&s.entries[j] != e && s.entries[j].actor_key == e->actor_key) ambiguous = true;
            if (ambiguous) continue;
            auto& w = next[watch_count++];
            w.actor = e->actor_key;
            w.number = e->mercenary_no;
            for (uint32_t j = 0; j < old_count; ++j)
                if (watched[j].actor == w.actor && watched[j].number == w.number)
                    w.verified_until = watched[j].verified_until;
        }
        for (uint32_t i = 0; i < watch_count; ++i) watched[i] = next[i];
        if (support.count == 1 && !s.active_count && !s.called_count) {
            const auto* e = find(s, support.numbers[0]);
            if (e && e->membership_known && !e->accompanying && valid_number(e->mercenary_no) &&
                e->character_row != UINT16_MAX) {
                const bool continuous = now < roster_until && previous.owner == s.owner_key &&
                    previous.hire == e->mercenary_no && previous.row == e->character_row &&
                    previous.tick && now >= previous.tick;
                if (!e->actor_key) {
                    trial = {e->mercenary_no, 0, s.owner_key, 0, e->character_row};
                    if (continuous && !previous.actor && now - previous.tick <= 5000) trial.tick = previous.tick;
                } else if (continuous && watch_count == 1 &&
                           (previous.actor ? previous.actor == e->actor_key : now - previous.tick <= 5000)) {
                    trial = previous;
                    trial.actor = e->actor_key;
                }
            }
        }
        watch_owner = s.owner_key;
        roster_until = now + poll_ms;
    }
    void verify(const Snapshot& s, uint32_t key, uint64_t now) noexcept {
        if (loading || now >= log_until || now >= roster_until || !key || !watch_owner || s.owner_key != watch_owner ||
            s.count > BSX_COMPANIONS_MAX) return;
        for (uint32_t i = 0; i < watch_count; ++i) {
            auto& w = watched[i];
            if (w.actor != key) continue;
            const auto* e = find(s, w.number);
            if (trial.actor == key && trial.window.applied && now >= w.verified_until)
                trial.window.closed = true;
            w.verified_until = e && e->actor_verified && e->actor_key == key ? now + poll_ms : 0;
            if (trial.actor == key && (!w.verified_until || e->character_row != trial.row))
                trial.window.closed = true;
        }
    }
    const WatchedHire* support_match(uint32_t key, uint64_t now) const noexcept {
        if (loading || !watch_owner || !key || watch_count > std::size(watched) ||
            now >= log_until || now >= roster_until) return nullptr;
        const WatchedHire* match = nullptr;
        for (uint32_t i = 0; i < watch_count; ++i) {
            if (watched[i].actor != key) continue;
            if (match) return nullptr;
            match = &watched[i];
        }
        return match && now < match->verified_until ? match : nullptr;
    }
    template<class Sample>
    bool record_support(CaptureKind kind, uint32_t key, uint32_t thread, uint32_t caller,
                        uint64_t now, Sample sample) noexcept {
        const auto* match = support_match(key, now);
        if (!thread || !match) return false;
        CaptureRecord record{};
        if (!sample(record)) return false;
        record.kind = kind;
        record.tick = now;
        record.call.owner = watch_owner;
        record.call.thread = thread;
        record.return_rva = caller;
        record.actors[0] = key;
        record.numbers[0] = match->number;
        if (trial.tick && trial.owner == watch_owner && trial.hire == match->number &&
            trial.actor == key && now >= trial.tick) record.wheel_tick = trial.tick;
        if (record.wheel_tick && (kind == CaptureKind::TimerRequest || kind == CaptureKind::TimerApply ||
                                  kind == CaptureKind::TimerRemove)) {
            trial.window.note(kind, record.timer, key, now - trial.tick, now);
            if (kind == CaptureKind::TimerRequest && !trial.window.closed) {
                trial.window.actor_type = record.distance_actor;
                trial.window.started_game = trial.window.last_game = record.distance_game_ms;
            }
            if (!trial.timer_seen && kind == CaptureKind::TimerRequest && now - trial.tick <= 8000)
                record.preview_end = record.timer.preview_end(key);
            trial.timer_seen = true;
        }
        if (record.wheel_tick && kind == CaptureKind::SupportAiLogout) trial.window.closed = true;
        if (record.wheel_tick && (kind == CaptureKind::SupportFormation || kind == CaptureKind::TimerRemove))
            record.follow = trial.follow;
        append(record);
        return true;
    }
    // These two probes see an owner and full hire, unlike Logout which
    // receives an actor. Bind them only to a unique, freshly verified pair.
    template<class GetHints>
    bool record_unspawn(CaptureKind kind, uint32_t owner, uint64_t hire, uint64_t now,
                        uint32_t thread, GetHints get_hints) noexcept {
        if ((kind != CaptureKind::SupportUnspawnSend && kind != CaptureKind::SupportUnspawnCost) ||
            loading || now >= log_until || now >= roster_until || !thread || !owner ||
            owner != watch_owner || !hire || hire == UINT64_MAX) return false;
        const WatchedHire* match = nullptr;
        for (uint32_t i = 0; i < watch_count; ++i) {
            if (watched[i].number != hire) continue;
            if (match) return false;
            match = &watched[i];
        }
        if (!match || !match->actor || now >= match->verified_until) return false;
        CaptureRecord record{};
        record.kind = kind;
        record.tick = now;
        record.call.owner = owner;
        record.call.thread = thread;
        record.actors[0] = match->actor;
        record.numbers[0] = hire;
        record.unspawn = get_hints();
        if (trial.actor == match->actor) trial.window.closed = true;
        append(record);
        return true;
    }
    // Keep requests separate from DoLogout. A filter can consume a request,
    // and an inlined removal can reach DoLogout without passing through 6214.
    template<class GetHints>
    bool record_logout(CaptureKind kind, uint32_t key, uint8_t reason, uint32_t site,
                       uint64_t now, uint32_t thread, GetHints get_hints) noexcept {
        if (kind == CaptureKind::SupportLogoutCall) {
            if ((reason != 89 && reason != 25) || !thread) return false;
        } else if (kind != CaptureKind::SupportLogout) return false;
        if (loading || now >= log_until || now >= roster_until || !key || !watch_owner) return false;
        for (uint32_t i = 0; i < watch_count; ++i) {
            const auto& w = watched[i];
            if (w.actor != key || now >= w.verified_until) continue;
            CaptureRecord record{};
            record.kind = kind;
            record.tick = now;
            record.call.owner = watch_owner;
            record.call.thread = thread;
            record.actors[0] = key;
            record.numbers[0] = w.number;
            record.logout_reason = reason;
            record.return_rva = site;
            if (kind == CaptureKind::SupportLogoutCall) {
                if (reason == 25) record.hints.caller = get_hints().caller;
                else record.hints = get_hints();
            }
            if (trial.actor == key) trial.window.closed = true;
            append(record);
            return true;
        }
        return false;
    }
    bool logout(uint32_t key, uint8_t reason, uint32_t site, uint64_t now, uint32_t thread = 0) noexcept {
        return record_logout(CaptureKind::SupportLogout, key, reason, site, now, thread, [] { return LogoutHints{}; });
    }
    // Several controls can share a row, including the empty sentinel. Report
    // distinct flag combinations without retaining UI pointers or counting slots.
    bool quick_slot(CaptureKind kind, QuickSlot slot, uint64_t now, bool routed = false) noexcept {
        if (loading || now >= log_until ||
            (kind != CaptureKind::SlotRefresh && kind != CaptureKind::SlotAction &&
             !(kind == CaptureKind::SlotInput && slot.support && (slot.input == 3 || slot.input == 4)))) return false;
        if (!routed && kind == CaptureKind::SlotInput) trial = {};
        if (!routed && kind == CaptureKind::SlotAction && slot.support && slot.visible && !slot.skip_action &&
            slot.cached_open && slot.select_enabled && !slot.self && slot.row == UINT16_MAX &&
            now < roster_until && trial.hire && !trial.actor && !trial.tick) trial.tick = now;
        RecentSlot* entry = nullptr;
        for (auto& item : slots) {
            if (item.kind == kind && item.slot == slot) {
                if (now - item.tick < (kind == CaptureKind::SlotInput ? 50u : 5000u)) return false;
                entry = &item;
                break;
            }
        }
        if (!entry) entry = &slots[slot_cursor++ % std::size(slots)];
        *entry = {now, kind, slot};
        CaptureRecord record{};
        record.kind = kind;
        record.tick = now;
        record.slot = slot;
        append(record);
        return true;
    }
    // Keep repeated menu evaluations out of the roster call history.
    bool condition(CaptureKind kind, SupportCheck check, uint64_t now) noexcept {
        if (loading || now >= log_until ||
            (kind != CaptureKind::SupportUnlock && kind != CaptureKind::SupportEligibility)) return false;
        RecentCheck* slot = nullptr;
        for (auto& item : recent) {
            if (item.kind == kind && item.check.subject == check.subject && item.check.other == check.other) {
                if (item.check.result == check.result && now - item.tick < 5000) return false;
                slot = &item;
                break;
            }
        }
        if (!slot) slot = &recent[cursor++ % std::size(recent)];
        *slot = {now, kind, check};
        CaptureRecord record{};
        record.kind = kind;
        record.tick = now;
        record.check = check;
        append(record);
        return true;
    }
    void append(CaptureRecord& e) noexcept {
        if (size == capacity) {
            head = (head + 1) % capacity;
            --size;
            ++overwritten;
        }
        e.serial = ++serial;
        e.loading = loading;
        pending[(head + size++) % capacity] = e;
    }
    void observe(CaptureRecord& e) noexcept {
        trial = {};
        if (!loading && e.tick < live_until) {
            auto& dst = e.kind == CaptureKind::Add ? live.add : live.remove;
            e.call.sequence = dst.sequence + 1;
            dst = e.call;
        }
        if (e.tick < log_until) append(e);
    }
    void boundary(CaptureKind kind, uint64_t now) noexcept {
        clear_checks();
        live = {};
        live_until = 0;
        if (kind == CaptureKind::Stop) {
            log_until = 0;
            head = size = overwritten = 0;
            loading = false;
            return;
        }
        const bool start = !loading && kind != CaptureKind::Ready;
        loading = kind != CaptureKind::Ready;
        if (now >= log_until) { log_until = 0; return; }
        // Repeated load events cannot keep the capture alive indefinitely.
        if (start) log_until = now + load_ms;
        if (!loading) log_until = now + poll_ms;
        CaptureRecord marker{};
        marker.kind = kind;
        marker.tick = now;
        append(marker);
    }
    bool pop(CaptureRecord& e) noexcept {
        if (!size) return false;
        e = pending[head];
        head = (head + 1) % capacity;
        --size;
        return true;
    }
};

struct CaptureBatch {
    uint32_t count = 0, overwritten = 0, skipped = 0, invalid = 0;
    CaptureRecord records[4]{};
};

// Called only by the FRAME consumer, outside the hook and its lock.
inline std::string capture_line(const CaptureRecord& e, uint32_t first = 0) {
    std::string line = "Companion native #" + std::to_string(e.serial) + " tick_ms=" + std::to_string(e.tick);
    switch (e.kind) {
    case CaptureKind::LoadRequest: return line + " LOAD_REQUEST";
    case CaptureKind::SaveLoad: return line + " SAVE_LOAD";
    case CaptureKind::Ready: return line + " WORLD_READY";
    case CaptureKind::Stop: return line + " stopped";
    case CaptureKind::SupportFormation:
        return line + " support formation-check owner=" + std::to_string(e.call.owner) +
            " hire=" + std::to_string(e.numbers[0]) + " actor=" + std::to_string(e.actors[0]) +
            " wheel_tick=" + std::to_string(e.wheel_tick) +
            " party_component=" + std::to_string(e.formation_component) +
            " slot_mask=" + std::to_string(e.formation_slots) +
            " first_target=" + std::to_string(e.formation_key) +
            " target_match=" + (!e.formation_key ? "none" : e.formation_key == e.call.owner ? "owner" :
                                e.formation_key == e.actors[0] ? "self" : "other") +
            " thread=" + std::to_string(e.call.thread) + e.follow.text();
    case CaptureKind::SupportDistance:
        return line + " support distance-check owner=" + std::to_string(e.call.owner) +
            " hire=" + std::to_string(e.numbers[0]) + " actor=" + std::to_string(e.actors[0]) +
            " wheel_tick=" + std::to_string(e.wheel_tick) + " radius=" + std::to_string(e.distance_radius) +
            " decision=" + distance_label(e.distance_decision) +
            " actor_type=" + distance_actor_label(e.distance_actor) +
            " original_result=" + std::to_string(e.distance_result) +
            " elapsed_ms=" + std::to_string(e.distance_elapsed_ms) +
            " duration_ms=" + std::to_string(e.distance_duration_ms) +
            " game_elapsed_ms=" + std::to_string(e.distance_game_ms) +
            " thread=" + std::to_string(e.call.thread);
    case CaptureKind::TimerRequest:
    case CaptureKind::TimerApply:
    case CaptureKind::TimerRemove:
    case CaptureKind::SupportAiSelect:
    case CaptureKind::SupportAiLogout:
        line += " support ";
        line += e.kind == CaptureKind::TimerRequest ? "timer-request" :
                e.kind == CaptureKind::TimerApply ? "timer-apply" :
                e.kind == CaptureKind::TimerRemove ? "timer-remove" :
                e.kind == CaptureKind::SupportAiSelect ? "ai-select" : "ai-logout";
        line += " owner=" + std::to_string(e.call.owner) +
                " hire=" + std::to_string(e.numbers[0]) + " actor=" + std::to_string(e.actors[0]) +
                " thread=" + std::to_string(e.call.thread) +
                " caller_rva=" + (e.return_rva ? std::to_string(e.return_rva) : "unknown") +
                " wheel_tick=" + (e.wheel_tick ? std::to_string(e.wheel_tick) : "unknown");
        if (e.kind == CaptureKind::TimerRequest || e.kind == CaptureKind::TimerApply ||
            e.kind == CaptureKind::TimerRemove) {
            const auto& t = e.timer;
            if (e.kind == CaptureKind::TimerRequest && e.distance_actor != DistanceActor::Unread)
                line += std::string(" server_type=") + distance_actor_label(e.distance_actor) +
                        " server_clock_ms=" + std::to_string(e.distance_game_ms);
            if (e.stay_check) line += std::string(" stay_check=") + e.stay_check;
            return line + " skill=" + std::to_string(TimerSample::skill) +
                " row=" + (t.row == UINT16_MAX ? "unknown" : std::to_string(t.row)) +
                " uid=" + std::to_string(t.uid) + " level=" + std::to_string(t.level) +
                " index=" + std::to_string(t.index) + " actor_a=" + std::to_string(t.actor_a) +
                " actor_b=" + std::to_string(t.actor_b) + " start_ms=" + std::to_string(t.start) +
                " end_ms=" + std::to_string(t.end) +
                " preview_end_ms=" + (e.preview_end ? std::to_string(e.preview_end) : "none") + e.follow.text();
        }
        line += " action_words=";
        for (size_t i = 0; i < std::size(e.action.words); ++i) {
            if (i) line += ",";
            line += std::to_string(e.action.words[i]);
        }
        return line;
    case CaptureKind::SupportUnspawnSend:
    case CaptureKind::SupportUnspawnCost: {
        const auto& h = e.unspawn;
        line += e.kind == CaptureKind::SupportUnspawnSend ? " support unspawn-send" : " support unspawn-cost";
        line += " owner=" + std::to_string(e.call.owner) + " hire=" + std::to_string(e.numbers[0]) +
                " actor=" + std::to_string(e.actors[0]) + " thread=" + std::to_string(e.call.thread) +
                " caller_rva=" + (h.caller ? std::to_string(h.caller) : "unknown");
        if (h.origin) line += " origin_hint=" + std::to_string(h.origin);
        if (h.parent80) line += " parent80_hint=" + std::to_string(h.parent80);
        if (h.parentA0) line += " parenta0_hint=" + std::to_string(h.parentA0);
        if (h.member) line += " member_hint=" + std::to_string(h.member);
        return line;
    }
    case CaptureKind::SupportLogoutCall:
    case CaptureKind::SupportLogout:
        line += e.kind == CaptureKind::SupportLogoutCall ? " support logout-call" : " support logout-entry";
        line += " owner=" + std::to_string(e.call.owner) +
               " hire=" + std::to_string(e.numbers[0]) + " actor=" + std::to_string(e.actors[0]) +
               " reason=" + std::to_string(e.logout_reason);
        if (e.kind == CaptureKind::SupportLogoutCall) {
            line += " caller_rva=" + (e.hints.caller ? std::to_string(e.hints.caller) : "unknown");
            if (e.hints.cost) line += " cost_hints=" + std::to_string(e.hints.cost);
            if (e.hints.dispatch) line += "," + std::to_string(e.hints.dispatch);
            if (e.hints.origin) line += "," + std::to_string(e.hints.origin);
        } else line += " return_rva=" + (e.return_rva ? std::to_string(e.return_rva) : "unknown");
        return line + " thread=" + std::to_string(e.call.thread);
    case CaptureKind::SlotRefresh:
    case CaptureKind::SlotInput:
    case CaptureKind::SlotAction:
        line += e.kind == CaptureKind::SlotRefresh ? " QuickSlot refresh-entry" :
                e.kind == CaptureKind::SlotInput ? " QuickSlot input-entry" : " QuickSlot action-entry";
        line += " row=" + (e.slot.row == UINT16_MAX ? "none" : std::to_string(e.slot.row)) +
               " IsHyosiSlot=" + std::to_string(e.slot.support) + " cached_open=" + std::to_string(e.slot.cached_open);
        if (e.slot.support && e.kind != CaptureKind::SlotRefresh) {
            line += " group_row=" + std::to_string(e.slot.group) + " self=" + std::to_string(e.slot.self) +
                    " select_enabled=" + std::to_string(e.slot.select_enabled) +
                    " skip_action=" + std::to_string(e.slot.skip_action);
            if (e.kind == CaptureKind::SlotInput) line += " input=" + std::to_string(e.slot.input);
            else if (!e.slot.skip_action) line += " visible=" + std::to_string(e.slot.visible);
        }
        return line;
    case CaptureKind::SupportUnlock:
    case CaptureKind::SupportEligibility:
        line += e.kind == CaptureKind::SupportUnlock ? " GameContentOpen_Hyosi" : " CanAddHyosi";
        line += " subject=" + std::to_string(e.check.subject);
        if (e.check.other) line += " other=" + std::to_string(e.check.other);
        return line + " result=" + (e.check.result == 0 ? "pass" : e.check.result == 1 ? "fail" : "unknown");
    default: break;
    }
    const auto& c = e.call;
    const bool add = e.kind == CaptureKind::Add;
    line += add ? " add" : " remove";
    line += c.server ? " server" : " client";
    line += e.loading ? " during_load" : " in_world";
    line += " owner=" + std::to_string(c.owner) + " thread=" + std::to_string(c.thread) +
            " count=" + std::to_string(c.count);
    if (!add) line += " mode=" + std::to_string(c.mode);
    if (add && c.server && e.return_rva) line += " return_rva=" + std::to_string(e.return_rva);
    for (uint32_t i = first; i < c.count && i < BSX_COMPANIONS_ACTIVE_MAX && i < first + 4; ++i) {
        line += " [" + std::to_string(i) + "] row=" + std::to_string(c.rows[i]);
        if (add) {
            line += " actor=" + std::to_string(e.actors[i]) + " type=" + std::to_string(c.types[i]) +
                    " hire=" + (valid_number(e.numbers[i]) ? std::to_string(e.numbers[i]) : "none") +
                    " fixed=" + std::to_string(e.fixed[i]);
        }
    }
    return line;
}
} // namespace bsx::lua::companions
