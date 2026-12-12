// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace bsx::lua::photo_pose_core {

inline constexpr int kBoneCount = 19;
inline constexpr int kIkChainCount = 5;
inline constexpr int kLookCount = 4;
inline constexpr int kEmotionCount = 23;
inline constexpr int kStudioLightCount = 3;
inline constexpr int kMaxEmittersPerStudioLight = 9;
inline constexpr bool kDefaultHideIdleProps = false;
inline constexpr float kLanternSuppressRadius = 1.65f;
inline constexpr float kDegToRad = 0.017453292519943295f;
inline constexpr float kRadToDeg = 57.29577951308232f;

inline constexpr const char* kLookNames[kLookCount] = {"Off", "Eyes", "Head", "All"};

// 23 emotion names matching engine EmotionAnimationSet descriptors.
inline constexpr const char* kEmotionNames[kEmotionCount] = {
    "normal", "happy", "Embarrassed", "anger", "uneasy", "injury", "sadness",
    "normal_V1", "normal_V5", "smug", "arrogant", "calm", "boring", "CloseEye",
    "Crowd", "Crowd_Anger", "Crowd_Happy", "Crowd_Sadness", "Get_Hit", "Worry",
    "Fear", "Rage", "Attack"
};

struct BoneSlotSpec {
    const char* display;
    int parent_slot;
    const char* primary_name;
    const char* fallback_name;
};

