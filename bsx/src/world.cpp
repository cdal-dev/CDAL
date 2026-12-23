// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace bsx {
namespace {

constexpr std::size_t kMaxActors = 256;
constexpr std::size_t kMaxCapacity = 4096;

void write_err(char* err_out, std::size_t err_cap, std::string_view msg) noexcept {
    if (!err_out || !err_cap) return;
    const std::size_t n = (std::min)(msg.size(), err_cap - 1);
    if (n) std::memcpy(err_out, msg.data(), n);
    err_out[n] = '\0';
}

bsx_result refuse(bsx_result code, char* err_out, std::size_t err_cap, std::string_view msg) noexcept {
    write_err(err_out, err_cap, msg);
    return code;
}

WorldManager* self(void* context) noexcept { return static_cast<WorldManager*>(context); }

}  // namespace

std::uint32_t WorldManager::current_thread_id() noexcept {
#if defined(_WIN32)
    return static_cast<std::uint32_t>(::GetCurrentThreadId());
#else
    return static_cast<std::uint32_t>(::syscall(SYS_gettid));
#endif
}

WorldManager::WorldManager(WorldBackend backend) : backend_(std::move(backend)) {
    service_.struct_size = sizeof(service_);
    service_.api_version = BSX_WORLD_VERSION;
    service_.context = this;
    service_.snapshot_player_state = [](void* ctx, bsx_world_player_state_v1* out, char* err, std::size_t cap) {
        return ctx ? self(ctx)->snapshot_player_state(out, err, cap) : BSX_E_ARGS;
    };
    service_.snapshot_actors = [](void* ctx, bsx_world_actor_v1* out, std::size_t capacity, std::size_t* count,
                                  std::size_t* total, char* err, std::size_t cap) {
        return ctx ? self(ctx)->snapshot_actors(out, capacity, count, total, err, cap) : BSX_E_ARGS;
    };
    service_.snapshot_weather = [](void* ctx, bsx_world_weather_v1* out, char* err, std::size_t cap) {
        return ctx ? self(ctx)->snapshot_weather(out, err, cap) : BSX_E_ARGS;
    };
    service_.read_stat = [](void* ctx, std::uint64_t actor, std::uint32_t stat_id, bsx_world_stat_v1* out,
                            char* err, std::size_t cap) {
        return ctx ? self(ctx)->read_stat(actor, stat_id, out, err, cap) : BSX_E_ARGS;
    };
    using S = bsx_world_service_v1;
    service_.queue_stat_add = [](void* ctx, std::uint32_t stat_id, std::int64_t delta, char* err, std::size_t cap) {
        return ctx ? self(ctx)->forward(&S::queue_stat_add, err, cap, stat_id, delta) : BSX_E_ARGS;
    };
    service_.queue_inventory_add = [](void* ctx, std::uint16_t row, std::int64_t count, char* err, std::size_t cap) {
        return ctx ? self(ctx)->forward(&S::queue_inventory_add, err, cap, row, count) : BSX_E_ARGS;
    };
    service_.queue_inventory_remove = [](void* ctx, std::uint16_t bucket, std::int16_t slot, std::int64_t count,
                                         char* err, std::size_t cap) {
        return ctx ? self(ctx)->forward(&S::queue_inventory_remove, err, cap, bucket, slot, count) : BSX_E_ARGS;
    };
    service_.queue_set_time = [](void* ctx, std::uint8_t hour, std::uint8_t minute, std::uint8_t second,
                                 std::uint8_t same_day, char* err, std::size_t cap) {
        return ctx ? self(ctx)->forward(&S::queue_set_time, err, cap, hour, minute, second, same_day) : BSX_E_ARGS;
    };
    service_.queue_set_weather = [](void* ctx, float precip, float humidity, float cloudiness, float wind_dir,
                                    float wind_speed, float rain, float snow, char* err, std::size_t cap) {
        return ctx ? self(ctx)->forward(&S::queue_set_weather, err, cap, precip, humidity, cloudiness, wind_dir,
                                        wind_speed, rain, snow)
                   : BSX_E_ARGS;
    };
    service_.queue_reset_weather = [](void* ctx, char* err, std::size_t cap) {
        return ctx ? self(ctx)->forward(&S::queue_reset_weather, err, cap) : BSX_E_ARGS;
    };
    service_.queue_teleport = [](void* ctx, float x, float y, float z, std::uint8_t has_yaw, float yaw_deg,
                                 char* err, std::size_t cap) {
        return ctx ? self(ctx)->forward(&S::queue_teleport, err, cap, x, y, z, has_yaw, yaw_deg) : BSX_E_ARGS;
    };
    service_.raycast = [](void* ctx, const float start[3], const float end[3], std::uint32_t layer,
                          bsx_world_ray_hit_v1* out, char* err, std::size_t cap) {
        return ctx ? self(ctx)->raycast(start, end, layer, out, err, cap) : BSX_E_ARGS;
    };
    service_.read_ui_state = [](void* ctx, bsx_world_ui_state_v1* out, char* err, std::size_t cap) {
        return ctx ? self(ctx)->read_ui_state(out, err, cap) : BSX_E_ARGS;
    };
}

