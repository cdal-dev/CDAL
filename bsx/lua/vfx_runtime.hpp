// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "host.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace bsx::lua::vfx_runtime {

namespace detail {

struct Transform44Pod {
    float scale[3];
    float quat[4];
    float local_pos[3];
    int16_t sec_x;
    int16_t sec_z;
};
static_assert(sizeof(Transform44Pod) == 0x2C, "Transform44 size mismatch");

inline Transform44Pod make_local_transform44(float x, float y, float z,
                                             float qx, float qy, float qz, float qw,
                                             float sx, float sy, float sz) noexcept {
    const double qlen = std::sqrt(
        static_cast<double>(qx) * qx + static_cast<double>(qy) * qy +
        static_cast<double>(qz) * qz + static_cast<double>(qw) * qw);
    float nqx = 0.0f, nqy = 0.0f, nqz = 0.0f, nqw = 1.0f;
    if (qlen > 1e-6 && std::isfinite(qlen)) {
        nqx = static_cast<float>(qx / qlen);
        nqy = static_cast<float>(qy / qlen);
        nqz = static_cast<float>(qz / qlen);
        nqw = static_cast<float>(qw / qlen);
    }
    Transform44Pod xf{};
    xf.scale[0] = (std::isfinite(sx) && sx >= 0.01f) ? sx : 1.0f;
    xf.scale[1] = (std::isfinite(sy) && sy >= 0.01f) ? sy : 1.0f;
    xf.scale[2] = (std::isfinite(sz) && sz >= 0.01f) ? sz : 1.0f;
    xf.quat[0] = nqx;
    xf.quat[1] = nqy;
    xf.quat[2] = nqz;
    xf.quat[3] = nqw;
    xf.local_pos[0] = std::isfinite(x) ? x : 0.0f;
    xf.local_pos[1] = std::isfinite(y) ? y : 0.0f;
    xf.local_pos[2] = std::isfinite(z) ? z : 0.0f;
    xf.sec_x = 0;
    xf.sec_z = 0;
    return xf;
}

inline Transform44Pod make_transform44(float x, float y, float z,
                                       float qx, float qy, float qz, float qw,
                                       float sx, float sy, float sz) noexcept {
    const double qlen = std::sqrt(
        static_cast<double>(qx) * qx + static_cast<double>(qy) * qy +
        static_cast<double>(qz) * qz + static_cast<double>(qw) * qw);
    float nqx = 0.0f, nqy = 0.0f, nqz = 0.0f, nqw = 1.0f;
    if (qlen > 1e-6 && std::isfinite(qlen)) {
        nqx = static_cast<float>(qx / qlen);
        nqy = static_cast<float>(qy / qlen);
        nqz = static_cast<float>(qz / qlen);
        nqw = static_cast<float>(qw / qlen);
    }
    const auto clamp_sec = [](double v) noexcept -> int16_t {
        if (!std::isfinite(v)) return 0;
        const double s = std::trunc(v / 1000.0);
        if (s < -32768.0) return -32768;
        if (s > 32767.0) return 32767;
        return static_cast<int16_t>(s);
    };
    const int16_t sx_sec = clamp_sec(x);
    const int16_t sz_sec = clamp_sec(z);
    Transform44Pod xf{};
    xf.scale[0] = (std::isfinite(sx) && sx >= 0.01f) ? sx : 1.0f;
    xf.scale[1] = (std::isfinite(sy) && sy >= 0.01f) ? sy : 1.0f;
    xf.scale[2] = (std::isfinite(sz) && sz >= 0.01f) ? sz : 1.0f;
    xf.quat[0] = nqx;
    xf.quat[1] = nqy;
    xf.quat[2] = nqz;
    xf.quat[3] = nqw;
    xf.local_pos[0] = x - static_cast<float>(sx_sec) * 1000.0f;
    xf.local_pos[1] = y;
    xf.local_pos[2] = z - static_cast<float>(sz_sec) * 1000.0f;
    xf.sec_x = sx_sec;
    xf.sec_z = sz_sec;
    return xf;
}

inline void normalize_quat(float& qx, float& qy, float& qz, float& qw) noexcept {
    const double qlen = std::sqrt(
        static_cast<double>(qx) * qx + static_cast<double>(qy) * qy +
        static_cast<double>(qz) * qz + static_cast<double>(qw) * qw);
    if (qlen > 1e-6 && std::isfinite(qlen)) {
        qx = static_cast<float>(qx / qlen);
        qy = static_cast<float>(qy / qlen);
        qz = static_cast<float>(qz / qlen);
        qw = static_cast<float>(qw / qlen);
    } else {
        qx = 0.0f;
        qy = 0.0f;
        qz = 0.0f;
        qw = 1.0f;
    }
}

inline void transform44_world_pos(const Transform44Pod& xf, float& ox, float& oy, float& oz) noexcept {
    ox = xf.local_pos[0] + static_cast<float>(xf.sec_x) * 1000.0f;
    oy = xf.local_pos[1];
    oz = xf.local_pos[2] + static_cast<float>(xf.sec_z) * 1000.0f;
}

inline bool valid_transform44(const Transform44Pod& xf) noexcept {
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(xf.scale[i]) || std::fabs(xf.scale[i]) > 1e4f) return false;
        if (!std::isfinite(xf.local_pos[i]) || std::fabs(xf.local_pos[i]) > 1e7f) return false;
    }
    double qlen2 = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (!std::isfinite(xf.quat[i])) return false;
        qlen2 += static_cast<double>(xf.quat[i]) * xf.quat[i];
    }
    return qlen2 >= 0.25 && qlen2 <= 4.0;
}