inline constexpr BoneSlotSpec kBoneSlots[kBoneCount] = {
    {"Pelvis",     -1, "Bip01 Pelvis",     nullptr},
    {"Spine",       0, "Bip01 Spine",      nullptr},
    {"Chest",       1, "Bip01 Spine1",     "Bip01 Spine2"},
    {"Neck",        2, "Bip01 Neck1",      "Bip01 Neck"},
    {"Head",        3, "Bip01 Head",       nullptr},
    {"L Clavicle",  2, "Bip01 L Clavicle", nullptr},
    {"L UpperArm",  5, "Bip01 L UpperArm", nullptr},
    {"L Forearm",   6, "Bip01 L Forearm",  nullptr},
    {"L Hand",      7, "Bip01 L Hand",     nullptr},
    {"R Clavicle",  2, "Bip01 R Clavicle", nullptr},
    {"R UpperArm",  9, "Bip01 R UpperArm", nullptr},
    {"R Forearm",  10, "Bip01 R Forearm",  nullptr},
    {"R Hand",     11, "Bip01 R Hand",     nullptr},
    {"L Thigh",     0, "Bip01 L Thigh",    nullptr},
    {"L Calf",     13, "Bip01 L Calf",     nullptr},
    {"L Foot",     14, "Bip01 L Foot",     nullptr},
    {"R Thigh",     0, "Bip01 R Thigh",    nullptr},
    {"R Calf",     16, "Bip01 R Calf",     nullptr},
    {"R Foot",     17, "Bip01 R Foot",     nullptr},
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct Mat44 {
    float m[4][4]{};
};

inline float clampf(float v, float lo, float hi) noexcept {
    if (!std::isfinite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}

inline int clampi(int v, int lo, int hi) noexcept {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline Vec3 vec3_add(const Vec3& a, const Vec3& b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline Vec3 vec3_sub(const Vec3& a, const Vec3& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

inline Vec3 vec3_scale(const Vec3& a, float s) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}

inline float vec3_dot(const Vec3& a, const Vec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 vec3_cross(const Vec3& a, const Vec3& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

inline float vec3_len(const Vec3& v) noexcept {
    return std::sqrt(vec3_dot(v, v));
}

inline Vec3 vec3_normalize(const Vec3& v, const Vec3& fallback = {0.0f, 0.0f, 1.0f}) noexcept {
    const float len = vec3_len(v);
    if (!(len > 1e-6f) || !std::isfinite(len)) return fallback;
    const float inv = 1.0f / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

inline Mat44 mat44_identity() noexcept {
    Mat44 r{};
    r.m[0][0] = 1.0f;
    r.m[1][1] = 1.0f;
    r.m[2][2] = 1.0f;
    r.m[3][3] = 1.0f;
    return r;
}

// Row-major row-vector matrix product: C = A * B.
inline Mat44 mat44_mul(const Mat44& a, const Mat44& b) noexcept {
    Mat44 c{};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            c.m[i][j] = a.m[i][0] * b.m[0][j] +
                        a.m[i][1] * b.m[1][j] +
                        a.m[i][2] * b.m[2][j] +
                        a.m[i][3] * b.m[3][j];
        }
    }
    return c;
}

// Transforms a direction by M's upper 3x3 using row-vector convention: v * M.
inline Vec3 mat44_transform_dir(const Mat44& m, const Vec3& v) noexcept {
    return {
        v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0],
        v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
        v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2],
    };
}

inline Quat quat_identity() noexcept {
    return {0.0f, 0.0f, 0.0f, 1.0f};
}

inline Quat quat_normalize(const Quat& q) noexcept {
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(n > 1e-6f) || !std::isfinite(n)) return quat_identity();
    const float inv = 1.0f / n;
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

inline Quat quat_slerp(const Quat& a_in, const Quat& b_in, float t_in) noexcept {
    const float t = clampf(t_in, 0.0f, 1.0f);
    Quat a = quat_normalize(a_in);
    Quat b = quat_normalize(b_in);
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0f) {
        b = {-b.x, -b.y, -b.z, -b.w};
        dot = -dot;
    }
    if (dot > 0.9995f) {
        return quat_normalize({
            a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t,
            a.w + (b.w - a.w) * t,
        });
    }
    const float theta_0 = std::acos(clampf(dot, -1.0f, 1.0f));
    const float sin_0 = std::sin(theta_0);
    if (!(sin_0 > 1e-6f)) return a;
    const float theta = theta_0 * t;
    const float s0 = std::sin(theta_0 - theta) / sin_0;
    const float s1 = std::sin(theta) / sin_0;
    return {
        a.x * s0 + b.x * s1,
        a.y * s0 + b.y * s1,
        a.z * s0 + b.z * s1,
        a.w * s0 + b.w * s1,
    };
}

inline Quat quat_from_to(const Vec3& u_in, const Vec3& v_in) noexcept {
    const Vec3 u = vec3_normalize(u_in);
    const Vec3 v = vec3_normalize(v_in);
    const float d = clampf(vec3_dot(u, v), -1.0f, 1.0f);
    if (d > 0.99999f) return quat_identity();
    if (d < -0.99999f) {
        Vec3 perp = vec3_cross({1.0f, 0.0f, 0.0f}, u);
        if (vec3_len(perp) < 1e-3f) perp = vec3_cross({0.0f, 1.0f, 0.0f}, u);
        perp = vec3_normalize(perp);
        return {perp.x, perp.y, perp.z, 0.0f};
    }
    const Vec3 c = vec3_cross(u, v);
    return quat_normalize({c.x, c.y, c.z, 1.0f + d});
}

inline void quat_to_mat3x3(const Quat& q_in, float out[3][3]) noexcept {
    const Quat q = quat_normalize(q_in);
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float xw = q.x * q.w;
    const float yw = q.y * q.w;
    const float zw = q.z * q.w;

    out[0][0] = 1.0f - 2.0f * (yy + zz);
    out[0][1] = 2.0f * (xy + zw);
    out[0][2] = 2.0f * (xz - yw);

    out[1][0] = 2.0f * (xy - zw);
    out[1][1] = 1.0f - 2.0f * (xx + zz);
    out[1][2] = 2.0f * (yz + xw);

    out[2][0] = 2.0f * (xz + yw);
    out[2][1] = 2.0f * (yz - xw);
    out[2][2] = 1.0f - 2.0f * (xx + yy);
}

inline void euler_deg_to_mat3x3(float pitch_deg, float yaw_deg, float roll_deg, float out[3][3]) noexcept {
    const float px = pitch_deg * kDegToRad;
    const float py = yaw_deg * kDegToRad;
    const float pz = roll_deg * kDegToRad;

    const float cx = std::cos(px), sx = std::sin(px);
    const float cy = std::cos(py), sy = std::sin(py);
    const float cz = std::cos(pz), sz = std::sin(pz);

    const float rx[3][3] = {
        {1.0f, 0.0f, 0.0f},
        {0.0f, cx, sx},
        {0.0f, -sx, cx},
    };
    const float ry[3][3] = {
        {cy, 0.0f, -sy},
        {0.0f, 1.0f, 0.0f},
        {sy, 0.0f, cy},
    };
    const float rz[3][3] = {
        {cz, sz, 0.0f},
        {-sz, cz, 0.0f},
        {0.0f, 0.0f, 1.0f},
    };

    float zy[3][3]{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            zy[i][j] = rz[i][0] * ry[0][j] + rz[i][1] * ry[1][j] + rz[i][2] * ry[2][j];
        }
    }
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out[i][j] = zy[i][0] * rx[0][j] + zy[i][1] * rx[1][j] + zy[i][2] * rx[2][j];
        }
    }
}

