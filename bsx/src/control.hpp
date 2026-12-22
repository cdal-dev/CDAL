// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// BSX.Control/1 (bsx/control.h): who holds each control, and when a lease ends. The game side is in
// control_native.cpp, so this part runs in the tests without a game.
#pragma once

#include <bsx/control.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace bsx {

struct ControlBackend {
    // Why BSX may not touch the game on this build; "" when it may.
    std::function<std::string()> build_gate;
    // Places what applies the control. Called once per control, on the game thread. "" or the reason.
    std::function<std::string(std::uint32_t control)> install;
    // Switches a BSX event on. "" or the reason it is off.
    std::function<std::string(std::uint32_t event)> enable_event;
    std::function<void(bsx_log_level, const std::string&)> log;
    // A handle this loader gave out. Only then may the two below read it.
    std::function<bool(bsx_plugin*)> known_plugin;
    std::function<bool(bsx_plugin*)> allow_plugin;
    std::function<std::string(bsx_plugin*)> plugin_name;
};

class ControlManager {
public:
    explicit ControlManager(ControlBackend backend);
    ControlManager(const ControlManager&) = delete;
    ControlManager& operator=(const ControlManager&) = delete;

    // Before any mod can call in: BSX.asi adds the game side here.
    void set_game(std::function<std::string()> build_gate, std::function<std::string(std::uint32_t)> install);

    bsx_control_service_v1* service() noexcept { return &service_; }
    void on_event(std::uint32_t event, const void* data);        // Loader::send, before the subscribers
    void on_plugin_stopped(bsx_plugin* plugin, const char* why); // outside Loader::mutex_

    // What the game's speed is multiplied with now; 1 when BSX applies nothing. Takes no lock.
    float time_scale() const noexcept { return time_scale_.load(std::memory_order_acquire); }
    // Whether BSX stops the world, or the player's input, now. No lock either.
    bool paused() const noexcept { return paused_.load(std::memory_order_acquire); }
    bool input_blocked() const noexcept { return input_blocked_.load(std::memory_order_acquire); }

private:
    struct Lease {
        std::atomic<bsx_control_lease> id{0}; // written under mutex_
        bsx_plugin* plugin = nullptr;
        std::string owner;
        std::uint32_t flags = 0;
        float value = 0.0f;
    };
    enum class Hook { none, wanted, ready, failed };
    struct Control {
        Lease lease;
        std::atomic<Hook> hook{Hook::none};
        std::string hook_error; // under install_mutex_
    };
    static constexpr std::uint32_t kControls = BSX_CONTROL_HUD; // the IDs run from 1 to this one

    Control& at(std::uint32_t control) noexcept { return controls_[control - 1]; }
    Control* find_locked(bsx_control_lease id) noexcept;
    std::string prepare(std::uint32_t control);                       // "" when BSX can apply it now
    std::string install(std::uint32_t control);                       // game thread
    void end_locked(Lease& lease) noexcept;
    template <class Match> void end_all(const char* why, Match&& match);
    void apply_locked() noexcept;
    void log(bsx_log_level level, const std::string& text) const noexcept;
    void log_once(bsx_log_level level, const std::string& text);
    void watch_world();

    bsx_result acquire(bsx_plugin* owner, const char* label, std::uint32_t control, std::uint32_t flags, float value,
                       bsx_control_lease* out, std::string& err);
    bsx_result set_value(bsx_control_lease id, float value, std::string& err);
    bsx_result release(bsx_control_lease id);
    bsx_result get_owner(std::uint32_t control, bsx_control_owner_v1* out);

    ControlBackend backend_;
    bsx_control_service_v1 service_{};

    std::mutex install_mutex_; // never held together with mutex_
    std::atomic<std::thread::id> game_thread_{};
    std::atomic<bool> watching_{false};

    std::mutex mutex_; // leases; no callback runs under it except allow_plugin, which takes no lock
    std::array<Control, kControls> controls_{};
    bsx_control_lease next_ = 1;
    std::set<std::string> logged_;
    std::atomic<float> time_scale_{1.0f};
    std::atomic<bool> paused_{false}, input_blocked_{false};
};

}  // namespace bsx