inline bool advance_duration_tick(bool has_duration, float duration_sec, float& remaining_sec,
                                  float dt, float speed, bool paused, int8_t looping_override,
                                  bool pure_gpu) noexcept {
    if (!has_duration) return true;
    if (pure_gpu) {
        remaining_sec -= dt;
        return remaining_sec > 0.0f;
    }
    if (paused) return true;
    remaining_sec -= dt * speed;
    if (remaining_sec > 0.0f) return true;
    if (looping_override == 1) {
        if (std::isfinite(duration_sec) && duration_sec > 0.0f) {
            const float rem = std::fmod(remaining_sec, duration_sec);
            remaining_sec = (rem <= 0.0f) ? (rem + duration_sec) : rem;
            if (!std::isfinite(remaining_sec) || remaining_sec <= 0.0f) {
                remaining_sec = duration_sec;
            }
        } else {
            remaining_sec = 0.0f;
        }
        return true;
    }
    return false;
}

inline bool is_pure_gpu_state(bool gpu_active, bool cpu_active) noexcept {
    return gpu_active && !cpu_active;
}

inline bool validate_pure_gpu_spawn_overrides(bool gpu_active, bool cpu_active,
                                              bool has_speed, float speed,
                                              bool paused, bool has_looping,
                                              std::string& error) {
    if (!is_pure_gpu_state(gpu_active, cpu_active)) return true;
    if ((has_speed && speed != 1.0f) || paused) {
        error = "pure GPU-driven effect clock cannot be paused or speed-scaled";
        return false;
    }
    if (has_looping) {
        error = "pure GPU-driven effect cannot override looping";
        return false;
    }
    return true;
}

inline bool resolve_pending_pure_gpu_overrides(bool gpu_active, bool cpu_active,
                                               bool spawn_had_override,
                                               float& speed, bool& paused,
                                               int8_t& looping_override,
                                               bool& rebind_ctrl_on_prepared,
                                               bool& should_erase_effect) noexcept {
    should_erase_effect = false;
    if (!is_pure_gpu_state(gpu_active, cpu_active)) return false;
    speed = 1.0f;
    paused = false;
    looping_override = -1;
    rebind_ctrl_on_prepared = false;
    if (spawn_had_override) {
        should_erase_effect = true;
    }
    return true;
}

struct SceneObjectLayoutPod {
    std::uintptr_t off_inherit_pos = 0;
    std::uintptr_t off_inherit_rot = 0;
    std::uintptr_t off_inherit_scale = 0;
    std::uintptr_t off_untiled_local_xf = 0;
    std::uintptr_t off_local_xf = 0;
    std::uintptr_t off_children_ptr = 0;
    std::uintptr_t off_children_cnt = 0;
    bool has_inherit = false;
    bool has_children = false;
};

