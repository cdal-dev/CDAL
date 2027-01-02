// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "camera.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace bsx {
namespace {

constexpr std::uint32_t kKnownAcquireFlags =
    BSX_CAMERA_FLAG_SUPPRESS_ROTATION |
    BSX_CAMERA_FLAG_SUPPRESS_INPUT |
    BSX_CAMERA_FLAG_FREE_CAM_CONTROLS;

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;

thread_local bool t_compose_wrote_mat = false;
thread_local float t_compose_mat[16]{};
thread_local bool t_compose_wrote_pose = false;  // a pose was written since the compose call began

void write_err(char* err_out, std::size_t err_cap, std::string_view msg) noexcept {
    if (!err_out || !err_cap) return;
    const std::size_t n = (std::min)(msg.size(), err_cap - 1);
    if (n) std::memcpy(err_out, msg.data(), n);
    err_out[n] = '\0';
}

void clear_err(char* err_out, std::size_t err_cap) noexcept {
    if (err_out && err_cap) err_out[0] = '\0';
}

bool finite3(const float v[3]) noexcept {
    return v && std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

bool normalize3_strict(const float in[3], float out[3]) noexcept {
    if (!finite3(in)) return false;
    const double lsq = static_cast<double>(in[0]) * in[0] +
                       static_cast<double>(in[1]) * in[1] +
                       static_cast<double>(in[2]) * in[2];
    if (!std::isfinite(lsq) || lsq <= 1e-12) return false;
    const double inv = 1.0 / std::sqrt(lsq);
    out[0] = static_cast<float>(in[0] * inv);
    out[1] = static_cast<float>(in[1] * inv);
    out[2] = static_cast<float>(in[2] * inv);
    return finite3(out);
}

void normalize3_fallback(const float in[3], float out[3], float fx, float fy, float fz) noexcept {
    if (!normalize3_strict(in, out)) {
        out[0] = fx;
        out[1] = fy;
        out[2] = fz;
    }
}

void cross3(const float a[3], const float b[3], float out[3]) noexcept {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

std::string sanitize_label(std::string_view raw, std::size_t max_len) {
    std::size_t start = 0;
    std::size_t end = raw.size();
    while (start < end && (raw[start] == ' ' || raw[start] == '\t' || raw[start] == '\r' || raw[start] == '\n'))
        ++start;
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t' || raw[end - 1] == '\r' || raw[end - 1] == '\n'))
        --end;
    std::string out;
    out.reserve((std::min)(end - start, max_len));
    for (std::size_t i = start; i < end && out.size() < max_len; ++i) {
        const char c = raw[i];
        out.push_back((c == '\r' || c == '\n' || c == '\t') ? ' ' : c);
    }
    return out;
}

}  // namespace

bool CameraDirection::from_vector(double x, double y, double z, CameraDirection& out) noexcept {
    const double horizontal = std::hypot(x, z);
    if (!std::isfinite(horizontal) || !std::isfinite(y) ||
        (horizontal == 0.0 && y == 0.0)) return false;
    out.yaw = horizontal == 0.0 ? 0.0f : static_cast<float>(std::atan2(x, z));
    out.pitch = static_cast<float>(std::atan2(y, horizontal));
    return true;
}

void CameraDirection::basis(float* forward, float* right, float* up) const noexcept {
    const float sy = std::sin(yaw), cy = std::cos(yaw);
    const float sp = std::sin(pitch), cp = std::cos(pitch);
    forward[0] = sy * cp; forward[1] = sp; forward[2] = cy * cp;
    right[0] = cy; right[1] = 0.0f; right[2] = -sy;
    up[0] = -sy * sp; up[1] = cp; up[2] = -cy * sp;
}

void CameraFreeCamAim::apply(float* matrix, float sign, float* forward, float* right, float* up) noexcept {
    CameraDirection native{};
    if (!active || !CameraDirection::from_vector(forward[0], forward[1], forward[2], native)) return;
    if (std::hypot(forward[0], forward[2]) < 1e-5f)
        native.yaw = std::atan2(-right[2], right[0]);
    if (have_previous) {
        constexpr float pi_f = 3.14159265358979323846f;
        view.yaw = std::remainder(view.yaw + (native.yaw - previous.yaw), 2.0f * pi_f);
        view.pitch = std::clamp(view.pitch + (native.pitch - previous.pitch), -pi_f * 0.5f, pi_f * 0.5f);
    }
    previous = native;
    have_previous = true;
    const float right_sign =
        (matrix[0] * right[0] + matrix[4] * right[1] + matrix[8] * right[2]) < 0.0f ? -1.0f : 1.0f;
    view.basis(forward, right, up);
    for (int i = 0; i < 3; ++i) {
        matrix[i * 4] = right[i] * right_sign;
        matrix[i * 4 + 1] = up[i];
        matrix[i * 4 + 2] = forward[i] * sign;
    }
}

ProjectionDepth read_projection_depth(const float proj[16]) noexcept {
    ProjectionDepth out;
    // Row vectors: depth = (z * m[10] + m[14]) / (z * m[11]), with m[11] = 1 or -1 for a perspective matrix.
    const double m10 = proj[10], m11 = proj[11], m14 = proj[14];
    if (std::fabs(std::fabs(m11) - 1.0) > 1e-3 || std::fabs(proj[15]) > 1e-3 || !std::isfinite(m10) ||
        !std::isfinite(m14) || std::fabs(m14) < 1e-9)
        return out;
    // The distance where depth has this value; infinity when no distance reaches it.
    const auto distance = [&](double depth) {
        const double d = depth * m11 - m10;
        const double at = std::fabs(d) < 1e-9 ? HUGE_VAL : m14 / d * m11;
        return at < 0.0 ? HUGE_VAL : at;  // rounding of an infinite far plane can put it behind the camera
    };
    const double at0 = distance(0.0), at1 = distance(1.0);
    const double near_plane = (std::min)(at0, at1), far_plane = (std::max)(at0, at1);
    if (!(near_plane > 0.0) || !std::isfinite(near_plane) || near_plane == far_plane) return out;
    out.perspective = true;
    out.reversed = at1 < at0;
    out.infinite_far = !std::isfinite(far_plane);
    out.near_plane = static_cast<float>(near_plane);
    out.far_plane = out.infinite_far ? 0.0f : static_cast<float>(far_plane);
    return out;
}

bool build_camera_basis(const float forward[3], const float up_opt[3],
                        float out_fwd[3], float out_right[3], float out_up[3]) noexcept {
    if (!normalize3_strict(forward, out_fwd)) return false;
    float ref_up[3] = {0.0f, 1.0f, 0.0f};
    if (up_opt) {
        if (!normalize3_strict(up_opt, ref_up)) return false;
    }
    float raw_right[3]{};
    cross3(ref_up, out_fwd, raw_right);
    if (!normalize3_strict(raw_right, out_right)) {
        // Looking straight up or straight down along ref_up: pick a stable perpendicular fallback.
        float alt[3]{};
        if (std::fabs(out_fwd[2]) < 0.9f) {
            alt[0] = 0.0f; alt[1] = 0.0f; alt[2] = 1.0f;
        } else {
            alt[0] = 1.0f; alt[1] = 0.0f; alt[2] = 0.0f;
        }
        cross3(alt, out_fwd, raw_right);
        if (!normalize3_strict(raw_right, out_right)) return false;
    }
    float raw_up[3]{};
    cross3(out_fwd, out_right, raw_up);
    if (!normalize3_strict(raw_up, out_up)) return false;
    return true;
}

std::uint32_t CameraManager::current_thread_id() noexcept {
#if defined(_WIN32)
    return static_cast<std::uint32_t>(::GetCurrentThreadId());
#else
    return static_cast<std::uint32_t>(::syscall(SYS_gettid));
#endif
}

CameraManager::CameraManager(CameraBackend backend) : backend_(std::move(backend)) {
    world_ready_.store(!backend_.require_world_ready, std::memory_order_release);

    service_.struct_size = sizeof(bsx_camera_service_v1);
    service_.api_version = BSX_CAMERA_VERSION;
    service_.context = this;
    service_.is_available = &CameraManager::api_is_available;
    service_.get_pose = &CameraManager::api_get_pose;
    service_.get_player_pose = &CameraManager::api_get_player_pose;
    service_.get_owner = &CameraManager::api_get_owner;
    service_.acquire = &CameraManager::api_acquire;
    service_.release = &CameraManager::api_release;
    service_.is_active = &CameraManager::api_is_active;
    service_.set_flags = &CameraManager::api_set_flags;
    service_.set_pose = &CameraManager::api_set_pose;
    service_.look_at = &CameraManager::api_look_at;
    service_.set_fov = &CameraManager::api_set_fov;
    service_.reset_fov = &CameraManager::api_reset_fov;
    service_.set_roll = &CameraManager::api_set_roll;
    service_.reset_roll = &CameraManager::api_reset_roll;
    service_.world_to_screen = &CameraManager::api_world_to_screen;
    service_.get_view = &CameraManager::api_get_view;
    service_.set_dof = &CameraManager::api_set_dof;
    service_.reset_dof = &CameraManager::api_reset_dof;

    host_service_.struct_size = sizeof(bsx_camera_host_service_v1);
    host_service_.api_version = BSX_CAMERA_HOST_VERSION;
    host_service_.context = this;
    host_service_.ensure_hooks = &CameraManager::api_host_ensure_hooks;
    host_service_.set_free_cam_speed = &CameraManager::api_host_set_free_cam_speed;
    host_service_.get_free_cam_speed = &CameraManager::api_host_get_free_cam_speed;
    host_service_.set_free_cam_pos = &CameraManager::api_host_set_free_cam_pos;
    host_service_.set_ambient_fov = &CameraManager::api_host_set_ambient_fov;
    host_service_.get_ambient_fov = &CameraManager::api_host_get_ambient_fov;
    host_service_.set_ambient_roll = &CameraManager::api_host_set_ambient_roll;
    host_service_.get_ambient_roll = &CameraManager::api_host_get_ambient_roll;
    host_service_.set_dof = &CameraManager::api_host_set_dof;
    host_service_.get_dof = &CameraManager::api_host_get_dof;
    host_service_.reset_lua_state = &CameraManager::api_host_reset_lua_state;
    host_service_.reset_observer = &CameraManager::api_host_reset_observer;
}

void CameraManager::set_backend(CameraBackend backend) {
    std::lock_guard<std::mutex> lock(install_mutex_);
    backend_ = std::move(backend);
    observer_hooks_ready_.store(false, std::memory_order_release);
    mutator_hooks_ready_.store(false, std::memory_order_release);
    install_failed_.store(false, std::memory_order_release);
    last_install_error_.clear();
    world_ready_.store(!backend_.require_world_ready, std::memory_order_release);
}

void CameraManager::note_service_queried() noexcept {
    arm_requested_.store(true, std::memory_order_release);
}

std::string CameraManager::flags_unavailable(std::uint32_t flags) const {
    if ((flags & BSX_CAMERA_FLAG_SUPPRESS_ROTATION) && backend_.rotation_unavailable) {
        const auto why = backend_.rotation_unavailable();
        if (!why.empty()) return "BSX_CAMERA_FLAG_SUPPRESS_ROTATION unavailable: " + why;
    }
    if ((flags & BSX_CAMERA_FLAG_SUPPRESS_INPUT) && backend_.input_unavailable) {
        const auto why = backend_.input_unavailable();
        if (!why.empty()) return "BSX_CAMERA_FLAG_SUPPRESS_INPUT unavailable: " + why;
    }
    return {};
}

void CameraManager::emit_log(bsx_log_level level, const std::string& msg) const {
    if (backend_.log && !msg.empty()) {
        try { backend_.log(level, msg); } catch (...) {}
    }
}

void CameraManager::request_lifecycle_events_once() {
    if (lifecycle_requested_ || !backend_.request_lifecycle_event) return;
    lifecycle_requested_ = true;
    const std::uint32_t events[] = {
        BSX_EVENT_FRAME,
        BSX_EVENT_SAVE_LOAD,
        BSX_EVENT_LOAD_REQUEST,
        BSX_EVENT_TITLE_SCREEN,
        BSX_EVENT_WORLD_READY,
    };
    for (std::uint32_t ev : events) {
        try { backend_.request_lifecycle_event(ev); } catch (...) {}
    }
}

bool CameraManager::ensure_hooks_ready(bool full_mutators, std::string& err) {
    if (full_mutators) {
        if (mutator_hooks_ready_.load(std::memory_order_acquire)) return true;
        want_full_mutators_.store(true, std::memory_order_release);
    } else {
        if (observer_hooks_ready_.load(std::memory_order_acquire)) return true;
    }
    arm_requested_.store(true, std::memory_order_release);

    if (backend_.build_gate) {
        const std::string gate = backend_.build_gate();
        if (!gate.empty()) {
            err = gate;
            return false;
        }
    }

    // If FRAME has already bound a game thread and the caller is on a different thread
    // (for example a D2D/UI thread), avoid stalling it on hook installation; the next
    // FRAME will arm hooks on the game thread.
    const std::uint32_t gt = game_thread_id_.load(std::memory_order_acquire);
    if (gt != 0 && current_thread_id() != gt) {
        if (install_failed_.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(install_mutex_);
            err = last_install_error_.empty() ? "camera hook installation failed" : last_install_error_;
            return false;
        }
        err = "camera hooks initializing on game thread; retry on next frame";
        return false;
    }

    std::lock_guard<std::mutex> lock(install_mutex_);
    if (full_mutators && mutator_hooks_ready_.load(std::memory_order_acquire)) return true;
    if (!full_mutators && observer_hooks_ready_.load(std::memory_order_acquire)) return true;
    if (install_failed_.load(std::memory_order_acquire)) {
        err = last_install_error_.empty() ? "camera hook installation failed" : last_install_error_;
        return false;
    }

    request_lifecycle_events_once();

    if (!backend_.install_hooks) {
        last_install_error_ = "camera native backend is not configured";
        install_failed_.store(true, std::memory_order_release);
        err = last_install_error_;
        return false;
    }
    const std::string install_err = backend_.install_hooks(full_mutators);
    if (!install_err.empty()) {
        last_install_error_ = install_err;
        install_failed_.store(true, std::memory_order_release);
        err = install_err;
        return false;
    }
    last_install_error_.clear();
    install_failed_.store(false, std::memory_order_release);
    observer_hooks_ready_.store(true, std::memory_order_release);
    if (full_mutators) mutator_hooks_ready_.store(true, std::memory_order_release);
    return true;
}

void CameraManager::sync_hot_atomics_locked() noexcept {
    const bool owned = (lease_id_ != 0);
    active_lease_flag_.store(owned, std::memory_order_release);
    active_lease_id_.store(lease_id_, std::memory_order_release);

    suppress_rotation_.store(
        owned && (lease_flags_ & BSX_CAMERA_FLAG_SUPPRESS_ROTATION) != 0,
        std::memory_order_release);
    suppress_input_.store(
        owned && (lease_flags_ & BSX_CAMERA_FLAG_SUPPRESS_INPUT) != 0,
        std::memory_order_release);

    const bool external_lease = owned && (lease_plugin_ == nullptr || lease_plugin_ != ambient_owner_);
    if (owned && lease_fov_active_) {
        effective_fov_deg_.store(lease_fov_deg_, std::memory_order_relaxed);
        effective_fov_active_.store(true, std::memory_order_release);
    } else if (!external_lease && ambient_fov_active_) {
        effective_fov_deg_.store(ambient_fov_deg_, std::memory_order_relaxed);
        effective_fov_active_.store(true, std::memory_order_release);
    } else {
        effective_fov_active_.store(false, std::memory_order_release);
        effective_fov_deg_.store(70.0f, std::memory_order_relaxed);
    }

    if (owned && lease_roll_active_) {
        effective_roll_deg_.store(lease_roll_deg_, std::memory_order_release);
    } else if (!external_lease) {
        effective_roll_deg_.store(ambient_roll_deg_, std::memory_order_release);
    } else {
        effective_roll_deg_.store(0.0f, std::memory_order_release);
    }
}

void CameraManager::clear_lease_locked(std::string& out_released_owner, const char* reason_tag,
                                       std::string& out_log_msg) {
    if (lease_id_ == 0) return;
    out_released_owner = lease_owner_;
    lease_id_ = 0;
    lease_plugin_ = nullptr;
    lease_owner_.clear();
    lease_flags_ = BSX_CAMERA_FLAG_NONE;
    direct_pose_valid_ = false;
    free_cam_initialized_ = false;
    free_cam_preseeded_ = false;
    free_cam_aim_.reset();
    freecam_stepped_this_frame_.store(false, std::memory_order_release);
    lease_fov_active_ = false;
    lease_fov_deg_ = 70.0f;
    lease_roll_active_ = false;
    lease_roll_deg_ = 0.0f;
    lease_dof_ = {};
    transform_override_active_.store(false, std::memory_order_release);
    last_release_reason_ = reason_tag ? reason_tag : "released";
    sync_hot_atomics_locked();
    out_log_msg = "BSX.Camera: released lease for '" + out_released_owner + "' (" + last_release_reason_ + ")";
}

void CameraManager::on_event(std::uint32_t event, const void* data) {
    if (event == BSX_EVENT_FRAME) {
        const std::uint32_t tid = current_thread_id();
        std::uint32_t unset = 0;
        game_thread_id_.compare_exchange_strong(unset, tid, std::memory_order_acq_rel);
        if (arm_requested_.load(std::memory_order_acquire) &&
            !install_failed_.load(std::memory_order_acquire)) {
            const bool want_full = want_full_mutators_.load(std::memory_order_acquire);
            const bool ready = want_full ? mutator_hooks_ready_.load(std::memory_order_acquire)
                                         : observer_hooks_ready_.load(std::memory_order_acquire);
            if (!ready) {
                std::string ignored;
                (void)ensure_hooks_ready(want_full, ignored);
            }
        }
        return;
    }
    if (event == BSX_EVENT_WORLD_READY) {
        world_ready_.store(true, std::memory_order_release);
        in_title_or_load_.store(false, std::memory_order_release);
        return;
    }
    if (event == BSX_EVENT_SAVE_LOADED) {
        if (!backend_.require_world_ready) {
            in_title_or_load_.store(false, std::memory_order_release);
        }
        return;
    }
    if (event == BSX_EVENT_SAVE_LOAD && data) {
        const auto* sl = static_cast<const bsx_save_load_event*>(data);
        if (sl->struct_size >= sizeof(bsx_save_load_event) &&
            (sl->flags & BSX_EVENT_FLAG_REPLAYED) != 0) {
            return;
        }
    }
    if (event == BSX_EVENT_SAVE_LOAD || event == BSX_EVENT_LOAD_REQUEST || event == BSX_EVENT_TITLE_SCREEN) {
        if (backend_.require_world_ready) {
            world_ready_.store(false, std::memory_order_release);
        }
        in_title_or_load_.store(true, std::memory_order_release);
        const char* why = (event == BSX_EVENT_SAVE_LOAD)
            ? "save load"
            : (event == BSX_EVENT_TITLE_SCREEN ? "title screen" : "world transition");
        std::string owner, log_msg;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            clear_lease_locked(owner, why, log_msg);
            dof_live_valid_ = false;
        }
        host_reset_observer();
        if (!log_msg.empty()) emit_log(BSX_LOG_INFO, log_msg);
    }
}

void CameraManager::on_plugin_stopped(bsx_plugin* plugin, const char* reason) {
    if (!plugin) return;
    std::string owner, log_msg;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (lease_id_ != 0 && lease_plugin_ == plugin) {
            clear_lease_locked(owner, reason ? reason : "plugin stopped", log_msg);
        }
        if (ambient_owner_ == plugin) {
            ambient_owner_ = nullptr;
            ambient_fov_active_ = false;
            ambient_fov_deg_ = 70.0f;
            ambient_roll_deg_ = 0.0f;
            ambient_dof_.active = false;
            sync_hot_atomics_locked();
        }
    }
    if (!log_msg.empty()) emit_log(BSX_LOG_WARN, log_msg);
}

