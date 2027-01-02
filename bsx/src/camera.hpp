// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <bsx/camera.h>
#include "camera_host_abi.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace bsx {

// Angles use the camera's signed forward vector, with +Y up.
struct CameraDirection {
    float yaw = 0.0f;
    float pitch = 0.0f;

    static bool from_vector(double x, double y, double z, CameraDirection& out) noexcept;
    void basis(float* forward, float* right, float* up) const noexcept;
};

// Restore once against the next native view, then follow subsequent native input
// deltas (used only for opt-in BSX_CAMERA_FLAG_FREE_CAM_CONTROLS mode).
struct CameraFreeCamAim {
    CameraDirection view{};
    CameraDirection previous{};
    bool active = false;
    bool have_previous = false;

    void reset() noexcept {
        view = {};
        previous = {};
        active = false;
        have_previous = false;
    }
    void restore(CameraDirection direction) noexcept {
        view = direction;
        active = true;
        have_previous = false;
    }
    void apply(float* matrix, float sign, float* forward, float* right, float* up) noexcept;
};

// Pure orthonormal basis builder for direct camera pose (forward + optional up).
// Returns false if forward or up_opt is non-finite or zero-length.
bool build_camera_basis(const float forward[3], const float up_opt[3],
                        float out_fwd[3], float out_right[3], float out_up[3]) noexcept;

// What a projection matrix for row vectors says about depth.
struct ProjectionDepth {
    bool perspective = false;
    bool reversed = false;      // depth 1 is near
    bool infinite_far = false;
    float near_plane = 0.0f;
    float far_plane = 0.0f;
};
ProjectionDepth read_projection_depth(const float proj[16]) noexcept;

struct CameraBackend {
    // Returns "" when allowed, or a refusal reason (for example unchecked build gate).
    std::function<std::string()> build_gate;
    // Installs native hooks on demand. full_mutators=false installs passive pose/compose
    // observers; full_mutators=true also installs FOV, transform, rotation-suppress, and
    // input-suppress hooks. Returns "" on success or an error string.
    std::function<std::string(bool full_mutators)> install_hooks;
    std::function<bool()> has_pose_hook;
    std::function<bool()> has_compose_hook;
    std::function<bool()> has_fov_hook;
    // Why the rotation or input flag, or depth of field, can't work here; "" when it can.
    std::function<std::string()> rotation_unavailable;
    std::function<std::string()> input_unavailable;
    std::function<std::string()> dof_unavailable;
    // Double-checked SEH read of controlled character world position and yaw (degrees).
    std::function<bool(double out_pos[3], bool& out_has_yaw, double& out_yaw_deg, std::string& err)> read_player_pose;
    // Fast SEH read of controlled character position for locking camera direction sign.
    std::function<bool(float& px, float& py, float& pz)> read_player_pos_fast;
    // Optional keyboard flight stepper for opt-in BSX_CAMERA_FLAG_FREE_CAM_CONTROLS mode.
    std::function<void(const float fwd[3], const float right[3], float speed,
                       float& io_x, float& io_y, float& io_z)> step_free_cam_keys;
    // Best-effort request to enable a BSX lifecycle event (FRAME, SAVE_LOAD, etc.).
    std::function<void(std::uint32_t event)> request_lifecycle_event;
    std::function<void(bsx_log_level, const std::string&)> log;
    // Validates whether a bsx_plugin* is still active / accepting work.
    std::function<bool(bsx_plugin*)> allow_plugin;
    // Returns the plugin's display name (immutable after query).
    std::function<std::string(bsx_plugin*)> plugin_name;
    // True when [BSX] WorldReady=1 (default); false falls back to live pose observation.
    bool require_world_ready = true;
};

class CameraManager {
public:
    explicit CameraManager(CameraBackend backend = {});
    CameraManager(const CameraManager&) = delete;
    CameraManager& operator=(const CameraManager&) = delete;

    void set_backend(CameraBackend backend);

    bsx_camera_service_v1* service() noexcept { return &service_; }
    bsx_camera_host_service_v1* host_service() noexcept { return &host_service_; }

    // Lock-free hint called by Loader::get_service / get_public_service when a consumer
    // discovers BSX.Camera/1 so the next FRAME arms the passive observers on the game thread.
    // The hooks that can change the camera wait for is_available() or a call that needs them.
    void note_service_queried() noexcept;

