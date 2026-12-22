// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "control.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace bsx {
namespace {

constexpr float kMinScale = 0.05f, kMaxScale = 5.0f, kMaxSelfApplied = 1000.0f;

// How a control reads in bsx.log and in an error.
constexpr const char* kNames[]{"the game's speed", "the game's pause", "the player's input", "the game's HUD"};
const char* name_of(std::uint32_t control) { return kNames[control - 1]; }

bool known_control(std::uint32_t control) { return control >= BSX_CONTROL_TIME_SCALE && control <= BSX_CONTROL_HUD; }

// "" or why value can't be used. The comparisons also refuse a NaN.
std::string value_error(std::uint32_t control, std::uint32_t flags, float value) {
    if (flags & BSX_CONTROL_FLAG_SELF_APPLIED)
        return value >= 0.0f && value <= kMaxSelfApplied ? "" : "value must be 0 to 1000";
    if (control != BSX_CONTROL_TIME_SCALE) return value == 0.0f || value == 1.0f ? "" : "value must be 0 or 1";
    return value >= kMinScale && value <= kMaxScale ? "" : "value must be 0.05 to 5";
}

std::string owner_label(std::string name, const char* label) {
    if (label && *label) name += std::string(":") + label;
    for (char& c : name) if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    if (name.size() >= BSX_CONTROL_MAX_OWNER) {
        std::size_t n = BSX_CONTROL_MAX_OWNER - 1;
        while (n && (static_cast<unsigned char>(name[n]) & 0xC0) == 0x80) --n; // don't cut a UTF-8 character
        name.resize(n);
    }
    return name;
}

// A failure must never leave the C ABI as an exception (bad_alloc from a string).
template <class Fn>
bsx_result guarded(char* err_out, std::size_t err_cap, Fn&& fn) {
    if (err_out && err_cap) err_out[0] = '\0';
    std::string err;
    bsx_result result = BSX_E_UNAVAILABLE;
    try { result = fn(err); }
    catch (...) { try { err = "BSX ran out of memory"; } catch (...) {} }
    if (result != BSX_OK && err_out && err_cap) {
        const auto n = (std::min)(err.size(), err_cap - 1);
        std::memcpy(err_out, err.data(), n);
        err_out[n] = '\0';
    }
    return result;
}

ControlManager& self(void* context) { return *static_cast<ControlManager*>(context); }

}  // namespace

ControlManager::ControlManager(ControlBackend backend) : backend_(std::move(backend)) {
    service_.struct_size = sizeof service_;
    service_.api_version = BSX_CONTROL_VERSION;
    service_.context = this;
    service_.supports = [](void*, uint32_t control) -> uint8_t { return known_control(control) ? 1u : 0u; };
    service_.is_available = [](void* c, uint32_t control, char* err_out, size_t err_cap) -> uint8_t {
        return guarded(err_out, err_cap, [&](std::string& err) {
            err = known_control(control) ? self(c).prepare(control) : "this BSX doesn't know that control";
            return err.empty() ? BSX_OK : BSX_E_UNAVAILABLE;
        }) == BSX_OK ? 1u : 0u;
    };
    service_.acquire = [](void* c, bsx_plugin* owner, const char* label, uint32_t control, uint32_t flags, float value,
                          bsx_control_lease* out, char* err_out, size_t err_cap) {
        if (out) *out = 0;
        return guarded(err_out, err_cap, [&](std::string& err) {
            return self(c).acquire(owner, label, control, flags, value, out, err);
        });
    };
    service_.set_value = [](void* c, bsx_control_lease lease, float value, char* err_out, size_t err_cap) {
        return guarded(err_out, err_cap, [&](std::string& err) { return self(c).set_value(lease, value, err); });
    };
    service_.release = [](void* c, bsx_control_lease lease) {
        return guarded(nullptr, 0, [&](std::string&) { return self(c).release(lease); });
    };
    service_.is_active = [](void* c, bsx_control_lease lease) -> uint8_t {
        if (lease)
            for (const auto& control : self(c).controls_)
                if (control.lease.id.load(std::memory_order_acquire) == lease) return 1u;
        return 0u;
    };
    service_.get_owner = [](void* c, uint32_t control, bsx_control_owner_v1* out) {
        return guarded(nullptr, 0, [&](std::string&) { return self(c).get_owner(control, out); });
    };
}

void ControlManager::set_game(std::function<std::string()> build_gate,
                              std::function<std::string(std::uint32_t)> install) {
    std::lock_guard<std::mutex> lock(install_mutex_);
    backend_.build_gate = std::move(build_gate);
    backend_.install = std::move(install);
}