inline void apply_local_prerot_3x3(Mat44& local_mat, const float r[3][3]) noexcept {
    float orig[3][3]{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) orig[i][j] = local_mat.m[i][j];
    }
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            local_mat.m[i][j] = r[i][0] * orig[0][j] + r[i][1] * orig[1][j] + r[i][2] * orig[2][j];
        }
    }
}

inline void apply_world_delta_to_local(Mat44& local_mat, const Mat44& world_mat, const float r_world[3][3]) noexcept {
    float bw[3][3]{};
    for (int i = 0; i < 3; ++i) {
        const Vec3 row = vec3_normalize({world_mat.m[i][0], world_mat.m[i][1], world_mat.m[i][2]},
                                        i == 0 ? Vec3{1.0f, 0.0f, 0.0f}
                                               : (i == 1 ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f}));
        bw[i][0] = row.x;
        bw[i][1] = row.y;
        bw[i][2] = row.z;
    }
    float tmp[3][3]{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            tmp[i][j] = bw[i][0] * r_world[0][j] + bw[i][1] * r_world[1][j] + bw[i][2] * r_world[2][j];
        }
    }
    float r_local[3][3]{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r_local[i][j] = tmp[i][0] * bw[j][0] + tmp[i][1] * bw[j][1] + tmp[i][2] * bw[j][2];
        }
    }
    apply_local_prerot_3x3(local_mat, r_local);
}

struct BoneAngleLimits {
    float min_p;
    float max_p;
    float min_y;
    float max_y;
    float min_r;
    float max_r;
};

inline constexpr BoneAngleLimits kBoneAnatomicalLimits[kBoneCount] = {
    {-90.0f,  90.0f, -180.0f, 180.0f,  -90.0f,  90.0f},  // 0: Pelvis
    {-45.0f,  45.0f,  -45.0f,  45.0f,  -35.0f,  35.0f},  // 1: Spine
    {-45.0f,  45.0f,  -45.0f,  45.0f,  -35.0f,  35.0f},  // 2: Chest (Spine1)
    {-45.0f,  45.0f,  -60.0f,  60.0f,  -35.0f,  35.0f},  // 3: Neck
    {-60.0f,  60.0f,  -75.0f,  75.0f,  -40.0f,  40.0f},  // 4: Head
    {-30.0f,  30.0f,  -35.0f,  35.0f,  -25.0f,  25.0f},  // 5: L Clavicle
    {-150.0f, 150.0f, -130.0f, 130.0f, -120.0f, 120.0f}, // 6: L UpperArm
    {-135.0f, 135.0f,  -45.0f,  45.0f,  -90.0f,  90.0f}, // 7: L Forearm
    {-80.0f,  80.0f,  -45.0f,  45.0f,  -55.0f,  55.0f},  // 8: L Hand
    {-30.0f,  30.0f,  -35.0f,  35.0f,  -25.0f,  25.0f},  // 9: R Clavicle
    {-150.0f, 150.0f, -130.0f, 130.0f, -120.0f, 120.0f}, // 10: R UpperArm
    {-135.0f, 135.0f,  -45.0f,  45.0f,  -90.0f,  90.0f}, // 11: R Forearm
    {-80.0f,  80.0f,  -45.0f,  45.0f,  -55.0f,  55.0f},  // 12: R Hand
    {-120.0f, 120.0f,  -65.0f,  65.0f,  -55.0f,  55.0f}, // 13: L Thigh
    {-135.0f, 135.0f,  -20.0f,  20.0f,  -20.0f,  20.0f}, // 14: L Calf
    {-55.0f,  55.0f,  -35.0f,  35.0f,  -35.0f,  35.0f},  // 15: L Foot
    {-120.0f, 120.0f,  -65.0f,  65.0f,  -55.0f,  55.0f}, // 16: R Thigh
    {-135.0f, 135.0f,  -20.0f,  20.0f,  -20.0f,  20.0f}, // 17: R Calf
    {-55.0f,  55.0f,  -35.0f,  35.0f,  -35.0f,  35.0f},  // 18: R Foot
};

inline void clamp_bone_pyr_anatomical(int slot, float pyr[3]) noexcept {
    if (!pyr || slot < 0 || slot >= kBoneCount) return;
    const auto& lim = kBoneAnatomicalLimits[slot];
    pyr[0] = clampf(pyr[0], lim.min_p, lim.max_p);
    pyr[1] = clampf(pyr[1], lim.min_y, lim.max_y);
    pyr[2] = clampf(pyr[2], lim.min_r, lim.max_r);
}

