// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "after_events.hpp"
#include "guarded_read.hpp"
#include "last_error.hpp"
#include "loader.hpp"
#include <cdal/ids.h>
#include <cstring>
#include <limits>
#include <type_traits>

namespace bsx {
#if defined(CDAL_HAS_HOOKS)
AfterEvents* AfterEvents::active_{};
AfterEvents::AfterEvents(Loader& loader, EventIds ids, decltype(&cdal_build_matched) matched)
    : loader_(loader), ids_(ids), matched_(matched) { active_ = this; }
AfterEvents::~AfterEvents() = default;

std::string AfterEvents::enable(std::uint32_t event) {
    if (event < BSX_EVENT_SAVE_LOAD_AFTER || event > BSX_EVENT_BATTLE_STATE_AFTER) return "unknown after event";
    auto& site = sites_[event - BSX_EVENT_SAVE_LOAD_AFTER];
    if (site.tried) return site.error;
    site.tried = true;
    const char* build = ids_.build();
    if (!matched_())
        return site.error = std::string(build) + ": after-call prototypes not checked for this executable";
    // One requirement set per event; every game address/offset comes from these IDs.
    static constexpr std::uint32_t needed[][3] = {
        {CDAL_ID_SaveGame_LoadSlot},
        {CDAL_ID_ClientEquipment_Equip, CDAL_ID_pa_ClientEquipSlotActorComponent_vftable},
        {CDAL_ID_ClientEquipment_Unequip, CDAL_ID_pa_ClientEquipSlotActorComponent_vftable},
        {CDAL_ID_LoadingManager_QueueRequest, CDAL_ID_LoadingRequest_Stage, CDAL_ID_LoadingManager_Stage},
        {CDAL_ID_ClientEquipment_Swap, CDAL_ID_pa_ClientEquipSlotActorComponent_vftable},
        {CDAL_ID_UsableItem_Use},
        {CDAL_ID_Movie_Open},
        {CDAL_ID_Hud_SetBattleStateClass}
    };
    static constexpr std::uint32_t counts[]{1, 2, 2, 3, 2, 1, 1, 1};
    const auto index = event - BSX_EVENT_SAVE_LOAD_AFTER;
    std::uint32_t ids[3]{};
    for (std::uint32_t i = 0; i < counts[index]; ++i) ids[i] = needed[index][i];
    bool use_queue_out = false;
    if (event == BSX_EVENT_LOAD_REQUEST_AFTER &&
        ids_.supports(CDAL_ID_LoadingManager_QueueRequestOut, 0) &&
        ids_.address(CDAL_ID_LoadingManager_QueueRequestOut)) {
        use_queue_out = true;
        ids[0] = CDAL_ID_LoadingManager_QueueRequestOut;
    }
    char missing[1024]{};
    if (ids_.require(ids, counts[index], missing, sizeof missing) != CDAL_OK)
        return site.error = std::string(build) + ": " + missing;
    for (std::uint32_t i = 0; i < counts[index]; ++i)
        if (!ids_.supports(ids[i], i == 0))
            return site.error = std::string(build) + ": after-call prototypes not checked for this executable";
    const bool equipment = event == BSX_EVENT_EQUIP_AFTER || event == BSX_EVENT_UNEQUIP_AFTER ||
                           event == BSX_EVENT_WEAPON_SWAP_AFTER;
    if (equipment) site.vtable = ids_.address(ids[1]);
    const auto address = ids_.address(ids[0]);
    site.error = event_site_error(equipment ? BSX_EVENT_EQUIP : event, address, site.vtable);
    if (!site.error.empty()) return site.error;
    if (event == BSX_EVENT_LOAD_REQUEST_AFTER) {
        std::uint64_t request{}, manager{};
        if (ids_.value(ids[1], &request) != CDAL_OK || ids_.value(ids[2], &manager) != CDAL_OK ||
            request > (std::numeric_limits<std::uintptr_t>::max)() || manager > (std::numeric_limits<std::uintptr_t>::max)())
            return site.error = std::string(build) + ": loading selector offset lookup failed";
        request_stage_ = static_cast<std::uintptr_t>(request);
        manager_stage_ = static_cast<std::uintptr_t>(manager);
    }
    // The target has just been required/resolved by ID. install_at shares the same CDAL
    // chain as install(id), and lets the fake-ID tests exercise the real typed installer.
    const cdal::hooks::Options owner{"BSX", 1000};
    bool ok = false;
    switch (event) {
    case BSX_EVENT_SAVE_LOAD_AFTER: ok = save_.install_at(address, save, owner, &site.error); break;
    case BSX_EVENT_EQUIP_AFTER: ok = equip_.install_at(address, equip, owner, &site.error); break;
    case BSX_EVENT_UNEQUIP_AFTER: ok = unequip_.install_at(address, unequip, owner, &site.error); break;
    case BSX_EVENT_LOAD_REQUEST_AFTER:
        ok = use_queue_out ? queue_out_.install_at(address, queue_out, owner, &site.error)
                           : queue_.install_at(address, queue, owner, &site.error);
        break;
    case BSX_EVENT_WEAPON_SWAP_AFTER: ok = swap_.install_at(address, swap, owner, &site.error); break;
    case BSX_EVENT_QUICK_SLOT_USE_AFTER: ok = use_.install_at(address, use, owner, &site.error); break;
    case BSX_EVENT_MOVIE_AFTER: ok = movie_.install_at(address, movie, owner, &site.error); break;
    case BSX_EVENT_BATTLE_STATE_AFTER: ok = battle_.install_at(address, battle, owner, &site.error); break;
    }
    if (!ok) site.error = std::string(build) + ": " + site.error;
    return site.error;
}

void AfterEvents::fail(std::uint32_t event, const char* why) { loader_.disable_event(event, why); }
bool AfterEvents::receiver(std::uint32_t event, const void* object, bool equipment) {
    if (!loader_.event_enabled(event)) return false;
    std::uintptr_t first{};
    const bool readable = guarded_read(reinterpret_cast<std::uintptr_t>(object), first);
    if (equipment) {
        auto& s = sites_[event - BSX_EVENT_SAVE_LOAD_AFTER];
        return s.receivers.pass(loader_, event, readable && first == s.vtable,
                               "after-call equipment vtable mismatch or unreadable receiver");
    }
    if (!readable) fail(event, "unreadable after-call receiver");
    return readable;
}
template<class Event, class Result>
void AfterEvents::result(std::uint32_t event, Event& payload, Result* native) {
    if (!loader_.event_enabled(event)) return;
    payload.native_result = native;
    if (!guarded_read(reinterpret_cast<std::uintptr_t>(native), payload.result)) {
        fail(event, "unreadable after-call result"); return;
    }
    loader_.send(event, &payload);
}

std::uint32_t* BSX_MSABI AfterEvents::save(void* object, std::uint32_t* out, const std::uint64_t* key, std::uint32_t arg) {
    LastError last_error;
    auto& s = *active_;
    constexpr auto event = BSX_EVENT_SAVE_LOAD_AFTER;
    bsx_save_load_after_event e{sizeof e, 0, arg, 0, nullptr, 0};
    bool capture = s.receiver(event, object);
    if (capture && !guarded_read(reinterpret_cast<std::uintptr_t>(key), e.key)) {
        s.fail(event, "unreadable after-call save key"); capture = false;
    }
    // SaveGame::LoadSlot uses the stack slot after its fourth argument (entry RSP+0x28) as a
    // scratch out-value on 1.0.0.3999 (PF-039). Call through a five-argument type so this frame
    // always reserves that slot; older builds ignore the extra argument.
    using Save5 = std::uint32_t* (BSX_MSABI *)(void*, std::uint32_t*, const std::uint64_t*, std::uint32_t, std::uint64_t);
    last_error.restore();
    auto* result = reinterpret_cast<Save5>(s.save_.original())(object, out, key, arg, 0);
    last_error.capture();
    if (capture) s.result(event, e, result);
    return result;
}
std::int32_t* BSX_MSABI AfterEvents::equip(void* object, std::int32_t* out, std::uint16_t bucket,
                                         std::uint16_t index, std::uint16_t tag) {
    LastError last_error;
    auto& s = *active_;
    constexpr auto event = BSX_EVENT_EQUIP_AFTER;
    bsx_equip_after_event e{sizeof e, object, bucket, index, tag, nullptr, 0};
    const bool capture = s.receiver(event, object, true);
    // The game's Equip uses the stack slot after its fifth argument (entry RSP+0x30) as a scratch
    // out-value on 3576 and 3732 (PF-039). Call it through a six-argument type so this frame always
    // reserves that slot; the game never reads the dummy value.
    using Equip6 = std::int32_t* (BSX_MSABI *)(void*, std::int32_t*, std::uint16_t, std::uint16_t, std::uint16_t, std::uint64_t);
    last_error.restore();
    auto* result = reinterpret_cast<Equip6>(s.equip_.original())(object, out, bucket, index, tag, 0);
    last_error.capture();
    if (capture) s.result(event, e, result);
    return result;
}
std::int32_t* BSX_MSABI AfterEvents::unequip(void* object, std::int32_t* out, std::uint16_t tag) {
    LastError last_error;
    auto& s = *active_;
    constexpr auto event = BSX_EVENT_UNEQUIP_AFTER;
    bsx_unequip_after_event e{sizeof e, object, 0xFFFF, 0xFFFF, tag, nullptr, 0};
    const bool capture = s.receiver(event, object, true);
    last_error.restore();
    auto* result = s.unequip_.original()(object, out, tag);
    last_error.capture();
    if (capture) s.result(event, e, result);
    return result;
}
template<class Call>
auto AfterEvents::observe_queue(void* object, const void* request, Call&& call) {
    LastError last_error;
    constexpr auto event = BSX_EVENT_LOAD_REQUEST_AFTER;
    bsx_load_request_after_event e{sizeof e, object, 0, 0, 0};
    bool capture = receiver(event, object);
    if (capture && (!guarded_member(reinterpret_cast<std::uintptr_t>(request), request_stage_, e.requested_stage) ||
                    !guarded_member(reinterpret_cast<std::uintptr_t>(object), manager_stage_, e.previous_stage))) {
        fail(event, "unreadable before-call loading selector"); capture = false;
    }
    auto invoke = [&]() { last_error.restore(); return call(); };
    if constexpr (std::is_void_v<decltype(invoke())>) {
        invoke();
        last_error.capture();
        if (capture && loader_.event_enabled(event)) {
            if (!guarded_member(reinterpret_cast<std::uintptr_t>(object), manager_stage_, e.current_stage))
                fail(event, "unreadable after-call loading selector");
            else loader_.send(event, &e);
        }
    } else {
        auto* r = invoke();
        last_error.capture();
        if (capture && loader_.event_enabled(event)) {
            if (!guarded_member(reinterpret_cast<std::uintptr_t>(object), manager_stage_, e.current_stage))
                fail(event, "unreadable after-call loading selector");
            else loader_.send(event, &e);
        }
        return r;
    }
}
void BSX_MSABI AfterEvents::queue(void* object, const void* request) {
    auto& s = *active_;
    s.observe_queue(object, request, [&] { s.queue_.original()(object, request); });
}
std::uint32_t* BSX_MSABI AfterEvents::queue_out(void* object, std::uint32_t* out, const void* request) {
    auto& s = *active_;
    return s.observe_queue(object, request, [&] { return s.queue_out_.original()(object, out, request); });
}
std::int32_t* BSX_MSABI AfterEvents::swap(void* object, std::int32_t* out, std::uint16_t slot, std::uint16_t slot2) {
    LastError last_error;
    auto& s = *active_;
    constexpr auto event = BSX_EVENT_WEAPON_SWAP_AFTER;
    bsx_weapon_swap_after_event e{sizeof e, object, slot, slot2, nullptr, 0};
    const bool capture = s.receiver(event, object, true);
    last_error.restore();
    auto* result = s.swap_.original()(object, out, slot, slot2);
    last_error.capture();
    if (capture) s.result(event, e, result);
    return result;
}
std::int32_t* BSX_MSABI AfterEvents::use(void* object, std::int32_t* out, void* actor, std::uint16_t storage,
    std::uint16_t index, std::uint64_t amount, std::uint16_t parameter, void* auxiliary) {
    LastError last_error;
    auto& s = *active_;
    constexpr auto event = BSX_EVENT_QUICK_SLOT_USE_AFTER;
    bsx_quick_slot_use_after_event e{sizeof e, object, actor, storage, index, parameter, amount, nullptr, 0};
    const bool capture = s.receiver(event, object) && s.receiver(event, actor);
    last_error.restore();
    auto* result = s.use_.original()(object, out, actor, storage, index, amount, parameter, auxiliary);
    last_error.capture();
    if (capture) s.result(event, e, result);
    return result;
}
bool BSX_MSABI AfterEvents::movie(void* object, const char* path) {
    LastError last_error;
    auto& s = *active_;
    constexpr auto event = BSX_EVENT_MOVIE_AFTER;
    bsx_movie_after_event e{};
    e.struct_size = sizeof e; e.movie = object;
    bool capture = s.receiver(event, object);
    if (capture) for (std::size_t i = 0; i < sizeof e.path; ++i) {
        char byte{};
        if (!guarded_member(reinterpret_cast<std::uintptr_t>(path), i, byte)) {
            s.fail(event, "unreadable before-call movie path"); capture = false; break;
        }
        if (i == sizeof e.path - 1) { e.path_truncated = byte != '\0'; break; }
        e.path[i] = byte;
        if (!byte) break;
    }
    last_error.restore();
    const bool result = s.movie_.original()(object, path);
    last_error.capture();
    e.result = result ? 1 : 0;
    if (capture) s.loader_.send(event, &e);
    return result;
}
void BSX_MSABI AfterEvents::battle(void* object, std::uint8_t in_battle) {
    LastError last_error;
    auto& s = *active_;
    constexpr auto event = BSX_EVENT_BATTLE_STATE_AFTER;
    const bsx_battle_state_after_event e{sizeof e, object, in_battle};
    bool capture = s.receiver(event, object);
    if (capture && in_battle > 1) { s.fail(event, "after-call battle argument is not a bool"); capture = false; }
    last_error.restore();
    s.battle_.original()(object, in_battle);
    last_error.capture();
    if (capture) s.loader_.send(event, &e);
}
#endif

std::string enable_after_event(std::uint32_t event, Loader& loader) {
#if defined(CDAL_HAS_HOOKS)
    static auto* events = new AfterEvents(loader);
    return events->enable(event);
#else
    (void)event; (void)loader;
    return "this BSX was built without CDAL's hook manager";
#endif
}
}
