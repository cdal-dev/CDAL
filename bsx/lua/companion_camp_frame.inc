// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Included in support_walk. Only FRAME touches the session. Wheel callbacks
// pass a short-lived numeric ticket, never an actor or a movement request.
namespace camp = companions::camp;
camp::Session resident;
using ResidentMail = OrderMailbox<camp::CatchUp>;
ResidentMail resident_mail;

bool orders_pending() noexcept {
    return mailbox.pending() || resident_mail.pending();
}

std::string camp_line(const camp::Session& s, const char* event) {
    const auto& id = s.request.id;
    return std::string("Companion camp ") + event + " owner=" + std::to_string(id.owner) +
        " hire=" + std::to_string(id.hire) + " actor=" + std::to_string(id.actor) +
        " ticket=" + std::to_string(s.request.tick) + " legs=" + std::to_string(s.attempts) +
        " departed=" + std::to_string(s.left_schedule) + " moved=" + std::to_string(s.moved);
}

bool camp_stop(camp::Session& s, uint64_t now, std::string& line, const char*& feedback,
               const char* reason, const char* message, bool monitor) {
    line = camp_line(s,reason);
    feedback = message;
    auto active = s.request.tick;
    if (active && probe.camp_ticket.compare_exchange_strong(active,0)) {
        auto actor = s.request.id.actor;
        pending_actor.compare_exchange_strong(actor,0);
    }
    if (monitor && s.sent) s.release(now);
    else s = {};
    return true;
}

O camp_authority(const camp::Ticket& ticket, uint64_t now) noexcept {
    if (!TryAcquireSRWLockShared(&probe.lock)) return O::Busy;
    const bool ok = probe.walk_ready.load() && probe.controls.load() && !probe.distance_actor.load() &&
        probe.camp_ended.load() != ticket.id.actor && probe.camp.matches(probe.capture,ticket,probe.generation.load(),now);
    ReleaseSRWLockShared(&probe.lock);
    return ok ? O::Goal : O::Expired;
}

// Called under the capture lock for the explicit dismiss chord only.
// An automatic stop, lost actor or pending transfer cannot grant a return.
void camp_prepare_return(camp::Session& s, uint64_t now) noexcept {
    auto& trace = probe.camp.home;
    trace = {};
    auto& back = s.back;
    back.armed = s.following && !s.returning && s.sent && s.moved && s.left_schedule &&
        !s.paused && !back.broken && back.count >= 2 && !s.accepted && !orders_pending() &&
        probe.camp_ticket.load() == s.request.tick && probe.camp_ended.load() != s.request.id.actor &&
        probe.camp.matches(probe.capture,s.request,probe.generation.load(),now);
    if (back.armed) trace.arm(s.request.tick,now,probe.camp_serial.load());
}

// Consumes the capture lock. A second press withdraws only home
// guidance, even while the game is still choosing its own return path.
bool camp_dismiss_locked(uint64_t now, std::string& line, const char*& feedback) {
    if (resident.returning && !probe.camp.pending.tick) {
        probe.camp.home = {};
        ReleaseSRWLockExclusive(&probe.lock);
        return camp_stop(resident,now,line,feedback,"home-cancelled",
            "Return guidance stopped. Luke is under game control.",false);
    }
    const auto world = probe.generation.load();
    if (resident.request.id.world != world || resident.returning) resident = {};
    if (!resident.started()) resident.request = probe.camp.pending;
    probe.camp.pending = {};
    camp_prepare_return(resident,now);
    ReleaseSRWLockExclusive(&probe.lock);
    if (!resident.started()) return false;
    return camp_stop(resident,now,line,feedback,"dismiss",
        "Luke released. He can return to his routine.",true);
}

StatErr camp_cursor(const Frame& f, const bsx_companion_ai_v3& sample, const ClientSample& before,
                    uintptr_t parts, const char*& stage, O& outcome) noexcept {
    stage = "resident-cursor";
    outcome = O::Backoff;
    if (before.fallback || before.profile != sample.profile_key || before.package != sample.package_key ||
        before.state_key != sample.state_key || before.previous_package != sample.previous_package_key ||
        before.previous_state != sample.previous_state_key) return StatErr::ScopeUnavailable;
    stage = "resident-formation";
    const auto slots = companions::activity::read_formation(f.actor,parts,[](uintptr_t p,auto& out) {
        return seh_copy(&out,reinterpret_cast<const void*>(p),sizeof out);
    });
    if (!camp::empty_slots(slots)) return StatErr::ScopeUnavailable;
    return StatErr::Ok;
}

