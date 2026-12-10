// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "game_events.hpp"
#include "event_sanity.hpp"
#include "guarded_read.hpp"
#include "loader.hpp"
#include <cdal/ids.h>
#include <cstring>
#include <iterator>
#include <limits>

namespace bsx {
namespace {
std::string require(const EventIds& api, const std::uint32_t* ids, std::uint32_t count) {
    char missing[1024]{};
    if (api.require(ids, count, missing, sizeof missing) == CDAL_OK) return {};
    return std::string(api.build()) + ": " + missing;
}
bool offset(const EventIds& api, std::uint32_t id, std::uintptr_t& result) {
    std::uint64_t value{};
    if (api.value(id, &value) != CDAL_OK || value > (std::numeric_limits<std::uintptr_t>::max)()) return false;
    result = static_cast<std::uintptr_t>(value);
    return true;
}
bool readable_object(std::uintptr_t object) {
    std::uintptr_t first{};
    return guarded_read(object, first);
}
}

std::string PlayerFilter::initialize(const EventIds& api) {
    std::call_once(once_, [&] {
        const std::uint32_t needed[]{CDAL_ID_WorldSystem_sInstance, CDAL_ID_WorldSystem_ActorManager,
                                     CDAL_ID_ClientActorManager_ControlledActor};
        error_ = require(api, needed, static_cast<std::uint32_t>(std::size(needed)));
        if (!error_.empty()) return;
        global_ = api.address(needed[0]);
        if (!global_ || !offset(api, needed[1], manager_offset_) || !offset(api, needed[2], actor_offset_)) {
            error_ = std::string(api.build()) + ": player pointer/offset lookup failed";
            return;
        }
        ready_.store(true, std::memory_order_release);
    });
    return error_;
}
std::uintptr_t PlayerFilter::controlled_actor() const noexcept {
    if (!ready_.load(std::memory_order_acquire)) return 0;
    std::uintptr_t world{}, manager{}, actor{}, check{};
    if (!guarded_read(global_, world) || !guarded_member(world, manager_offset_, manager) ||
        !guarded_member(manager, actor_offset_, actor) || !actor || !readable_object(actor) ||
        !guarded_member(manager, actor_offset_, check) || check != actor) return 0;
    return actor;
}
std::uint32_t PlayerFilter::flags(const void* actor) const noexcept {
    const auto controlled = controlled_actor();
    if (!controlled || !actor) return 0;
    return BSX_PLAYER_KNOWN | (controlled == reinterpret_cast<std::uintptr_t>(actor) ? BSX_PLAYER_CONTROLLED : 0u);
}
PlayerFilter& player_filter() { static auto* filter = new PlayerFilter; return *filter; }

GameEvents::GameEvents(Loader& loader, Install install, EventIds ids)
    : GameEvents(loader, install, ids, {}) {}
GameEvents::GameEvents(Loader& loader, Install install, EventIds ids, StatChangeOptions stat_change)
    : loader_(loader), install_(install), ids_(ids), stat_change_(stat_change) {}

std::string GameEvents::enable(std::uint32_t event) {
    if (event == BSX_EVENT_STAT_CHANGE && !stat_change_.enabled)
        return "switched off in bsx.ini ([BSX] StatChange=0)";
    if (event < BSX_EVENT_TITLE_SCREEN || event > BSX_EVENT_STAT_CHANGE) return "unknown event";
    auto& site = sites_[event - BSX_EVENT_TITLE_SCREEN];
    if (site.tried) return site.error;
    site.tried = true;
    site.event = event;
    site.loader = &loader_;
    // Each independent feature requires every ID it uses before any native access.
    static constexpr std::uint32_t needed[][5] = {
        {CDAL_ID_RootTitle_Tick},
        {CDAL_ID_LoadingManager_QueueRequest, CDAL_ID_LoadingRequest_Stage, CDAL_ID_LoadingManager_Stage},
        {CDAL_ID_ClientEquipment_Swap, CDAL_ID_pa_ClientEquipSlotActorComponent_vftable},
        {CDAL_ID_UsableItem_Use},
        {CDAL_ID_Movie_Open},
        {CDAL_ID_Hud_SetBattleStateClass},
        {CDAL_ID_StatusComponent_ApplyStatDelta, CDAL_ID_pa_ClientChildOnlyInGameActor_vftable,
         CDAL_ID_pa_ClientUserActor_vftable, CDAL_ID_pa_ServerUserActor_vftable,
         CDAL_ID_pa_ServerChildOnlyInGameActor_vftable}
    };
    static constexpr std::uint32_t counts[]{1, 3, 2, 1, 1, 1, 5};
    const auto index = event - BSX_EVENT_TITLE_SCREEN;
    std::uint32_t ids[5]{};
    for (std::uint32_t i = 0; i < counts[index]; ++i) ids[i] = needed[index][i];
    if (event == BSX_EVENT_LOAD_REQUEST) {
        site.queue_out =
            (ids_.supports && ids_.supports(CDAL_ID_LoadingManager_QueueRequestOut, 0) &&
             ids_.address(CDAL_ID_LoadingManager_QueueRequestOut)) ||
            (!ids_.address(CDAL_ID_LoadingManager_QueueRequest) &&
             ids_.address(CDAL_ID_LoadingManager_QueueRequestOut));
        if (site.queue_out) ids[0] = CDAL_ID_LoadingManager_QueueRequestOut;
    }
    site.error = require(ids_, ids, counts[index]);
    if (!site.error.empty()) return site.error;
    if (event == BSX_EVENT_LOAD_REQUEST &&
        (!offset(ids_, ids[1], site.request_stage) || !offset(ids_, ids[2], site.manager_stage)))
        return site.error = std::string(ids_.build()) + ": loading selector offset lookup failed";
    if (event == BSX_EVENT_WEAPON_SWAP) site.equipment_vtable = ids_.address(ids[1]);
    if (event == BSX_EVENT_STAT_CHANGE) {
        for (std::size_t i = 0; i < site.actor_vtables.size(); ++i) {
            site.actor_vtables[i] = ids_.address(ids[i + 1]);
            std::uintptr_t first{};
            if (!guarded_read(site.actor_vtables[i], first) || !event_site_error(event, first, 0).empty())
                return site.error = std::string(ids_.build()) + ": stat source vtable lookup failed";
        }
        site.player_only = stat_change_.player_only;
        if (site.player_only) {
            // Optional independent filter: every address/offset comes from CDAL.
            const std::uint32_t player_ids[]{CDAL_ID_WorldSystem_sInstance, CDAL_ID_WorldSystem_ActorManager,
                CDAL_ID_ClientActorManager_ControlledActor, CDAL_ID_Actor_Components,
                CDAL_ID_ActorComponents_Status, CDAL_ID_CommonStatusActorComponent_StatContainer};
            site.error = require(ids_, player_ids, static_cast<std::uint32_t>(std::size(player_ids)));
            if (!site.error.empty()) return site.error;
            site.world_global = ids_.address(player_ids[0]);
            if (!site.world_global || !offset(ids_, player_ids[1], site.manager_offset) ||
                !offset(ids_, player_ids[2], site.actor_offset) || !offset(ids_, player_ids[3], site.components_offset) ||
                !offset(ids_, player_ids[4], site.status_offset) || !offset(ids_, player_ids[5], site.container_offset))
                return site.error = std::string(ids_.build()) + ": stat player filter lookup failed";
        }
    }
    // Same executable-site and vtable check as the original request events.
    site.error = event_site_error(event == BSX_EVENT_WEAPON_SWAP ? BSX_EVENT_EQUIP : event,
                                  ids_.address(ids[0]), site.equipment_vtable);
    if (!site.error.empty()) return site.error;
    if (event == BSX_EVENT_LOAD_REQUEST && install_mid_) {
        // A mid hook keeps the game's return address for any function hook behind it (Crimson
        // FastLoad checks that its caller is the save loader) and needs no thunk or original.
        site.error = install_mid_(ids[0], &GameEvents::observe_mid, &site);
        return site.error;
    }
    if (!install_) return site.error = "this BSX was built without CDAL's hook manager";
    auto* thunk = make_notify_thunk(observe, &site, &site.original);
    if (!thunk) return site.error = "could not allocate the hook code";
    site.error = install_(ids[0], thunk, &site.original);
    return site.error;
}

void GameEvents::observe_mid(cdal_context* context, void* user) {
    // At the first instruction: rcx, rdx, r8 are the caller's first three arguments, untouched.
    const std::uint64_t args[3]{context->rcx, context->rdx, context->r8};
    observe(user, args);
}

void BSX_MSABI GameEvents::observe(void* user, const std::uint64_t* args) {
    auto& s = *static_cast<Site*>(user);
    if (!s.loader->event_enabled(s.event)) return;
    if (s.event == BSX_EVENT_STAT_CHANGE) { observe_stat(s, args); return; }
    const auto fail = [&](const char* why) { s.loader->disable_event(s.event, why); };
    const auto object = static_cast<std::uintptr_t>(args[0]);
    if (!readable_object(object)) { fail("unreadable event receiver"); return; }
    switch (s.event) {
    case BSX_EVENT_TITLE_SCREEN: {
        const bsx_title_screen_event e{sizeof e, reinterpret_cast<void*>(object)};
        s.loader->send(s.event, &e);
        break;
    }
    case BSX_EVENT_LOAD_REQUEST: {
        bsx_load_request_event e{sizeof e, reinterpret_cast<void*>(object), 0, 0};
        const auto request_ptr = s.queue_out ? args[2] : args[1];
        if (!guarded_member(request_ptr, s.request_stage, e.requested_stage) ||
            !guarded_member(object, s.manager_stage, e.previous_stage)) {
            fail("unreadable loading selector"); return;
        }
        // No guessed enum bounds: future/unknown selectors are reported as raw bytes.
        s.loader->send(s.event, &e);
        break;
    }
    case BSX_EVENT_WEAPON_SWAP: {
        std::uintptr_t actual{};
        if (!s.receivers.pass(*s.loader, s.event, guarded_read(object, actual) && actual == s.equipment_vtable,
                              "equipment vtable mismatch; expected CDAL_ID_pa_ClientEquipSlotActorComponent_vftable"))
            return;
        const bsx_weapon_swap_event e{sizeof e, reinterpret_cast<void*>(object),
                                      static_cast<std::uint16_t>(args[2]), static_cast<std::uint16_t>(args[3])};
        s.loader->send(s.event, &e);
        break;
    }
    case BSX_EVENT_QUICK_SLOT_USE: {
        if (!readable_object(args[2])) { fail("unreadable item-use actor"); return; }
        const bsx_quick_slot_use_event e{sizeof e, reinterpret_cast<void*>(object), reinterpret_cast<void*>(args[2]),
            static_cast<std::uint16_t>(args[3]), static_cast<std::uint16_t>(args[9]),
            static_cast<std::uint16_t>(args[11]), args[10]};
        // Never dereference the uninitialized output or auxiliary-result arguments.
        s.loader->send(s.event, &e);
        break;
    }
    case BSX_EVENT_MOVIE: {
        bsx_movie_event e{};
        e.struct_size = sizeof e;
        e.movie = reinterpret_cast<void*>(object);
        for (std::size_t i = 0; i < sizeof e.path; ++i) {
            char byte{};
            if (!guarded_member(args[1], i, byte)) { fail("unreadable movie path"); return; }
            if (i == sizeof e.path - 1) { e.path_truncated = byte != '\0'; break; }
            e.path[i] = byte;
            if (!byte) break;
        }
        s.loader->send(s.event, &e);
        break;
    }
    case BSX_EVENT_BATTLE_STATE: {
        const auto battle = static_cast<std::uint8_t>(args[1]);
        if (battle > 1) { fail("battle state is not a bool"); return; }
        const bsx_battle_state_event e{sizeof e, reinterpret_cast<void*>(object), battle};
        s.loader->send(s.event, &e);
        break;
    }
    }
}

void GameEvents::observe_stat(Site& s, const std::uint64_t* args) {
    // No lazy initialization, allocation, lock, game call or per-hit log. The notify
    // thunk leaves all eleven arguments (including the output pointer) untouched.
    if (s.player_only) {
        std::uintptr_t world{}, manager{}, actor{}, components{}, status{}, container{}, check{};
        if (!guarded_read(s.world_global, world) || !guarded_member(world, s.manager_offset, manager) ||
            !guarded_member(manager, s.actor_offset, actor) || !guarded_member(actor, s.components_offset, components) ||
            !guarded_member(components, s.status_offset, status) || !guarded_member(status, s.container_offset, container) ||
            !container || container != args[0] || !guarded_member(manager, s.actor_offset, check) || check != actor)
            return; // Unknown player chain fails closed; native call still proceeds.
    }
    bsx_stat_change_event e{};
    e.struct_size = sizeof e;
    e.stat_container = reinterpret_cast<void*>(args[0]);
    e.stat_id = static_cast<std::uint16_t>(args[1]);
    // Preserve the signed bit pattern without an out-of-range unsigned conversion.
    static_assert(sizeof e.delta == sizeof args[3]);
    std::memcpy(&e.delta, &args[3], sizeof e.delta);
    e.source_raw = reinterpret_cast<void*>(args[9]);
    e.source_kind = e.source_raw ? BSX_STAT_SOURCE_UNKNOWN : BSX_STAT_SOURCE_NULL;
    std::uintptr_t vtable{};
    if (e.source_raw && guarded_read(args[9], vtable)) {
        for (auto expected : s.actor_vtables) if (vtable == expected) {
            e.source_kind = BSX_STAT_SOURCE_ACTOR;
            e.source_actor = e.source_raw;
            break;
        }
    }
    s.loader->send(s.event, &e);
}
}