bool CameraManager::read_pose_seqlock(bsx_camera_pose_v1& out) const noexcept {
    for (int attempt = 0; attempt < 8; ++attempt) {
        const std::uint64_t seq1 = pose_seq_.load(std::memory_order_acquire);
        if (seq1 & 1u) continue;
        if (!pose_valid_.load(std::memory_order_acquire)) return false;
        const float px = pose_x_.load(std::memory_order_relaxed);
        const float py = pose_y_.load(std::memory_order_relaxed);
        const float pz = pose_z_.load(std::memory_order_relaxed);
        const float fx = pose_fwd_x_.load(std::memory_order_relaxed);
        const float fy = pose_fwd_y_.load(std::memory_order_relaxed);
        const float fz = pose_fwd_z_.load(std::memory_order_relaxed);
        const float rx = pose_right_x_.load(std::memory_order_relaxed);
        const float ry = pose_right_y_.load(std::memory_order_relaxed);
        const float rz = pose_right_z_.load(std::memory_order_relaxed);
        const float ux = pose_up_x_.load(std::memory_order_relaxed);
        const float uy = pose_up_y_.load(std::memory_order_relaxed);
        const float uz = pose_up_z_.load(std::memory_order_relaxed);
        const float fov = pose_fov_.load(std::memory_order_relaxed);
        const float roll = pose_roll_.load(std::memory_order_relaxed);
        const bool has_proj = pose_has_proj_.load(std::memory_order_acquire);
        const float proj_x = pose_proj_x_.load(std::memory_order_relaxed);
        const float proj_y = pose_proj_y_.load(std::memory_order_relaxed);
        const std::uint64_t count = pose_write_count_.load(std::memory_order_relaxed);
        if (pose_seq_.load(std::memory_order_acquire) == seq1) {
            out.position[0] = px; out.position[1] = py; out.position[2] = pz;
            out.forward[0] = fx; out.forward[1] = fy; out.forward[2] = fz;
            out.right[0] = rx; out.right[1] = ry; out.right[2] = rz;
            out.up[0] = ux; out.up[1] = uy; out.up[2] = uz;
            out.fov_deg = fov;
            out.roll_deg = roll;
            out.proj_x = has_proj ? proj_x : 0.0f;
            out.proj_y = has_proj ? proj_y : 0.0f;
            out.sequence = count;
            out.flags = BSX_CAMERA_POSE_VALID;
            if (has_proj && std::isfinite(proj_x) && std::isfinite(proj_y) &&
                proj_x > 0.05f && proj_y > 0.05f) {
                out.flags |= BSX_CAMERA_POSE_HAS_PROJ;
            }
            if (active_lease_flag_.load(std::memory_order_acquire)) {
                out.flags |= BSX_CAMERA_POSE_OWNED;
            }
            if (effective_fov_active_.load(std::memory_order_acquire)) {
                out.flags |= BSX_CAMERA_POSE_HAS_FOV_OVERRIDE;
            }
            if (std::fabs(effective_roll_deg_.load(std::memory_order_acquire)) > 1e-4f) {
                out.flags |= BSX_CAMERA_POSE_HAS_ROLL_OVERRIDE;
            }
            return true;
        }
    }
    return false;
}