// A resident can catch up only while still on our own checked route.
// FRAME checks the locked cursor, destination and actor before publication.
// The server consumer takes a new reference and repeats identity checks.
// An extension still needs our last destination. A native return path
// instead needs its own uninterrupted, independently sampled sequence.
O camp_move(const Frame& f, const camp::Session& s, const bsx_companion_ai_v3& sample,
            w::Point goal, bool extending, uint64_t redirect, w::Pace pace,
            uint32_t& result, const char*& stage, const camp::CatchUp* transfer = nullptr,
            uint64_t renewal = 0, uint64_t retry = 0) {
    const auto now = GetTickCount64();
    if (!live(f,now) || (!redirect && !retry && !s.allowed(sample,extending)) ||
        (retry && (redirect || renewal || extending || transfer)) ||
        (transfer ? (!extending || !transfer->live(probe,now)) : !s.safe_leg(f.here,f.there,goal)) ||
        now < s.request.tick || !s.following || s.returning) return O::Expired;
    const auto seq = probe.camp_serial.load();
    if ((redirect && redirect != seq) || (retry && retry != seq)) return O::Backoff;
    const auto allowed = camp_authority(s.request,now);
    if (allowed != O::Goal) return allowed;
    const auto& id = s.request.id;
    uint16_t resolved = UINT16_MAX;
    ClientSample before{};
    auto validate = [&](uintptr_t ai, uintptr_t parts, O& outcome) noexcept {
        const auto checked = camp_cursor(f,sample,before,parts,stage,outcome);
        if (checked != StatErr::Ok) return checked;
        if (transfer) {
            // same_position permits movement between the snapshot and
            // this lock. Do not spend that tolerance on vertical motion.
            stage = "resident-height";
            double pos[3]{};
            if (!try_read_actor_world_pos(f.actor,pos) || !transfer->level(pos[1]) ||
                std::abs(pos[1]-transfer->actor.y) > .15) return StatErr::ScopeUnavailable;
        }
        stage = "resident-destination";
        if (extending && !destination_matches(ai,s.landed ? s.prior_goal : s.goal)) return StatErr::ScopeUnavailable;
        return StatErr::Ok;
    };
    auto authorize = [&]() noexcept {
        if (!TryAcquireSRWLockExclusive(&probe.lock)) return O::Busy;
        const auto stamp = GetTickCount64();
        const bool current = probe.walk_ready.load() && probe.controls.load() && !probe.distance_actor.load() &&
            probe.camp_ticket.load() == s.request.tick && probe.camp_ended.load() != id.actor &&
            probe.camp.matches(probe.capture,s.request,probe.generation.load(),stamp);
        const bool safe = seq == probe.camp_serial.load() &&
            (!retry || (seq == retry && s.retry(probe.camp.recovery,sample,stamp,seq,f.there,f.here))) &&
            (!renewal || (seq == renewal && probe.camp.departure.completed_pin(s.last_pin,s.pin_serial,stamp,seq))) &&
            (!redirect ||
            s.turning_home(sample,f.there,f.here,probe.camp.departure,stamp,seq));
        O action = O::Goal;
        if (current && safe && transfer) {
            stage = "resident-transfer";
            action = transfer->live(probe,stamp) && resident_mail.publish(*transfer) ?
                O::RecallQueued : O::Backoff;
        }
        if (current && safe && !transfer) {
            probe.camp.recovery = {};
            if (extending && s.moved && !renewal && w::distance(goal,f.there) >= w::Trail::shortest)
                probe.camp.recovery.arm(s.request.tick,stamp,seq);
            probe.camp.stride = {};
            probe.camp.pace_applied = 0;
            pending_actor.store(0);
            if (pace != w::Pace::Walk && pace_installed.load()) {
                probe.camp.stride = {s.request,goal,pace,stamp,seq};
                pending_actor.store(id.actor);
            }
        }
        ReleaseSRWLockExclusive(&probe.lock);
        return !current ? O::Expired : safe ? action : O::Backoff;
    };
    const auto status = deliver(f,id,goal,result,resolved,stage,before,validate,authorize);
    if (!transfer && status != O::Queued) {
        auto actor = id.actor;
        pending_actor.compare_exchange_strong(actor,0);
    }
    return status;
}

// An idle after the schedule failed is not sufficient proof by itself.
// Observe the actual destination at MoveEnd under the resident's scope.
bool camp_endpoint(const Frame& f, const camp::Session& s, uint64_t serial) noexcept {
    if (!live(f,GetTickCount64()) || serial != probe.camp_serial.load()) return false;
    const auto status = seh_with_actor(f.manager,s.request.id.actor,f.actor,[&](uintptr_t actor) noexcept {
        uintptr_t ai = 0;
        uint32_t count = 0;
        if (!same_ai(actor,s.request.id,ai) || !same_position(actor,f.there) ||
            !field(ai,queue_count,count) || count || !destination_matches(ai,s.goal))
            return StatErr::ScopeUnavailable;
        const auto cursor = sample_ai(ai);
        return !cursor.fallback && cursor.profile == w::idle.words[0] &&
            cursor.package == w::check_path.words[1] && cursor.state_key == camp::move_end &&
            cursor.previous_package == cursor.package && cursor.previous_state == w::moving_state ?
            StatErr::Ok : StatErr::ScopeUnavailable;
    },true);
    return status == StatErr::Ok && serial == probe.camp_serial.load();
}

