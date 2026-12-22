// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <algorithm>
#include <mutex>
#include <vector>
#if defined(_MSC_VER)
#include <intrin.h>
#define BSX_OVERLAY_CALLER() _ReturnAddress()
#else
#define BSX_OVERLAY_CALLER() __builtin_return_address(0)
#endif

namespace bsx::overlay {
// Who runs a mod's button or page callback. A plugin's callback is deferred as that plugin's
// own call, so a fault or exception in it switches that plugin off and not the overlay. A
// standalone .asi has no plugin (owner null): the overlay runs the call itself, guarded.
struct CallbackHost {
    void* user = nullptr;
    // The plugin that owns this code address, or null. Never called under a store's lock.
    void* (*owner_of)(void* user, const void* address) noexcept = nullptr;
    // Asks for one dispatch_pending(owner) on FRAME. False: refused, ask again later.
    bool (*defer)(void* user, void* owner) noexcept = nullptr;
    // Runs a call no plugin owns. False: it faulted or threw, and that is logged under label.
    bool (*guard)(void* user, const char* label, void (*fn)(void*), void* call) noexcept = nullptr;
};

template <class Fn> const void* code_address(Fn* fn) noexcept { return reinterpret_cast<const void*>(fn); }

// The owners that already have a dispatch on its way. All methods are thread-safe.
class DispatchRequests {
public:
    void ask(const CallbackHost& host, const std::vector<void*>& owners) {
        if (!host.defer) return;
        for (void* owner : owners) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (std::find(asked_.begin(), asked_.end(), owner) != asked_.end()) continue;
                asked_.push_back(owner);
            }
            if (!host.defer(host.user, owner)) done(owner); // the next FRAME asks again
        }
    }
    void done(void* owner) {
        std::lock_guard<std::mutex> lock(mutex_);
        asked_.erase(std::remove(asked_.begin(), asked_.end(), owner), asked_.end());
    }
    void all_done() {
        std::lock_guard<std::mutex> lock(mutex_);
        asked_.clear();
    }

private:
    std::mutex mutex_;
    std::vector<void*> asked_;
};
} // namespace bsx::overlay
