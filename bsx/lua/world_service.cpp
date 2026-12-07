// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "host_internal.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace bsx::lua {
namespace {
Runtime* runtime_from(void* ctx) noexcept {
    return static_cast<Runtime*>(ctx);
}

void write_err(char* err_out, size_t err_cap, std::string_view msg) noexcept {
    if (!err_out || !err_cap) return;
    const size_t n = (std::min)(msg.size(), err_cap - 1);
    if (n) std::memcpy(err_out, msg.data(), n);
    err_out[n] = 0;
}

void clear_err(char* err_out, size_t err_cap) noexcept {
    if (err_out && err_cap) err_out[0] = 0;
}

bool gate_snapshot(Runtime& r, bool need_stat, std::string& reason) noexcept {
    const bool has_fn = need_stat ? (r.requirements.snapshot_stat != nullptr)
                                  : (r.requirements.snapshot_world != nullptr);
    if (!r.limits.snapshot_provider || !has_fn) {
        reason = "BSX.World/1 snapshots require [Lua] SnapshotProvider=1";
        return false;
    }
    const uint32_t gt = r.game_thread_id.load(std::memory_order_acquire);
    if (gt == 0 || GetCurrentThreadId() != gt) {
        reason = "BSX.World/1 snapshot reads require the game thread";
        return false;
    }
    if (!r.world_ready.load(std::memory_order_acquire)) {
        reason = "world is not ready";
        return false;
    }
    if (r.requirements.install_snapshot && !r.snapshot_hook_ready) {
        reason = r.snapshot_hook_error.empty() ? "snapshot provider not installed" : r.snapshot_hook_error;
        return false;
    }
    return true;
}

bool gate_command(Runtime& r, std::string& reason) noexcept {
    if (!r.limits.server_commands) {
        reason = "BSX.World/1 server commands require [Lua] ServerCommands=1";
        return false;
    }
    const uint32_t gt = r.game_thread_id.load(std::memory_order_acquire);
    if (gt == 0 || GetCurrentThreadId() != gt) {
        reason = "BSX.World/1 server commands require the game thread";
        return false;
    }
    uint32_t matched = 0;
    try {
        matched = r.requirements.exact_build ? r.requirements.exact_build(r.requirements.user) : 0;
    } catch (...) {
        matched = 0;
    }
    if (!matched) {
        reason = "server commands require an exact game build match";
        return false;
    }
    if (!r.world_ready.load(std::memory_order_acquire)) {
        reason = "world is not ready";
        return false;
    }
    if (r.requirements.install_server_queue && !r.server_queue_ready) {
        reason = r.server_queue_error.empty() ? "server command queue not installed" : r.server_queue_error;
        return false;
    }
    return true;
}
} // namespace

