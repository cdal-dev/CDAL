// API 2 request observations; the small CDAL seam also drives the fake-site tests.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "event_sanity.hpp"
#include "thunk.hpp"
#include <cdal/cdal.h>
#include <cdal/hooks.h>
#include <array>
#include <atomic>
#include <mutex>
#include <string>

namespace bsx {
class Loader;
struct EventIds {
    decltype(&cdal_require) require = cdal_require;
    decltype(&cdal_address) address = cdal_address;
    decltype(&cdal_value) value = cdal_value;
    decltype(&cdal_build_name) build = cdal_build_name;
    decltype(&cdal_build_supports) supports = cdal_build_supports;
};

// Internal: services need a loaded plugin as owner, so this is not one; no host service
// registry is invented for this helper. The returned pointer is identity only.
class PlayerFilter {
public:
    std::string initialize(const EventIds& ids = {});
    std::uintptr_t controlled_actor() const noexcept;
    std::uint32_t flags(const void* actor) const noexcept;
private:
    std::once_flag once_;
    std::string error_;
    std::uintptr_t global_{}, manager_offset_{}, actor_offset_{};
    std::atomic<bool> ready_{false};
};
PlayerFilter& player_filter();

class GameEvents {
public:
    struct StatChangeOptions { bool enabled = false; bool player_only = false; };
    using Install = std::string (*)(std::uint32_t id, void* detour, void** original);
    // A mid hook at the function's first instruction (cdal_hook_mid_id). Before-call observers that
    // only read the arguments use it when set: mid hooks run before the function chain with the
    // caller's registers and return address, so a later mod's function hook still sees the game as
    // its caller, and the observer still runs when a hook skips the game function.
    using InstallMid = std::string (*)(std::uint32_t id, cdal_mid_fn fn, void* user);
    GameEvents(Loader& loader, Install install, EventIds ids = {});
    GameEvents(Loader& loader, Install install, EventIds ids, StatChangeOptions stat_change);
    GameEvents(const GameEvents&) = delete;
    GameEvents& operator=(const GameEvents&) = delete;
    // Serialized by Loader's event-install mutex. This object and hook slots must
    // stay alive for the process lifetime once any native hook has been installed.
    std::string enable(std::uint32_t event);
    // Set before the first enable(); LOAD_REQUEST then observes through a mid hook.
    void set_mid_installer(InstallMid install_mid) { install_mid_ = install_mid; }
private:
    struct Site {
        Loader* loader{};
        std::uint32_t event{};
        std::uintptr_t equipment_vtable{}, request_stage{}, manager_stage{};
        std::array<std::uintptr_t, 4> actor_vtables{};
        std::uintptr_t world_global{}, manager_offset{}, actor_offset{}, components_offset{},
                       status_offset{}, container_offset{};
        bool player_only = false;
        bool queue_out = false;
        void* original{};
        ReceiverCheck receivers; // WEAPON_SWAP only
        bool tried = false;
        std::string error;
    };
    static void BSX_MSABI observe(void* user, const std::uint64_t* args);
    static void observe_stat(Site& site, const std::uint64_t* args);
    static void observe_mid(cdal_context* context, void* user);
    Loader& loader_;
    Install install_;
    InstallMid install_mid_{};
    EventIds ids_;
    StatChangeOptions stat_change_;
    std::array<Site, 7> sites_{};
};
}
