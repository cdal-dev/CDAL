// Opt-in client observations. Scalar copies only; dispatch belongs to FRAME.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "game_events.hpp"
#if defined(CDAL_HAS_HOOKS)
#include <cdal/hooks.hpp>

namespace bsx {
using HitFn = void (BSX_MSABI *)(void*, const void*);
using DeathFn = std::int32_t* (BSX_MSABI *)(void*, std::int32_t*, std::uint32_t,
    std::uint8_t, std::uint8_t, std::uint64_t, std::uint8_t);
using ReviveFn = std::int32_t* (BSX_MSABI *)(void*, std::int32_t*, std::uint64_t);

class CombatEvents {
public:
    using Support = std::string (*)(std::uint32_t);
    CombatEvents(Loader&, bool enabled, Support, EventIds = {},
                 decltype(&cdal_build_matched) = cdal_build_matched);
    ~CombatEvents(); // tests only: callers must have joined; production retains hooks
    std::string enable(std::uint32_t);
    void on_event(std::uint32_t, const void*);
    static constexpr std::size_t capacity = 256, actor_capacity = 1024;
private:
    struct Sample { std::uint32_t key{}; std::uint8_t dead{}; };
    struct Record {
        std::uint32_t event{}, actor{}, other{}, skill{}, thread{};
        std::uint64_t generation{}, sequence{};
    };
    struct ActorState { std::uint32_t key{}; std::uint64_t generation{}; bool dead{}; std::uint64_t changed{}; };
    struct Site {
        bool tried{};
        std::string error;
        std::atomic<bool> ready{false};
    };
    using ReadAcquire = void* (BSX_MSABI *)(void*, void*);
    using ReadRelease = void (BSX_MSABI *)(void*, std::uint8_t);
    bool sample(void*, bool status, Sample&) const noexcept;
    bool capturing(std::uint32_t) const;
    void enqueue(Record, const Sample* before = nullptr, const Sample* after = nullptr);
    void frame();
    static void BSX_MSABI hit(void*, const void*);
    static std::int32_t* BSX_MSABI death(void*, std::int32_t*, std::uint32_t,
        std::uint8_t, std::uint8_t, std::uint64_t, std::uint8_t);
    static std::int32_t* BSX_MSABI revive(void*, std::int32_t*, std::uint64_t);
    static CombatEvents* active_;
    Loader& loader_;
    bool enabled_;
    Support support_;
    EventIds ids_;
    decltype(&cdal_build_matched) matched_;
    std::array<Site, 3> sites_{};
    std::uintptr_t key_offset_{}, dead_offset_{};
    ReadAcquire acquire_{};
    std::atomic<std::uint64_t> generation_{1}, dropped_{0};
    std::atomic<std::uint32_t> frame_thread_{0};
    std::atomic_flag draining_ = ATOMIC_FLAG_INIT;
    std::mutex mutex_;
    std::array<Record, capacity> pending_{};
    std::array<ActorState, actor_capacity> actors_{};
    std::size_t count_{};
    std::uint64_t sequence_{}, transitions_{};
    std::uint64_t dropped_unlogged_{}, dropped_logged_ms_{}; // FRAME consumer only
    cdal::hooks::FunctionHook<HitFn> hit_;
    cdal::hooks::FunctionHook<DeathFn> death_;
    cdal::hooks::FunctionHook<ReviveFn> revive_;
};
}
#endif