bool CameraManager::read_view_seqlock(bsx_camera_view_v1& out) const noexcept {
    for (int attempt = 0; attempt < 8; ++attempt) {
        const std::uint64_t seq = pose_seq_.load(std::memory_order_acquire);
        if (seq & 1u) continue;
        if (!pose_valid_.load(std::memory_order_acquire)) return false;
        for (int i = 0; i < 16; ++i) {
            out.view[i] = pose_view_[i].load(std::memory_order_relaxed);
            out.proj[i] = pose_proj_[i].load(std::memory_order_relaxed);
        }
        out.flags = BSX_CAMERA_VIEW_VALID;
        if (pose_has_full_proj_.load(std::memory_order_relaxed)) out.flags |= BSX_CAMERA_VIEW_HAS_PROJ;
        out.sequence = pose_write_count_.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (pose_seq_.load(std::memory_order_acquire) == seq) return true;
    }
    return false;
}

void CameraManager::write_pose_seqlock(const float wpos[3], const float fwd[3],
                                       const float right[3], const float up[3],
                                       float roll_deg, const float view[16]) noexcept {
    const bool has_proj = next_proj_ready_.exchange(false, std::memory_order_acq_rel);
    const std::uint64_t seq = pose_seq_.load(std::memory_order_relaxed);
    pose_seq_.store(seq + 1u, std::memory_order_release);
    pose_x_.store(wpos[0], std::memory_order_relaxed);
    pose_y_.store(wpos[1], std::memory_order_relaxed);
    pose_z_.store(wpos[2], std::memory_order_relaxed);
    pose_fwd_x_.store(fwd[0], std::memory_order_relaxed);
    pose_fwd_y_.store(fwd[1], std::memory_order_relaxed);
    pose_fwd_z_.store(fwd[2], std::memory_order_relaxed);
    pose_right_x_.store(right[0], std::memory_order_relaxed);
    pose_right_y_.store(right[1], std::memory_order_relaxed);
    pose_right_z_.store(right[2], std::memory_order_relaxed);
    pose_up_x_.store(up[0], std::memory_order_relaxed);
    pose_up_y_.store(up[1], std::memory_order_relaxed);
    pose_up_z_.store(up[2], std::memory_order_relaxed);
    pose_roll_.store(roll_deg, std::memory_order_relaxed);
    for (int i = 0; i < 16; ++i) {
        pose_view_[i].store(view[i], std::memory_order_relaxed);
        pose_proj_[i].store(has_proj ? next_proj_[i].load(std::memory_order_relaxed) : 0.0f, std::memory_order_relaxed);
    }
    pose_has_full_proj_.store(has_proj, std::memory_order_relaxed);
    pose_write_count_.fetch_add(1u, std::memory_order_relaxed);
    pose_valid_.store(true, std::memory_order_release);
    pose_seq_.store(seq + 2u, std::memory_order_release);
}

void CameraManager::on_write_camera_pose(float mat[16], float wpos[3],
                                         bool have_cell, std::int32_t cell[3],
                                         bool have_clocal, float clocal[3],
                                         bool& out_update_cell_local,
                                         bool& out_modified_mat) noexcept {
    out_update_cell_local = false;
    out_modified_mat = false;
    if (!mat || !finite3(wpos)) return;

    const float col0[3] = {mat[0], mat[4], mat[8]};
    const float col1[3] = {mat[1], mat[5], mat[9]};
    const float col2[3] = {mat[2], mat[6], mat[10]};

    float up[3]{}, ax[3]{};
    normalize3_fallback(col1, up, 0.0f, 1.0f, 0.0f);
    normalize3_fallback(col2, ax, 0.0f, 0.0f, 1.0f);

    const bool owned_fast = active_lease_flag_.load(std::memory_order_acquire);
    if (!owned_fast && !cam_dir_sign_locked_.load(std::memory_order_acquire) && backend_.read_player_pos_fast) {
        float px = 0.0f, py = 0.0f, pz = 0.0f;
        if (backend_.read_player_pos_fast(px, py, pz)) {
            const float d = (px - wpos[0]) * ax[0] + (py - wpos[1]) * ax[1] + (pz - wpos[2]) * ax[2];
            if (std::isfinite(d) && std::fabs(d) > 0.2f) {
                cam_dir_sign_.store(d >= 0.0f ? 1.0f : -1.0f, std::memory_order_release);
                cam_dir_sign_locked_.store(true, std::memory_order_release);
            }
            if (!backend_.require_world_ready) {
                in_title_or_load_.store(false, std::memory_order_release);
            }
        }
    }

    const float sign = cam_dir_sign_.load(std::memory_order_acquire);
    float fwd[3] = {ax[0] * sign, ax[1] * sign, ax[2] * sign};
    float raw_right[3]{};
    cross3(up, fwd, raw_right);
    float right[3]{};
    normalize3_fallback(raw_right, right, col0[0], col0[1], col0[2]);
    const float right_sign =
        (col0[0] * right[0] + col0[1] * right[1] + col0[2] * right[2]) < 0.0f ? -1.0f : 1.0f;

    bool pose_overridden = false;
    bool need_free_cam_step = false;
    float step_speed = 20.0f;
    float step_pos[3]{};
    float roll_deg = effective_roll_deg_.load(std::memory_order_acquire);

    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (lease_id_ != 0) {
            if ((lease_flags_ & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) != 0) {
                // Opt-in Free Cam flight mode (BSX Lua Free Cam / Crimson Frame).
                free_cam_aim_.apply(mat, sign, fwd, right, up);
                if (!free_cam_initialized_) {
                    free_cam_pos_[0] = wpos[0];
                    free_cam_pos_[1] = wpos[1];
                    free_cam_pos_[2] = wpos[2];
                    free_cam_initialized_ = true;
                    freecam_stepped_this_frame_.store(false, std::memory_order_release);
                } else if (!(backend_.has_compose_hook && backend_.has_compose_hook()) ||
                           !freecam_stepped_this_frame_.load(std::memory_order_acquire)) {
                    need_free_cam_step = true;
                    step_speed = free_cam_speed_;
                    step_pos[0] = free_cam_pos_[0];
                    step_pos[1] = free_cam_pos_[1];
                    step_pos[2] = free_cam_pos_[2];
                }
                freecam_stepped_this_frame_.store(false, std::memory_order_release);
                wpos[0] = free_cam_pos_[0];
                wpos[1] = free_cam_pos_[1];
                wpos[2] = free_cam_pos_[2];
                pose_overridden = true;
            } else {
                // Direct pose mode (native plugin lease).
                if (!direct_pose_valid_) {
                    direct_pos_[0] = wpos[0];
                    direct_pos_[1] = wpos[1];
                    direct_pos_[2] = wpos[2];
                    direct_fwd_[0] = fwd[0];
                    direct_fwd_[1] = fwd[1];
                    direct_fwd_[2] = fwd[2];
                    direct_right_[0] = right[0];
                    direct_right_[1] = right[1];
                    direct_right_[2] = right[2];
                    direct_up_[0] = up[0];
                    direct_up_[1] = up[1];
                    direct_up_[2] = up[2];
                    direct_pose_valid_ = true;
                }
                wpos[0] = direct_pos_[0];
                wpos[1] = direct_pos_[1];
                wpos[2] = direct_pos_[2];
                fwd[0] = direct_fwd_[0];
                fwd[1] = direct_fwd_[1];
                fwd[2] = direct_fwd_[2];
                right[0] = direct_right_[0];
                right[1] = direct_right_[1];
                right[2] = direct_right_[2];
                up[0] = direct_up_[0];
                up[1] = direct_up_[1];
                up[2] = direct_up_[2];
                for (int i = 0; i < 3; ++i) {
                    mat[i * 4 + 0] = right[i] * right_sign;
                    mat[i * 4 + 1] = up[i];
                    mat[i * 4 + 2] = fwd[i] * sign;
                }
                pose_overridden = true;
            }
        }
    }

    if (need_free_cam_step && backend_.step_free_cam_keys) {
        backend_.step_free_cam_keys(fwd, right, step_speed, step_pos[0], step_pos[1], step_pos[2]);
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (lease_id_ != 0 && (lease_flags_ & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) != 0 && free_cam_initialized_) {
            free_cam_pos_[0] = step_pos[0];
            free_cam_pos_[1] = step_pos[1];
            free_cam_pos_[2] = step_pos[2];
            wpos[0] = step_pos[0];
            wpos[1] = step_pos[1];
            wpos[2] = step_pos[2];
        }
    }

    if (pose_overridden && finite3(wpos)) {
        transform_override_x_.store(wpos[0], std::memory_order_relaxed);
        transform_override_y_.store(wpos[1], std::memory_order_relaxed);
        transform_override_z_.store(wpos[2], std::memory_order_relaxed);
        transform_override_active_.store(true, std::memory_order_release);
        if (have_cell && have_clocal) {
            const std::int32_t sx = static_cast<std::int32_t>(std::floor((wpos[0] + 500.0f) / 1000.0f));
            const std::int32_t sz = static_cast<std::int32_t>(std::floor((wpos[2] + 500.0f) / 1000.0f));
            cell[0] = sx;
            cell[1] = 0;
            cell[2] = sz;
            clocal[0] = wpos[0] - static_cast<float>(sx) * 1000.0f;
            clocal[1] = wpos[1];
            clocal[2] = wpos[2] - static_cast<float>(sz) * 1000.0f;
            out_update_cell_local = true;
        }
    } else {
        transform_override_active_.store(false, std::memory_order_release);
    }

    bool roll_applied = false;
    if (std::isfinite(roll_deg) && std::fabs(roll_deg) > 1e-4f) {
        roll_applied = true;
        const float rad = static_cast<float>(static_cast<double>(roll_deg) * kDegToRad);
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        for (int i = 0; i < 3; ++i) {
            const float x = mat[i * 4];
            const float y = mat[i * 4 + 1];
            mat[i * 4] = x * c + y * s;
            mat[i * 4 + 1] = y * c - x * s;
        }
        const float rolled_col0[3] = {mat[0], mat[4], mat[8]};
        const float rolled_col1[3] = {mat[1], mat[5], mat[9]};
        normalize3_fallback(rolled_col1, up, up[0], up[1], up[2]);
        float rolled_raw_right[3]{};
        cross3(up, fwd, rolled_raw_right);
        normalize3_fallback(rolled_raw_right, right, rolled_col0[0], rolled_col0[1], rolled_col0[2]);
    } else {
        roll_deg = 0.0f;
    }

    if (pose_overridden || roll_applied) {
        mat[12] = -(wpos[0] * mat[0] + wpos[1] * mat[4] + wpos[2] * mat[8]);
        mat[13] = -(wpos[0] * mat[1] + wpos[1] * mat[5] + wpos[2] * mat[9]);
        mat[14] = -(wpos[0] * mat[2] + wpos[1] * mat[6] + wpos[2] * mat[10]);
        mat[15] = 1.0f;
        out_modified_mat = true;
        std::memcpy(t_compose_mat, mat, sizeof t_compose_mat);
        t_compose_wrote_mat = true;
    }

    write_pose_seqlock(wpos, fwd, right, up, roll_deg, mat);
    t_compose_wrote_pose = true;
}

