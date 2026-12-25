// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include "photo_pose_core.hpp"
#include "script_lights.hpp"
#include <cstdint>
#include <string>
#include <string_view>

namespace bsx::lua::photo_pose_runtime {

struct PhotoAvailability {
    bool poses = false;
    bool expressions = false;
    bool look_at = false;
    bool transform = false;
    bool idle_props = false;
    bool bones = false;
    bool cloth = false;
    bool world_speed = false;
    bool lights = false;
};

struct PhotoStatus {
    bool pose_active = false;
    bool pose_paused = false;
    float pose_speed = 1.0f;
    float pose_time_sec = 0.0f;
    float pose_duration_sec = 0.0f;
    float scrub_norm = 0.0f;
    char clip_path[240]{};
    char clip_status[32]{"idle"};
    char clip_error[192]{};
    int32_t expression_idx = 0;
    int32_t look_at_mode = 0;
    float look_at_strength = 1.0f;
    bool hide_idle_props = false;
    float yaw_deg = 0.0f;
    float offset_x = 0.0f;
    float offset_z = 0.0f;
    bool world_frozen = false;
    float world_speed = 1.0f;
    bool cloth_freeze = false;
    bool cloth_wind_override = false;
    float cloth_wind_dir_deg = 90.0f;
    float cloth_wind_speed = 8.0f;
    float cloth_wind_lift = 0.0f;
    bool cloth_gravity_override = false;
    float cloth_gravity_scale = 1.0f;
    bool gizmo_active = false;
    bool anatomical_limits = true;
    int32_t selected_bone = 4;
    bool lantern_suppressed = false;
    bool light_enabled[photo_pose_core::kStudioLightCount]{};
};

struct PhotoBonesSnapshot {
    bool valid = false;
    uint32_t resolved_count = 0;
    int32_t selected_slot = 4;
    photo_pose_core::Vec3 positions[photo_pose_core::kBoneCount]{};
    photo_pose_core::Vec3 sel_x{1.0f, 0.0f, 0.0f};
    photo_pose_core::Vec3 sel_y{0.0f, 1.0f, 0.0f};
    photo_pose_core::Vec3 sel_z{0.0f, 0.0f, 1.0f};
    uint64_t seq = 0;
};

struct PhotoBoneGizmoUpdate {
    bool has_visible = false;
    bool visible = false;
    bool has_selected_bone = false;
    int32_t selected_bone = 4;
    bool has_anatomical_limits = false;
    bool anatomical_limits = true;
    bool has_bone_pyr = false;
    int32_t pyr_bone = 4;
    float pitch_deg = 0.0f;
    float yaw_deg = 0.0f;
    float roll_deg = 0.0f;
    uint32_t bone_pyr_mask = 0;
    float bone_pyr[photo_pose_core::kBoneCount][3]{};
    bool has_root_offset = false;
    float root_x = 0.0f;
    float root_y = 0.0f;
    float root_z = 0.0f;
};

struct PhotoClothUpdate {
    bool has_freeze = false;
    bool freeze = false;
    bool has_wind = false;
    bool wind_override = false;
    float wind_dir_deg = 90.0f;
    float wind_speed = 8.0f;
    float wind_lift = 0.0f;
    bool has_gravity = false;
    bool gravity_override = false;
    float gravity_scale = 1.0f;
    bool reset_cloth = false;
};

PhotoAvailability availability() noexcept;
PhotoStatus status() noexcept;
PhotoBonesSnapshot bones() noexcept;

bool play_pose(std::string_view clip_path,
               bool has_speed, float speed,
               bool has_paused, bool paused,
               std::string& error);
bool stop_pose(std::string& error);
bool set_pose_control(bool has_paused, bool paused,
                      bool has_speed, float speed,
                      bool has_scrub, float scrub_norm,
                      std::string& error);
bool set_expression(int32_t expr_idx, std::string& error);
bool set_look_at(int32_t mode, bool has_strength, float strength, std::string& error);
bool set_character_transform(bool has_yaw, float yaw_deg,
                             bool has_ox, float offset_x,
                             bool has_oz, float offset_z,
                             bool reset_transform,
                             std::string& error);
bool set_idle_props(bool has_hide, bool hide, bool clear_now, std::string& error);
bool set_bone_gizmo(const PhotoBoneGizmoUpdate& upd, std::string& error);
bool clear_bones(std::string& error);
bool set_ik_target(int32_t chain, float x, float y, float z, std::string& error);
bool clear_ik(int32_t chain, std::string& error);
bool set_cloth(const PhotoClothUpdate& upd, std::string& error);
bool reset_cloth(std::string& error);
bool set_world_speed(bool active, float speed, bool frozen, std::string& error);
// What set_world_speed has in force: 0 stops the world, 1 is off.
float world_speed_override() noexcept;
// Asked on every frame before a speed is applied; false leaves the game's timer alone for that frame.
void set_world_speed_gate(bool (*gate)(float speed) noexcept) noexcept;
bool set_light(int32_t slot, const photo_pose_core::StudioLightState& state, std::string& error);
bool set_lantern_suppressed(bool suppressed, std::string& error);

// game.lights. `owner` is one load of one script. A light ends by itself; reset_overrides doesn't touch them.
bool spawn_script_light(uint64_t owner, const script_lights::Spec& spec, uint64_t& id, std::string& error);
bool change_script_light(uint64_t owner, uint64_t id, const script_lights::Change& change);
bool stop_script_light(uint64_t owner, uint64_t id, float fade);
bool script_light_alive(uint64_t owner, uint64_t id);
uint32_t stop_script_lights(uint64_t owner, float fade); // how many were still on
void clear_script_lights() noexcept;                     // every script's: the world is going away

void tick_frame() noexcept;
void reset_overrides(bool restore_live_actor = false) noexcept;
void shutdown() noexcept;

}  // namespace bsx::lua::photo_pose_runtime