void WorldManager::set_backend(WorldBackend backend) {
    std::lock_guard<std::mutex> lock(install_mutex_);
    backend_ = std::move(backend);
    installed_.store(false, std::memory_order_release);
    install_failed_.store(false, std::memory_order_release);
    install_error_.clear();
    ui_attempted_.store(false, std::memory_order_release);
    ui_watch_.reset();
    std::lock_guard<std::mutex> ui_lock(ui_error_mutex_);
    ui_error_.clear();
}

void WorldManager::request_lifecycle_events_once() {
    if (!backend_.request_lifecycle_event || lifecycle_requested_.exchange(true, std::memory_order_acq_rel)) return;
    for (const std::uint32_t event : {std::uint32_t{BSX_EVENT_FRAME}, std::uint32_t{BSX_EVENT_SAVE_LOAD},
             std::uint32_t{BSX_EVENT_LOAD_REQUEST}, std::uint32_t{BSX_EVENT_TITLE_SCREEN},
             std::uint32_t{BSX_EVENT_WORLD_READY}, std::uint32_t{BSX_EVENT_MOVIE},
             std::uint32_t{BSX_EVENT_MOVIE_AFTER}, std::uint32_t{BSX_EVENT_BATTLE_STATE},
             std::uint32_t{BSX_EVENT_BATTLE_STATE_AFTER}}) {
        try { backend_.request_lifecycle_event(event); } catch (...) {}
    }
}

// Places the hook on the game thread only, once. A failure stays until the game restarts.
bool WorldManager::ensure_installed(std::string& reason) {
    if (installed_.load(std::memory_order_acquire)) return true;
    std::lock_guard<std::mutex> lock(install_mutex_);
    if (installed_.load(std::memory_order_acquire)) return true;
    if (!install_failed_.load(std::memory_order_acquire)) {
        install_error_ = backend_.install ? backend_.install() : "this BSX can't read the game world";
        if (install_error_.empty()) {
            installed_.store(true, std::memory_order_release);
            return true;
        }
        install_failed_.store(true, std::memory_order_release);
        if (backend_.log) backend_.log(BSX_LOG_WARN, "BSX.World/1: reads are off: " + install_error_);
    }
    reason = install_error_;
    return false;
}