inline bool parse_scene_local_xf_body(const uint8_t* body, std::size_t body_len, std::uintptr_t body_addr,
                                      SceneObjectLayoutPod& out, std::uintptr_t& out_helper_addr) noexcept {
    out = SceneObjectLayoutPod{};
    out_helper_addr = 0;
    if (!body || body_len < 32) return false;
    const std::size_t scan_len = (std::min)(body_len, std::size_t{256});
    std::uintptr_t off_local_xf = 0;
    std::uintptr_t off_untiled_local_xf = 0;
    for (std::size_t i = 0; i + 8 <= scan_len; ++i) {
        if (body[i] == 0xC5u && body[i + 1] == 0xFCu && body[i + 2] == 0x11u) {
            const uint8_t modrm = body[i + 3];
            uint32_t disp = 0;
            std::memcpy(&disp, body + i + 4, sizeof disp);
            if (disp >= 0x80u && disp < 0x400u) {
                if (modrm == 0x89u && off_local_xf == 0u) {
                    off_local_xf = static_cast<std::uintptr_t>(disp);
                } else if (modrm == 0x81u && off_untiled_local_xf == 0u) {
                    off_untiled_local_xf = static_cast<std::uintptr_t>(disp);
                }
            }
        }
        if (out_helper_addr == 0u && body_addr != 0u && i + 3 <= scan_len &&
            body[i] == 0xC5u && body[i + 1] == 0xF8u && body[i + 2] == 0x77u) {
            const std::size_t end_call = (std::min)(scan_len, i + 3 + std::size_t{16});
            for (std::size_t j = i + 3; j + 5 <= end_call; ++j) {
                if (body[j] == 0xE8u) {
                    int32_t rel = 0;
                    std::memcpy(&rel, body + j + 1, sizeof rel);
                    const auto signed_target = static_cast<intptr_t>(body_addr + j + 5) + rel;
                    if (signed_target >= 0x10000) {
                        out_helper_addr = static_cast<std::uintptr_t>(signed_target);
                    }
                    break;
                }
            }
        }
    }
    if (off_local_xf == 0u || off_untiled_local_xf == 0u || off_local_xf != off_untiled_local_xf + 0x28u) {
        return false;
    }
    out.off_untiled_local_xf = off_untiled_local_xf;
    out.off_local_xf = off_local_xf;
    out.off_children_ptr = 0x118u;
    out.off_children_cnt = 0x120u;
    out.has_children = true;
    if (off_untiled_local_xf >= 0x84u) {
        out.off_inherit_pos = off_untiled_local_xf - 4u;
        out.off_inherit_rot = off_untiled_local_xf - 3u;
        out.off_inherit_scale = off_untiled_local_xf - 2u;
        out.has_inherit = true;
    }
    return true;
}

inline bool parse_scene_inherit_helper(const uint8_t* helper, std::size_t helper_len,
                                       SceneObjectLayoutPod& out,
                                       std::uintptr_t helper_addr = 0,
                                       std::uintptr_t* out_parent_world_xf = nullptr) noexcept {
    if (out_parent_world_xf) *out_parent_world_xf = 0;
    if (!helper || helper_len < 16) return false;
    const std::size_t scan_len = (std::min)(helper_len, std::size_t{0xC0});
    std::uintptr_t offs[16]{};
    std::size_t count = 0;
    std::size_t last_movzx_end = 0;
    for (std::size_t i = 0; i + 7 <= scan_len;) {
        if (helper[i] == 0x0Fu && helper[i + 1] == 0xB6u && (helper[i + 2] & 0xC7u) == 0x81u) {
            int32_t disp = 0;
            std::memcpy(&disp, helper + i + 3, sizeof disp);
            if (disp >= 0x80 && disp < 0x400) {
                const std::uintptr_t udisp = static_cast<std::uintptr_t>(disp);
                bool seen = false;
                for (std::size_t k = 0; k < count; ++k) {
                    if (offs[k] == udisp) {
                        seen = true;
                        break;
                    }
                }
                if (!seen && count < 16) {
                    offs[count++] = udisp;
                }
                last_movzx_end = i + 7;
            }
            i += 7;
            continue;
        }
        ++i;
    }
    if (count < 3) return false;
    std::sort(offs, offs + count);
    for (std::size_t i = 0; i + 2 < count; ++i) {
        if (offs[i + 1] == offs[i] + 1u && offs[i + 2] == offs[i] + 2u) {
            out.off_inherit_pos = offs[i];
            out.off_inherit_rot = offs[i + 1];
            out.off_inherit_scale = offs[i + 2];
            out.has_inherit = true;
            if (out_parent_world_xf && helper_addr != 0 && last_movzx_end != 0) {
                const std::size_t end_call = (std::min)(scan_len, last_movzx_end + std::size_t{16});
                for (std::size_t j = last_movzx_end; j + 5 <= end_call; ++j) {
                    if (helper[j] == 0xE8u) {
                        int32_t rel = 0;
                        std::memcpy(&rel, helper + j + 1, sizeof rel);
                        const auto signed_target = static_cast<intptr_t>(helper_addr + j + 5) + rel;
                        if (signed_target >= 0x10000) {
                            *out_parent_world_xf = static_cast<std::uintptr_t>(signed_target);
                        }
                        break;
                    }
                }
            }
            return true;
        }
    }
    return false;
}

inline bool follow_jmp_rel32(const uint8_t* code, std::size_t len, std::uintptr_t code_addr,
                             std::uintptr_t& out_target) noexcept {
    out_target = 0;
    if (!code || len < 5 || code_addr == 0u || code[0] != 0xE9u) return false;
    int32_t rel = 0;
    std::memcpy(&rel, code + 1, sizeof rel);
    const auto signed_target = static_cast<intptr_t>(code_addr + 5u) + rel;
    if (signed_target < 0x10000) return false;
    out_target = static_cast<std::uintptr_t>(signed_target);
    return true;
}

