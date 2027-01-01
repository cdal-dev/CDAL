// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Private opt-in movement proof. Called on a ready BSX FRAME only. The
// observers do not enqueue, and no actor pointer survives a frame.
namespace support_walk {
namespace w = companions::walk;
using companion_trace::probe;
using O = w::Outcome;

struct Native {
    uintptr_t ai_table = 0, ready = 0, battle = 0, tail = 0, construct = 0, enqueue = 0;
    uintptr_t event_manager = 0;
    uintptr_t control = 0, support = 0, contact = 0, present = 0, active = 0, alternate = 0, touching = 0, contact_state = 0;
};
Native native{};
extern std::atomic<bool> pace_installed;
bool install_pace(std::string&);

// Single FRAME producer, server-queue consumer. The result is deliberately
// separate from both publication and seeing the hire at a new position.
template<class Order>
struct OrderMailbox {
    enum Phase { Free, Pending, Running, Done };
    std::atomic<Phase> phase{Free};
    Order order{};
    const char* result = "";
    uint32_t worker = 0;
    bool reference_held = false, reference_cleared = false;
    bool pending() const noexcept { return phase.load() == Pending; }
    bool publish(Order r) noexcept {
        if (phase.load() != Free) return false;
        order = r;
        worker = 0;
        reference_held = reference_cleared = false;
        phase.store(Pending);
        return true;
    }
    bool take() noexcept {
        auto expected = Pending;
        return phase.compare_exchange_strong(expected,Running);
    }
    void complete(const char* status) noexcept {
        result = status;
        phase.store(Done);
    }
};
using Mailbox = OrderMailbox<w::Request>;
Mailbox mailbox;

#ifndef TRAVEL_WALK_FIXTURE
template<class T> bool field(uintptr_t,uintptr_t,T&) noexcept;
bool install_wait(std::string&);
bool install_controls() {
    using namespace cdal::ids;
    companion_trial::Feature gate{"BSX.Lua.Companions", "CompanionPrivateControls"};
    const std::initializer_list<uint32_t> ids{
        ServerRequest::ExecuteQueuedEvent, CharacterManager::sInstance, TransferActorKey::AcquireReference,
        ActorScope::Release, Actor::Key, Actor::Components, ActorComponents::TransformSync,
        ActorComponents::Status, CommonStatusActorComponent::CharacterInfoRow, CommonStatusActorComponent::DeadFlag,
        pa::ServerNormalInGameActor::vftable, pa::ServerChildOnlyInGameActor::vftable,
        pa::ServerStatusActorComponent::vftable, ServerActor::DoLogout, GameClock::GetMilliseconds,
        ServerTransformSyncActorComponent::Teleport, TeleportInfo::DefaultCtor,
        pa::ServerTransformSyncActorComponent::vftable, ServerSkillActorComponent::RemoveBuff,
        pa::ServerSkillActorComponent::vftable, pa::ServerSkillActorComponent::Slot47,
        SkillInfo::sTable, pa::SkillInfoManager::vftable, BuffRecord::Stride};
    std::string reason;
    auto& tables = companion_trace::timer_tables;
    uintptr_t apply = 0, remove = 0;
    if (!gate.require(ids,&reason)) reason = companion_trial::build() + ": " + reason;
    else if (!cdal_build_matched() || !server_queue::party_service_ready() ||
             !companion_trace::timer_ready.load() || !probe.distance_ready.load() ||
             !field(tables.server,47*sizeof(uintptr_t),apply) || !apply ||
             apply != cdal_address(pa::ServerSkillActorComponent::Slot47) ||
             !field(tables.server,48*sizeof(uintptr_t),remove) || !remove ||
             remove != cdal_address(ServerSkillActorComponent::RemoveBuff))
        reason = "unavailable server service or skill slots";
    if (!reason.empty()) gate.off(reason);
    else probe.remove_effect = remove;
    report_cdal_feature_ids("BSX.Lua","CompanionPrivateControls",reason.empty(),reason.c_str(),
                            ids.begin(),static_cast<uint32_t>(ids.size()));
    return reason.empty();
}
#endif

template<class T>
bool field(uintptr_t object, uintptr_t offset, T& out) noexcept {
    return object && object <= UINTPTR_MAX - offset &&
           seh_copy(&out, reinterpret_cast<const void*>(object + offset), sizeof out);
}

#ifndef TRAVEL_WALK_FIXTURE
// Do not make on-foot follow, release or the timer-backed support route
// depend on landing queries. Resolve the optional service independently.
bool resident_surface_ready = false;
companions::camp::GroundLayers resident_layers{};
bool install_resident_surface(std::string& why) {
    using namespace cdal::ids;
    companion_trial::Feature gate{"BSX.Lua.Companions","CompanionResidentLanding"};
    const std::initializer_list<uint32_t> ids{
        WorldSystem::sInstance, PhysicsQuery::CollectHitsByMode, WorldSystem::ActorManager,
        ClientActorManager::FindActorScope, ClientActorScope::Release, Actor::Key,
        pa::ClientNormalInGameActor::vftable, pa::ClientChildOnlyInGameActor::vftable,
        PhysicsLayer::QueryTerrain, PhysicsLayer::QueryTerrainIgnoreSmallObject, PhysicsLayer::QueryLandscapeCategory};
    if (!gate.require(ids,&why)) return false;
    for (const auto id : ids) if (!cdal_build_supports(id,0)) {
        why = "unverified surface IDs on " + companion_trial::build();
        gate.off(why);
        return false;
    }
    using bsx::physics_ray::layer_number;
    resident_layers = {layer_number(PhysicsLayer::QueryTerrain),
        layer_number(PhysicsLayer::QueryTerrainIgnoreSmallObject), layer_number(PhysicsLayer::QueryLandscapeCategory)};
    if (!resident_layers.ready()) {
        why = "unusable physics layer numbers on " + companion_trial::build();
        gate.off(why);
        return false;
    }
    return true;
}

bool resident_ray(w::Point site, uint32_t layer, companions::camp::GroundHit& out) {
    if (!resident_surface_ready) return false;
    RaycastSegmentResult hit{};
    std::string error;
    if (!raycast_3d::query_raycast_segment(nullptr,site.x,site.y+2.25f,site.z,
            site.x,site.y-4.f,site.z,layer,hit,error)) return false;
    out = {hit.hit,hit.actor_key,{hit.x,hit.y,hit.z},hit.ny,hit.fraction};
    return true;
}
#endif

bool install(std::string& line) {
    using namespace cdal::ids;
    constexpr auto feature = "CompanionWalkTrial";
    companion_trial::Feature gate{"BSX.Lua.Companions", feature};
    const std::initializer_list<uint32_t> ids{
        WorldSystem::sInstance, WorldSystem::ActorManager, ClientActorManager::ControlledActor,
        ClientActorManager::FindActorScope, ClientActorScope::Release, ReadLockScope::Acquire,
        Actor::Key, Actor::Components, Actor::IsInBattle, ActorComponents::Ai,
        ActorComponents::Status, CommonStatusActorComponent::CharacterInfoRow,
        CommonStatusActorComponent::DeadFlag, ActorComponents::TransformSync,
        CommonTransformSyncActorComponent::TransformSnapshot, TransformSnapshot::RelativeFrame,
        Actor::CallTransformSyncSlot40, ClientTransformSyncActorComponent::StageRef_Release,
        ClientSequencerStageManager::GetCutsceneHandle,
        pa::ClientNormalInGameActor::vftable, pa::ClientChildOnlyInGameActor::vftable,
        pa::ClientAiActorComponent::vftable, ClientActor::Slot49, AIEventTableInfoManager::sInstance,
        pa::InteractionInfoManager::Slot8_Callee, AiEvent::Construct, ClientAiActorComponent::EnqueueEvent,
        Actor::IsGrounded, ActorComponents::CharacterControl, GroundedPhysics::SupportObject,
        GroundedPhysics::ContactObject, GroundedSupport::SupportPresent, GroundedSupport::ActiveSupportId,
        GroundedSupport::AlternateSupport, GroundedContact::Touching, GroundedContact::State,
        GameClock::GetMilliseconds, ServerAiActorComponent::Slot66, Unclassified::StayInSightFunctionD};
    const auto count = static_cast<uint32_t>(ids.size());
    const auto fail = [&](const std::string& why) {
        gate.off(why);
        report_cdal_feature_ids("BSX.Lua", feature, false, why.c_str(), ids.begin(), count);
        line = "Companion walk disabled: " + why;
        return false;
    };
    std::string why;
    if (!gate.require(ids, &why)) return fail("missing on " + companion_trial::build() + ": " + why);
    if (!cdal_build_matched() || companion_trial::build() != "1.0.0.4014" || !state.initialized ||
        !state.cutscene.ready() || !probe.distance_ready.load()) return fail("needs verified layout and distance trial");
    for (auto id : ids) if (!cdal_build_supports(id, 0)) return fail("needs stored IDs");
    uint64_t ai = 0;
    Native n{cdal_address(pa::ClientAiActorComponent::vftable), cdal_address(ClientActor::Slot49),
             cdal_address(Actor::IsInBattle), cdal_address(pa::InteractionInfoManager::Slot8_Callee),
             cdal_address(AiEvent::Construct), cdal_address(ClientAiActorComponent::EnqueueEvent),
             cdal_address(AIEventTableInfoManager::sInstance)};
    if (!n.ai_table || !n.ready || !n.battle || !n.tail || !n.construct || !n.enqueue || !n.event_manager ||
        cdal_value(ActorComponents::Ai, &ai) != CDAL_OK || ai != 0x58)
        return fail("missing client AI or event function");
    const auto offset = [](uint32_t id, uintptr_t& dest) {
        uint64_t value = 0;
        if (cdal_value(id, &value) != CDAL_OK || !value || value > 0x2000) return false;
        dest = value;
        return true;
    };
    if (!offset(ActorComponents::CharacterControl, n.control) ||
        !offset(GroundedPhysics::SupportObject, n.support) || !offset(GroundedPhysics::ContactObject, n.contact) ||
        !offset(GroundedSupport::SupportPresent, n.present) || !offset(GroundedSupport::ActiveSupportId, n.active) ||
        !offset(GroundedSupport::AlternateSupport, n.alternate) || !offset(GroundedContact::Touching, n.touching) ||
        !offset(GroundedContact::State, n.contact_state)) return fail("missing support or ground layout");
    uintptr_t address = 0;
    if (!field(n.ai_table, 51 * sizeof(uintptr_t), address) || address != n.enqueue ||
        !field(state.vt_client_normal, 49 * sizeof(uintptr_t), address) || address != n.ready ||
        !field(state.vt_client_child, 49 * sizeof(uintptr_t), address) || address != n.ready)
        return fail("client AI or actor slot mismatch");
    native = n;
    report_cdal_feature_ids("BSX.Lua", feature, true, "", ids.begin(), count);
    pace_installed.store(install_pace(why));
    line = "Companion walk enabled for one verified Luke support summon at a time (sprint, recall and manual dismissal)";
    line += pace_installed.load() ? " pace=ready" : " pace=off " + why;
#ifndef TRAVEL_WALK_FIXTURE
    probe.controls.store(install_controls());
    line += probe.controls.load() ? " controls=ready" : " controls=off";
    std::string timing_error;
    probe.wait_ready.store(probe.controls.load() && install_wait(timing_error));
    line += probe.wait_ready.load() ? " cooldown=ready" : " cooldown=off " + timing_error;
    std::string input_error;
    const bool direct = probe.wait_ready.load() && companion_trace::wheel::install(input_error);
    line += direct ? " confirm=ready camp=persistent catchup=resident" : " confirm=off " + input_error;
    if (direct) {
        std::string landing_error;
        resident_surface_ready = install_resident_surface(landing_error);
        line += resident_surface_ready ? " landing=surface static=ready" : " landing=off " + landing_error;
        std::string selection_error;
        line += companion_trace::wheel::install_selection(selection_error) ?
            " selection=ready" : " selection=off " + selection_error;
    }
#endif
    return true;
}

struct Frame {
    uintptr_t manager = 0, owner = 0, actor = 0;
    uint64_t tick = 0;
    uint16_t owner_row = UINT16_MAX;
    w::Point here{}, there{};

