// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "callback_guard.hpp"
#include <bsx/resource_provider.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace bsx::resources {
// Keep Windows faults in the existing plain SEH frame. The C++ catch is
// outside that frame. Do not construct RAII objects in the foreign call.
template <typename F> bool guard(F fn) noexcept {
    try {
        return !call_deferred([](void* f) { (*static_cast<F*>(f))(); }, &fn).code;
    } catch (...) {
        return false;
    }
}

// Lets the plugin the loader is loading right now register, and nobody else.
class LoadScope {
    bsx_plugin* previous_;
    const char* previous_name_;
public:
    LoadScope(bsx_plugin* owner, const char* name) noexcept;
    ~LoadScope();
    LoadScope(const LoadScope&) = delete;
    LoadScope& operator=(const LoadScope&) = delete;
};

void* service() noexcept;
void* report_service() noexcept;
void revoke(bsx_plugin* owner) noexcept;
// Plugin names from bsx.ini's ResourceOrder, weakest first. They beat every plugin it doesn't name.
void set_order(const std::string& names);
// Lines for bsx.log about refused registrations since the last call.
std::vector<std::string> take_notes();
// The order and the conflicts, for bsx.log. Empty when no plugin registered files.
std::vector<std::string> describe();

constexpr uint32_t capabilities = BSX_RES_CAP_REPLACE_EXISTING | BSX_RES_CAP_OFFSET_READ |
                                  BSX_RES_CAP_ADD_NEW_PATH | BSX_RES_CAP_ASYNC_READ | BSX_RES_CAP_ENUMERATE |
                                  BSX_RES_CAP_ATOMIC_GROUPS | BSX_RES_CAP_EARLY_LOAD_GUARANTEE;
constexpr size_t path_limit = 1024;

// Native adapter. Only resolved, checked contracts may publish a service.
const char* game_build() noexcept;
bool eligible() noexcept;
bool competing() noexcept;
bool install() noexcept;

struct Slot;  // one registered plugin
struct Table; // the published order of all of them

struct AsyncJob {
    volatile char* status;
    char initial;
    const std::atomic<uint64_t>* gate = nullptr; // set by Lease::read
    bool cancelled() const noexcept;
};

// Covers one request, up to and including close. It holds on to the plugin that serves the file,
// so a tagged transfer stays with that plugin even if the order changes after the lookup.
class Lease {
    std::shared_ptr<const Table> table_;
    Slot* slot_ = nullptr;
    bool enter(Slot& slot) noexcept;
public:
    Lease() noexcept;
    ~Lease();
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
    explicit operator bool() const noexcept { return table_ != nullptr; }
    // The mark a hit leaves in the game's file descriptor, and the way back from it.
    uint32_t cookie() const noexcept;
    bool claim(uint32_t cookie) noexcept;
    void accepted(std::string_view path, size_t bytes) const noexcept;
    bsx_resource_result stat(std::string_view path, bsx_resource_stat_v1& out) noexcept;
    void enumerate(std::string_view prefix, std::string_view filter, bool recursive,
                   bsx_resource_enum_cb_v1 emit, void* context) const noexcept;
    // Only after claim().
    bsx_resource_result read(std::string_view path, uint32_t length, uint32_t offset,
                             uint8_t* dst, uint32_t count, AsyncJob* job) noexcept;
};
} // namespace bsx::resources