inline bool parse_scene_parent_world_body(const uint8_t* body, std::size_t len, std::uintptr_t body_addr,
                                          std::uintptr_t& out_socket_world_xf) noexcept {
    out_socket_world_xf = 0;
    if (!body || len < 16 || body_addr == 0u) return false;
    const std::size_t scan_len = (std::min)(len, std::size_t{0x1C0});
    for (std::size_t i = 0; i + 11 <= scan_len; ++i) {
        if (body[i] == 0x48u && body[i + 1] == 0x89u && body[i + 2] == 0xFAu &&
            body[i + 3] == 0x48u && body[i + 4] == 0x89u && body[i + 5] == 0xE9u &&
            body[i + 6] == 0xE8u) {
            int32_t rel = 0;
            std::memcpy(&rel, body + i + 7, sizeof rel);
            const auto signed_target = static_cast<intptr_t>(body_addr + i + 11u) + rel;
            if (signed_target >= 0x10000) {
                out_socket_world_xf = static_cast<std::uintptr_t>(signed_target);
                return true;
            }
        }
    }
    return false;
}

inline bool validate_scene_socket_world_body(const uint8_t* body, std::size_t len,
                                             std::uintptr_t fn_addr,
                                             std::uintptr_t expected_get_world_xf) noexcept {
    if (!body || len < 0x70u || fn_addr == 0u) return false;
    bool has_reg_load = false;
    const std::size_t reg_end = (std::min)(len, std::size_t{48});
    for (std::size_t i = 0; i + 7 <= reg_end; ++i) {
        if (body[i] == 0x48u && body[i + 1] == 0x8Bu && body[i + 2] == 0x89u &&
            body[i + 3] == 0x10u && body[i + 4] == 0x01u && body[i + 5] == 0x00u && body[i + 6] == 0x00u) {
            has_reg_load = true;
            break;
        }
    }
    if (!has_reg_load) return false;
    const std::size_t body_end = (std::min)(len, std::size_t{0x90});
    bool has_vcall = false;
    for (std::size_t i = 0; i + 6 <= body_end; ++i) {
        if (body[i] == 0xFFu && body[i + 1] == 0x90u &&
            body[i + 4] == 0x00u && body[i + 5] == 0x00u) {
            has_vcall = true;
            break;
        }
    }
    if (!has_vcall) return false;
    if (expected_get_world_xf != 0u) {
        bool has_world_fallback = false;
        for (std::size_t i = 0; i + 5 <= body_end; ++i) {
            if (body[i] == 0xE8u) {
                int32_t rel = 0;
                std::memcpy(&rel, body + i + 1, sizeof rel);
                const auto signed_target = static_cast<intptr_t>(fn_addr + i + 5u) + rel;
                if (signed_target >= 0x10000 &&
                    static_cast<std::uintptr_t>(signed_target) == expected_get_world_xf) {
                    has_world_fallback = true;
                    break;
                }
            }
        }
        if (!has_world_fallback) return false;
    }
    return true;
}

inline constexpr std::size_t kEffectSpawnDescBufSize = 0x280u;

struct EffectSpawnDescLayoutPod {
    std::uintptr_t off_target_weak_ref = 0x198u;
    std::uintptr_t off_target_bone_id = 0x1A0u;
    std::uintptr_t off_tail_scale = 0x1A4u;
    std::uintptr_t off_tail_flags = 0x1D8u;
    bool valid = false;
};

inline bool parse_effect_spawn_desc_dtor(const uint8_t* body, std::size_t len,
                                         EffectSpawnDescLayoutPod& out) noexcept {
    out = EffectSpawnDescLayoutPod{};
    if (!body || len < 32u) return false;
    const std::size_t scan_len = (std::min)(len, std::size_t{0x120});
    for (std::size_t i = 0; i + 7u <= scan_len; ++i) {
        const uint8_t rex = body[i];
        const uint8_t op = body[i + 1u];
        const uint8_t modrm = body[i + 2u];
        if ((rex != 0x48u && rex != 0x49u) || op != 0x8Du ||
            (modrm & 0xF8u) != 0x88u || (modrm & 7u) == 4u) {
            continue;
        }
        uint32_t disp88 = 0;
        std::memcpy(&disp88, body + i + 3u, sizeof disp88);
        if (disp88 != 0x88u) continue;

        bool has_80 = false;
        const std::size_t fwd_end = (std::min)(scan_len, i + std::size_t{28});
        for (std::size_t j = i + 7u; j + 7u <= fwd_end; ++j) {
            if (body[j] == rex && body[j + 1u] == 0x8Du && body[j + 2u] == modrm) {
                uint32_t disp80 = 0;
                std::memcpy(&disp80, body + j + 3u, sizeof disp80);
                if (disp80 == 0x80u) {
                    has_80 = true;
                    break;
                }
            }
        }
        if (!has_80) continue;

        const std::size_t back_start = (i >= 24u) ? (i - 24u) : 0u;
        for (std::size_t k = i; k > back_start;) {
            --k;
            if (k + 7u <= i && body[k] == rex && body[k + 1u] == 0x8Du && body[k + 2u] == modrm) {
                uint32_t target_off = 0;
                std::memcpy(&target_off, body + k + 3u, sizeof target_off);
                if (target_off >= 0x180u && target_off <= 0x220u && (target_off & 7u) == 0u) {
                    out.off_target_weak_ref = static_cast<std::uintptr_t>(target_off);
                    out.off_target_bone_id = static_cast<std::uintptr_t>(target_off) + 8u;
                    out.off_tail_scale = static_cast<std::uintptr_t>(target_off) + 0x0Cu;
                    out.off_tail_flags = static_cast<std::uintptr_t>(target_off) + 0x40u;
                    out.valid = (out.off_tail_flags + 8u <= kEffectSpawnDescBufSize);
                    return out.valid;
                }
            }
        }
    }
    return false;
}