// After release the follow ticket stays revoked. Only a witnessed native
// failure can start this separate, one-way walk. There is no catch-up,
// pace change, hold, retry of a rejected leg, or command to start work.
bool camp_home_step(camp::Session& s, Frame& f, const bsx_companion_ai_v3& ai,
                    const camp::HomeTrace& trace, uint64_t now,
                    std::string& line, const char*& feedback) {
    auto& back = s.back;
    if (!back.armed) return false;
    const auto& id = s.request.id;
    const auto distance = w::distance(f.there,s.home);
    const auto finish = [&](const char* reason, bool arrived = false) {
        back.armed = false;
        line = camp_line(s,arrived ? "home-handoff" : "home-stopped") +
            " reason=" + reason + " home_legs=" + std::to_string(back.legs) +
            " distance_from_start=" + std::to_string(distance);
        feedback = arrived ? "Luke is near his work spot. Waiting for his routine." :
            "Luke released. Could not verify a safe return to work.";
        return true;
    };
    const auto seq = probe.camp_serial.load();
    const auto& path = trace.path;
    if (path.ticket != s.request.tick || path.serial != seq || path.issued != s.returning ||
        trace.walking != bool(back.sent) || (!back.sent && now-s.returning > 30000)) {
        if (s.return_blocked) return finish("interrupted");
        back.armed = false;
        return false;
    }
    if (distance <= camp::HomeRoute::handoff) {
        if (back.sent) return finish("near",true);
        back.armed = false;
        return false;
    }
    if (!w::finite(f.there) || !w::finite(f.here) || ai.fallback || ai.profile_key != w::idle.words[0])
        return finish("sample");
    if (!back.sent) {
        if (!back.failed || !path.idle_at(ai,s.request.tick,now,seq)) return false;
    } else {
        if (now-back.sent > 15000) return finish("no-progress");
        if (now-back.sent < 500 || !camp::approach(ai)) return false;
        const auto remaining = w::distance(back.goal,f.there);
        if (remaining > (ai.state_key == camp::move_end ? camp::Session::arrival_radius : 2.5f) ||
            w::distance(back.from,back.goal)-remaining < 1.f) return false;
    }
    const auto next = back.next(f.there);
    if (!next) return finish("trail");
    const auto point = back.points[next-1];
    bool fault = false;
    uint64_t scene = 0;
    if (!seh_probe_cutscene(f.manager,id.owner,scene,&fault) || (scene & 0x1fffffffull))
        return finish("scene");
    const auto owner = owner_point(f,id,true);
    if (owner == O::Busy) return false;
    if (owner != O::Goal || orders_pending() || !live(f,GetTickCount64())) return finish("owner");

    if (!s.safe_leg(f.here,f.there,point)) return finish("spacing");
    uint16_t resolved = UINT16_MAX;
    uint32_t result = UINT32_MAX;
    ClientSample before{};
    const char* stage = "home";
    auto validate = [&](uintptr_t actor_ai, uintptr_t parts, O& outcome) noexcept {
        const auto checked = camp_cursor(f,ai,before,parts,stage,outcome);
        if (checked != StatErr::Ok) return checked;
        stage = "home-destination";
        if (back.sent && !destination_matches(actor_ai,back.goal)) return StatErr::ScopeUnavailable;
        return StatErr::Ok;
    };
    auto authorize = [&]() noexcept {
        if (!TryAcquireSRWLockExclusive(&probe.lock)) return O::Busy;
        const auto stamp = GetTickCount64();
        auto& current = probe.camp.home;
        const bool ok = probe.walk_ready.load() && probe.controls.load() && !probe.distance_actor.load() &&
            !probe.camp_ticket.load() && !probe.camp.pending.tick && probe.camp_ended.load() != id.actor &&
            probe.camp_actor.load() == id.actor && !orders_pending() &&
            probe.camp.matches(probe.capture,s.request,probe.generation.load(),stamp) &&
            current.path.ticket == s.request.tick && current.path.issued == s.returning &&
            current.path.serial == seq && probe.camp_serial.load() == seq &&
            current.walking == bool(back.sent) &&
            (back.sent || (back.failed && current.path.idle_at(ai,s.request.tick,stamp,seq)));
        if (ok) current.walking = true;
        ReleaseSRWLockExclusive(&probe.lock);
        return ok ? O::Goal : O::Expired;
    };
    const auto status = deliver(f,id,point,result,resolved,stage,before,validate,authorize);
    if (status == O::Busy || status == O::QueueBusy) return false;
    if (status != O::Queued) return finish(status == O::Backoff ? stage : label(status));
    back.count = next;
    back.from = f.there;
    back.goal = point;
    back.sent = now;
    ++back.legs;
    if (back.legs == 1) feedback = "Luke is retracing his route to camp. Ctrl+Shift+F8 stops guidance.";
    line = camp_line(s,"home-queued") + " home_legs=" + std::to_string(back.legs) +
        " samples_left=" + std::to_string(next) + " leg=" + std::to_string(w::distance(f.there,point)) +
        " distance_from_start=" + std::to_string(distance);
    return true;
}

