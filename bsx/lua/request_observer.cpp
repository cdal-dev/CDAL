// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "request_observer.hpp"
#include <cstddef>

namespace bsx::lua {
bool guarded_read(std::uintptr_t, void*, std::size_t) noexcept;
thread_local RequestObservation* in_flight_request = nullptr;
const char* RequestObservation::failure(std::uint16_t expected) const noexcept {
    if (!sends) return "native builder did not send a packet";
    if (sends != 1) return "native builder sent multiple packets; outcome is uncertain";
    if (!readable) return "sender packet or queue result was unreadable; outcome is uncertain";
    if (packet != expected) return "native builder sent an unexpected packet; outcome is uncertain";
    if (status != 0) return "native sender refused the queue request";
    return nullptr;
}
std::int32_t* observe_send(SendPacket next, void* framework, std::int32_t* out,
                          std::uint32_t session, const std::uint8_t* packet,
                          std::uint16_t bytes, std::uint8_t flag, std::uint16_t selector) {
    auto* token = in_flight_request;
    if (!token) return next(framework, out, session, packet, bytes, flag, selector, 0);
    // Saturate at two: an arbitrary nested chain cannot wrap back to one send.
    if (token->sends < 2) ++token->sends;
    std::uint16_t id = 0;
    const bool header = bytes >= sizeof id && guarded_read(reinterpret_cast<std::uintptr_t>(packet), &id, sizeof id);
    auto* result = next(framework, out, session, packet, bytes, flag, selector, 0);
    std::int32_t status = -1;
    const bool written = result == out && guarded_read(reinterpret_cast<std::uintptr_t>(out), &status, sizeof status);
    token->packet = id;
    token->status = status;
    token->readable = token->readable && header && written;
    return result;
}
}
