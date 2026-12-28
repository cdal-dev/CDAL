// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "host.hpp"

namespace bsx::lua::player_links {

// A resolved condition entry alone does not establish its field displacements.
// Add a build only after reading the bodies of 3488 (mount) and 4831 or 3840
// (grab) on it. See BSX STATUS.
inline bool proven(std::string_view build, bool mount) noexcept {
    for (const std::string_view known : {"1.0.0.3576", "1.0.0.3663", "1.0.0.3999", "1.0.0.4014", "1.0.0.4090"})
        if (build == known) return true;
    return !mount && build == "1.0.0.3732";
}

// Caller holds the focused actor's shared read scope. These members have no
// offset IDs. Neither component is ClientRemoteCatchActorComponent. Class names
// are stripped from 3999 on, so each component is matched by the owner pointer
// of its IActorComponent base instead of its vtable.
template<class Read, class Valid>
PlayerLinks sample(std::uintptr_t actor, std::uintptr_t components, bool mount, bool grab,
                   bool read_type, Read read, Valid valid) noexcept {
    constexpr std::uintptr_t component_owner = 8;
    constexpr std::uintptr_t vehicle_slot = 0x48, riding_link = 0x18, ridden_key = 0x10;
    constexpr std::uintptr_t catch_slot = 0x70, held_key = 0x38, catch_type = 0x63;
    PlayerLinks out;
    const auto component = [&](std::uintptr_t slot, std::uintptr_t& ptr) {
        std::uintptr_t owner = 0;
        return read(components + slot, ptr) && valid(ptr) && read(ptr + component_owner, owner) && owner == actor;
    };
    std::uintptr_t vehicle = 0, link = 0, held = 0;
    if (mount && component(vehicle_slot, vehicle) && read(vehicle + riding_link, link)) {
        // IsRidingVehicle treats a successfully read null link as empty.
        out.has_mount_key = !link || (valid(link) && read(link + ridden_key, out.mount_key));
    }
    if (grab && component(catch_slot, held) && read(held + held_key, out.target_key)) {
        out.has_target_key = true;
        out.has_catch_type = read_type && out.target_key && out.target_key != UINT32_MAX &&
                             read(held + catch_type, out.catch_type);
    }
    return out;
}

} // namespace bsx::lua::player_links