void Runtime::init_world_service() {
    world_api.struct_size = sizeof(bsx_world_service_v1);
    world_api.api_version = 1;
    world_api.context = this;

    world_api.snapshot_player_state = [](void* ctx, bsx_world_player_state_v1* out,
                                         char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r || !out || out->struct_size < sizeof(*out)) {
            write_err(err_out, err_cap, "invalid out pointer or struct_size");
            return BSX_E_ARGS;
        }
        const uint32_t saved_size = out->struct_size;
        std::string reason;
        if (!gate_snapshot(*r, false, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        WorldSnapshot snap;
        if (!r->requirements.snapshot_world(r->requirements.user, 256, snap, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "snapshot_world failed" : reason);
            return BSX_E_UNAVAILABLE;
        }
        *out = {};
        out->struct_size = saved_size;
        out->world_ready = 1;
        out->in_movie = r->movie_depth.load(std::memory_order_acquire) > 0 ? 1 : 0;
        out->has_battle = r->has_battle.load(std::memory_order_acquire) ? 1 : 0;
        out->in_battle = r->in_battle.load(std::memory_order_acquire) ? 1 : 0;
        out->has_controlled_dead = snap.has_controlled_dead ? 1 : 0;
        out->controlled_dead = snap.controlled_dead ? 1 : 0;
        out->has_cutscene = snap.has_cutscene ? 1 : 0;
        out->in_cutscene = snap.in_cutscene ? 1 : 0;
        out->has_in_safe_zone = snap.has_in_safe_zone ? 1 : 0;
        out->in_safe_zone = snap.in_safe_zone ? 1 : 0;
        out->has_in_town = snap.has_in_town ? 1 : 0;
        out->in_town = snap.in_town ? 1 : 0;
        out->has_character_row = snap.has_controlled_character_row ? 1 : 0;
        out->character_row = snap.controlled_character_row;
        out->has_faction = snap.has_controlled_faction ? 1 : 0;
        out->faction = static_cast<int32_t>(snap.controlled_faction);
        out->has_weather_mask = snap.has_weather_mask ? 1 : 0;
        out->weather_mask = snap.weather_mask;
        out->has_active_slot = snap.has_active_slot ? 1 : 0;
        out->active_slot_key = snap.active_slot_key;
        out->active_slot_occurrence = snap.active_slot_occurrence;
        out->controlled_key = snap.controlled_key;
        out->controlled_actor = static_cast<uint64_t>(snap.controlled);
        out->actor_total_count = snap.total_count;
        out->sequence = snap.sequence;
        for (const auto& a : snap.actors) {
            if (a.controlled) {
                if (a.has_position) {
                    out->has_position = 1;
                    out->position[0] = a.position[0];
                    out->position[1] = a.position[1];
                    out->position[2] = a.position[2];
                }
                if (a.has_yaw) {
                    out->has_yaw = 1;
                    out->yaw_deg = a.yaw_deg;
                }
                break;
            }
        }
        return BSX_OK;
    };

    world_api.snapshot_actors = [](void* ctx, bsx_world_actor_v1* out, size_t capacity,
                                   size_t* out_count, size_t* out_total,
                                   char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        if (out_count) *out_count = 0;
        if (out_total) *out_total = 0;
        auto* r = runtime_from(ctx);
        if (!r || !out_count || (capacity > 0 && !out) || capacity > 4096) {
            write_err(err_out, err_cap, "invalid arguments or capacity");
            return BSX_E_ARGS;
        }
        std::string reason;
        if (!gate_snapshot(*r, false, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        const uint32_t req_cap = static_cast<uint32_t>((std::max)(size_t{1}, (std::min)(capacity, size_t{256})));
        WorldSnapshot snap;
        const auto snap_fn = r->requirements.snapshot_world_actors
            ? r->requirements.snapshot_world_actors
            : r->requirements.snapshot_world;
        if (!snap_fn(r->requirements.user, req_cap, snap, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "snapshot_world failed" : reason);
            return BSX_E_UNAVAILABLE;
        }
        const size_t n = (std::min)(capacity, snap.actors.size());
        for (size_t i = 0; i < n; ++i) {
            const auto& s = snap.actors[i];
            bsx_world_actor_v1 d{};
            d.struct_size = sizeof(d);
            d.key = s.key;
            d.actor = static_cast<uint64_t>(s.address);
            d.controlled = s.controlled ? 1 : 0;
            d.kind = static_cast<uint8_t>(s.kind == 1 ? BSX_WORLD_ACTOR_NORMAL : (s.kind == 2 ? BSX_WORLD_ACTOR_CHILD : BSX_WORLD_ACTOR_OTHER));
            d.has_dead = s.has_dead ? 1 : 0;
            d.dead = s.dead ? 1 : 0;
            d.has_position = s.has_position ? 1 : 0;
            d.position[0] = s.position[0];
            d.position[1] = s.position[1];
            d.position[2] = s.position[2];
            d.has_yaw = s.has_yaw ? 1 : 0;
            d.yaw_deg = s.yaw_deg;
            d.has_character_row = s.has_character_row ? 1 : 0;
            d.character_row = s.character_row;
            d.has_faction = s.has_faction ? 1 : 0;
            d.faction = static_cast<int32_t>(s.faction);
            out[i] = d;
        }
        *out_count = n;
        if (out_total) *out_total = snap.total_count;
        return BSX_OK;
    };

    world_api.snapshot_weather = [](void* ctx, bsx_world_weather_v1* out,
                                    char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r || !out || out->struct_size < sizeof(*out)) {
            write_err(err_out, err_cap, "invalid out pointer or struct_size");
            return BSX_E_ARGS;
        }
        const uint32_t saved_size = out->struct_size;
        std::string reason;
        if (!gate_snapshot(*r, false, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        WorldSnapshot snap;
        if (!r->requirements.snapshot_world(r->requirements.user, 16, snap, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "snapshot_world failed" : reason);
            return BSX_E_UNAVAILABLE;
        }
        *out = {};
        out->struct_size = saved_size;
        out->has_weather_ctrl = snap.has_weather_ctrl ? 1 : 0;
        out->has_weather_mask = snap.has_weather_mask ? 1 : 0;
        out->override_count = snap.weather_override_count;
        out->weather_mask = snap.weather_mask;
        out->precipitation = snap.weather_precipitation;
        out->humidity = snap.weather_humidity;
        out->cloudiness = snap.weather_cloudiness;
        out->wind_direction = snap.weather_wind_direction;
        out->wind_speed = snap.weather_wind_speed;
        return BSX_OK;
    };

    world_api.read_stat = [](void* ctx, uint64_t actor, uint32_t stat_id,
                             bsx_world_stat_v1* out, char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r || !out || out->struct_size < sizeof(*out) || stat_id >= 65535u) {
            write_err(err_out, err_cap, "invalid arguments or struct_size");
            return BSX_E_ARGS;
        }
        const uint32_t saved_size = out->struct_size;
        std::string reason;
        if (!gate_snapshot(*r, true, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        std::uintptr_t target_actor = static_cast<std::uintptr_t>(actor);
        if (target_actor == 0) {
            if (!r->requirements.snapshot_world) {
                write_err(err_out, err_cap, "snapshot_world unavailable");
                return BSX_E_UNAVAILABLE;
            }
            WorldSnapshot snap;
            const auto snap_fn = r->requirements.snapshot_world_actors
                ? r->requirements.snapshot_world_actors
                : r->requirements.snapshot_world;
            if (!snap_fn(r->requirements.user, 1, snap, reason) || !snap.controlled) {
                write_err(err_out, err_cap, reason.empty() ? "controlled player unavailable" : reason);
                return BSX_E_UNAVAILABLE;
            }
            target_actor = snap.controlled;
        }
        StatSnapshot st;
        if (!r->requirements.snapshot_stat(r->requirements.user, target_actor, stat_id, st, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "snapshot_stat failed" : reason);
            return BSX_E_UNAVAILABLE;
        }
        *out = {};
        out->struct_size = saved_size;
        out->stat_id = st.stat_id;
        out->current = st.current;
        out->stored = st.stored;
        out->base_max = st.base_max;
        out->override_max = st.override_max;
        out->max = st.max;
        out->remainder = st.remainder;
        return BSX_OK;
    };

    world_api.queue_stat_add = [](void* ctx, uint32_t stat_id, int64_t delta,
                                  char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r || stat_id >= 65535u || delta == 0 || delta < -1000000LL || delta > 1000000LL) {
            write_err(err_out, err_cap, "stat_id must be 0..65534 and delta nonzero in -1000000..1000000");
            return BSX_E_ARGS;
        }
        std::string reason;
        if (!gate_command(*r, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_stat_add) {
            write_err(err_out, err_cap, "server stat queue unavailable");
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_stat_add(r->requirements.user, stat_id, delta, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "failed to queue server stat command" : reason);
            return BSX_E_UNAVAILABLE;
        }
        return BSX_OK;
    };

    world_api.queue_inventory_add = [](void* ctx, uint16_t item_row, int64_t count,
                                       char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r || item_row >= 65535u || count < 1 || count > 10000000) {
            write_err(err_out, err_cap, "item_row must be 0..65534 and count in 1..10000000");
            return BSX_E_ARGS;
        }
        std::string reason;
        if (!gate_command(*r, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_inventory_add) {
            write_err(err_out, err_cap, "server inventory queue unavailable");
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_inventory_add(r->requirements.user, item_row, count, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "failed to queue server inventory add" : reason);
            return BSX_E_UNAVAILABLE;
        }
        return BSX_OK;
    };

    world_api.queue_inventory_remove = [](void* ctx, uint16_t bucket, int16_t slot, int64_t count,
                                          char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r || bucket >= 65535u || slot < 0 || count < 1 || count > 10000000) {
            write_err(err_out, err_cap, "invalid bucket/slot or count not in 1..10000000");
            return BSX_E_ARGS;
        }
        std::string reason;
        if (!gate_command(*r, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_inventory_remove) {
            write_err(err_out, err_cap, "server inventory queue unavailable");
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_inventory_remove(r->requirements.user, bucket, slot, count, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "failed to queue server inventory remove" : reason);
            return BSX_E_UNAVAILABLE;
        }
        return BSX_OK;
    };

    world_api.queue_set_time = [](void* ctx, uint8_t hour, uint8_t minute, uint8_t second,
                                  uint8_t same_day, char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r || hour > 23 || minute > 59 || second > 59) {
            write_err(err_out, err_cap, "time out of range (hour 0..23, minute/second 0..59)");
            return BSX_E_ARGS;
        }
        std::string reason;
        if (!gate_command(*r, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_set_time) {
            write_err(err_out, err_cap, "server time command unavailable");
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_set_time(r->requirements.user, hour, minute, second, same_day != 0, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "failed to queue set_time" : reason);
            return BSX_E_UNAVAILABLE;
        }
        return BSX_OK;
    };

    world_api.queue_set_weather = [](void* ctx, float precip, float humidity, float cloudiness,
                                     float wind_dir, float wind_speed, float rain, float snow,
                                     char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r ||
            !std::isfinite(precip) || precip < 0.0f || precip > 1000.0f ||
            !std::isfinite(humidity) || humidity < 0.0f || humidity > 1000.0f ||
            !std::isfinite(cloudiness) || cloudiness < 0.0f || cloudiness > 1000.0f ||
            !std::isfinite(wind_dir) || wind_dir < 0.0f || wind_dir > 360.0f ||
            !std::isfinite(wind_speed) || wind_speed < 0.0f || wind_speed > 1000.0f ||
            !std::isfinite(rain) || rain < 0.0f || rain > 10.0f ||
            !std::isfinite(snow) || snow < 0.0f || snow > 10.0f) {
            write_err(err_out, err_cap, "weather parameters must be finite and within range");
            return BSX_E_ARGS;
        }
        std::string reason;
        if (!gate_command(*r, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_set_weather) {
            write_err(err_out, err_cap, "server weather command unavailable");
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_set_weather(r->requirements.user, precip, humidity, cloudiness,
                                               wind_dir, wind_speed, rain, snow, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "failed to queue set_weather" : reason);
            return BSX_E_UNAVAILABLE;
        }
        return BSX_OK;
    };

    world_api.queue_reset_weather = [](void* ctx, char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r) {
            write_err(err_out, err_cap, "invalid context");
            return BSX_E_ARGS;
        }
        std::string reason;
        if (!gate_command(*r, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_reset_weather) {
            write_err(err_out, err_cap, "server weather command unavailable");
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_reset_weather(r->requirements.user, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "failed to queue reset_weather" : reason);
            return BSX_E_UNAVAILABLE;
        }
        return BSX_OK;
    };

    world_api.queue_teleport = [](void* ctx, float x, float y, float z,
                                  uint8_t has_yaw, float yaw_deg, char* err_out, size_t err_cap) -> bsx_result {
        clear_err(err_out, err_cap);
        auto* r = runtime_from(ctx);
        if (!r || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
            std::abs(x) > 1e7f || std::abs(y) > 1e7f || std::abs(z) > 1e7f ||
            (has_yaw && (!std::isfinite(yaw_deg) || std::abs(yaw_deg) > 3600.0f))) {
            write_err(err_out, err_cap, "teleport coordinates/yaw out of range");
            return BSX_E_ARGS;
        }
        std::string reason;
        if (!gate_command(*r, reason)) {
            write_err(err_out, err_cap, reason);
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_teleport) {
            write_err(err_out, err_cap, "server teleport command unavailable");
            return BSX_E_UNAVAILABLE;
        }
        if (!r->requirements.queue_teleport(r->requirements.user, x, y, z, has_yaw != 0, yaw_deg, false, reason)) {
            write_err(err_out, err_cap, reason.empty() ? "failed to queue teleport" : reason);
            return BSX_E_UNAVAILABLE;
        }
        return BSX_OK;
    };
}
} // namespace bsx::lua
