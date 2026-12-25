// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
// Who an actor is after, read from its client target component (pa::ClientTargetActorComponent). `read(address, out)`
// copies one value and returns false on a bad address. Call it inside the actor's read scope.
#include <cstdint>

namespace bsx::lua::aggro_reader {

// The player can have two keys: ClientActorManager::ControlledActor and the character the user has in focus. The game
// compares with the second one. Any other target has one key.
struct Keys {
    uint32_t key[2]{};
    bool has(uint32_t k) const noexcept { return k && (k == key[0] || k == key[1]); }
};

template <class Read>
bool in_list(std::uintptr_t list, uint32_t stride, uint32_t key_at, const Keys& who, Read& read) noexcept {
    std::uintptr_t entries = 0;
    uint32_t count = 0;
    if (!read(list, entries) || !read(list + 8, count) || !entries) return false;
    for (uint32_t i = 0; i < count && i < 1024; ++i) {
        uint32_t k = 0;
        if (read(entries + std::uintptr_t{i} * stride + key_at, k) && who.has(k)) return true;
    }
    return false;
}

// current_target: the offset of CommonTargetActorComponent::CurrentTargetKey, or 0 when this build has no value for it.
template <class Read>
bool is_after(std::uintptr_t component, std::uintptr_t current_target, const Keys& who, Read read) noexcept {
    // The server tells the client whom each actor targets, whoever simulates that actor. 0 is nobody.
    uint32_t target = 0;
    if (current_target && read(component + current_target, target) && who.has(target)) return true;
    // The aggro lists only fill on the machine that simulates the actor (ActorTargetState::ContainsAggroKey, 3943, and
    // Actor::HasAggroToTarget, 3172). The last one counts only while the value at +0x118 is -1.
    if (in_list(component + 0x120, 0x14, 0, who, read) || in_list(component + 0x130, 0x14, 0, who, read)) return true;
    int64_t active = 0;
    return read(component + 0x118, active) && active == -1 && in_list(component + 0x108, 0x0C, 8, who, read);
}

} // namespace bsx::lua::aggro_reader