void CameraManager::on_compose_camera_pre(bool is_main_vr, std::uintptr_t composed_cam) noexcept {
    t_compose_wrote_pose = false;
    t_compose_wrote_mat = false;
    if (is_main_vr && composed_cam != 0) {
        main_camera_ptr_.store(composed_cam, std::memory_order_release);
    }
    if (!is_main_vr || !backend_.step_free_cam_keys) return;

    bool should_step = false;
    float speed = 20.0f;
    float pos[3]{};
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (lease_id_ != 0 &&
            (lease_flags_ & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) != 0 &&
            free_cam_initialized_ &&
            !freecam_stepped_this_frame_.exchange(true, std::memory_order_acq_rel)) {
            should_step = true;
            speed = free_cam_speed_;
            pos[0] = free_cam_pos_[0];
            pos[1] = free_cam_pos_[1];
            pos[2] = free_cam_pos_[2];
        }
    }
    if (!should_step) return;

    bsx_camera_pose_v1 snap{};
    snap.struct_size = sizeof(snap);
    if (!read_pose_seqlock(snap)) return;
    backend_.step_free_cam_keys(snap.forward, snap.right, speed, pos[0], pos[1], pos[2]);
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ != 0 && (lease_flags_ & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) != 0 && free_cam_initialized_) {
        free_cam_pos_[0] = pos[0];
        free_cam_pos_[1] = pos[1];
        free_cam_pos_[2] = pos[2];
    }
}

void CameraManager::on_compose_camera_post_begin(bool is_main_vr, ComposePostResult& out) noexcept {
    out = {};
    if (is_main_vr) {
        if (t_compose_wrote_mat) {
            out.sync_mat1_full = true;
            std::memcpy(out.mat1_full, t_compose_mat, sizeof out.mat1_full);
        } else if (transform_override_active_.load(std::memory_order_acquire)) {
            out.sync_mat1_translation = true;
            out.trans_pos[0] = transform_override_x_.load(std::memory_order_relaxed);
            out.trans_pos[1] = transform_override_y_.load(std::memory_order_relaxed);
            out.trans_pos[2] = transform_override_z_.load(std::memory_order_relaxed);
        }
    }
    t_compose_wrote_mat = false;

    std::lock_guard<std::mutex> lock(state_mutex_);
    const bool external_lease = (lease_id_ != 0) && (lease_plugin_ == nullptr || lease_plugin_ != ambient_owner_);
    const DofValues* dof = lease_id_ != 0 && lease_dof_.active ? &lease_dof_
                           : !external_lease && ambient_dof_.active ? &ambient_dof_ : nullptr;
    if (dof) {
        out.dof_override_active = true;
        out.dof_enabled = dof->enabled;
        out.dof_focus = dof->focus;
        out.dof_focal = dof->focal;
        out.dof_aperture = dof->aperture;
        out.dof_bokeh = dof->bokeh;
    }
}

void CameraManager::on_compose_camera_post_observe(float live_fov,
                                                   bool has_proj, float proj_x, float proj_y,
                                                   bool dof_valid, bool dof_enabled,
                                                   float dof_focus, float dof_focal,
                                                   float dof_aperture, float dof_bokeh) noexcept {
    if (std::isfinite(live_fov) && live_fov > 1.0f && live_fov < 179.0f) {
        pose_fov_.store(live_fov, std::memory_order_relaxed);
    }
    if (has_proj && std::isfinite(proj_x) && std::isfinite(proj_y) &&
        proj_x > 0.05f && proj_x < 50.0f && proj_y > 0.05f && proj_y < 50.0f) {
        pose_proj_x_.store(proj_x, std::memory_order_relaxed);
        pose_proj_y_.store(proj_y, std::memory_order_relaxed);
        pose_has_proj_.store(true, std::memory_order_release);
    }
    if (dof_valid) {
        std::lock_guard<std::mutex> lock(state_mutex_);
        dof_live_enabled_ = dof_enabled;
        dof_live_focus_ = dof_focus;
        dof_live_focal_ = dof_focal;
        dof_live_aperture_ = dof_aperture;
        dof_live_bokeh_ = dof_bokeh;
        dof_live_valid_ = true;
    }
}

void CameraManager::on_main_projection(const float proj[16]) noexcept {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(proj[i])) return;
    }
    if (!t_compose_wrote_pose) {  // the pose write comes after the compose call
        for (int i = 0; i < 16; ++i) next_proj_[i].store(proj[i], std::memory_order_relaxed);
        next_proj_ready_.store(true, std::memory_order_release);
        return;
    }
    // The pose was written inside the compose call: complete the copy it published.
    const std::uint64_t seq = pose_seq_.load(std::memory_order_relaxed);
    pose_seq_.store(seq + 1u, std::memory_order_release);
    for (int i = 0; i < 16; ++i) pose_proj_[i].store(proj[i], std::memory_order_relaxed);
    pose_has_full_proj_.store(true, std::memory_order_relaxed);
    pose_seq_.store(seq + 2u, std::memory_order_release);
    t_compose_wrote_pose = false;
}

void CameraManager::on_main_camera_kind(bool known, bool photo) noexcept {
    photo_camera_.store(photo, std::memory_order_relaxed);
    camera_kind_known_.store(known, std::memory_order_release);
}

bool CameraManager::photo_mode(bool& out) const noexcept {
    if (!camera_kind_known_.load(std::memory_order_acquire)) return false;
    out = photo_camera_.load(std::memory_order_relaxed);
    return true;
}

bool CameraManager::on_get_camera_transform(std::uintptr_t cam,
                                            float& out_x, float& out_y, float& out_z) const noexcept {
    if (!cam || !transform_override_active_.load(std::memory_order_acquire)) return false;
    const auto main_cam = main_camera_ptr_.load(std::memory_order_acquire);
    if (!main_cam || cam != main_cam) return false;
    out_x = transform_override_x_.load(std::memory_order_relaxed);
    out_y = transform_override_y_.load(std::memory_order_relaxed);
    out_z = transform_override_z_.load(std::memory_order_relaxed);
    return std::isfinite(out_x) && std::isfinite(out_y) && std::isfinite(out_z);
}

bool CameraManager::should_override_fov(float& out_deg) const noexcept {
    if (!effective_fov_active_.load(std::memory_order_acquire)) return false;
    out_deg = effective_fov_deg_.load(std::memory_order_relaxed);
    return std::isfinite(out_deg) && out_deg >= 30.0f && out_deg <= 140.0f;
}

std::uint8_t CameraManager::is_available(char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    std::string err;
    if (!ensure_hooks_ready(true, err)) {
        write_err(err_out, err_cap, err);
        return 0;
    }
    if (backend_.has_pose_hook && !backend_.has_pose_hook()) {
        write_err(err_out, err_cap, "camera pose hook unavailable on this build");
        return 0;
    }
    if (backend_.require_world_ready && !world_ready_.load(std::memory_order_acquire)) {
        write_err(err_out, err_cap, "world is not ready");
        return 0;
    }
    if (!backend_.require_world_ready && in_title_or_load_.load(std::memory_order_acquire)) {
        write_err(err_out, err_cap, "world is loading or on title screen");
        return 0;
    }
    if (!pose_valid_.load(std::memory_order_acquire)) {
        write_err(err_out, err_cap, "camera pose not yet observed");
        return 0;
    }
    return 1;
}

