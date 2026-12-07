// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstdint>
#include <string>

namespace bsx::lua::camera_input_runtime {

struct CameraRigSnapshot {
    float distance_scale = 1.0f;
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float offset_z = 0.0f;
    float yaw_speed_scale = 1.0f;
    float pitch_speed_scale = 1.0f;
    bool has_input_damping = false;
    float input_damping = 0.0f;
    bool has_pivot_smoothing = false;
    float pivot_smoothing = 0.0f;
    float sway_scale = 1.0f;
    bool pitch_zoom = true;
    bool camera_shake = true;
};

struct GamepadCameraSnapshot {
    float sensitivity_x = 1.0f;
    float sensitivity_y = 1.0f;
    bool has_inner_deadzone = false;
    float inner_deadzone = 0.15f;
    float outer_deadzone = 0.0f;
    float curve = 1.0f;
    bool native_deadzone_available = false;
};

void reset() noexcept;

// Individual setters / getters backed by tracked gameplay tweaks and hooks
bool set_distance_scale(float scale, std::string& error);
float get_distance_scale() noexcept;
bool set_offset_x(float v, std::string& error);
float get_offset_x() noexcept;
bool set_offset_y(float v, std::string& error);
float get_offset_y() noexcept;
bool set_offset_z(float v, std::string& error);
float get_offset_z() noexcept;
bool set_yaw_speed(float scale, std::string& error);
float get_yaw_speed() noexcept;
bool set_pitch_speed(float scale, std::string& error);
float get_pitch_speed() noexcept;
bool set_input_damping(bool active, float v, std::string& error);
bool get_input_damping(float& out_v) noexcept;
bool set_pivot_smoothing(bool active, float v, std::string& error);
bool get_pivot_smoothing(float& out_v) noexcept;
bool set_sway_scale(float scale, std::string& error);
float get_sway_scale() noexcept;
bool set_pitch_zoom(bool enabled, std::string& error);
bool get_pitch_zoom() noexcept;
bool set_camera_shake(bool enabled, std::string& error);
bool get_camera_shake() noexcept;

bool get_camera_rig(CameraRigSnapshot& out) noexcept;

bool set_gamepad_sensitivity_x(float scale, std::string& error);
float get_gamepad_sensitivity_x() noexcept;
bool set_gamepad_sensitivity_y(float scale, std::string& error);
float get_gamepad_sensitivity_y() noexcept;
bool set_gamepad_inner_deadzone(bool active, float dz, std::string& error);
bool get_gamepad_inner_deadzone(float& out_dz) noexcept;
bool set_gamepad_outer_deadzone(float dz, std::string& error);
float get_gamepad_outer_deadzone() noexcept;
bool set_gamepad_curve(float curve, std::string& error);
float get_gamepad_curve() noexcept;

bool get_gamepad_camera(GamepadCameraSnapshot& out) noexcept;

// Composable hook channel scales
bool set_distance_hook_scale(float scale, std::string& error);
bool set_turn_speed_hook_scale(float scale, std::string& error);
bool set_gamepad_sens_hook_scale(float scale, std::string& error);

} // namespace bsx::lua::camera_input_runtime