struct BonesState {
    bool gizmo_active = false;
    bool anatomical_limits = true;
    int selected_slot = 4;
    float root_off[3] = {0.0f, 0.0f, 0.0f};
    float pyr_deg[kBoneCount][3]{};
    struct IkTarget {
        bool active = false;
        Vec3 world_pos{};
    };
    IkTarget ik[kIkChainCount]{};

    bool has_any_override() const noexcept {
        if (std::fabs(root_off[0]) > 1e-4f || std::fabs(root_off[1]) > 1e-4f || std::fabs(root_off[2]) > 1e-4f) {
            return true;
        }
        for (int i = 0; i < kBoneCount; ++i) {
            if (std::fabs(pyr_deg[i][0]) > 1e-3f ||
                std::fabs(pyr_deg[i][1]) > 1e-3f ||
                std::fabs(pyr_deg[i][2]) > 1e-3f) {
                return true;
            }
        }
        for (int c = 0; c < kIkChainCount; ++c) {
            if (ik[c].active) return true;
        }
        return false;
    }

    void clear_overrides() noexcept {
        root_off[0] = root_off[1] = root_off[2] = 0.0f;
        std::memset(pyr_deg, 0, sizeof(pyr_deg));
        for (int c = 0; c < kIkChainCount; ++c) {
            ik[c] = IkTarget{};
        }
    }
};

inline bool is_suppressed_body_layer(int layer_idx) noexcept {
    return layer_idx == 0 || (layer_idx >= 2 && layer_idx <= 4) || layer_idx == 7 || layer_idx == 8;
}

inline bool should_block_game_anim_layer(int layer_idx, bool pose_override, bool expr_override) noexcept {
    if (pose_override &&
        (layer_idx == 1 || is_suppressed_body_layer(layer_idx) || layer_idx == 5 || layer_idx == 6)) {
        return true;
    }
    if (expr_override && (layer_idx == 5 || layer_idx == 6)) {
        return true;
    }
    return false;
}

inline float scrub_end_limit(float dur) noexcept {
    return (dur > 0.0f) ? (std::max)(0.0f, dur - 0.002f) : 0.0f;
}

inline float clamp_scrub_time(float norm, float duration) noexcept {
    if (!(duration > 0.0f) || !std::isfinite(duration)) return 0.0f;
    return clampf(norm, 0.0f, 1.0f) * duration;
}

inline bool is_pose_effectively_paused(bool paused, float pose_speed) noexcept {
    return paused || !(std::isfinite(pose_speed) && pose_speed > 0.0001f);
}

inline constexpr const char* kFallbackIdleClipPath =
    "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_std_idle_ing_00.paa";

inline float face_layer_fade_sec(bool eff_paused, bool world_frozen, float normal_fade_sec) noexcept {
    return (eff_paused || world_frozen) ? 0.0f : normal_fade_sec;
}

inline float face_layer_stop_fade_sec(bool pose_override, bool eff_paused, bool world_frozen,
                                      float normal_fade_sec) noexcept {
    return (pose_override || eff_paused || world_frozen) ? 0.0f : normal_fade_sec;
}

inline float pose_stop_fade_sec(bool world_frozen, float normal_fade_sec) noexcept {
    return world_frozen ? 0.0f : normal_fade_sec;
}

inline float compute_kliff_anim_dt(float game_dt,
                                   float wall_dt,
                                   bool is_preupdate,
                                   bool pose_override,
                                   bool expr_override,
                                   bool look_active,
                                   bool pose_paused,
                                   float pose_speed,
                                   int scrub_frames) noexcept {
    const float safe_wall = (std::isfinite(wall_dt) && wall_dt > 1e-5f) ? clampf(wall_dt, 1e-5f, 0.05f) : (1.0f / 60.0f);
    if (scrub_frames > 0) {
        if (is_preupdate && pose_override && expr_override) return safe_wall;
        return 1e-5f;
    }
    const bool eff_paused = pose_paused || (pose_override && is_pose_effectively_paused(false, pose_speed));
    if (eff_paused) {
        if (pose_override && expr_override) {
            return is_preupdate ? safe_wall : 1e-5f;
        }
        return 0.0f;
    }
    if (pose_override) {
        if (is_preupdate) {
            return expr_override ? safe_wall : 0.0f;
        }
        return safe_wall;
    }
    if (game_dt <= 0.0f && (expr_override || look_active)) {
        return safe_wall;
    }
    return game_dt;
}

inline float wrap_pose_clock(float t_sec, float dur_sec) noexcept {
    if (!(dur_sec > 1e-4f) || !std::isfinite(dur_sec)) return 0.0f;
    if (!std::isfinite(t_sec)) return 0.0f;
    float w = std::fmod(t_sec, dur_sec);
    if (w < 0.0f) w += dur_sec;
    const float lim = scrub_end_limit(dur_sec);
    if (w > lim) w = lim;
    return w;
}