bsx_result CameraManager::get_pose(bsx_camera_pose_v1* out, char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (!out || out->struct_size < sizeof(bsx_camera_pose_v1)) {
        write_err(err_out, err_cap, "invalid out pointer or struct_size");
        return BSX_E_ARGS;
    }
    const std::uint32_t saved_size = out->struct_size;
    std::string err;
    if (!ensure_hooks_ready(false, err)) {
        write_err(err_out, err_cap, err);
        return BSX_E_UNAVAILABLE;
    }
    bsx_camera_pose_v1 snap{};
    snap.struct_size = saved_size;
    if (!read_pose_seqlock(snap)) {
        write_err(err_out, err_cap, "camera pose not yet observed");
        return BSX_E_UNAVAILABLE;
    }
    *out = snap;
    return BSX_OK;
}

bsx_result CameraManager::get_view(bsx_camera_view_v1* out, char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (!out || out->struct_size < sizeof(bsx_camera_view_v1)) {
        write_err(err_out, err_cap, "invalid out pointer or struct_size");
        return BSX_E_ARGS;
    }
    std::string err;
    if (!ensure_hooks_ready(false, err)) {
        write_err(err_out, err_cap, err);
        return BSX_E_UNAVAILABLE;
    }
    bsx_camera_view_v1 snap{};
    snap.struct_size = out->struct_size;
    if (!read_view_seqlock(snap)) {
        write_err(err_out, err_cap, "camera pose not yet observed");
        return BSX_E_UNAVAILABLE;
    }
    if (snap.flags & BSX_CAMERA_VIEW_HAS_PROJ) {
        const ProjectionDepth depth = read_projection_depth(snap.proj);
        if (depth.perspective) snap.flags |= BSX_CAMERA_VIEW_PERSPECTIVE;
        if (depth.reversed) snap.flags |= BSX_CAMERA_VIEW_REVERSED_DEPTH;
        if (depth.infinite_far) snap.flags |= BSX_CAMERA_VIEW_INFINITE_FAR;
        snap.near_plane = depth.near_plane;
        snap.far_plane = depth.far_plane;
    }
    *out = snap;
    return BSX_OK;
}

bsx_result CameraManager::get_player_pose(bsx_camera_player_pose_v1* out,
                                          char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (!out || out->struct_size < sizeof(bsx_camera_player_pose_v1)) {
        write_err(err_out, err_cap, "invalid out pointer or struct_size");
        return BSX_E_ARGS;
    }
    const std::uint32_t saved_size = out->struct_size;
    if (backend_.build_gate) {
        const std::string gate = backend_.build_gate();
        if (!gate.empty()) {
            write_err(err_out, err_cap, gate);
            return BSX_E_UNAVAILABLE;
        }
    }
    if (backend_.require_world_ready && !world_ready_.load(std::memory_order_acquire)) {
        write_err(err_out, err_cap, "world is not ready");
        return BSX_E_UNAVAILABLE;
    }
    if (!backend_.read_player_pose) {
        write_err(err_out, err_cap, "player pose reader unavailable");
        return BSX_E_UNAVAILABLE;
    }
    double pos[3]{};
    bool has_yaw = false;
    double yaw_deg = 0.0;
    std::string err;
    if (!backend_.read_player_pose(pos, has_yaw, yaw_deg, err)) {
        write_err(err_out, err_cap, err.empty() ? "controlled player pose unavailable" : err);
        return BSX_E_UNAVAILABLE;
    }
    *out = {};
    out->struct_size = saved_size;
    out->flags = BSX_CAMERA_PLAYER_HAS_POSITION;
    out->position[0] = pos[0];
    out->position[1] = pos[1];
    out->position[2] = pos[2];
    if (has_yaw && std::isfinite(yaw_deg)) {
        out->flags |= BSX_CAMERA_PLAYER_HAS_YAW | BSX_CAMERA_PLAYER_HAS_FORWARD;
        out->yaw_deg = yaw_deg;
        const double rad = yaw_deg * kDegToRad;
        out->forward[0] = static_cast<float>(std::sin(rad));
        out->forward[1] = 0.0f;
        out->forward[2] = static_cast<float>(std::cos(rad));
    }
    return BSX_OK;
}

bsx_result CameraManager::get_owner(bsx_camera_owner_v1* out) {
    if (!out || out->struct_size < sizeof(bsx_camera_owner_v1)) return BSX_E_ARGS;
    const std::uint32_t saved_size = out->struct_size;
    *out = {};
    out->struct_size = saved_size;
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ != 0) {
        out->active = 1;
        out->flags = lease_flags_;
        const std::size_t n = (std::min)(lease_owner_.size(), std::size_t{BSX_CAMERA_MAX_OWNER - 1});
        if (n) std::memcpy(out->owner, lease_owner_.data(), n);
        out->owner[n] = '\0';
    }
    return BSX_OK;
}

bsx_result CameraManager::acquire(bsx_plugin* owner_plugin, const char* owner_label,
                                  std::uint32_t flags, bsx_camera_lease* out_lease,
                                  char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (out_lease) *out_lease = 0;
    if (!out_lease) {
        write_err(err_out, err_cap, "out_lease must be non-null");
        return BSX_E_ARGS;
    }
    if ((flags & ~kKnownAcquireFlags) != 0) {
        write_err(err_out, err_cap, "unknown bsx_camera_acquire_flags bits");
        return BSX_E_ARGS;
    }

    std::string label_clean = owner_label ? sanitize_label(owner_label, BSX_CAMERA_MAX_OWNER - 1) : std::string{};
    std::string full_owner;
    if (owner_plugin) {
        if (backend_.allow_plugin && !backend_.allow_plugin(owner_plugin)) {
            write_err(err_out, err_cap, "plugin is disabled or not accepting work");
            return BSX_E_ARGS;
        }
        std::string pname = backend_.plugin_name ? backend_.plugin_name(owner_plugin) : std::string("plugin");
        pname = sanitize_label(pname, BSX_CAMERA_MAX_OWNER - 1);
        if (pname.empty()) pname = "plugin";
        if (!label_clean.empty() && label_clean != pname) {
            full_owner = pname + ":" + label_clean;
        } else {
            full_owner = pname;
        }
        if (full_owner.size() >= BSX_CAMERA_MAX_OWNER) {
            full_owner.resize(BSX_CAMERA_MAX_OWNER - 1);
        }
    } else {
        if (label_clean.empty()) {
            write_err(err_out, err_cap, "owner_plugin or non-empty owner_label is required");
            return BSX_E_ARGS;
        }
        full_owner = label_clean;
    }

    std::string err;
    if (!ensure_hooks_ready(true, err)) {
        write_err(err_out, err_cap, err);
        return BSX_E_UNAVAILABLE;
    }
    if (backend_.has_pose_hook && !backend_.has_pose_hook()) {
        write_err(err_out, err_cap, "camera pose hook unavailable on this build");
        return BSX_E_UNAVAILABLE;
    }
    err = flags_unavailable(flags);
    if (!err.empty()) {
        write_err(err_out, err_cap, err);
        return BSX_E_UNAVAILABLE;
    }
    if (backend_.require_world_ready && !world_ready_.load(std::memory_order_acquire)) {
        write_err(err_out, err_cap, "world is not ready");
        return BSX_E_UNAVAILABLE;
    }
    if (!backend_.require_world_ready && in_title_or_load_.load(std::memory_order_acquire)) {
        write_err(err_out, err_cap, "world is loading or on title screen");
        return BSX_E_UNAVAILABLE;
    }

    bsx_camera_pose_v1 seed_pose{};
    seed_pose.struct_size = sizeof(seed_pose);
    const bool have_seed = read_pose_seqlock(seed_pose);

    bsx_camera_lease granted = 0;
    std::string log_msg;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        // Re-check plugin liveness inside state_mutex_ to close stop/acquire races.
        if (owner_plugin && backend_.allow_plugin && !backend_.allow_plugin(owner_plugin)) {
            write_err(err_out, err_cap, "plugin is disabled or not accepting work");
            return BSX_E_ARGS;
        }
        if (lease_id_ != 0) {
            write_err(err_out, err_cap, "camera already owned by " + lease_owner_);
            return BSX_E_BUSY;
        }
        if (next_lease_id_ == 0) next_lease_id_ = 1;
        granted = next_lease_id_++;
        lease_id_ = granted;
        lease_plugin_ = owner_plugin;
        lease_owner_ = full_owner;
        lease_flags_ = flags;
        lease_fov_active_ = false;
        lease_fov_deg_ = 70.0f;
        lease_roll_active_ = false;
        lease_roll_deg_ = 0.0f;
        const bool keep_preseed = (flags & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) != 0 && free_cam_preseeded_;
        free_cam_initialized_ = keep_preseed;
        free_cam_preseeded_ = false;
        free_cam_aim_.reset();
        freecam_stepped_this_frame_.store(false, std::memory_order_release);
        if (have_seed && (flags & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) == 0) {
            direct_pos_[0] = seed_pose.position[0];
            direct_pos_[1] = seed_pose.position[1];
            direct_pos_[2] = seed_pose.position[2];
            direct_fwd_[0] = seed_pose.forward[0];
            direct_fwd_[1] = seed_pose.forward[1];
            direct_fwd_[2] = seed_pose.forward[2];
            direct_right_[0] = seed_pose.right[0];
            direct_right_[1] = seed_pose.right[1];
            direct_right_[2] = seed_pose.right[2];
            direct_up_[0] = seed_pose.up[0];
            direct_up_[1] = seed_pose.up[1];
            direct_up_[2] = seed_pose.up[2];
            direct_pose_valid_ = true;
        } else {
            direct_pose_valid_ = false;
        }
        sync_hot_atomics_locked();
        log_msg = "BSX.Camera: acquired by '" + full_owner + "'";
    }
    *out_lease = granted;
    emit_log(BSX_LOG_INFO, log_msg);
    return BSX_OK;
}

bsx_result CameraManager::release(bsx_camera_lease lease) {
    if (lease == 0) return BSX_E_ARGS;
    std::string owner, log_msg;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (lease_id_ == 0 || lease_id_ != lease) return BSX_E_NOT_FOUND;
        clear_lease_locked(owner, "released", log_msg);
    }
    if (!log_msg.empty()) emit_log(BSX_LOG_INFO, log_msg);
    return BSX_OK;
}

std::uint8_t CameraManager::is_active(bsx_camera_lease lease) const noexcept {
    if (lease == 0) return 0;
    return active_lease_id_.load(std::memory_order_acquire) == lease ? 1 : 0;
}

