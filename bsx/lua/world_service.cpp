// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "host_internal.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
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

bsx_result reads_moved(char* err_out, size_t err_cap) noexcept {
    write_err(err_out, err_cap, "BSX.World/1 reads need the BSX.asi from the same release as this BSX.Lua");
    return BSX_E_UNAVAILABLE;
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

#include "companion_service.inc"

void Runtime::init_world_service() {
    companions_api = make_companions_api(this);
    companions_v2_api = make_companions_v2_api(this);
    companions_v3_api = make_companions_v3_api(this);
    // The first version of the table: its commands are all BSX.Lua has. raycast and read_ui_state are BSX.asi's own.
    world_api.struct_size = offsetof(bsx_world_service_v1, raycast);
    world_api.api_version = 1;
    world_api.context = this;

    // BSX.asi answers the reads itself and only forwards queue_* here. A BSX.asi from before that hands this
    // table to plugins as it is, so the read functions stay callable and say what to do.
    world_api.snapshot_player_state = [](void*, bsx_world_player_state_v1*, char* err_out, size_t err_cap) {
        return reads_moved(err_out, err_cap);
    };
    world_api.snapshot_actors = [](void*, bsx_world_actor_v1*, size_t, size_t* out_count, size_t* out_total,
                                   char* err_out, size_t err_cap) {
        if (out_count) *out_count = 0;
        if (out_total) *out_total = 0;
        return reads_moved(err_out, err_cap);
    };
    world_api.snapshot_weather = [](void*, bsx_world_weather_v1*, char* err_out, size_t err_cap) {
        return reads_moved(err_out, err_cap);
    };
    world_api.read_stat = [](void*, uint64_t, uint32_t, bsx_world_stat_v1*, char* err_out, size_t err_cap) {
        return reads_moved(err_out, err_cap);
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