bool WorldManager::gate_read(std::string& reason, bool needs_actor_list) {
    if (!backend_.enabled) {
        reason = "BSX.World/1 reads are off: [BSX] WorldReads=0 in bsx.ini";
        return false;
    }
    if (!backend_.world_ready_events) {
        reason = "BSX.World/1 reads need [BSX] WorldReady=1 in bsx.ini";
        return false;
    }
    if (backend_.build_gate) {
        reason = backend_.build_gate();
        if (!reason.empty()) return false;
    }
    arm_requested_.store(true, std::memory_order_release);
    request_lifecycle_events_once();
    const std::uint32_t game_thread = game_thread_id_.load(std::memory_order_acquire);
    if (game_thread == 0 || current_thread_id() != game_thread) {
        reason = "BSX.World/1 reads require the game thread";
        return false;
    }
    if (!world_ready_.load(std::memory_order_acquire)) {
        reason = "world is not ready";
        return false;
    }
    return !needs_actor_list || ensure_installed(reason);
}

// Once per frame after somebody asked for the UI state: places the UI hook and keeps the cutscene flag fresh.
void WorldManager::on_frame_ui() {
    if (!ui_wanted_.load(std::memory_order_acquire)) return;
    if (backend_.build_gate && !backend_.build_gate().empty()) return;
    request_lifecycle_events_once();
    if (!ui_attempted_.exchange(true, std::memory_order_acq_rel)) {
        std::string error = backend_.install_ui ? backend_.install_ui(ui_watch_) : "this BSX can't read the game's UI";
        if (backend_.watch_camera) backend_.watch_camera();
        if (!error.empty()) {
            if (backend_.log) backend_.log(BSX_LOG_WARN, "BSX.World/1: the open menus can't be read: " + error);
            std::lock_guard<std::mutex> lock(ui_error_mutex_);
            ui_error_ = std::move(error);
        }
    }
    bool cutscene = false;
    std::string ignored;
    const bool known = backend_.enabled && backend_.world_ready_events && world_ready_.load(std::memory_order_acquire) &&
                       backend_.cutscene && ensure_installed(ignored) && backend_.cutscene(cutscene);
    in_cutscene_.store(cutscene, std::memory_order_relaxed);
    cutscene_known_.store(known, std::memory_order_release);
}

void WorldManager::on_event(std::uint32_t event, const void* data) {
    switch (event) {
    case BSX_EVENT_FRAME: {
        std::uint32_t unset = 0;
        game_thread_id_.compare_exchange_strong(unset, current_thread_id(), std::memory_order_acq_rel);
        on_frame_ui();
        if (!arm_requested_.load(std::memory_order_acquire) || installed_.load(std::memory_order_acquire) ||
            install_failed_.load(std::memory_order_acquire))
            return;
        // Before the world is ready, so the first read after WORLD_READY already has a list.
        if (!backend_.enabled || !backend_.world_ready_events ||
            (backend_.build_gate && !backend_.build_gate().empty())) {
            arm_requested_.store(false, std::memory_order_release);  // a read asks again and says why
            return;
        }
        request_lifecycle_events_once();
        std::string ignored;
        (void)ensure_installed(ignored);
        return;
    }
    case BSX_EVENT_WORLD_READY:
        world_ready_.store(true, std::memory_order_release);
        return;
    case BSX_EVENT_SAVE_LOAD:
        if (data) {
            const auto& load = *static_cast<const bsx_save_load_event*>(data);
            if (load.struct_size >= sizeof(load) && (load.flags & BSX_EVENT_FLAG_REPLAYED)) return;
        }
        [[fallthrough]];
    case BSX_EVENT_LOAD_REQUEST:
    case BSX_EVENT_TITLE_SCREEN:
        world_ready_.store(false, std::memory_order_release);
        movie_depth_.store(0, std::memory_order_relaxed);
        has_battle_.store(false, std::memory_order_relaxed);
        in_battle_.store(false, std::memory_order_relaxed);
        cutscene_known_.store(false, std::memory_order_release);
        ui_watch_.reset();
        return;
    case BSX_EVENT_MOVIE:
        movie_depth_.fetch_add(1, std::memory_order_relaxed);
        return;
    case BSX_EVENT_MOVIE_AFTER: {
        std::uint32_t depth = movie_depth_.load(std::memory_order_relaxed);
        while (depth > 0 && !movie_depth_.compare_exchange_weak(depth, depth - 1, std::memory_order_relaxed)) {}
        return;
    }
    case BSX_EVENT_BATTLE_STATE:
        if (data) {
            const auto& state = *static_cast<const bsx_battle_state_event*>(data);
            if (state.struct_size < sizeof(state)) return;
            in_battle_.store(state.in_battle != 0, std::memory_order_relaxed);
            has_battle_.store(true, std::memory_order_relaxed);
        }
        return;
    case BSX_EVENT_BATTLE_STATE_AFTER:
        if (data) {
            const auto& state = *static_cast<const bsx_battle_state_after_event*>(data);
            if (state.struct_size < sizeof(state)) return;
            in_battle_.store(state.in_battle != 0, std::memory_order_relaxed);
            has_battle_.store(true, std::memory_order_relaxed);
        }
        return;
    default:
        return;
    }
}