void ControlManager::log(bsx_log_level level, const std::string& text) const noexcept {
    try { if (backend_.log) backend_.log(level, "BSX.Control: " + text); } catch (...) {}
}

// A mod can take and give back a control many times a second; bsx.log says each thing once.
void ControlManager::log_once(bsx_log_level level, const std::string& text) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (logged_.size() >= 128 || !logged_.insert(text).second) return;
    }
    log(level, text);
}

void ControlManager::watch_world() {
    if (!backend_.enable_event || watching_.exchange(true)) return;
    constexpr std::uint32_t events[]{BSX_EVENT_SAVE_LOAD, BSX_EVENT_LOAD_REQUEST, BSX_EVENT_TITLE_SCREEN};
    for (const auto event : events)
        (void)backend_.enable_event(event); // the loader logs one that is off
}

std::string ControlManager::prepare(std::uint32_t control) {
    if (control == BSX_CONTROL_HUD) return "BSX can't hide the HUD itself; hide it and use BSX_CONTROL_FLAG_SELF_APPLIED";
    auto& hook = at(control).hook;
    if (hook.load(std::memory_order_acquire) == Hook::ready) return {};
    {
        std::lock_guard<std::mutex> lock(install_mutex_);
        if (hook.load() == Hook::failed) return at(control).hook_error;
        if (!backend_.install) return "this BSX can't change the game";
        if (backend_.build_gate) if (auto why = backend_.build_gate(); !why.empty()) return why;
    }
    if (backend_.enable_event)
        if (auto why = backend_.enable_event(BSX_EVENT_FRAME); !why.empty()) return why;
    // Only the game thread places the hook. A render thread waiting for it could hold up the game.
    if (game_thread_.load() == std::this_thread::get_id()) return install(control);
    auto none = Hook::none;
    hook.compare_exchange_strong(none, Hook::wanted);
    return "BSX places its hook on the next frame; try again then";
}

std::string ControlManager::install(std::uint32_t control) {
    auto& hook = at(control).hook;
    std::string why;
    {
        std::lock_guard<std::mutex> lock(install_mutex_);
        const auto state = hook.load();
        if (state == Hook::ready) return {};
        if (state == Hook::failed) return at(control).hook_error;
        why = backend_.install ? backend_.install(control) : "this BSX can't change the game";
        at(control).hook_error = why;
        hook.store(why.empty() ? Hook::ready : Hook::failed, std::memory_order_release);
    }
    if (!why.empty()) log(BSX_LOG_WARN, std::string(name_of(control)) + " can't be changed: " + why);
    return why;
}

void ControlManager::apply_locked() noexcept {
    const auto value = [this](std::uint32_t control, float none) {
        const auto& lease = at(control).lease;
        return lease.id.load() && !(lease.flags & BSX_CONTROL_FLAG_SELF_APPLIED) ? lease.value : none;
    };
    time_scale_.store(value(BSX_CONTROL_TIME_SCALE, 1.0f), std::memory_order_release);
    paused_.store(value(BSX_CONTROL_PAUSE, 0.0f) != 0.0f, std::memory_order_release);
    input_blocked_.store(value(BSX_CONTROL_INPUT, 0.0f) != 0.0f, std::memory_order_release);
}

ControlManager::Control* ControlManager::find_locked(bsx_control_lease id) noexcept {
    if (id) for (auto& control : controls_) if (control.lease.id.load() == id) return &control;
    return nullptr;
}

void ControlManager::end_locked(Lease& lease) noexcept {
    lease.id.store(0, std::memory_order_release);
    lease.plugin = nullptr;
    lease.owner.clear();
    lease.flags = 0;
    lease.value = 0.0f;
    apply_locked();
}

// Ends every lease that matches and says so in bsx.log.
template <class Match>
void ControlManager::end_all(const char* why, Match&& match) {
    std::array<std::string, kControls> owners;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (std::size_t i = 0; i < kControls; ++i) {
            auto& lease = controls_[i].lease;
            if (!lease.id.load() || !match(lease)) continue;
            owners[i].swap(lease.owner);
            end_locked(lease);
        }
    }
    for (std::uint32_t i = 0; i < kControls; ++i)
        if (!owners[i].empty()) log(BSX_LOG_INFO, owners[i] + " no longer controls " + name_of(i + 1) + ": " + why);
}

