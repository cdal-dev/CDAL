// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "camera_native.hpp"
#include "camera.hpp"
#include "camera_witness.hpp"
#include "control.hpp"
#include "loader.hpp"

#if defined(_WIN32) && defined(CDAL_HAS_HOOKS)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cdal/cdal.h>
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace bsx {
namespace {

constexpr bool is_canon_ptr(std::uintptr_t p) noexcept {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL;
}

struct PackedTransform {
    float scale[3], rotation[4], position[3];
    std::int16_t cell_x, cell_z;
};
static_assert(sizeof(PackedTransform) == 0x2c);
static_assert(offsetof(PackedTransform, position) == 0x1c);
static_assert(offsetof(PackedTransform, cell_x) == 0x28);

bool compute_world_transform(const unsigned char (&bytes)[0x78], std::size_t relative_offset,
                             double* out, bool& has_yaw, double& yaw_deg,
                             const char*& reason) noexcept {
    has_yaw = false;
    yaw_deg = 0.0;
    if (relative_offset < sizeof(PackedTransform) ||
        relative_offset > 0x78 - sizeof(PackedTransform) ||
        relative_offset % alignof(float) != 0) {
        reason = "invalid relative transform offset";
        return false;
    }
    PackedTransform local{}, relative{};
    std::memcpy(&local, bytes, sizeof local);
    std::memcpy(&relative, bytes + relative_offset, sizeof relative);
    for (float v : local.position)
        if (!std::isfinite(v)) { reason = "non-finite player position"; return false; }
    for (float v : relative.position)
        if (!std::isfinite(v)) { reason = "non-finite relative position"; return false; }
    for (float v : relative.scale)
        if (!std::isfinite(v) || v <= 0.0f) { reason = "invalid relative transform scale"; return false; }
    double norm = 0.0;
    for (float v : relative.rotation) {
        if (!std::isfinite(v)) { reason = "non-finite relative rotation"; return false; }
        norm += static_cast<double>(v) * v;
    }
    if (std::abs(norm - 1.0) > 0.001) { reason = "relative rotation is not normalized"; return false; }
    const double v[3] = {
        (local.position[0] + 1000.0 * local.cell_x) * relative.scale[0],
        static_cast<double>(local.position[1]) * relative.scale[1],
        (local.position[2] + 1000.0 * local.cell_z) * relative.scale[2]};
    const double q[4] = {relative.rotation[0], relative.rotation[1], relative.rotation[2], relative.rotation[3]};
    const double t[3] = {2.0 * (q[1] * v[2] - q[2] * v[1]),
                         2.0 * (q[2] * v[0] - q[0] * v[2]),
                         2.0 * (q[0] * v[1] - q[1] * v[0])};
    out[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1] + relative.position[0] + 1000.0 * relative.cell_x;
    out[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2] + relative.position[1];
    out[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0] + relative.position[2] + 1000.0 * relative.cell_z;
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(out[i])) { reason = "non-finite world position"; return false; }
    for (unsigned axis : {0u, 2u}) {
        const double cell = std::trunc(out[axis] / 1000.0);
        if (cell < INT16_MIN || cell > INT16_MAX) { reason = "world position exceeds sector range"; return false; }
    }
    double norm_loc = 0.0;
    bool loc_ok = true;
    for (float rv : local.rotation) {
        if (!std::isfinite(rv)) { loc_ok = false; break; }
        norm_loc += static_cast<double>(rv) * rv;
    }
    if (loc_ok && std::abs(norm_loc - 1.0) <= 0.001) {
        const double l[4] = {local.rotation[0], local.rotation[1], local.rotation[2], local.rotation[3]};
        double qw = q[3] * l[3] - q[0] * l[0] - q[1] * l[1] - q[2] * l[2];
        double qx = q[3] * l[0] + q[0] * l[3] + (q[1] * l[2] - q[2] * l[1]);
        double qy = q[3] * l[1] + q[1] * l[3] + (q[2] * l[0] - q[0] * l[2]);
        double qz = q[3] * l[2] + q[2] * l[3] + (q[0] * l[1] - q[1] * l[0]);
        const double n = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
        if (std::isfinite(n) && n > 0.5) {
            qx /= n; qy /= n; qz /= n; qw /= n;
            const double rad = std::atan2(2.0 * (qw * qy + qx * qz), 1.0 - 2.0 * (qy * qy + qz * qz));
            if (std::isfinite(rad)) {
                constexpr double rad_to_deg = 57.2957795130823208768;
                yaw_deg = rad * rad_to_deg;
                has_yaw = true;
            }
        }
    }
    return true;
}

using WriteCameraPoseFn = void(__cdecl*)(void*, float*, float*, float*, float*, float*, float*);
using ComposeCameraFn = void(__cdecl*)(void*, void*, void*, void*);
using GetCameraTransformFn = void*(__cdecl*)(void*, void*);
using TpsSlot2Fn = void(__fastcall*)(std::uintptr_t, float);
using RefreshBlockFlagsFn = void(__cdecl*)(void*);

struct NativeCameraState {
    std::atomic<CameraManager*> mgr{nullptr};
    std::atomic<const ControlManager*> control{nullptr};
    std::mutex init_mutex;
    bool observer_attempted = false;
    bool mutators_attempted = false;
    bool input_attempted = false;
    std::atomic<bool> player_offsets_loaded{false};
    std::string observer_error;

    // Resolved game addresses and offsets.
    std::uintptr_t addr_view_renderer = 0;
    std::uintptr_t vt_photo_camera = 0;
    std::uintptr_t addr_world_global = 0;
    std::uintptr_t off_world_actor_mgr = 0;
    std::uintptr_t off_mgr_controlled = 0;
    std::uintptr_t vt_actor_mgr = 0;
    std::uintptr_t vt_client_normal = 0;
    std::uintptr_t vt_client_child = 0;
    std::uintptr_t off_actor_components = 0;
    std::uintptr_t off_comp_tsync = 0;
    std::uintptr_t vt_client_tsync = 0;
    std::uintptr_t off_tsync_owner = 8;
    std::uintptr_t off_tsync_snapshot = 0;
    std::uintptr_t off_tsync_rel_frame = 0;
    std::uintptr_t off_input_block_flags = 0;

    // Process-lifetime hooks (never torn down during DLL detach).
    cdal::hooks::FunctionHook<WriteCameraPoseFn>* write_pose_hook = nullptr;
    cdal::hooks::FunctionHook<ComposeCameraFn>* compose_hook = nullptr;
    cdal::hooks::FunctionHook<GetCameraTransformFn>* get_xform_hook = nullptr;
    cdal::hooks::MidHook* fov_store_hook = nullptr;
    cdal::hooks::MidHook* fov_blend_hook = nullptr;
    cdal::hooks::FunctionHook<TpsSlot2Fn>* tps_slot2_hook = nullptr;
    cdal::hooks::MidHook* input_gate_hook = nullptr;
    cdal::hooks::FunctionHook<RefreshBlockFlagsFn>* input_refresh_hook = nullptr;

    std::atomic<bool> has_pose_hook_flag{false};
    std::atomic<bool> has_compose_hook_flag{false};
    std::atomic<bool> has_fov_hook_flag{false};
    std::atomic<bool> dof_layout_ok{false};
    std::atomic<bool> camera_list_ok{false};

    // Why a part of the camera service is off; empty when it works. Written under init_mutex.
    std::string rotation_error = "not installed yet";
    std::string input_error = "not installed yet";
    std::string dof_error = "not installed yet";
    std::function<void(bsx_log_level, const std::string&)> log;

    std::atomic<std::int64_t> last_freecam_qpc{0};
};

NativeCameraState g_cam;

// ---------------------------------------------------------------------------
// POD noexcept SEH helpers (no C++ destructors inside __try)
// ---------------------------------------------------------------------------

bool seh_copy(void* dst, const void* src, std::size_t bytes) noexcept {
    if (!dst || !src || bytes == 0) return false;
    const auto p = reinterpret_cast<std::uintptr_t>(src);
    if (!is_canon_ptr(p)) return false;
    __try {
        std::memcpy(dst, src, bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_freecam_xform(void* out_xform, float fcx, float fcy, float fcz) noexcept {
    if (!out_xform || !std::isfinite(fcx) || !std::isfinite(fcy) || !std::isfinite(fcz)) return false;
    const std::int32_t sx_i = static_cast<std::int32_t>(std::floor((fcx + 500.0f) / 1000.0f));
    const std::int32_t sz_i = static_cast<std::int32_t>(std::floor((fcz + 500.0f) / 1000.0f));
    const std::int16_t sx = static_cast<std::int16_t>(sx_i);
    const std::int16_t sz = static_cast<std::int16_t>(sz_i);
    const float local[3] = {
        fcx - static_cast<float>(sx) * 1000.0f,
        fcy,
        fcz - static_cast<float>(sz) * 1000.0f
    };
    __try {
        auto* bytes = static_cast<std::uint8_t*>(out_xform);
        std::memcpy(bytes + 0x1C, local, sizeof local);
        std::memcpy(bytes + 0x28, &sx, sizeof sx);
        std::memcpy(bytes + 0x2A, &sz, sizeof sz);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_mat1_full(void* mat_ptr, const float src[16]) noexcept {
    if (!mat_ptr || !src) return false;
    float cur[16]{};
    if (!seh_copy(cur, mat_ptr, sizeof cur)) return false;
    // Defensive check: only write back into mat1 when it holds a standard affine view matrix.
    if (!std::isfinite(cur[15]) || std::fabs(cur[15] - 1.0f) > 0.05f) return false;
    __try {
        std::memcpy(mat_ptr, src, 16 * sizeof(float));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_recompute_mat_translation(void* mat_ptr, float fcx, float fcy, float fcz) noexcept {
    if (!mat_ptr || !std::isfinite(fcx) || !std::isfinite(fcy) || !std::isfinite(fcz)) return false;
    float m[16]{};
    if (!seh_copy(m, mat_ptr, sizeof m)) return false;
    m[12] = -(fcx * m[0] + fcy * m[4] + fcz * m[8]);
    m[13] = -(fcx * m[1] + fcy * m[5] + fcz * m[9]);
    m[14] = -(fcx * m[2] + fcy * m[6] + fcz * m[10]);
    m[15] = 1.0f;
    __try {
        std::memcpy(static_cast<float*>(mat_ptr) + 12, &m[12], 4 * sizeof(float));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seh_compose_camera_apply(void* composed_cam, bool ov_active, bool ov_enabled,
                              float ov_focus, float ov_focal, float ov_aperture, float ov_bokeh,
                              float& out_fov, bool& out_dof_valid, std::uint8_t& out_use_dof,
                              float& out_focus, float& out_focal, float& out_aperture, float& out_bokeh) noexcept {
    out_fov = 0.0f;
    out_dof_valid = false;
    out_use_dof = 0;
    out_focus = 0.0f;
    out_focal = 0.0f;
    out_aperture = 0.0f;
    out_bokeh = 0.0f;
    if (!composed_cam) return;
    __try {
        auto* base = reinterpret_cast<std::uint8_t*>(composed_cam);
        float fov = 0.0f;
        std::memcpy(&fov, base + 0x9C, sizeof fov);
        if (std::isfinite(fov) && fov > 1.0f && fov < 179.0f) {
            out_fov = fov;
        }
        if (!g_cam.dof_layout_ok.load(std::memory_order_acquire)) return;
        if (ov_active) {
            const std::uint8_t flag = ov_enabled ? 1u : 0u;
            std::memcpy(base + 0xA0, &flag, sizeof flag);
            std::memcpy(base + 0xA4, &ov_focus, sizeof ov_focus);
            std::memcpy(base + 0xA8, &ov_focal, sizeof ov_focal);
            std::memcpy(base + 0xAC, &ov_aperture, sizeof ov_aperture);
            std::memcpy(base + 0xB0, &ov_bokeh, sizeof ov_bokeh);
            out_use_dof = flag;
            out_focus = ov_focus;
            out_focal = ov_focal;
            out_aperture = ov_aperture;
            out_bokeh = ov_bokeh;
            out_dof_valid = true;
        } else {
            std::uint8_t flag = 0;
            float focus = 0.0f, focal = 0.0f, aperture = 0.0f, bokeh = 0.0f;
            std::memcpy(&flag, base + 0xA0, sizeof flag);
            std::memcpy(&focus, base + 0xA4, sizeof focus);
            std::memcpy(&focal, base + 0xA8, sizeof focal);
            std::memcpy(&aperture, base + 0xAC, sizeof aperture);
            std::memcpy(&bokeh, base + 0xB0, sizeof bokeh);
            out_use_dof = flag;
            out_focus = std::isfinite(focus) ? focus : 0.0f;
            out_focal = std::isfinite(focal) ? focal : 0.0f;
            out_aperture = std::isfinite(aperture) ? aperture : 0.0f;
            out_bokeh = std::isfinite(bokeh) ? bokeh : 0.0f;
            out_dof_valid = true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_dof_valid = false;
    }
}

bool seh_zero_tps_deltas(std::uintptr_t tps_mode) noexcept {
    if (!is_canon_ptr(tps_mode)) return false;
    __try {
        *reinterpret_cast<float*>(tps_mode + 0x358u) = 0.0f;
        *reinterpret_cast<float*>(tps_mode + 0x35Cu) = 0.0f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_zero_move_vec(std::uintptr_t comp) noexcept {
    if (!is_canon_ptr(comp)) return false;
    __try {
        *reinterpret_cast<std::uint64_t*>(comp + 0x48u) = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_block_flags(std::uintptr_t comp, std::uintptr_t off, std::uint16_t val) noexcept {
    if (!is_canon_ptr(comp)) return false;
    __try {
        *reinterpret_cast<std::uint16_t*>(comp + off) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool resolve_player_input_owner(std::uintptr_t comp) noexcept {
    if (!is_canon_ptr(comp) || !g_cam.addr_world_global) return false;
    std::uintptr_t owner = 0, ws = 0, mgr = 0, ctrl = 0;
    return seh_copy(&owner, reinterpret_cast<const void*>(comp + 8), sizeof owner) && owner &&
           seh_copy(&ws, reinterpret_cast<const void*>(g_cam.addr_world_global), sizeof ws) && ws &&
           seh_copy(&mgr, reinterpret_cast<const void*>(ws + g_cam.off_world_actor_mgr), sizeof mgr) && mgr &&
           seh_copy(&ctrl, reinterpret_cast<const void*>(mgr + g_cam.off_mgr_controlled), sizeof ctrl) &&
           ctrl == owner;
}

struct PlayerWalkSnapshot {
    std::uintptr_t world = 0;
    std::uintptr_t mgr = 0;
    std::uintptr_t actor = 0;
    std::uintptr_t comps = 0;
    std::uintptr_t tsync = 0;
    unsigned char raw[0x78]{};
};

bool seh_walk_controlled_player(PlayerWalkSnapshot& out) noexcept {
    out = {};
    if (!g_cam.addr_world_global || !g_cam.off_comp_tsync || !g_cam.off_tsync_snapshot ||
        !g_cam.off_tsync_rel_frame || g_cam.off_tsync_rel_frame >= 0x78u) {
        return false;
    }
    std::uintptr_t mgr_vt = 0, actor_vt = 0, tsync_vt = 0, owner = 0;
    if (!seh_copy(&out.world, reinterpret_cast<const void*>(g_cam.addr_world_global), sizeof out.world) || !out.world ||
        !seh_copy(&out.mgr, reinterpret_cast<const void*>(out.world + g_cam.off_world_actor_mgr), sizeof out.mgr) || !out.mgr) {
        return false;
    }
    if (g_cam.vt_actor_mgr != 0) {
        if (!seh_copy(&mgr_vt, reinterpret_cast<const void*>(out.mgr), sizeof mgr_vt) || mgr_vt != g_cam.vt_actor_mgr) {
            return false;
        }
    }
    if (!seh_copy(&out.actor, reinterpret_cast<const void*>(out.mgr + g_cam.off_mgr_controlled), sizeof out.actor) || !out.actor ||
        !seh_copy(&actor_vt, reinterpret_cast<const void*>(out.actor), sizeof actor_vt) ||
        (actor_vt != g_cam.vt_client_normal && actor_vt != g_cam.vt_client_child) ||
        !seh_copy(&out.comps, reinterpret_cast<const void*>(out.actor + g_cam.off_actor_components), sizeof out.comps) || !out.comps ||
        !seh_copy(&out.tsync, reinterpret_cast<const void*>(out.comps + g_cam.off_comp_tsync), sizeof out.tsync) || !out.tsync ||
        !seh_copy(&tsync_vt, reinterpret_cast<const void*>(out.tsync), sizeof tsync_vt) ||
        tsync_vt != g_cam.vt_client_tsync ||
        !seh_copy(&owner, reinterpret_cast<const void*>(out.tsync + g_cam.off_tsync_owner), sizeof owner) ||
        owner != out.actor) {
        return false;
    }
    return seh_copy(out.raw, reinterpret_cast<const void*>(out.tsync + g_cam.off_tsync_snapshot), sizeof out.raw);
}

void load_player_offsets_locked() {
    if (g_cam.player_offsets_loaded.load(std::memory_order_acquire)) return;
    auto opt_addr = [](std::uint32_t id, std::uintptr_t& out) {
        if (!out && cdal_build_supports(id, 0)) out = cdal_address(id);
    };
    auto opt_off = [](std::uint32_t id, std::uintptr_t& out) {
        if (!out && cdal_build_supports(id, 0)) {
            std::uint64_t v = 0;
            if (cdal_value(id, &v) == CDAL_OK && v <= 0x10000) out = static_cast<std::uintptr_t>(v);
        }
    };
    opt_addr(cdal::ids::ViewRenderer::sInstance, g_cam.addr_view_renderer);
    opt_addr(cdal::ids::pa::PhotoCamera::vftable, g_cam.vt_photo_camera);
    opt_addr(cdal::ids::WorldSystem::sInstance, g_cam.addr_world_global);
    opt_off(cdal::ids::WorldSystem::ActorManager, g_cam.off_world_actor_mgr);
    opt_off(cdal::ids::ClientActorManager::ControlledActor, g_cam.off_mgr_controlled);
    opt_addr(cdal::ids::pa::ClientActorManager::vftable, g_cam.vt_actor_mgr);
    opt_addr(cdal::ids::pa::ClientNormalInGameActor::vftable, g_cam.vt_client_normal);
    opt_addr(cdal::ids::pa::ClientChildOnlyInGameActor::vftable, g_cam.vt_client_child);
    opt_off(cdal::ids::Actor::Components, g_cam.off_actor_components);
    opt_off(cdal::ids::ActorComponents::TransformSync, g_cam.off_comp_tsync);
    opt_addr(cdal::ids::pa::ClientTransformSyncActorComponent::vftable, g_cam.vt_client_tsync);
    if (cdal_build_supports(cdal::ids::ClientTransformSyncActorComponent::Owner, 0)) {
        std::uint64_t v = 0;
        if (cdal_value(cdal::ids::ClientTransformSyncActorComponent::Owner, &v) == CDAL_OK && v <= 0x1000) {
            g_cam.off_tsync_owner = static_cast<std::uintptr_t>(v);
        }
    }
    opt_off(cdal::ids::CommonTransformSyncActorComponent::TransformSnapshot, g_cam.off_tsync_snapshot);
    opt_off(cdal::ids::TransformSnapshot::RelativeFrame, g_cam.off_tsync_rel_frame);
    g_cam.player_offsets_loaded.store(true, std::memory_order_release);
}

bool read_controlled_player_pose_native(double out_pos[3], bool& out_has_yaw,
                                        double& out_yaw_deg, std::string& err) {
    out_has_yaw = false;
    out_yaw_deg = 0.0;
    if (!cdal_build_matched()) {
        err = "controlled player pose requires an exact checked game build";
        return false;
    }
    if (!g_cam.player_offsets_loaded.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(g_cam.init_mutex);
        load_player_offsets_locked();
    }
    if (!g_cam.addr_world_global || !g_cam.off_comp_tsync || !g_cam.off_tsync_snapshot ||
        !g_cam.off_tsync_rel_frame || (!g_cam.vt_client_normal && !g_cam.vt_client_child) ||
        !g_cam.vt_client_tsync) {
        err = "controlled player transform IDs unavailable on this build";
        return false;
    }
    for (int attempt = 0; attempt < 3; ++attempt) {
        PlayerWalkSnapshot first{}, second{};
        if (!seh_walk_controlled_player(first)) {
            err = "controlled player transform unavailable";
            return false;
        }
        if (!seh_walk_controlled_player(second)) {
            err = "controlled player transform unavailable";
            return false;
        }
        if (first.world == second.world && first.mgr == second.mgr &&
            first.actor == second.actor && first.comps == second.comps &&
            first.tsync == second.tsync &&
            std::memcmp(first.raw, second.raw, sizeof first.raw) == 0) {
            const char* reason = "invalid player transform";
            if (!compute_world_transform(first.raw, static_cast<std::size_t>(g_cam.off_tsync_rel_frame),
                                         out_pos, out_has_yaw, out_yaw_deg, reason)) {
                err = reason ? reason : "invalid player transform";
                return false;
            }
            return true;
        }
    }
    err = "controlled player transform changed while reading";
    return false;
}

bool read_controlled_player_pos_fast(float& px, float& py, float& pz) noexcept {
    px = py = pz = 0.0f;
    PlayerWalkSnapshot snap{};
    if (!seh_walk_controlled_player(snap)) return false;
    double out[3]{};
    bool has_yaw = false;
    double yaw_deg = 0.0;
    const char* reason = nullptr;
    if (!compute_world_transform(snap.raw, static_cast<std::size_t>(g_cam.off_tsync_rel_frame),
                                 out, has_yaw, yaw_deg, reason)) {
        return false;
    }
    px = static_cast<float>(out[0]);
    py = static_cast<float>(out[1]);
    pz = static_cast<float>(out[2]);
    return std::isfinite(px) && std::isfinite(py) && std::isfinite(pz);
}

void step_free_cam_keys_native(const float fwd[3], const float right[3], float speed,
                               float& io_x, float& io_y, float& io_z) noexcept {
    LARGE_INTEGER now_qpc{}, freq{};
    ::QueryPerformanceCounter(&now_qpc);
    ::QueryPerformanceFrequency(&freq);
    const std::int64_t prev = g_cam.last_freecam_qpc.exchange(now_qpc.QuadPart, std::memory_order_acq_rel);
    float dt = 0.016f;
    if (prev > 0 && freq.QuadPart > 0) {
        dt = static_cast<float>(now_qpc.QuadPart - prev) / static_cast<float>(freq.QuadPart);
        if (!std::isfinite(dt) || dt < 0.0005f) dt = 0.0005f;
        if (dt > 0.05f) dt = 0.05f;
    }
    DWORD fg_pid = 0;
    const HWND fg = ::GetForegroundWindow();
    if (fg) ::GetWindowThreadProcessId(fg, &fg_pid);
    CURSORINFO ci{};
    ci.cbSize = sizeof ci;
    const bool cursor_visible = ::GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) != 0;
    if (fg != nullptr && fg_pid == ::GetCurrentProcessId() && !cursor_visible) {
        float mx = 0.0f, my = 0.0f, mz = 0.0f;
        if ((::GetAsyncKeyState(VK_UP) & 0x8000) || (::GetAsyncKeyState('W') & 0x8000)) { mx += fwd[0]; my += fwd[1]; mz += fwd[2]; }
        if ((::GetAsyncKeyState(VK_DOWN) & 0x8000) || (::GetAsyncKeyState('S') & 0x8000)) { mx -= fwd[0]; my -= fwd[1]; mz -= fwd[2]; }
        if ((::GetAsyncKeyState(VK_RIGHT) & 0x8000) || (::GetAsyncKeyState('D') & 0x8000)) { mx += right[0]; my += right[1]; mz += right[2]; }
        if ((::GetAsyncKeyState(VK_LEFT) & 0x8000) || (::GetAsyncKeyState('A') & 0x8000)) { mx -= right[0]; my -= right[1]; mz -= right[2]; }
        if ((::GetAsyncKeyState(VK_PRIOR) & 0x8000) || (::GetAsyncKeyState('E') & 0x8000) || (::GetAsyncKeyState(VK_SPACE) & 0x8000)) { my += 1.0f; }
        if ((::GetAsyncKeyState(VK_NEXT) & 0x8000) || (::GetAsyncKeyState('Q') & 0x8000) || (::GetAsyncKeyState(VK_CONTROL) & 0x8000) || (::GetAsyncKeyState('C') & 0x8000)) {
            my -= 1.0f;
        }
        const float mlen = std::sqrt(mx * mx + my * my + mz * mz);
        if (mlen > 1e-4f && std::isfinite(mlen)) {
            const bool fast = (::GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
            const bool slow = (::GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
            const float mult = fast ? 2.5f : (slow ? 0.35f : 1.0f);
            const float step = (speed * mult * dt) / mlen;
            io_x += mx * step;
            io_y += my * step;
            io_z += mz * step;
        }
    }
}

// ---------------------------------------------------------------------------
// Native CDAL detours
// ---------------------------------------------------------------------------

// The projection matrix of the main view's last compose call, until its pose is written.
thread_local const void* t_main_projection = nullptr;

void __cdecl write_camera_pose_detour(void* vr, float* rot_mat4x4, float* world_pos,
                                      float* origin_pos, float* pos5, float* rel_pos, float* arg7) {
    auto* orig = (g_cam.write_pose_hook && g_cam.write_pose_hook->original())
        ? g_cam.write_pose_hook->original()
        : nullptr;
    if (!orig) return;
    auto* mgr = g_cam.mgr.load(std::memory_order_acquire);
    if (!mgr) {
        orig(vr, rot_mat4x4, world_pos, origin_pos, pos5, rel_pos, arg7);
        return;
    }
    if (g_cam.addr_view_renderer != 0) {
        std::uintptr_t main_vr = 0;
        if (seh_copy(&main_vr, reinterpret_cast<const void*>(g_cam.addr_view_renderer), sizeof main_vr) &&
            main_vr != 0 && reinterpret_cast<std::uintptr_t>(vr) != main_vr) {
            orig(vr, rot_mat4x4, world_pos, origin_pos, pos5, rel_pos, arg7);
            return;
        }
    }
    float mat[16]{};
    float wpos[3]{};
    std::int32_t cell[3]{};
    float clocal[3]{};
    const bool have_mat = rot_mat4x4 != nullptr && seh_copy(mat, rot_mat4x4, sizeof mat);
    const bool have_wpos = world_pos != nullptr && seh_copy(wpos, world_pos, sizeof wpos);
    const bool have_cell = origin_pos != nullptr && seh_copy(cell, origin_pos, sizeof cell);
    const bool have_clocal = pos5 != nullptr && seh_copy(clocal, pos5, sizeof clocal);
    if (!have_mat || !have_wpos ||
        !std::isfinite(wpos[0]) || !std::isfinite(wpos[1]) || !std::isfinite(wpos[2])) {
        orig(vr, rot_mat4x4, world_pos, origin_pos, pos5, rel_pos, arg7);
        return;
    }

    // The game may still adjust the projection between the compose call and this one. Both come from
    // one function of the game, so its matrix is still there.
    if (const void* late = std::exchange(t_main_projection, nullptr)) {
        float proj[16]{};
        if (seh_copy(proj, late, sizeof proj)) mgr->on_main_projection(proj);
    }

    bool update_cell_local = false;
    bool modified_mat = false;
    mgr->on_write_camera_pose(mat, wpos, have_cell, cell, have_clocal, clocal,
                              update_cell_local, modified_mat);

    orig(vr,
         modified_mat ? mat : rot_mat4x4,
         modified_mat ? wpos : world_pos,
         update_cell_local ? reinterpret_cast<float*>(cell) : origin_pos,
         update_cell_local ? clocal : pos5,
         rel_pos, arg7);
}

void __cdecl compose_camera_detour(void* vr, void* mat1, void* mat2, void* composed_cam) {
    bool is_main_vr = true;
    if (g_cam.addr_view_renderer != 0) {
        std::uintptr_t main_vr = 0;
        if (seh_copy(&main_vr, reinterpret_cast<const void*>(g_cam.addr_view_renderer), sizeof main_vr) &&
            main_vr != 0 && reinterpret_cast<std::uintptr_t>(vr) != main_vr) {
            is_main_vr = false;
        }
    }
    auto* mgr = g_cam.mgr.load(std::memory_order_acquire);
    if (mgr) {
        t_main_projection = nullptr;
        mgr->on_compose_camera_pre(is_main_vr, reinterpret_cast<std::uintptr_t>(composed_cam));
        if (is_main_vr) {
            bool photo = false;
            const bool known = g_cam.camera_list_ok.load(std::memory_order_acquire) && g_cam.vt_photo_camera != 0 &&
                               camera_witness::find_camera(
                                   [](std::uintptr_t at, auto& out) {
                                       return seh_copy(&out, reinterpret_cast<const void*>(at), sizeof out);
                                   },
                                   reinterpret_cast<std::uintptr_t>(vr), g_cam.vt_photo_camera, photo);
            mgr->on_main_camera_kind(known, photo);
        }
    }
    if (g_cam.compose_hook && g_cam.compose_hook->original()) {
        g_cam.compose_hook->original()(vr, mat1, mat2, composed_cam);
    }
    if (!mgr) return;

    CameraManager::ComposePostResult post{};
    mgr->on_compose_camera_post_begin(is_main_vr, post);
    if (is_main_vr && mat1 != nullptr) {
        if (post.sync_mat1_full) {
            (void)seh_write_mat1_full(mat1, post.mat1_full);
        } else if (post.sync_mat1_translation) {
            (void)seh_recompute_mat_translation(mat1, post.trans_pos[0], post.trans_pos[1], post.trans_pos[2]);
        }
    }
    if (!composed_cam) return;

    float fov = 0.0f, focus = 0.0f, focal = 0.0f, aperture = 0.0f, bokeh = 0.0f;
    bool dof_valid = false;
    std::uint8_t use_dof = 0;
    seh_compose_camera_apply(composed_cam,
                             post.dof_override_active, post.dof_enabled,
                             post.dof_focus, post.dof_focal, post.dof_aperture, post.dof_bokeh,
                             fov, dof_valid, use_dof, focus, focal, aperture, bokeh);

    if (is_main_vr) {
        float proj[16]{};
        if (mat2 && seh_copy(proj, mat2, sizeof proj)) {
            mgr->on_main_projection(proj);
            t_main_projection = mat2;
        }
    }

    bool has_proj = false;
    float proj_x = 0.0f, proj_y = 0.0f;
    if (mat2) {
        float m0 = 0.0f, m5 = 0.0f;
        if (seh_copy(&m0, static_cast<const std::uint8_t*>(mat2), sizeof m0) &&
            seh_copy(&m5, static_cast<const std::uint8_t*>(mat2) + 0x14, sizeof m5) &&
            std::isfinite(m0) && std::isfinite(m5)) {
            proj_x = std::fabs(m0);
            proj_y = std::fabs(m5);
            has_proj = true;
        }
    }
    mgr->on_compose_camera_post_observe(fov, has_proj, proj_x, proj_y,
                                        dof_valid, use_dof != 0, focus, focal, aperture, bokeh);
}

void* __cdecl get_camera_transform_detour(void* cam, void* out_xform) {
    auto* orig = (g_cam.get_xform_hook && g_cam.get_xform_hook->original())
        ? g_cam.get_xform_hook->original()
        : nullptr;
    void* ret = orig ? orig(cam, out_xform) : out_xform;
    auto* mgr = g_cam.mgr.load(std::memory_order_acquire);
    if (mgr && ret && cam) {
        float cx = 0.0f, cy = 0.0f, cz = 0.0f;
        if (mgr->on_get_camera_transform(reinterpret_cast<std::uintptr_t>(cam), cx, cy, cz)) {
            (void)seh_write_freecam_xform(ret, cx, cy, cz);
        }
    }
    return ret;
}

void __fastcall tps_slot2_detour(std::uintptr_t tps_mode, float dt) {
    auto* mgr = g_cam.mgr.load(std::memory_order_acquire);
    if (mgr && mgr->should_suppress_rotation()) {
        (void)seh_zero_tps_deltas(tps_mode);
    }
    auto* orig = (g_cam.tps_slot2_hook && g_cam.tps_slot2_hook->original())
        ? g_cam.tps_slot2_hook->original()
        : nullptr;
    if (orig) orig(tps_mode, dt);
}

// A camera lease or BSX.Control/1 has taken the player's input.
bool player_input_blocked() noexcept {
    const auto* camera = g_cam.mgr.load(std::memory_order_acquire);
    const auto* control = g_cam.control.load(std::memory_order_acquire);
    return (camera && camera->should_suppress_input()) || (control && control->input_blocked());
}

void __cdecl refresh_block_flags_detour(void* comp) {
    auto* orig = (g_cam.input_refresh_hook && g_cam.input_refresh_hook->original())
        ? g_cam.input_refresh_hook->original()
        : nullptr;
    if (orig) orig(comp);
    if (!comp || !g_cam.off_input_block_flags || !player_input_blocked()) return;
    const auto comp_addr = reinterpret_cast<std::uintptr_t>(comp);
    if (resolve_player_input_owner(comp_addr)) {
        (void)seh_write_block_flags(comp_addr, g_cam.off_input_block_flags, 0x0101u);
    }
}

template <typename HookT, typename Fn>
bool publish_and_install(HookT*& slot, std::uint32_t id, Fn detour,
                         const cdal::hooks::Options& opts, std::string& error) {
    auto* h = new HookT();
    slot = h;
    if (!h->install(id, detour, opts, &error)) {
        slot = nullptr;
        delete h;
        return false;
    }
    return true;
}

// The bytes at an ID's address as the game had them; empty, with the reason, if they can't be used.
std::vector<std::uint8_t> game_code(std::uint32_t id, std::size_t size, std::string& why) {
    const auto addr = cdal_build_supports(id, 0) ? cdal_address(id) : 0;
    if (!addr) {
        why = "no address on this build";
        return {};
    }
    auto code = cdal::hooks::read_original(addr, size, nullptr, &why);
    if (code.size() != size) {
        if (why.empty()) why = "its code can't be read";
        code.clear();
    }
    return code;
}

bool starts_with(std::uint32_t id, std::initializer_list<std::uint8_t> expected, std::string& why) {
    const auto code = game_code(id, expected.size(), why);
    if (code.empty()) return false;
    if (std::equal(expected.begin(), expected.end(), code.begin())) return true;
    why = "the game's code there has another shape on this build";
    return false;
}

template <typename Body>
bool install_mid(cdal::hooks::MidHook*& slot, std::uint32_t id, Body body, std::string& why) {
    auto hook = cdal::hooks::MidHook::create(id, body, {"BSX.Camera", 0}, &why);
    if (!hook) return false;
    slot = new cdal::hooks::MidHook(std::move(hook));
    return true;
}

// Movement stops at the gate branch, actions stop through the block flags: input suppression
// needs both. Returns why it is off, or nothing.
std::string install_input_hooks() {
    std::uint64_t flags = 0;
    if (!cdal_build_supports(cdal::ids::ClientInputActorComponent::BlockFlags, 0) ||
        cdal_value(cdal::ids::ClientInputActorComponent::BlockFlags, &flags) != CDAL_OK || flags > 0x2000)
        return "ClientInputActorComponent::BlockFlags has no value on this build";
    if (!g_cam.addr_world_global || !g_cam.off_world_actor_mgr || !g_cam.off_mgr_controlled)
        return "the controlled character can't be identified on this build";
    std::string why;
    const auto gate = game_code(cdal::ids::ClientInputActorComponent::ControlGateBranch,
                                camera_witness::move_vector_span, why);
    if (gate.empty()) return "ClientInputActorComponent::ControlGateBranch: " + why;
    if (!camera_witness::move_vector(gate)) return "the move vector moved on this build";
    if (!starts_with(cdal::ids::ClientInputActorComponent::RefreshBlockFlags,
                     {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x40}, why))
        return "ClientInputActorComponent::RefreshBlockFlags: " + why;
    g_cam.off_input_block_flags = static_cast<std::uintptr_t>(flags);
    if (!publish_and_install(g_cam.input_refresh_hook, cdal::ids::ClientInputActorComponent::RefreshBlockFlags,
                             &refresh_block_flags_detour, {"BSX.Camera", 0}, why))
        return "ClientInputActorComponent::RefreshBlockFlags: " + (why.empty() ? std::string("hook failed") : why);
    if (!install_mid(g_cam.input_gate_hook, cdal::ids::ClientInputActorComponent::ControlGateBranch,
            [](cdal_context& ctx) {
                if (!player_input_blocked()) return;
                if (resolve_player_input_owner(ctx.rdi)) {
                    (void)seh_zero_move_vec(ctx.rdi);
                    ctx.rflags &= ~std::uint64_t{0x40u};
                }
            }, why))
        return "ClientInputActorComponent::ControlGateBranch: " + (why.empty() ? std::string("hook failed") : why);
    return {};
}

// One line per part that stays off, with the reason and what it means for a plugin.
void log_part(const char* part, const std::string& why, const char* effect) {
    if (why.empty() || !g_cam.log) return;
    try {
        g_cam.log(BSX_LOG_WARN, std::string("BSX.Camera: ") + part + " is off: " + why + "; " + effect);
    } catch (...) {}
}

std::string install_input_hooks_once_locked() {
    if (!g_cam.input_attempted) {
        g_cam.input_attempted = true;
        g_cam.input_error = install_input_hooks();
        log_part("input suppression", g_cam.input_error, "BSX_CAMERA_FLAG_SUPPRESS_INPUT is refused");
    }
    return g_cam.input_error;
}

std::string install_native_hooks(bool full_mutators) {
    std::lock_guard<std::mutex> lock(g_cam.init_mutex);
    if (!cdal_build_matched()) {
        return "BSX.Camera requires an exact checked game build";
    }
    load_player_offsets_locked();

    if (!g_cam.observer_attempted) {
        g_cam.observer_attempted = true;
        std::string why;
        if (starts_with(cdal::ids::ViewRenderer::WriteCameraPose, {0x48, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00}, why)) {
            (void)publish_and_install(g_cam.write_pose_hook, cdal::ids::ViewRenderer::WriteCameraPose,
                                      &write_camera_pose_detour, {"BSX.Camera", 0}, why);
        }
        if (!g_cam.write_pose_hook) {
            g_cam.observer_error = "ViewRenderer::WriteCameraPose: " + (why.empty() ? std::string("hook failed") : why);
            return g_cam.observer_error;
        }
        g_cam.has_pose_hook_flag.store(true, std::memory_order_release);

        why.clear();
        if (starts_with(cdal::ids::ViewRenderer::ComposeCamera, {0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x40, 0x18}, why)) {
            std::string layout;
            const auto compose = game_code(cdal::ids::ViewRenderer::ComposeCamera, camera_witness::compose_span, layout);
            g_cam.camera_list_ok.store(camera_witness::camera_list(compose), std::memory_order_release);
            const bool dof = camera_witness::depth_of_field(compose);
            if (!dof && layout.empty()) layout = "the depth-of-field fields moved on this build";
            g_cam.dof_error = dof ? std::string{} : layout;
            g_cam.dof_layout_ok.store(dof, std::memory_order_release);
            if (publish_and_install(g_cam.compose_hook, cdal::ids::ViewRenderer::ComposeCamera,
                                    &compose_camera_detour, {"BSX.Camera", 0}, why)) {
                g_cam.has_compose_hook_flag.store(true, std::memory_order_release);
                why.clear();
            } else if (why.empty()) why = "hook failed";
        }
        if (!g_cam.compose_hook) g_cam.dof_error = why;
        log_part("ViewRenderer::ComposeCamera", why, "live FOV, projection and depth of field are unavailable");
        if (g_cam.compose_hook) log_part("depth of field", g_cam.dof_error, "it can't be read or overridden");
        g_cam.observer_error.clear();
    } else if (!g_cam.write_pose_hook) {
        return g_cam.observer_error;
    }

    if (!full_mutators || g_cam.mutators_attempted) {
        return {};
    }
    g_cam.mutators_attempted = true;

    // Companion hooks. A plugin can still move the camera without them, so each one that fails is
    // logged, and the call or flag that needs it returns an error.
    std::string why;
    if (starts_with(cdal::ids::ICamera::GetTransform, {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x70}, why)) {
        (void)publish_and_install(g_cam.get_xform_hook, cdal::ids::ICamera::GetTransform,
                                  &get_camera_transform_detour, {"BSX.Camera", 0}, why);
    }
    if (g_cam.get_xform_hook) why.clear();
    log_part("ICamera::GetTransform", why, "game systems that ask for the camera position get the game's own");

    std::string store_why, blend_why;
    if (starts_with(cdal::ids::ViewRenderer::ComposeCamera_FovStore, {0x89, 0x83, 0x9C, 0x00, 0x00, 0x00}, store_why)) {
        (void)install_mid(g_cam.fov_store_hook, cdal::ids::ViewRenderer::ComposeCamera_FovStore,
            [](cdal_context& ctx) {
                auto* mgr = g_cam.mgr.load(std::memory_order_acquire);
                float deg = 0.0f;
                if (!mgr || !mgr->should_override_fov(deg)) return;
                std::uint32_t bits = 0;
                std::memcpy(&bits, &deg, sizeof bits);
                ctx.rax = bits;
            }, store_why);
    }
    if (starts_with(cdal::ids::ViewRenderer::ComposeCamera_FovBlendStore,
                    {0xC5, 0xEA, 0x58, 0xDB, 0xC5, 0xFA, 0x11, 0x9B, 0x9C, 0x00, 0x00, 0x00}, blend_why)) {
        (void)install_mid(g_cam.fov_blend_hook, cdal::ids::ViewRenderer::ComposeCamera_FovBlendStore,
            [](cdal_context& ctx) {
                auto* mgr = g_cam.mgr.load(std::memory_order_acquire);
                float deg = 0.0f;
                if (!mgr || !mgr->should_override_fov(deg)) return;
                ctx.xmm2.f32[0] = deg;
                ctx.xmm3.f32[0] = 0.0f;
            }, blend_why);
    }
    const bool any_fov = g_cam.fov_store_hook || g_cam.fov_blend_hook;
    if (any_fov) g_cam.has_fov_hook_flag.store(true, std::memory_order_release);
    const char* fov_effect = any_fov ? "an FOV override can flicker while cameras blend" : "FOV can't be overridden";
    if (!g_cam.fov_store_hook) log_part("ViewRenderer::ComposeCamera_FovStore", store_why, fov_effect);
    if (!g_cam.fov_blend_hook) log_part("ViewRenderer::ComposeCamera_FovBlendStore", blend_why, fov_effect);

    why.clear();
    const auto slot2 = game_code(cdal::ids::PlayerCameraTPSMode::Slot2, camera_witness::rotation_span, why);
    if (!slot2.empty()) {
        if (!camera_witness::rotation(slot2)) why = "the pending yaw and pitch moved on this build";
        else (void)publish_and_install(g_cam.tps_slot2_hook, cdal::ids::PlayerCameraTPSMode::Slot2,
                                       &tps_slot2_detour, {"BSX.Camera", 500}, why);
    }
    if (g_cam.tps_slot2_hook) why.clear();
    else if (why.empty()) why = "hook failed";
    g_cam.rotation_error = why.empty() ? why : "PlayerCameraTPSMode::Slot2: " + why;
    log_part("rotation suppression", g_cam.rotation_error, "BSX_CAMERA_FLAG_SUPPRESS_ROTATION is refused");

    (void)install_input_hooks_once_locked();
    return {};
}

}  // namespace

std::string install_player_input_hooks() {
    std::lock_guard<std::mutex> lock(g_cam.init_mutex);
    if (!cdal_build_matched()) return "this needs an exact checked game build";
    load_player_offsets_locked();
    return install_input_hooks_once_locked();
}

void attach_native_camera(Loader& loader, bool require_world_ready,
                          std::function<std::string()> build_gate) {
    g_cam.mgr.store(loader.camera(), std::memory_order_release);
    g_cam.control.store(loader.control(), std::memory_order_release);
    CameraBackend backend;
    backend.require_world_ready = require_world_ready;
    backend.build_gate = std::move(build_gate);
    backend.install_hooks = &install_native_hooks;
    backend.has_pose_hook = []() { return g_cam.has_pose_hook_flag.load(std::memory_order_acquire); };
    backend.has_compose_hook = []() { return g_cam.has_compose_hook_flag.load(std::memory_order_acquire); };
    backend.has_fov_hook = []() { return g_cam.has_fov_hook_flag.load(std::memory_order_acquire); };
    backend.rotation_unavailable = []() { std::lock_guard<std::mutex> lock(g_cam.init_mutex); return g_cam.rotation_error; };
    backend.input_unavailable = []() { std::lock_guard<std::mutex> lock(g_cam.init_mutex); return g_cam.input_error; };
    backend.dof_unavailable = []() { std::lock_guard<std::mutex> lock(g_cam.init_mutex); return g_cam.dof_error; };
    {
        std::lock_guard<std::mutex> lock(g_cam.init_mutex);
        g_cam.log = [&loader](bsx_log_level level, const std::string& text) { loader.log(nullptr, level, text); };
    }
    backend.read_player_pose = &read_controlled_player_pose_native;
    backend.read_player_pos_fast = &read_controlled_player_pos_fast;
    backend.step_free_cam_keys = &step_free_cam_keys_native;
    loader.set_camera_backend(std::move(backend));
}

}  // namespace bsx
#else
namespace bsx {
void attach_native_camera(Loader&, bool, std::function<std::string()>) {}
}  // namespace bsx
#endif