bsx_result WorldManager::snapshot_player_state(bsx_world_player_state_v1* out, char* err_out, std::size_t err_cap) {
    write_err(err_out, err_cap, {});
    if (!out || out->struct_size < sizeof(*out))
        return refuse(BSX_E_ARGS, err_out, err_cap, "invalid out pointer or struct_size");
    std::string reason;
    if (!gate_read(reason)) return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason);
    WorldView view;
    if (!backend_.snapshot || !backend_.snapshot(static_cast<std::uint32_t>(kMaxActors), true, view, reason))
        return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason.empty() ? "the game world can't be read" : reason);

    const std::uint32_t size = out->struct_size;
    *out = {};
    out->struct_size = size;
    out->world_ready = 1;
    out->in_movie = movie_depth_.load(std::memory_order_acquire) > 0;
    // The battle event when the game has sent one in this world, else the game's own test of the player.
    if (has_battle_.load(std::memory_order_acquire)) {
        out->has_battle = 1;
        out->in_battle = in_battle_.load(std::memory_order_acquire);
    } else {
        out->has_battle = view.has_in_battle;
        out->in_battle = view.in_battle;
    }
    out->has_cutscene = view.has_cutscene;
    out->in_cutscene = view.in_cutscene;
    out->has_in_safe_zone = view.has_in_safe_zone;
    out->in_safe_zone = view.in_safe_zone;
    out->has_in_town = view.has_in_town;
    out->in_town = view.in_town;
    out->has_weather_mask = view.has_weather_mask;
    out->weather_mask = view.weather_mask;
    out->has_active_slot = view.has_active_slot;
    out->active_slot_key = view.active_slot_key;
    out->active_slot_occurrence = view.active_slot_occurrence;
    out->controlled_key = view.controlled_key;
    out->controlled_actor = view.controlled;
    out->actor_total_count = view.total_count;
    out->sequence = view.sequence;
    for (const auto& actor : view.actors) {
        if (!actor.controlled) continue;
        out->has_controlled_dead = actor.has_dead;
        out->controlled_dead = actor.dead;
        out->has_character_row = actor.has_character_row;
        out->character_row = actor.character_row;
        out->has_faction = actor.has_faction;
        out->faction = actor.faction;
        out->has_position = actor.has_position;
        std::copy(std::begin(actor.position), std::end(actor.position), out->position);
        out->has_yaw = actor.has_yaw;
        out->yaw_deg = actor.yaw_deg;
        break;
    }
    return BSX_OK;
}

bsx_result WorldManager::snapshot_actors(bsx_world_actor_v1* out, std::size_t capacity, std::size_t* out_count,
                                         std::size_t* out_total, char* err_out, std::size_t err_cap) {
    write_err(err_out, err_cap, {});
    if (out_count) *out_count = 0;
    if (out_total) *out_total = 0;
    if (!out_count || (capacity > 0 && !out) || capacity > kMaxCapacity)
        return refuse(BSX_E_ARGS, err_out, err_cap, "invalid arguments or capacity");
    std::string reason;
    if (!gate_read(reason)) return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason);
    WorldView view;
    const auto limit = static_cast<std::uint32_t>(std::clamp<std::size_t>(capacity, 1, kMaxActors));
    if (!backend_.snapshot || !backend_.snapshot(limit, false, view, reason))
        return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason.empty() ? "the game world can't be read" : reason);
    const std::size_t n = (std::min)(capacity, view.actors.size());
    std::copy_n(view.actors.begin(), n, out);
    *out_count = n;
    if (out_total) *out_total = view.total_count;
    return BSX_OK;
}