bool camp_frame_step(camp::Session& s, uint64_t now, std::string& line, const char*& feedback) {
    // Release and world invalidation are independent of queue completion.
    auto& mail = resident_mail;
    if (mail.pending() && !mail.order.valid(now) && mail.take()) mail.complete("timeout");
    if (mail.phase.load() == ResidentMail::Done) {
        const auto order = mail.order;
        const std::string_view status = mail.result;
        const bool released = mail.reference_cleared;
        mail.phase.store(ResidentMail::Free);
        if (status == "fault") probe.controls.store(false);
        if (s.started() && !s.returning && s.request.tick == order.ticket.tick &&
            s.request.id == order.ticket.id && s.transfer == order.issued) {
            if (status == "accepted") s.accepted = order.issued;
            line = camp_line(s,"catchup-result") + " server=" + std::string(status) +
                " ref_cleared=" + std::to_string(released);
            return true;
        }
    }
    if (!TryAcquireSRWLockExclusive(&probe.lock)) return false;
    const auto pending = probe.camp.pending;
    probe.camp.pending = {};
    const auto world = probe.generation.load();
    if (s.started() && s.request.id.world != world) s = {};
    if (pending.tick && pending.id.world == world && now >= pending.tick && now-pending.tick < 1500) {
        if (s.started() && !s.returning) {
            ReleaseSRWLockExclusive(&probe.lock);
            feedback = "Camp follow already requested. Ctrl+Shift+F8 cancels.";
            line = camp_line(s,"repeat");
            return true;
        }
        s = {};
        s.request = pending;
        probe.camp.stride = {};
        probe.camp.pace_applied = 0;
        probe.camp.departure = {};
        probe.camp.recovery = {};
        probe.camp.home = {};
        probe.camp_ticket.store(pending.tick);
    }
    const auto home_trace = probe.camp.home;
    const auto departure = probe.camp.departure;
    const auto recovery = probe.camp.recovery;
    const auto pace_applied = probe.camp.pace_applied;
    ReleaseSRWLockExclusive(&probe.lock);
    if (!s.started() || now < s.next) return false;
    s.next = now + (s.returning && !s.back.armed ? 250 : 100);
    const auto& id = s.request.id;
    const auto stop = [&](const char* reason, const char* message, bool watch = false) {
        return camp_stop(s,now,line,feedback,reason,message,watch);
    };
    if (now < s.request.tick || id.world != world)
        return stop("world","Camp walk stopped. World changed.");
    // Bound the walk back and observation, never the active follow.
    if (s.returning && now-s.returning >= (s.back.sent ? 240000u : 120000u))
        return stop("routine-unconfirmed","Luke released. His routine is unconfirmed.");
    const auto pause = [&](const char* reason) {
        s.interrupt();
        if (s.returning || !s.following || s.paused) return false;
        s.paused = now;
        line = camp_line(s,"pause") + " reason=" + reason;
        return true;
    };

    Frame f{};
    companions::Snapshot roster{};
    companions::RosterDetails details{};
    details.inspect = true;
    bool fault = false;
    std::string error;
    if (!f.sample(id,now) || !copy_companions(id.actor,roster,&details,error,true,&fault)) {
        s.stable = 0;
        s.interrupt();
        if (!fault && now-(s.last_read ? s.last_read : s.request.tick) < 1200) return false;
        if (!fault && s.following && !s.returning) {
            const auto still = camp_authority(s.request,now);
            if (still != O::Expired) return pause("unavailable");
        }
        return stop("unreadable","Lost track of Luke. Follow ended. No dismissal needed.");
    }
    if (!(camp::candidate(roster,details,world,true) == id) || !camp::empty_slots(details.formation) ||
        (s.owner_row != UINT16_MAX && s.owner_row != f.owner_row))
        return stop("identity","Camp walk stopped. Luke or his assignment changed.");
    const auto valid = camp_authority(s.request,now);
    if (valid == O::Busy) return false;
    if (valid != O::Goal) return stop("expired","Camp walk stopped. Roster changed.");
    s.last_read = now;
    // The shared inspection also returns custom charts. Only the checked
    // profile can establish a schedule change or authorize a movement step.
    const auto ai = details.ai.profile_key == w::idle.words[0] ? details.ai : bsx_companion_ai_v3{};
    const bool working = camp::scheduled(ai);
    if (!working) s.stable = 0;
    else if (!s.stable) s.stable = now;
    if (s.sent && ai.profile_key && !ai.fallback && !working) s.left_schedule = true;
    if (s.sent && w::finite(f.there)) {
        const float gap = w::distance(f.there,s.goal);
        s.advanced = s.advanced || w::distance(s.from,s.goal) - gap >= 1.f;
        const bool arrived = gap <= camp::Session::arrival_radius;
        s.reached = s.reached || arrived;
        if (arrived && s.advanced && camp::approach(ai) && !ai.fallback &&
            ai.profile_key == w::idle.words[0]) {
            if (!s.last_arrival) s.last_arrival = now;
            if (ai.state_key == camp::move_end && !s.returning && !s.accepted && !s.landed &&
                recovery.phase == camp::Recovery::Phase::OnRoute && recovery.issued >= s.sent) {
                s.endpoint_at = camp_endpoint(f,s,recovery.serial) ? f.tick : 0;
                s.endpoint = f.there;
            }
        }
    }
    if (s.returning) {
        // A queue result, an idle cursor, an unload or the old routine never
        // leaving cannot prove that Luke resumed his scheduled action.
        if (s.back.armed && !s.back.sent && home_trace.path.ticket == s.request.tick &&
            home_trace.path.issued == s.returning && home_trace.path.serial == probe.camp_serial.load() &&
            home_trace.path.phase == camp::Recovery::Phase::Failure && camp::schedule_failed(ai))
            s.back.failed = true;
        if (!s.return_blocked && s.left_schedule && camp::schedule_failed(ai)) {
            s.return_blocked = true;
            line = camp_line(s,"return-blocked") + " since_release_ms=" + std::to_string(now-s.returning);
            feedback = s.back.armed && s.back.failed ? "Luke lost the route to work. Checking his trail." :
                "Luke released. The game couldn't find his route back to work.";
            return true;
        }
        if (working && now-s.stable >= 500 && s.left_schedule) {
            const bool moved = s.moved;
            const auto back = w::distance(f.there,s.home);
            stop("routine-observed",moved ? "Luke is back on his camp routine." :
                "Luke resumed his routine. Movement unconfirmed.");
            line += " distance_from_start=" + std::to_string(back);
            return true;
        }
        if (working) s.back.armed = false;
        return camp_home_step(s,f,ai,home_trace,now,line,feedback);
    }
    // Give the observed walk to a job time to finish. A wheel selection
    // never authorizes moving a working resident at a distance.
    const auto age = now-s.request.tick;
    const bool en_route = !ai.fallback && ai.profile_key == w::idle.words[0] && camp::approach(ai);
    if (!s.following && en_route) s.saw_route = true;
    if (!s.following && (age >= 25000 || (!working && age >= 5000 && !s.saw_route))) {
        stop("routine-unavailable","Wait until Luke is working in camp, then try again.");
        line += " profile=" + std::to_string(ai.profile_key) + " package=" + std::to_string(ai.package_key) +
                " state=" + std::to_string(ai.state_key) + " fallback=" + std::to_string(ai.fallback);
        return true;
    }
    uint64_t cutscene = 0;
    if (!seh_probe_cutscene(f.manager,id.owner,cutscene,&fault) || (cutscene & 0x1fffffffull)) {
        if (s.following && !fault) return pause("scene");
        return stop("cutscene","Camp follow unavailable during this scene.");
    }
    const auto owner = owner_point(f,id,true);
    if (owner == O::Busy) return false;
    if (s.following && (owner == O::Combat || owner == O::Airborne || owner == O::Riding))
        return pause(label(owner));
    if (owner != O::Goal || !w::finite(f.here) || !w::finite(f.there))
        return stop(label(owner),"Luke needs safe ground and the same character.");
    if (!s.following) {
        const float gap = w::distance(f.here,f.there);
        if (gap > 20.f) {
            stop("start-range","Too far from Luke. Select him again nearby.");
            line += " gap=" + std::to_string(gap);
            return true;
        }
        if (s.owner_row == UINT16_MAX) s.owner_row = f.owner_row;
        if (gap > 8.f || !working || now-s.stable < 300) {
            if (s.waiting || (!en_route && gap <= 8.f && age < 600)) return false;
            s.waiting = true;
            line = camp_line(s,"waiting") + " gap=" + std::to_string(gap);
            feedback = "Stay within 8 of Luke until he settles. No second press needed. Ctrl+Shift+F8 cancels.";
            return true;
        }
        s.home = f.there;
        s.back.sample(s.home);
        s.origin = s.last_step = f.here;
        s.stepped = s.ready_at = now;
        s.owner_row = f.owner_row;
        s.following = true;
        s.trail.sample(f.tick,f.here);
        line = camp_line(s,"ready") + " mode=manual";
        feedback = "Luke is ready. Walk away to start. Ctrl+Shift+F8 cancels.";
        return true;
    }
    s.back.sample(f.there);
    if (s.paused && (working || camp::approach(ai) || ai.state_key == w::wait_state)) {
        s.paused = 0;
        line = camp_line(s,"resume");
        return true;
    }
    if (!s.ground || now < s.ground || now-s.ground > 250) s.interrupt();
    const bool continuous = s.ground && f.tick > s.ground;
    s.ground = f.tick;
    if (!s.trail.sample(f.tick,f.here)) return stop("trail","Camp trail unavailable.",true);
    if (mail.phase.load() != ResidentMail::Free) return false;
    const auto offsets = [&] {
        return " flat_gap=" + std::to_string(w::flat(f.here,f.there)) +
            " height_delta=" + std::to_string(f.there.y-f.here.y) +
            " home_flat=" + std::to_string(w::flat(s.home,f.there)) +
            " home_delta=" + std::to_string(f.there.y-s.home.y) +
            " landing_flat=" + std::to_string(w::flat(s.landing,f.there)) +
            " floor_delta=" + std::to_string(f.there.y-s.floor) +
            " package=" + std::to_string(ai.package_key) + " cursor=" + std::to_string(ai.state_key);
    };
    if (s.accepted) {
        // Never rebase from a one-frame pass through the landing. The
        // server can accept a transfer before a fall becomes observable.
        if (f.tick <= s.accepted) return false;
        const bool at_landing = !ai.fallback && ai.profile_key == w::idle.words[0] && !camp::falling(ai) &&
            w::distance(f.there,s.landing) <= 1.6f && f.there.y >= s.floor-.25f &&
            f.there.y <= s.floor+1.15f;
        if (!at_landing || !continuous) s.close_tick = 0;
        if (at_landing && !s.close_tick) s.close_tick = f.tick;
        const bool arrived = at_landing && f.tick >= s.close_tick+95;
        if (!arrived && now-s.accepted < 2000) {
            if (now < s.next_sample) return false;
            s.next_sample = now+350;
            line = camp_line(s,"landing-sample") + offsets();
            return true;
        }
        s.accepted = 0;
        if (!arrived) {
            s.transfers_off = true;
            feedback = "Luke's landing was not confirmed. Further camp teleports paused.";
        }
        if (arrived) {
            s.prior_goal = s.goal;
            s.goal = s.landing;
            s.landed = s.reached = true;
            s.last_arrival = now;
            s.still = 0;
            s.pinned = false;
            s.endpoint_at = 0;
            if (!s.trail.resume_landing(s.landing)) {
                s.trail = {};
                s.trail.sample(f.tick,f.here);
            }
        }
        line = camp_line(s,arrived ? "catchup-confirmed" : "catchup-unconfirmed") +
            " gap=" + std::to_string(w::distance(f.here,f.there)) + offsets();
        return true;
    }
    if (s.transfer && now-s.transfer <= 6500 && camp::falling(ai)) {
        if (f.there.y < s.floor-1.f && w::flat(f.there,s.landing) < 6.f) s.transfers_off = true;
        if (now < s.next_sample) return false;
        s.next_sample = now+400;
        line = camp_line(s,"landing-sample") + offsets();
        return true;
    }
    if (recovery.phase == camp::Recovery::Phase::Failure && recovery.departure &&
        recovery.ticket == s.request.tick && recovery.issued >= s.sent &&
        recovery.serial == probe.camp_serial.load() && camp::schedule_failed(ai))
        s.failed_departure = recovery.departure;
    if (s.sent) s.trail.progress(f.there);
    if (!s.moved && s.advanced && s.left_schedule && !ai.fallback &&
        ai.profile_key == w::idle.words[0] && camp::approach(ai)) {
        s.moved = true;
    }
    if (ai.state_key != camp::move_end || !camp::approach(ai) || w::distance(s.goal,f.there) > .25f) {
        s.still = 0;
        if (ai.state_key == w::moving_state && camp::approach(ai)) s.pinned = false;
    } else if (!s.still) s.still = now;
    if (w::flat(s.last_step,f.here) >= 0.25f) { s.stepped = now; s.last_step = f.here; }
    const auto observe = [&](const char* reason) {
        if (!s.sent || s.reports >= 12 || (s.last_state == ai.state_key && s.last_reason == reason))
            return false;
        s.last_state = ai.state_key;
        s.last_reason = reason;
        ++s.reports;
        line = camp_line(s,"progress") + " hold=" + reason + " state=" + std::to_string(ai.state_key) +
            " applied_pace=" + std::to_string(pace_applied) +
            " remaining=" + std::to_string(w::distance(s.goal,f.there)) +
            " end_checked=" + std::to_string(s.endpoint_at != 0) +
            " gap=" + std::to_string(w::distance(f.here,f.there)) + (s.transfer ? offsets() : "");
        return true;
    };
    if (s.sent && !s.advanced && now-s.sent >= 8000 && !s.warned) {
        s.warned = true;
        if (!recovery.departure && (recovery.phase == camp::Recovery::Phase::Failure ||
            recovery.phase == camp::Recovery::Phase::Idle || recovery.phase == camp::Recovery::Phase::Greeting) &&
            recovery.ticket == s.request.tick && recovery.issued >= s.sent &&
            recovery.serial == probe.camp_serial.load())
            feedback = "Luke lost the path. Stay within 6 until he is idle, then walk on.";
        line = camp_line(s,"no-progress") + " state=" + std::to_string(ai.state_key);
        return true;
    }
    if (now < s.next_retry || (s.sent && now-s.sent < 500) ||
        (!s.sent && w::flat(s.origin,f.here) < (w::flat(s.origin,s.home) >= w::Trail::stop ? 1.f : 3.f)))
        return false;
    if (working) {
        // A schedule can reassert itself. Never flood the game if the
        // previous event has not produced a departure or an approach.
        if (now-s.stable < 300 || (s.sent && !s.advanced && now-s.sent < 8000)) return false;
    } else if (!s.sent) return false;
    const auto seq = probe.camp_serial.load();
    // A verified failed destination is obsolete once the player has
    // physically returned to Luke. Rebuild only from the close pass.
    // Wait for a new player movement and a fresh matching idle to resume.
    if (!recovery.departure && !s.rejoined && s.moved && s.sent && !s.advanced && !s.paused && recovery.issued >= s.sent &&
        w::distance(s.from,f.there) <= 1.f && w::distance(f.here,f.there) <= 6.f &&
        recovery.idle_at(ai,s.request.tick,now,seq)) {
        s.trail = {};
        s.trail.sample(f.tick,f.here);
        s.rejoined = true;
        s.rejoin_origin = f.here;
        feedback = "Luke is nearby. Walk on when he finishes greeting you.";
        line = camp_line(s,"rejoined") + " gap=" + std::to_string(w::distance(f.here,f.there));
        return true;
    }
    const auto retry = s.retry(recovery,ai,now,seq,f.there,f.here) ? seq : uint64_t{};
    const auto redirect = s.turning_home(ai,f.there,f.here,departure,now,seq) ? seq : uint64_t{};
    const bool extending = !redirect && s.sent && camp::approach(ai);
    if (!redirect && !retry && !s.allowed(ai,extending)) return observe(s.advanced ? "cursor" : "approach");
    if (s.sent && ai.state_key == camp::move_end && w::distance(s.goal,f.there) > camp::Session::arrival_radius)
        return observe("departing");
    const auto gap = w::distance(f.here,f.there);
    const char* stage = "camp";
    uint32_t result = UINT32_MAX;
    const char* skipped = nullptr;
    std::string landing_note;
    if (!s.transfers_off && now >= s.next_surface &&
        extending && s.advanced && !s.landed && !s.paused && continuous && now >= f.tick &&
        now-f.tick <= 100 && gap >= camp::CatchUp::threshold && gap <= 90.f &&
        (!s.transfer || now-s.transfer >= w::Recall::retry)) {
        w::Point target{};
        if (s.trail.landing(f.here,target,w::Trail::stop)) {
            camp::Surface surface{};
            camp::GroundProbe ground{resident_layers};
            const auto ray = [&](w::Point p, float& height, float& normal) {
                return ground.read(p,height,normal,resident_ray);
            };
            const auto surface_log = [&] {
                return " sample=" + std::to_string(surface.samples) + " rays=" + std::to_string(ground.casts) +
                    " layer=" + std::to_string(ground.layer) + " floor_offset=" + std::to_string(ground.delta);
            };
            if (!surface.check(target,ray)) {
                skipped = surface.refused;
            } else {
                const camp::CatchUp transfer{s.request,now,f.tick,seq,f.here,f.there,target,
                    surface.floor,surface.arrival(target.y),surface.bottom,surface.top};
                landing_note = " start_floor=" + std::to_string(f.there.y-surface.floor) +
                    " clearance=" + std::to_string(f.there.y-(std::max)(target.y,surface.top)) +
                    " drop=" + std::to_string(f.there.y-surface.bottom);
                if (!transfer.level(f.there.y)) {
                    skipped = "height-gap";
                } else {
                    const auto sent = camp_move(f,s,ai,target,true,0,w::Pace::Walk,result,stage,&transfer);
                    if (sent == O::RecallQueued) {
                        s.transfer = now;
                        s.landing = target;
                        s.floor = surface.floor;
                        s.next_sample = s.close_tick = 0;
                        line = camp_line(s,"catchup-request") + " gap=" + std::to_string(gap) +
                            " behind=" + std::to_string(w::distance(target,f.here)) +
                            " relief=" + std::to_string(surface.top-surface.bottom) +
                            " lift=" + std::to_string(transfer.raised-target.y) +
                            landing_note + surface_log() + offsets();
                        return true;
                    }
                    if (sent == O::Fault || sent == O::Layout || sent == O::Expired || sent == O::Actor)
                        return stop(label(sent),"Camp follow ended. Could not verify Luke.",true);
                    if (sent != O::Backoff || std::string_view(stage) != "resident-height") return observe(stage);
                    skipped = "height-changed";
                }
            }
            // Only transfer is deferred. Still extend a verified walking
            // route on this frame if the navigator can use another step.
            s.next_surface = now + 650;
            landing_note += surface_log() + " teleport_skip=" + skipped;
        }
    }
    auto plan = s.next_leg(now,f.here,f.there,extending);
    // A verified homeward spline can start before the player leaves
    // enough new trail. Use only the confirmed, still grounded point.
    if (!plan && redirect && s.transfer && !s.transfers_off &&
        w::distance(s.goal,s.landing) <= .001f && s.safe_leg(f.here,f.there,s.goal) &&
        (plan.why == O::ShortTrail || plan.why == O::NoLeg) && s.trail.contains_landing(s.goal))
        plan = {O::Goal,s.goal};
    if (!plan) {
        if (skipped) {
            const bool report = observe(skipped);
            if (report) line += landing_note;
            return report;
        }
        const auto renew = s.pinned && departure.completed_pin(s.last_pin,s.pin_serial,now,seq) ? seq : uint64_t{};
        if (!extending || !s.hold(now,ai,f.here,f.there,renew != 0)) return observe(label(plan.why));
        const auto held = camp_move(f,s,ai,s.goal,true,0,w::Pace::Walk,result,stage,nullptr,renew);
        if (held == O::Busy || held == O::QueueBusy || held == O::Backoff) return observe(stage);
        if (held == O::Fault || held == O::Layout || held == O::Expired || held == O::Actor)
            return stop(label(held),"Camp follow ended. Could not verify Luke.",true);
        s.last_pin = now;
        s.pin_serial = seq;
        s.pinned = true;
        s.next_retry = now+500;
        if (held != O::Queued) return observe(label(held));
        s.landed = false;
        line = camp_line(s,"hold") + " renew=" + std::to_string(renew != 0) +
            " gap=" + std::to_string(gap) +
            " remaining=" + std::to_string(w::distance(s.goal,f.there));
        return true;
    }
    if (!s.safe_leg(f.here,f.there,*plan)) return observe("unsafe-leg");
    const auto length = w::distance(*plan,f.there);
    const auto pace = s.pace(plan,gap,length,retry || redirect);
    const auto status = camp_move(f,s,ai,*plan,extending,redirect,pace,result,stage,nullptr,0,retry);
    if (status == O::Busy || status == O::QueueBusy || status == O::Backoff) return observe(stage);
    if (status == O::Combat || status == O::Inactive || status == O::Riding || status == O::Rejected) {
        s.failures = (std::min)(s.failures+1, 5u);
        s.next_retry = now + (uint64_t{250} << s.failures);
        return observe(label(status));
    }
    if (status != O::Queued) {
        stop(label(status),"Luke could not take the camp walk. No summon sent.",true);
        line += std::string(" stage=") + stage + " result=" + std::to_string(result);
        return true;
    }
    const bool resumed = s.sent && working;
    s.sent = now;
    s.last_arrival = s.next_retry = s.still = s.endpoint_at = s.failed_departure = 0;
    s.pinned = s.landed = s.rejoined = false;
    s.last_pace = pace;
    s.failures = 0;
    s.warned = false;
    ++s.attempts;
    s.goal = *plan;
    s.from = f.there;
    s.reached = s.advanced = false;
    s.last_reason = nullptr;
    s.reports = 0;
    s.trail.sent(now,f.there,*plan,plan.route);
    line = camp_line(s,"queued") + " result=" + std::to_string(result) +
        " leg=" + std::to_string(w::distance(s.from,s.goal)) + " extend=" + std::to_string(extending) +
        " state=" + std::to_string(ai.state_key) + " gap=" + std::to_string(gap) +
        " retry_path=" + std::to_string(retry != 0) +
        " retry_end=" + std::to_string(retry && recovery.departure) +
        " redirect=" + std::to_string(redirect != 0) + " resume=" + std::to_string(resumed) +
        " pace_request=" + std::to_string(static_cast<unsigned>(pace)) +
        " ready_ms=" + std::to_string(now-s.ready_at) +
        " from_camp=" + std::to_string(w::distance(f.there,s.home)) + landing_note;
    return true;
}

// Keep frame reporting separate from movement decisions. A confirmation
// must never delay an extension or hide an error on the same frame.
bool camp_frame(camp::Session& s, uint64_t now, std::string& line, const char*& feedback) {
    const bool moved = s.moved;
    const auto reported = camp_frame_step(s,now,line,feedback);
    if (moved || !s.moved || s.returning || feedback) return reported;
    feedback = "Luke is following. Ctrl+Shift+F8 releases him.";
    if (!reported) line = camp_line(s,"moving");
    line += " motion_ms=" + std::to_string(now-s.ready_at);
    return true;
}
