// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Passive observers plus the private pilot's verified duration and support
// input routes. No Lua from these hooks.
namespace companion_trace {
struct Probe {
    SRWLOCK lock = SRWLOCK_INIT;
    std::atomic<uint64_t> until{0}, generation{1};
    companions::Capture capture{};
    std::atomic<uint32_t> skipped{0}, invalid{0};
    std::atomic<bool> pending{false}, diagnostic{false};
    std::atomic<bool> watching_support{false};
#ifdef BSX_COMPANION_WALK_TRIAL
    std::atomic<bool> walk_ready{false};
    std::atomic<uint64_t> walk_serial{0};
    std::atomic<uint64_t> walk_hire{0};
    std::atomic<uint32_t> walk_ended{0};
    bool walk_pilot = false; // under lock, refreshed only on an owner roster copy
    companions::walk::Signal walk_signal{};
    companions::walk::DestinationStart walk_start{};
    companions::walk::PaceTicket walk_pace{};
    companions::walk::ManualArm manual{};
    companions::walk::Timing preferences{};
    companions::walk::DeadlineReport deadline{};
    companions::walk::Wheel wheel{};
    companions::camp::Gate camp{};
    std::atomic<uint32_t> camp_actor{0}, camp_ended{0};
    std::atomic<uint64_t> camp_ticket{0}, camp_serial{0};
    std::atomic<bool> selection_ready{false};
    std::atomic<uint32_t> selection_missed{0};
    std::atomic<uint64_t> queue_enter{0}, queue_return{0}, observed_event{0}, returned_event{0};
    std::atomic<bool> input_ready{false}, wheel_ready{false};
    std::atomic<const char*> wheel_feedback{nullptr};
    uint32_t leaving = 0;
    uintptr_t notice_return = 0;
    std::atomic<bool> wait_ready{false}, wait_report{false};
    uintptr_t wait_user = 0; // Reject the session user where the controlled character is required.
    std::atomic<bool> controls{false};
    uintptr_t remove_effect = 0;
#endif
#ifdef BSX_COMPANION_DISTANCE_TRIAL
    std::atomic<bool> distance_candidate{false};
    std::atomic<bool> distance_ready{false};
    std::atomic<uint32_t> distance_actor{0};
    std::atomic<uint32_t> distance_owner{0};
    std::atomic<bool> follow_ready{false};
    companions::FollowSites follow_sites{};
    std::atomic<uintptr_t> formation_after{0};
    uintptr_t distance_clock = 0;
    companions::DistanceTables distance_tables{};
    cdal::hooks::MidHook* distance = nullptr;
#endif
    uintptr_t client = 0, server = 0, key_offset = 0;
    uintptr_t image = 0;
    uint32_t image_size = 0;
    std::atomic<bool> logout_enabled{false};
    cdal::hooks::MidHook* add = nullptr;
    cdal::hooks::MidHook* remove = nullptr;
};
Probe probe;

#ifdef BSX_COMPANION_WALK_TRIAL
// Invalidate before the try-lock. Even a lost terminal observation must
// disarm the next FRAME. A reused key stays ineligible in this world.
void end_walk(uint32_t key) noexcept {
    if (key && key == probe.camp_actor.load()) probe.camp_ended.store(key);
    if (key && key == probe.distance_actor.load()) {
        probe.walk_ended.store(key);
        ++probe.walk_serial;
    }
}
#endif

#ifdef BSX_COMPANION_DISTANCE_TRIAL
// Sample outside the capture lock, only for the selected server actor.
uint64_t distance_stamp() noexcept {
    __try { return reinterpret_cast<uint64_t (*)()>(probe.distance_clock)(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
#endif

uint32_t site(const cdal_context& c) noexcept {
    return companions::return_site(c.rsp, probe.image, probe.image_size, [](uintptr_t p, uintptr_t& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    });
}

void note_snapshot(const companions::Snapshot& snap, const companions::RosterDetails* details,
                   uint32_t selected, uint64_t generation) noexcept {
    if (!probe.logout_enabled.load() || !probe.diagnostic.load() || (!details && !selected)) return;
    if (!TryAcquireSRWLockExclusive(&probe.lock)) { ++probe.skipped; return; }
    if (generation == probe.generation.load()) {
        const auto now = GetTickCount64();
        // A selected read can now carry the support list too. It still only
        // verifies: registrations come from an unselected owner copy, as before.
        if (details && !selected) {
            probe.capture.roster(snap, details->support, now);
#ifdef BSX_COMPANION_DISTANCE_TRIAL
            probe.distance_actor.store(probe.capture.trial.actor);
            probe.distance_owner.store(probe.capture.trial.owner);
#ifdef BSX_COMPANION_WALK_TRIAL
            probe.camp.observe(snap, *details, probe.capture, generation, now);
            probe.camp_actor.store(probe.camp.offer.actor);
            probe.walk_hire.store(probe.capture.trial.hire);
            probe.walk_pilot = companions::walk::pilot(snap, *details, probe.capture.trial.hire);
            if (!probe.walk_pilot) ++probe.walk_serial;
            const auto& t = probe.capture.trial;
            auto& wheel = probe.wheel;
            if (probe.walk_pilot && wheel.owner == t.owner && wheel.hire == t.hire) {
                if (t.actor && t.tick == wheel.tick) wheel.paired = true;
                if (probe.leaving && !t.actor && !probe.capture.watch_count) {
                    probe.leaving = 0;
                    wheel.pressed = 0;
                    probe.wheel_feedback.store("Luke has left. The support slot is empty.");
                }
            }
#endif
#endif
            probe.watching_support.store(probe.capture.watch_count != 0);
        }
        if (selected) probe.capture.verify(snap, selected, now);
    }
    ReleaseSRWLockExclusive(&probe.lock);
}

// Both entries take the actor in RCX. Only Logout has the reason in R8B.
// DoLogout also covers inlined paths which never entered Logout.
void observe_logout(const cdal_context& c, bool before_forwarding) noexcept {
    uint8_t reason = static_cast<uint8_t>(c.r8);
    if (before_forwarding && reason != 89 && reason != 25) return;
    if (!probe.logout_enabled.load() || !probe.diagnostic.load()) return;
    const auto generation = probe.generation.load();
    const auto now = GetTickCount64();
    if (now >= probe.until.load()) return;
    constexpr uintptr_t reason_offset = 0x9c; // ServerActor::DoLogout, checked on both supported layouts.
    uint32_t key = 0;
    if (!c.rcx || c.rcx > UINTPTR_MAX - reason_offset ||
        !seh_copy(&key, reinterpret_cast<const void*>(c.rcx + probe.key_offset), sizeof key) || !key) return;
#ifdef BSX_COMPANION_WALK_TRIAL
    end_walk(key);
#endif
    if (!before_forwarding &&
        !seh_copy(&reason, reinterpret_cast<const void*>(c.rcx + reason_offset), sizeof reason)) return;
    if (!TryAcquireSRWLockExclusive(&probe.lock)) { ++probe.skipped; return; }
    const auto hints = [&]() noexcept {
        const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
        if (reason == 25) {
            // Collection has a different frame. Only the original return site applies.
            companions::LogoutHints h{};
            h.caller = companions::stack_sites(c.rsp, reinterpret_cast<uintptr_t>(tib->StackLimit),
                reinterpret_cast<uintptr_t>(tib->StackBase), probe.image, probe.image_size,
                [](uintptr_t p, uintptr_t& v) noexcept {
                    return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
                })(0);
            return h;
        }
        return companions::logout_hints(c.rsp, reinterpret_cast<uintptr_t>(tib->StackLimit),
            reinterpret_cast<uintptr_t>(tib->StackBase),
            probe.image, probe.image_size, [](uintptr_t p, uintptr_t& v) noexcept {
                return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
            });
    };
    if (generation == probe.generation.load()) {
        const auto thread = GetCurrentThreadId();
        const bool logged = before_forwarding
            ? probe.capture.record_logout(companions::CaptureKind::SupportLogoutCall, key, reason, 0,
                                          now, thread, hints)
            : probe.capture.logout(key, reason, site(c), now, thread);
        if (logged) probe.pending.store(true);
    }
    ReleaseSRWLockExclusive(&probe.lock);
}

bool install_logout() {
    using namespace cdal::ids;
    constexpr uint32_t ids[]{ServerActor::DoLogout, Actor::Key};
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    const auto fail = [&](const char* reason) {
        report_cdal_feature_ids("BSX.Lua", "CompanionLogout", false, reason, ids, count);
        return false;
    };
    char missing[512]{};
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        return fail(missing[0] ? missing : "server logout ID missing");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("server logout ID unavailable");
    if (probe.key_offset != 0x60) return fail("unrecognized server actor key layout");
    std::string err;
    auto hook = cdal::hooks::MidHook::create(ServerActor::DoLogout, [](cdal_context& c) {
        observe_logout(c, false);
    }, {"BSX.Lua.Companions", 0}, &err);
    if (!hook) return fail(err.c_str());
    // The shared hook manager keeps other users of DoLogout in the chain.
    static const auto* installed = new cdal::hooks::MidHook(std::move(hook));
    (void)installed;
    probe.logout_enabled.store(true);
    report_cdal_feature_ids("BSX.Lua", "CompanionLogout", true, "", ids, count);
    return true;
}

// Join the same body as BSX.Lua.Physics.CorpseLogout. CDAL runs all mid
// observers before the function chain, including when that chain came first.
// Keep the downstream observer usable if this independent probe is unavailable.
bool install_logout_caller() {
    using namespace cdal::ids;
    constexpr uint32_t ids[]{ServerActor::Logout, Actor::Key};
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    const auto fail = [&](const char* reason) {
        report_cdal_feature_ids("BSX.Lua", "CompanionLogoutCaller", false, reason, ids, count);
        return false;
    };
    char missing[512]{};
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        return fail(missing[0] ? missing : "server logout caller ID missing");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("server logout caller ID unavailable");
    if (probe.key_offset != 0x60) return fail("unrecognized server actor key layout");
    const auto stub = cdal_address(ServerActor::Logout);
    const auto in_image = [](uintptr_t p) {
        return probe.image && probe.image_size >= 5 && p > probe.image && p - probe.image <= probe.image_size - 5;
    };
    if (!in_image(stub)) return fail("server logout entry outside game image");
    std::string err;
    const auto jump = cdal::hooks::read_original(stub, 5, nullptr, &err);
    if (jump.empty()) return fail(err.empty() ? "unreadable server logout entry" : err.c_str());
    uintptr_t target = 0;
    if (!vfx_runtime::detail::follow_jmp_rel32(jump.data(), jump.size(), stub, target) ||
        !in_image(target) || target == stub) return fail("unrecognized server logout forwarding jump");
    auto hook = cdal::hooks::MidHook::create_at(target, [](cdal_context& c) {
        observe_logout(c, true);
    }, {"BSX.Lua.Companions", 0}, &err);
    if (!hook) return fail(err.c_str());
    static const auto* installed = new cdal::hooks::MidHook(std::move(hook));
    (void)installed;
    report_cdal_feature_ids("BSX.Lua", "CompanionLogoutCaller", true, "", ids, count);
    return true;
}

// The AI action can also run during a salute, death or other cleanup. Keep
// this an entry observer. Never write the result or redirect the call.
std::atomic<uintptr_t> server_ai_slot{0};
template<bool Selecting>
void observe_ai(const cdal_context& c) noexcept {
    const auto slot = server_ai_slot.load();
    if (!slot) return;
    const auto generation = probe.generation.load();
    const auto now = GetTickCount64();
    if (!probe.diagnostic.load() || !probe.watching_support.load() || now >= probe.until.load()) {
#ifdef BSX_COMPANION_WALK_TRIAL
        if (probe.walk_ready.load() && probe.distance_actor.load()) ++probe.walk_serial;
        if (probe.camp_actor.load()) ++probe.camp_serial;
#endif
        return;
    }
    const auto read = [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    };
    // The dispatcher forwards its RCX execution object to the action in R8.
    const auto context = Selecting ? c.rcx : c.r8;
    const auto key = companions::ai_actor(context, slot, read);
    if (!key) return;
#ifdef BSX_COMPANION_WALK_TRIAL
    // Invalidate any earlier idle selection even if this capture contends.
    // Never enter the AI queue here. Only FRAME can consume a signal.
    const auto camp_seq = key == probe.camp_actor.load()
        ? ++probe.camp_serial : uint64_t{};
    const bool paired_actor = probe.walk_ready.load() && key == probe.distance_actor.load();
    const auto serial = paired_actor ? ++probe.walk_serial : uint64_t{};
    if constexpr (!Selecting) end_walk(key);
    const auto clock = Selecting && paired_actor ? distance_stamp() : uint64_t{};
#endif
    if (!TryAcquireSRWLockExclusive(&probe.lock)) { ++probe.skipped; return; }
    constexpr auto kind = Selecting ? companions::CaptureKind::SupportAiSelect
                                    : companions::CaptureKind::SupportAiLogout;
    if (generation == probe.generation.load() && probe.capture.support_match(key, now)) {
        companions::AiAction action{};
        bool ok = false;
        if constexpr (Selecting) {
            const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
            ok = companions::ai_selection(c.r8, reinterpret_cast<uintptr_t>(tib->StackLimit),
                reinterpret_cast<uintptr_t>(tib->StackBase), key, action, read);
        } else {
            ok = companions::ai_action(c.r9, action, read);
        }
        if (ok && companions::ai_actor(context, slot, read) == key) {
#ifdef BSX_COMPANION_WALK_TRIAL
            // Publish independently of the bounded diagnostic ring.
            if constexpr (Selecting) {
                if (camp_seq && camp_seq == probe.camp_serial.load() && probe.camp.offer.actor == key) {
                    if (probe.camp_ticket.load()) {
                        probe.camp.departure.observe(action,now,camp_seq,GetCurrentThreadId());
                        probe.camp.recovery.observe(action,now,camp_seq,GetCurrentThreadId());
                        probe.camp.stride.observe(action,camp_seq);
                    } else {
                        probe.camp.home.observe(action,now,camp_seq,GetCurrentThreadId());
                    }
                }
                if (probe.walk_pilot && serial && serial == probe.walk_serial.load() && key != probe.walk_ended.load()) {
                    probe.walk_pace.observe(serial, action);
                    auto& arm = probe.manual;
                    if (action == companions::walk::hide_end && arm.matches(probe.capture,generation,now) &&
                        key == probe.capture.trial.actor) {
                        arm.wheel = probe.capture.trial.tick;
                        arm.actor = key;
                        arm.thread = GetCurrentThreadId();
                        arm.serial = serial;
                        arm.selected = now;
                    }
                    probe.walk_signal = companions::walk::Signal::from(
                        probe.capture, generation, now, clock, serial, key, action, &probe.walk_start,
                        &probe.walk_signal);
                }
            }
#endif
            if (probe.capture.record_support(kind, key, GetCurrentThreadId(), site(c), now,
                    [&](companions::CaptureRecord& record) noexcept {
                        record.action = action;
                        return true;
                    })) probe.pending.store(true);
        } else ++probe.invalid;
    }
    ReleaseSRWLockExclusive(&probe.lock);
}

template<bool Selecting>
bool install_ai() {
    using namespace cdal::ids;
    constexpr auto feature = Selecting ? "CompanionAiSelect" : "CompanionAiLogout";
    constexpr uint32_t ids[]{Selecting ? Unclassified::StayInSightFunctionD : Unclassified::StayInSightFunctionE,
                              ServerAiActorComponent::Slot66,
                              Actor::Key, Actor::Components, ActorComponents::Ai};
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    const auto fail = [&](const char* reason) {
        report_cdal_feature_ids("BSX.Lua", feature, false, reason, ids, count);
        return false;
    };
    char missing[512]{};
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        return fail(missing[0] ? missing : "AI logout ID missing");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("AI logout ID unavailable");
    uint64_t ai = 0;
    const auto slot = cdal_address(ServerAiActorComponent::Slot66);
    if (!slot || probe.key_offset != 0x60 || state.off_actor_components != 0x68 ||
        cdal_value(ActorComponents::Ai, &ai) != CDAL_OK || ai != 0x58)
        return fail("unrecognized AI component layout");
    std::string err;
    auto hook = cdal::hooks::MidHook::create(ids[0], [](cdal_context& c) {
        observe_ai<Selecting>(c);
    }, {"BSX.Lua.Companions", 0}, &err);
    if (!hook) return fail(err.c_str());
    static const auto* installed = new cdal::hooks::MidHook(std::move(hook));
    (void)installed;
    server_ai_slot.store(slot);
    report_cdal_feature_ids("BSX.Lua", feature, true, "", ids, count);
    return true;
}

// The game schedules expiry. Observe the incoming duration separately from
// the two client acknowledgements, only for a verified hire.
companions::TimerTables timer_tables{};
std::atomic<bool> timer_ready{false};
#ifdef BSX_COMPANION_WALK_TRIAL
// Set only the expiry of the *incoming* stack copy before native scheduling.
// Never touch a stored record, the skill table, the owner cooldown or other hires.
template<class Read>
const char* manual_duration(const cdal_context& c, uint64_t generation, uint64_t now,
                     companions::CaptureRecord& record, Read read) noexcept {
    using namespace companions;
    auto& arm = probe.manual;
    auto& t = probe.capture.trial;
    if (!arm.armed) return "no-wheel";
    if (!arm.timing.override_stay()) return "game";
    if (!probe.controls.load() || !probe.walk_ready.load() || !probe.walk_pilot ||
        t.actor == probe.walk_ended.load() || record.distance_actor != DistanceActor::ChildOnly) return "actor";
    if (!arm.selected) return "selection";
    if (!arm.accepts(probe.capture,generation,now,probe.walk_serial.load(),GetCurrentThreadId(),
                     record.timer,record.distance_game_ms)) return "request";
    const auto stay = arm.timing.stay;
    arm = {};
    const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
    const walk::Incoming frame{reinterpret_cast<uintptr_t>(tib->StackLimit),
        reinterpret_cast<uintptr_t>(tib->StackBase),c.rsp,c.rbp,c.rdx,c.r8,c.rcx,c.r14};
    uintptr_t actor = 0, slot = 0;
    auto trial = t;
    trial.window.actor_type = record.distance_actor;
    DistanceActor type{};
    float radius = 0;
    TimerSample last{};
    if (!read(c.rcx+8,actor) || !frame.local(actor,read)) return "frame";
    if (!read(timer_tables.server+47*sizeof(uintptr_t),slot) || !slot) return "slot";
    const auto checked = distance_identity(probe.distance_tables,actor,trial,type,radius,read);
    if (checked != DistanceDecision::None) return distance_label(checked);
    if (!timer_request(c.r8,timer_tables,last,read) || !(last == record.timer) ||
        generation != probe.generation.load() || t.actor == probe.walk_ended.load()) return "changed";
    const auto end = last.start + stay;
    if (!seh_copy(reinterpret_cast<void*>(frame.deadline()), &end, sizeof end)) return "write-failed";
    record.timer.end = end;
    t.window.manual = stay == SupportWindow::manual_ms;
    return "selected";
}
#endif
template<companions::CaptureKind Kind>
void observe_timer(const cdal_context& c) noexcept {
    constexpr bool request = Kind == companions::CaptureKind::TimerRequest;
    if (!probe.watching_support.load() || !probe.diagnostic.load() || !c.r8) return;
    if constexpr (request) if (!timer_ready.load()) return;
    const auto generation = probe.generation.load();
    const auto now = GetTickCount64();
    if (now >= probe.until.load()) return;
    const auto read = [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    };
    if constexpr (!request) {
        uint32_t skill = 0;
        if (!read(c.r8, skill) || skill != companions::TimerSample::skill) return;
    }
    const uintptr_t vt = request ? timer_tables.server : 0;
    const auto key = companions::skill_actor(c.rcx, vt, read);
    if (!key) return;
#ifdef BSX_COMPANION_WALK_TRIAL
    if constexpr (Kind == companions::CaptureKind::TimerRemove) end_walk(key);
#endif
#ifdef BSX_COMPANION_DISTANCE_TRIAL
    [[maybe_unused]] uint64_t game_ms = 0;
    if constexpr (request) {
        if (probe.distance_ready.load() && key == probe.distance_actor.load()) game_ms = distance_stamp();
    }
#endif
    if (!TryAcquireSRWLockExclusive(&probe.lock)) { ++probe.skipped; return; }
    if (generation == probe.generation.load() &&
        probe.capture.record_support(Kind, key, GetCurrentThreadId(), site(c), now,
            [&](companions::CaptureRecord& record) noexcept {
                const auto sample = [&](companions::TimerSample& out) {
                    if constexpr (request) return companions::timer_request(c.r8, timer_tables, out, read);
                    else return companions::timer_ack(c.r8, out, read);
                };
                companions::TimerSample again{};
                if (!sample(record.timer)) return false;
                if (sample(again) && again == record.timer) {
#ifdef BSX_COMPANION_DISTANCE_TRIAL
                    if constexpr (request) {
                        if (probe.distance_ready.load()) {
                            uintptr_t table = 0;
                            if (companions::skill_actor(c.rcx, vt, read, &table) != key) {
                                ++probe.invalid;
                                return false;
                            }
                            record.distance_actor = probe.distance_tables.classify(table);
                            record.distance_game_ms = game_ms;
#ifdef BSX_COMPANION_WALK_TRIAL
                            record.stay_check = manual_duration(c,generation,now,record,read);
#endif
                            return true;
                        }
                    }
#endif
                    if (companions::skill_actor(c.rcx, vt, read) == key) return true;
                }
                ++probe.invalid;
                return false;
            })) probe.pending.store(true);
#ifdef BSX_COMPANION_DISTANCE_TRIAL
    if (probe.capture.trial.window.paired(now) && probe.follow_ready.load())
        probe.capture.trial.follow.enabled = true;
    probe.distance_candidate.store(probe.capture.trial.window.paired(now));
#endif
    ReleaseSRWLockExclusive(&probe.lock);
}

template<companions::CaptureKind Kind>
bool install_timer() {
    using namespace cdal::ids;
    constexpr bool request = Kind == companions::CaptureKind::TimerRequest;
    constexpr bool applying = Kind == companions::CaptureKind::TimerApply;
    constexpr auto feature = request ? "CompanionTimerRequest" :
                             applying ? "CompanionTimerApply" : "CompanionTimerRemove";
    constexpr uint32_t server[]{pa::ServerSkillActorComponent::Slot47, Actor::Key, Actor::Components,
        pa::ServerSkillActorComponent::vftable, SkillInfo::sTable, pa::SkillInfoManager::vftable, BuffRecord::Stride};
    constexpr uint32_t client[]{applying ? ClientSkillActorComponent::ApplyBuffAck :
        ClientSkillActorComponent::UnapplyBuffAck, Actor::Key, Actor::Components};
    const auto* ids = request ? server : client;
    constexpr auto count = static_cast<uint32_t>(request ? std::size(server) : std::size(client));
    const auto fail = [&](const char* reason) {
        report_cdal_feature_ids("BSX.Lua", feature, false, reason, ids, count);
        return false;
    };
    char missing[512]{};
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        return fail(missing[0] ? missing : "timer ID missing");
    for (uint32_t i = 0; i < count; ++i)
        if (!cdal_build_supports(ids[i], 0)) return fail("timer ID unavailable");
    if (probe.key_offset != 0x60 || state.off_actor_components != 0x68)
        return fail("unrecognized skill actor layout");
    if constexpr (request) {
        uint64_t stride = 0;
        timer_tables = {cdal_address(server[3]), cdal_address(server[4]), cdal_address(server[5])};
        if (!timer_tables.server || !timer_tables.manager_slot || !timer_tables.manager_vt ||
            cdal_value(BuffRecord::Stride, &stride) != CDAL_OK || stride != 0x150)
            return fail("unrecognized timer record layout");
    }
    std::string err;
    auto hook = cdal::hooks::MidHook::create(ids[0], [](cdal_context& c) {
        observe_timer<Kind>(c);
    }, {"BSX.Lua.Companions", 0}, &err);
    if (!hook) return fail(err.c_str());
    static const auto* installed = new cdal::hooks::MidHook(std::move(hook));
    (void)installed;
    if constexpr (request) timer_ready.store(true);
    report_cdal_feature_ids("BSX.Lua", feature, true, "", ids, count);
    return true;
}

// Observe the sender before routing can break the call stack. On the other
// side, 6000 receives a clan and hire regardless of delivery or fallback.
// Never touch the event's owned payload or make a game call from here.
template<bool Sending>
void observe_unspawn(const cdal_context& c) noexcept {
    if constexpr (Sending) {
        // The sender zeroes R12D and R9D, saves length in R13D, and forwards
        // the descriptor and dispatcher from R14 and R15 on both layouts.
        if (c.r13 != 11 || c.r12 || c.r9 || c.r14 != c.r8 || c.r15 != c.rcx) return;
    }
    if (!probe.logout_enabled.load() || !probe.diagnostic.load()) return;
    const auto generation = probe.generation.load();
    const auto now = GetTickCount64();
    if (now >= probe.until.load()) return;
    const auto read = [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    };
    const uint64_t hire = Sending ? c.rbx : c.r8;
    uint32_t owner = 0;
    if constexpr (Sending) {
        if (!companions::unspawn_message(c.rdx, hire, owner, read)) return;
    } else {
        uintptr_t vt = 0, actor = 0;
        if (!c.rcx || c.rcx > UINTPTR_MAX - 8 || !read(c.rcx, vt) || vt != probe.server ||
            !read(c.rcx + 8, actor) || !actor || actor > UINTPTR_MAX - probe.key_offset ||
            !read(actor + probe.key_offset, owner) || !owner) return;
    }
#ifdef BSX_COMPANION_WALK_TRIAL
    if (owner == probe.distance_owner.load() && hire == probe.walk_hire.load())
        end_walk(probe.distance_actor.load());
#endif
    if (!TryAcquireSRWLockExclusive(&probe.lock)) { ++probe.skipped; return; }
    const auto hints = [&]() noexcept {
        const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
        return companions::unspawn_hints(Sending, companions::stack_sites(c.rsp,
            reinterpret_cast<uintptr_t>(tib->StackLimit), reinterpret_cast<uintptr_t>(tib->StackBase),
            probe.image, probe.image_size, read));
    };
    constexpr auto kind = Sending ? companions::CaptureKind::SupportUnspawnSend
                                  : companions::CaptureKind::SupportUnspawnCost;
    if (generation == probe.generation.load() &&
        probe.capture.record_unspawn(kind, owner, hire, now, GetCurrentThreadId(), hints))
        probe.pending.store(true);
    ReleaseSRWLockExclusive(&probe.lock);
}

template<bool Sending>
bool install_unspawn() {
    using namespace cdal::ids;
    constexpr auto feature = Sending ? "CompanionUnspawnSend" : "CompanionUnspawnCost";
    constexpr uint32_t sender[]{Troc::DispatchEvent};
    constexpr uint32_t cost[]{pa::ServerMercenaryClanActorComponent::UnsummonWithCostByMercenaryNo,
                              pa::ServerMercenaryClanActorComponent::vftable, Actor::Key};
    const auto* ids = Sending ? sender : cost;
    constexpr auto count = static_cast<uint32_t>(Sending ? std::size(sender) : std::size(cost));
    const auto fail = [&](const char* reason) {
        report_cdal_feature_ids("BSX.Lua", feature, false, reason, ids, count);
        return false;
    };
    char missing[512]{};
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        return fail(missing[0] ? missing : "unspawn ID missing");
    for (uint32_t i = 0; i < count; ++i)
        if (!cdal_build_supports(ids[i], 0)) return fail("unspawn ID unavailable");
    if (!probe.image || !probe.image_size) return fail("game image unavailable");
    if constexpr (!Sending) {
        if (probe.key_offset != 0x60 || probe.server != cdal_address(cost[1]))
            return fail("unrecognized server clan layout");
    }
    std::string err;
    auto hook = cdal::hooks::MidHook::create(ids[0], [](cdal_context& c) {
        observe_unspawn<Sending>(c);
    }, {"BSX.Lua.Companions", 0}, &err);
    if (!hook) return fail(err.c_str());
    static const auto* installed = new cdal::hooks::MidHook(std::move(hook));
    (void)installed;
    report_cdal_feature_ids("BSX.Lua", feature, true, "", ids, count);
    return true;
}

// Game-owned evaluations only. Forward the original two-argument call once,
// retain no condition, actor or context pointer, and return AL unchanged.
using Evaluate = uint8_t (*)(uintptr_t, uintptr_t);
struct Conditions {
    cdal::hooks::FunctionHook<Evaluate> unlock, eligibility;
    uintptr_t variable_table = 0;
    std::atomic<bool> enabled{false};
};
// Published before installation, with the same process lifetime as the entry probes.
Conditions& conditions() {
    static auto* hooks = new Conditions;
    return *hooks;
}

template<bool Unlock>
uint8_t observe_condition(uintptr_t condition, uintptr_t context) {
    using namespace companions;
    auto& hooks = conditions();
    const auto next = Unlock ? hooks.unlock.original() : hooks.eligibility.original();
    const auto generation = probe.generation.load();
    if (!hooks.enabled.load() || !probe.diagnostic.load() || GetTickCount64() >= probe.until.load())
        return next(condition, context);
    auto read = [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    };
    uint16_t index = UINT16_MAX;
    if constexpr (Unlock) {
        if (!condition || condition > UINTPTR_MAX - 0x20 || !read(condition + 0x18, index))
            return next(condition, context);
    }
    SupportCheck check{};
    const auto actor_key = [&](uintptr_t offset, uint32_t& key) {
        uintptr_t actor = 0;
        if (context && context <= UINTPTR_MAX - 0x840 && read(context + offset, actor) &&
            actor && actor <= UINTPTR_MAX - probe.key_offset) read(actor + probe.key_offset, key);
    };
    actor_key(0x828, check.subject);
    if constexpr (!Unlock) {
        uint32_t type = 0;
        if (context && context <= UINTPTR_MAX - 0x840 && read(context + 8, type) && type == 5)
            actor_key(0x830, check.other);
    }
    check.result = next(condition, context);
    if constexpr (Unlock) {
        if (!support_variable(hooks.variable_table, index, read)) return check.result;
    }
    const auto now = GetTickCount64();
    if (TryAcquireSRWLockExclusive(&probe.lock)) {
        const auto kind = Unlock ? CaptureKind::SupportUnlock : CaptureKind::SupportEligibility;
        if (generation == probe.generation.load() && probe.capture.condition(kind, check, now))
            probe.pending.store(true);
        ReleaseSRWLockExclusive(&probe.lock);
    } else ++probe.skipped;
    return check.result;
}

bool install_conditions() {
    using namespace cdal::ids;
    constexpr uint32_t ids[]{
        ConditionData_CheckGamePlayVariable::Evaluate, ConditionData_CanAddHyosi::Evaluate,
        GamePlayVariableInfoManager::sInstance, GamePlayVariableInfo::ReadBinary,
        DefinitionTable::Capacity, DefinitionTable::RowEntries, DefinitionEntry::Row, DefinitionRow::Key, Actor::Key
    };
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    auto& hooks = conditions();
    const auto fail = [&](const char* reason) {
        hooks.unlock.reset();
        hooks.eligibility.reset();
        report_cdal_feature_ids("BSX.Lua", "CompanionConditions", false, reason, ids, count);
        return false;
    };
    char missing[512]{};
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        return fail(missing[0] ? missing : "support condition ID missing");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("support condition ID unavailable");
    hooks.variable_table = cdal_address(GamePlayVariableInfoManager::sInstance);
    if (!hooks.variable_table || state.off_def_capacity != 0x20 || state.off_def_dir != 0x18 ||
        state.off_def_row != 0x20 || state.off_def_row_key != 0 || state.def_stride != 0x30)
        return fail("unrecognized support condition layout");
    std::string err;
    if (!hooks.unlock.install(ids[0], observe_condition<true>, {"BSX.Lua.Companions", 0}, &err) ||
        !hooks.eligibility.install(ids[1], observe_condition<false>, {"BSX.Lua.Companions", 0}, &err))
        return fail(err.c_str());
    hooks.enabled.store(true);
    report_cdal_feature_ids("BSX.Lua", "CompanionConditions", true, "", ids, count);
    return true;
}

// Sampling alone never invokes a slot or retains a control. The separate
// private input handler below routes only confirm on the isolated position.
std::atomic<uintptr_t> slot_table{0};
#ifdef BSX_COMPANION_WALK_TRIAL
void confirm_support(uintptr_t control) noexcept;
#endif
void observe_slot(cdal_context& c, companions::CaptureKind kind) noexcept {
    const auto table = slot_table.load();
    if (!table) return;
    const auto generation = probe.generation.load();
    const auto now = GetTickCount64();
    const bool tracing = probe.diagnostic.load() && now < probe.until.load();
    if (!tracing && kind != companions::CaptureKind::SlotInput) return;
    companions::QuickSlot slot{};
    const auto input = static_cast<uint8_t>(c.rdx);
    if (kind == companions::CaptureKind::SlotInput && input != 3 && input != 4) return;
    const bool valid = companions::copy_quick_slot(c.rcx, table, slot, [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    }, kind, input);
    if (valid && kind == companions::CaptureKind::SlotInput && !slot.support) return;
    bool routed = false;
#ifdef BSX_COMPANION_WALK_TRIAL
    if (valid && companions::walk::dedicated(slot) && probe.wheel_ready.load()) {
        routed = kind == companions::CaptureKind::SlotAction || companions::walk::confirm(slot);
        // Entry hook, before the native prologue. RCX and the caller's stack
        // are intact. The support handler returns straight to the UI caller.
        if (companions::walk::confirm(slot)) c.rip = reinterpret_cast<uintptr_t>(&confirm_support);
    }
#endif
    if (!tracing) return;
    if (!TryAcquireSRWLockExclusive(&probe.lock)) { ++probe.skipped; return; }
    if (generation == probe.generation.load() && !probe.capture.loading && now < probe.capture.log_until) {
        if (!valid) ++probe.invalid;
        else {
#ifdef BSX_COMPANION_WALK_TRIAL
            const auto prior = probe.capture.trial.tick;
#endif
            if (probe.capture.quick_slot(kind, slot, now, routed)) probe.pending.store(true);
#ifdef BSX_COMPANION_WALK_TRIAL
            const auto& t = probe.capture.trial;
            if (t.tick != prior) {
                probe.manual = {};
                if (kind == companions::CaptureKind::SlotAction && t.tick == now &&
                    probe.walk_pilot && probe.controls.load() && !t.actor) {
                    probe.manual = {generation,t.hire,t.tick,t.owner};
                    probe.manual.timing = probe.preferences;
                }
            }
#endif
        }
    }
    ReleaseSRWLockExclusive(&probe.lock);
}

bool matches_slot(uintptr_t table, uintptr_t index, uint32_t id) noexcept {
    uintptr_t entry = 0;
    return table && table <= UINTPTR_MAX - (index + 1) * sizeof entry &&
           seh_copy(&entry, reinterpret_cast<const void*>(table + index * sizeof entry), sizeof entry) &&
           entry && entry == cdal_address(id);
}

#ifdef BSX_COMPANION_WALK_TRIAL
#include "companion_wheel.inc"
#endif

bool install_input() {
    namespace ui = cdal::ids::pa::uiCommonScript::UIGamePlayControlMercenaryQuickSlot;
    constexpr uint32_t ids[]{ui::Slot184, ui::vftable};
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    const auto fail = [&](const char* reason) {
        report_cdal_feature_ids("BSX.Lua", "CompanionWheelInput", false, reason, ids, count);
        return false;
    };
    char missing[512]{};
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        return fail(missing[0] ? missing : "wheel input ID missing");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("wheel input ID unavailable");
    const auto table = cdal_address(ui::vftable);
    if (slot_table.load() != table || !matches_slot(table, 184, ui::Slot184))
        return fail("mercenary wheel input table mismatch");
    std::string err;
    auto hook = cdal::hooks::MidHook::create(ui::Slot184, [](cdal_context& c) {
        observe_slot(c, companions::CaptureKind::SlotInput);
    }, {"BSX.Lua.Companions", 0}, &err);
    if (!hook) return fail(err.c_str());
    static const auto* installed = new cdal::hooks::MidHook(std::move(hook));
    (void)installed;
#ifdef BSX_COMPANION_WALK_TRIAL
    probe.input_ready.store(true);
#endif
    report_cdal_feature_ids("BSX.Lua", "CompanionWheelInput", true, "", ids, count);
    return true;
}

bool install_slots() {
    namespace ui = cdal::ids::pa::uiCommonScript::UIGamePlayControlMercenaryQuickSlot;
    constexpr uint32_t ids[]{ui::Slot168, ui::Slot170, ui::vftable};
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    const auto fail = [&](const char* reason) {
        report_cdal_feature_ids("BSX.Lua", "CompanionQuickSlot", false, reason, ids, count);
        return false;
    };
    char missing[512]{};
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        return fail(missing[0] ? missing : "quick slot ID missing");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("quick slot ID unavailable");
    const auto table = cdal_address(ui::vftable);
    if (!matches_slot(table, 168, ui::Slot168) || !matches_slot(table, 170, ui::Slot170))
        return fail("mercenary quick slot table mismatch");
    using Hook = cdal::hooks::MidHook;
    std::string err;
    auto refresh = Hook::create(ui::Slot168, [](cdal_context& c) {
        observe_slot(c, companions::CaptureKind::SlotRefresh);
    }, {"BSX.Lua.Companions", 0}, &err);
    if (!refresh) return fail(err.c_str());
    auto action = Hook::create(ui::Slot170, [](cdal_context& c) {
        observe_slot(c, companions::CaptureKind::SlotAction);
    }, {"BSX.Lua.Companions", 0}, &err);
    if (!action) return fail(err.c_str());
    // Same process lifetime as the other probes. Polling controls capture.
    struct Slots { Hook refresh, action; };
    static const auto* installed = new Slots{std::move(refresh), std::move(action)};
    (void)installed;
    slot_table.store(table);
    report_cdal_feature_ids("BSX.Lua", "CompanionQuickSlot", true, "", ids, count);
    return true;
}

void observe(const cdal_context& c, bool adding) noexcept {
    const auto generation = probe.generation.load();
    const auto now = GetTickCount64();
    if (now >= probe.until.load()) return;
    auto read = [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    };
    uintptr_t vt = 0, owner = 0;
    companions::CaptureRecord record{};
    record.kind = adding ? companions::CaptureKind::Add : companions::CaptureKind::Remove;
    record.tick = now;
    auto& event = record.call;
    if (!c.rcx || !c.r8 || !read(c.rcx, vt) || (vt != probe.client && vt != probe.server) ||
        !read(c.rcx + 8, owner) || !owner || !read(owner + probe.key_offset, event.owner) || !event.owner ||
        !companions::copy_arguments(record, c.r8, read)) {
        if (probe.diagnostic.load()) ++probe.invalid;
        return;
    }
    event.server = vt == probe.server;
    if (adding && event.server && probe.diagnostic.load()) record.return_rva = site(c);
    event.thread = GetCurrentThreadId();
    event.mode = adding ? 0 : static_cast<uint8_t>(c.r9);
    if (!TryAcquireSRWLockExclusive(&probe.lock)) {
        if (probe.diagnostic.load()) ++probe.skipped;
        return;
    }
    if (generation == probe.generation.load()) {
        probe.capture.observe(record);
        if (probe.capture.size) probe.pending.store(true);
    } else if (probe.diagnostic.load()) ++probe.skipped;
    ReleaseSRWLockExclusive(&probe.lock);
}

void boundary(void*, companions::CaptureKind kind) noexcept {
    SrwExclusiveGuard guard(probe.lock);
    ++probe.generation;
    probe.capture.boundary(kind, GetTickCount64());
#ifdef BSX_COMPANION_WALK_TRIAL
    ++probe.walk_serial;
    probe.walk_signal = {};
    probe.walk_start = {};
    probe.walk_pace = {};
    probe.manual = {};
    probe.deadline = {};
    probe.wheel = {};
    probe.camp = {};
    probe.camp_actor.store(0);
    probe.camp_ticket.store(0);
    ++probe.camp_serial;
    probe.camp_ended.store(0);
    probe.observed_event.store(0);
    probe.leaving = 0;
    probe.wheel_feedback.store(nullptr);
    probe.wait_report.store(false);
    probe.walk_ended.store(0);
    probe.walk_hire.store(0);
    probe.walk_pilot = false;
#endif
#ifdef BSX_COMPANION_DISTANCE_TRIAL
    probe.distance_candidate.store(false);
    probe.distance_actor.store(0);
    probe.distance_owner.store(0);
#endif
    if (kind == companions::CaptureKind::Stop) {
        probe.skipped.store(0);
        probe.invalid.store(0);
    }
    probe.pending.store(probe.capture.size != 0);
    probe.diagnostic.store(probe.capture.log_until != 0);
    probe.until.store(probe.capture.until());
}

bool drain(void*, companions::CaptureBatch& batch) noexcept {
    if (!probe.pending.load() && !probe.invalid.load() && !probe.skipped.load()) return false;
    if (!TryAcquireSRWLockExclusive(&probe.lock)) return false;
    batch.count = 0;
    batch.invalid = probe.invalid.exchange(0);
    batch.skipped = probe.skipped.exchange(0);
    batch.overwritten = probe.capture.overwritten;
    probe.capture.overwritten = 0;
    while (batch.count < std::size(batch.records) && probe.capture.pop(batch.records[batch.count]))
        ++batch.count;
    probe.pending.store(probe.capture.size != 0);
    ReleaseSRWLockExclusive(&probe.lock);
    return true;
}

#ifdef BSX_COMPANION_DISTANCE_TRIAL
// A private, opt-in trial. All the inspector probes above stay observational.
void support_distance(cdal_context& c) noexcept {
    const auto generation = probe.generation.load();
    if (!probe.distance_candidate.load() || !probe.distance_ready.load() ||
        !probe.diagnostic.load() || !probe.watching_support.load()) return;
    const auto now = GetTickCount64();
    if (now >= probe.until.load()) return;
    // Prefilter only. Recheck the actor and all proof under the lock.
    using D = companions::DistanceTables;
    const auto read = [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    };
    const auto target = probe.distance_actor.load();
    uintptr_t actor = 0;
    uint32_t key = 0;
    if (!target || !c.rdi || c.rdi > UINTPTR_MAX - D::entry_actor ||
        !read(c.rdi + D::entry_actor, actor) || !actor || actor > UINTPTR_MAX - D::key ||
        !read(actor + D::key, key) || key != target) return;
    const auto game_ms = distance_stamp();
    if (!TryAcquireSRWLockExclusive(&probe.lock)) { ++probe.skipped; return; }
    if (generation == probe.generation.load()) {
        if (companions::check_distance(probe.capture, probe.distance_tables, c.rdi, now, game_ms,
                                       GetCurrentThreadId(), c.rax, read)) probe.pending.store(true);
        const auto& w = probe.capture.trial.window;
        if (!w.applied || w.closed) probe.distance_candidate.store(false);
    }
    ReleaseSRWLockExclusive(&probe.lock);
}

void observe_formation(cdal_context& c) noexcept {
    const auto after = probe.formation_after.load();
    if (!after || !probe.diagnostic.load() || !probe.distance_candidate.load()) return;
    const auto generation = probe.generation.load();
    const auto key = probe.distance_actor.load();
    const auto read = [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    };
    using D = companions::DistanceTables;
    uintptr_t actor = 0;
    uint32_t live = 0;
    if (!key || !c.r14 || c.r14 > UINTPTR_MAX - D::back || !read(c.r14 + D::back, actor) ||
        !actor || actor > UINTPTR_MAX - D::key || !read(actor + D::key, live) ||
        (live != key && (!probe.follow_ready.load() || live != probe.distance_owner.load()))) return;
    const auto now = GetTickCount64();
    if (now >= probe.until.load() || !TryAcquireSRWLockExclusive(&probe.lock)) return;
    auto& capture = probe.capture;
    auto& t = capture.trial;
    if (live != key) {
        if (generation == probe.generation.load() && t.owner == live && capture.follow_verified(key, now) &&
            (!t.follow.owner_tick || now >= t.follow.owner_tick + 10000)) {
            companions::CaptureRecord owner{};
            if (companions::formation_sample({c.rsp, c.rbp, c.rax, c.r14}, after, probe.distance_tables,
                                             t, owner, read, &probe.follow_sites)) {
                t.follow.owner_sample = true;
                t.follow.owner_tick = now;
                t.follow.owner_party = owner.formation_component;
                t.follow.owner_mask = owner.formation_slots;
                t.follow.owner_target = owner.formation_key;
            }
        }
    } else if (generation == probe.generation.load() && t.actor == key && t.window.paired(now) &&
        (!t.formation_tick || now >= t.formation_tick + 10000) && capture.size < companions::Capture::capacity &&
        capture.record_support(companions::CaptureKind::SupportFormation, key, GetCurrentThreadId(), 0, now,
            [&](companions::CaptureRecord& record) noexcept {
                return companions::formation_sample({c.rsp, c.rbp, c.rax, c.r14}, after,
                                                     probe.distance_tables, t, record, read);
            })) {
        t.formation_tick = now;
        probe.pending.store(true);
    }
    ReleaseSRWLockExclusive(&probe.lock);
}

// Count only verified calls for the live hire. The callbacks never change an
// argument or a condition result. Snapshot the tallies on existing log events.
template<companions::FollowCheck K>
void observe_follow(cdal_context& c) noexcept {
    using F = companions::FollowCheck;
    if (!probe.follow_ready.load() || !probe.diagnostic.load() || !probe.distance_candidate.load()) return;
    const auto generation = probe.generation.load();
    const auto target = probe.distance_actor.load();
    if (!target || !c.r13) return;
    const auto read = [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    };
    // These condition evaluators leave the dispatcher's R13 untouched. Its
    // context stores the handle at +68, unlike the +70 action context.
    const auto slot = server_ai_slot.load();
    const auto side = companions::follow_subject(c.r13, target, probe.follow_sites, slot, read);
    if (side == companions::FollowSide::Unknown) return;
    const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
    const auto bottom = reinterpret_cast<uintptr_t>(tib->StackLimit);
    const auto top = reinterpret_cast<uintptr_t>(tib->StackBase);
    companions::FollowPath path{};
    const bool dispatched = companions::follow_path(probe.follow_sites, c.rsp, bottom, top, K, path, read);
    uint32_t receiver = 0;
    bool user = false;
    uint8_t result = 0;
    if constexpr (K == F::Resolved || K == F::Leader) {
        constexpr uintptr_t scoped_actor = 0x50;
        uintptr_t held = 0;
        if (dispatched && (top - c.rsp < scoped_actor + sizeof held || !read(c.rsp + scoped_actor, held) ||
            !companions::follow_receiver(c.rbx, held, probe.follow_sites, receiver, user, read,
                                         K == F::Resolved, side))) return;
        if constexpr (K == F::Leader) result = static_cast<uint8_t>(c.rax);
    } else if constexpr (K == F::Accompany) {
        result = static_cast<uint8_t>(c.rax) ^ 1; // sample before the game's XOR
    } else if constexpr (K == F::Formation) {
        result = static_cast<uint8_t>(c.rdi);
    } else {
        result = static_cast<uint8_t>(c.rbx);
    }
    const auto now = GetTickCount64();
    if (now >= probe.until.load() || companions::follow_subject(c.r13, target, probe.follow_sites, slot, read) != side ||
        !TryAcquireSRWLockExclusive(&probe.lock)) return;
    if (generation == probe.generation.load() && probe.capture.follow_verified(target, now)) {
        auto& t = probe.capture.trial;
        auto& counts = side == companions::FollowSide::Client ? t.follow.client :
                       static_cast<companions::FollowCounts&>(t.follow);
        if (!dispatched) {
            if (counts.unmatched_dispatch < UINT16_MAX) ++counts.unmatched_dispatch;
        } else if constexpr (K == F::Resolved) counts.resolved(receiver, t.owner, user, c.rbx != 0);
        else if constexpr (K == F::Leader) counts.receiver(receiver, t.owner, user, result);
        else counts.note(K, path, result);
    }
    ReleaseSRWLockExclusive(&probe.lock);
}

bool install_follow_trace() {
    using namespace cdal::ids;
    namespace W = cdal::packs::traveling_party::Watch;
    using F = companions::FollowCheck;
    constexpr auto feature = "CompanionFollowTrace";
    companion_trial::Feature gate{"BSX.Lua.Companions", feature};
    const std::initializer_list<uint32_t> ids{Actor::Key, Actor::Components, ActorComponents::Ai,
        ActorComponents::MercenaryClan, ServerAiActorComponent::Slot66, ServerActor::Slot49,
        pa::ClientAiActorComponent::vftable, pa::ClientUserActor::vftable, ClientAiActorComponent::EnqueueEvent,
        pa::ServerUserActor::vftable, pa::ServerMercenaryClanActorComponent::vftable,
        pa::ServerNormalInGameActor::vftable, pa::ServerChildOnlyInGameActor::vftable};
    const auto count = static_cast<uint32_t>(ids.size());
    const auto fail = [&](const std::string& reason) {
        gate.off(reason);
        report_cdal_feature_ids("BSX.Lua", feature, false, reason.c_str(), ids.begin(), count);
        return false;
    };
    std::string err;
    if (!gate.require(ids, &err)) return fail("missing on " + companion_trial::build() + ": " + err);
    if (!probe.formation_after.load() || !cdal_build_matched()) return fail("needs verified actor scope");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("trace needs stored IDs");
    uint64_t clan = 0, ai = 0;
    if (cdal_value(ActorComponents::MercenaryClan, &clan) != CDAL_OK || clan != 0x110 ||
        cdal_value(ActorComponents::Ai, &ai) != CDAL_OK || ai != 0x58 ||
        !server_ai_slot.load() || server_ai_slot.load() != cdal_address(ServerAiActorComponent::Slot66))
        return fail("unexpected AI or owner component layout");
    companion_trial::Pack pack;
    if (!pack.open()) return fail(cdal_last_error());
    const std::initializer_list<uint32_t> sites{W::ConditionReturn, W::AndReturn, W::OrReturn, W::NotReturn,
        W::PartyRoleResult, W::FormationResult, W::ResolvedLeader, W::LeaderPredicate,
        W::AccompanyResult, W::OrderResult};
    if (!pack.matches() || !pack.require(sites, &err))
        return fail("needs exact follow trace pack " + err);
    for (auto id : sites)
        if (!pack.address(id) || !pack.verified(id))
            return fail("needs verified predicate sites");
    const auto user = cdal_address(pa::ServerUserActor::vftable);
    const auto client_ai = cdal_address(pa::ClientAiActorComponent::vftable);
    const auto client_user = cdal_address(pa::ClientUserActor::vftable);
    const auto enqueue = cdal_address(ClientAiActorComponent::EnqueueEvent);
    constexpr uintptr_t enqueue_offset = 51 * sizeof(uintptr_t);
    uintptr_t entry = 0;
    if (!client_ai || !enqueue || client_ai > UINTPTR_MAX - enqueue_offset ||
        !seh_copy(&entry, reinterpret_cast<const void*>(client_ai + enqueue_offset), sizeof entry) ||
        entry != enqueue) return fail("client AI table mismatch");
    const auto& d = probe.distance_tables;
    const auto slot = [](uintptr_t vt) {
        constexpr uintptr_t offset = 49 * sizeof(uintptr_t);
        uintptr_t result = 0;
        if (vt && vt <= UINTPTR_MAX - offset)
            seh_copy(&result, reinterpret_cast<const void*>(vt + offset), sizeof result);
        return result;
    };
    const auto predicate = cdal_address(ServerActor::Slot49);
    if (!predicate || slot(d.normal) != predicate || slot(d.child) != predicate ||
        !slot(user) || slot(user) == predicate || !client_user || user == client_user ||
        slot(client_user) != slot(user)) return fail("leader table mismatch");
    const auto dispatch = pack.address(W::ConditionReturn);
    for (auto id : {W::AndReturn, W::OrReturn, W::NotReturn}) {
        const auto call = pack.address(id);
        const auto code = cdal::hooks::read_original(call - 5, 5);
        if (code.size() != 5 || code[0] != 0xe8) return fail("condition call unavailable");
        int32_t delta = 0;
        std::memcpy(&delta, code.data()+1, sizeof delta);
        constexpr uintptr_t dispatch_return = 0x12d;
        if (call + delta + dispatch_return != dispatch) return fail("condition caller mismatch");
    }
    const auto target = cdal_address(pa::ServerMercenaryClanActorComponent::vftable);
    if (!target) return fail("owner table unavailable");
    probe.follow_sites = {dispatch, pack.address(W::AndReturn), pack.address(W::OrReturn),
                          pack.address(W::NotReturn), user, target, client_ai, client_user};
    using Hook = cdal::hooks::MidHook;
    struct WatchSite { uint32_t id; void (*callback)(cdal_context&) noexcept; };
    const WatchSite checks[]{{W::PartyRoleResult, observe_follow<F::Role>},
                             {W::FormationResult, observe_follow<F::Formation>},
                             {W::ResolvedLeader, observe_follow<F::Resolved>},
                             {W::LeaderPredicate, observe_follow<F::Leader>},
                             {W::AccompanyResult, observe_follow<F::Accompany>},
                             {W::OrderResult, observe_follow<F::Order>}};
    auto hooks = std::make_unique<Hook[]>(std::size(checks));
    for (size_t i = 0; i < std::size(checks); ++i) {
        hooks[i] = Hook::create_at(pack.address(checks[i].id), checks[i].callback, {"BSX.Lua.Companions", 0}, &err);
        if (!hooks[i]) return fail(err);
    }
    // Same process lifetime as the inspector. Publish only after every hook installs.
    (void)hooks.release();
    probe.follow_ready.store(true);
    report_cdal_feature_ids("BSX.Lua", feature, true, "", ids.begin(), count);
    return true;
}

// Optional observer. A missing scope does not disable the distance trial.
bool install_formation() {
    using namespace cdal::ids;
    using cdal::packs::traveling_party::Rehearsal::ScopedStatus;
    constexpr auto feature = "CompanionFormationTrace";
    companion_trial::Feature gate{"BSX.Lua.Companions", feature};
    constexpr auto timer = TrocTrUpdateRegenerateServerStatRepeatTimer::UpdateActors_ApplyByKeyCall;
    const std::initializer_list<uint32_t> ids{timer, StatChange::ApplyByKey, ReferencedLockScope::AcquireMode0,
        Actor::AcquirePartyScope, Actor::Key, Actor::Components, ActorComponents::Status,
        CommonStatusActorComponent::CharacterInfoRow, CommonStatusActorComponent::DeadFlag,
        pa::ServerNormalInGameActor::vftable, pa::ServerChildOnlyInGameActor::vftable,
        pa::ServerStatusActorComponent::vftable, ServerActor::DoLogout};
    const auto count = static_cast<uint32_t>(ids.size());
    const auto fail = [&](const std::string& reason) {
        gate.off(reason);
        report_cdal_feature_ids("BSX.Lua", feature, false, reason.c_str(), ids.begin(), count);
        return false;
    };
    std::string err;
    if (!gate.require(ids, &err)) return fail("missing on " + companion_trial::build() + ": " + err);
    if (!probe.distance_ready.load() || !cdal_build_matched()) return fail("needs checked actor layout");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("trace needs stored IDs");
    companion_trial::Pack pack;
    if (!pack.open()) return fail(cdal_last_error());
    if (!pack.matches() ||
        !pack.require({ScopedStatus}, &err) || !pack.verified(ScopedStatus))
        return fail("needs verified actor scope " + err);
    const auto calls = [](uintptr_t pc, uintptr_t target) {
        if (!pc || !target) return false;
        const auto call = cdal::hooks::read_original(pc, 5);
        if (call.size() != 5 || call[0] != 0xe8) return false;
        int32_t delta = 0;
        std::memcpy(&delta, call.data() + 1, sizeof delta);
        return pc + 5 + delta == target;
    };
    const auto pc = pack.address(ScopedStatus), apply = cdal_address(StatChange::ApplyByKey);
    const auto pass = cdal_address(timer);
    constexpr uintptr_t lock_call = 0x12e;
    if (!pc || pc != apply + lock_call + 6 || !calls(pass, apply) ||
        !calls(apply + lock_call, cdal_address(ReferencedLockScope::AcquireMode0)))
        return fail("unexpected scoped status caller or lock");
    auto hook = cdal::hooks::MidHook::create_at(pc, observe_formation, {"BSX.Lua.Companions", 0}, &err);
    if (!hook) return fail(err);
    static const auto* installed = new cdal::hooks::MidHook(std::move(hook));
    (void)installed;
    probe.formation_after.store(pass + 5);
    report_cdal_feature_ids("BSX.Lua", feature, true, "", ids.begin(), count);
    return true;
}

bool install_support_distance(bool probes_ready) {
    using namespace cdal::ids;
    using cdal::packs::traveling_party::Trial::SupportDistanceResult;
    using D = companions::DistanceTables;
    constexpr auto feature = "CompanionDistanceTrial";
    companion_trial::Feature gate{"BSX.Lua.Companions", feature};
    const std::initializer_list<uint32_t> ids{ActorGarbageCollection::Run, Unclassified::CompanionFollowSiteA,
        ServerMercenaryClan::Unsummon, Actor::Key, Actor::Components, ActorComponents::Status,
        CommonStatusActorComponent::CharacterInfoRow, CommonStatusActorComponent::DeadFlag,
        pa::ServerNormalInGameActor::vftable, pa::ServerChildOnlyInGameActor::vftable,
        pa::ServerStatusActorComponent::vftable, ServerActor::DoLogout, GameClock::GetMilliseconds};
    const auto count = static_cast<uint32_t>(ids.size());
    const auto fail = [&](const std::string& reason) {
        gate.off(reason);
        report_cdal_feature_ids("BSX.Lua", feature, false, reason.c_str(), ids.begin(), count);
        return false;
    };
    std::string err;
    if (!gate.require(ids, &err)) return fail("missing on " + companion_trial::build() + ": " + err);
    if (!probes_ready || !cdal_build_matched()) return fail("needs exact build and support probes");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("trial needs stored IDs");
    const auto offset = [](uint32_t id, uintptr_t expected) {
        uint64_t value = 0;
        return cdal_value(id, &value) == CDAL_OK && value == expected;
    };
    if (!offset(Actor::Key, D::key) || !offset(Actor::Components, D::parts) ||
        !offset(ActorComponents::Status, D::status_slot) ||
        !offset(CommonStatusActorComponent::CharacterInfoRow, D::row) ||
        !offset(CommonStatusActorComponent::DeadFlag, D::dead)) return fail("unexpected collector layout");
    companion_trial::Pack pack;
    if (!pack.open()) return fail(cdal_last_error());
    if (!pack.matches() ||
        !pack.require({SupportDistanceResult}, &err) || !pack.verified(SupportDistanceResult))
        return fail("needs verified support distance site " + err);
    const auto pc = pack.address(SupportDistanceResult);
    const auto pass = cdal_address(ActorGarbageCollection::Run);
    const auto predicate = cdal_address(Unclassified::CompanionFollowSiteA);
    constexpr uintptr_t result_offset = 0x1a61, release_offset = 0x1b42;
    if (!pc || !pass || !predicate || pc != pass + result_offset) return fail("collector site mismatch");
    const auto code = cdal::hooks::read_original(pc - 5, 13);
    if (code.size() != 13 || code[0] != 0xe8 || code[5] != 0x84 || code[6] != 0xc0 ||
        code[7] != 0x0f || code[8] != 0x84) return fail("unexpected distance branch");
    int32_t call = 0, release = 0;
    std::memcpy(&call, code.data() + 1, sizeof call);
    std::memcpy(&release, code.data() + 9, sizeof release);
    if (pc + call != predicate || pc + 8 + release != pass + release_offset)
        return fail("unexpected distance targets");
    probe.distance_clock = cdal_address(GameClock::GetMilliseconds);
    if (!probe.distance_clock) return fail("missing support timer clock");
    probe.distance_tables = {cdal_address(pa::ServerNormalInGameActor::vftable),
                             cdal_address(pa::ServerChildOnlyInGameActor::vftable),
                             cdal_address(pa::ServerStatusActorComponent::vftable),
                             cdal_address(ServerActor::DoLogout)};
    if (!probe.distance_tables.valid([](uintptr_t p, uintptr_t& v) noexcept {
            return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
        })) return fail("unexpected server actor tables or logout slots");
    auto hook = cdal::hooks::MidHook::create_at(pc, support_distance, {"BSX.Lua.Companions", 0}, &err);
    if (!hook) return fail(err);
    probe.distance = new cdal::hooks::MidHook(std::move(hook));
    probe.distance_ready.store(true);
    report_cdal_feature_ids("BSX.Lua", feature, true, "", ids.begin(), count);
    return true;
}
#endif

bool poll(void*, bool diagnostics, companions::Trace& out, std::string& error) {
    if (!state.initialized || !cdal_build_matched()) { error = "exact snapshot build required"; return false; }
    using namespace cdal::ids;
    constexpr uint32_t ids[]{
        Unclassified::WhiteCrowCompanionFunctionP, pa::ServerMercenaryClanActorComponent::Slot44_Callee,
        pa::ClientMercenaryClanActorComponent::vftable, pa::ServerMercenaryClanActorComponent::vftable, Actor::Key
    };
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    if (!probe.add) {
        const auto fail = [&](std::string reason) {
            error = std::move(reason);
            report_cdal_feature_ids("BSX.Lua", "CompanionTrace", false, error.c_str(), ids, count);
            return false;
        };
        char missing[512]{};
        const auto* build = cdal_build_name();
        if (!build || (std::strcmp(build, "1.0.0.4014") && std::strcmp(build, "1.0.0.3999")))
            return fail("companion trace has no checked layout");
        if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
            return fail(std::string(build) + ": " + (missing[0] ? missing : cdal_last_error()));
        for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("companion trace ID unavailable");
        probe.client = cdal_address(pa::ClientMercenaryClanActorComponent::vftable);
        probe.server = cdal_address(pa::ServerMercenaryClanActorComponent::vftable);
        probe.key_offset = state.off_actor_key;
        if (!probe.client || !probe.server || !probe.key_offset) return fail("missing clan vtable or key");
        MODULEINFO game{};
        if (K32GetModuleInformation(GetCurrentProcess(), GetModuleHandleW(nullptr), &game, sizeof game)) {
            probe.image = reinterpret_cast<uintptr_t>(game.lpBaseOfDll);
            probe.image_size = game.SizeOfImage;
        }
        auto a = cdal::hooks::MidHook::create(ids[0], [](cdal_context& c) { observe(c, true); },
                                              {"BSX.Lua.Companions", 0}, &error);
        if (!a) return fail(error);
        auto b = cdal::hooks::MidHook::create(ids[1], [](cdal_context& c) { observe(c, false); },
                                              {"BSX.Lua.Companions", 0}, &error);
        if (!b) return fail(error);
        // Same process lifetime as the snapshot hooks. Capture expires without polling.
        auto add = std::make_unique<cdal::hooks::MidHook>(std::move(a));
        probe.remove = new cdal::hooks::MidHook(std::move(b));
        probe.add = add.release();
        report_cdal_feature_ids("BSX.Lua", "CompanionTrace", true, "", ids, count);
    }
    if (diagnostics) {
        static const bool installed = install_conditions();
        (void)installed; // Independent optional feature. Preserve add/remove tracing on failure.
        static const bool slots = install_slots();
        static const bool input = slots && install_input();
        (void)input;
        static const bool logout = install_logout();
        static const bool caller = logout && install_logout_caller();
        (void)caller;
        static const bool cost = logout && install_unspawn<false>();
        static const bool sender = logout && install_unspawn<true>();
        static const bool ai = logout && install_ai<false>();
        static const bool decision = ai && install_ai<true>();
        static const bool timer = logout && install_timer<companions::CaptureKind::TimerRequest>();
        static const bool receipt = logout && install_timer<companions::CaptureKind::TimerApply>();
        static const bool expiry = logout && install_timer<companions::CaptureKind::TimerRemove>();
#ifdef BSX_COMPANION_DISTANCE_TRIAL
        static const bool distance = install_support_distance(
            slots && input && logout && caller && cost && sender && ai && timer && receipt && expiry);
        static const bool formation = distance && install_formation();
#ifdef BSX_COMPANION_WALK_TRIAL
        probe.walk_ready.store(distance && decision);
#endif
        static const bool follow_trace = formation && install_follow_trace();
        (void)follow_trace;
#endif
        (void)decision;
        (void)timer;
        (void)receipt;
        (void)expiry;
        (void)cost;
        (void)sender;
    }
    SrwExclusiveGuard guard(probe.lock);
    const auto now = GetTickCount64();
    if (probe.capture.loading) { error = "companion trace suspended during load"; return false; }
    if (now >= probe.until.load()) ++probe.generation;
    probe.capture.poll(now, diagnostics, out);
    probe.diagnostic.store(now < probe.capture.log_until);
    probe.until.store(probe.capture.until());
    return true;
}
} // namespace companion_trace
