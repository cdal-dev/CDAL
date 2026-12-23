// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <bsx/bsx.h>
#include <bsx/world.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace bsx {

// One read of the game, before it is copied into the public structures.
struct WorldView {
    std::uint64_t sequence = 0;
    std::uintptr_t controlled = 0;
    std::uint32_t controlled_key = 0;
    std::uint32_t total_count = 0;
    std::vector<bsx_world_actor_v1> actors;  // the controlled actor first, when there is one

    // Only filled when the environment was asked for.
    bool has_cutscene = false, in_cutscene = false;
    bool has_in_safe_zone = false, in_safe_zone = false;
    bool has_in_town = false, in_town = false;
    bool has_in_battle = false, in_battle = false;
    bool has_weapon_out = false, weapon_out = false;
    bool has_in_cc_state = false, in_cc_state = false;
    bool has_weight_level = false;
    std::int32_t weight_level = 0;
    bool has_weather_mask = false;
    std::uint32_t weather_mask = 0;
    bool has_active_slot = false;
    std::uint32_t active_slot_key = 0, active_slot_occurrence = 0;
    std::uint8_t has_weather_ctrl = 0;
    std::uint32_t weather_override_count = 0;
    float weather_precipitation = 0.0f, weather_humidity = 0.0f, weather_cloudiness = 0.0f;
    float weather_wind_direction = 0.0f, weather_wind_speed = 0.0f;
};

// What the game's UI showed when BSX last looked. The UI hook writes it, any thread reads it.
struct UiWatch {
    std::atomic<bool> seen{false};
    std::atomic<bool> menu_open{false}, world_map_open{false}, main_menu_open{false};
    std::atomic<float> menu_time_scale{1.0f};
    std::atomic<std::uint32_t> active_control_count{0};
    std::atomic<bool> hud_known{false}, hud_hidden{false};

    void reset() noexcept {
        seen.store(false, std::memory_order_release);
        hud_known.store(false, std::memory_order_release);
    }
};

struct WorldBackend {
    // [BSX] WorldReads. Off: every read is refused, and nothing is hooked.
    bool enabled = true;
    // [BSX] WorldReady. Off: BSX never learns that a world is ready, so every read is refused.
    bool world_ready_events = true;
    // Returns "" when allowed, or a refusal reason (for example the unchecked build gate).
    std::function<std::string()> build_gate;
    // Resolves the layout and places the actor list hook. Returns "" or why it couldn't. Called once.
    std::function<std::string()> install;
    // Both run on the game thread. False with a reason when the game can't be read right now.
    std::function<bool(std::uint32_t max_actors, bool environment, WorldView& out, std::string& err)> snapshot;
    std::function<bool(std::uintptr_t actor, std::uint32_t stat_id, bsx_world_stat_v1& out, std::string& err)> read_stat;
    // The first thing between two points, on the game thread. False with a reason when the game can't be asked.
    std::function<bool(const float start[3], const float end[3], std::uint32_t layer, bsx_world_ray_hit_v1& out,
                       std::string& err)> raycast;
    // Places the UI hook that fills `watch`. Returns "" or why it couldn't. Called once, on the game thread.
    std::function<std::string(UiWatch& watch)> install_ui;
    // On the game thread, with a world ready and the actor list hook placed. False when it can't be read right now.
    std::function<bool(bool& in_cutscene)> cutscene;
    // The game's camera: asks for it to be watched, and says whether the photo mode camera is in use (any thread).
    std::function<void()> watch_camera;
    std::function<bool(bool& photo)> photo_mode;
    std::function<void(std::uint32_t event)> request_lifecycle_event;
    std::function<void(bsx_log_level, const std::string&)> log;
};

// BSX.World/1. BSX.asi owns the service and answers its reads. The queue_* commands need the server
// command code in BSX.Lua, so they go to the table BSX.Lua registers.
class WorldManager {
public:
    explicit WorldManager(WorldBackend backend = {});
    WorldManager(const WorldManager&) = delete;
    WorldManager& operator=(const WorldManager&) = delete;

    void set_backend(WorldBackend backend);
    bsx_world_service_v1* service() noexcept { return &service_; }

    // A consumer asked for the service: the next FRAME places the hook.
    void note_service_queried() noexcept { arm_requested_.store(true, std::memory_order_release); }

    // Called by Loader::send for every event.
    void on_event(std::uint32_t event, const void* data);

    // BSX.Lua's own BSX.World/1 table, used for the queue_* commands only.
    bsx_result set_command_provider(bsx_plugin* plugin, bsx_world_service_v1* provider);
    void on_plugin_stopped(bsx_plugin* plugin);

private:
    static std::uint32_t current_thread_id() noexcept;
    bool gate_read(std::string& reason, bool needs_actor_list = true);
    void on_frame_ui();
    bool ensure_installed(std::string& reason);
    void request_lifecycle_events_once();
    bsx_result snapshot_player_state(bsx_world_player_state_v1* out, char* err_out, std::size_t err_cap);
    bsx_result snapshot_actors(bsx_world_actor_v1* out, std::size_t capacity, std::size_t* out_count,
                               std::size_t* out_total, char* err_out, std::size_t err_cap);
    bsx_result snapshot_weather(bsx_world_weather_v1* out, char* err_out, std::size_t err_cap);
    bsx_result read_stat(std::uint64_t actor, std::uint32_t stat_id, bsx_world_stat_v1* out,
                         char* err_out, std::size_t err_cap);
    bsx_result raycast(const float start[3], const float end[3], std::uint32_t layer, bsx_world_ray_hit_v1* out,
                       char* err_out, std::size_t err_cap);
    bsx_result read_ui_state(bsx_world_ui_state_v1* out, char* err_out, std::size_t err_cap);
    // Calls one queue_* function of the provider, or says why there is none.
    template <class Member, class... Args>
    bsx_result forward(Member member, char* err_out, std::size_t err_cap, Args... args);

    WorldBackend backend_{};
    bsx_world_service_v1 service_{};

    std::mutex install_mutex_;
    std::atomic<bool> arm_requested_{false};
    std::atomic<bool> installed_{false};
    std::atomic<bool> install_failed_{false};
    std::atomic<bool> lifecycle_requested_{false};
    std::string install_error_;  // under install_mutex_

    std::atomic<std::uint32_t> game_thread_id_{0};
    std::atomic<bool> world_ready_{false};
    std::atomic<std::uint32_t> movie_depth_{0};
    std::atomic<bool> has_battle_{false}, in_battle_{false};

    // UI state. The hook is placed on the first FRAME after somebody asked, once.
    UiWatch ui_watch_{};
    std::atomic<bool> ui_wanted_{false}, ui_attempted_{false};
    std::mutex ui_error_mutex_;
    std::string ui_error_;
    std::atomic<bool> cutscene_known_{false}, in_cutscene_{false};

    std::mutex provider_mutex_;
    bsx_plugin* provider_plugin_ = nullptr;
    bsx_world_service_v1* provider_ = nullptr;
};

}  // namespace bsx
