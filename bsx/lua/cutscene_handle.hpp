#pragma once
// The cutscene handle of a live client actor, on every game build CDAL has data for.
//
// Up to 1.0.0.3850 BSX calls ClientActor::GetCutsceneHandle (ID 334): u64* fn(actor, out). It walks
// [[[actor + Actor::Components] + 0xA8] + 0x18], takes that object's read scope with
// ReadLockScope::Acquire (ID 319) on [object + 8], copies object + 0x2C0 and releases the scope.
//
// From 1.0.0.3999 334 is gone (changed meaning, PF-120). The handle is read the way the game's own
// callers read it, a sequence that exists unchanged on 1.0.0.3850 too:
//   1. Actor::CallTransformSyncSlot40 (5714)(actor, &ref): the transform-sync component fills a
//      0x30-byte stage reference: +0x08 the world's stage object, +0x10 a valid byte.
//   2. When valid, the stage object's vtable slot 9 (+0x48) returns the ClientSequencerStageManager.
//   3. ReadLockScope::Acquire (319) on [manager + 8], then ClientSequencerStageManager::GetCutsceneHandle
//      (6324)(manager, &out), then release through the lock's vtable +0x20 with DL = 1.
//   4. ClientTransformSyncActorComponent::StageRef_Release (6326)(&ref), valid or not.
// Before step 3 the helper checks that the manager's vtable slot 11 is 6324, so it never calls the getter
// on another object.
//
// Pick the path once with resolve(), then call seh_cutscene_handle() from a thread that may read the
// actor (inside the actor's scope, as for 334). It returns false when nothing could be read; a handle of
// 0 means "not in a cutscene".
#include <cdal/cdal.h>
#include <cdal/ids.hpp>

#include <excpt.h>  // EXCEPTION_EXECUTE_HANDLER, without windows.h macros

#include <cstdint>
#include <iterator>
#include <vector>