    // Called by Loader::send for game lifecycle events.
    void on_event(std::uint32_t event, const void* data);

    // Called by Loader outside Loader::mutex_ when a plugin stops, fails, or unloads.
    void on_plugin_stopped(bsx_plugin* plugin, const char* reason);

    // Native hook entry points called from camera_native.cpp (or unit tests).
    void on_write_camera_pose(float mat[16], float wpos[3],
                              bool have_cell, std::int32_t cell[3],
                              bool have_clocal, float clocal[3],
                              bool& out_update_cell_local,
                              bool& out_modified_mat) noexcept;
    void on_compose_camera_pre(bool is_main_vr, std::uintptr_t composed_cam) noexcept;
    // The main camera's whole projection matrix; the pose write that follows publishes it with the view matrix.
    void on_main_projection(const float proj[16]) noexcept;
    // Whether the main view is using the photo mode camera. `known` is false when that can't be told.
    void on_main_camera_kind(bool known, bool photo) noexcept;
    bool photo_mode(bool& out) const noexcept;
    struct ComposePostResult {
        bool sync_mat1_full = false;
        float mat1_full[16]{};
        bool sync_mat1_translation = false;
        float trans_pos[3]{};
        bool dof_override_active = false;
        bool dof_enabled = false;
        float dof_focus = 5.0f;
        float dof_focal = 35.0f;
        float dof_aperture = 2.8f;
        float dof_bokeh = 4.0f;
    };
    void on_compose_camera_post_begin(bool is_main_vr, ComposePostResult& out) noexcept;
    void on_compose_camera_post_observe(float live_fov,
                                        bool has_proj, float proj_x, float proj_y,
                                        bool dof_valid, bool dof_enabled,
                                        float dof_focus, float dof_focal,
                                        float dof_aperture, float dof_bokeh) noexcept;
    bool on_get_camera_transform(std::uintptr_t cam, float& out_x, float& out_y, float& out_z) const noexcept;

    // Lock-free hot-path atomic queries for native hooks.
    bool should_override_fov(float& out_deg) const noexcept;
    bool should_suppress_rotation() const noexcept { return suppress_rotation_.load(std::memory_order_acquire); }
    bool should_suppress_input() const noexcept { return suppress_input_.load(std::memory_order_acquire); }

    // Public C ABI operations.
    std::uint8_t is_available(char* err_out, std::size_t err_cap);
    bsx_result get_pose(bsx_camera_pose_v1* out, char* err_out, std::size_t err_cap);
    bsx_result get_view(bsx_camera_view_v1* out, char* err_out, std::size_t err_cap);
    bsx_result get_player_pose(bsx_camera_player_pose_v1* out, char* err_out, std::size_t err_cap);
    bsx_result get_owner(bsx_camera_owner_v1* out);
    bsx_result acquire(bsx_plugin* owner_plugin, const char* owner_label, std::uint32_t flags,
                       bsx_camera_lease* out_lease, char* err_out, std::size_t err_cap);
    bsx_result release(bsx_camera_lease lease);
    std::uint8_t is_active(bsx_camera_lease lease) const noexcept;
    bsx_result set_flags(bsx_camera_lease lease, std::uint32_t flags,
                         char* err_out, std::size_t err_cap);
    bsx_result set_pose(bsx_camera_lease lease, const float position[3],
                        const float forward[3], const float up_opt[3],
                        char* err_out, std::size_t err_cap);
    bsx_result look_at(bsx_camera_lease lease, const float position_opt[3],
                       const float target[3], const float up_opt[3],
                       char* err_out, std::size_t err_cap);
    bsx_result set_fov(bsx_camera_lease lease, float fov_deg,
                       char* err_out, std::size_t err_cap);
    bsx_result reset_fov(bsx_camera_lease lease, char* err_out, std::size_t err_cap);
    bsx_result set_roll(bsx_camera_lease lease, float roll_deg,
                        char* err_out, std::size_t err_cap);
    bsx_result reset_roll(bsx_camera_lease lease, char* err_out, std::size_t err_cap);
    bsx_result set_dof(bsx_camera_lease lease, bool enabled,
                       float focus_distance, float focal_length, float aperture, float bokeh_size,
                       char* err_out, std::size_t err_cap);
    bsx_result reset_dof(bsx_camera_lease lease, char* err_out, std::size_t err_cap);
    bsx_result world_to_screen(const float world_pos[3],
                               float viewport_width, float viewport_height,
                               float out_xy_depth[3],
                               char* err_out, std::size_t err_cap);