    template<class Id>
    bool sample(const Id& id, uint64_t now) noexcept {
        {
            SrwSharedGuard guard(state.lock, true);
            if (!guard.lock) return false;
            const auto& buf = state.latest;
            if (!buf.controlled || buf.controlled_key != id.owner || !buf.tick_ms ||
                now < buf.tick_ms || now - buf.tick_ms > 200 ||
                buf.copied_count > std::size(buf.actors)) return false;
            manager = buf.manager;
            tick = buf.tick_ms;
            for (uint32_t i = 0; i < buf.copied_count; ++i) {
                const auto& a = buf.actors[i];
                if (a.key != id.owner && a.key != id.actor) continue;
                if (!a.address || !a.has_position || !a.has_dead || a.dead) continue;
                w::Point p{float(a.position[0]), float(a.position[1]), float(a.position[2])};
                if (a.key == id.owner) {
                    if (owner || a.address != buf.controlled || !a.controlled || !a.has_char_row ||
                        a.char_row == UINT16_MAX) return false;
                    owner = a.address;
                    owner_row = a.char_row;
                    here = p;
                } else {
                    if (actor || !a.has_char_row || a.char_row != id.row) return false;
                    actor = a.address;
                    there = p;
                }
            }
        }
        return manager && owner && owner != actor && live_manager_matches(manager);
    }
};

// These are the same on-foot fields used by combat_anim_runtime. Missing
// optional ride state is normal. An unread pointer is not a negative result.
bool on_foot(uintptr_t parts) noexcept {
    constexpr uintptr_t ride_component = 0x48, seat = 0x18, vehicle_key = 0x10;
    uintptr_t ride = 0, data = 0;
    uint32_t key = 0;
    return field(parts, ride_component, ride) &&
        (!ride || (field(ride, seat, data) && (!data || (field(data, vehicle_key, key) && !key))));
}

bool same_position(uintptr_t actor, w::Point p) noexcept {
    double pos[3]{};
    if (!try_read_actor_world_pos(actor, pos)) return false;
    const auto x = pos[0] - p.x, y = pos[1] - p.y, z = pos[2] - p.z;
    return x*x + y*y + z*z <= 4.0;
}

bool live(const Frame& f, uint64_t now) noexcept {
    uintptr_t owner = 0;
    return now >= f.tick && now - f.tick <= 250 && live_manager_matches(f.manager) &&
        field(f.manager, state.off_mgr_controlled, owner) && owner == f.owner;
}

bool actor_parts(uintptr_t actor, uint32_t expected, uintptr_t& parts) noexcept {
    uintptr_t table = 0, status = 0, back = 0;
    uint8_t dead = 1;
    uint32_t key = 0;
    return field(actor, 0, table) && (table == state.vt_client_normal || table == state.vt_client_child) &&
        field(actor, state.off_actor_key, key) && key == expected &&
        field(actor, state.off_actor_components, parts) && parts &&
        field(parts, state.off_comp_status, status) && field(status, 8, back) && back == actor &&
        field(status, state.off_status_dead, dead) && !dead;
}

// Only re-read stable component links after releasing the read lock, with
// the reference still held. Inspect the hire and status under the lock.
bool ai_link(uintptr_t actor, uint32_t key, uintptr_t& ai) noexcept {
    uintptr_t parts = 0, back = 0, table = 0, slot = 0;
    uint32_t actual = 0;
    constexpr uintptr_t ai_component = 0x58; // checked against ActorComponents::Ai in install
    return field(actor, 0, table) && (table == state.vt_client_normal || table == state.vt_client_child) &&
        field(actor, state.off_actor_key, actual) && actual == key &&
        field(actor, state.off_actor_components, parts) && field(parts, ai_component, ai) &&
        field(ai, 8, back) && back == actor && field(ai, 0, table) && table == native.ai_table &&
        field(table, 51 * sizeof(uintptr_t), slot) && slot == native.enqueue;
}

template<class Id>
bool same_ai(uintptr_t actor, const Id& id, uintptr_t& ai) noexcept {
    constexpr auto& at = companions::layout;
    uintptr_t parts = 0, status = 0, member = 0, back = 0;
    uint16_t character = UINT16_MAX;
    uint64_t hire = 0;
    uint32_t owner = 0;
    return actor_parts(actor, id.actor, parts) &&
        field(parts, state.off_comp_status, status) && field(status, state.off_status_char_row, character) &&
        character == id.row &&
        field(parts, at.member_component, member) && field(member, 8, back) && back == actor &&
        field(member, at.member_owner, owner) && owner == id.owner &&
        field(member, at.member_number, hire) && hire == id.hire && ai_link(actor, id.actor, ai);
}

// Mirror the checked Actor::IsGrounded leaf with guarded reads only.
// The two links from character control have no independent offset IDs.
O ground(uintptr_t parts) noexcept {
    constexpr uintptr_t motion_link = 0xc8, physics_link = 0x60;
    uintptr_t control = 0, motion = 0, physics = 0, support = 0, contact = 0;
    uint8_t present = 0, alternate = 0, touching = 0, state_byte = 0;
    uint32_t active = 0;
    if (!field(parts, native.control, control) || !field(control, motion_link, motion) ||
        !field(motion, physics_link, physics) || !field(physics, native.support, support) ||
        !field(support, native.present, present)) return O::Busy;
    if (present) {
        if (!field(support, native.active, active)) return O::Busy;
        if (active != UINT32_MAX) return O::Goal;
    }
    if (!field(support, native.alternate, alternate)) return O::Busy;
    if (alternate) return O::Airborne;
    if (!field(physics, native.contact, contact) || !field(contact, native.touching, touching) ||
        !field(contact, native.contact_state, state_byte)) return O::Busy;
    return touching == 1 || !state_byte ? O::Goal : O::Airborne;
}

template<class Id>
O owner_point(Frame& f, const Id& id, bool peaceful = false) noexcept {
    O outcome = O::Busy;
    const auto status = seh_with_actor(f.manager, id.owner, f.owner, [&](uintptr_t a) noexcept {
        uintptr_t parts = 0, info = 0;
        uint16_t row = UINT16_MAX;
        if (!actor_parts(a, id.owner, parts) || !field(parts, state.off_comp_status, info) ||
            !field(info, state.off_status_char_row, row)) return StatErr::ScopeUnavailable;
        if (row != f.owner_row) { outcome = O::ControlChanged; return StatErr::Ok; }
        if (!on_foot(parts)) { outcome = O::Riding; return StatErr::Ok; }
        if (peaceful) {
            using Battle = uint8_t (*)(uintptr_t);
            if (reinterpret_cast<Battle>(native.battle)(a)) { outcome = O::Combat; return StatErr::Ok; }
        }
        outcome = ground(parts);
        if (outcome != O::Goal) return StatErr::Ok;
        // Read the point under this same lock, rather than assigning a
        // new grounded result to a position from an earlier snapshot.
        double pos[3]{};
        if (!try_read_actor_world_pos(a, pos)) return StatErr::ScopeUnavailable;
        f.here = {float(pos[0]), float(pos[1]), float(pos[2])};
        return StatErr::Ok;
    }, true);
    if (status == StatErr::Fault) return O::Fault;
    return status == StatErr::Ok ? outcome : O::Busy;
}

O still_current(const w::Signal& signal) noexcept {
    if (!probe.walk_ready.load() || probe.walk_ended.load() == signal.id.actor) return O::Expired;
    if (!TryAcquireSRWLockShared(&probe.lock)) return O::Busy;
    const bool match = probe.walk_pilot && signal.valid(probe.capture, probe.generation.load(), GetTickCount64(),
                                    probe.walk_serial.load());
    ReleaseSRWLockShared(&probe.lock);
    return match && probe.walk_ended.load() != signal.id.actor && probe.walk_serial.load() == signal.serial
        ? O::Goal : O::Expired;
}

// The native append loads count at +8 of the queue at AI +7A8.
constexpr uintptr_t queue_count = 0x7b0;

// Sample the same client AI cursor the game reads under the actor lock.
// This cannot authorize a request. Keep only scalar keys, never chart
// pointers. The previous pair is history, not evidence of a transition
// caused by this submission.
struct ClientSample : companions::activity::ClientCursor {
    uint32_t move_set = 0;

