// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Included only in the private wheel pilot, inside server_queue. Consume
// one scalar order after the normal server event. No Lua or held probe lock
// during native game calls. No generic teleport, despawn or buff command.
namespace party_walk = snapshot_provider::support_walk;
namespace party_trace = snapshot_provider::companion_trace;

bool party_service_ready() noexcept {
    return state.initialized && state.drain_hook && state.server_teleport_3850_ready &&
        state.addr_char_mgr_instance && state.addr_acquire_ref && state.addr_scope_release;
}

bool authorized_party_order(const companions::walk::Request& r, companions::Capture::WheelTrial& trial) noexcept {
    auto& p = party_trace::probe;
    const auto clock = party_trace::distance_stamp();
    if (!p.controls.load() || !p.walk_ready.load() || p.walk_ended.load() == r.id.actor ||
        !TryAcquireSRWLockShared(&p.lock)) return false;
    const bool valid = p.walk_pilot && r.valid(p.capture,p.generation.load(),GetTickCount64(),p.walk_serial.load()) &&
        p.capture.trial.window.active(GetTickCount64(),clock) &&
        (r.kind == companions::walk::Order::Dismiss ||
         clock-p.capture.trial.window.started_game + companions::walk::Signal::quiet_end <
             companions::SupportWindow::duration(p.capture.trial.window.request));
    if (valid) trial = p.capture.trial;
    ReleaseSRWLockShared(&p.lock);
    return valid && p.walk_ended.load() != r.id.actor && p.generation.load() == r.id.world;
}

const char* apply_party_order(const companions::walk::Request& r, uintptr_t actor,
                             const companions::Capture::WheelTrial& trial) noexcept {
    auto& p = party_trace::probe;
    const auto read = [](uintptr_t a, auto& v) noexcept {
        return seh_copy(&v,reinterpret_cast<const void*>(a),sizeof v);
    };
    float radius = 0;
    companions::DistanceActor type{};
    if (companions::distance_identity(p.distance_tables,actor,trial,type,radius,read) !=
            companions::DistanceDecision::None || type != companions::DistanceActor::ChildOnly) return "identity";
    const auto tables = party_trace::timer_tables;
    constexpr uintptr_t skill_offset = 0xf0;
    uintptr_t parts = 0, skill = 0, remove = 0, back = 0;
    if (!read(actor+state.off_actor_components,parts) || !is_canonical_ptr(parts) ||
        !read(parts+skill_offset,skill) || !is_canonical_ptr(skill) ||
        !read(skill+8,back) || back != actor ||
        companions::skill_actor(skill,tables.server,read) != r.id.actor ||
        !read(tables.server+48*sizeof(uintptr_t),remove) || !remove || remove != p.remove_effect ||
        !companions::walk::same_effect(skill,tables,trial.window.request,read)) return "effect";
    companions::Capture::WheelTrial confirmed{};
    if (!authorized_party_order(r,confirmed) || !(trial.window.request == confirmed.window.request) ||
        companions::distance_identity(p.distance_tables,actor,confirmed,type,radius,read) !=
            companions::DistanceDecision::None ||
        !read(parts+skill_offset,back) || back != skill) return "changed";
    if (r.kind == companions::walk::Order::Dismiss) {
        using Remove = void* (*)(uintptr_t,int32_t*,const uint32_t*,uint8_t);
        int32_t error = -1;
        const auto uid = r.id.uid;
        const auto out = reinterpret_cast<Remove>(remove)(skill,&error,&uid,1);
        return out == &error && !error ? "accepted" : "rejected";
    }
    const auto pos = r.destination;
    return seh_move_server_actor_3850(actor,pos.x,pos.y,pos.z,false,0) ? "accepted" : "rejected";
}

// A resident has no support effect. Its dedicated queue has no operation
// selector and cannot submit either a support dismissal or a summon.
using ResidentTransfer = companions::camp::CatchUp;
bool authorized_resident(const ResidentTransfer& r) noexcept {
    auto& p = party_trace::probe;
    if (!r.live(p,GetTickCount64()) || !TryAcquireSRWLockShared(&p.lock)) return false;
    const auto now = GetTickCount64();
    const bool valid = p.camp.matches(p.capture,r.ticket,p.generation.load(),now);
    ReleaseSRWLockShared(&p.lock);
    return valid && r.live(p,GetTickCount64());
}

const char* transfer_resident(const ResidentTransfer& r, uintptr_t actor) noexcept {
    auto& p = party_trace::probe;
    const auto read = [](uintptr_t a, auto& v) noexcept {
        return seh_copy(&v,reinterpret_cast<const void*>(a),sizeof v);
    };
    return companions::camp::apply_transfer(r,p.distance_tables,actor,read,
        [&]() noexcept { return authorized_resident(r); },
        [&]() noexcept { return r.live(p,GetTickCount64()); },
        [](uintptr_t a, auto pos) noexcept {
            return seh_move_server_actor_3850(a,pos.x,pos.y,pos.z,false,0);
        });
}

// Shared scope mechanics only. Neither queue sees the other's ticket.
template<class Mail, class Apply>
const char* with_party_reference(Mail& mail, uint32_t key, Apply apply) noexcept {
    using Acquire = uintptr_t (*)(uintptr_t,void*,uint32_t);
    using Release = void (*)(void*);
    alignas(8) unsigned char guard[0x20]{};
    const char* result = "reference";
    bool held = false;
    __try {
        uintptr_t wrapper = 0, manager = 0;
        if (!seh_copy(&wrapper,reinterpret_cast<const void*>(state.addr_char_mgr_instance),sizeof wrapper) ||
            !is_canonical_ptr(wrapper) ||
            !seh_copy(&manager,reinterpret_cast<const void*>(wrapper),sizeof manager) ||
            !is_canonical_ptr(manager)) return "manager";
        const auto ret = reinterpret_cast<Acquire>(state.addr_acquire_ref)(manager,guard,key);
        held = guard[0x10] != 0;
        mail.reference_held = held;
        if (held && ret == reinterpret_cast<uintptr_t>(guard)) {
            uintptr_t actor = 0;
            std::memcpy(&actor,guard+8,sizeof actor);
            if (is_canonical_ptr(actor)) result = apply(actor);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { result = "fault"; }
    if (held) {
        __try {
            reinterpret_cast<Release>(state.addr_scope_release)(guard);
            mail.reference_cleared = guard[0x10] == 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { result = "fault"; }
    }
    return result;
}

const char* run_party_order(const companions::walk::Request& r) noexcept {
    auto& mail = party_walk::mailbox;
    mail.worker = GetCurrentThreadId();
    companions::Capture::WheelTrial trial{};
    if (!party_service_ready() || !authorized_party_order(r,trial)) return "expired";
    return with_party_reference(mail,r.id.actor,[&](uintptr_t actor) noexcept {
        return apply_party_order(r,actor,trial);
    });
}

void drain_party_order() noexcept {
    auto& resident = party_walk::resident_mail;
    if (resident.pending() && resident.take()) {
        resident.worker = GetCurrentThreadId();
        const auto& r = resident.order;
        resident.complete(!party_service_ready() || !authorized_resident(r) ? "expired" :
            with_party_reference(resident,r.ticket.id.actor,[&](uintptr_t actor) noexcept {
                return transfer_resident(r,actor);
            }));
        return;
    }
    auto& mail = party_walk::mailbox;
    if (mail.pending() && mail.take()) mail.complete(run_party_order(mail.order));
}
