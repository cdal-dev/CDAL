// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstdint>

namespace bsx::lua {
// The last argument is storage: the game writes to that stack slot, so a caller has to leave room for it (PF-224).
using SendPacket = std::int32_t* (*)(void*, std::int32_t*, std::uint32_t,
                                    const std::uint8_t*, std::uint16_t, std::uint8_t, std::uint16_t,
                                    std::uint64_t reserved_scratch);
struct RequestObservation {
    unsigned sends = 0;
    std::uint16_t packet = 0;
    std::int32_t status = -1;
    bool readable = true;
    const char* failure(std::uint16_t expected) const noexcept;
};
// No script, Lua state, borrowed packet or result pointer survives a native call.
extern thread_local RequestObservation* in_flight_request;
std::int32_t* observe_send(SendPacket next, void* framework, std::int32_t* out,
                          std::uint32_t session, const std::uint8_t* packet,
                          std::uint16_t bytes, std::uint8_t flag, std::uint16_t selector);
}
