// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "camera_input_runtime.hpp"
#include <cdal/cdal.h>
#include <cdal/ids.hpp>
#ifdef CDAL_HAS_HOOKS
#include <cdal/hooks.hpp>
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <intrin.h>

namespace bsx::lua::camera_input_runtime {
#ifdef CDAL_HAS_HOOKS
namespace {

constexpr bool is_canon_ptr(std::uintptr_t p) noexcept {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL;
}

class SrwExclusiveGuard {
    SRWLOCK& lock_;
public:
    explicit SrwExclusiveGuard(SRWLOCK& lock) noexcept : lock_(lock) { AcquireSRWLockExclusive(&lock_); }
    ~SrwExclusiveGuard() { ReleaseSRWLockExclusive(&lock_); }
    SrwExclusiveGuard(const SrwExclusiveGuard&) = delete;
    SrwExclusiveGuard& operator=(const SrwExclusiveGuard&) = delete;
};

using TpsSlot2Fn = void(__fastcall*)(std::uintptr_t tps_mode, float dt);
using ModeSlot4Fn = void(__fastcall*)(std::uintptr_t cam_mode);
using BuildSnapshotFn = std::uintptr_t(__fastcall*)(std::uintptr_t preset, std::uintptr_t out_snap, float zoom_ratio);
using StickDeadzoneFn = void(__fastcall*)(float* vec2, float deadzone);

constexpr std::size_t kMaxRightStickRetAddrs = 32u;

struct CameraSavedPreset {
    bool active = false;
    std::uintptr_t preset = 0;
    float orig_apply_rate = 0.0f;
    float orig_input_damping = 0.0f;
    float orig_pivot_damping = 0.0f;
    float orig_sway_len = 0.0f;
    uint8_t orig_shake = 1;
    uint8_t orig_pitch_zoom = 1;
    bool wrote_damping = false;
    bool wrote_pivot = false;
    bool wrote_sway = false;
    bool wrote_shake = false;
    bool wrote_pitch_zoom = false;
};

struct State {
    SRWLOCK cam_init_lock = SRWLOCK_INIT;
    bool cam_hook_attempted = false;
    bool cam_hook_ready = false;
    std::string cam_hook_err;
    cdal::hooks::FunctionHook<TpsSlot2Fn> tps_hook{};
    cdal::hooks::FunctionHook<ModeSlot4Fn> mode_hook{};
    cdal::hooks::FunctionHook<BuildSnapshotFn> snap_hook{};

    std::atomic<float> distance_scale{1.0f};
    std::atomic<float> distance_hook_scale{1.0f};
    std::atomic<float> offset_x{0.0f};
    std::atomic<float> offset_y{0.0f};
    std::atomic<float> offset_z{0.0f};
    std::atomic<float> yaw_speed{1.0f};
    std::atomic<float> pitch_speed{1.0f};
    std::atomic<float> turn_hook_scale{1.0f};
    std::atomic<bool> has_input_damping{false};
    std::atomic<float> input_damping{0.0f};
    std::atomic<bool> has_pivot_smoothing{false};
    std::atomic<float> pivot_smoothing{0.0f};
    std::atomic<float> sway_scale{1.0f};
    std::atomic<bool> pitch_zoom{true};
    std::atomic<bool> camera_shake{true};

    SRWLOCK pad_init_lock = SRWLOCK_INIT;
    bool pad_hook_attempted = false;
    bool pad_hook_ready = false;
    std::string pad_hook_err;
    cdal::hooks::FunctionHook<StickDeadzoneFn> stick_hook{};
    std::uintptr_t right_stick_ret_addrs[kMaxRightStickRetAddrs]{};
    std::size_t right_stick_ret_count = 0;

    std::uintptr_t deadzone_float_addr = 0;
    bool orig_deadzone_captured = false;
    float orig_deadzone = 0.15f;

