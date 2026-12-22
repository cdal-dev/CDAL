// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Private wheel pilot. Included inside companion_trace. The confirm path
// receives the control directly from the UI. No queued call holds a pointer.
namespace wheel {
namespace w = companions::walk;
// This only tracks calls through the existing queued event detour. The
// support handler can also run outside it. A zero ticket means unknown.
inline thread_local uint64_t active_ticket = 0;
struct QueueScope {
    uint64_t prior = active_ticket;
    uint64_t ticket = probe.selection_ready.load(std::memory_order_relaxed)
        ? probe.queue_enter.fetch_add(1,std::memory_order_relaxed)+1 : 0;
    QueueScope() noexcept { active_ticket = ticket; }
    ~QueueScope() {
        active_ticket = prior;
        if (!ticket) return;
        if (probe.observed_event.load() == ticket) probe.returned_event.store(ticket);
        probe.queue_return.fetch_add(1,std::memory_order_relaxed);
    }
};
using SubmitFn = void (*)(uintptr_t);
auto& submit_hook() {
    // Match the process lifetime of the slot observers, without DLL detach work.
    static auto* instance = new cdal::hooks::FunctionHook<SubmitFn>();
    return *instance;
}

void request(uintptr_t control, bool confirm) noexcept {
    const auto original = submit_hook().original();
    if (!original) return;
    if (!probe.wheel_ready.load()) {
        if (!confirm) original(control);
        return;
    }
    const auto world = probe.generation.load();
    companions::QuickSlot slot{};
    if (!companions::copy_quick_slot(control,slot_table.load(),slot,[](uintptr_t p,auto& out) {
            return seh_copy(&out,reinterpret_cast<const void*>(p),sizeof out);
        },companions::CaptureKind::SlotAction) || !w::dedicated(slot)) {
        if (!confirm) original(control);
        return;
    }
    if (!TryAcquireSRWLockExclusive(&probe.lock)) {
        probe.wheel_feedback.store("Support busy. Try again.");
        return;
    }
    const auto now = GetTickCount64();
    auto& t = probe.capture.trial;
    const auto result = probe.wheel.begin(slot,probe.capture,probe.walk_pilot && probe.controls.load() &&
        probe.walk_ready.load() && world == probe.generation.load(),confirm,world,now,
        GetCurrentThreadId(),probe.leaving ? probe.leaving : probe.walk_ended.load());
    // A scheduled resident has no support timer or wheel identity. Never pass
    // this selection to the summoner, including a failed verification. begin()
    // already consumes the paired close after a Space press.
    if (probe.camp_ticket.load()) {
        if (result != w::Submit::Close)
            probe.wheel_feedback.store("Camp follow already requested. Ctrl+Shift+F8 cancels.");
        ReleaseSRWLockExclusive(&probe.lock);
        return;
    }
    if (result == w::Submit::Unavailable && probe.camp.resident_slot) {
        const bool armed = probe.controls.load() && probe.walk_ready.load() && !probe.leaving &&
            world == probe.generation.load() && probe.camp.arm(probe.capture,slot,world,now);
        if (!armed) probe.wheel_feedback.store("Camp Luke cannot be verified. No summon sent.");
        ReleaseSRWLockExclusive(&probe.lock);
        return;
    }
    if (result == w::Submit::Send) {
        probe.observed_event.store(0);
        auto& path = probe.wheel.path;
        path.entered = probe.queue_enter.load();
        path.completed = probe.queue_return.load();
        path.missed = probe.selection_missed.load();
        t.tick = now;
        probe.manual = {world,t.hire,t.tick,t.owner};
        probe.manual.timing = probe.preferences;
    }
    ReleaseSRWLockExclusive(&probe.lock);
    // The verified support helper reads the position and applies the game's
    // normal checks. It takes its own locks, so call only after releasing ours.
    switch (result) {
    case w::Submit::Send:
        if (world == probe.generation.load()) original(control);
        return;
    case w::Submit::Close: return;
    case w::Submit::Busy: probe.wheel_feedback.store("A support request is already in progress."); return;
    case w::Submit::Leaving: probe.wheel_feedback.store("Luke is still leaving. Wait for the slot to clear."); return;
    case w::Submit::Present: if (confirm) probe.wheel_feedback.store("Luke is already here."); return;
    case w::Submit::Unavailable:
        if (confirm) probe.wheel_feedback.store("Solo Luke support unavailable. Gather skipped.");
        else if (!slot.skip_action && world == probe.generation.load()) original(control);
        return;
    }
}
void close(uintptr_t control) noexcept { request(control,false); }

enum class Site { Client, Dispatch, Server, Count, Result, Notice,
                  OwnerLock, Limit, Record, ActorLock, ActorHeld, ActorUnlock,
                  ActorFree, OwnerUnlock, Returned, Sent };
void sample(cdal_context& c, Site site) noexcept {
    if (!probe.wheel_ready.load()) return;
    if (!TryAcquireSRWLockExclusive(&probe.lock)) {
        probe.selection_missed.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    const auto now = GetTickCount64();
    const auto tid = GetCurrentThreadId();
    auto& r = probe.wheel;
    const auto& t = probe.capture.trial;
    const auto field = [](uintptr_t p,uintptr_t off,auto& out) {
        return p && p <= UINTPTR_MAX-off-sizeof out &&
            seh_copy(&out,reinterpret_cast<const void*>(p+off),sizeof out);
    };
    // These sites already hold the owner's native lock. Verify the back link,
    // support registration and owner again before reading a deadline.
    const auto deadline = [&](uintptr_t clan,uintptr_t table,uint64_t& end) {
        uintptr_t vt=0,actor=0,parts=0,back=0;
        uint32_t key=0;
        companions::Span support{};
        uint64_t hire=0;
        return field(clan,0,vt) && vt == table && field(clan,8,actor) && field(actor,0x60,key) &&
            key == r.owner && field(actor,0x68,parts) && field(parts,0x110,back) && back == clan &&
            field(clan,companions::layout::support,support) && support.valid(1,sizeof hire) && support.count == 1 &&
            field(support.base,0,hire) && hire == r.hire && field(clan,0xd8,end);
    };
    uint64_t end=0;
    // Trace independently of roster refresh. After the initial five seconds
    // only follow the same in-flight call, even if the hire has disappeared.
    // A missed probe or failed identity check must remain visible as such.
    auto& p = r.path;
    using S = w::Selection;
    const auto world = probe.generation.load();
    if (probe.selection_ready.load() && r.tick && r.world == world && !probe.capture.loading &&
        r.dispatch && now >= r.tick && now-r.tick <= 90000) {
        const auto mark = [&](S::Stage stage) {
            if (!p.tid && !r.fresh(world,now)) return false;
            if (!p.mark(stage,tid,active_ticket,now)) return false;
            if (active_ticket) probe.observed_event.store(active_ticket);
            return true;
        };
        switch (site) {
        case Site::Sent: if (tid == r.thread && r.fresh(world,now)) p.sent = true; break;
        case Site::OwnerLock: mark(S::OwnerLock); break;
        case Site::Server:
            if (mark(S::OwnerHeld)) p.verified = deadline(c.r15,probe.server,end);
            break;
        case Site::Limit: if (mark(S::Limit)) p.limit = static_cast<uint32_t>(c.rax); break;
        case Site::Record:
            // RBX still contains the full hire number. RCX may point to a
            // fallback record when the map lookup returned null.
            if (mark(S::Record) && p.verified && c.rbx == r.hire && c.rax && c.rcx == c.rax) {
                uint32_t key=0;
                if (field(c.rcx,0x50,key)) { p.found = true; p.actor = key; }
            }
            break;
        case Site::ActorLock:
            if (mark(S::ActorLock) && p.verified && p.found && c.rdx) {
                uintptr_t actor=0,held=0;
                if (field(c.r15,8,actor) && field(actor,8,held) && held) p.same_lock = held == c.rdx;
            }
            break;
        case Site::ActorHeld: mark(S::ActorHeld); break;
        case Site::ActorUnlock: mark(S::ActorUnlock); break;
        case Site::ActorFree: mark(S::ActorFree); break;
        case Site::OwnerUnlock: mark(S::OwnerUnlock); break;
        case Site::Count: mark(S::Count); break;
        case Site::Result: mark(S::Spawn); break;
        case Site::Returned:
            if (mark(S::Returned) && p.verified) {
                const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
                const auto top = reinterpret_cast<uintptr_t>(tib->StackBase);
                uint32_t error=0;
                if (c.rax >= c.rsp && c.rax <= top-sizeof error && field(c.rax,0,error))
                    p.result = error;
            }
            break;
        default: break;
        }
    }
    if (probe.walk_pilot && !probe.capture.loading && r.world == probe.generation.load() &&
        t.hire == r.hire && t.owner == r.owner && r.tick && t.tick == r.tick &&
        now < probe.capture.roster_until && now < probe.capture.log_until) {
        if (site == Site::Notice) {
            auto& report = probe.deadline;
            uint8_t announced=0;
            if (report.wheel == r.tick && deadline(c.rbx,probe.client,end) &&
                report.quiet(now,t.owner,t.hire,end) && field(c.rbx,0x148,announced) && announced == 1) {
                // Both paths release this exact lock. Keep the game's latch
                // and take its normal no-notification epilogue for this call.
                c.rip = probe.notice_return;
                report.silent = true;
            }
        } else if (r.fresh(probe.generation.load(),now)) {
            if (site == Site::Client && tid == r.thread && deadline(c.rbx,probe.client,end)) {
                r.client = true;
                r.client_left = end > c.rax ? end-c.rax : 0;
            } else if (site == Site::Dispatch && tid == r.thread) {
                r.dispatch = true;
            } else if (site == Site::Server && r.dispatch && deadline(c.r15,probe.server,end)) {
                r.server = true;
                r.server_thread = tid;
                r.server_left = end > c.rax ? end-c.rax : 0;
            } else if (site == Site::Count && r.server && tid == r.server_thread) {
                r.counted = true;
                r.candidates = static_cast<uint32_t>(c.r14);
                r.limit = static_cast<uint32_t>(c.r13);
            } else if (site == Site::Result && r.counted && tid == r.server_thread) {
                r.spawned = true;
                r.result = static_cast<uint32_t>(c.rax);
                if (!field(c.rbp,0xa8,r.created)) r.created = UINT32_MAX;
            }
        }
    }
    ReleaseSRWLockExclusive(&probe.lock);
}

bool install_selection(std::string& reason) {
    using namespace cdal::ids;
    namespace s = cdal::packs::traveling_party::Selection;
    constexpr auto feature = "CompanionSelectionTrace";
    companion_trial::Feature gate{"BSX.Lua.Companions",feature};
    const std::initializer_list<uint32_t> ids{ReadLockScope::Acquire,
        OwnedMercenaryMap::FindByMercenaryNo,pa::ServerFrameEventDrop::Slot1_Callee,
        ClientRequest::SendPacket,ServerRequest::ExecuteQueuedEvent,Actor::Key,Actor::Components,
        ActorComponents::MercenaryClan,pa::ServerMercenaryClanActorComponent::vftable};
    const auto finish = [&](bool on) {
        if (!on) gate.off(reason);
        report_cdal_feature_ids("BSX.Lua",feature,on,on ? "" : reason.c_str(),ids.begin(),
                                static_cast<uint32_t>(ids.size()));
        return on;
    };
    if (!gate.require(ids,&reason)) {
        reason = "missing on " + companion_trial::build() + ": " + reason;
        return finish(false);
    }
    companion_trial::Pack pack;
    const std::initializer_list<uint32_t> required{s::OwnerLock,s::Limit,s::Record,s::ActorLock,
        s::ActorHeld,s::ActorUnlock,s::ActorFree,s::OwnerUnlock,s::Returned,s::Sent};
    if (!probe.wheel_ready.load() || !pack.open() ||
        !pack.matches() || !pack.require(required,&reason)) {
        reason = "selection trace needs exact pack and direct support input " + reason;
        return finish(false);
    }
    for (auto id : required) if (!pack.address(id) || !pack.verified(id)) {
        reason = "unverified selection site"; return finish(false);
    }
    using Hook = cdal::hooks::MidHook;
    std::array<Hook,10> hooks;
    size_t i=0;
    for (auto pair : {std::pair{s::OwnerLock,Site::OwnerLock},{s::Limit,Site::Limit},
                      {s::Record,Site::Record},{s::ActorLock,Site::ActorLock},
                      {s::ActorHeld,Site::ActorHeld},{s::ActorUnlock,Site::ActorUnlock},
                      {s::ActorFree,Site::ActorFree},{s::OwnerUnlock,Site::OwnerUnlock},
                      {s::Returned,Site::Returned},{s::Sent,Site::Sent}}) {
        auto hook = Hook::create_at(pack.address(pair.first),[site=pair.second](cdal_context& c) {
            sample(c,site);
        },{"BSX.Lua.Companions",0},&reason);
        if (!hook) return finish(false);
        hooks[i++] = std::move(hook);
    }
    (void)new std::array<Hook,10>(std::move(hooks));
    probe.selection_ready.store(true);
    return finish(true);
}

bool install(std::string& reason) {
    using namespace cdal::ids;
    namespace ui = pa::uiCommonScript::UIGamePlayControlMercenaryQuickSlot;
    namespace sites = cdal::packs::traveling_party::Wheel;
    constexpr auto feature = "CompanionSupportButton";
    companion_trial::Feature gate{"BSX.Lua.Companions",feature};
    const std::initializer_list<uint32_t> ids{ui::vftable,ui::Slot170,ui::Slot184,Actor::Key,Actor::Components,
        ActorComponents::MercenaryClan,pa::ClientMercenaryClanActorComponent::vftable,
        pa::ServerMercenaryClanActorComponent::vftable,ClientRequest::SendPacket,GameClock::GetMilliseconds};
    const auto finish = [&](bool on) {
        if (!on) gate.off(reason);
        report_cdal_feature_ids("BSX.Lua",feature,on,on ? "" : reason.c_str(),ids.begin(),
                                static_cast<uint32_t>(ids.size()));
        return on;
    };
    if (!gate.require(ids,&reason)) {
        reason = "missing on " + companion_trial::build() + ": " + reason;
        return finish(false);
    }
    const auto table = slot_table.load();
    if (!probe.input_ready.load() || !table || table != cdal_address(ui::vftable) ||
        !matches_slot(table,170,ui::Slot170) || !matches_slot(table,184,ui::Slot184) ||
        !probe.client || probe.client != cdal_address(pa::ClientMercenaryClanActorComponent::vftable) ||
        !probe.server || probe.server != cdal_address(pa::ServerMercenaryClanActorComponent::vftable)) {
        reason = "missing wheel input or clan tables"; return finish(false);
    }
    companion_trial::Pack pack;
    const std::initializer_list<uint32_t> required{sites::Submit,sites::ClientCheck,sites::Dispatch,
        sites::ServerCheck,sites::Candidates,sites::SpawnResult,sites::Notice,sites::NoticeReturn};
    if (!pack.open() || !pack.matches() ||
        !pack.require(required,&reason)) {
        reason = "support input needs exact pack " + reason; return finish(false);
    }
    for (auto id : required) if (!pack.address(id) || !pack.verified(id)) {
        reason = "unverified support input site"; return finish(false);
    }
    using Hook = cdal::hooks::MidHook;
    std::array<Hook,6> hooks;
    size_t i=0;
    for (auto pair : {std::pair{sites::ClientCheck,Site::Client}, {sites::Dispatch,Site::Dispatch},
                      {sites::ServerCheck,Site::Server},{sites::Candidates,Site::Count},
                      {sites::SpawnResult,Site::Result},{sites::Notice,Site::Notice}}) {
        auto hook = Hook::create_at(pack.address(pair.first),[site=pair.second](cdal_context& c) {
            sample(c,site);
        },{"BSX.Lua.Companions",0},&reason);
        if (!hook) return finish(false);
        hooks[i++] = std::move(hook);
    }
    if (!submit_hook().install_at(pack.address(sites::Submit),close,{"BSX.Lua.Companions",0},&reason))
        return finish(false);
    probe.notice_return = pack.address(sites::NoticeReturn);
    (void)new std::array<Hook,6>(std::move(hooks));
    probe.wheel_ready.store(true);
    return finish(true);
}

bool report(uint64_t now,std::string& line,const char*& feedback) {
    if (auto* message = probe.wheel_feedback.exchange(nullptr)) {
        feedback = message;
        line = std::string("Companion support input ") + message;
        return true;
    }
    if (!probe.wheel_ready.load() || !TryAcquireSRWLockExclusive(&probe.lock)) return false;
    auto& active = probe.wheel;
    const bool due = active.tick && !active.reported && now >= active.tick && now-active.tick >= 1800;
    const bool trace = probe.selection_ready.load();
    const bool later = trace && active.reported && now>=active.tick &&
        active.path.followup(now-active.tick,active.paired);
    if (due) {
        active.reported = true;
        if (trace && !active.paired) active.path.next = 6000;
    }
    const auto r = active;
    const auto timing = probe.deadline;
    ReleaseSRWLockExclusive(&probe.lock);
    if (!due && !later) return false;
    const auto completed = timing.wheel == r.tick && timing.status && std::string_view(timing.status)=="selected";
    line = std::string(due ? "Companion support request source=" : "Companion support progress source=") +
        (r.from_input ? "confirm" : "release") +
        " wheel_tick=" + std::to_string(r.tick) + " hire=" + std::to_string(r.hire) +
        " client=" + std::to_string(r.client) + " client_left_ms=" + std::to_string(r.client_left) +
        " dispatch=" + std::to_string(r.dispatch) + " server=" + std::to_string(r.server) +
        " server_left_ms=" + std::to_string(r.server_left) + " counted=" + std::to_string(r.counted) +
        " candidates=" + std::to_string(r.candidates) + " limit=" + std::to_string(r.limit) +
        " spawn_call=" + std::to_string(r.spawned) + " error=" + std::to_string(r.result) +
        " created=" + std::to_string(r.created) + " appeared=" + std::to_string(r.paired) +
        " quiet=" + std::to_string(completed && timing.silent);
    if (trace) {
        const auto& p = r.path;
        auto value = [](uint32_t x) { return x==UINT32_MAX ? std::string("unknown") : std::to_string(x); };
        line += std::string(" stage=") + p.label() + " elapsed_ms=" + std::to_string(now-r.tick) +
            " stage_age_ms=" + std::to_string(p.since && now>=p.since ? now-p.since : 0) +
            " seen=" + std::to_string(p.seen) + " thread=" + std::to_string(p.tid) +
            " sent_return=" + std::to_string(p.sent) + " owner_match=" + std::to_string(p.verified) +
            " capacity=" + value(p.limit) + " record_actor=" + value(p.actor) +
            " same_lock=" + std::to_string(p.same_lock) + " server_result=" + value(p.result) +
            " missed=" + std::to_string(probe.selection_missed.load()-p.missed) +
            " unmatched=" + std::to_string(p.rejected) +
            " queue_in=" + std::to_string(probe.queue_enter.load()-p.entered) +
            " queue_out=" + std::to_string(probe.queue_return.load()-p.completed) +
            " event=" + std::to_string(p.event) + " event_return=" +
            (p.event ? (probe.returned_event.load()==p.event ? "yes" : "unseen") : "unknown");
    }
    if (later) return true;
    if (!completed && !r.paired) {
        if (r.client_left || r.server_left) feedback = "Luke is still on cooldown.";
        else if (r.counted && !r.candidates) feedback = "No recruit was available. Wait for Luke to leave.";
        else if (r.spawned && r.result) feedback = "The game rejected Luke's summon. Try open ground.";
        else feedback = "No summon confirmed yet. Check the support slot.";
    }
    return true;
}
} // namespace wheel
void confirm_support(uintptr_t control) noexcept { wheel::request(control,true); }