    // Internal BSX.Camera.Host/1 operations (for BSX.Lua).
    bsx_result host_ensure_hooks(bool full_mutators, char* err_out, std::size_t err_cap);
    bsx_result host_set_free_cam_speed(bsx_camera_lease lease, float speed,
                                       char* err_out, std::size_t err_cap);
    float host_get_free_cam_speed() const noexcept;
    bsx_result host_set_free_cam_pos(bsx_camera_lease lease,
                                     float x, float y, float z,
                                     bool has_direction,
                                     float fwd_x, float fwd_y, float fwd_z,
                                     char* err_out, std::size_t err_cap);
    bsx_result host_set_ambient_fov(bsx_plugin* requester, bool active, float fov_deg,
                                    char* err_out, std::size_t err_cap);
    bool host_get_ambient_fov(float& out_deg) const noexcept;
    bsx_result host_set_ambient_roll(bsx_plugin* requester, float roll_deg,
                                     char* err_out, std::size_t err_cap);
    float host_get_ambient_roll() const noexcept;
    bsx_result host_set_dof(bsx_plugin* requester, bool override_active, bool enabled,
                            float focus_distance, float focal_length,
                            float aperture, float bokeh_size,
                            char* err_out, std::size_t err_cap);
    bool host_get_dof(bsx_camera_dof_v1* out) const noexcept;
    void host_reset_lua_state(bsx_plugin* requester);
    void host_reset_observer() noexcept;

private:
    static std::uint32_t current_thread_id() noexcept;
    // Why `flags` asks for suppression this build or hook set can't give; "" when it can.
    std::string flags_unavailable(std::uint32_t flags) const;
    bool ensure_hooks_ready(bool full_mutators, std::string& err);
    void request_lifecycle_events_once();
    void sync_hot_atomics_locked() noexcept;
    bsx_result check_dof(bool check_values, float focus_distance, float focal_length, float aperture,
                         float bokeh_size, char* err_out, std::size_t err_cap);
    void clear_lease_locked(std::string& out_released_owner, const char* reason_tag,
                            std::string& out_log_msg);
    bool read_pose_seqlock(bsx_camera_pose_v1& out) const noexcept;
    bool read_view_seqlock(bsx_camera_view_v1& out) const noexcept;
    void write_pose_seqlock(const float wpos[3], const float fwd[3],
                            const float right[3], const float up[3],
                            float roll_deg, const float view[16]) noexcept;
    void emit_log(bsx_log_level level, const std::string& msg) const;

    // Static C ABI trampolines.
    static std::uint8_t api_is_available(void* ctx, char* err_out, std::size_t err_cap);
    static bsx_result api_get_pose(void* ctx, bsx_camera_pose_v1* out, char* err_out, std::size_t err_cap);
    static bsx_result api_get_player_pose(void* ctx, bsx_camera_player_pose_v1* out, char* err_out, std::size_t err_cap);
    static bsx_result api_get_owner(void* ctx, bsx_camera_owner_v1* out);
    static bsx_result api_acquire(void* ctx, bsx_plugin* owner_plugin, const char* owner_label,
                                  std::uint32_t flags, bsx_camera_lease* out_lease,
                                  char* err_out, std::size_t err_cap);
    static bsx_result api_release(void* ctx, bsx_camera_lease lease);
    static std::uint8_t api_is_active(void* ctx, bsx_camera_lease lease);
    static bsx_result api_set_flags(void* ctx, bsx_camera_lease lease, std::uint32_t flags,
                                    char* err_out, std::size_t err_cap);
    static bsx_result api_set_pose(void* ctx, bsx_camera_lease lease, const float position[3],
                                   const float forward[3], const float up_opt[3],
                                   char* err_out, std::size_t err_cap);
    static bsx_result api_look_at(void* ctx, bsx_camera_lease lease, const float position_opt[3],
                                  const float target[3], const float up_opt[3],
                                  char* err_out, std::size_t err_cap);
    static bsx_result api_set_fov(void* ctx, bsx_camera_lease lease, float fov_deg,
                                  char* err_out, std::size_t err_cap);
    static bsx_result api_reset_fov(void* ctx, bsx_camera_lease lease, char* err_out, std::size_t err_cap);
    static bsx_result api_set_roll(void* ctx, bsx_camera_lease lease, float roll_deg,
                                   char* err_out, std::size_t err_cap);
    static bsx_result api_reset_roll(void* ctx, bsx_camera_lease lease, char* err_out, std::size_t err_cap);
    static bsx_result api_set_dof(void* ctx, bsx_camera_lease lease, std::uint8_t enabled,
                                  float focus_distance, float focal_length, float aperture, float bokeh_size,
                                  char* err_out, std::size_t err_cap);
    static bsx_result api_reset_dof(void* ctx, bsx_camera_lease lease, char* err_out, std::size_t err_cap);
    static bsx_result api_world_to_screen(void* ctx, const float world_pos[3],
                                          float viewport_width, float viewport_height,
                                          float out_xy_depth[3], char* err_out, std::size_t err_cap);

