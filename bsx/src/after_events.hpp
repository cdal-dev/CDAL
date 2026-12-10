// Typed after-call observations, independent of all API-2 hooks and completion state.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "game_events.hpp"
#if defined(CDAL_HAS_HOOKS)
#include <cdal/hooks.hpp>

namespace bsx {
// Windows x64 ABI, also explicit on non-Windows hosts that run the fake-site tests.
using SaveAfterFn = std::uint32_t* (BSX_MSABI *)(void*, std::uint32_t*, const std::uint64_t*, std::uint32_t);
using EquipAfterFn = std::int32_t* (BSX_MSABI *)(void*, std::int32_t*, std::uint16_t, std::uint16_t, std::uint16_t);
using UnequipAfterFn = std::int32_t* (BSX_MSABI *)(void*, std::int32_t*, std::uint16_t);
using QueueAfterFn = void (BSX_MSABI *)(void*, const void*);
using QueueOutAfterFn = std::uint32_t* (BSX_MSABI *)(void*, std::uint32_t*, const void*);
using SwapAfterFn = std::int32_t* (BSX_MSABI *)(void*, std::int32_t*, std::uint16_t, std::uint16_t);
using UseAfterFn = std::int32_t* (BSX_MSABI *)(void*, std::int32_t*, void*, std::uint16_t,
    std::uint16_t, std::uint64_t, std::uint16_t, void*);
using MovieAfterFn = bool (BSX_MSABI *)(void*, const char*);
using BattleAfterFn = void (BSX_MSABI *)(void*, std::uint8_t);

class AfterEvents {
public:
    // One active instance. Production retains it and its hooks for the process lifetime,
    // as with request events. Tests destroy it only after all native callers have joined.
    AfterEvents(Loader& loader, EventIds ids = {}, decltype(&cdal_build_matched) matched = cdal_build_matched);
    ~AfterEvents();
    std::string enable(std::uint32_t event); // serialized by Loader's install mutex
private:
    bool receiver(std::uint32_t event, const void* object, bool equipment = false);
    void fail(std::uint32_t event, const char* why);
    template<class Event, class Result> void result(std::uint32_t event, Event& payload, Result* native);
    template<class Call> auto observe_queue(void* object, const void* request, Call&& call);
    static std::uint32_t* BSX_MSABI save(void*, std::uint32_t*, const std::uint64_t*, std::uint32_t);
    static std::int32_t* BSX_MSABI equip(void*, std::int32_t*, std::uint16_t, std::uint16_t, std::uint16_t);
    static std::int32_t* BSX_MSABI unequip(void*, std::int32_t*, std::uint16_t);
    static void BSX_MSABI queue(void*, const void*);
    static std::uint32_t* BSX_MSABI queue_out(void*, std::uint32_t*, const void*);
    static std::int32_t* BSX_MSABI swap(void*, std::int32_t*, std::uint16_t, std::uint16_t);
    static std::int32_t* BSX_MSABI use(void*, std::int32_t*, void*, std::uint16_t,
        std::uint16_t, std::uint64_t, std::uint16_t, void*);
    static bool BSX_MSABI movie(void*, const char*);
    static void BSX_MSABI battle(void*, std::uint8_t);
    static AfterEvents* active_;
    Loader& loader_;
    EventIds ids_;
    decltype(&cdal_build_matched) matched_;
    struct Site {
        bool tried{};
        std::string error;
        std::uintptr_t vtable{};
        ReceiverCheck receivers;
    };
    std::array<Site, 8> sites_{};
    std::uintptr_t request_stage_{}, manager_stage_{};
    cdal::hooks::FunctionHook<SaveAfterFn> save_;
    cdal::hooks::FunctionHook<EquipAfterFn> equip_;
    cdal::hooks::FunctionHook<UnequipAfterFn> unequip_;
    cdal::hooks::FunctionHook<QueueAfterFn> queue_;
    cdal::hooks::FunctionHook<QueueOutAfterFn> queue_out_;
    cdal::hooks::FunctionHook<SwapAfterFn> swap_;
    cdal::hooks::FunctionHook<UseAfterFn> use_;
    cdal::hooks::FunctionHook<MovieAfterFn> movie_;
    cdal::hooks::FunctionHook<BattleAfterFn> battle_;
};
}
#endif

namespace bsx { std::string enable_after_event(std::uint32_t event, Loader& loader); }
