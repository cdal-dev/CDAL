// Internal to cdal.dll: hook call counts and timing (cdal_hook_stats_* in cdal/hooks.h).
// Contracts: docs/agents/MAINTAINER_NOTES.md ("Hook timing").
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace cdal::hookstats {

struct Probe;

// One way through a function hook that is timed: into the detour, or out of it through its original().
struct Leg {
    Probe* probe = nullptr;
    bool original = false;
    std::atomic<std::uintptr_t> target{0};
};

// The numbers of one hook, and the code that takes them. Never freed: a thread may be in that code, or
// about to add to the numbers, long after the hook is gone. The numbers have a cache line of their own,
// away from any code: the CPU throws decoded code away when something writes next to it.
struct alignas(64) Probe {
    std::atomic<std::uint64_t> calls{0};
    std::atomic<std::uint64_t> ticks{0};
    std::atomic<std::uint64_t> longest{0};
    alignas(64) std::uint64_t since = 0;  // now(), when counting began; under the hook mutex
    std::uint64_t until = 0;              // and when it ended; 0 while it runs
    bool timed = false;                   // the last mode that measured it also took its time
    // Function hooks: what the chain calls in place of the detour, and what original() leads to.
    void* count_entry = nullptr;     // counts, then jumps to the detour: the detour can't tell
    void* detour_entry = nullptr;    // times the detour; it returns to CDAL's code first
    void* original_entry = nullptr;  // times what the detour calls through original()
    Leg detour, original;
};

// A probe for a mid hook, or for a function hook with this detour. Null, with the reason in err, if there is
// no executable memory for it.
Probe* make_probe();
Probe* make_probe(void* detour, std::string& err);

// Around a mid hook's callback. frame is an address in the caller's stack frame, the same in both.
void begin_callback(Probe* p, const void* frame) noexcept;
void end_callback(const void* frame) noexcept;

// The processor's time stamp, and what it counts per nanosecond. The first call of ticks_per_ns takes 2 ms.
std::uint64_t now() noexcept;
double ticks_per_ns() noexcept;

// Whether an address is in the code every timed detour returns to, for crash and hang notes.
bool owns(std::uintptr_t code) noexcept;

}  // namespace cdal::hookstats
