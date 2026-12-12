// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Offline unit tests for bsx::lua::photo_pose_core pure math, bounds, IK,
// cloth/wind, idle prop matching, lantern suppression, and studio light packing.
#include "../photo_pose_core.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace {

namespace core = bsx::lua::photo_pose_core;

int g_fails = 0;

#define CHECK(c)                                                         \
    do {                                                                 \
        const bool ok_ = static_cast<bool>(c);                           \
        if (!ok_) {                                                      \
            std::printf("FAIL line %d: %s\n", __LINE__, #c);             \
            ++g_fails;                                                   \
        }                                                                \
    } while (false)

bool nearf(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

float rd_f32(const uint8_t* p, size_t off) {
    float v = 0.0f;
    std::memcpy(&v, p + off, sizeof(v));
    return v;
}

uint32_t rd_u32(const uint8_t* p, size_t off) {
    uint32_t v = 0;
    std::memcpy(&v, p + off, sizeof(v));
    return v;
}

}  // namespace

int main() {
    // Default idle prop suppression is off so drawn weapons are never hidden by default.
    CHECK(core::kDefaultHideIdleProps == false);
    CHECK(core::kBoneCount == 19);
    CHECK(core::kIkChainCount == 5);
    CHECK(core::kLookCount == 4);
    CHECK(core::kEmotionCount == 23);
    CHECK(core::kStudioLightCount == 3);

    CHECK(std::strcmp(core::kLookNames[0], "Off") == 0);
    CHECK(std::strcmp(core::kLookNames[1], "Eyes") == 0);
    CHECK(std::strcmp(core::kLookNames[2], "Head") == 0);
    CHECK(std::strcmp(core::kLookNames[3], "All") == 0);

    CHECK(core::find_emotion_index("normal") == 0);
    CHECK(core::find_emotion_index("HAPPY") == 1);
    CHECK(core::find_emotion_index("embarrassed") == 2);
    CHECK(core::find_emotion_index("Crowd") == 14);
    CHECK(core::find_emotion_index("unknown_emotion") == -1);
    CHECK(core::find_emotion_index(nullptr) == -1);

    // Row-major 4x4 matrix multiply, euler prerotation, FromToRotation, world-to-local delta conversion.
    core::Mat44 parent_w = core::mat44_identity();
    parent_w.m[3][0] = 10.0f;
    parent_w.m[3][1] = 2.0f;
    parent_w.m[3][2] = -5.0f;
    float rot_y90[3][3]{};
    core::euler_deg_to_mat3x3(0.0f, 90.0f, 0.0f, rot_y90);
    core::Mat44 local_bone = core::mat44_identity();
    local_bone.m[3][0] = 1.0f;
    local_bone.m[3][1] = 0.5f;
    local_bone.m[3][2] = 0.0f;
    core::apply_local_prerot_3x3(local_bone, rot_y90);
    CHECK(nearf(local_bone.m[3][0], 1.0f) && nearf(local_bone.m[3][1], 0.5f) && nearf(local_bone.m[3][2], 0.0f));
    core::Mat44 combined_w = core::mat44_mul(local_bone, parent_w);
    CHECK(nearf(combined_w.m[3][0], 11.0f) && nearf(combined_w.m[3][1], 2.5f) && nearf(combined_w.m[3][2], -5.0f));

    const core::Vec3 u = core::vec3_normalize({0.2f, 1.0f, -0.4f});
    const core::Vec3 v = core::vec3_normalize({-0.7f, 0.3f, 0.65f});
    const core::Quat q_uv = core::quat_from_to(u, v);
    float r_uv[3][3]{};
    core::quat_to_mat3x3(q_uv, r_uv);
    core::Mat44 m_uv = core::mat44_identity();
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            m_uv.m[i][j] = r_uv[i][j];
    const core::Vec3 u_rot = core::mat44_transform_dir(m_uv, u);
    CHECK(nearf(u_rot.x, v.x) && nearf(u_rot.y, v.y) && nearf(u_rot.z, v.z));

    const core::Vec3 z_neg{0.0f, 0.0f, -1.0f};
    const core::Vec3 z_pos{0.0f, 0.0f, 1.0f};
    float r_180[3][3]{};
    core::quat_to_mat3x3(core::quat_from_to(z_neg, z_pos), r_180);
    core::Mat44 m_180 = core::mat44_identity();
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            m_180.m[i][j] = r_180[i][j];
    const core::Vec3 z_flipped = core::mat44_transform_dir(m_180, z_neg);
    CHECK(nearf(z_flipped.x, 0.0f) && nearf(z_flipped.y, 0.0f) && nearf(z_flipped.z, 1.0f));

    float rot_x45[3][3]{};
    core::euler_deg_to_mat3x3(45.0f, 30.0f, -15.0f, rot_x45);
    core::Mat44 bw = core::mat44_identity();
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            bw.m[i][j] = rot_x45[i][j];
    const core::Vec3 orig_test_dir = core::mat44_transform_dir(bw, z_neg);
    float r_test[3][3]{};
    core::quat_to_mat3x3(core::quat_from_to(orig_test_dir, v), r_test);
    core::Mat44 loc2 = bw;
    core::apply_world_delta_to_local(loc2, bw, r_test);
    const core::Vec3 after_dir = core::mat44_transform_dir(loc2, z_neg);
    CHECK(nearf(after_dir.x, v.x) && nearf(after_dir.y, v.y) && nearf(after_dir.z, v.z));

    // Anatomical limits & 2-bone IK solver.
    float pyr[3] = {175.0f, -170.0f, 95.0f};
    core::clamp_bone_pyr_anatomical(3, pyr);  // Neck +/-45, +/-60, +/-35
    CHECK(nearf(pyr[0], 45.0f) && nearf(pyr[1], -60.0f) && nearf(pyr[2], 35.0f));

    core::Vec3 mid_des{}, end_clamped{};
    const core::Vec3 p_root{0.0f, 1.0f, 0.0f};
    const core::Vec3 p_mid{0.3f, 1.0f, 0.0f};
    const core::Vec3 p_end{0.6f, 1.0f, 0.0f};
    const core::Vec3 target{0.4f, 1.0f, 0.25f};
    CHECK(core::solve_two_bone_ik_world(p_root, p_mid, p_end, target, {0.0f, 0.0f, -1.0f}, true, &mid_des, &end_clamped));
    CHECK(std::fabs(core::vec3_len({mid_des.x - p_root.x, mid_des.y - p_root.y, mid_des.z - p_root.z}) - 0.3f) < 0.002f);
    CHECK(std::fabs(core::vec3_len({end_clamped.x - mid_des.x, end_clamped.y - mid_des.y, end_clamped.z - mid_des.z}) - 0.3f) < 0.002f);
    CHECK(std::fabs(end_clamped.x - target.x) < 0.002f && std::fabs(end_clamped.z - target.z) < 0.002f);

    CHECK(core::solve_two_bone_ik_world(p_root, p_mid, p_end, {5.0f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, true, &mid_des, &end_clamped));
    const float reach = core::vec3_len({end_clamped.x - p_root.x, end_clamped.y - p_root.y, end_clamped.z - p_root.z});
    CHECK(reach < 0.6f && reach > 0.58f);

    // Idle prop prefab path matcher.
    CHECK(core::is_idle_prop_prefab_path("/character/prefab/6_object/tools/cd_t0000_boardpaper_0131.prefab"));
    CHECK(core::is_idle_prop_prefab_path("/character/prefab/6_object/tools/cd_t0000_notepad_0001.prefab"));
    CHECK(core::is_idle_prop_prefab_path("/character/prefab/6_object/tools_background/cd_t0000_books_0005.prefab"));
    CHECK(core::is_idle_prop_prefab_path("/character/SequencePrefab/01_Tool/cd_ani_cd_t0000_hammer_0003.prefab"));
    CHECK(core::is_idle_prop_prefab_path("/object/cd_gimmick/00_common/attach/gimmick_attach_pigeon_letter_01.prefab"));
    CHECK(!core::is_idle_prop_prefab_path("/character/prefab/1_pc/01_phm/armor/19_cloak/cd_phm_00_cloak_wolf_0001.prefab"));
    CHECK(!core::is_idle_prop_prefab_path(nullptr));
    CHECK(!core::is_idle_prop_prefab_path(""));

    // Wind direction vector & sRGB helper.
    const core::Vec3 wind = core::wind_dir_to_vec3(90.0f, 10.0f, 2.5f);
    CHECK(nearf(wind.x, 0.0f, 1e-3f) && nearf(wind.y, 2.5f, 1e-3f) && nearf(wind.z, 10.0f, 1e-3f));
    CHECK(nearf(core::srgb_u8_to_linear(0), 0.0f, 1e-6f));
    CHECK(nearf(core::srgb_u8_to_linear(255), 1.0f, 1e-6f));
    CHECK(nearf(core::srgb_u8_to_linear(128), 0.2158605f, 0.002f));

    // Studio Light synthesis, basis, all 5 emitter kinds, intensity conservation, struct builder.
    core::Vec3 b_r{}, b_u{}, b_f{};
    core::compute_studio_light_basis(0.0f, 0.0f, &b_r, &b_u, &b_f);
    CHECK(nearf(core::vec3_len(b_r), 1.0f) && nearf(core::vec3_len(b_u), 1.0f) && nearf(core::vec3_len(b_f), 1.0f));
    CHECK(std::fabs(core::vec3_dot(b_r, b_u)) < 1e-4f);
    CHECK(std::fabs(core::vec3_dot(b_r, b_f)) < 1e-4f);
    CHECK(std::fabs(core::vec3_dot(b_u, b_f)) < 1e-4f);

    core::StudioLightEmitter emitters[core::kMaxEmittersPerStudioLight]{};
    const int expected_counts[5] = {1, 9, 7, 7, 7};
    for (int k = 0; k < 5; ++k) {
        core::StudioLightState s{};
        s.enabled = true;
        s.kind = k;
        s.pos[0] = 10.0f; s.pos[1] = 2.5f; s.pos[2] = -4.0f;
        s.r = 255; s.g = 128; s.b = 64;
        s.intensity = 21.0f;
        s.range = 10.0f;
        s.softness = 0.25f;
        s.width = 2.0f;
        s.height = 1.0f;
        s.yaw_deg = 30.0f;
        s.pitch_deg = -15.0f;
        const int n = core::expand_studio_light_emitters(s, emitters);
        CHECK(n == expected_counts[k]);
        float sum_int = 0.0f;
        for (int e = 0; e < n; ++e) {
            CHECK(std::isfinite(emitters[e].pos[0]) && std::isfinite(emitters[e].pos[1]) && std::isfinite(emitters[e].pos[2]));
            CHECK(emitters[e].inner_radius > 0.0f);
            CHECK(emitters[e].range >= s.range - 1e-4f);
            CHECK(emitters[e].r == s.r && emitters[e].g == s.g && emitters[e].b == s.b);
            sum_int += emitters[e].intensity;

            uint8_t edesc[0x78]{};
            uint8_t eentry[0xB8]{};
            core::build_studio_light_emitter_structs(emitters[e], edesc, eentry);
            CHECK(rd_u32(edesc, 0x28) == 0u);
            CHECK(nearf(rd_f32(edesc, 0x30), emitters[e].inner_radius));
            CHECK(nearf(rd_f32(edesc, 0x34), emitters[e].range));
            CHECK(nearf(rd_f32(edesc, 0x38), emitters[e].intensity));
            CHECK(nearf(rd_f32(eentry, 0x3C), 1.0f));
            CHECK(eentry[0x63] == 1u && eentry[0x64] == 1u && eentry[0x65] == 1u);
        }
        CHECK(nearf(sum_int, s.intensity, 1e-3f));
    }

    // Lantern spatial suppression.
    const float kw[3] = {10.0f, 2.0f, -4.0f};
    const float lp_inside[3] = {10.3f, 2.2f, -3.7f};
    const float lp_exact[3] = {10.0f + core::kLanternSuppressRadius, 2.0f, -4.0f};
    const float lp_outside[3] = {10.0f + core::kLanternSuppressRadius + 0.05f, 2.0f, -4.0f};
    const float nanf = std::numeric_limits<float>::quiet_NaN();
    const float lp_nan[3] = {10.0f, nanf, -4.0f};
    CHECK(core::should_suppress_lantern_light(lp_inside, kw));
    CHECK(core::should_suppress_lantern_light(lp_exact, kw));
    CHECK(!core::should_suppress_lantern_light(lp_outside, kw));
    CHECK(!core::should_suppress_lantern_light(lp_nan, kw));
    CHECK(!core::should_suppress_lantern_light(nullptr, kw));
    CHECK(!core::should_suppress_lantern_light(lp_inside, nullptr));
    CHECK(!core::should_suppress_lantern_light(lp_inside, kw, 0.0f));

    // Pose timeline clock, LOD0 wait, timeout, suppressed layers.
    CHECK(nearf(core::wrap_pose_clock(1.25f, 4.0f), 1.25f, 1e-5f));
    CHECK(nearf(core::wrap_pose_clock(4.50f, 4.0f), 0.50f, 1e-5f));
    CHECK(nearf(core::wrap_pose_clock(-0.25f, 4.0f), 3.75f, 1e-5f));
    CHECK(core::wrap_pose_clock(nanf, 4.0f) == 0.0f);
    CHECK(core::wrap_pose_clock(1.0f, 0.0f) == 0.0f);
    CHECK(nearf(core::advance_pose_clock(1.0f, 4.0f, 1.0f, false, 1.0f), 1.05f, 1e-5f));
    CHECK(core::pose_load_wait_lod0(0.10f));
    CHECK(!core::pose_load_wait_lod0(0.25f));
    CHECK(!core::pose_load_timed_out(5.9f));
    CHECK(core::pose_load_timed_out(6.1f));
    CHECK(core::is_suppressed_body_layer(0) && !core::is_suppressed_body_layer(1) && core::is_suppressed_body_layer(2));
    CHECK(core::is_suppressed_body_layer(3) && core::is_suppressed_body_layer(4) && !core::is_suppressed_body_layer(5));
    CHECK(!core::is_suppressed_body_layer(6) && core::is_suppressed_body_layer(7) && core::is_suppressed_body_layer(8));
    CHECK(!core::is_suppressed_body_layer(-1) && !core::is_suppressed_body_layer(9));

    for (int lyr = 0; lyr <= 8; ++lyr) {
        CHECK(!core::should_block_game_anim_layer(lyr, false, false));
        CHECK(core::should_block_game_anim_layer(lyr, true, false));
        CHECK(core::should_block_game_anim_layer(lyr, true, true));
    }
    CHECK(!core::should_block_game_anim_layer(-1, true, true));
    CHECK(!core::should_block_game_anim_layer(9, true, true));
    CHECK(!core::should_block_game_anim_layer(0, false, true));
    CHECK(!core::should_block_game_anim_layer(1, false, true));
    CHECK(!core::should_block_game_anim_layer(4, false, true));
    CHECK(core::should_block_game_anim_layer(5, false, true));
    CHECK(core::should_block_game_anim_layer(6, false, true));
    CHECK(!core::should_block_game_anim_layer(7, false, true));
    CHECK(!core::should_block_game_anim_layer(8, false, true));

    // Pose restore fallback clip, paused/world-frozen/pose-active fade rules, and Kliff anim dt routing.
    CHECK(std::strstr(core::kFallbackIdleClipPath, "cd_kliff_basic_00_00_nor_std_idle_ing_00.paa") != nullptr);
    CHECK(core::face_layer_fade_sec(false, false, 0.15f) > 0.10f);
    CHECK(core::face_layer_fade_sec(true, false, 0.15f) == 0.0f);
    CHECK(core::face_layer_fade_sec(false, true, 0.20f) == 0.0f);
    CHECK(core::face_layer_stop_fade_sec(false, false, false, 0.20f) > 0.10f);
    CHECK(core::face_layer_stop_fade_sec(true, false, false, 0.20f) == 0.0f);
    CHECK(core::face_layer_stop_fade_sec(false, true, false, 0.20f) == 0.0f);
    CHECK(core::face_layer_stop_fade_sec(false, false, true, 0.20f) == 0.0f);
    CHECK(core::pose_stop_fade_sec(false, 0.20f) > 0.10f);
    CHECK(core::pose_stop_fade_sec(true, 0.20f) == 0.0f);

    const float wdt = 1.0f / 60.0f;
    CHECK(core::compute_kliff_anim_dt(wdt, wdt, true, true, false, false, true, 1.0f, 0) == 0.0f);
    CHECK(core::compute_kliff_anim_dt(wdt, wdt, false, true, false, false, true, 1.0f, 0) == 0.0f);
    CHECK(nearf(core::compute_kliff_anim_dt(wdt, wdt, true, true, true, false, true, 1.0f, 0), wdt, 1e-6f));
    CHECK(nearf(core::compute_kliff_anim_dt(wdt, wdt, false, true, true, false, true, 1.0f, 0), 1e-5f, 1e-7f));
    CHECK(nearf(core::compute_kliff_anim_dt(wdt, wdt, true, true, true, false, false, 0.0f, 0), wdt, 1e-6f));
    CHECK(nearf(core::compute_kliff_anim_dt(wdt, wdt, false, true, true, false, false, 0.0f, 0), 1e-5f, 1e-7f));
    CHECK(core::compute_kliff_anim_dt(wdt, wdt, true, true, false, false, false, 1.0f, 0) == 0.0f);
    CHECK(nearf(core::compute_kliff_anim_dt(wdt, wdt, false, true, false, false, false, 1.0f, 0), wdt, 1e-6f));
    CHECK(nearf(core::compute_kliff_anim_dt(wdt, wdt, true, true, true, false, true, 1.0f, 2), wdt, 1e-6f));
    CHECK(nearf(core::compute_kliff_anim_dt(wdt, wdt, false, true, false, false, true, 1.0f, 2), 1e-5f, 1e-7f));
    CHECK(nearf(core::compute_kliff_anim_dt(0.0f, wdt, true, false, true, false, false, 1.0f, 0), wdt, 1e-6f));
    CHECK(nearf(core::compute_kliff_anim_dt(0.0f, wdt, false, false, false, true, false, 1.0f, 0), wdt, 1e-6f));
    CHECK(core::compute_kliff_anim_dt(0.0f, wdt, false, false, true, false, true, 1.0f, 0) == 0.0f);

    std::printf(g_fails ? "%d CHECKS FAILED\n" : "PASS photo_pose_core_tests: all checks passed\n", g_fails);
    return g_fails ? 1 : 0;
}