bsx_result WorldManager::snapshot_weather(bsx_world_weather_v1* out, char* err_out, std::size_t err_cap) {
    write_err(err_out, err_cap, {});
    if (!out || out->struct_size < sizeof(*out))
        return refuse(BSX_E_ARGS, err_out, err_cap, "invalid out pointer or struct_size");
    std::string reason;
    if (!gate_read(reason)) return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason);
    WorldView view;
    if (!backend_.snapshot || !backend_.snapshot(1, true, view, reason))
        return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason.empty() ? "the game world can't be read" : reason);
    const std::uint32_t size = out->struct_size;
    *out = {};
    out->struct_size = size;
    out->has_weather_ctrl = view.has_weather_ctrl;
    out->has_weather_mask = view.has_weather_mask;
    out->override_count = view.weather_override_count;
    out->weather_mask = view.weather_mask;
    out->precipitation = view.weather_precipitation;
    out->humidity = view.weather_humidity;
    out->cloudiness = view.weather_cloudiness;
    out->wind_direction = view.weather_wind_direction;
    out->wind_speed = view.weather_wind_speed;
    return BSX_OK;
}

bsx_result WorldManager::read_stat(std::uint64_t actor, std::uint32_t stat_id, bsx_world_stat_v1* out,
                                   char* err_out, std::size_t err_cap) {
    write_err(err_out, err_cap, {});
    if (!out || out->struct_size < sizeof(*out) || stat_id >= 65535u)
        return refuse(BSX_E_ARGS, err_out, err_cap, "invalid arguments or struct_size");
    std::string reason;
    if (!gate_read(reason)) return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason);
    auto target = static_cast<std::uintptr_t>(actor);
    if (!target) {
        WorldView view;
        if (!backend_.snapshot || !backend_.snapshot(1, false, view, reason) || !view.controlled)
            return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason.empty() ? "controlled player unavailable" : reason);
        target = view.controlled;
    }
    bsx_world_stat_v1 stat{};
    if (!backend_.read_stat || !backend_.read_stat(target, stat_id, stat, reason))
        return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason.empty() ? "the stat can't be read" : reason);
    stat.struct_size = out->struct_size;
    *out = stat;
    return BSX_OK;
}

bsx_result WorldManager::raycast(const float start[3], const float end[3], std::uint32_t layer,
                                 bsx_world_ray_hit_v1* out, char* err_out, std::size_t err_cap) {
    write_err(err_out, err_cap, {});
    if (!start || !end || !out || out->struct_size < sizeof(*out))
        return refuse(BSX_E_ARGS, err_out, err_cap, "invalid start, end or out pointer, or struct_size");
    if (layer >= 0x200u) return refuse(BSX_E_ARGS, err_out, err_cap, "layer must be below 0x200");
    float square = 0.0f;
    for (int i = 0; i < 3; ++i) square += (end[i] - start[i]) * (end[i] - start[i]);
    const float length = std::sqrt(square);
    if (!std::isfinite(length) || length < 1e-4f || length > BSX_WORLD_RAY_MAX_LENGTH)
        return refuse(BSX_E_ARGS, err_out, err_cap, "start and end must be finite and 0.0001 to 1000 metres apart");
    std::string reason;
    if (!gate_read(reason, false)) return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason);
    bsx_world_ray_hit_v1 hit{};
    if (!backend_.raycast || !backend_.raycast(start, end, layer, hit, reason))
        return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason.empty() ? "the game's physics can't be asked" : reason);
    hit.struct_size = out->struct_size;
    *out = hit;
    return BSX_OK;
}