inline bool parse_effect_spawn_desc_ctor(const uint8_t* body, std::size_t len,
                                         EffectSpawnDescLayoutPod& out) noexcept {
    out = EffectSpawnDescLayoutPod{};
    if (!body || len < 64u) return false;
    const std::size_t scan_len = (std::min)(len, std::size_t{0x140});
    std::uintptr_t tail_scale_off = 0;
    std::uintptr_t tail_flags_off = 0;
    for (std::size_t i = 0; i + 10u <= scan_len;) {
        std::size_t ins_len = 0;
        std::size_t op_off = 0;
        const uint8_t b0 = body[i];
        if ((b0 == 0x41u || b0 == 0x48u || b0 == 0x49u) && i + 11u <= scan_len && body[i + 1u] == 0xC7u) {
            ins_len = 11u;
            op_off = i + 1u;
        } else if (b0 == 0xC7u) {
            ins_len = 10u;
            op_off = i;
        } else {
            ++i;
            continue;
        }
        const uint8_t modrm = body[op_off + 1u];
        if ((modrm & 0xF8u) != 0x80u || (modrm & 7u) == 4u) {
            ++i;
            continue;
        }
        uint32_t disp = 0;
        uint32_t imm = 0;
        std::memcpy(&disp, body + op_off + 2u, sizeof disp);
        std::memcpy(&imm, body + op_off + 6u, sizeof imm);
        if (imm == 0x3F800000u && disp >= 0x18Cu && disp <= 0x240u && tail_scale_off == 0u) {
            tail_scale_off = static_cast<std::uintptr_t>(disp);
        } else if (imm == 0x0100FF00u && disp >= 0x1B0u && disp <= 0x270u && tail_flags_off == 0u) {
            tail_flags_off = static_cast<std::uintptr_t>(disp);
        }
        i += ins_len;
    }
    if (tail_scale_off == 0u || tail_flags_off == 0u ||
        tail_flags_off != tail_scale_off + 0x34u ||
        ((tail_scale_off - 0x0Cu) & 7u) != 0u ||
        tail_flags_off + 8u > kEffectSpawnDescBufSize) {
        return false;
    }
    out.off_target_weak_ref = tail_scale_off - 0x0Cu;
    out.off_target_bone_id = tail_scale_off - 4u;
    out.off_tail_scale = tail_scale_off;
    out.off_tail_flags = tail_flags_off;
    out.valid = true;
    return true;
}

inline bool combine_effect_spawn_desc_layouts(bool have_dtor, const EffectSpawnDescLayoutPod& dtor,
                                              bool have_ctor, const EffectSpawnDescLayoutPod& ctor,
                                              EffectSpawnDescLayoutPod& out) noexcept {
    out = EffectSpawnDescLayoutPod{};
    if (have_dtor && !dtor.valid) return false;
    if (have_ctor && !ctor.valid) return false;
    if (have_dtor && have_ctor) {
        if (dtor.off_target_weak_ref != ctor.off_target_weak_ref ||
            dtor.off_target_bone_id != ctor.off_target_bone_id ||
            dtor.off_tail_scale != ctor.off_tail_scale ||
            dtor.off_tail_flags != ctor.off_tail_flags) {
            return false;
        }
        out = dtor;
        return true;
    }
    if (have_dtor) {
        out = dtor;
        return true;
    }
    if (have_ctor) {
        out = ctor;
        return true;
    }
    return false;
}

struct StringTableLayoutPod {
    std::uintptr_t off_entries = 0;
    std::uintptr_t off_count = 0;
    std::uintptr_t entry_stride = 0;
    std::uintptr_t off_entry_row = 0;
    std::uintptr_t off_row_holder = 0x10u;
    bool valid = false;
    std::uintptr_t off_entry_name = 0;
    bool has_entry_name = false;
};