    static bsx_result api_get_view(void* ctx, bsx_camera_view_v1* out, char* err_out, std::size_t err_cap);

    static bsx_result api_host_ensure_hooks(void* ctx, std::uint8_t full_mutators,
                                            char* err_out, std::size_t err_cap);
    static bsx_result api_host_set_free_cam_speed(void* ctx, bsx_camera_lease lease, float speed,
                                                  char* err_out, std::size_t err_cap);
    static float api_host_get_free_cam_speed(void* ctx);
    static bsx_result api_host_set_free_cam_pos(void* ctx, bsx_camera_lease lease,
                                                float x, float y, float z,
                                                std::uint8_t has_direction,
                                                float fwd_x, float fwd_y, float fwd_z,
                                                char* err_out, std::size_t err_cap);
    static bsx_result api_host_set_ambient_fov(void* ctx, bsx_plugin* requester,
                                               std::uint8_t active, float fov_deg,
                                               char* err_out, std::size_t err_cap);
    static std::uint8_t api_host_get_ambient_fov(void* ctx, float* out_deg);
    static bsx_result api_host_set_ambient_roll(void* ctx, bsx_plugin* requester, float roll_deg,
                                                char* err_out, std::size_t err_cap);
    static float api_host_get_ambient_roll(void* ctx);
    static bsx_result api_host_set_dof(void* ctx, bsx_plugin* requester,
                                       std::uint8_t override_active, std::uint8_t enabled,
                                       float focus_distance, float focal_length,
                                       float aperture, float bokeh_size,
                                       char* err_out, std::size_t err_cap);
    static std::uint8_t api_host_get_dof(void* ctx, bsx_camera_dof_v1* out);
    static void api_host_reset_lua_state(void* ctx, bsx_plugin* requester);
    static void api_host_reset_observer(void* ctx);

    CameraBackend backend_{};
    bsx_camera_service_v1 service_{};
    bsx_camera_host_service_v1 host_service_{};

    // Hook/lifecycle installation lock (strictly separate from state_mutex_).
    std::mutex install_mutex_;
    std::atomic<bool> arm_requested_{false};
    std::atomic<bool> want_full_mutators_{false};
    std::atomic<bool> observer_hooks_ready_{false};
    std::atomic<bool> mutator_hooks_ready_{false};
    std::atomic<bool> install_failed_{false};
    bool lifecycle_requested_ = false;
    std::string last_install_error_;

    // Game-thread and world lifecycle tracking.
    std::atomic<std::uint32_t> game_thread_id_{0};
    std::atomic<bool> world_ready_{false};
    std::atomic<bool> in_title_or_load_{false};

    // Leaf state lock protecting lease ownership, target pose, FreeCamAim, ambient FOV/roll, DOF.
    mutable std::mutex state_mutex_;
    bsx_camera_lease next_lease_id_ = 1;
    bsx_camera_lease lease_id_ = 0;
    bsx_plugin* lease_plugin_ = nullptr;
    std::string lease_owner_;
    std::uint32_t lease_flags_ = BSX_CAMERA_FLAG_NONE;
    std::string last_release_reason_;