bsx_result WorldManager::read_ui_state(bsx_world_ui_state_v1* out, char* err_out, std::size_t err_cap) {
    write_err(err_out, err_cap, {});
    if (!out || out->struct_size < sizeof(*out))
        return refuse(BSX_E_ARGS, err_out, err_cap, "invalid out pointer or struct_size");
    if (backend_.build_gate) {
        const std::string reason = backend_.build_gate();
        if (!reason.empty()) return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, reason);
    }
    if (!ui_wanted_.exchange(true, std::memory_order_acq_rel)) request_lifecycle_events_once();
    {
        std::lock_guard<std::mutex> lock(ui_error_mutex_);
        if (!ui_error_.empty()) return refuse(BSX_E_UNAVAILABLE, err_out, err_cap, ui_error_);
    }
    const std::uint32_t size = out->struct_size;
    *out = {};
    out->struct_size = size;
    out->menu_time_scale = 1.0f;
    if (ui_watch_.seen.load(std::memory_order_acquire)) {
        out->has_ui = 1;
        out->menu_open = ui_watch_.menu_open.load(std::memory_order_relaxed);
        out->world_map_open = ui_watch_.world_map_open.load(std::memory_order_relaxed);
        out->main_menu_open = ui_watch_.main_menu_open.load(std::memory_order_relaxed);
        out->menu_time_scale = ui_watch_.menu_time_scale.load(std::memory_order_relaxed);
        out->active_control_count = ui_watch_.active_control_count.load(std::memory_order_relaxed);
    }
    if (ui_watch_.hud_known.load(std::memory_order_acquire)) {
        out->has_hud = 1;
        out->hud_hidden = ui_watch_.hud_hidden.load(std::memory_order_relaxed);
    }
    out->world_ready = world_ready_.load(std::memory_order_acquire);
    out->in_movie = movie_depth_.load(std::memory_order_acquire) > 0;
    if (cutscene_known_.load(std::memory_order_acquire)) {
        out->has_cutscene = 1;
        out->in_cutscene = in_cutscene_.load(std::memory_order_relaxed);
    }
    bool photo = false;
    if (backend_.photo_mode && backend_.photo_mode(photo)) {
        out->has_photo_mode = 1;
        out->photo_mode = photo;
    }
    return BSX_OK;
}

bsx_result WorldManager::set_command_provider(bsx_plugin* plugin, bsx_world_service_v1* provider) {
    // Only the commands are used, so the size of the table's first version is enough.
    if (!plugin || !provider || provider->struct_size < offsetof(bsx_world_service_v1, raycast) ||
        provider->api_version < 1)
        return BSX_E_ARGS;
    std::lock_guard<std::mutex> lock(provider_mutex_);
    if (provider_plugin_ && provider_plugin_ != plugin) return BSX_E_ARGS;
    provider_plugin_ = plugin;
    provider_ = provider;
    return BSX_OK;
}

void WorldManager::on_plugin_stopped(bsx_plugin* plugin) {
    std::lock_guard<std::mutex> lock(provider_mutex_);
    if (!plugin || provider_plugin_ != plugin) return;
    provider_plugin_ = nullptr;
    provider_ = nullptr;
}

template <class Member, class... Args>
bsx_result WorldManager::forward(Member member, char* err_out, std::size_t err_cap, Args... args) {
    write_err(err_out, err_cap, {});
    bsx_world_service_v1* provider = nullptr;
    {
        std::lock_guard<std::mutex> lock(provider_mutex_);
        provider = provider_;
    }
    if (!provider || !(provider->*member))
        return refuse(BSX_E_UNAVAILABLE, err_out, err_cap,
                      "BSX.World/1 commands need BSX.Lua with [Lua] ServerCommands=1");
    return (provider->*member)(provider->context, args..., err_out, err_cap);
}

}  // namespace bsx