bsx_result ControlManager::acquire(bsx_plugin* owner, const char* label, std::uint32_t control, std::uint32_t flags,
                                   float value, bsx_control_lease* out, std::string& err) {
    if (!out) { err = "out_lease is NULL"; return BSX_E_ARGS; }
    if (!known_control(control)) { err = "this BSX doesn't know that control"; return BSX_E_ARGS; }
    if (flags & ~std::uint32_t{BSX_CONTROL_FLAG_SELF_APPLIED}) { err = "unknown flag"; return BSX_E_ARGS; }
    err = value_error(control, flags, value);
    if (!err.empty()) return BSX_E_ARGS;
    if (!owner || !backend_.known_plugin(owner)) {
        err = "owner must be bsx->self or a handle from BSX.Events/1";
        return BSX_E_ARGS;
    }
    const auto name = owner_label(backend_.plugin_name(owner), label);
    const std::string what = name_of(control);
    auto& lease = at(control).lease;
    const auto busy = [&](const std::string& holder) {
        err = what + " belongs to " + holder;
        log_once(BSX_LOG_WARN, name + " can't have " + what + ": it belongs to " + holder);
        return BSX_E_BUSY;
    };
    std::string holder;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (lease.id.load()) holder = lease.owner;
    }
    if (!holder.empty()) return busy(holder);
    if (!(flags & BSX_CONTROL_FLAG_SELF_APPLIED)) {
        err = prepare(control);
        if (!err.empty()) return BSX_E_UNAVAILABLE;
    }
    watch_world();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (lease.id.load()) holder = lease.owner;
        // Checked under the lock: on_plugin_stopped comes after callbacks_off, so it can't miss this lease.
        else if (!backend_.allow_plugin(owner)) {
            err = "the owner is switched off or disconnected";
            return BSX_E_ARGS;
        } else {
            lease.owner = name;
            lease.plugin = owner;
            lease.flags = flags;
            lease.value = value;
            *out = next_++;
            lease.id.store(*out, std::memory_order_release);
            apply_locked();
        }
    }
    if (!holder.empty()) return busy(holder);
    // The lease exists, so a failed log line must not look like a failed acquire.
    try { log_once(BSX_LOG_INFO, name + " controls " + what); } catch (...) {}
    return BSX_OK;
}

bsx_result ControlManager::set_value(bsx_control_lease id, float value, std::string& err) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* control = find_locked(id);
    if (!control) { err = "the lease has ended"; return BSX_E_NOT_FOUND; }
    err = value_error(static_cast<std::uint32_t>(control - controls_.data()) + 1, control->lease.flags, value);
    if (!err.empty()) return BSX_E_ARGS;
    control->lease.value = value;
    apply_locked();
    return BSX_OK;
}

bsx_result ControlManager::release(bsx_control_lease id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* control = find_locked(id);
    if (!control) return BSX_E_NOT_FOUND;
    end_locked(control->lease);
    return BSX_OK;
}

bsx_result ControlManager::get_owner(std::uint32_t control, bsx_control_owner_v1* out) {
    if (!known_control(control) || !out || out->struct_size < sizeof *out) return BSX_E_ARGS;
    const auto size = out->struct_size;
    *out = {};
    out->struct_size = size;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto& lease = at(control).lease;
    if (!lease.id.load()) return BSX_OK;
    out->active = 1;
    out->flags = lease.flags;
    out->value = lease.value;
    std::memcpy(out->owner, lease.owner.c_str(), lease.owner.size() + 1); // owner_label keeps it short enough
    return BSX_OK;
}

void ControlManager::on_event(std::uint32_t event, const void* data) {
    const char* why = nullptr;
    switch (event) {
        case BSX_EVENT_FRAME:
            game_thread_.store(std::this_thread::get_id());
            for (std::uint32_t control = 1; control <= kControls; ++control)
                if (at(control).hook.load(std::memory_order_acquire) == Hook::wanted) (void)install(control);
            return;
        case BSX_EVENT_SAVE_LOAD: {
            const auto* load = static_cast<const bsx_save_load_event*>(data);
            if (load && load->struct_size >= sizeof *load && (load->flags & BSX_EVENT_FLAG_REPLAYED)) return;
            why = "a save is loading";
            break;
        }
        case BSX_EVENT_LOAD_REQUEST: why = "the game is loading"; break;
        case BSX_EVENT_TITLE_SCREEN: why = "the title screen"; break;
        default: return;
    }
    end_all(why, [](const Lease&) { return true; });
}

void ControlManager::on_plugin_stopped(bsx_plugin* plugin, const char* why) {
    if (plugin) end_all(why ? why : "its mod stopped", [&](const Lease& lease) { return lease.plugin == plugin; });
}

}  // namespace bsx