    std::atomic<float> sens_x{1.0f};
    std::atomic<float> sens_y{1.0f};
    std::atomic<float> sens_hook_scale{1.0f};
    std::atomic<bool> has_inner_deadzone{false};
    std::atomic<float> inner_deadzone{0.15f};
    std::atomic<float> outer_deadzone{0.0f};
    std::atomic<float> curve{1.0f};
} g_st;

// ---------------------------------------------------------------------------
// POD noexcept SEH helpers (no C++ objects with destructors inside __try)
// ---------------------------------------------------------------------------

bool seh_read_f32(std::uintptr_t addr, float& out) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const float*>(addr);
        return std::isfinite(out) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_f32(std::uintptr_t addr, float val) noexcept {
    if (!is_canon_ptr(addr) || !std::isfinite(val)) return false;
    __try {
        *reinterpret_cast<float*>(addr) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_scale_tps_deltas(std::uintptr_t tps_mode, float yaw_scale, float pitch_scale) noexcept {
    if (!is_canon_ptr(tps_mode)) return false;
    __try {
        if (std::fabs(yaw_scale - 1.0f) > 1e-4f) {
            float* py = reinterpret_cast<float*>(tps_mode + 0x358u);
            if (std::isfinite(*py)) *py *= yaw_scale;
        }
        if (std::fabs(pitch_scale - 1.0f) > 1e-4f) {
            float* pp = reinterpret_cast<float*>(tps_mode + 0x35Cu);
            if (std::isfinite(*pp)) *pp *= pitch_scale;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_apply_preset_overrides(
    std::uintptr_t mode,
    bool has_damping, float damping,
    bool has_pivot, float pivot,
    float sway_scale,
    bool pitch_zoom,
    bool shake,
    CameraSavedPreset& saved) noexcept
{
    saved = CameraSavedPreset{};
    if (!is_canon_ptr(mode)) return false;
    __try {
        const std::uintptr_t preset = *reinterpret_cast<const std::uintptr_t*>(mode + 8u);
        if (!is_canon_ptr(preset)) return false;
        saved.preset = preset;
        if (has_damping) {
            saved.orig_apply_rate = *reinterpret_cast<const float*>(preset + 0x4Cu);
            saved.orig_input_damping = *reinterpret_cast<const float*>(preset + 0x50u);
            *reinterpret_cast<float*>(preset + 0x50u) = damping;
            if (damping <= 0.001f) *reinterpret_cast<float*>(preset + 0x4Cu) = 1.0f;
            saved.wrote_damping = true;
        }
        if (has_pivot) {
            saved.orig_pivot_damping = *reinterpret_cast<const float*>(preset + 0x80u);
            *reinterpret_cast<float*>(preset + 0x80u) = pivot;
            saved.wrote_pivot = true;
        }
        if (std::fabs(sway_scale - 1.0f) > 1e-4f) {
            saved.orig_sway_len = *reinterpret_cast<const float*>(preset + 0x94u);
            if (std::isfinite(saved.orig_sway_len)) {
                *reinterpret_cast<float*>(preset + 0x94u) = saved.orig_sway_len * sway_scale;
                saved.wrote_sway = true;
            }
        }
        if (!shake) {
            saved.orig_shake = *reinterpret_cast<const uint8_t*>(preset + 0xA9u);
            *reinterpret_cast<uint8_t*>(preset + 0xA9u) = 0u;
            saved.wrote_shake = true;
        }
        if (!pitch_zoom) {
            saved.orig_pitch_zoom = *reinterpret_cast<const uint8_t*>(preset + 0xB1u);
            *reinterpret_cast<uint8_t*>(preset + 0xB1u) = 0u;
            saved.wrote_pitch_zoom = true;
        }
        saved.active = saved.wrote_damping || saved.wrote_pivot || saved.wrote_sway ||
                       saved.wrote_shake || saved.wrote_pitch_zoom;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        saved = CameraSavedPreset{};
        return false;
    }
}

void seh_restore_preset_overrides(const CameraSavedPreset& saved) noexcept {
    if (!saved.active || !is_canon_ptr(saved.preset)) return;
    __try {
        const std::uintptr_t preset = saved.preset;
        if (saved.wrote_damping) {
            *reinterpret_cast<float*>(preset + 0x4Cu) = saved.orig_apply_rate;
            *reinterpret_cast<float*>(preset + 0x50u) = saved.orig_input_damping;
        }
        if (saved.wrote_pivot) *reinterpret_cast<float*>(preset + 0x80u) = saved.orig_pivot_damping;
        if (saved.wrote_sway) *reinterpret_cast<float*>(preset + 0x94u) = saved.orig_sway_len;
        if (saved.wrote_shake) *reinterpret_cast<uint8_t*>(preset + 0xA9u) = saved.orig_shake;
        if (saved.wrote_pitch_zoom) *reinterpret_cast<uint8_t*>(preset + 0xB1u) = saved.orig_pitch_zoom;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void seh_patch_snapshot(
    std::uintptr_t out_snap,
    float dist_scale,
    float ox,
    float oy,
    float oz) noexcept
{
    if (!is_canon_ptr(out_snap)) return;
    __try {
        if (std::fabs(dist_scale - 1.0f) > 1e-4f) {
            float* pzoom = reinterpret_cast<float*>(out_snap + 0x3Cu);
            float* pmax = reinterpret_cast<float*>(out_snap + 0x40u);
            if (std::isfinite(*pzoom)) *pzoom = (std::max)(0.25f, *pzoom * dist_scale);
            if (std::isfinite(*pmax)) *pmax = (std::max)(*pzoom, *pmax * dist_scale);
        }
        if (std::fabs(ox) > 1e-4f) {
            *reinterpret_cast<float*>(out_snap + 0x04u) += ox;
            *reinterpret_cast<float*>(out_snap + 0x7Cu) += ox;
        }
        if (std::fabs(oy) > 1e-4f) {
            *reinterpret_cast<float*>(out_snap + 0x08u) += oy;
            *reinterpret_cast<float*>(out_snap + 0x78u) += oy;
        }
        if (std::fabs(oz) > 1e-4f) {
            *reinterpret_cast<float*>(out_snap + 0x0Cu) += oz;
            *reinterpret_cast<float*>(out_snap + 0x24u) += oz;
            *reinterpret_cast<float*>(out_snap + 0x80u) += oz;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool seh_try_pitch_zoom_suppress(std::uintptr_t mode, std::uintptr_t& out_preset, uint8_t& out_orig) noexcept {
    out_preset = 0;
    out_orig = 1;
    if (!is_canon_ptr(mode)) return false;
    __try {
        const std::uintptr_t preset = *reinterpret_cast<const std::uintptr_t*>(mode + 8u);
        if (!is_canon_ptr(preset)) return false;
        out_preset = preset;
        out_orig = *reinterpret_cast<const uint8_t*>(preset + 0xB1u);
        *reinterpret_cast<uint8_t*>(preset + 0xB1u) = 0u;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_preset = 0;
        return false;
    }
}

void seh_restore_pitch_zoom(std::uintptr_t preset, uint8_t orig) noexcept {
    if (!is_canon_ptr(preset)) return;
    __try {
        *reinterpret_cast<uint8_t*>(preset + 0xB1u) = orig;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void reshape_right_stick(float& x, float& y, float outer_dz, float curve, float sx, float sy) noexcept {
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    const float r = std::sqrt(x * x + y * y);
    if (r > 1e-6f) {
        const float denom = (std::max)(0.05f, 1.0f - outer_dz);
        const float r_norm = (std::min)(1.0f, r / denom);
        const float r_curved = (std::fabs(curve - 1.0f) > 1e-4f) ? std::pow(r_norm, curve) : r_norm;
        const float scale = r_curved / r;
        x *= scale;
        y *= scale;
    }
    x = (std::max)(-6.0f, (std::min)(6.0f, x * sx));
    y = (std::max)(-6.0f, (std::min)(6.0f, y * sy));
}

bool seh_reshape_vec2(float* vec2, float outer_dz, float curve, float sx, float sy) noexcept {
    if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(vec2))) return false;
    __try {
        float x = vec2[0];
        float y = vec2[1];
        if (!std::isfinite(x) || !std::isfinite(y)) return false;
        reshape_right_stick(x, y, outer_dz, curve, sx, sy);
        vec2[0] = x;
        vec2[1] = y;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall detour_tps_slot2(std::uintptr_t tps_mode, float dt) {
    const float turn_hook = g_st.turn_hook_scale.load(std::memory_order_relaxed);
    const float ys = (std::max)(0.05f, (std::min)(10.0f, g_st.yaw_speed.load(std::memory_order_relaxed) * turn_hook));
    const float ps = (std::max)(0.05f, (std::min)(10.0f, g_st.pitch_speed.load(std::memory_order_relaxed) * turn_hook));
    if (std::fabs(ys - 1.0f) > 1e-4f || std::fabs(ps - 1.0f) > 1e-4f) {
        (void)seh_scale_tps_deltas(tps_mode, ys, ps);
    }

    const bool has_damping = g_st.has_input_damping.load(std::memory_order_acquire);
    const float damping = g_st.input_damping.load(std::memory_order_relaxed);
    const bool has_pivot = g_st.has_pivot_smoothing.load(std::memory_order_acquire);
    const float pivot = g_st.pivot_smoothing.load(std::memory_order_relaxed);
    const float sway = g_st.sway_scale.load(std::memory_order_relaxed);
    const bool pzoom = g_st.pitch_zoom.load(std::memory_order_relaxed);
    const bool shake = g_st.camera_shake.load(std::memory_order_relaxed);

    CameraSavedPreset saved{};
    const bool need_preset = has_damping || has_pivot || std::fabs(sway - 1.0f) > 1e-4f ||
                             !pzoom || !shake;
    if (need_preset) {
        (void)seh_apply_preset_overrides(tps_mode, has_damping, damping, has_pivot, pivot,
                                         sway, pzoom, shake, saved);
    }

    auto orig = g_st.tps_hook.original();
    if (orig) orig(tps_mode, dt);

    if (saved.active) {
        seh_restore_preset_overrides(saved);
    }
}

void __fastcall detour_mode_slot4(std::uintptr_t cam_mode) {
    const bool pzoom = g_st.pitch_zoom.load(std::memory_order_relaxed);
    std::uintptr_t saved_preset = 0;
    uint8_t saved_orig = 1;
    bool overridden = false;
    if (!pzoom) {
        overridden = seh_try_pitch_zoom_suppress(cam_mode, saved_preset, saved_orig);
    }
    auto orig = g_st.mode_hook.original();
    if (orig) orig(cam_mode);
    if (overridden) {
        seh_restore_pitch_zoom(saved_preset, saved_orig);
    }
}

std::uintptr_t __fastcall detour_build_snapshot(std::uintptr_t preset, std::uintptr_t out_snap, float zoom_ratio) {
    auto orig = g_st.snap_hook.original();
    const std::uintptr_t ret = orig ? orig(preset, out_snap, zoom_ratio) : out_snap;
    const float dist = (std::max)(0.25f, (std::min)(4.0f,
        g_st.distance_scale.load(std::memory_order_relaxed) *
        g_st.distance_hook_scale.load(std::memory_order_relaxed)));
    const float ox = g_st.offset_x.load(std::memory_order_relaxed);
    const float oy = g_st.offset_y.load(std::memory_order_relaxed);
    const float oz = g_st.offset_z.load(std::memory_order_relaxed);
    if (std::fabs(dist - 1.0f) > 1e-4f || std::fabs(ox) > 1e-4f ||
        std::fabs(oy) > 1e-4f || std::fabs(oz) > 1e-4f) {
        seh_patch_snapshot(ret ? ret : out_snap, dist, ox, oy, oz);
    }
    return ret;
}

bool is_right_stick_return_addr(std::uintptr_t ret) noexcept {
    const std::size_t n = g_st.right_stick_ret_count;
    for (std::size_t i = 0; i < n; ++i) {
        if (g_st.right_stick_ret_addrs[i] == ret) return true;
    }
    return false;
}

void __fastcall detour_stick_deadzone(float* vec2, float deadzone) {
    const auto orig = g_st.stick_hook.original();
    const auto ret = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    if (!is_right_stick_return_addr(ret)) {
        if (orig) orig(vec2, deadzone);
        return;
    }

    float effective_dz = deadzone;
    if (g_st.has_inner_deadzone.load(std::memory_order_acquire)) {
        effective_dz = (std::max)(0.0f, (std::min)(0.9f, g_st.inner_deadzone.load(std::memory_order_relaxed)));
    }
    if (orig) orig(vec2, effective_dz);

    const float sens_hook = g_st.sens_hook_scale.load(std::memory_order_relaxed);
    const float sx = (std::max)(0.05f, (std::min)(10.0f, g_st.sens_x.load(std::memory_order_relaxed) * sens_hook));
    const float sy = (std::max)(0.05f, (std::min)(10.0f, g_st.sens_y.load(std::memory_order_relaxed) * sens_hook));
    const float odz = g_st.outer_deadzone.load(std::memory_order_relaxed);
    const float cv = g_st.curve.load(std::memory_order_relaxed);
    if (std::fabs(sx - 1.0f) > 1e-4f || std::fabs(sy - 1.0f) > 1e-4f ||
        odz > 1e-4f || std::fabs(cv - 1.0f) > 1e-4f) {
        (void)seh_reshape_vec2(vec2, odz, cv, sx, sy);
    }
}

bool ensure_camera_hooks(std::string& error) {
    SrwExclusiveGuard guard(g_st.cam_init_lock);
    if (g_st.cam_hook_attempted) {
        error = g_st.cam_hook_err;
        return g_st.cam_hook_ready;
    }
    g_st.cam_hook_attempted = true;
    if (!cdal_build_supports(cdal::ids::PlayerCameraTPSMode::Slot2, 0) ||
        !cdal_build_supports(cdal::ids::Camera::BuildParameterSnapshot, 0) ||
        !cdal_build_supports(cdal::ids::PlayerCameraMode::Slot4, 0)) {
        g_st.cam_hook_err = "camera rig CDAL IDs unavailable on this build";
        error = g_st.cam_hook_err;
        return false;
    }

    std::string h_err;
    if (!g_st.tps_hook.install(cdal::ids::PlayerCameraTPSMode::Slot2, detour_tps_slot2, {"BSX.Lua.Camera", 0}, &h_err)) {
        g_st.cam_hook_err = h_err.empty() ? "failed hooking PlayerCameraTPSMode::Slot2" : h_err;
        error = g_st.cam_hook_err;
        return false;
    }
    if (!g_st.snap_hook.install(cdal::ids::Camera::BuildParameterSnapshot, detour_build_snapshot, {"BSX.Lua.Camera", 0}, &h_err)) {
        g_st.tps_hook.reset();
        g_st.cam_hook_err = h_err.empty() ? "failed hooking Camera::BuildParameterSnapshot" : h_err;
        error = g_st.cam_hook_err;
        return false;
    }
    if (!g_st.mode_hook.install(cdal::ids::PlayerCameraMode::Slot4, detour_mode_slot4, {"BSX.Lua.Camera", 0}, &h_err)) {
        g_st.snap_hook.reset();
        g_st.tps_hook.reset();
        g_st.cam_hook_err = h_err.empty() ? "failed hooking PlayerCameraMode::Slot4" : h_err;
        error = g_st.cam_hook_err;
        return false;
    }

    g_st.cam_hook_ready = true;
    return true;
}

bool find_right_stick_helper_info(
    std::uintptr_t& out_helper,
    std::uintptr_t& out_dz_addr,
    std::uintptr_t* out_ret_addrs,
    std::size_t& out_ret_count,
    std::size_t max_rets) noexcept
{
    out_helper = 0;
    out_dz_addr = 0;
    out_ret_count = 0;
    if (!cdal_build_supports(cdal::ids::PlatformInput::PollXInput, 0)) return false;
    const auto addr_404 = cdal_address(cdal::ids::PlatformInput::PollXInput);
    if (!addr_404) return false;
    const auto bytes = cdal::hooks::read_original(addr_404, 640);
    if (bytes.size() < 200) return false;

    const auto mod_base = reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(nullptr));
    struct CallSite {
        std::size_t off = 0;
        std::uintptr_t target = 0;
        std::uintptr_t xmm1_data = 0;
    };
    std::vector<CallSite> sites;
    for (std::size_t i = 16; i + 5 <= bytes.size(); ++i) {
        if (bytes[i] != 0xE8) continue;
        int32_t rel = 0;
        std::memcpy(&rel, &bytes[i + 1], 4);
        const std::uintptr_t target = addr_404 + i + 5 + static_cast<std::intptr_t>(rel);
        if (target <= mod_base || target > mod_base + 0x10000000ULL) continue;

        std::uintptr_t found_data = 0;
        const std::size_t win_start = (i > 48) ? (i - 48) : 0;
        for (std::size_t j = win_start; j + 8 <= i; ++j) {
            if (bytes[j] == 0xC5 && bytes[j + 1] == 0xFA && bytes[j + 2] == 0x10 && bytes[j + 3] == 0x0D) {
                int32_t d = 0;
                std::memcpy(&d, &bytes[j + 4], 4);
                found_data = addr_404 + j + 8 + static_cast<std::intptr_t>(d);
            } else if (bytes[j] == 0xF3 && bytes[j + 1] == 0x0F && bytes[j + 2] == 0x10 && bytes[j + 3] == 0x0D) {
                int32_t d = 0;
                std::memcpy(&d, &bytes[j + 4], 4);
                found_data = addr_404 + j + 8 + static_cast<std::intptr_t>(d);
            }
        }
        if (found_data > mod_base) {
            sites.push_back({i, target, found_data});
        }
    }
    std::uintptr_t primary_ret = 0;
    for (std::size_t a = 0; a < sites.size(); ++a) {
        for (std::size_t b = a + 1; b < sites.size(); ++b) {
            if (sites[a].target == sites[b].target && sites[a].xmm1_data != sites[b].xmm1_data) {
                float probe = 0.0f;
                if (seh_read_f32(sites[b].xmm1_data, probe) && probe > 0.01f && probe < 0.9f) {
                    out_helper = sites[b].target;
                    out_dz_addr = sites[b].xmm1_data;
                    primary_ret = addr_404 + sites[b].off + 5u;
                    break;
                }
            }
        }
        if (out_helper != 0) break;
    }
    if (!out_helper || !out_dz_addr) return false;

    auto push_ret = [&](std::uintptr_t r) {
        if (!r || out_ret_count >= max_rets) return;
        for (std::size_t k = 0; k < out_ret_count; ++k) {
            if (out_ret_addrs[k] == r) return;
        }
        out_ret_addrs[out_ret_count++] = r;
    };
    push_ret(primary_ret);

    // Scan sibling controller paths (DualSense/SteamInput/HID/XInput) calling out_helper with out_dz_addr.
    const auto sib = cdal::hooks::read_original(out_helper, 0x6000u);
    for (std::size_t i = 16; i + 5 <= sib.size(); ++i) {
        if (sib[i] != 0xE8) continue;
        int32_t rel = 0;
        std::memcpy(&rel, &sib[i + 1], 4);
        const std::uintptr_t target = out_helper + i + 5 + static_cast<std::intptr_t>(rel);
        if (target != out_helper) continue;

        std::uintptr_t last_xmm1 = 0;
        const std::size_t ws = (i > 80) ? (i - 80) : 0;
        for (std::size_t j = ws; j + 8 <= i; ++j) {
            if ((sib[j] == 0xC5 && sib[j + 1] == 0xFA && sib[j + 2] == 0x10 && sib[j + 3] == 0x0D) ||
                (sib[j] == 0xF3 && sib[j + 1] == 0x0F && sib[j + 2] == 0x10 && sib[j + 3] == 0x0D)) {
                int32_t d = 0;
                std::memcpy(&d, &sib[j + 4], 4);
                last_xmm1 = out_helper + j + 8 + static_cast<std::intptr_t>(d);
            }
        }
        if (last_xmm1 == out_dz_addr) {
            push_ret(out_helper + i + 5u);
        }
    }
    return out_ret_count > 0;
}

bool ensure_gamepad_hooks(std::string& error) {
    SrwExclusiveGuard guard(g_st.pad_init_lock);
    if (g_st.pad_hook_attempted) {
        error = g_st.pad_hook_err;
        return g_st.pad_hook_ready;
    }
    g_st.pad_hook_attempted = true;

    std::uintptr_t helper_addr = 0;
    std::uintptr_t dz_addr = 0;
    std::uintptr_t rets[kMaxRightStickRetAddrs]{};
    std::size_t ret_count = 0;
    if (!find_right_stick_helper_info(helper_addr, dz_addr, rets, ret_count, kMaxRightStickRetAddrs)) {
        g_st.pad_hook_err = "right-stick deadzone helper unresolved from PlatformInput::PollXInput";
        error = g_st.pad_hook_err;
        return false;
    }

    for (std::size_t i = 0; i < ret_count; ++i) {
        g_st.right_stick_ret_addrs[i] = rets[i];
    }
    g_st.right_stick_ret_count = ret_count;

    float orig_dz = 0.15f;
    if (dz_addr && seh_read_f32(dz_addr, orig_dz)) {
        g_st.deadzone_float_addr = dz_addr;
        g_st.orig_deadzone = orig_dz;
        g_st.orig_deadzone_captured = true;
    }

    std::string h_err;
    if (!g_st.stick_hook.install_at(helper_addr, &detour_stick_deadzone, {"BSX.Lua.Gamepad", 0}, &h_err)) {
        g_st.pad_hook_err = h_err.empty() ? "failed hooking gamepad stick deadzone helper" : h_err;
        error = g_st.pad_hook_err;
        return false;
    }

    g_st.pad_hook_ready = true;
    return true;
}

} // namespace

void reset() noexcept {
    g_st.distance_scale.store(1.0f, std::memory_order_release);
    g_st.distance_hook_scale.store(1.0f, std::memory_order_release);
    g_st.offset_x.store(0.0f, std::memory_order_release);
    g_st.offset_y.store(0.0f, std::memory_order_release);
    g_st.offset_z.store(0.0f, std::memory_order_release);
    g_st.yaw_speed.store(1.0f, std::memory_order_release);
    g_st.pitch_speed.store(1.0f, std::memory_order_release);
    g_st.turn_hook_scale.store(1.0f, std::memory_order_release);
    g_st.has_input_damping.store(false, std::memory_order_release);
    g_st.input_damping.store(0.0f, std::memory_order_relaxed);
    g_st.has_pivot_smoothing.store(false, std::memory_order_release);
    g_st.pivot_smoothing.store(0.0f, std::memory_order_relaxed);
    g_st.sway_scale.store(1.0f, std::memory_order_release);
    g_st.pitch_zoom.store(true, std::memory_order_release);
    g_st.camera_shake.store(true, std::memory_order_release);

    g_st.sens_x.store(1.0f, std::memory_order_release);
    g_st.sens_y.store(1.0f, std::memory_order_release);
    g_st.sens_hook_scale.store(1.0f, std::memory_order_release);
    g_st.has_inner_deadzone.store(false, std::memory_order_release);
    g_st.outer_deadzone.store(0.0f, std::memory_order_release);
    g_st.curve.store(1.0f, std::memory_order_release);

    if (g_st.orig_deadzone_captured && g_st.deadzone_float_addr) {
        (void)seh_write_f32(g_st.deadzone_float_addr, g_st.orig_deadzone);
        g_st.inner_deadzone.store(g_st.orig_deadzone, std::memory_order_relaxed);
    }
}

bool set_distance_scale(float scale, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.distance_scale.store(scale, std::memory_order_release);
    return true;
}
float get_distance_scale() noexcept { return g_st.distance_scale.load(std::memory_order_acquire); }

bool set_offset_x(float v, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.offset_x.store(v, std::memory_order_release);
    return true;
}
float get_offset_x() noexcept { return g_st.offset_x.load(std::memory_order_acquire); }

bool set_offset_y(float v, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.offset_y.store(v, std::memory_order_release);
    return true;
}
float get_offset_y() noexcept { return g_st.offset_y.load(std::memory_order_acquire); }

bool set_offset_z(float v, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.offset_z.store(v, std::memory_order_release);
    return true;
}
float get_offset_z() noexcept { return g_st.offset_z.load(std::memory_order_acquire); }

bool set_yaw_speed(float scale, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.yaw_speed.store(scale, std::memory_order_release);
    return true;
}
float get_yaw_speed() noexcept { return g_st.yaw_speed.load(std::memory_order_acquire); }

bool set_pitch_speed(float scale, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.pitch_speed.store(scale, std::memory_order_release);
    return true;
}
float get_pitch_speed() noexcept { return g_st.pitch_speed.load(std::memory_order_acquire); }

bool set_input_damping(bool active, float v, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.input_damping.store(v, std::memory_order_relaxed);
    g_st.has_input_damping.store(active, std::memory_order_release);
    return true;
}
bool get_input_damping(float& out_v) noexcept {
    out_v = g_st.input_damping.load(std::memory_order_relaxed);
    return g_st.has_input_damping.load(std::memory_order_acquire);
}

bool set_pivot_smoothing(bool active, float v, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.pivot_smoothing.store(v, std::memory_order_relaxed);
    g_st.has_pivot_smoothing.store(active, std::memory_order_release);
    return true;
}
bool get_pivot_smoothing(float& out_v) noexcept {
    out_v = g_st.pivot_smoothing.load(std::memory_order_relaxed);
    return g_st.has_pivot_smoothing.load(std::memory_order_acquire);
}

bool set_sway_scale(float scale, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.sway_scale.store(scale, std::memory_order_release);
    return true;
}
float get_sway_scale() noexcept { return g_st.sway_scale.load(std::memory_order_acquire); }

bool set_pitch_zoom(bool enabled, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.pitch_zoom.store(enabled, std::memory_order_release);
    return true;
}
bool get_pitch_zoom() noexcept { return g_st.pitch_zoom.load(std::memory_order_acquire); }

bool set_camera_shake(bool enabled, std::string& error) {
    if (!ensure_camera_hooks(error)) return false;
    g_st.camera_shake.store(enabled, std::memory_order_release);
    return true;
}
bool get_camera_shake() noexcept { return g_st.camera_shake.load(std::memory_order_acquire); }

bool get_camera_rig(CameraRigSnapshot& out) noexcept {
    out.distance_scale = g_st.distance_scale.load(std::memory_order_acquire);
    out.offset_x = g_st.offset_x.load(std::memory_order_acquire);
    out.offset_y = g_st.offset_y.load(std::memory_order_acquire);
    out.offset_z = g_st.offset_z.load(std::memory_order_acquire);
    out.yaw_speed_scale = g_st.yaw_speed.load(std::memory_order_acquire);
    out.pitch_speed_scale = g_st.pitch_speed.load(std::memory_order_acquire);
    out.has_input_damping = g_st.has_input_damping.load(std::memory_order_acquire);
    out.input_damping = g_st.input_damping.load(std::memory_order_relaxed);
    out.has_pivot_smoothing = g_st.has_pivot_smoothing.load(std::memory_order_acquire);
    out.pivot_smoothing = g_st.pivot_smoothing.load(std::memory_order_relaxed);
    out.sway_scale = g_st.sway_scale.load(std::memory_order_acquire);
    out.pitch_zoom = g_st.pitch_zoom.load(std::memory_order_acquire);
    out.camera_shake = g_st.camera_shake.load(std::memory_order_acquire);
    return true;
}

bool set_gamepad_sensitivity_x(float scale, std::string& error) {
    if (!ensure_gamepad_hooks(error)) return false;
    g_st.sens_x.store(scale, std::memory_order_release);
    return true;
}
float get_gamepad_sensitivity_x() noexcept { return g_st.sens_x.load(std::memory_order_acquire); }

bool set_gamepad_sensitivity_y(float scale, std::string& error) {
    if (!ensure_gamepad_hooks(error)) return false;
    g_st.sens_y.store(scale, std::memory_order_release);
    return true;
}
float get_gamepad_sensitivity_y() noexcept { return g_st.sens_y.load(std::memory_order_acquire); }

bool set_gamepad_inner_deadzone(bool active, float dz, std::string& error) {
    if (!ensure_gamepad_hooks(error)) return false;
    const float target = active ? dz : (g_st.orig_deadzone_captured ? g_st.orig_deadzone : 0.15f);
    if (g_st.orig_deadzone_captured && g_st.deadzone_float_addr) {
        (void)seh_write_f32(g_st.deadzone_float_addr, target);
    }
    g_st.inner_deadzone.store(target, std::memory_order_relaxed);
    g_st.has_inner_deadzone.store(active, std::memory_order_release);
    return true;
}
bool get_gamepad_inner_deadzone(float& out_dz) noexcept {
    if (g_st.has_inner_deadzone.load(std::memory_order_acquire)) {
        out_dz = g_st.inner_deadzone.load(std::memory_order_relaxed);
        return true;
    }
    if (g_st.orig_deadzone_captured && g_st.deadzone_float_addr) {
        float live = 0.0f;
        if (seh_read_f32(g_st.deadzone_float_addr, live)) {
            out_dz = live;
            return false;
        }
    }
    out_dz = g_st.inner_deadzone.load(std::memory_order_relaxed);
    return false;
}

bool set_gamepad_outer_deadzone(float dz, std::string& error) {
    if (!ensure_gamepad_hooks(error)) return false;
    g_st.outer_deadzone.store(dz, std::memory_order_release);
    return true;
}
float get_gamepad_outer_deadzone() noexcept { return g_st.outer_deadzone.load(std::memory_order_acquire); }

bool set_gamepad_curve(float curve, std::string& error) {
    if (!ensure_gamepad_hooks(error)) return false;
    g_st.curve.store(curve, std::memory_order_release);
    return true;
}
float get_gamepad_curve() noexcept { return g_st.curve.load(std::memory_order_acquire); }

bool get_gamepad_camera(GamepadCameraSnapshot& out) noexcept {
    out.sensitivity_x = g_st.sens_x.load(std::memory_order_acquire);
    out.sensitivity_y = g_st.sens_y.load(std::memory_order_acquire);
    float dz = 0.15f;
    out.has_inner_deadzone = get_gamepad_inner_deadzone(dz);
    out.inner_deadzone = dz;
    out.outer_deadzone = g_st.outer_deadzone.load(std::memory_order_acquire);
    out.curve = g_st.curve.load(std::memory_order_acquire);
    out.native_deadzone_available = g_st.orig_deadzone_captured && g_st.deadzone_float_addr != 0;
    return true;
}

bool set_distance_hook_scale(float scale, std::string& error) {
    if (std::fabs(scale - 1.0f) > 1e-4f && !ensure_camera_hooks(error)) return false;
    g_st.distance_hook_scale.store(scale, std::memory_order_release);
    return true;
}
bool set_turn_speed_hook_scale(float scale, std::string& error) {
    if (std::fabs(scale - 1.0f) > 1e-4f && !ensure_camera_hooks(error)) return false;
    g_st.turn_hook_scale.store(scale, std::memory_order_release);
    return true;
}
bool set_gamepad_sens_hook_scale(float scale, std::string& error) {
    if (std::fabs(scale - 1.0f) > 1e-4f && !ensure_gamepad_hooks(error)) return false;
    g_st.sens_hook_scale.store(scale, std::memory_order_release);
    return true;
}

#else
void reset() noexcept {}
bool set_distance_scale(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_distance_scale() noexcept { return 1.0f; }
bool set_offset_x(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_offset_x() noexcept { return 0.0f; }
bool set_offset_y(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_offset_y() noexcept { return 0.0f; }
bool set_offset_z(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_offset_z() noexcept { return 0.0f; }
bool set_yaw_speed(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_yaw_speed() noexcept { return 1.0f; }
bool set_pitch_speed(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_pitch_speed() noexcept { return 1.0f; }
bool set_input_damping(bool, float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
bool get_input_damping(float& out_v) noexcept { out_v = 0.0f; return false; }
bool set_pivot_smoothing(bool, float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
bool get_pivot_smoothing(float& out_v) noexcept { out_v = 0.0f; return false; }
bool set_sway_scale(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_sway_scale() noexcept { return 1.0f; }
bool set_pitch_zoom(bool, std::string& err) { err = "CDAL hooks unavailable"; return false; }
bool get_pitch_zoom() noexcept { return true; }
bool set_camera_shake(bool, std::string& err) { err = "CDAL hooks unavailable"; return false; }
bool get_camera_shake() noexcept { return true; }
bool get_camera_rig(CameraRigSnapshot&) noexcept { return false; }
bool set_gamepad_sensitivity_x(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_gamepad_sensitivity_x() noexcept { return 1.0f; }
bool set_gamepad_sensitivity_y(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_gamepad_sensitivity_y() noexcept { return 1.0f; }
bool set_gamepad_inner_deadzone(bool, float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
bool get_gamepad_inner_deadzone(float& out_dz) noexcept { out_dz = 0.15f; return false; }
bool set_gamepad_outer_deadzone(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_gamepad_outer_deadzone() noexcept { return 0.0f; }
bool set_gamepad_curve(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
float get_gamepad_curve() noexcept { return 1.0f; }
bool get_gamepad_camera(GamepadCameraSnapshot&) noexcept { return false; }
bool set_distance_hook_scale(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
bool set_turn_speed_hook_scale(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
bool set_gamepad_sens_hook_scale(float, std::string& err) { err = "CDAL hooks unavailable"; return false; }
#endif
} // namespace bsx::lua::camera_input_runtime