    // Direct-pose state (when lease is active without BSX_CAMERA_FLAG_FREE_CAM_CONTROLS).
    bool direct_pose_valid_ = false;
    float direct_pos_[3]{0.0f, 0.0f, 0.0f};
    float direct_fwd_[3]{0.0f, 0.0f, 1.0f};
    float direct_right_[3]{1.0f, 0.0f, 0.0f};
    float direct_up_[3]{0.0f, 1.0f, 0.0f};

    // Opt-in Free Cam state (when lease has BSX_CAMERA_FLAG_FREE_CAM_CONTROLS).
    bool free_cam_initialized_ = false;
    bool free_cam_preseeded_ = false;
    float free_cam_pos_[3]{0.0f, 0.0f, 0.0f};
    float free_cam_speed_ = 20.0f;
    CameraFreeCamAim free_cam_aim_{};
    std::atomic<bool> freecam_stepped_this_frame_{false};

    struct DofValues {
        bool active = false;
        bool enabled = false;
        float focus = 5.0f;
        float focal = 35.0f;
        float aperture = 2.8f;
        float bokeh = 4.0f;
    };

    // Lease-owned FOV, roll and DOF.
    bool lease_fov_active_ = false;
    float lease_fov_deg_ = 70.0f;
    bool lease_roll_active_ = false;
    float lease_roll_deg_ = 0.0f;
    DofValues lease_dof_;

    // Ambient BSX.Lua FOV, roll, and DOF (active when no external plugin holds a lease).
    bsx_plugin* ambient_owner_ = nullptr;
    bool ambient_fov_active_ = false;
    float ambient_fov_deg_ = 70.0f;
    float ambient_roll_deg_ = 0.0f;

    DofValues ambient_dof_;
    bool dof_live_valid_ = false;
    bool dof_live_enabled_ = false;
    float dof_live_focus_ = 0.0f;
    float dof_live_focal_ = 0.0f;
    float dof_live_aperture_ = 0.0f;
    float dof_live_bokeh_ = 0.0f;

    // Hot-path lock-free atomics consumed by detours.
    std::atomic<bool> active_lease_flag_{false};
    std::atomic<bsx_camera_lease> active_lease_id_{0};
    std::atomic<bool> effective_fov_active_{false};
    std::atomic<float> effective_fov_deg_{70.0f};
    std::atomic<float> effective_roll_deg_{0.0f};
    std::atomic<bool> suppress_rotation_{false};
    std::atomic<bool> suppress_input_{false};

    // Transform/camera identity atomics for ICamera::GetTransform & ComposeCamera.
    std::atomic<std::uintptr_t> main_camera_ptr_{0};
    std::atomic<bool> transform_override_active_{false};
    std::atomic<float> transform_override_x_{0.0f};
    std::atomic<float> transform_override_y_{0.0f};
    std::atomic<float> transform_override_z_{0.0f};

    // Direction sign detection.
    std::atomic<float> cam_dir_sign_{1.0f};
    std::atomic<bool> cam_dir_sign_locked_{false};

    // Lock-free seqlock pose cache.
    std::atomic<std::uint64_t> pose_seq_{0};
    std::atomic<std::uint64_t> pose_write_count_{0};
    std::atomic<bool> pose_valid_{false};
    std::atomic<float> pose_x_{0.0f}, pose_y_{0.0f}, pose_z_{0.0f};
    std::atomic<float> pose_fwd_x_{0.0f}, pose_fwd_y_{0.0f}, pose_fwd_z_{1.0f};
    std::atomic<float> pose_right_x_{1.0f}, pose_right_y_{0.0f}, pose_right_z_{0.0f};
    std::atomic<float> pose_up_x_{0.0f}, pose_up_y_{1.0f}, pose_up_z_{0.0f};
    std::atomic<float> pose_fov_{0.0f};
    std::atomic<float> pose_roll_{0.0f};
    std::atomic<bool> pose_has_proj_{false};
    std::atomic<float> pose_proj_x_{0.0f}, pose_proj_y_{0.0f};
    std::atomic<float> pose_view_[16]{};
    std::atomic<float> pose_proj_[16]{};
    std::atomic<bool> pose_has_full_proj_{false};

    // Written by the compose hook, taken by the pose write of the same camera update.
    std::atomic<float> next_proj_[16]{};
    std::atomic<bool> next_proj_ready_{false};

    std::atomic<bool> camera_kind_known_{false};
    std::atomic<bool> photo_camera_{false};
};

}  // namespace bsx