inline float advance_pose_clock(float cur_sec, float dur_sec, float dt_sec, bool paused, float speed) noexcept {
    if (!(dur_sec > 1e-4f) || !std::isfinite(dur_sec)) return 0.0f;
    const float lim = scrub_end_limit(dur_sec);
    const float cur = std::isfinite(cur_sec) ? clampf(cur_sec, 0.0f, lim) : 0.0f;
    if (is_pose_effectively_paused(paused, speed)) {
        return cur;
    }
    const float safe_dt = (std::isfinite(dt_sec) && dt_sec > 0.0f) ? clampf(dt_sec, 0.0f, 0.05f) : 0.0f;
    const float spd = clampf(speed, 0.0f, 2.0f);
    return wrap_pose_clock(cur + safe_dt * spd, dur_sec);
}

inline bool is_valid_anim_track_payload(uint32_t track_count, uint32_t payload_bytes) noexcept {
    return track_count > 0 || payload_bytes > 0;
}

inline constexpr float kPoseWaitLod0Sec = 0.25f;
inline constexpr float kPoseLoadTimeoutSec = 6.0f;

inline bool pose_load_wait_lod0(float elapsed_sec) noexcept {
    return std::isfinite(elapsed_sec) && elapsed_sec < kPoseWaitLod0Sec;
}

inline bool pose_load_timed_out(float elapsed_sec) noexcept {
    return !std::isfinite(elapsed_sec) || elapsed_sec > kPoseLoadTimeoutSec;
}

inline Vec3 wind_dir_to_vec3(float dir_deg, float speed, float lift) noexcept {
    const float rad = dir_deg * (3.14159265358979323846f / 180.0f);
    const float spd = clampf(speed, 0.0f, 50.0f);
    const float lft = std::isfinite(lift) ? clampf(lift, -20.0f, 20.0f) : 0.0f;
    return Vec3{std::cos(rad) * spd, lft, std::sin(rad) * spd};
}

inline bool solve_two_bone_ik_world(const Vec3& p_root, const Vec3& p_mid, const Vec3& p_end,
                                    const Vec3& target, const Vec3& pole_hint,
                                    bool anatomical_limits,
                                    Vec3* out_mid_des, Vec3* out_end_clamped) noexcept {
    if (!out_mid_des || !out_end_clamped) return false;
    auto finite3 = [](const Vec3& v) noexcept {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    if (!finite3(p_root) || !finite3(p_mid) || !finite3(p_end) ||
        !finite3(target) || !finite3(pole_hint)) {
        return false;
    }

    const float l1 = vec3_len(vec3_sub(p_mid, p_root));
    const float l2 = vec3_len(vec3_sub(p_end, p_mid));
    if (l1 < 0.02f || l2 < 0.02f) return false;

    const Vec3 diff_t = vec3_sub(target, p_root);
    const float raw_d = vec3_len(diff_t);
    const Vec3 dir = (raw_d > 1e-5f)
        ? vec3_scale(diff_t, 1.0f / raw_d)
        : vec3_normalize(vec3_sub(p_end, p_root), {0.0f, 0.0f, 1.0f});

    const float max_d = anatomical_limits
        ? std::sqrt(l1 * l1 + l2 * l2 + 2.0f * l1 * l2 * std::cos(4.0f * kDegToRad))
        : (l1 + l2) * 0.992f;
    const float raw_min = std::fabs(l1 - l2) + 0.03f;
    const float anat_min = anatomical_limits
        ? std::sqrt((std::max)(0.0f, l1 * l1 + l2 * l2 + 2.0f * l1 * l2 * std::cos(142.0f * kDegToRad)))
        : (l1 + l2) * 0.15f;
    const float min_d = (std::min)(max_d - 0.005f, (std::max)(raw_min, anat_min));
    const float d = clampf(raw_d, min_d, max_d);

    Vec3 pole_perp = vec3_sub(pole_hint, vec3_scale(dir, vec3_dot(pole_hint, dir)));
    if (vec3_len(pole_perp) < 1e-4f) {
        pole_perp = vec3_cross(dir, {0.0f, 1.0f, 0.0f});
        if (vec3_len(pole_perp) < 1e-4f) {
            pole_perp = vec3_cross(dir, {1.0f, 0.0f, 0.0f});
        }
    }
    const Vec3 pole_dir = vec3_normalize(pole_perp, {0.0f, 1.0f, 0.0f});

    const float cos_a = clampf((l1 * l1 + d * d - l2 * l2) / (2.0f * l1 * d), -1.0f, 1.0f);
    const float sin_a = std::sqrt((std::max)(0.0f, 1.0f - cos_a * cos_a));

    *out_mid_des = vec3_add(vec3_add(p_root, vec3_scale(dir, l1 * cos_a)), vec3_scale(pole_dir, l1 * sin_a));
    *out_end_clamped = vec3_add(p_root, vec3_scale(dir, d));
    return true;
}

inline bool is_idle_prop_prefab_path(const char* path) noexcept {
    if (!path || !path[0]) return false;
    char buf[264]{};
    size_t len = 0;
    while (path[len] && len < 260) {
        char c = path[len];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        buf[len] = c;
        ++len;
    }
    buf[len] = '\0';

    if (std::strstr(buf, "/1_pc/") != nullptr) return false;
    static constexpr const char* kPropNeedles[] = {
        "/6_object/",
        "/sequenceprefab/",
        "/cd_gimmick/",
        "boardpaper",
        "notepad",
        "feather_pen",
        "abacus",
        "gray_mane_token",
        "books_",
    };
    for (const char* needle : kPropNeedles) {
        if (std::strstr(buf, needle) != nullptr) return true;
    }
    return false;
}

inline bool should_suppress_lantern_light(const float light_pos[3],
                                          const float kliff_waist[3],
                                          float radius_m = kLanternSuppressRadius) noexcept {
    if (!light_pos || !kliff_waist || !(radius_m > 0.0f) || !std::isfinite(radius_m)) return false;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(light_pos[i]) || !std::isfinite(kliff_waist[i])) return false;
    }
    const float dx = light_pos[0] - kliff_waist[0];
    const float dy = light_pos[1] - kliff_waist[1];
    const float dz = light_pos[2] - kliff_waist[2];
    return (dx * dx + dy * dy + dz * dz) <= (radius_m * radius_m);
}