bsx_result CameraManager::set_flags(bsx_camera_lease lease, std::uint32_t flags,
                                    char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (lease == 0) {
        write_err(err_out, err_cap, "invalid camera lease");
        return BSX_E_ARGS;
    }
    if ((flags & ~kKnownAcquireFlags) != 0) {
        write_err(err_out, err_cap, "unknown bsx_camera_acquire_flags bits");
        return BSX_E_ARGS;
    }
    const std::string unavailable = is_active(lease) ? flags_unavailable(flags) : std::string{};
    if (!unavailable.empty()) {
        write_err(err_out, err_cap, unavailable);
        return BSX_E_UNAVAILABLE;
    }
    bsx_camera_pose_v1 cur_pose{};
    cur_pose.struct_size = sizeof(cur_pose);
    const bool have_pose = read_pose_seqlock(cur_pose);

    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ == 0 || lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    const bool was_fc = (lease_flags_ & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) != 0;
    const bool now_fc = (flags & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) != 0;
    lease_flags_ = flags;
    if (was_fc && !now_fc) {
        free_cam_aim_.reset();
        if (have_pose) {
            direct_pos_[0] = free_cam_initialized_ ? free_cam_pos_[0] : cur_pose.position[0];
            direct_pos_[1] = free_cam_initialized_ ? free_cam_pos_[1] : cur_pose.position[1];
            direct_pos_[2] = free_cam_initialized_ ? free_cam_pos_[2] : cur_pose.position[2];
            direct_fwd_[0] = cur_pose.forward[0];
            direct_fwd_[1] = cur_pose.forward[1];
            direct_fwd_[2] = cur_pose.forward[2];
            direct_right_[0] = cur_pose.right[0];
            direct_right_[1] = cur_pose.right[1];
            direct_right_[2] = cur_pose.right[2];
            direct_up_[0] = cur_pose.up[0];
            direct_up_[1] = cur_pose.up[1];
            direct_up_[2] = cur_pose.up[2];
            direct_pose_valid_ = true;
        }
    } else if (!was_fc && now_fc) {
        if (direct_pose_valid_) {
            free_cam_pos_[0] = direct_pos_[0];
            free_cam_pos_[1] = direct_pos_[1];
            free_cam_pos_[2] = direct_pos_[2];
            free_cam_initialized_ = true;
        } else {
            free_cam_initialized_ = false;
        }
        free_cam_aim_.reset();
    }
    sync_hot_atomics_locked();
    return BSX_OK;
}

bsx_result CameraManager::set_pose(bsx_camera_lease lease, const float position[3],
                                   const float forward[3], const float up_opt[3],
                                   char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (lease == 0 || !finite3(position) || !finite3(forward)) {
        write_err(err_out, err_cap, "lease, finite position[3], and finite forward[3] are required");
        return BSX_E_ARGS;
    }
    if (up_opt && !finite3(up_opt)) {
        write_err(err_out, err_cap, "up_opt must contain finite numbers");
        return BSX_E_ARGS;
    }
    float fwd[3]{}, right[3]{}, up[3]{};
    if (!build_camera_basis(forward, up_opt, fwd, right, up)) {
        write_err(err_out, err_cap, "forward (and up_opt if given) must be finite nonzero vectors");
        return BSX_E_ARGS;
    }

    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ == 0 || lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    if ((lease_flags_ & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) != 0) {
        write_err(err_out, err_cap, "clear BSX_CAMERA_FLAG_FREE_CAM_CONTROLS before calling set_pose");
        return BSX_E_ARGS;
    }
    direct_pos_[0] = position[0];
    direct_pos_[1] = position[1];
    direct_pos_[2] = position[2];
    direct_fwd_[0] = fwd[0];
    direct_fwd_[1] = fwd[1];
    direct_fwd_[2] = fwd[2];
    direct_right_[0] = right[0];
    direct_right_[1] = right[1];
    direct_right_[2] = right[2];
    direct_up_[0] = up[0];
    direct_up_[1] = up[1];
    direct_up_[2] = up[2];
    direct_pose_valid_ = true;
    return BSX_OK;
}

bsx_result CameraManager::look_at(bsx_camera_lease lease, const float position_opt[3],
                                  const float target[3], const float up_opt[3],
                                  char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (lease == 0 || !finite3(target)) {
        write_err(err_out, err_cap, "lease and finite target[3] are required");
        return BSX_E_ARGS;
    }
    if (position_opt && !finite3(position_opt)) {
        write_err(err_out, err_cap, "position_opt must contain finite numbers");
        return BSX_E_ARGS;
    }
    if (up_opt && !finite3(up_opt)) {
        write_err(err_out, err_cap, "up_opt must contain finite numbers");
        return BSX_E_ARGS;
    }

    bsx_camera_pose_v1 cur_pose{};
    cur_pose.struct_size = sizeof(cur_pose);
    const bool have_live = position_opt ? false : read_pose_seqlock(cur_pose);

    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ == 0 || lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    if ((lease_flags_ & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) != 0) {
        write_err(err_out, err_cap, "clear BSX_CAMERA_FLAG_FREE_CAM_CONTROLS before calling look_at");
        return BSX_E_ARGS;
    }
    float pos[3]{};
    if (position_opt) {
        pos[0] = position_opt[0];
        pos[1] = position_opt[1];
        pos[2] = position_opt[2];
    } else if (direct_pose_valid_) {
        pos[0] = direct_pos_[0];
        pos[1] = direct_pos_[1];
        pos[2] = direct_pos_[2];
    } else if (have_live) {
        pos[0] = cur_pose.position[0];
        pos[1] = cur_pose.position[1];
        pos[2] = cur_pose.position[2];
    } else {
        write_err(err_out, err_cap, "camera pose not yet observed; pass position_opt or wait for a frame");
        return BSX_E_UNAVAILABLE;
    }
    const float dir[3] = {target[0] - pos[0], target[1] - pos[1], target[2] - pos[2]};
    float fwd[3]{}, right[3]{}, up[3]{};
    if (!build_camera_basis(dir, up_opt, fwd, right, up)) {
        write_err(err_out, err_cap, "look_at target coincides with camera position or up_opt is invalid");
        return BSX_E_ARGS;
    }
    direct_pos_[0] = pos[0];
    direct_pos_[1] = pos[1];
    direct_pos_[2] = pos[2];
    direct_fwd_[0] = fwd[0];
    direct_fwd_[1] = fwd[1];
    direct_fwd_[2] = fwd[2];
    direct_right_[0] = right[0];
    direct_right_[1] = right[1];
    direct_right_[2] = right[2];
    direct_up_[0] = up[0];
    direct_up_[1] = up[1];
    direct_up_[2] = up[2];
    direct_pose_valid_ = true;
    return BSX_OK;
}

