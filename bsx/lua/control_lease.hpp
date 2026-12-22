// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// BSX Lua's side of BSX.Control/1. Scripts share one lease: Lua sorts out its own scripts, and the
// lease keeps Lua and native mods apart. Lua changes the game itself, so BSX only records it.
#pragma once

#include <bsx/control.h>

#include <atomic>
#include <mutex>
#include <string>

namespace bsx::lua {

class ControlLease {
public:
    explicit ControlLease(std::uint32_t control) noexcept : control_(control) {}

    // service may be null (a BSX without BSX.Control/1): then nothing is shared and Lua works alone.
    void bind(const bsx_control_service_v1* service, bsx_plugin* self) {
        release();
        std::lock_guard<std::mutex> lock(mutex_);
        const bool usable = self && service && service->struct_size >= sizeof *service &&
                            service->api_version >= BSX_CONTROL_VERSION && service->supports(service->context, control_);
        self_ = self;
        service_.store(usable ? service : nullptr, std::memory_order_release);
    }

    // Before a script's value takes effect. False, with the owner's name, when another mod has the control.
    bool hold(float value, std::string& error) {
        std::lock_guard<std::mutex> lock(mutex_);
        value_ = value;
        skip_ = 0;
        const auto* service = service_.load(std::memory_order_acquire);
        if (!service) return true;
        if (service->set_value(service->context, lease_.load(), value, nullptr, 0) == BSX_OK) return true;
        char err[160]{};
        if (take(*service, err, sizeof err)) return true;
        error = err;
        return false;
    }

    // Every frame while a script's value is set: whether Lua may still apply it. A load ends the lease,
    // so this takes it back, and tries again now and then when another mod was first.
    bool keep() noexcept {
        const auto* service = service_.load(std::memory_order_acquire);
        if (!service || service->is_active(service->context, lease_.load(std::memory_order_acquire))) return true;
        std::lock_guard<std::mutex> lock(mutex_);
        if (skip_) { --skip_; return false; }
        skip_ = 60;
        if (!take(*service, nullptr, 0)) return false;
        skip_ = 0;
        return true;
    }

    void release() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto* service = service_.load(std::memory_order_acquire);
        const auto lease = lease_.exchange(0);
        if (service && lease) (void)service->release(service->context, lease);
    }

private:
    bool take(const bsx_control_service_v1& service, char* err, std::size_t cap) noexcept {
        bsx_control_lease lease = 0;
        const bool ok = service.acquire(service.context, self_, nullptr, control_, BSX_CONTROL_FLAG_SELF_APPLIED, value_,
                                        &lease, err, cap) == BSX_OK;
        lease_.store(lease, std::memory_order_release);
        return ok;
    }

    const std::uint32_t control_;
    std::atomic<const bsx_control_service_v1*> service_{nullptr};
    std::atomic<bsx_control_lease> lease_{0};
    std::mutex mutex_; // the fields below, and taking or giving back the lease
    bsx_plugin* self_ = nullptr;
    float value_ = 1.0f;
    unsigned skip_ = 0;
};

}  // namespace bsx::lua