struct StudioLightState {
    bool enabled = false;
    int kind = 0;  // 0=Point, 1=AreaRect, 2=AreaDisk, 3=AreaTube, 4=AreaSphere
    float pos[3] = {0.0f, 0.0f, 0.0f};
    uint8_t r = 255;
    uint8_t g = 214;
    uint8_t b = 170;
    float intensity = 12.0f;
    float range = 10.0f;
    float softness = 0.15f;
    float width = 1.2f;
    float height = 0.8f;
    float yaw_deg = 0.0f;
    float pitch_deg = 0.0f;
    bool two_side = true;
};

struct StudioLightEmitter {
    float pos[3] = {0.0f, 0.0f, 0.0f};
    uint8_t r = 255;
    uint8_t g = 214;
    uint8_t b = 170;
    float intensity = 0.0f;
    float range = 10.0f;
    float inner_radius = 0.15f;
};

inline float srgb_u8_to_linear(uint8_t c) noexcept {
    const float x = clampf(static_cast<float>(c) / 255.0f, 0.0f, 1.0f);
    if (x <= 0.04045f) return x / 12.92f;
    return clampf(std::pow((x + 0.055f) / 1.055f, 2.4f), 0.0f, 1.0f);
}

inline void compute_studio_light_basis(float yaw_deg,
                                       float pitch_deg,
                                       Vec3* out_right,
                                       Vec3* out_up,
                                       Vec3* out_fwd) noexcept {
    const float yaw = clampf(yaw_deg, -180.0f, 180.0f) * kDegToRad;
    const float pitch = clampf(pitch_deg, -89.0f, 89.0f) * kDegToRad;
    const float cp = std::cos(pitch);
    const Vec3 fwd = vec3_normalize({
        std::sin(yaw) * cp,
        std::sin(pitch),
        std::cos(yaw) * cp,
    });
    const Vec3 world_up = (std::fabs(fwd.y) > 0.99f)
        ? Vec3{0.0f, 0.0f, 1.0f}
        : Vec3{0.0f, 1.0f, 0.0f};
    const Vec3 right = vec3_normalize(vec3_cross(world_up, fwd), Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 up = vec3_normalize(vec3_cross(fwd, right), Vec3{0.0f, 1.0f, 0.0f});
    if (out_right) *out_right = right;
    if (out_up) *out_up = up;
    if (out_fwd) *out_fwd = fwd;
}

inline int expand_studio_light_emitters(const StudioLightState& st,
                                        StudioLightEmitter out[kMaxEmittersPerStudioLight]) noexcept {
    if (!st.enabled || !out) return 0;

    const Vec3 base_pos{
        std::isfinite(st.pos[0]) ? st.pos[0] : 0.0f,
        std::isfinite(st.pos[1]) ? st.pos[1] : 0.0f,
        std::isfinite(st.pos[2]) ? st.pos[2] : 0.0f,
    };
    const int kind = clampi(st.kind, 0, 4);
    const float intensity = clampf(st.intensity, 0.0f, 200.0f);
    const float base_range = clampf(st.range, 0.5f, 60.0f);
    const float softness = clampf(st.softness, 0.01f, 3.0f);
    const float width = clampf(st.width, 0.1f, 10.0f);
    const float height = clampf(st.height, 0.1f, 10.0f);

    Vec3 right{}, up{}, fwd{};
    compute_studio_light_basis(st.yaw_deg, st.pitch_deg, &right, &up, &fwd);

    auto push = [&](int idx, const Vec3& p, float em_intensity, float em_range, float em_inner) noexcept {
        StudioLightEmitter em{};
        em.pos[0] = p.x;
        em.pos[1] = p.y;
        em.pos[2] = p.z;
        em.r = st.r;
        em.g = st.g;
        em.b = st.b;
        em.intensity = em_intensity;
        em.range = em_range;
        em.inner_radius = em_inner;
        out[idx] = em;
    };

    if (kind == 0) {
        push(0, base_pos, intensity, base_range, softness);
        return 1;
    }

    if (kind == 1) {
        const float em_int = intensity / 9.0f;
        const float em_rng = clampf(base_range + 0.5f * std::hypot(width, height), 0.5f, 80.0f);
        const float em_in = clampf(0.22f * (std::min)(width, height), 0.12f, 2.0f);
        int idx = 0;
        for (int iv = -1; iv <= 1; ++iv) {
            const float v = static_cast<float>(iv) * 0.36f * height;
            for (int iu = -1; iu <= 1; ++iu) {
                const float u = static_cast<float>(iu) * 0.36f * width;
                const Vec3 p = vec3_add(base_pos, vec3_add(vec3_scale(right, u), vec3_scale(up, v)));
                push(idx++, p, em_int, em_rng, em_in);
            }
        }
        return idx;
    }

    if (kind == 2) {
        constexpr int kDiskCount = 7;
        constexpr float kTwoPiDiv6 = 1.0471975511965976f;
        const float em_int = intensity / static_cast<float>(kDiskCount);
        const float em_rng = clampf(base_range + 0.36f * (std::max)(width, height), 0.5f, 80.0f);
        const float em_in = clampf(0.24f * (std::min)(width, height), 0.12f, 2.0f);
        push(0, base_pos, em_int, em_rng, em_in);
        for (int k = 0; k < 6; ++k) {
            const float a = static_cast<float>(k) * kTwoPiDiv6;
            const float u = 0.36f * width * std::cos(a);
            const float v = 0.36f * height * std::sin(a);
            const Vec3 p = vec3_add(base_pos, vec3_add(vec3_scale(right, u), vec3_scale(up, v)));
            push(k + 1, p, em_int, em_rng, em_in);
        }
        return kDiskCount;
    }

    if (kind == 3) {
        constexpr int kTubeCount = 7;
        const Vec3 axis = (width >= height) ? right : up;
        const float len = (std::max)(width, height);
        const float thick = (std::min)(width, height);
        const float em_int = intensity / static_cast<float>(kTubeCount);
        const float em_rng = clampf(base_range + 0.5f * len, 0.5f, 80.0f);
        const float em_in = clampf(0.18f * thick, 0.08f, 1.5f);
        for (int k = 0; k < kTubeCount; ++k) {
            const float t = (static_cast<float>(k - 3) / 6.0f) * 0.90f * len;
            push(k, vec3_add(base_pos, vec3_scale(axis, t)), em_int, em_rng, em_in);
        }
        return kTubeCount;
    }

    constexpr int kSphereCount = 7;
    const float rad = 0.35f * width;
    const float em_int = intensity / static_cast<float>(kSphereCount);
    const float em_rng = clampf(base_range + rad, 0.5f, 80.0f);
    const float em_in = clampf(rad, 0.15f, 2.5f);
    push(0, base_pos, em_int, em_rng, em_in);
    push(1, vec3_add(base_pos, vec3_scale(right, rad)), em_int, em_rng, em_in);
    push(2, vec3_add(base_pos, vec3_scale(right, -rad)), em_int, em_rng, em_in);
    push(3, vec3_add(base_pos, vec3_scale(up, rad)), em_int, em_rng, em_in);
    push(4, vec3_add(base_pos, vec3_scale(up, -rad)), em_int, em_rng, em_in);
    push(5, vec3_add(base_pos, vec3_scale(fwd, rad)), em_int, em_rng, em_in);
    push(6, vec3_add(base_pos, vec3_scale(fwd, -rad)), em_int, em_rng, em_in);
    return kSphereCount;
}

inline void build_studio_light_emitter_structs(const StudioLightEmitter& em,
                                               uint8_t out_desc_78[0x78],
                                               uint8_t out_entry_b8[0xB8]) noexcept {
    std::memset(out_desc_78, 0, 0x78);
    std::memset(out_entry_b8, 0, 0xB8);

    auto write_u32 = [](uint8_t* dst, size_t off, uint32_t v) noexcept {
        std::memcpy(dst + off, &v, sizeof(v));
    };
    auto write_f32 = [](uint8_t* dst, size_t off, float v) noexcept {
        std::memcpy(dst + off, &v, sizeof(v));
    };
    auto write_ptr = [](uint8_t* dst, size_t off, const void* ptr) noexcept {
        std::memcpy(dst + off, &ptr, sizeof(ptr));
    };

    const float intensity = clampf(em.intensity, 0.0f, 200.0f);
    const float range = clampf(em.range, 0.5f, 80.0f);
    const float inner_radius = clampf(em.inner_radius, 0.01f, 3.0f);

    // LightDesc (0x78 bytes) configured as native ManyLights Point Light (_lightType = 0).
    write_u32(out_desc_78, 0x28, 0u);
    write_u32(out_desc_78, 0x2C, 0u);
    write_f32(out_desc_78, 0x30, inner_radius);
    write_f32(out_desc_78, 0x34, range);
    write_f32(out_desc_78, 0x38, intensity);
    write_u32(out_desc_78, 0x44, 0xFFFFFFFFu);
    write_u32(out_desc_78, 0x48, 0u);
    write_f32(out_desc_78, 0x4C, 108.0f);
    write_f32(out_desc_78, 0x50, 0.1f);
    write_u32(out_desc_78, 0x58, 0u);
    out_desc_78[0x5C] = 1u;
    out_desc_78[0x5D] = 0u;

    // LightEntry (0xB8 bytes)
    write_ptr(out_entry_b8, 0x00, out_desc_78);
    write_u32(out_entry_b8, 0x10, 0u);

    write_f32(out_entry_b8, 0x14, 1.0f);
    write_f32(out_entry_b8, 0x18, 1.0f);
    write_f32(out_entry_b8, 0x1C, 1.0f);

    write_f32(out_entry_b8, 0x20, 0.0f);
    write_f32(out_entry_b8, 0x24, 0.0f);
    write_f32(out_entry_b8, 0x28, 0.0f);
    write_f32(out_entry_b8, 0x2C, 1.0f);

    write_f32(out_entry_b8, 0x30, std::isfinite(em.pos[0]) ? em.pos[0] : 0.0f);
    write_f32(out_entry_b8, 0x34, std::isfinite(em.pos[1]) ? em.pos[1] : 0.0f);
    write_f32(out_entry_b8, 0x38, std::isfinite(em.pos[2]) ? em.pos[2] : 0.0f);

    write_f32(out_entry_b8, 0x3C, srgb_u8_to_linear(em.r));
    write_f32(out_entry_b8, 0x40, srgb_u8_to_linear(em.g));
    write_f32(out_entry_b8, 0x44, srgb_u8_to_linear(em.b));
    write_f32(out_entry_b8, 0x48, 1.0f);

    write_f32(out_entry_b8, 0x4C, intensity);
    write_f32(out_entry_b8, 0x50, 1.0f);
    write_f32(out_entry_b8, 0x54, -1.0f);
    write_f32(out_entry_b8, 0x58, -1.0f);
    write_u32(out_entry_b8, 0x5C, 0xFFFFFFFFu);

    out_entry_b8[0x60] = 0u;
    out_entry_b8[0x61] = 0u;
    out_entry_b8[0x62] = 0u;
    out_entry_b8[0x63] = 1u;
    out_entry_b8[0x64] = 1u;
    out_entry_b8[0x65] = 1u;
    write_f32(out_entry_b8, 0x80, 0.0f);
}

inline int find_emotion_index(const char* name) noexcept {
    if (!name || !name[0]) return -1;
    auto ieq = [](const char* a, const char* b) noexcept {
        while (*a && *b) {
            char ca = *a++;
            char cb = *b++;
            if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + ('a' - 'A'));
            if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb + ('a' - 'A'));
            if (ca != cb) return false;
        }
        return *a == *b;
    };
    for (int i = 0; i < kEmotionCount; ++i) {
        if (ieq(name, kEmotionNames[i])) return i;
    }
    return -1;
}

}  // namespace bsx::lua::photo_pose_core