inline bool parse_string_get_by_row_wrapper(const uint8_t* code, std::size_t len, std::uintptr_t code_addr,
                                            std::uintptr_t& out_target, bool& out_is_jmp) noexcept {
    out_target = 0;
    out_is_jmp = false;
    if (!code || len < 5) return false;
    if (code[0] == 0xE9u) {
        int32_t rel = 0;
        std::memcpy(&rel, code + 1, sizeof rel);
        out_target = static_cast<std::uintptr_t>(static_cast<intptr_t>(code_addr + 5) + rel);
        out_is_jmp = true;
        return true;
    }
    const std::size_t scan_len = (std::min)(len, std::size_t{0x28});
    for (std::size_t pos = 7; pos + 5 <= scan_len; ++pos) {
        if (code[pos] != 0xE8u) continue;
        const std::size_t min_k = (pos >= 10) ? (pos - 10) : 0;
        bool has_rcx_load = false;
        for (std::size_t k = min_k; k + 7 <= pos; ++k) {
            if (code[k] == 0x48u && code[k + 1] == 0x8Bu && code[k + 2] == 0x0Du) {
                has_rcx_load = true;
                break;
            }
        }
        if (has_rcx_load) {
            int32_t rel = 0;
            std::memcpy(&rel, code + pos + 1, sizeof rel);
            out_target = static_cast<std::uintptr_t>(static_cast<intptr_t>(code_addr + pos + 5) + rel);
            out_is_jmp = false;
            return true;
        }
    }
    return false;
}

inline bool parse_string_table_body(const uint8_t* body, std::size_t body_len,
                                    StringTableLayoutPod& out) noexcept {
    out = StringTableLayoutPod{};
    if (!body || body_len < 0x30) return false;
    const std::size_t scan_len = (std::min)(body_len, std::size_t{0x160});
    const auto is_table_off = [](uint8_t d) noexcept -> bool {
        return d == 0x08u || d == 0x18u || d == 0x20u || d == 0x28u;
    };
    const auto is_entries_off = [](uint8_t d) noexcept -> bool {
        return d == 0x18u || d == 0x20u || d == 0x28u;
    };

    std::uintptr_t off_count = 0;
    std::uintptr_t off_entries = 0;
    std::uintptr_t entry_stride = 0;
    std::size_t entries_end = 0;

    for (std::size_t i = 0; i < scan_len; ++i) {
        if (off_count == 0u) {
            if (i + 3 <= scan_len && body[i] == 0x3Bu && body[i + 1] == 0x51u && is_table_off(body[i + 2])) {
                off_count = body[i + 2];
            } else if (i + 4 <= scan_len && body[i] == 0x44u && body[i + 1] == 0x3Bu &&
                       body[i + 2] == 0x41u && is_table_off(body[i + 3])) {
                off_count = body[i + 3];
            }
        }
        if (entry_stride == 0u) {
            std::uintptr_t cand_stride = 0;
            std::size_t stride_end = 0;
            if (i + 4 <= scan_len && body[i] == 0x48u && body[i + 1] == 0xC1u &&
                body[i + 2] >= 0xE0u && body[i + 2] <= 0xE7u &&
                (body[i + 3] == 3u || body[i + 3] == 4u)) {
                const std::size_t min_p = (i >= 16) ? (i - 16) : 0;
                bool has_mul3 = false;
                for (std::size_t p = min_p; p + 2 <= i; ++p) {
                    if (body[p] == 0x48u && (body[p + 1] == 0x03u || body[p + 1] == 0x8Du)) {
                        has_mul3 = true;
                        break;
                    }
                }
                if (has_mul3) {
                    cand_stride = (body[i + 3] == 3u) ? 0x18u : 0x30u;
                    stride_end = i + 4;
                }
            } else if (i + 4 <= scan_len &&
                       (body[i] == 0x48u || body[i] == 0x49u || body[i] == 0x4Cu) &&
                       body[i + 1] == 0x6Bu && (body[i + 2] & 0xC0u) == 0xC0u &&
                       (body[i + 3] == 0x18u || body[i + 3] == 0x30u)) {
                cand_stride = body[i + 3];
                stride_end = i + 4;
            }
            if (cand_stride != 0u) {
                const std::size_t end_e = (std::min)(scan_len, stride_end + std::size_t{16});
                for (std::size_t j = stride_end; j + 4 <= end_e; ++j) {
                    if ((body[j] == 0x48u || body[j] == 0x4Cu) && body[j + 1] == 0x03u &&
                        (body[j + 2] & 0xC0u) == 0x40u && (body[j + 2] & 7u) != 4u &&
                        is_entries_off(body[j + 3])) {
                        entry_stride = cand_stride;
                        off_entries = body[j + 3];
                        entries_end = j + 4;
                        break;
                    }
                }
            }
        }
    }

    if (off_count == 0u || off_entries == 0u || off_entries == off_count ||
        (entry_stride != 0x18u && entry_stride != 0x30u) || entries_end == 0u) {
        return false;
    }

    bool has_primary_row = false;
    std::uintptr_t primary_row = 0;
    bool has_fallback_row = false;
    std::uintptr_t fallback_row = 0;
    for (std::size_t i = entries_end; i + 4 <= scan_len; ++i) {
        if (i + 5 <= scan_len && body[i] == 0x48u && body[i + 1] == 0x83u &&
            body[i + 2] == 0x7Fu && body[i + 4] == 0x00u) {
            const std::uintptr_t d = body[i + 3];
            if (d > 0u && d < entry_stride && (d % 8u) == 0u) {
                primary_row = d;
                has_primary_row = true;
                break;
            }
        }
        if (body[i] == 0x48u && body[i + 1] == 0x8Bu && body[i + 2] == 0x47u) {
            const std::uintptr_t d = body[i + 3];
            if (d > 0u && d < entry_stride && (d % 8u) == 0u) {
                primary_row = d;
                has_primary_row = true;
                break;
            }
        }
        if (!has_fallback_row && body[i] == 0x48u && body[i + 1] == 0x8Bu && body[i + 2] == 0x7Fu) {
            const std::uintptr_t d = body[i + 3];
            if (d > 0u && d < entry_stride && (d % 8u) == 0u) {
                fallback_row = d;
                has_fallback_row = true;
            }
        }
    }
    if (!has_primary_row && !has_fallback_row) return false;
    out.off_entries = off_entries;
    out.off_count = off_count;
    out.entry_stride = entry_stride;
    out.off_entry_row = has_primary_row ? primary_row : fallback_row;
    out.off_row_holder = 0x10u;
    out.valid = true;
    return true;
}