namespace bsx::cutscene {

// 334 path: the object chain 334 walks (334's description). CDAL has no offset IDs for these two.
constexpr std::uintptr_t kComponentsSlotOff = 0xA8;
constexpr std::uintptr_t kSlotOwnerOff = 0x18;
// Both paths.
constexpr std::uintptr_t kLockOff = 0x08;          // object -> lock for ReadLockScope::Acquire
constexpr std::uintptr_t kLockReleaseOff = 0x20;   // lock vtable: release(lock, DL = 1)
// Owner path (6326's description).
constexpr std::uintptr_t kRefObjectOff = 0x08;     // stage reference -> stage object
constexpr std::uintptr_t kRefValidOff = 0x10;      // stage reference -> valid byte
constexpr std::size_t kRefWords = 6;               // 0x30 bytes
constexpr std::uintptr_t kStageManagerSlot = 9;    // stage object vtable slot (+0x48) -> manager
constexpr std::uintptr_t kManagerGetterSlot = 11;  // manager vtable slot of ID 6324 (+0x58)

enum class Path : uint8_t { None, Actor, Owner };

struct Reader {
    Path path = Path::None;
    std::uintptr_t actor_fn = 0;        // 334
    std::uintptr_t ref_fn = 0;          // 5714
    std::uintptr_t ref_release = 0;     // 6326
    std::uintptr_t owner_fn = 0;        // 6324
    std::uintptr_t read_lock = 0;       // 319
    std::uintptr_t off_components = 0;  // Actor::Components
    std::uintptr_t off_tsync = 0;       // ActorComponents::TransformSync
    bool ready() const noexcept { return path != Path::None; }
};

inline constexpr uint32_t kOwnerPathIds[] = {
    cdal::ids::Actor::CallTransformSyncSlot40, cdal::ids::ClientTransformSyncActorComponent::StageRef_Release,
    cdal::ids::ClientSequencerStageManager::GetCutsceneHandle, cdal::ids::ReadLockScope::Acquire,
    cdal::ids::Actor::Components, cdal::ids::ActorComponents::TransformSync};

// True when every owner-path ID has a stored value on this build.
inline bool owner_path_supported() noexcept {
    for (uint32_t id : kOwnerPathIds)
        if (!cdal_build_supports(id, 0)) return false;
    return true;
}

// The IDs a feature that reads the cutscene handle must require on this build: 334 (with
// Actor::Components) where 334 has a value, else the owner path's IDs. When neither has values the owner
// path is named, so the missing list points at the IDs this build would need.
inline std::vector<uint32_t> required_ids() {
    if (cdal_build_supports(cdal::ids::ClientActor::GetCutsceneHandle, 0))
        return {cdal::ids::ClientActor::GetCutsceneHandle, cdal::ids::Actor::Components};
    return {std::begin(kOwnerPathIds), std::end(kOwnerPathIds)};
}

// Picks 334, else the owner path, else nothing. Never scans: only IDs with a stored value count.
inline Reader resolve() noexcept {
    Reader r;
    const auto offset = [](uint32_t id, std::uintptr_t& out) {
        uint64_t v = 0;
        if (!cdal_build_supports(id, 0) || cdal_value(id, &v) != CDAL_OK || !v || v >= 0x1000) return false;
        out = static_cast<std::uintptr_t>(v);
        return true;
    };
    if (!offset(cdal::ids::Actor::Components, r.off_components)) return r;
    if (cdal_build_supports(cdal::ids::ClientActor::GetCutsceneHandle, 0)) {
        r.actor_fn = cdal_address(cdal::ids::ClientActor::GetCutsceneHandle);
        if (r.actor_fn) r.path = Path::Actor;
        return r;
    }
    if (!owner_path_supported() || !offset(cdal::ids::ActorComponents::TransformSync, r.off_tsync)) return r;
    r.ref_fn = cdal_address(cdal::ids::Actor::CallTransformSyncSlot40);
    r.ref_release = cdal_address(cdal::ids::ClientTransformSyncActorComponent::StageRef_Release);
    r.owner_fn = cdal_address(cdal::ids::ClientSequencerStageManager::GetCutsceneHandle);
    r.read_lock = cdal_address(cdal::ids::ReadLockScope::Acquire);
    if (r.ref_fn && r.ref_release && r.owner_fn && r.read_lock) r.path = Path::Owner;
    return r;
}

namespace detail {
inline bool canon(std::uintptr_t p) noexcept { return p >= 0x10000 && p < 0x00007FFFFFFFFFFFull; }
template <class T> inline T at(std::uintptr_t address) noexcept { return *reinterpret_cast<const T*>(address); }
}  // namespace detail

// Reads the actor's cutscene handle into out. False when it could not be read (no path, a missing
// component, no stage reference, a manager whose vtable slot 11 is not 6324, or a fault, which is caught).
// Every lock and reference it takes is released, also after a fault.
inline bool seh_cutscene_handle(const Reader& r, std::uintptr_t actor, uint64_t& out) noexcept {
    using actor_fn_t = uint64_t* (*)(std::uintptr_t actor, uint64_t* out);
    using ref_fn_t = void* (*)(std::uintptr_t actor, std::uintptr_t* ref);
    using ref_release_t = void (*)(std::uintptr_t* ref);
    using virtual0_t = std::uintptr_t (*)(std::uintptr_t self);
    using owner_fn_t = uint64_t* (*)(std::uintptr_t owner, uint64_t* out);
    using read_lock_t = void* (*)(std::uintptr_t* scope, std::uintptr_t lock);
    using release_t = void (*)(std::uintptr_t lock, uint8_t shared);
    using detail::at;
    using detail::canon;
    out = 0;
    if (r.path == Path::None || !canon(actor)) return false;
    std::uintptr_t scope[2]{0, 0};
    std::uintptr_t ref[kRefWords]{};
    bool held = false, ref_taken = false, ok = false;
    __try {
        const auto comps = at<std::uintptr_t>(actor + r.off_components);
        if (!canon(comps)) return false;
        uint64_t h = 0;
        if (r.path == Path::Actor) {
            // The chain 334 walks, checked first so a broken chain is a plain false, not a fault in game code.
            const auto slot = at<std::uintptr_t>(comps + kComponentsSlotOff);
            if (!canon(slot)) return false;
            const auto object = at<std::uintptr_t>(slot + kSlotOwnerOff);
            if (!canon(object) || !canon(at<std::uintptr_t>(object + kLockOff))) return false;
            reinterpret_cast<actor_fn_t>(r.actor_fn)(actor, &h);
            out = h;
            return true;
        }
        if (!canon(at<std::uintptr_t>(comps + r.off_tsync))) return false;
        reinterpret_cast<ref_fn_t>(r.ref_fn)(actor, ref);
        ref_taken = true;
        const auto stage = ref[kRefObjectOff / sizeof(std::uintptr_t)];
        const bool valid = at<uint8_t>(reinterpret_cast<std::uintptr_t>(ref) + kRefValidOff) != 0;
        if (valid && canon(stage)) {
            const auto stage_vt = at<std::uintptr_t>(stage);
            const auto manager = canon(stage_vt)
                ? reinterpret_cast<virtual0_t>(at<std::uintptr_t>(stage_vt + kStageManagerSlot * sizeof(void*)))(stage)
                : 0;
            if (canon(manager)) {
                const auto manager_vt = at<std::uintptr_t>(manager);
                const auto lock = at<std::uintptr_t>(manager + kLockOff);
                if (canon(manager_vt) && canon(lock) &&
                    at<std::uintptr_t>(manager_vt + kManagerGetterSlot * sizeof(void*)) == r.owner_fn) {
                    reinterpret_cast<read_lock_t>(r.read_lock)(scope, lock);
                    held = true;
                    reinterpret_cast<owner_fn_t>(r.owner_fn)(manager, &h);
                    const auto lock_vt = at<std::uintptr_t>(scope[0]);
                    reinterpret_cast<release_t>(at<std::uintptr_t>(lock_vt + kLockReleaseOff))(scope[0], 1);
                    held = false;
                    out = h;
                    ok = true;
                }
            }
        }
        reinterpret_cast<ref_release_t>(r.ref_release)(ref);
        ref_taken = false;
        return ok;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (held) {
            __try {
                const auto lock_vt = at<std::uintptr_t>(scope[0]);
                reinterpret_cast<release_t>(at<std::uintptr_t>(lock_vt + kLockReleaseOff))(scope[0], 1);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
        if (ref_taken) {
            __try {
                reinterpret_cast<ref_release_t>(r.ref_release)(ref);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
        out = 0;
        return false;
    }
}

}  // namespace bsx::cutscene
