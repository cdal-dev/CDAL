// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
// Asks the running game's physics for the first thing on a line. BSX.World/1 in BSX.asi and BSX.Lua both use it,
// so there is one copy of the game's query layout. Windows only, on the game thread only.
#include <cdal/cdal.h>
#include <cdal/ids.hpp>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstring>

namespace bsx::physics_ray {

constexpr std::uintptr_t kOffWorldPhysicsManager = 0xD8u;
constexpr std::uintptr_t kOffPhysicsManagerContext = 0x10u;
constexpr std::uint32_t kLayerCount = 0x200u;
constexpr float kMaxLength = 1000.0f;
constexpr float kMinLength = 1e-4f;

struct Addresses {
    std::uintptr_t world_global = 0;
    std::uintptr_t collect_hits = 0;
    std::uint32_t ground_layer = 0;  // for a cast that names no layer
    bool ready() const noexcept { return world_global != 0 && collect_hits != 0; }
};

struct Hit {
    bool hit = false;
    float position[3]{};
    float normal[3]{};
    float distance = 0.0f;
    float fraction = 1.0f;
    std::uintptr_t world = 0;        // the world the query ran in
    std::uint8_t record[0x58]{};     // the game's own hit record, valid only until the game changes the world
};

enum class Result { Ok, NoLayer, NoWorld, Fault, NotFinite };

inline const char* reason(Result result) noexcept {
    switch (result) {
    case Result::Ok: return "";
    case Result::NoLayer: return "the number of the ground's physics layer was not found on this game build";
    case Result::NoWorld: return "physics world context unavailable";
    case Result::NotFinite: return "raycast returned non-finite hit data";
    case Result::Fault: break;
    }
    return "native physics raycast fault";
}

// The game numbers its layers in order, so an update moves them, and an old number hits something else without an
// error (PF-834). Pass an ID of PhysicsLayer. 0: CDAL has no number for it on this build, so don't cast.
inline std::uint32_t layer_number(std::uint32_t id) noexcept {
    std::uint64_t value = 0;
    return cdal_value(id, &value) == CDAL_OK && value < kLayerCount ? static_cast<std::uint32_t>(value) : 0;
}

inline Addresses resolve() noexcept {
    const auto address = [](std::uint32_t id) -> std::uintptr_t {
        return cdal_build_supports(id, 0) ? cdal_address(id) : 0;
    };
    return {address(cdal::ids::WorldSystem::sInstance), address(cdal::ids::PhysicsQuery::CollectHitsByMode),
            layer_number(cdal::ids::PhysicsLayer::QueryTerrain)};
}

constexpr bool is_object(std::uintptr_t p) noexcept {
    return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull && (p & 7u) == 0;
}

// The first hit between two points at most kMaxLength apart. Layer 0 is the ground, rocks and buildings.
inline Result cast(const Addresses& addrs, const float start[3], const float end[3], std::uint32_t layer,
                   Hit& out) noexcept {
    struct HitArray {
        std::uint8_t* data;
        std::uint32_t count, capacity;
        std::uint64_t alloc_ctx;
    };
    static_assert(sizeof(HitArray) == 24);
    out = Hit{};
    if (!addrs.ready()) return Result::NoWorld;
    if (!layer) layer = addrs.ground_layer;
    if (!layer) return Result::NoLayer;
    __try {
        const auto world = *reinterpret_cast<const std::uintptr_t*>(addrs.world_global);
        if (!is_object(world)) return Result::NoWorld;
        const auto manager = *reinterpret_cast<const std::uintptr_t*>(world + kOffWorldPhysicsManager);
        if (!is_object(manager)) return Result::NoWorld;
        const auto context = *reinterpret_cast<const std::uintptr_t*>(manager + kOffPhysicsManagerContext);
        if (!is_object(context)) return Result::NoWorld;

        alignas(16) std::uint8_t query[0x44]{};
        query[2] = 1u;
        std::memcpy(query + 0x08, &layer, sizeof layer);
        std::memcpy(query + 0x28, start, 3 * sizeof(float));
        std::memcpy(query + 0x34, end, 3 * sizeof(float));

        // Room for one record, so the game never has to grow the array.
        alignas(16) std::uint8_t record[0x58]{};
        const float miss = 1.0f;
        std::memcpy(record, &miss, sizeof miss);
        HitArray hits{record, 0u, 1u, 0ull};
        void* handle[2]{&hits, nullptr};
        using CollectHits = std::uint8_t (*)(void* context, const void* query, std::uint8_t mode, void** out_handle);
        const auto any = reinterpret_cast<CollectHits>(addrs.collect_hits)(reinterpret_cast<void*>(context), query, 0u, handle);
        if (!any || hits.count == 0u || !hits.data) return Result::Ok;

        std::memcpy(out.record, hits.data, sizeof out.record);
        out.world = world;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = Hit{};
        return Result::Fault;
    }
    float values[12]{};
    std::memcpy(values, out.record, sizeof values);
    const float used[]{values[0], values[1], values[2], values[3], values[4], values[9], values[10], values[11]};
    for (const float value : used) {
        if (!std::isfinite(value)) {
            out = Hit{};
            return Result::NotFinite;
        }
    }
    out.hit = true;
    out.fraction = values[0];
    out.distance = values[1];
    std::memcpy(out.position, values + 2, sizeof out.position);
    std::memcpy(out.normal, values + 9, sizeof out.normal);
    return Result::Ok;
}

}  // namespace bsx::physics_ray