inline bool parse_part_socket_spec(std::string_view spec,
                                   std::string_view& out_part,
                                   std::string_view& out_sub_socket) noexcept {
    out_part = {};
    out_sub_socket = {};
    constexpr std::string_view kPrefix = "part:";
    if (spec.size() <= kPrefix.size() || spec.substr(0, kPrefix.size()) != kPrefix) {
        return false;
    }
    const std::string_view rest = spec.substr(kPrefix.size());
    const std::size_t slash = rest.find('/');
    if (slash == std::string_view::npos) {
        if (rest.empty()) return false;
        out_part = rest;
        return true;
    }
    if (slash == 0u || slash + 1u >= rest.size()) {
        return false;
    }
    out_part = rest.substr(0, slash);
    out_sub_socket = rest.substr(slash + 1u);
    return true;
}

enum class PartAliasKind : uint8_t {
    None = 0,
    MainWeapon = 1,
    SubWeapon = 2,
    RangedWeapon = 3,
};

struct PartAliasMatch {
    PartAliasKind kind = PartAliasKind::None;
    int score = 0;
};

inline void ascii_lower_copy(std::string_view src, char* dst, std::size_t cap, std::size_t& out_len) noexcept {
    out_len = (std::min)(src.size(), cap > 0 ? cap - 1 : std::size_t{0});
    for (std::size_t i = 0; i < out_len; ++i) {
        const unsigned char c = static_cast<unsigned char>(src[i]);
        dst[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
    }
    if (cap > 0) dst[out_len] = '\0';
}

inline bool sv_contains(std::string_view hay, std::string_view needle) noexcept {
    return !needle.empty() && hay.find(needle) != std::string_view::npos;
}

inline bool sv_ends_with(std::string_view hay, std::string_view suffix) noexcept {
    return hay.size() >= suffix.size() && hay.substr(hay.size() - suffix.size()) == suffix;
}

inline PartAliasKind parse_part_alias_name(std::string_view part_name) noexcept {
    char buf[64]{};
    std::size_t len = 0;
    ascii_lower_copy(part_name, buf, sizeof buf, len);
    if (len != part_name.size()) return PartAliasKind::None;
    const std::string_view lo(buf, len);
    if (lo == "@mainweapon") return PartAliasKind::MainWeapon;
    if (lo == "@subweapon") return PartAliasKind::SubWeapon;
    if (lo == "@rangedweapon") return PartAliasKind::RangedWeapon;
    return PartAliasKind::None;
}

inline PartAliasMatch classify_weapon_part_alias(std::string_view part_name,
                                                 std::string_view req_socket_name,
                                                 std::string_view bag_socket_name) noexcept {
    char pbuf[128]{}, rbuf[128]{}, bbuf[128]{};
    std::size_t plen = 0, rlen = 0, blen = 0;
    ascii_lower_copy(part_name, pbuf, sizeof pbuf, plen);
    ascii_lower_copy(req_socket_name, rbuf, sizeof rbuf, rlen);
    ascii_lower_copy(bag_socket_name, bbuf, sizeof bbuf, blen);
    const std::string_view p(pbuf, plen), r(rbuf, rlen), b(bbuf, blen);
    if (p.empty()) return {};

    constexpr std::string_view kExcluded[] = {
        "case", "sheath", "scabbard", "holster", "quiver", "arrow", "bolt",
        "hair", "head", "face", "hel_", "_ub_", "_lb_", "_glv_", "_sho_", "_clk_",
        "cloak", "cape", "beard", "eyebrow", "tattoo", "underwear"
    };
    for (const auto ex : kExcluded) {
        if (sv_contains(p, ex)) return {};
    }

    constexpr std::string_view kPrimaryMeleeTerms[] = {
        "sword", "greatsword", "axe", "spear", "mace", "hammer",
        "halberd", "pike", "katana", "rapier"
    };
    bool is_primary_melee = false;
    for (const auto term : kPrimaryMeleeTerms) {
        if (sv_contains(p, term)) { is_primary_melee = true; break; }
    }

    const auto match_socket = [](std::string_view s) noexcept -> PartAliasKind {
        if (s.empty()) return PartAliasKind::None;
        if (sv_contains(s, "mainweapon") || sv_contains(s, "main_weapon") ||
            sv_contains(s, "weapon_r") || sv_contains(s, "sword_r") ||
            sv_contains(s, "twohand")) {
            return PartAliasKind::MainWeapon;
        }
        if (sv_contains(s, "subweapon") || sv_contains(s, "sub_weapon") ||
            sv_contains(s, "weapon_l") || sv_contains(s, "shield") ||
            sv_contains(s, "offhand") || sv_contains(s, "left_weapon")) {
            return PartAliasKind::SubWeapon;
        }
        if (sv_contains(s, "bow") || sv_contains(s, "crossbow") || sv_contains(s, "ranged")) {
            return PartAliasKind::RangedWeapon;
        }
        return PartAliasKind::None;
    };

    const PartAliasKind rk = match_socket(r);
    if (rk != PartAliasKind::None) {
        return {rk, (rk == PartAliasKind::MainWeapon && is_primary_melee) ? 105 : 100};
    }
    const PartAliasKind bk = match_socket(b);
    if (bk != PartAliasKind::None) {
        return {bk, (bk == PartAliasKind::MainWeapon && is_primary_melee) ? 105 : 100};
    }

    if (sv_contains(p, "bow") || sv_contains(p, "crossbow")) {
        return {PartAliasKind::RangedWeapon, 50};
    }
    if (sv_contains(p, "shield")) {
        return {PartAliasKind::SubWeapon, 50};
    }
    constexpr std::string_view kWeaponTerms[] = {
        "sword", "dagger", "axe", "mace", "hammer", "spear", "pike",
        "halberd", "blade", "greatsword", "katana", "rapier", "club",
        "staff", "wand", "weapon"
    };
    bool is_weapon_name = false;
    for (const auto term : kWeaponTerms) {
        if (sv_contains(p, term)) { is_weapon_name = true; break; }
    }
    if (!is_weapon_name) return {};
    if (sv_ends_with(p, "_l") || sv_contains(p, "_l_") ||
        sv_contains(p, "subweapon") || sv_contains(p, "offhand")) {
        return {PartAliasKind::SubWeapon, 50};
    }
    return {PartAliasKind::MainWeapon, is_primary_melee ? 55 : 50};
}

} // namespace detail