    std::string describe() const {
        if (!profile) return " client_ai=unknown";
        return " client_ai=" + std::to_string(profile) + "," + std::to_string(package) + "," +
            std::to_string(state_key) + "," + std::to_string(previous_package) + "," +
            std::to_string(previous_state) + "," + std::to_string(state_level) + "," +
            std::to_string(attribute_level) + (fallback ? " client_slot=fallback" : " client_slot=main") +
            " move_set=" + (move_set ? std::to_string(move_set) : "unknown");
    }
};

// Read the scalar used by CheckMoveActionSet while the verified hire is
// locked. A missing, retiring or changing record gives no pace evidence.
// Never publish a pointer, retain the record or dispatch a navigation tag.
uint32_t movement_set(uintptr_t ai) noexcept {
    constexpr uintptr_t controller_field = 0x60, record_field = 0x188;
    constexpr uintptr_t refs_field = 0x10, retiring_field = 0x15, set_field = 0x1c;
    uintptr_t controller = 0, record = 0, check = 0;
    uint32_t refs = 0, key = 0, again = 0;
    uint8_t retiring = 0;
    if (!field(ai, controller_field, controller) || !field(controller, record_field, record) ||
        !field(record, retiring_field, retiring) || retiring ||
        !field(record, refs_field, refs) || !refs || refs == UINT32_MAX ||
        !field(record, set_field, key) || !key || key == UINT32_MAX ||
        !field(record, retiring_field, retiring) || retiring ||
        !field(record, set_field, again) || again != key ||
        !field(controller, record_field, check) || record != check ||
        !field(ai, controller_field, check) || controller != check) return 0;
    return key;
}

ClientSample sample_ai(uintptr_t ai) noexcept {
    static_assert(companions::activity::profile == w::idle.words[0]);
    return companions::activity::read_cursor<ClientSample>(ai, companions::activity::CursorUse::Walk,
        [](uintptr_t p, uintptr_t off, auto& v) { return field(p, off, v); },
        [ai](ClientSample& sample) { sample.move_set = movement_set(ai); });
}

// The unmodified destination action copies a point into the primary or
// fallback slot. Match the first populated slot, just as action 57 does.
// A relative frame, a replaced goal or an unreadable link cannot match.
bool destination_matches(uintptr_t ai, w::Point goal) noexcept {
    constexpr uintptr_t controller_field = 0x60, primary = 0x48, fallback = 0x78;
    struct Position { w::Point p; uint8_t present; uint8_t padding[3]; };
    uintptr_t controller = 0, again = 0;
    if (!field(ai, controller_field, controller)) return false;
    for (auto offset : {primary, fallback}) {
        Position point{};
        uint32_t relative = 0;
        if (!field(controller, offset+0x20, point)) return false;
        if (!point.present) continue;
        return point.present == 1 && field(controller, offset, relative) && !relative &&
            point.p.x == goal.x && point.p.y == goal.y && point.p.z == goal.z &&
            field(ai, controller_field, again) && again == controller;
    }
    return false;
}

// Only the result of the original path key lookup changes, immediately
// before the game resolves a movement set. No writes to paths, actor
// fields or chart data. No game calls, allocation or waiting in the hook.
std::atomic<bool> pace_installed{false};
std::atomic<uint32_t> pending_actor{0};
void select_pace(uint64_t& value, uintptr_t ai, uintptr_t actor, uintptr_t context) noexcept {
    const auto candidate = pending_actor.load();
    if (!candidate || !probe.walk_ready.load()) return;
    const auto ticket = probe.camp_ticket.load();
    if (ticket ? candidate != probe.camp_actor.load() :
        (candidate != probe.distance_actor.load() || probe.walk_ended.load() == candidate)) return;
    uint32_t key = 0;
    uintptr_t same = 0;
    if (!field(actor, state.off_actor_key, key) || key != candidate ||
        !ai_link(actor, key, same) || same != ai || !TryAcquireSRWLockExclusive(&probe.lock)) return;
    const auto now = GetTickCount64();
    struct Ref { uint16_t type, pad; uint32_t index; };
    struct Pair { Ref path, destination; } pair{};
    if (ticket) {
        auto& stride = probe.camp.stride;
        if (stride.issued && stride.ticket.tick == ticket && stride.ticket.id.actor == key &&
            now >= stride.issued && now-stride.issued <= w::Signal::freshness &&
            probe.camp.matches(probe.capture,stride.ticket,probe.generation.load(),now) &&
            !probe.distance_actor.load() && probe.controls.load() && value == w::walk_key &&
            field(context,0x138,pair) && pair.path.type == 23 && pair.path.index == 32 &&
            pair.destination.type == 22 && pair.destination.index == 5 &&
            destination_matches(ai,stride.goal) && stride.serial == probe.camp_serial.load() &&
            key != probe.camp_ended.load() && ticket == probe.camp_ticket.load()) {
            value = w::movement_key(stride.pace);
            probe.camp.pace_applied = static_cast<uint32_t>(stride.pace);
        }
        stride = {};
        pending_actor.store(0);
        ReleaseSRWLockExclusive(&probe.lock);
        return;
    }
    auto& order = probe.walk_pace;
    const auto& timer = probe.capture.trial.window;
    const auto duration = companions::SupportWindow::duration(timer.request);
    if (!order.pending || order.id.actor != key) {
        ReleaseSRWLockExclusive(&probe.lock);
        return;
    }
    // Table 23 row 32 is the ordinary destination path and table 22
    // row 5 is its position resolver. Both must still be selected.
    if (!probe.walk_pilot || now < order.issued || now - order.issued > w::Signal::freshness ||
        order.serial != probe.walk_serial.load() ||
        !(order.id == w::current(probe.capture, probe.generation.load(), now)) ||
        duration <= w::Signal::quiet_end || timer.last_game < timer.started_game ||
        timer.last_game - timer.started_game >= duration - w::Signal::quiet_end)
        order.cancel("expired");
    else if (!field(context, 0x138, pair) || pair.path.type != 23 || pair.path.index != 32 ||
             pair.destination.type != 22 || pair.destination.index != 5)
        order.cancel("route");
    else if (value != w::walk_key) order.cancel("key");
    else if (!destination_matches(ai, order.target)) order.cancel("destination");
    else if (probe.walk_ended.load() == key || order.serial != probe.walk_serial.load() ||
             !probe.walk_ready.load() || order.id.world != probe.generation.load())
        order.cancel("interrupted");
    else {
        value = w::movement_key(order.pace);
        order.cancel("selected");
    }
    pending_actor.store(0);
    ReleaseSRWLockExclusive(&probe.lock);
}

#ifndef TRAVEL_WALK_FIXTURE
bool install_pace(std::string& reason) {
    using namespace cdal::ids;
    using cdal::packs::traveling_party::Trial::DestinationPace;
    companion_trial::Feature gate{"BSX.Lua.Companions", "CompanionPaceTrial"};
    const std::initializer_list<uint32_t> ids{Actor::Key, Actor::Components, ActorComponents::Ai,
        pa::ClientNormalInGameActor::vftable, pa::ClientChildOnlyInGameActor::vftable,
        pa::ClientAiActorComponent::vftable, ClientAiActorComponent::EnqueueEvent};
    const auto finish = [&](bool ok) {
        if (!ok) gate.off(reason);
        report_cdal_feature_ids("BSX.Lua", "CompanionPaceTrial", ok, ok ? "" : reason.c_str(),
                                ids.begin(), static_cast<uint32_t>(ids.size()));
        return ok;
    };
    if (!gate.require(ids, &reason)) {
        reason = "missing on " + companion_trial::build() + ": " + reason;
        return finish(false);
    }
    companion_trial::Pack pack;
    if (!pack.open()) {
        reason = cdal_last_error();
        return finish(false);
    }
    if (!pack.matches() || !pack.require({DestinationPace}, &reason) ||
        !pack.address(DestinationPace) || !pack.verified(DestinationPace)) {
        reason = "needs verified destination pace site " + reason;
        return finish(false);
    }
    using Hook = cdal::hooks::MidHook;
    auto h = Hook::create_at(pack.address(DestinationPace), [](cdal_context& c) noexcept {
        select_pace(c.rax, c.rsi, c.r15, c.r13);
    }, {"BSX.Lua.Companions", 0}, &reason);
    if (!h) return finish(false);
    (void)new Hook(std::move(h)); // Same lifetime as the distance trial.
    return finish(true);
}

void set_wait(const cdal_context& c, bool second) noexcept {
    if (!probe.wait_ready.load() || !probe.controls.load() || !probe.walk_ready.load()) return;
    const auto now = GetTickCount64();
    const auto world = probe.generation.load();
    const auto clock = companion_trace::distance_stamp();
    if (!TryAcquireSRWLockExclusive(&probe.lock)) return;
    auto& arm = probe.manual;
    if (probe.walk_pilot && !arm.spent && arm.timing.override_wait() &&
        arm.wheel_match(probe.capture,world,now) && world == probe.generation.load()) {
        const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
        const w::DeadlineFrame frame{second,reinterpret_cast<uintptr_t>(tib->StackLimit),
            reinterpret_cast<uintptr_t>(tib->StackBase),c.rsp,c.rbp,second ? c.r14 : c.r15,c.rbx};
        const auto read = [](uintptr_t p,auto& out) noexcept {
            return seh_copy(&out,reinterpret_cast<const void*>(p),sizeof out);
        };
        uint64_t original = 0, revised = 0;
        const char* status = frame.check(arm,probe.server,probe.distance_tables.child,probe.wait_user,
                                         clock,original,revised,read);
        if (!status) {
            // The game itself stores and sends this exact local. Never patch
            // the world clock, global setting, persistent clan or UI data.
            arm.spent = true;
            status = seh_copy(reinterpret_cast<void*>(frame.slot()),&revised,sizeof revised) ?
                "selected" : "write-failed";
        }
        probe.deadline = {arm.armed,arm.hire,original,revised,arm.owner,arm.timing.wait,status,second};
        probe.wait_report.store(true);
    }
    ReleaseSRWLockExclusive(&probe.lock);
}

bool install_wait(std::string& reason) {
    using namespace cdal::ids;
    using namespace cdal::packs::traveling_party::Timing;
    constexpr auto feature = "CompanionWheelCooldown";
    companion_trial::Feature gate{"BSX.Lua.Companions",feature};
    const std::initializer_list<uint32_t> ids{Actor::Key,Actor::Components,ActorComponents::MercenaryClan,
        pa::ServerChildOnlyInGameActor::vftable,pa::ServerUserActor::vftable,
        pa::ServerMercenaryClanActorComponent::vftable,
        GameClock::GetMilliseconds,GameTime::Now,ReferencedLockScope::AcquireMode0,
        SkillInfoManager::ValidateRowsAndBuffs};
    const auto finish = [&](bool ok) {
        if (!ok) gate.off(reason);
        report_cdal_feature_ids("BSX.Lua",feature,ok,ok ? "" : reason.c_str(),ids.begin(),
                                static_cast<uint32_t>(ids.size()));
        return ok;
    };
    if (!gate.require(ids,&reason)) {
        reason = "missing on " + companion_trial::build() + ": " + reason;
        return finish(false);
    }
    uint64_t clan = 0;
    probe.wait_user = cdal_address(pa::ServerUserActor::vftable);
    const auto child = cdal_address(pa::ServerChildOnlyInGameActor::vftable);
    if (!child || child != probe.distance_tables.child || !probe.wait_user || child == probe.wait_user ||
        !probe.server || probe.server != cdal_address(pa::ServerMercenaryClanActorComponent::vftable) ||
        probe.distance_clock != cdal_address(GameClock::GetMilliseconds) ||
        cdal_value(ActorComponents::MercenaryClan,&clan) != CDAL_OK || clan != 0x110) {
        reason = "unsupported server clan layout";
        return finish(false);
    }
    companion_trial::Pack pack;
    if (!pack.open() || !pack.matches() ||
        !pack.require({WheelDeadline,SupportDeadline},&reason) ||
        !pack.address(WheelDeadline) || !pack.address(SupportDeadline) ||
        !pack.verified(WheelDeadline) || !pack.verified(SupportDeadline)) {
        reason = "needs both verified deadline sites " + reason;
        return finish(false);
    }
    using Hook = cdal::hooks::MidHook;
    auto wheel = Hook::create_at(pack.address(WheelDeadline),[](cdal_context& c) noexcept {
        set_wait(c,false);
    },{"BSX.Lua.Companions",0},&reason);
    if (!wheel) return finish(false);
    auto support = Hook::create_at(pack.address(SupportDeadline),[](cdal_context& c) noexcept {
        set_wait(c,true);
    },{"BSX.Lua.Companions",0},&reason);
    if (!support) return finish(false);
    (void)new Hook(std::move(wheel));
    (void)new Hook(std::move(support));
    return finish(true);
}
#endif

O read_queue(const Frame& f, const w::Identity& id, uint32_t& count, ClientSample& sample) noexcept {
    if (!live(f, GetTickCount64())) return O::Expired;
    const auto status = seh_with_actor(f.manager, id.actor, f.actor, [&](uintptr_t actor) noexcept {
        uintptr_t ai = 0;
        if (!same_ai(actor, id, ai) || !field(ai, queue_count, count)) return StatErr::ScopeUnavailable;
        sample = sample_ai(ai);
        return StatErr::Ok;
    }, true);
    if (status == StatErr::Fault) return O::Fault;
    return status == StatErr::Ok ? O::Goal : O::Busy;
}

O confirm(const Frame& f, const w::Identity& id, const char*& stage) {
    if (!live(f, GetTickCount64())) return O::Expired;
    // Re-read just before dispatch. This read must never renew the trial.
    stage = "roster";
    companions::Snapshot roster{};
    companions::RosterDetails details{};
    std::string error;
    bool fault = false;
    if (!copy_companions(id.actor, roster, &details, error, false, &fault)) return fault ? O::Fault : O::Busy;
    if (!details.support.known || !details.called.known || details.operations.count != roster.count)
        return O::Busy;
    if (!w::roster(id, roster, details)) return O::Roster;

    stage = "cutscene";
    uint64_t cutscene = 0;
    if (!seh_probe_cutscene(f.manager, id.owner, cutscene, &fault)) return fault ? O::Fault : O::Busy;
    if (cutscene & 0x1fffffffull) return O::Cutscene;
    return live(f,GetTickCount64()) ? O::Goal : O::Expired;
}

// Shared, verified position producer. The caller supplies independent
// permissions under the hire lock and again with just its reference retained.
template<class Id, class Validate, class Authorize>
O deliver(const Frame& f, const Id& id, w::Point goal, uint32_t& result,
          uint16_t& resolved, const char*& stage, ClientSample& before,
          Validate validate, Authorize authorize) {
    // Match the native client frame producer. Its key lookup supplies the
    // tail. The constructor resolves by hash independently. Read no table
    // contents except the manager pointer and never create a new event type.
    stage = "construct";
    uintptr_t manager = 0;
    if (!field(native.event_manager, 0, manager) || !manager) return O::Layout;
    using Tail = uint32_t (*)(uint32_t);
    using Construct = void* (*)(w::Event*, const w::EventKey*);
    w::EventKey key{};
    key.tail = reinterpret_cast<Tail>(native.tail)(key.hash);
    w::Event event{};
    if (reinterpret_cast<Construct>(native.construct)(&event, &key) != &event) return O::Layout;
    resolved = event.resolved;
    if (!event.prepare(key, id.owner, goal)) return O::Layout;

    O outcome = O::Busy;
    uintptr_t checked = 0;
    stage = "scope";
    const auto status = seh_with_actor(f.manager, id.actor, f.actor, [&](uintptr_t actor) noexcept {
        uintptr_t parts = 0;
        outcome = O::Actor;
        stage = "identity";
        if (!same_ai(actor, id, checked)) return StatErr::ScopeUnavailable;
        stage = "position";
        if (!same_position(actor, f.there) ||
            !field(actor, state.off_actor_components, parts)) return StatErr::ScopeUnavailable;
        stage = "recruit";
        outcome = O::Riding;
        if (!on_foot(parts)) return StatErr::ScopeUnavailable;
        outcome = O::Inactive;
        using Active = uint8_t (*)(uintptr_t, uint8_t);
        if (!reinterpret_cast<Active>(native.ready)(actor, 5)) return StatErr::ScopeUnavailable;
        // The native client update skips its queue when this flag is
        // set. Never stack a move while another handler is active.
        constexpr uintptr_t update_blocked = 0x4ce, handling_event = 0x760;
        uint8_t blocked = 0, dispatching = 0;
        stage = "ai-update";
        if (!field(checked, update_blocked, blocked) || blocked) return StatErr::ScopeUnavailable;
        outcome = O::Busy;
        stage = "ai-handler";
        if (!field(checked, handling_event, dispatching) || dispatching) return StatErr::ScopeUnavailable;
        outcome = O::Combat;
        stage = "battle";
        using Battle = uint8_t (*)(uintptr_t);
        if (reinterpret_cast<Battle>(native.battle)(actor)) return StatErr::ScopeUnavailable;
        outcome = O::QueueBusy;
        stage = "queue";
        uint32_t count = 0;
        if (!field(checked, queue_count, count) || count) return StatErr::ScopeUnavailable;
        before = sample_ai(checked);
        return validate(checked, parts, outcome);
    }, true, [&](uintptr_t actor) noexcept {
        // The game takes the actor lock itself. At this point only the
        // actor reference remains held. No capture lock spans this call.
        uintptr_t ai = 0;
        outcome = O::Expired;
        stage = "recheck";
        if (!live(f, GetTickCount64()) || !ai_link(actor, id.actor, ai) || ai != checked)
            return StatErr::ScopeUnavailable;
        outcome = authorize();
        if (outcome != O::Goal) return StatErr::ScopeUnavailable;
        stage = "enqueue";
        using Enqueue = void* (*)(uintptr_t, uint32_t*, uint64_t, const w::Event*, uint8_t);
        const auto ack = reinterpret_cast<Enqueue>(native.enqueue)(ai, &result, 0, &event, 0);
        outcome = ack == &result && result == 0 ? O::Queued : O::Rejected;
        return StatErr::Ok;
    });
    if (status == StatErr::Fault) return O::Fault;
    return status == StatErr::LockBusy ? O::Busy : outcome;
}

O submit(const Frame& f, const w::Signal& signal, w::Point goal, w::Pace pace, w::Point previous,
         uint32_t& result,
         uint16_t& resolved, const char*& stage, ClientSample& before, bool recall = false) {
    const auto& id = signal.id;
    if ((signal.failed_start || signal.landing) && !recall) return O::Expired;
    stage = "signal";
    const auto eligibility = still_current(signal);
    if (eligibility != O::Goal) return eligibility;
    const auto verified = confirm(f,id,stage);
    if (verified != O::Goal) return verified;
    if (recall) {
        if (signal.moving || !probe.controls.load()) return O::Expired;
        // A recovery must never pull a recruit into an owner's battle.
        bool fighting = true;
        const auto guarded = seh_with_actor(f.manager,id.owner,f.owner,[&](uintptr_t a) noexcept {
            using Battle = uint8_t (*)(uintptr_t);
            fighting = reinterpret_cast<Battle>(native.battle)(a) != 0;
            return StatErr::Ok;
        },true);
        if (guarded == StatErr::Fault) return O::Fault;
        if (guarded != StatErr::Ok) return O::Busy;
        if (fighting) return O::Combat;
    }

    const auto validated = [&](uintptr_t checked, uintptr_t, O& outcome) noexcept {
        if (signal.failed_start || signal.standing) {
            // These cursors can only veto a still-current server selection.
            // A stale or fallback client sample never grants permission.
            stage = signal.failed_start ? "failed-path" : "standing-wait";
            outcome = O::Backoff;
            const auto package = signal.failed_start ? w::failed_path.words[1] : w::idle.words[1];
            const bool state_ok = signal.failed_start ?
                before.state_key == w::sudden_stop || before.state_key == w::failed_wait :
                before.state_key == w::wait_state;
            if (before.fallback || before.package != package || before.previous_package != package ||
                before.previous_state != w::idle.words[2] || !state_ok) return StatErr::ScopeUnavailable;
        }
        if (signal.moving) {
            // The live cursor can veto a checked transition but never
            // grant one. Startup is transient, so keep the unspent signal.
            outcome = O::Backoff;
            stage = "approach-package";
            if (before.fallback || before.package != w::check_path.words[1]) return StatErr::ScopeUnavailable;
            if (before.state_key == w::starting_state) {
                stage = "approach-start";
                outcome = O::Busy;
                return StatErr::ScopeUnavailable;
            }
            stage = "approach-state";
            if (before.state_key != w::moving_state) return StatErr::ScopeUnavailable;
            stage = "approach-destination";
            if (!destination_matches(checked, previous)) return StatErr::ScopeUnavailable;
        }
        return StatErr::Ok;
    };
    const auto authorize = [&]() noexcept {
        const auto fresh = still_current(signal);
        if (fresh != O::Goal) return fresh;
        if (recall) {
            stage = "recall";
            return mailbox.publish({id,w::Order::Recall,GetTickCount64(),signal,goal}) ?
                O::RecallQueued : O::Busy;
        }
        {
            if (!TryAcquireSRWLockExclusive(&probe.lock)) {
                return O::Busy;
            }
            const auto stamp = GetTickCount64();
            const bool valid = probe.walk_pilot && signal.valid(probe.capture, probe.generation.load(),
                stamp, probe.walk_serial.load()) && probe.walk_ended.load() != id.actor && probe.walk_ready.load();
            if (valid) {
                probe.walk_start = {id, stamp, signal.serial, 0, signal.moving};
                if (pace_installed.load()) {
                    probe.walk_pace = {id, stamp, signal.serial, goal, pace, 0, "pending", true};
                    pending_actor.store(id.actor);
                }
            }
            ReleaseSRWLockExclusive(&probe.lock);
            if (!valid) {
                return O::Expired;
            }
        }
        return O::Goal;
    };
    const auto delivered = deliver(f,id,goal,result,resolved,stage,before,validated,authorize);
    if (delivered != O::Queued) pending_actor.store(0);
    return delivered;
}

const char* label(O outcome) noexcept {
    switch (outcome) {
    case O::Goal: return "goal";
    case O::Queued: return "queued";
    case O::Busy: return "busy";
    case O::Expired: return "stale";
    case O::Roster: return "roster-mismatch";
    case O::Cutscene: return "cutscene";
    case O::ControlChanged: return "control-changed";
    case O::Actor: return "actor-changed";
    case O::Riding: return "riding";
    case O::Inactive: return "client-inactive";
    case O::Combat: return "combat";
    case O::QueueBusy: return "queue-busy";
    case O::Layout: return "event-layout";
    case O::Rejected: return "rejected";
    case O::Fault: return "fault";
    case O::Missing: return "snapshot";
    case O::Near: return "near";
    case O::Far: return "far";
    case O::ShortTrail: return "short-trail";
    case O::Backoff: return "backoff";
    case O::Blocked: return "blocked";
    case O::Disconnected: return "trail-gap";
    case O::NoLeg: return "no-leg";
    case O::Airborne: return "airborne";
    case O::RecallQueued: return "recall-queued";
    case O::PathFailed: return "path-failed";
    case O::Behind: return "outpaced";
    }
    return "unknown";
}

std::string identity(const w::Identity& id) {
    return " owner=" + std::to_string(id.owner) + " hire=" + std::to_string(id.hire) +
        " actor=" + std::to_string(id.actor) + " wheel_tick=" + std::to_string(id.wheel) +
        " uid=" + std::to_string(id.uid);
}

#include "companion_camp_frame.inc"

bool step(w::Session& controller, std::string& line, const char** feedback = nullptr) {
    auto& c = controller;
    const auto now = GetTickCount64();
    if (c.disabled || now == c.last_check) return false;
    c.last_check = now;
    if (!c.id && !probe.distance_actor.load()) return false;
    if (!TryAcquireSRWLockShared(&probe.lock)) return false;
    const auto world = probe.generation.load();
    const char* reason = "none";
    auto active = w::current(probe.capture, world, now, &reason);
    const uint32_t candidate = probe.distance_actor.load();
    const auto& t = probe.capture.trial;
    const bool manual = active && t.window.manual;
    const auto lifetime = active ? companions::SupportWindow::duration(t.window.request) : 0;
    const w::Identity observed{world, t.tick, t.hire, t.owner, t.actor, t.window.request.uid, t.row};
    if (!probe.walk_pilot) { active = {}; reason = "roster"; }
    if (candidate && candidate == probe.walk_ended.load()) { active = {}; reason = "departure"; }
    auto signal = probe.walk_signal;
    const auto serial = probe.walk_serial.load();
    // Keep an unused selection through the gap between Wait updates.
    // Never restart its clock or spend one selection on two commands.
    if (c.held_idle && signal.serial == c.held_idle && !signal.moving && !signal.failed_start &&
        now > signal.tick && now-signal.tick > w::Signal::freshness) signal.standing = true;
    if (c.air_idle && signal.serial == c.air_idle && !signal.moving && !signal.failed_start)
        signal.landing = signal.standing = true;
    const bool authorized = active && signal.valid(probe.capture, world, now, serial);
    const char* pace_status = "none";
    if (active && probe.walk_pace.id == active && probe.walk_pace.issued >= c.sent_tick) {
        const auto& order = probe.walk_pace;
        const bool missed = order.pending && now >= order.issued && now - order.issued > w::Signal::freshness;
        if (missed || !order.pending) pending_actor.store(0);
        pace_status = missed ? "unseen" : order.status;
    }
    ReleaseSRWLockShared(&probe.lock);

    if (!(c.id == active)) {
        pending_actor.store(0);
        if (c.id) line = "Companion walk ended" + identity(c.id) +
            " idle=" + std::to_string(c.offers) + " queued=" + std::to_string(c.queued) +
            " closer=" + std::to_string(c.closer) + " reason=" + reason;
        else if (active) {
            line = "Companion walk paired" + identity(active) + (manual ? " mode=manual" : " mode=timed") +
                " duration_ms=" + std::to_string(lifetime);
            if (feedback && probe.controls.load()) *feedback = manual ?
                "Luke is in manual mode. Ctrl+Shift+F8 to dismiss. 12-hour limit." :
                lifetime == 300000 ? "Luke is on a 5-minute timer. Ctrl+Shift+F8 to dismiss early." :
                "Luke is on the usual timer. Ctrl+Shift+F8 to dismiss early.";
        }
        c.start(active);
        c.last_report = now;
        if (!line.empty()) return true;
    }
    if (!active && observed && !(observed == c.finished) && candidate &&
        now >= c.last_report && now - c.last_report >= 5000) {
        c.last_report = now;
        line = "Companion walk waiting" + identity(observed) + " reason=" + reason;
        return true;
    }
    if (!active || c.stopped) return false;
    const bool failed = authorized && signal.failed_start && c.sent_tick &&
        signal.failed_start >= c.sent_tick && signal.failed_start-c.sent_tick <= w::Signal::freshness;
    const bool idle = authorized && !signal.moving && !signal.failed_start;
    const bool moving = authorized && signal.moving && c.bind_stride(signal, now);
    Frame f{};
    O outcome = O::Missing;
    const char* stage = "snapshot";
    if (f.sample(c.id, now)) {
        stage = "owner";
        outcome = c.control(f.owner_row) ? owner_point(f, c.id) : O::ControlChanged;
    }
    if (outcome == O::ControlChanged) {
        c.stopped = true;
        line = "Companion walk stopped reason=control-changed" + identity(c.id);
        return true;
    }
    if (outcome == O::Fault) {
        c.disabled = true;
        line = "Companion walk disabled reason=owner-scope-fault" + identity(c.id);
        return true;
    }
    if (outcome == O::Riding) c.trail.break_path();
    if (outcome == O::Goal) {
        stage = "trail";
        const bool waiting = c.recall.accepted != 0;
        if (!f.actor || !c.continuous(f.tick, f.there) || !c.trail.sample(now, f.here)) outcome = O::Missing;
        if (outcome == O::Goal) {
            if (c.recall.last && now-c.recall.last > 200) c.trail.interrupt_landing();
            c.recall.sample(now,f.here,f.there);
        }
        if (waiting && !c.recall.accepted) {
            line = "Companion recall position-confirmed" + identity(c.id) +
                " gap=" + std::to_string(w::distance(f.here,f.there));
            return true;
        }
        if (c.disabled) {
            line = "Companion walk disabled reason=unexpected-displacement" + identity(c.id);
            return true;
        }
    }
    if (outcome != O::Goal) {
        c.recall.interrupt();
        if (outcome == O::Airborne || outcome == O::Riding || outcome == O::ControlChanged)
            c.trail.interrupt_landing();
    }
    // Sample the queue separately. An empty queue means no pending entry
    // at this instant. It cannot say which handler, if any, ran.
    if (outcome == O::Goal && c.sample_due(now) && (!(idle || failed) || !c.ready(signal))) {
        uint32_t count = 0;
        ClientSample sample{};
        const auto read = read_queue(f, c.id, count, sample);
        if (read == O::Fault) {
            c.disabled = true;
            line = "Companion walk disabled reason=queue-scope-fault" + identity(c.id);
            return true;
        }
        ++c.queue_samples;
        line = "Companion walk queue" + identity(c.id) + " queued=" + std::to_string(c.queued) +
            " tick_ms=" + std::to_string(now) + " since_send_ms=" + std::to_string(now - c.sent_tick) +
            " pending=" + (read == O::Goal ? std::to_string(count) : std::string("unknown")) +
            " advance=" + std::to_string(c.trail.advance(f.there)) + " pace_lookup=" + pace_status +
            (read == O::Goal ? sample.describe() : " client_ai=unknown");
        return true;
    }
    if ((!idle || !c.ready(signal)) && outcome == O::Goal && c.observe(now, f.there)) {
        line = "Companion walk progress" + identity(c.id) + " queued=" + std::to_string(c.queued) +
            " tick_ms=" + std::to_string(now) + " since_send_ms=" + std::to_string(now - c.sent_tick) +
            " gap=" + std::to_string(w::distance(f.here, f.there)) +
            " advance=" + std::to_string(c.trail.advance(f.there)) + " peak=" + std::to_string(c.trail.peak());
        return true;
    }
    if (!idle && !c.offers && now >= c.last_report && now - c.last_report >= 5000) {
        c.last_report = now;
        line = "Companion walk waiting" + identity(c.id) + " reason=idle stage=" + stage +
            " serial=" + std::to_string(serial) + " signal=" + std::to_string(signal.serial) +
            " trail=" + std::to_string(c.trail.size());
        return true;
    }
    if ((!idle && !moving && !failed) || !c.ready(signal)) return false;
    // The player can be falling on the only idle for several seconds.
    // Reserve it for recovery only. Never land on the pre-jump segment.
    if (idle && outcome == O::Airborne && f.actor && c.closer && probe.controls.load() &&
        (signal.landing || (now-signal.tick <= w::Signal::freshness &&
                            w::distance(f.here,f.there) >= 14.f))) {
        c.air_idle = signal.serial;
        return false;
    }
    if (moving && (outcome != O::Goal || !c.progress_reported ||
                   now < c.sent_tick || now - c.sent_tick < (c.last_redirect ? 16u : 20u) ||
                   (c.last_approach && now - c.last_approach < 3))) return false;
    const bool recover = c.recover(signal);
    const auto prior_misses = c.no_leg;
    auto plan = outcome != O::Goal ? w::Plan{outcome} : failed ? w::Plan{O::PathFailed} : moving ?
        c.trail.extend(signal.game_ms, f.here, f.there, c.pace) :
        c.trail.plan(signal.game_ms, f.here, f.there, false, recover);
    if (moving && !plan) return false;
    // A failed path is never a new walking opportunity. Allow ground
    // contact to return, but only within this original failure window.
    if (failed && outcome != O::Goal) return false;
    w::Point target{};
    const float gap = w::distance(f.here,f.there);
    const bool opening = idle && !c.queued && !c.recall.sent && gap >= w::Recall::limit &&
        c.trail.began_near(f.there);
    const bool behind = idle && (plan || plan.why == O::ShortTrail) &&
        (c.closer || opening) && gap >= w::Recall::limit;
    const auto cause = behind ? O::Behind : plan.why;
    const bool can_recall = outcome == O::Goal && (failed || (idle && c.closer) || opening) &&
        probe.controls.load() && f.tick > c.recall.since && now-f.tick <= 100 &&
        c.recall.eligible(now,cause,c.trail,f.here,f.there,target);
    // At the edge of the follow radius, the next whole trail sample
    // may still be too close. Don't spend this Wait on rounding alone.
    const bool short_step = plan.why == O::NoLeg && gap < 6.f && plan.short_step &&
        !plan.slope_limit && !plan.no_gain;
    const bool recheck_idle = plan.why == O::Near || plan.why == O::ShortTrail || short_step ||
        (c.closer && gap >= 14.f && (plan.why == O::Far || plan.why == O::Disconnected ||
                                    plan.why == O::Blocked));
    if (can_recall) {
        plan = w::Plan{cause};
        // Before his first leg Luke must also still be in the exact
        // primary Wait state. No actor, sequence or timer is inferred.
        if (opening) signal.standing = true;
    }
    else if (signal.landing && (outcome == O::Goal || outcome == O::Busy || outcome == O::Missing)) {
        if (gap >= 14.f || outcome != O::Goal) return false;
        // The player has already come back. Discard this recovery.
        plan = w::Plan{O::Near};
    }
    else if (failed && now-signal.failed_start < w::Signal::failure_window-50) return false;
    else if (idle && recheck_idle && now-signal.tick < w::Signal::standing_window-50) {
        c.held_idle = signal.serial;
        return false;
    }
    else if (behind && probe.controls.load() && now-signal.tick < 60 &&
             now-c.recall.since < w::Recall::settle(gap)) return false;
    const auto requested = plan && pace_installed.load() ? w::pace_for(w::distance(f.here, f.there),
        w::distance(*plan, f.there), plan.route, c.pace) : w::Pace::Walk;
    const float remaining = moving ? w::distance(c.trail.last_goal(), f.there) : 0.f;
    uint32_t result = UINT32_MAX;
    uint16_t event = UINT16_MAX;
    ClientSample before{};
    const float advance = c.trail.advance(f.there);
    if (plan) {
        if (moving) c.last_approach = now;
        // If a native call faults past the frame boundary, never retry it.
        c.disabled = true;
        outcome = submit(f, signal, *plan, requested, c.trail.last_goal(), result, event, stage, before);
        c.disabled = false;
    } else {
        outcome = plan.why;
        if (can_recall) {
            c.disabled = true;
            outcome = submit(f,signal,target,w::Pace::Walk,{},result,event,stage,before,true);
            c.disabled = false;
            if (outcome == O::RecallQueued) {
                c.recall.sent = now;
                c.recall.goal = target;
                c.recall.accepted = 0;
            }
        }
    }
    if (outcome == O::Queued) c.pace = requested;
    if (!c.finish(signal, outcome, f.there, plan.target, plan.route)) return false;
    line = "Companion walk decision=" + std::string(label(outcome)) + identity(c.id) +
        " tick_ms=" + std::to_string(now) + " signal_tick=" + std::to_string(signal.tick) +
        " idle=" + std::to_string(c.offers) +
        " queued=" + std::to_string(c.queued) + " trail=" + std::to_string(c.trail.size()) +
        " game_ms=" + std::to_string(signal.game_ms) + " stage=" + stage;
    if (f.actor) line += " gap=" + std::to_string(w::distance(f.here, f.there)) +
        " advance=" + std::to_string(advance);
    if (outcome == O::RecallQueued)
        line += " cause=" + std::string(label(plan.why)) + " landing_gap=" +
            std::to_string(w::distance(c.recall.goal,f.here)) +
            " settled_ms=" + std::to_string(now-c.recall.since) +
            " recall_source=" + (signal.landing ? "landing" : opening ? "opening" :
                                  failed ? "failed" : "idle");
    if (recover || outcome == O::NoLeg)
        line += " prior_no_leg=" + std::to_string(prior_misses) + " recovery=" + (recover ? "eligible" : "waiting");
    if (plan) line += " response=swift leg=" + std::to_string(w::distance(*plan, f.there)) +
        " route=" + (plan.route == w::Route::CatchUp ? "catch-up" :
                      plan.route == w::Route::Straight ? "straight" :
                      plan.route == w::Route::Detour ? "detour" :
                      plan.route == w::Route::Rejoin ? "rejoin" :
                      plan.route == w::Route::Corner ? "corner" : "normal") +
        " pace_request=" + std::to_string(static_cast<unsigned>(requested)) +
        " source=" + (signal.redirected ? "redirect" : signal.transition ? "transition" : moving ? "check-path" :
                      signal.standing ? "standing" : "idle") +
        " trigger=" + (moving ? "approach" : "idle") + " remaining=" + std::to_string(remaining) +
        " event_index=" + std::to_string(event) + " result=" + std::to_string(result);
    if (outcome == O::NoLeg || plan.route == w::Route::Corner || plan.route == w::Route::Detour ||
        plan.route == w::Route::Rejoin)
        line += " short=" + std::to_string(plan.short_step) + " close=" + std::to_string(plan.too_close) +
            " steep=" + std::to_string(plan.slope_limit) + " no_gain=" + std::to_string(plan.no_gain);
    if (outcome == O::Queued || ((moving || failed || signal.standing) && before.profile)) line += before.describe();
    return true;
}

bool service_result(w::Session& c, uint64_t now, std::string& line) {
    if (mailbox.pending() && now > mailbox.order.issued+mailbox.order.timeout() && mailbox.take())
        mailbox.complete("timeout");
    if (mailbox.phase.load() != Mailbox::Done) return false;
    const auto request = mailbox.order;
    const std::string status = mailbox.result;
    mailbox.phase.store(Mailbox::Free);
    const bool recall = request.kind == w::Order::Recall;
    if (request.id == c.id) {
        if (status == "accepted") {
            if (recall) c.recall.accepted = request.issued;
            else c.stopped = true;
        }
        if (status == "fault") probe.controls.store(false);
    }
    line = std::string(recall ? "Companion recall" : "Companion dismiss") +
        " server=" + status + identity(request.id);
    if (!recall)
        line += " worker=" + std::to_string(mailbox.worker) +
            " ref_held=" + std::to_string(mailbox.reference_held) +
            " ref_cleared=" + std::to_string(mailbox.reference_cleared);
    return true;
}

#ifndef TRAVEL_WALK_FIXTURE
bool handle_controls(uint64_t now, std::string& line, const char*& feedback) {
    // Sample only the foreground game, with one rising edge per chord.
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    static bool held = false;
    const bool wait = down(VK_F6), stay = down(VK_F7), dismiss = down(VK_F8);
    const bool edge = !held && int(wait)+int(stay)+int(dismiss) == 1;
    held = wait || stay || dismiss;
    if (!edge || pid != GetCurrentProcessId() || !down(VK_CONTROL) || !down(VK_SHIFT) ||
        !probe.controls.load()) return false;
    if (!TryAcquireSRWLockExclusive(&probe.lock)) {
        held = false; // Retry a held chord on the next FRAME.
        return false;
    }
    if (dismiss && ((resident.started() && !resident.returning) || probe.camp.pending.tick ||
        (resident.returning && resident.back.armed && !probe.distance_actor.load())))
        return camp_dismiss_locked(now,line,feedback);
    if (wait || stay) {
        auto& options = probe.preferences;
        if (stay) options.cycle_stay();
        if (wait && probe.wait_ready.load()) options.cycle_wait();
        const auto chosen = options;
        ReleaseSRWLockExclusive(&probe.lock);
        if (stay) feedback = chosen.stay == companions::SupportWindow::manual_ms ?
            "Next Luke summons stay until dismissed. 12-hour safety limit." :
            chosen.stay == 300000 ? "Next Luke summons last 5 minutes." :
                                    "Next Luke summons use the usual timer (2 minutes).";
        else feedback = !probe.wait_ready.load() ? "Luke cooldown control unavailable." :
            chosen.wait == 0 ? "Next Luke summons have no added wheel lockout." :
            chosen.wait == 10 ? "Next Luke summons have a 10-second cooldown." :
            chosen.wait == 30 ? "Next Luke summons have a 30-second cooldown." :
            chosen.wait == 60 ? "Next Luke summons have a 60-second cooldown." :
                                "Next Luke summons use the original wheel cooldown.";
        line = "Companion preferences duration_ms=" + std::to_string(chosen.stay) +
            " cooldown_s=" + (chosen.override_wait() ? std::to_string(chosen.wait) : "game") +
            " cooldown_ready=" + std::to_string(probe.wait_ready.load());
        return true;
    }
    const auto world = probe.generation.load();
    const auto& capture = probe.capture;
    const auto id = w::current(capture,world,now);
    const bool eligible = id && probe.walk_pilot && probe.walk_ended.load() != id.actor;
    ReleaseSRWLockExclusive(&probe.lock);
    Frame f{};
    const char* stage = "identity";
    const auto check = eligible && f.sample(id,now) ? confirm(f,id,stage) : O::Missing;
    const bool posted = check == O::Goal &&
        mailbox.publish({id,w::Order::Dismiss,GetTickCount64()});
    feedback = posted ? "Dismissing Luke..." : !id ?
        "No active Luke follow or verified summon to dismiss." :
        "Could not verify Luke. Dismissal was not sent.";
    line = std::string("Companion dismiss ") + (posted ? "queued" : "unavailable") +
        " stage=" + stage + " check=" + label(check) + identity(id);
    return true;
}
#endif

bool frame(void*, std::string& line, const char*& feedback) {
    if (!probe.walk_ready.load()) return false;
    static const bool enabled = install(line);
    if (!enabled || !line.empty()) return !line.empty();
    static w::Session controller;
    const auto now = GetTickCount64();
    if (service_result(controller,now,line)) {
#ifndef TRAVEL_WALK_FIXTURE
        if (mailbox.order.kind == w::Order::Dismiss && std::string_view(mailbox.result) == "accepted" &&
            TryAcquireSRWLockExclusive(&probe.lock)) {
            if (probe.capture.trial.actor == mailbox.order.id.actor) {
                probe.leaving = mailbox.order.id.actor;
                probe.wheel.pressed = 0;
            }
            ReleaseSRWLockExclusive(&probe.lock);
        }
#endif
        if (mailbox.order.kind == w::Order::Dismiss)
            feedback = std::string_view(mailbox.result) == "accepted" ?
                "Dismissal accepted. Waiting for Luke to leave." :
                "Dismissal failed. Check Luke and try again.";
        return true;
    }
    if (mailbox.phase.load() != Mailbox::Free) return false;
#ifndef TRAVEL_WALK_FIXTURE
    if (handle_controls(now,line,feedback)) return true;
    if (camp_frame(resident,now,line,feedback)) return true;
    if (companion_trace::wheel::report(now,line,feedback)) return true;
    if (probe.wait_report.load() && TryAcquireSRWLockExclusive(&probe.lock)) {
        const auto report = probe.deadline;
        probe.wait_report.store(false);
        ReleaseSRWLockExclusive(&probe.lock);
        if (report.status) {
            line = "Companion cooldown result=" + std::string(report.status) +
                " path=" + (report.second ? "support" : "wheel") +
                " owner=" + std::to_string(report.owner) + " hire=" + std::to_string(report.hire) +
                " wheel_tick=" + std::to_string(report.wheel) + " seconds=" + std::to_string(report.seconds) +
                " original_ms=" + std::to_string(report.original) + " requested_ms=" + std::to_string(report.revised);
            if (std::string_view(report.status) == "selected")
                line += report.seconds ? " deadline=timed" : " deadline=immediate";
            else
                feedback = "Luke's usual cooldown remains. Timing check failed.";
            return true;
        }
    }
#endif
    return step(controller, line, &feedback);
}
} // namespace support_walk