bsx_result CameraManager::set_fov(bsx_camera_lease lease, float fov_deg,
                                  char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (lease == 0) {
        write_err(err_out, err_cap, "invalid camera lease");
        return BSX_E_ARGS;
    }
    if (!std::isfinite(fov_deg) || fov_deg < 30.0f || fov_deg > 140.0f) {
        write_err(err_out, err_cap, "fov_deg must be a finite angle in 30.0..140.0 degrees");
        return BSX_E_ARGS;
    }
    if (backend_.has_fov_hook && !backend_.has_fov_hook()) {
        write_err(err_out, err_cap, "camera FOV IDs unavailable on this build");
        return BSX_E_UNAVAILABLE;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ == 0 || lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    lease_fov_active_ = true;
    lease_fov_deg_ = fov_deg;
    sync_hot_atomics_locked();
    return BSX_OK;
}

bsx_result CameraManager::reset_fov(bsx_camera_lease lease, char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (lease == 0) {
        write_err(err_out, err_cap, "invalid camera lease");
        return BSX_E_ARGS;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ == 0 || lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    lease_fov_active_ = false;
    lease_fov_deg_ = 70.0f;
    sync_hot_atomics_locked();
    return BSX_OK;
}

bsx_result CameraManager::set_roll(bsx_camera_lease lease, float roll_deg,
                                   char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (lease == 0) {
        write_err(err_out, err_cap, "invalid camera lease");
        return BSX_E_ARGS;
    }
    if (!std::isfinite(roll_deg) || roll_deg < -180.0f || roll_deg > 180.0f) {
        write_err(err_out, err_cap, "roll_deg must be a finite angle in -180.0..180.0 degrees");
        return BSX_E_ARGS;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ == 0 || lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    lease_roll_active_ = true;
    lease_roll_deg_ = roll_deg;
    sync_hot_atomics_locked();
    return BSX_OK;
}

bsx_result CameraManager::reset_roll(bsx_camera_lease lease, char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (lease == 0) {
        write_err(err_out, err_cap, "invalid camera lease");
        return BSX_E_ARGS;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ == 0 || lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    lease_roll_active_ = false;
    lease_roll_deg_ = 0.0f;
    sync_hot_atomics_locked();
    return BSX_OK;
}

bsx_result CameraManager::set_dof(bsx_camera_lease lease, bool enabled,
                                  float focus_distance, float focal_length, float aperture, float bokeh_size,
                                  char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (lease == 0) {
        write_err(err_out, err_cap, "invalid camera lease");
        return BSX_E_ARGS;
    }
    const bsx_result checked = check_dof(true, focus_distance, focal_length, aperture, bokeh_size, err_out, err_cap);
    if (checked != BSX_OK) return checked;
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ == 0 || lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    lease_dof_ = {true, enabled, focus_distance, focal_length, aperture, bokeh_size};
    return BSX_OK;
}

bsx_result CameraManager::reset_dof(bsx_camera_lease lease, char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (lease == 0) {
        write_err(err_out, err_cap, "invalid camera lease");
        return BSX_E_ARGS;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ == 0 || lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    lease_dof_ = {};
    return BSX_OK;
}

bsx_result CameraManager::world_to_screen(const float world_pos[3],
                                          float viewport_width, float viewport_height,
                                          float out_xy_depth[3],
                                          char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (!finite3(world_pos) || !out_xy_depth ||
        !std::isfinite(viewport_width) || !std::isfinite(viewport_height) ||
        viewport_width < 1.0f || viewport_height < 1.0f) {
        write_err(err_out, err_cap, "invalid world_pos, viewport size, or output buffer");
        return BSX_E_ARGS;
    }
    bsx_camera_pose_v1 pose{};
    pose.struct_size = sizeof(pose);
    const bsx_result pr = get_pose(&pose, err_out, err_cap);
    if (pr != BSX_OK) return pr;

    const double vw = static_cast<double>(viewport_width);
    const double vh = static_cast<double>(viewport_height);
    double tan_half_x = 0.0, tan_half_y = 0.0;
    if ((pose.flags & BSX_CAMERA_POSE_HAS_PROJ) != 0 &&
        pose.proj_x > 0.05f && pose.proj_y > 0.05f) {
        tan_half_x = 1.0 / static_cast<double>(pose.proj_x);
        tan_half_y = 1.0 / static_cast<double>(pose.proj_y);
    } else {
        const double fov_deg = (std::isfinite(pose.fov_deg) && pose.fov_deg >= 10.0f && pose.fov_deg <= 165.0f)
            ? static_cast<double>(pose.fov_deg) : 65.0;
        tan_half_y = std::tan((fov_deg * kDegToRad) * 0.5);
        tan_half_x = tan_half_y * (vw / vh);
    }
    if (!std::isfinite(tan_half_x) || tan_half_x <= 1e-6 ||
        !std::isfinite(tan_half_y) || tan_half_y <= 1e-6) {
        write_err(err_out, err_cap, "invalid camera projection");
        return BSX_E_UNAVAILABLE;
    }

    const double dx = static_cast<double>(world_pos[0]) - pose.position[0];
    const double dy = static_cast<double>(world_pos[1]) - pose.position[1];
    const double dz = static_cast<double>(world_pos[2]) - pose.position[2];
    const double z_cam = dx * pose.forward[0] + dy * pose.forward[1] + dz * pose.forward[2];
    const double x_cam = dx * pose.right[0] + dy * pose.right[1] + dz * pose.right[2];
    const double y_cam = dx * pose.up[0] + dy * pose.up[1] + dz * pose.up[2];
    if (!std::isfinite(z_cam) || z_cam <= 0.01) {
        out_xy_depth[0] = 0.0f;
        out_xy_depth[1] = 0.0f;
        out_xy_depth[2] = std::isfinite(z_cam) ? static_cast<float>(z_cam) : 0.0f;
        write_err(err_out, err_cap, "world point is behind camera");
        return BSX_E_UNAVAILABLE;
    }
    const double ndc_x = x_cam / (z_cam * tan_half_x);
    const double ndc_y = y_cam / (z_cam * tan_half_y);
    out_xy_depth[0] = static_cast<float>((ndc_x * 0.5 + 0.5) * vw);
    out_xy_depth[1] = static_cast<float>((0.5 - ndc_y * 0.5) * vh);
    out_xy_depth[2] = static_cast<float>(z_cam);
    return BSX_OK;
}

// ---------------------------------------------------------------------------
// Internal BSX.Camera.Host/1 bridge for BSX.Lua
// ---------------------------------------------------------------------------

bsx_result CameraManager::host_ensure_hooks(bool full_mutators, char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    std::string err;
    if (!ensure_hooks_ready(full_mutators, err)) {
        write_err(err_out, err_cap, err);
        return BSX_E_UNAVAILABLE;
    }
    return BSX_OK;
}

bsx_result CameraManager::host_set_free_cam_speed(bsx_camera_lease lease, float speed,
                                                  char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (!std::isfinite(speed) || speed < 1.0f || speed > 200.0f) {
        write_err(err_out, err_cap, "speed must be a finite number in 1.0..200.0");
        return BSX_E_ARGS;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    // Lua scripts (such as Crimson Frame) may configure free_cam_speed before enabling
    // Free Cam, or while holding the active Free Cam lease. Refuse only when an unrelated
    // lease owns the camera.
    if (lease != 0 && lease_id_ != lease) {
        write_err(err_out, err_cap, "camera lease is not active");
        return BSX_E_NOT_FOUND;
    }
    if (lease == 0 && lease_id_ != 0 && (lease_plugin_ == nullptr || lease_plugin_ != ambient_owner_)) {
        write_err(err_out, err_cap, "camera currently owned by " + lease_owner_);
        return BSX_E_BUSY;
    }
    free_cam_speed_ = speed;
    return BSX_OK;
}

float CameraManager::host_get_free_cam_speed() const noexcept {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return free_cam_speed_;
}

bsx_result CameraManager::host_set_free_cam_pos(bsx_camera_lease lease,
                                                float x, float y, float z,
                                                bool has_direction,
                                                float fwd_x, float fwd_y, float fwd_z,
                                                char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
        write_err(err_out, err_cap, "free cam position must contain finite numbers");
        return BSX_E_ARGS;
    }
    CameraDirection dir{};
    if (has_direction && !CameraDirection::from_vector(fwd_x, fwd_y, fwd_z, dir)) {
        write_err(err_out, err_cap, "fwd_x, fwd_y, fwd_z must form a finite nonzero direction");
        return BSX_E_ARGS;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (has_direction) {
        if (lease == 0 || lease_id_ != lease || (lease_flags_ & BSX_CAMERA_FLAG_FREE_CAM_CONTROLS) == 0) {
            write_err(err_out, err_cap, "enable Free Cam before restoring a direction");
            return BSX_E_UNAVAILABLE;
        }
        free_cam_aim_.restore(dir);
    } else if (lease_id_ != 0 && lease != lease_id_) {
        write_err(err_out, err_cap, "camera currently owned by " + lease_owner_);
        return BSX_E_BUSY;
    }
    free_cam_pos_[0] = x;
    free_cam_pos_[1] = y;
    free_cam_pos_[2] = z;
    free_cam_initialized_ = true;
    if (lease_id_ == 0) free_cam_preseeded_ = true;
    return BSX_OK;
}

bsx_result CameraManager::host_set_ambient_fov(bsx_plugin* requester, bool active, float fov_deg,
                                               char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (active && (!std::isfinite(fov_deg) || fov_deg < 30.0f || fov_deg > 140.0f)) {
        write_err(err_out, err_cap, "fov must be a finite angle in 30.0..140.0 degrees");
        return BSX_E_ARGS;
    }
    std::string err;
    if (!ensure_hooks_ready(true, err)) {
        write_err(err_out, err_cap, err);
        return BSX_E_UNAVAILABLE;
    }
    if (backend_.has_fov_hook && !backend_.has_fov_hook()) {
        write_err(err_out, err_cap, "camera FOV IDs unavailable on this build");
        return BSX_E_UNAVAILABLE;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ != 0 && (requester == nullptr || lease_plugin_ != requester)) {
        write_err(err_out, err_cap, "camera currently owned by " + lease_owner_);
        return BSX_E_BUSY;
    }
    if (requester) ambient_owner_ = requester;
    ambient_fov_active_ = active;
    ambient_fov_deg_ = active ? fov_deg : 70.0f;
    sync_hot_atomics_locked();
    return BSX_OK;
}

bool CameraManager::host_get_ambient_fov(float& out_deg) const noexcept {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (!ambient_fov_active_) return false;
    out_deg = ambient_fov_deg_;
    return true;
}

bsx_result CameraManager::host_set_ambient_roll(bsx_plugin* requester, float roll_deg,
                                                char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    if (!std::isfinite(roll_deg) || roll_deg < -180.0f || roll_deg > 180.0f) {
        write_err(err_out, err_cap, "roll must be a finite angle in -180.0..180.0 degrees");
        return BSX_E_ARGS;
    }
    std::string err;
    if (!ensure_hooks_ready(true, err)) {
        write_err(err_out, err_cap, err);
        return BSX_E_UNAVAILABLE;
    }
    if (backend_.has_pose_hook && !backend_.has_pose_hook()) {
        write_err(err_out, err_cap, "camera pose ID unavailable on this build");
        return BSX_E_UNAVAILABLE;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ != 0 && (requester == nullptr || lease_plugin_ != requester)) {
        write_err(err_out, err_cap, "camera currently owned by " + lease_owner_);
        return BSX_E_BUSY;
    }
    if (requester) ambient_owner_ = requester;
    ambient_roll_deg_ = roll_deg;
    sync_hot_atomics_locked();
    return BSX_OK;
}

float CameraManager::host_get_ambient_roll() const noexcept {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return ambient_roll_deg_;
}

bsx_result CameraManager::check_dof(bool check_values, float focus_distance, float focal_length,
                                    float aperture, float bokeh_size, char* err_out, std::size_t err_cap) {
    std::string err;
    if (!ensure_hooks_ready(true, err)) {
        write_err(err_out, err_cap, err);
        return BSX_E_UNAVAILABLE;
    }
    if (backend_.has_compose_hook && !backend_.has_compose_hook()) {
        write_err(err_out, err_cap, "compose camera ID unavailable on this build");
        return BSX_E_UNAVAILABLE;
    }
    if (backend_.dof_unavailable) {
        const std::string why = backend_.dof_unavailable();
        if (!why.empty()) {
            write_err(err_out, err_cap, "depth of field unavailable: " + why);
            return BSX_E_UNAVAILABLE;
        }
    }
    if (check_values) {
        if (!std::isfinite(focus_distance) || focus_distance < 0.1f || focus_distance > 5000.0f) {
            write_err(err_out, err_cap, "focus_distance must be a finite number in 0.1..5000.0");
            return BSX_E_ARGS;
        }
        if (!std::isfinite(focal_length) || focal_length < 1.0f || focal_length > 500.0f) {
            write_err(err_out, err_cap, "focal_length must be a finite number in 1.0..500.0");
            return BSX_E_ARGS;
        }
        if (!std::isfinite(aperture) || aperture < 0.5f || aperture > 64.0f) {
            write_err(err_out, err_cap, "aperture must be a finite number in 0.5..64.0");
            return BSX_E_ARGS;
        }
        if (!std::isfinite(bokeh_size) || bokeh_size < 0.0f || bokeh_size > 32.0f) {
            write_err(err_out, err_cap, "bokeh_size must be a finite number in 0.0..32.0");
            return BSX_E_ARGS;
        }
    }
    return BSX_OK;
}

bsx_result CameraManager::host_set_dof(bsx_plugin* requester, bool override_active, bool enabled,
                                       float focus_distance, float focal_length,
                                       float aperture, float bokeh_size,
                                       char* err_out, std::size_t err_cap) {
    clear_err(err_out, err_cap);
    const bsx_result checked = check_dof(override_active, focus_distance, focal_length, aperture, bokeh_size,
                                         err_out, err_cap);
    if (checked != BSX_OK) return checked;
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (lease_id_ != 0 && (requester == nullptr || lease_plugin_ != requester)) {
        write_err(err_out, err_cap, "camera currently owned by " + lease_owner_);
        return BSX_E_BUSY;
    }
    if (requester) ambient_owner_ = requester;
    if (override_active) ambient_dof_ = {true, enabled, focus_distance, focal_length, aperture, bokeh_size};
    else ambient_dof_.active = false;
    return BSX_OK;
}

bool CameraManager::host_get_dof(bsx_camera_dof_v1* out) const noexcept {
    if (!out || out->struct_size < sizeof(bsx_camera_dof_v1)) return false;
    if (backend_.has_compose_hook && !backend_.has_compose_hook()) return false;
    const std::uint32_t saved_size = out->struct_size;
    *out = {};
    out->struct_size = saved_size;
    std::lock_guard<std::mutex> lock(state_mutex_);
    out->override_active = ambient_dof_.active ? 1 : 0;
    out->enabled = ambient_dof_.enabled ? 1 : 0;
    out->focus_distance = ambient_dof_.focus;
    out->focal_length = ambient_dof_.focal;
    out->aperture = ambient_dof_.aperture;
    out->bokeh_size = ambient_dof_.bokeh;
    out->live_valid = dof_live_valid_ ? 1 : 0;
    out->live_enabled = dof_live_enabled_ ? 1 : 0;
    out->live_focus_distance = dof_live_focus_;
    out->live_focal_length = dof_live_focal_;
    out->live_aperture = dof_live_aperture_;
    out->live_bokeh_size = dof_live_bokeh_;
    return true;
}

void CameraManager::host_reset_lua_state(bsx_plugin* requester) {
    std::string owner, log_msg;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (lease_id_ != 0 && requester != nullptr && lease_plugin_ == requester) {
            clear_lease_locked(owner, "Lua reset", log_msg);
        }
        ambient_fov_active_ = false;
        ambient_fov_deg_ = 70.0f;
        ambient_roll_deg_ = 0.0f;
        free_cam_preseeded_ = false;
        free_cam_speed_ = 20.0f;
        ambient_dof_ = {};
        dof_live_valid_ = false;
        sync_hot_atomics_locked();
    }
    if (!log_msg.empty()) emit_log(BSX_LOG_INFO, log_msg);
}

void CameraManager::host_reset_observer() noexcept {
    main_camera_ptr_.store(0, std::memory_order_release);
    transform_override_active_.store(false, std::memory_order_release);
    const std::uint64_t seq = pose_seq_.load(std::memory_order_relaxed);
    pose_seq_.store(seq + 1u, std::memory_order_release);
    pose_valid_.store(false, std::memory_order_release);
    pose_seq_.store(seq + 2u, std::memory_order_release);
    cam_dir_sign_.store(1.0f, std::memory_order_release);
    cam_dir_sign_locked_.store(false, std::memory_order_release);
    pose_has_proj_.store(false, std::memory_order_release);
    pose_proj_x_.store(0.0f, std::memory_order_relaxed);
    pose_proj_y_.store(0.0f, std::memory_order_relaxed);
    pose_fov_.store(0.0f, std::memory_order_relaxed);
    next_proj_ready_.store(false, std::memory_order_release);
    camera_kind_known_.store(false, std::memory_order_release);
}

// ---------------------------------------------------------------------------
// Static C ABI trampolines
// ---------------------------------------------------------------------------

std::uint8_t CameraManager::api_is_available(void* ctx, char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->is_available(err_out, err_cap) : 0;
}

bsx_result CameraManager::api_get_pose(void* ctx, bsx_camera_pose_v1* out,
                                       char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->get_pose(out, err_out, err_cap) : BSX_E_ARGS;
}

bsx_result CameraManager::api_get_view(void* ctx, bsx_camera_view_v1* out, char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->get_view(out, err_out, err_cap) : BSX_E_ARGS;
}

bsx_result CameraManager::api_get_player_pose(void* ctx, bsx_camera_player_pose_v1* out,
                                              char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->get_player_pose(out, err_out, err_cap) : BSX_E_ARGS;
}

bsx_result CameraManager::api_get_owner(void* ctx, bsx_camera_owner_v1* out) {
    return ctx ? static_cast<CameraManager*>(ctx)->get_owner(out) : BSX_E_ARGS;
}

bsx_result CameraManager::api_acquire(void* ctx, bsx_plugin* owner_plugin, const char* owner_label,
                                      std::uint32_t flags, bsx_camera_lease* out_lease,
                                      char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->acquire(owner_plugin, owner_label, flags, out_lease, err_out, err_cap)
               : BSX_E_ARGS;
}

bsx_result CameraManager::api_release(void* ctx, bsx_camera_lease lease) {
    return ctx ? static_cast<CameraManager*>(ctx)->release(lease) : BSX_E_ARGS;
}

std::uint8_t CameraManager::api_is_active(void* ctx, bsx_camera_lease lease) {
    return ctx ? static_cast<CameraManager*>(ctx)->is_active(lease) : 0;
}

bsx_result CameraManager::api_set_flags(void* ctx, bsx_camera_lease lease, std::uint32_t flags,
                                        char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->set_flags(lease, flags, err_out, err_cap) : BSX_E_ARGS;
}

bsx_result CameraManager::api_set_pose(void* ctx, bsx_camera_lease lease, const float position[3],
                                       const float forward[3], const float up_opt[3],
                                       char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->set_pose(lease, position, forward, up_opt, err_out, err_cap)
               : BSX_E_ARGS;
}

bsx_result CameraManager::api_look_at(void* ctx, bsx_camera_lease lease, const float position_opt[3],
                                      const float target[3], const float up_opt[3],
                                      char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->look_at(lease, position_opt, target, up_opt, err_out, err_cap)
               : BSX_E_ARGS;
}

bsx_result CameraManager::api_set_fov(void* ctx, bsx_camera_lease lease, float fov_deg,
                                      char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->set_fov(lease, fov_deg, err_out, err_cap) : BSX_E_ARGS;
}

bsx_result CameraManager::api_reset_fov(void* ctx, bsx_camera_lease lease,
                                        char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->reset_fov(lease, err_out, err_cap) : BSX_E_ARGS;
}

bsx_result CameraManager::api_set_roll(void* ctx, bsx_camera_lease lease, float roll_deg,
                                       char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->set_roll(lease, roll_deg, err_out, err_cap) : BSX_E_ARGS;
}

bsx_result CameraManager::api_reset_roll(void* ctx, bsx_camera_lease lease,
                                         char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->reset_roll(lease, err_out, err_cap) : BSX_E_ARGS;
}

bsx_result CameraManager::api_set_dof(void* ctx, bsx_camera_lease lease, std::uint8_t enabled,
                                      float focus_distance, float focal_length, float aperture, float bokeh_size,
                                      char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->set_dof(lease, enabled != 0, focus_distance, focal_length,
                                                           aperture, bokeh_size, err_out, err_cap)
               : BSX_E_ARGS;
}

bsx_result CameraManager::api_reset_dof(void* ctx, bsx_camera_lease lease, char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->reset_dof(lease, err_out, err_cap) : BSX_E_ARGS;
}

bsx_result CameraManager::api_world_to_screen(void* ctx, const float world_pos[3],
                                              float viewport_width, float viewport_height,
                                              float out_xy_depth[3], char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->world_to_screen(
                     world_pos, viewport_width, viewport_height, out_xy_depth, err_out, err_cap)
               : BSX_E_ARGS;
}

bsx_result CameraManager::api_host_ensure_hooks(void* ctx, std::uint8_t full_mutators,
                                                char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->host_ensure_hooks(full_mutators != 0, err_out, err_cap)
               : BSX_E_ARGS;
}

bsx_result CameraManager::api_host_set_free_cam_speed(void* ctx, bsx_camera_lease lease, float speed,
                                                      char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->host_set_free_cam_speed(lease, speed, err_out, err_cap)
               : BSX_E_ARGS;
}

float CameraManager::api_host_get_free_cam_speed(void* ctx) {
    return ctx ? static_cast<CameraManager*>(ctx)->host_get_free_cam_speed() : 20.0f;
}

bsx_result CameraManager::api_host_set_free_cam_pos(void* ctx, bsx_camera_lease lease,
                                                    float x, float y, float z,
                                                    std::uint8_t has_direction,
                                                    float fwd_x, float fwd_y, float fwd_z,
                                                    char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->host_set_free_cam_pos(
                     lease, x, y, z, has_direction != 0, fwd_x, fwd_y, fwd_z, err_out, err_cap)
               : BSX_E_ARGS;
}

bsx_result CameraManager::api_host_set_ambient_fov(void* ctx, bsx_plugin* requester,
                                                   std::uint8_t active, float fov_deg,
                                                   char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->host_set_ambient_fov(requester, active != 0, fov_deg, err_out, err_cap)
               : BSX_E_ARGS;
}

std::uint8_t CameraManager::api_host_get_ambient_fov(void* ctx, float* out_deg) {
    if (!ctx || !out_deg) return 0;
    return static_cast<CameraManager*>(ctx)->host_get_ambient_fov(*out_deg) ? 1 : 0;
}

bsx_result CameraManager::api_host_set_ambient_roll(void* ctx, bsx_plugin* requester, float roll_deg,
                                                    char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->host_set_ambient_roll(requester, roll_deg, err_out, err_cap)
               : BSX_E_ARGS;
}

float CameraManager::api_host_get_ambient_roll(void* ctx) {
    return ctx ? static_cast<CameraManager*>(ctx)->host_get_ambient_roll() : 0.0f;
}

bsx_result CameraManager::api_host_set_dof(void* ctx, bsx_plugin* requester,
                                           std::uint8_t override_active, std::uint8_t enabled,
                                           float focus_distance, float focal_length,
                                           float aperture, float bokeh_size,
                                           char* err_out, std::size_t err_cap) {
    return ctx ? static_cast<CameraManager*>(ctx)->host_set_dof(
                     requester, override_active != 0, enabled != 0,
                     focus_distance, focal_length, aperture, bokeh_size, err_out, err_cap)
               : BSX_E_ARGS;
}

std::uint8_t CameraManager::api_host_get_dof(void* ctx, bsx_camera_dof_v1* out) {
    return (ctx && static_cast<CameraManager*>(ctx)->host_get_dof(out)) ? 1 : 0;
}

void CameraManager::api_host_reset_lua_state(void* ctx, bsx_plugin* requester) {
    if (ctx) static_cast<CameraManager*>(ctx)->host_reset_lua_state(requester);
}

void CameraManager::api_host_reset_observer(void* ctx) {
    if (ctx) static_cast<CameraManager*>(ctx)->host_reset_observer();
}

}  // namespace bsx