void reset() noexcept;
void ensure_hooks_installed() noexcept;
bool resolve_effect_spawn_desc_layout(std::uintptr_t addr_destroy_desc,
                                      std::uintptr_t addr_construct_desc,
                                      detail::EffectSpawnDescLayoutPod& out) noexcept;
std::uint32_t frame_thread_id() noexcept;
std::uintptr_t last_scene_ptr() noexcept;

VfxAvailability availability(void*);
bool catalog(void*, std::string_view filter, uint32_t limit,
             std::vector<VfxCatalogEntry>& out, uint32_t& total, std::string& error);
bool sockets(void*, std::uintptr_t actor, std::vector<std::string>& out, std::string& error);
bool socket_transform(void*, std::uintptr_t actor, std::string_view socket_name,
                      VfxSocketTransform& out, std::string& error);
bool spawn(void*, const VfxSpawnParams& params, uint64_t& out_id, std::string& error);
bool set_transform(void*, uint64_t id, const VfxTransformParams& xf, std::string& error);
bool stop(void*, uint64_t id, float fade_sec, std::string& error);
bool is_alive(void*, uint64_t id);
bool list_active(void*, const std::vector<uint64_t>& ids, std::vector<VfxActiveInfo>& out);
void tick(void*, float dt_sec);
void take_errors(void*, std::vector<std::string>& out);
void stop_handles(void*, const std::vector<uint64_t>& ids, float fade_sec);

bool set_playback(void*, uint64_t id, bool has_speed, float speed,
                  bool has_paused, bool paused, std::string& error);
bool restart(void*, uint64_t id, std::string& error);
bool set_looping(void*, uint64_t id, bool looping, std::string& error);
bool set_target(void*, uint64_t id, std::uintptr_t target_actor,
                std::string_view target_bone, std::string& error);

} // namespace bsx::lua::vfx_runtime
