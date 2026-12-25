// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "photo_pose_runtime.hpp"
#include "adapter_decode.hpp"

#include <cdal/cdal.h>
#include <cdal/ids.hpp>
#ifdef CDAL_HAS_HOOKS
#include <cdal/hooks.hpp>
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace bsx::lua::photo_pose_runtime {
#ifdef CDAL_HAS_HOOKS
namespace {

namespace ids = cdal::ids;
namespace core = bsx::lua::photo_pose_core;

constexpr const char* kHookOwner = "BSX.Lua.Photo";
const cdal::hooks::Options kHookOpts{kHookOwner, 0};

class SrwExclusiveGuard {
    SRWLOCK& lock_;
public:
    explicit SrwExclusiveGuard(SRWLOCK& lock) noexcept : lock_(lock) { AcquireSRWLockExclusive(&lock_); }
    ~SrwExclusiveGuard() { ReleaseSRWLockExclusive(&lock_); }
    SrwExclusiveGuard(const SrwExclusiveGuard&) = delete;
    SrwExclusiveGuard& operator=(const SrwExclusiveGuard&) = delete;
};

struct StringStorage {
    void* rec;
};

struct RefHandle {
    void* ptr;
};

using PlayLayerClipFn = int32_t (*)(void* ap, void* req, uint8_t propagate);
using PlayLayerClipQueuedFn = uint8_t (*)(void* ap, void* req, uint8_t arg3);
using StopLayerFn = uint8_t (*)(void* ap, int8_t layer_idx, float fade_out, uint8_t propagate);
using StopLayerAltFn = uint8_t (*)(void* ap, int8_t layer_idx, uint8_t flag);
using UpdateSceneFn = void (*)(void* model, float dt, float unscaled_dt);
using UpdateBonesFn = void (*)(void* model, float dt);
using AnimPlayerUpdateFn = void (*)(void* ap, float dt, uint8_t cull);
using AnimPlayerPreUpdateFn = void (*)(void* ap, float dt, float unscaled_dt);
using PoseModifierUpdateFn = uint8_t (*)(void* mod, float dt, void* stack, void* eval_ctx);
using FrameEventProcessFn = uint32_t* (*)(void* self, uint32_t* out_status, void* ctx, void* arg4, void** actor_wrap);
using LocalToModelFn = void (*)(void* scene, float dt);
using WindFrameUpdateFn = void (*)(void* scene_mgr, float dt, uint8_t flag, void* arg4, void* arg5);
using ClothSplineStateUpdateFn = void (*)(void* cloth_state, float dt);
using PbdUpdateAllFn = void (*)(void* child_model, float dt, float lod_scale, const float* cam_pos, const float* wind_vec3);
using PbdSchedulePassesFn = void (*)(void* scene_pbd, void* proxy, void* cloth_ctrl, void* a4, uint8_t a5);
using PbdWriteSceneObjParamsFn = void (*)(void* scene_pbd, void* child_model, uint8_t a3);
using PbdUpdateFrameParamsFn = void (*)(void* scene_pbd, float game_dt, float unscaled_dt);

using ConstructNormalizedFn = StringStorage* (*)(StringStorage* out, const char* path, uint8_t flags);
using StringReleaseFn = void (*)(StringStorage* s);
using RefReleaseFn = uint32_t (*)(RefHandle* h);
using HashBytes32Fn = uint32_t (*)(const void* bytes, uint64_t len);
using LoadAnimationDataFn = RefHandle* (*)(void* anim_mgr, RefHandle* out, StringStorage* norm_path,
                                         uint8_t sync_flag, uint8_t flag20, uint8_t flag28);
using ReqResetFn = void (*)(void* req);
using EnsureAnimPlayerFn = void (*)(void* model);
using SetLayerWeightFn = void (*)(void* ap, int8_t layer_idx, float weight, uint8_t propagate);
using EmotionLookupFn = const RefHandle* (*)(void* emo_set, uint32_t name_hash);
using SetPendingRotationFn = void (*)(void* movement, const float* quat4, uint8_t priority, uint8_t flag);
using IndexedInternFn = void (*)(uint32_t* out_idx, const char* str, uint32_t r8, uint32_t r9);
using DetachTransitionPropFn = void (*)(void* equip_comp, float blend_sec);
using DetachPrefabFn = void (*)(void* ctrl_e8, void** str_handle_ptr, uint32_t* sock1_ptr, uint32_t* sock2_ptr);
using LayerGetClipNodeFn = void* (*)(void* layer_node);
using ClipNodeSeekFn = void (*)(void* clip_node, float time_sec);
using NodeSeekVirtualFn = void (*)(void* node, float time_sec, uint8_t snap_blend);
using SortedPairLookupFn = int32_t (*)(void* sorted_table, uint32_t hash32);
using AddLightFn = void (*)(void* mgr, const void* entry_b8, const float* ref_pos);

struct ResolvedBonesCache {
    const void* skeleton = nullptr;
    int32_t slot_bone_idx[core::kBoneCount] = {
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1
    };
    int32_t spine1_idx = -1;
    int32_t neck_idx = -1;
    int32_t head_idx = -1;
    uint32_t resolved_count = 0;
};

struct LookAtCalibration {
    core::Vec3 head_local_fwd{0.0f, 0.0f, -1.0f};
    core::Vec3 head_local_up{0.0f, 1.0f, 0.0f};
    core::Vec3 spine1_local_fwd{0.0f, 0.0f, -1.0f};
    core::Vec3 spine1_local_up{0.0f, 1.0f, 0.0f};
    core::Vec3 smoothed_world_dir{0.0f, 0.0f, 0.0f};
    bool has_smoothed_dir = false;
    bool captured_from_mod = false;
};

constexpr size_t kMoveOwner = 0x08;
constexpr size_t kMoveRot = 0x98 + 0x0C;
constexpr size_t kMovePos = 0x98 + 0x1C;
constexpr size_t kAttachLink = 0x1B8;
constexpr size_t kAttachFlag = 0x1C;
constexpr size_t kExtraOn = 0x5A8;
constexpr size_t kPosSlot = 0x5AC;
constexpr size_t kPosPriority = 0x5BC;
constexpr size_t kPosFlagA = 0x5BD;
constexpr size_t kPosFlagB = 0x5BE;
constexpr size_t kRotPriority = 0x5D0;
constexpr size_t kRotSlot = 0x5C0;
constexpr size_t kRotFlag = 0x5D1;
constexpr float kCell = 1000.0f;

struct PhotoRuntime {
    SRWLOCK init_lock = SRWLOCK_INIT;
    std::atomic<bool> shutting_down{false};
    std::atomic<bool> any_feature_armed{false};

    // Init flags and errors (protected by init_lock)
    bool actor_offsets_attempted = false;
    bool actor_offsets_ready = false;
    std::string actor_offsets_err;

    bool anim_guard_attempted = false;
    bool anim_guard_ready = false;
    std::string anim_guard_err;

    bool scene_dt_attempted = false;
    bool scene_dt_ready = false;
    std::string scene_dt_err;

    bool poses_attempted = false;
    bool poses_ready = false;
    std::string poses_err;

    bool expr_attempted = false;
    bool expr_ready = false;
    std::string expr_err;

    bool lookat_attempted = false;
    bool lookat_ready = false;
    std::string lookat_err;

    bool transform_attempted = false;
    bool transform_ready = false;
    std::string transform_err;

    bool idle_props_attempted = false;
    bool idle_props_ready = false;
    std::string idle_props_err;

    bool bones_attempted = false;
    bool bones_ready = false;
    std::string bones_err;

    bool cloth_attempted = false;
    bool cloth_ready = false;
    std::string cloth_err;

    bool world_speed_attempted = false;
    bool world_speed_ready = false;
    std::string world_speed_err;

    bool lights_attempted = false;
    bool lights_ready = false;
    std::string lights_err;

    // Shared actor/camera/world pointers and offsets
    uint8_t** world_instance_ptr = nullptr;
    size_t off_actor_mgr = 0;
    size_t off_ctrl_actor = 0;
    size_t off_components = 0;
    size_t off_char_ctrl = 0;
    size_t off_transform_sync = 0;

    uint8_t** view_renderer_ptr = nullptr;
    size_t off_camera_pos = 0;

    void*** anim_mgr_global = nullptr;
    void* empty_string_sentinel = nullptr;
    void** emotion_empty_handle = nullptr;
    const uint32_t* face_mask_system = nullptr;
    void** indexed_string_table_ptr = nullptr;

    ConstructNormalizedFn fn_construct_normalized = nullptr;
    StringReleaseFn fn_string_release = nullptr;
    RefReleaseFn fn_ref_release = nullptr;
    HashBytes32Fn fn_hash_bytes32 = nullptr;
    LoadAnimationDataFn fn_load_anim_data = nullptr;
    ReqResetFn fn_req_reset = nullptr;
    EnsureAnimPlayerFn fn_ensure_anim_player = nullptr;
    SetLayerWeightFn fn_set_layer_weight = nullptr;
    EmotionLookupFn fn_emotion_lookup = nullptr;
    SetPendingRotationFn fn_set_pending_rotation = nullptr;
    IndexedInternFn fn_indexed_intern = nullptr;
    DetachTransitionPropFn fn_detach_transition_prop = nullptr;
    DetachPrefabFn fn_detach_prefab = nullptr;
    LayerGetClipNodeFn fn_layer_get_clip_node = nullptr;
    ClipNodeSeekFn fn_clip_seek = nullptr;
    SortedPairLookupFn fn_sorted_pair_lookup = nullptr;
    AddLightFn fn_add_light = nullptr;

    // Hooks
    cdal::hooks::FunctionHook<PlayLayerClipFn> hook_play_clip{};
    cdal::hooks::FunctionHook<PlayLayerClipQueuedFn> hook_play_queued{};
    cdal::hooks::FunctionHook<StopLayerFn> hook_stop_layer{};
    cdal::hooks::FunctionHook<StopLayerAltFn> hook_stop_alt{};
    cdal::hooks::FunctionHook<UpdateSceneFn> hook_update_scene{};
    cdal::hooks::FunctionHook<UpdateBonesFn> hook_update_bones{};
    cdal::hooks::FunctionHook<AnimPlayerUpdateFn> hook_ap_update{};
    cdal::hooks::FunctionHook<AnimPlayerPreUpdateFn> hook_ap_pre_update{};
    cdal::hooks::FunctionHook<PoseModifierUpdateFn> hook_lookat_update{};
    cdal::hooks::FunctionHook<PoseModifierUpdateFn> hook_eyeat_update{};
    cdal::hooks::FunctionHook<FrameEventProcessFn> hook_attach_socket{};
    cdal::hooks::FunctionHook<FrameEventProcessFn> hook_attach_prefab{};
    cdal::hooks::FunctionHook<LocalToModelFn> hook_local_to_model{};
    cdal::hooks::FunctionHook<WindFrameUpdateFn> hook_wind_frame{};
    cdal::hooks::FunctionHook<ClothSplineStateUpdateFn> hook_spline_state{};
    cdal::hooks::FunctionHook<PbdUpdateAllFn> hook_pbd_update_all{};
    cdal::hooks::FunctionHook<PbdSchedulePassesFn> hook_pbd_schedule_passes{};
    cdal::hooks::FunctionHook<PbdWriteSceneObjParamsFn> hook_pbd_write_params{};
    cdal::hooks::FunctionHook<PbdUpdateFrameParamsFn> hook_pbd_frame_params{};
    cdal::hooks::MidHook hook_world_speed{};
    cdal::hooks::MidHook hook_light_pack_sync{};
    cdal::hooks::MidHook hook_light_pack_alt{};
    bsx::lua::LightMgrReg light_sync_reg = bsx::lua::LightMgrReg::Unknown;
    bsx::lua::LightMgrReg light_alt_reg = bsx::lua::LightMgrReg::Unknown;

    // Pose & expression runtime state
    std::mutex pose_mutex;
    std::string requested_clip_path;
    std::string pose_pending_path;
    std::string pose_loaded_path;
    std::string last_clip_status = "idle";
    std::string last_clip_error;
    RefHandle pose_pending_handle{nullptr};
    RefHandle pose_active_handle{nullptr};
    RefHandle pose_restore_handle{nullptr};
    bool pose_restore_loop = true;
    float pose_restore_speed = 1.0f;
    RefHandle pose_fallback_idle_handle{nullptr};
    bool pose_fallback_restore_pending = false;
    float pose_fallback_elapsed_sec = 0.0f;
    float pose_pending_elapsed_sec = 0.0f;
    bool pose_requested_active = false;
    bool pose_play_requested = false;
    bool pose_stop_requested = false;
    bool expr_apply_requested = false;
    int32_t requested_expr_idx = 0;
    int32_t applied_expr_idx = 0;
    void* expr_pending_anim_data = nullptr;
    int expr_pending_frames = 0;

    std::atomic<bool> pose_override_active{false};
    std::atomic<bool> expr_override_active{false};
    std::atomic<bool> pose_paused{false};
    std::atomic<int> look_at_mode{0};
    std::atomic<float> look_at_strength{1.0f};
    std::atomic<float> pose_speed{1.0f};
    std::atomic<float> pose_scrub_norm{0.0f};
    std::atomic<bool> pose_scrub_pending{false};
    std::atomic<int> scrub_sample_frames{0};
    std::atomic<float> pose_time_sec{0.0f};
    std::atomic<float> pose_duration_sec{0.0f};
    std::atomic<float> pose_clock_sec{0.0f};
    std::atomic<bool> pose_clock_valid{false};
    std::atomic<int64_t> pose_clock_last_qpc{0};
    std::atomic<bool> pose_apply_pending{false};
    std::atomic<bool> hide_idle_props{core::kDefaultHideIdleProps};
    std::atomic<bool> clear_props_requested{false};
    std::atomic<float> wall_dt{1.0f / 60.0f};
    std::atomic<int64_t> frame_qpc_prev{0};

    // World speed runtime state
    std::atomic<bool> world_speed_override{false};
    std::atomic<float> world_speed{1.0f};
    std::atomic<bool> world_frozen{false};
    std::atomic<bool> world_speed_was_active{false};
    std::atomic<bool (*)(float) noexcept> world_speed_gate{nullptr};
    std::atomic<uint8_t*> last_timer_data{nullptr};
    size_t off_timer_data = 0;
    size_t off_timer_mode = 0;
    size_t off_timer_scale = 0;

    // Wind & cloth runtime state
    std::atomic<bool> cloth_freeze{false};
    std::atomic<bool> cloth_gravity_override{false};
    std::atomic<float> cloth_gravity_scale{1.0f};
    std::atomic<bool> cloth_wind_override{false};
    std::atomic<float> cloth_wind_dir_deg{90.0f};
    std::atomic<float> cloth_wind_speed{8.0f};
    std::atomic<float> cloth_wind_lift{0.0f};
    std::atomic<int> cloth_reset_frames{0};
    std::atomic<bool> cloth_gravity_was_active{false};

    // Cached player pointers
    std::atomic<void*> kliff_actor{nullptr};
    std::atomic<void*> kliff_body_model{nullptr};
    std::atomic<void*> kliff_body_ap{nullptr};
    std::atomic<void*> kliff_cloth_state{nullptr};
    std::atomic<void*> kliff_cloth_ctrl{nullptr};
    std::atomic<void*> kliff_pbd_model{nullptr};
    std::atomic<void*> kliff_pbd_owner{nullptr};

    // Movement transform state (accessed on game thread under pose_mutex)
    float want_deg = 0.0f;
    float base_yaw = 0.0f;
    float want_right = 0.0f;
    float want_fwd = 0.0f;
    uint8_t base_pos[16]{};
    bool dirty_turn = false;
    bool dirty_move = false;
    bool have_base = false;
    uint8_t* base_m = nullptr;

    // Bones & IK
    std::mutex bones_mutex;
    core::BonesState lua_bones{};
    ResolvedBonesCache resolved_bones{};
    PhotoBonesSnapshot bone_world_snap{};
    LookAtCalibration look_calib{};
    std::atomic<bool> gizmo_active{false};
    std::atomic<bool> bones_any_override{false};
    std::atomic<bool> anatomical_limits{true};

    // Studio lights & waist lantern suppression
    std::mutex lights_mutex;
    core::StudioLightState studio_lights[core::kStudioLightCount]{};
    std::atomic<bool> studio_lights_any_enabled{false};
    script_lights::Pool script_lights;             // under lights_mutex; game.photo's resets leave it alone
    std::atomic<bool> script_lights_any{false};
    std::atomic<bool> suppress_lantern_light{false};
    std::mutex waist_mutex;
    core::Vec3 kliff_waist_pos{0.0f, 0.0f, 0.0f};
    std::atomic<bool> kliff_waist_valid{false};
};

PhotoRuntime g_rt;
thread_local bool t_in_own_anim_call = false;

bool supports_all(std::initializer_list<std::uint32_t> id_list, std::string* missing = nullptr) {
    if (!cdal_build_matched()) {
        if (missing) *missing = "CDAL build is not matched";
        return false;
    }
    std::vector<uint32_t> ids_vec;
    ids_vec.reserve(id_list.size());
    for (const auto id : id_list) {
        if (!cdal_build_supports(id, 0)) {
            if (missing) *missing = "CDAL ID " + std::to_string(id) + " is unavailable on this game build";
            return false;
        }
        ids_vec.push_back(id);
    }
    char msg_buf[512]{};
    if (cdal_require(ids_vec.data(), static_cast<uint32_t>(ids_vec.size()), msg_buf, sizeof(msg_buf)) != CDAL_OK) {
        if (missing) {
            if (msg_buf[0] != '\0') {
                *missing = msg_buf;
            } else {
                const char* err = cdal_last_error();
                *missing = (err && err[0] != '\0') ? err : "CDAL requirement lookup failed";
            }
        }
        return false;
    }
    return true;
}

bool cdal_read_offset(std::uint32_t id, size_t& out) noexcept {
    uint64_t v = 0;
    if (cdal_value(id, &v) != CDAL_OK) return false;
    out = static_cast<size_t>(v);
    return true;
}

template <class T>
T cdal_addr_as(std::uint32_t id) noexcept {
    return reinterpret_cast<T>(cdal_address(id));
}

bool supports_only(std::initializer_list<std::uint32_t> id_list) noexcept {
    if (!cdal_build_matched()) return false;
    for (const auto id : id_list) {
        if (!cdal_build_supports(id, 0)) return false;
    }
    return true;
}

bool is_valid_clip_path(std::string_view path) noexcept {
    if (path.empty() || path.size() >= 240) return false;
    if (path.rfind("character/motion/", 0) != 0) return false;
    if (path.size() < 4 || path.compare(path.size() - 4, 4, ".paa") != 0) return false;
    if (path.find("..") != std::string_view::npos) return false;
    if (path.find('\\') != std::string_view::npos) return false;
    for (unsigned char ch : path) {
        if (ch < 0x20 || ch > 0x7E) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// POD noexcept SEH leaf helpers (zero C++ destructors inside __try)
// ---------------------------------------------------------------------------

int64_t query_qpc_freq_hz() noexcept {
    static std::atomic<int64_t> s_freq{0};
    int64_t freq = s_freq.load(std::memory_order_acquire);
    if (freq > 0) return freq;
    LARGE_INTEGER fi{};
    if (::QueryPerformanceFrequency(&fi) && fi.QuadPart > 0) {
        freq = fi.QuadPart;
        s_freq.store(freq, std::memory_order_release);
        return freq;
    }
    return 0;
}

float sample_qpc_delta_sec(std::atomic<int64_t>& last_qpc) noexcept {
    const int64_t freq = query_qpc_freq_hz();
    if (freq <= 0) return 0.0f;
    LARGE_INTEGER now{};
    if (!::QueryPerformanceCounter(&now) || now.QuadPart <= 0) return 0.0f;
    const int64_t prev = last_qpc.exchange(now.QuadPart, std::memory_order_acq_rel);
    if (prev <= 0 || now.QuadPart <= prev) return 0.0f;
    const double dt = static_cast<double>(now.QuadPart - prev) / static_cast<double>(freq);
    return core::clampf(static_cast<float>(dt), 0.0f, 0.05f);
}

uint8_t* get_controlled_actor_seh() noexcept {
    if (!g_rt.world_instance_ptr) return nullptr;
    __try {
        uint8_t* world = *g_rt.world_instance_ptr;
        if (!world) return nullptr;
        uint8_t* mgr = *reinterpret_cast<uint8_t**>(world + g_rt.off_actor_mgr);
        if (!mgr) return nullptr;
        return *reinterpret_cast<uint8_t**>(mgr + g_rt.off_ctrl_actor);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool read_kliff_anim_chain_seh(bool ensure_ap, void** out_ctrl, void** out_body_model, void** out_body_ap) noexcept {
    if (out_ctrl) *out_ctrl = nullptr;
    if (out_body_model) *out_body_model = nullptr;
    if (out_body_ap) *out_body_ap = nullptr;
    uint8_t* actor = get_controlled_actor_seh();
    if (!actor) return false;
    __try {
        uint8_t* blk = *reinterpret_cast<uint8_t**>(actor + g_rt.off_components);
        if (!blk) return false;
        uint8_t* ctrl = *reinterpret_cast<uint8_t**>(blk + g_rt.off_char_ctrl);
        if (!ctrl) return false;
        if (out_ctrl) *out_ctrl = ctrl;

        uint8_t* appearance = *reinterpret_cast<uint8_t**>(ctrl + 0x130);
        if (!appearance) return false;
        uint8_t* v = *reinterpret_cast<uint8_t**>(appearance);
        if (!v) return false;
        uint8_t* aux = *reinterpret_cast<uint8_t**>(v + 8);
        if (!aux) return false;
        uint8_t* weak_slot = *reinterpret_cast<uint8_t**>(aux + 0x50);
        if (!weak_slot) return false;
        uint8_t* ref = *reinterpret_cast<uint8_t**>(weak_slot + 8);
        if (!ref || *(ref + 0x15) != 0) return false;

        uint8_t* body_model = ref - 0x28;
        if (out_body_model) *out_body_model = body_model;

        uint8_t* body_ap = *reinterpret_cast<uint8_t**>(body_model + 0x210);
        if ((!body_ap || *(body_ap + 0x15) == 1) && ensure_ap && g_rt.fn_ensure_anim_player) {
            g_rt.fn_ensure_anim_player(body_model);
            body_ap = *reinterpret_cast<uint8_t**>(body_model + 0x210);
        }
        if (body_ap && *(body_ap + 0x15) != 1 && out_body_ap) {
            *out_body_ap = body_ap;
        }

        g_rt.kliff_actor.store(actor, std::memory_order_relaxed);
        g_rt.kliff_body_model.store(body_model, std::memory_order_relaxed);
        g_rt.kliff_body_ap.store((body_ap && *(body_ap + 0x15) != 1) ? body_ap : nullptr, std::memory_order_relaxed);
        uint8_t* cloth_ctrl = aux ? *reinterpret_cast<uint8_t**>(aux + 0xB8) : *reinterpret_cast<uint8_t**>(v + 0xE0);
        uint8_t* cloth_state = cloth_ctrl ? *reinterpret_cast<uint8_t**>(cloth_ctrl + 0x28) : nullptr;
        g_rt.kliff_cloth_ctrl.store(cloth_ctrl, std::memory_order_relaxed);
        g_rt.kliff_cloth_state.store(cloth_state, std::memory_order_relaxed);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void refresh_kliff_cache_seh() noexcept {
    void* ctrl = nullptr;
    void* model = nullptr;
    void* ap = nullptr;
    if (!read_kliff_anim_chain_seh(false, &ctrl, &model, &ap)) {
        g_rt.kliff_actor.store(nullptr, std::memory_order_relaxed);
        g_rt.kliff_body_model.store(nullptr, std::memory_order_relaxed);
        g_rt.kliff_body_ap.store(nullptr, std::memory_order_relaxed);
        g_rt.kliff_cloth_ctrl.store(nullptr, std::memory_order_relaxed);
        g_rt.kliff_cloth_state.store(nullptr, std::memory_order_relaxed);
    }
}

bool is_kliff_model_seh(void* model) noexcept {
    if (!model) return false;
    if (model == g_rt.kliff_body_model.load(std::memory_order_relaxed)) return true;
    void* actor = g_rt.kliff_actor.load(std::memory_order_relaxed);
    if (!actor) return false;
    __try {
        const auto* m = static_cast<const uint8_t*>(model);
        const auto* h = *reinterpret_cast<const uint8_t* const*>(m + 0xA8);
        if (!h) return false;
        const uint8_t idx = *(h + 0x28);
        if (idx >= 2) return false;
        void* owner = *reinterpret_cast<void* const*>(h + 0x18 + static_cast<size_t>(idx) * 8);
        return owner == actor;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool is_kliff_anim_player_seh(void* ap) noexcept {
    if (!ap) return false;
    void* body_ap = g_rt.kliff_body_ap.load(std::memory_order_relaxed);
    if (!body_ap) return false;
    if (ap == body_ap) return true;
    __try {
        const auto* bap = static_cast<const uint8_t*>(body_ap);
        void* const* children = *reinterpret_cast<void* const* const*>(bap + 0x228);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(bap + 0x230);
        if (!children || count == 0 || count > 64) return false;
        for (uint32_t i = 0; i < count; ++i) {
            if (children[i] == ap) return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool read_camera_world_pos_seh(float out_pos[3]) noexcept {
    if (!g_rt.view_renderer_ptr || g_rt.off_camera_pos == 0) return false;
    __try {
        uint8_t* vr = *g_rt.view_renderer_ptr;
        if (!vr) return false;
        const auto* pos = reinterpret_cast<const float*>(vr + g_rt.off_camera_pos);
        if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) return false;
        out_pos[0] = pos[0];
        out_pos[1] = pos[1];
        out_pos[2] = pos[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

enum class AnimLoadState { Pending, Ready, Failed };

struct AnimStateDiag {
    int8_t idx = -1;
    uint8_t state = 0;
    float duration = -1.0f;
    uint32_t tracks = 0;
    uint32_t payload_bytes = 0;
};

AnimLoadState check_anim_data_state_seh(const void* anim_data, AnimStateDiag* out_diag, bool wait_full_lod) noexcept {
    AnimStateDiag diag{};
    if (!anim_data) {
        if (out_diag) *out_diag = diag;
        return AnimLoadState::Failed;
    }
    __try {
        const auto* p = static_cast<const uint8_t*>(anim_data);
        if (*(p + 0x15) == 1) {
            if (out_diag) *out_diag = diag;
            return AnimLoadState::Failed;
        }
        const int8_t idx = *reinterpret_cast<const int8_t*>(p + 0xCC);
        diag.idx = idx;
        if (idx == 2 || idx < 0 || idx > 1) {
            if (out_diag) *out_diag = diag;
            return AnimLoadState::Pending;
        }
        const uint8_t state = *(p + 0xA8 + idx);
        diag.state = state;
        if (state == 0 || state == 1) {
            if (out_diag) *out_diag = diag;
            return AnimLoadState::Pending;
        }
        if (state != 2) {
            if (out_diag) *out_diag = diag;
            return AnimLoadState::Failed;
        }
        const float duration = *reinterpret_cast<const float*>(p + 0x8C);
        diag.duration = duration;
        const auto* track_set = *reinterpret_cast<const uint8_t* const*>(p + 0x98 + static_cast<size_t>(idx) * 8);
        if (!track_set || *(track_set + 0x15) == 1) {
            if (out_diag) *out_diag = diag;
            return AnimLoadState::Failed;
        }
        const uint32_t track_count = *reinterpret_cast<const uint32_t*>(track_set + 0x20);
        const void* tracks = *reinterpret_cast<const void* const*>(track_set + 0x28);
        const uint32_t payload_bytes = *reinterpret_cast<const uint32_t*>(track_set + 0x30);
        diag.tracks = track_count;
        diag.payload_bytes = payload_bytes;
        if (out_diag) *out_diag = diag;
        if (duration < 0.0f || tracks == nullptr || !core::is_valid_anim_track_payload(track_count, payload_bytes)) {
            return AnimLoadState::Failed;
        }
        if (wait_full_lod && idx == 1) {
            const uint8_t state0 = *(p + 0xA8 + 0);
            if (state0 == 0 || state0 == 1) {
                return AnimLoadState::Pending;
            }
        }
        return AnimLoadState::Ready;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out_diag) *out_diag = diag;
        return AnimLoadState::Failed;
    }
}

void* get_animation_manager_seh() noexcept {
    if (!g_rt.anim_mgr_global) return nullptr;
    __try {
        void** root = *g_rt.anim_mgr_global;
        if (!root) return nullptr;
        auto* sub = reinterpret_cast<uint8_t*>(root[0x18 / 8]);
        if (!sub) return nullptr;
        return *reinterpret_cast<void**>(sub + 0x1018);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void release_handle_seh(RefHandle& h) noexcept {
    if (!h.ptr) return;
    if (!g_rt.fn_ref_release) {
        h.ptr = nullptr;
        return;
    }
    __try {
        g_rt.fn_ref_release(&h);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        h.ptr = nullptr;
    }
}

bool add_ref_anim_data_seh(void* anim_data) noexcept {
    if (!anim_data) return false;
    __try {
        auto* p = static_cast<uint8_t*>(anim_data);
        if (*(p + 0x15) != 0) return false;
        if (*(p + 0x14) != 0) {
            InterlockedIncrement(reinterpret_cast<volatile long*>(p + 0x10));
        } else {
            ++(*reinterpret_cast<int32_t*>(p + 0x10));
        }
        *(p + 0x16) = 1;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void bump_scrub_sample_frames(int min_frames) noexcept {
    if (min_frames <= 0) return;
    int cur = g_rt.scrub_sample_frames.load(std::memory_order_acquire);
    while (cur < min_frames) {
        if (g_rt.scrub_sample_frames.compare_exchange_weak(
                cur, min_frames, std::memory_order_release, std::memory_order_acquire)) {
            break;
        }
    }
}

void init_anim_request_pod(uint8_t req[0xA0], uint8_t layer_idx, void* anim_data, float fade_in, bool loop) noexcept {
    std::memset(req, 0, 0xA0);
    *reinterpret_cast<void**>(req + 0x08) = g_rt.empty_string_sentinel;
    if (g_rt.fn_req_reset) g_rt.fn_req_reset(req);
    req[0x00] = layer_idx;
    *reinterpret_cast<void**>(req + 0x18) = anim_data;
    *reinterpret_cast<float*>(req + 0x28) = 1.0f;
    *reinterpret_cast<float*>(req + 0x2C) = 0.0f;
    req[0x41] = loop ? 1 : 0;
    *reinterpret_cast<float*>(req + 0x58) = fade_in;
    req[0x6E] = 0;
    *reinterpret_cast<float*>(req + 0x74) = fade_in;
}

bool load_anim_data_seh(void* anim_mgr, RefHandle* out, const char* path) noexcept {
    if (!anim_mgr || !out || !path || !g_rt.fn_construct_normalized || !g_rt.fn_load_anim_data || !g_rt.fn_string_release) {
        return false;
    }
    StringStorage norm{g_rt.empty_string_sentinel};
    __try {
        g_rt.fn_construct_normalized(&norm, path, 0);
        g_rt.fn_load_anim_data(anim_mgr, out, &norm, 0, 0, 0);
        g_rt.fn_string_release(&norm);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out->ptr = nullptr;
        return false;
    }
}

void call_stop_layer_seh(void* ap, int8_t layer, float fade_out, uint8_t prop) noexcept {
    if (!ap || !g_rt.hook_stop_layer) return;
    const bool prev = t_in_own_anim_call;
    t_in_own_anim_call = true;
    __try {
        (void)g_rt.hook_stop_layer.original()(ap, layer, fade_out, prop);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    t_in_own_anim_call = prev;
}

int32_t call_play_clip_seh(void* ap, uint8_t req[0xA0], uint8_t prop) noexcept {
    if (!ap || !g_rt.hook_play_clip) return -1;
    int32_t token = -1;
    const bool prev = t_in_own_anim_call;
    t_in_own_anim_call = true;
    __try {
        token = g_rt.hook_play_clip.original()(ap, req, prop);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        token = -1;
    }
    t_in_own_anim_call = prev;
    return token;
}

uint32_t read_face_mask_id_seh() noexcept {
    uint32_t id = 0;
    __try {
        if (g_rt.face_mask_system) id = *g_rt.face_mask_system;
        if (id == 0 && g_rt.fn_indexed_intern) g_rt.fn_indexed_intern(&id, "FaceMask_System", 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        id = 0;
    }
    return id;
}

void* lookup_emotion_clip_seh(void* ctrl, const char* name) noexcept {
    if (!ctrl || !name || !g_rt.fn_hash_bytes32 || !g_rt.fn_emotion_lookup || !g_rt.emotion_empty_handle) {
        return nullptr;
    }
    __try {
        void* set_holder = *reinterpret_cast<void**>(static_cast<uint8_t*>(ctrl) + 0xB8);
        void* emo_set = set_holder ? *reinterpret_cast<void**>(static_cast<uint8_t*>(set_holder) + 0x30) : nullptr;
        if (!emo_set) return nullptr;
        const uint32_t h = g_rt.fn_hash_bytes32(name, static_cast<uint64_t>(std::strlen(name)));
        const RefHandle* found = g_rt.fn_emotion_lookup(emo_set, h);
        if (found && found->ptr && found->ptr != *g_rt.emotion_empty_handle) {
            return found->ptr;
        }
        return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void mark_ap_and_children_dirty_seh(void* body_ap) noexcept {
    if (!body_ap) return;
    __try {
        auto* bap = static_cast<uint8_t*>(body_ap);
        if (*(bap + 0x15) == 1) return;
        *(bap + 0x20) = 1;
        void* const* children = *reinterpret_cast<void* const* const*>(bap + 0x228);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(bap + 0x230);
        if (children && count > 0 && count <= 64) {
            for (uint32_t i = 0; i < count; ++i) {
                auto* ch = static_cast<uint8_t*>(children[i]);
                if (ch && *(ch + 0x15) != 1) *(ch + 0x20) = 1;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool capture_pre_pose_layer1_seh(void* body_ap, RefHandle* out_handle, bool* out_loop, float* out_speed) noexcept {
    if (!body_ap || !out_handle || !g_rt.fn_layer_get_clip_node) return false;
    out_handle->ptr = nullptr;
    if (out_loop) *out_loop = true;
    if (out_speed) *out_speed = 1.0f;

    void* anim_data = nullptr;
    uint8_t b_loop = 1;
    float spd = 1.0f;
    __try {
        const auto* ap_u8 = static_cast<const uint8_t*>(body_ap);
        if (*(ap_u8 + 0x15) == 1) return false;
        const auto* layers = *reinterpret_cast<const uint8_t* const*>(ap_u8 + 0x1C8);
        const uint32_t layer_count = *reinterpret_cast<const uint32_t*>(ap_u8 + 0x1E0);
        if (!layers || layer_count < 2 || layer_count > 32) return false;
        void* layer_node = *reinterpret_cast<void* const*>(layers + 1 * 0x20 + 0x08);
        if (!layer_node) return false;
        auto* clip = static_cast<uint8_t*>(g_rt.fn_layer_get_clip_node(layer_node));
        if (!clip) return false;
        anim_data = *reinterpret_cast<void* const*>(clip + 0x68);
        b_loop = *(clip + 0x91);
        spd = *reinterpret_cast<const float*>(clip + 0x78);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }

    if (!anim_data) return false;
    AnimStateDiag diag{};
    if (check_anim_data_state_seh(anim_data, &diag, false) != AnimLoadState::Ready) return false;
    if (!add_ref_anim_data_seh(anim_data)) return false;

    out_handle->ptr = anim_data;
    if (out_loop) *out_loop = (b_loop != 0);
    if (out_speed) *out_speed = (std::isfinite(spd) && spd >= 0.1f && spd <= 2.0f) ? spd : 1.0f;
    return true;
}

bool play_restore_clip_on_layer1_seh(void* body_ap, void* anim_data, float fade_in, bool loop, float speed) noexcept {
    if (!body_ap || !anim_data || !g_rt.hook_play_clip || !g_rt.fn_req_reset || !g_rt.empty_string_sentinel) {
        return false;
    }
    alignas(16) uint8_t req[0xA0];
    init_anim_request_pod(req, 1, anim_data, fade_in, loop);
    *reinterpret_cast<float*>(req + 0x28) = (std::isfinite(speed) && speed >= 0.1f && speed <= 2.0f) ? speed : 1.0f;
    const int32_t token = call_play_clip_seh(body_ap, req, 1);
    *reinterpret_cast<void**>(req + 0x18) = nullptr;
    if (token >= 0) {
        mark_ap_and_children_dirty_seh(body_ap);
        return true;
    }
    return false;
}

bool has_pending_layer_req_unsafe(const uint8_t* ap_u8, uint32_t layer_idx) noexcept {
    if (!ap_u8 || *(ap_u8 + 0x21) == 0) return false;
    const uint32_t layer_count = *reinterpret_cast<const uint32_t*>(ap_u8 + 0x1E0);
    const auto* reqs = *reinterpret_cast<const uint8_t* const*>(ap_u8 + 0x1D8);
    if (!reqs || layer_count == 0 || layer_count > 32 || layer_idx >= layer_count) return false;
    return *reinterpret_cast<const int8_t*>(reqs + static_cast<std::size_t>(layer_idx) * 0xA0u) >= 0;
}

bool snap_pose_layer_blends_seh(void* ap) noexcept {
    if (!ap) return false;
    __try {
        auto* ap_u8 = static_cast<uint8_t*>(ap);
        if (*(ap_u8 + 0x15) == 1) return false;
        uint8_t* const* layers = *reinterpret_cast<uint8_t* const* const*>(ap_u8 + 0x1C8);
        const uint32_t layer_count = *reinterpret_cast<const uint32_t*>(ap_u8 + 0x1E0);
        if (!layers || layer_count < 2 || layer_count > 32) return false;
        const bool expr_override = g_rt.expr_override_active.load(std::memory_order_relaxed);
        for (uint32_t lyr = 0; lyr < layer_count; ++lyr) {
            if (has_pending_layer_req_unsafe(ap_u8, lyr)) continue;
            uint8_t* blend = *reinterpret_cast<uint8_t* const*>(layers + lyr * 4);
            if (!blend) continue;
            const uint8_t state = *(blend + 0xAD);
            const float weight = *reinterpret_cast<const float*>(blend + 0xBC);
            if (core::is_suppressed_body_layer(static_cast<int>(lyr))) {
                if (state != 1 || weight > 0.0f) {
                    *(blend + 0xAD) = 1;
                    *reinterpret_cast<float*>(blend + 0xB4) = 1.0f;
                    *reinterpret_cast<float*>(blend + 0xBC) = 0.0f;
                }
            } else if (lyr == 1) {
                if (state != 0 || weight < 0.999f) {
                    *(blend + 0xAD) = 0;
                    *reinterpret_cast<float*>(blend + 0xB4) = 1.0f;
                    *reinterpret_cast<float*>(blend + 0xBC) = 1.0f;
                }
            } else if ((lyr == 5 || lyr == 6) && !expr_override && state == 3) {
                *(blend + 0xAD) = 1;
                *reinterpret_cast<float*>(blend + 0xB4) = 1.0f;
                *reinterpret_cast<float*>(blend + 0xBC) = 0.0f;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seek_layer1_on_ap_seh(void* ap, float target) noexcept {
    if (!ap || !g_rt.fn_layer_get_clip_node) return false;
    (void)snap_pose_layer_blends_seh(ap);
    __try {
        auto* ap_u8 = static_cast<uint8_t*>(ap);
        if (*(ap_u8 + 0x15) == 1 || has_pending_layer_req_unsafe(ap_u8, 1)) return false;
        uint8_t* layers = *reinterpret_cast<uint8_t**>(ap_u8 + 0x1C8);
        void* layer_node = layers ? *reinterpret_cast<void**>(layers + 1 * 0x20 + 0x08) : nullptr;
        if (!layer_node) return false;
        auto* clip = static_cast<uint8_t*>(g_rt.fn_layer_get_clip_node(layer_node));
        if (!clip) return false;

        *(clip + 0x119) = 0;
        *(clip + 0x11A) = 0;

        void** ln_vt = *reinterpret_cast<void***>(layer_node);
        if (ln_vt && ln_vt[0x58 / sizeof(void*)]) {
            auto fn_ln_seek = reinterpret_cast<NodeSeekVirtualFn>(ln_vt[0x58 / sizeof(void*)]);
            fn_ln_seek(layer_node, target, 1);
        }

        void** clip_vt = *reinterpret_cast<void***>(clip);
        if (clip_vt && clip_vt[0x58 / sizeof(void*)]) {
            auto fn_clip_seek_vt = reinterpret_cast<NodeSeekVirtualFn>(clip_vt[0x58 / sizeof(void*)]);
            fn_clip_seek_vt(clip, target, 1);
        } else if (g_rt.fn_clip_seek) {
            g_rt.fn_clip_seek(clip, target);
        }

        *(ap_u8 + 0x20) = 1;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seek_kliff_body_and_children_seh(void* body_ap, float target) noexcept {
    if (!body_ap) return;
    (void)seek_layer1_on_ap_seh(body_ap, target);
    __try {
        const auto* bap = static_cast<const uint8_t*>(body_ap);
        void* const* children = *reinterpret_cast<void* const* const*>(bap + 0x228);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(bap + 0x230);
        if (children && count > 0 && count <= 64) {
            for (uint32_t i = 0; i < count; ++i) {
                if (children[i]) (void)seek_layer1_on_ap_seh(children[i], target);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool read_ease_and_clip_time_seh(void* model, void** out_body_ap, float* out_dur, float* out_cur,
                                 bool* out_pending_req) noexcept {
    if (out_pending_req) *out_pending_req = false;
    if (!model || !out_body_ap || !out_dur || !out_cur) return false;
    *out_body_ap = nullptr;
    *out_dur = -1.0f;
    *out_cur = -1.0f;
    __try {
        uint8_t* body_ap = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(model) + 0x210);
        if (!body_ap || *(body_ap + 0x15) == 1) return false;
        if (out_pending_req) *out_pending_req = has_pending_layer_req_unsafe(body_ap, 1);

        *reinterpret_cast<float*>(body_ap + 0x40) = 1.0f;
        *reinterpret_cast<float*>(body_ap + 0x44) = 0.0f;
        *reinterpret_cast<float*>(body_ap + 0x48) = 0.0f;
        *reinterpret_cast<float*>(body_ap + 0x4C) = 0.0f;
        *reinterpret_cast<float*>(body_ap + 0x50) = 0.0f;
        *(body_ap + 0x54) = 0;
        *out_body_ap = body_ap;

        uint8_t* layers = *reinterpret_cast<uint8_t**>(body_ap + 0x1C8);
        void* layer_node = layers ? *reinterpret_cast<void**>(layers + 1 * 0x20 + 0x08) : nullptr;
        if (!layer_node || !g_rt.fn_layer_get_clip_node) return false;
        auto* clip = static_cast<uint8_t*>(g_rt.fn_layer_get_clip_node(layer_node));
        if (!clip) return false;

        float dur = *reinterpret_cast<const float*>(clip + 0xF8);
        if (!(dur > 0.0f) || !std::isfinite(dur)) {
            const float clip_len = *reinterpret_cast<const float*>(clip + 0x80);
            if (clip_len > 0.0f && std::isfinite(clip_len)) dur = clip_len;
        }
        *out_dur = dur;
        *out_cur = *reinterpret_cast<const float*>(clip + 0x108);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void update_kliff_ease_and_scrub_seh(void* model) noexcept {
    void* body_ap = nullptr;
    float dur = -1.0f;
    float cur = -1.0f;
    bool has_pending_req = false;
    const bool read_ok = read_ease_and_clip_time_seh(model, &body_ap, &dur, &cur, &has_pending_req);
    if (has_pending_req) {
        mark_ap_and_children_dirty_seh(body_ap);
        g_rt.pose_apply_pending.store(true, std::memory_order_release);
        g_rt.pose_clock_last_qpc.store(0, std::memory_order_release);
        return;
    }
    if (!read_ok) return;
    g_rt.pose_apply_pending.store(false, std::memory_order_release);

    if (!(dur > 0.0f) || !std::isfinite(dur)) {
        const float cached_dur = g_rt.pose_duration_sec.load(std::memory_order_relaxed);
        if (cached_dur > 0.0f && std::isfinite(cached_dur)) dur = cached_dur;
    }
    if (dur >= 0.0f && std::isfinite(dur)) {
        g_rt.pose_duration_sec.store(dur, std::memory_order_relaxed);
    }

    if (!g_rt.pose_override_active.load(std::memory_order_relaxed) || !body_ap || !(dur > 0.0f)) {
        if (cur >= 0.0f && std::isfinite(cur)) {
            g_rt.pose_time_sec.store(cur, std::memory_order_relaxed);
        }
        return;
    }

    const bool paused = g_rt.pose_paused.load(std::memory_order_relaxed);
    const float spd = g_rt.pose_speed.load(std::memory_order_relaxed);
    const bool eff_paused = core::is_pose_effectively_paused(paused, spd);
    const bool scrub_now = g_rt.pose_scrub_pending.exchange(false, std::memory_order_acq_rel);

    if (scrub_now) {
        const float norm = g_rt.pose_scrub_norm.load(std::memory_order_relaxed);
        const float target = core::clamp_scrub_time(norm, core::scrub_end_limit(dur));
        g_rt.pose_clock_sec.store(target, std::memory_order_release);
        g_rt.pose_clock_valid.store(true, std::memory_order_release);
        (void)sample_qpc_delta_sec(g_rt.pose_clock_last_qpc);
        g_rt.scrub_sample_frames.store(eff_paused ? 2 : 0, std::memory_order_release);
        seek_kliff_body_and_children_seh(body_ap, target);
        g_rt.pose_time_sec.store(target, std::memory_order_relaxed);
    } else {
        const float qpc_dt = sample_qpc_delta_sec(g_rt.pose_clock_last_qpc);
        const float cur_clk = g_rt.pose_clock_valid.load(std::memory_order_acquire)
            ? g_rt.pose_clock_sec.load(std::memory_order_relaxed)
            : ((cur >= 0.0f && std::isfinite(cur)) ? cur : 0.0f);
        const float target = core::advance_pose_clock(cur_clk, dur, qpc_dt, paused, spd);
        g_rt.pose_clock_sec.store(target, std::memory_order_release);
        g_rt.pose_clock_valid.store(true, std::memory_order_release);
        seek_kliff_body_and_children_seh(body_ap, target);
        g_rt.pose_time_sec.store(target, std::memory_order_relaxed);
    }
}

float effective_kliff_pose_dt(float dt, bool is_body_update, bool is_preupdate) noexcept {
    const int scrub_frames = g_rt.scrub_sample_frames.load(std::memory_order_acquire);
    if (scrub_frames > 0 && is_body_update) {
        g_rt.scrub_sample_frames.fetch_sub(1, std::memory_order_acq_rel);
    }
    return core::compute_kliff_anim_dt(
        dt,
        g_rt.wall_dt.load(std::memory_order_relaxed),
        is_preupdate,
        g_rt.pose_override_active.load(std::memory_order_relaxed),
        g_rt.expr_override_active.load(std::memory_order_relaxed),
        g_rt.look_at_mode.load(std::memory_order_relaxed) > 0,
        g_rt.pose_paused.load(std::memory_order_relaxed),
        g_rt.pose_speed.load(std::memory_order_relaxed),
        scrub_frames);
}

bool detach_kliff_transition_prop_seh() noexcept {
    if (!g_rt.fn_detach_transition_prop || g_rt.off_components == 0 || g_rt.off_char_ctrl == 0) return false;
    uint8_t* actor = get_controlled_actor_seh();
    if (!actor) return false;
    __try {
        uint8_t* blk = *reinterpret_cast<uint8_t**>(actor + g_rt.off_components);
        if (!blk) return false;
        uint8_t* ctrl = *reinterpret_cast<uint8_t**>(blk + g_rt.off_char_ctrl);
        void* equip_comp = *reinterpret_cast<void**>(blk + 0x38);
        uint8_t* comp_e8 = ctrl ? *reinterpret_cast<uint8_t**>(ctrl + 0xE8) : nullptr;
        uint8_t* comp_88 = comp_e8 ? *reinterpret_cast<uint8_t**>(comp_e8 + 0x88) : nullptr;
        uint8_t* prop = comp_88 ? *reinterpret_cast<uint8_t**>(comp_88 + 0x220) : nullptr;
        if (!equip_comp || !prop || *(prop + 0x15) == 1) return false;
        if (*reinterpret_cast<const uint32_t*>(prop + 0x2C) == 0) return false;
        g_rt.fn_detach_transition_prop(equip_comp, 0.0f);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int detach_kliff_prefab_props_seh() noexcept {
    if (!g_rt.fn_detach_prefab || g_rt.off_components == 0 || g_rt.off_char_ctrl == 0) return 0;
    uint8_t* actor = get_controlled_actor_seh();
    if (!actor) return 0;
    __try {
        uint8_t* blk = *reinterpret_cast<uint8_t**>(actor + g_rt.off_components);
        if (!blk) return 0;
        uint8_t* ctrl = *reinterpret_cast<uint8_t**>(blk + g_rt.off_char_ctrl);
        uint8_t* ctrl_e8 = ctrl ? *reinterpret_cast<uint8_t**>(ctrl + 0xE8) : nullptr;
        if (!ctrl_e8) return 0;
        const uint32_t init_count = *reinterpret_cast<const uint32_t*>(ctrl_e8 + 0x70);
        if (init_count == 0 || init_count > 64) return 0;

        int idx = static_cast<int>(init_count) - 1;
        int guard = 0;
        int detached = 0;
        while (idx >= 0 && guard < 64) {
            const uint32_t cur_count = *reinterpret_cast<const uint32_t*>(ctrl_e8 + 0x70);
            uint8_t* arr = *reinterpret_cast<uint8_t**>(ctrl_e8 + 0x68);
            if (!arr || cur_count == 0 || cur_count > 64) break;
            if (idx >= static_cast<int>(cur_count)) idx = static_cast<int>(cur_count) - 1;
            uint8_t* entry = arr + static_cast<size_t>(idx) * 0x30;
            void* str_handle = *reinterpret_cast<void**>(entry + 0x18);
            const char* path = str_handle ? *reinterpret_cast<const char* const*>(str_handle) : nullptr;
            if (path && core::is_idle_prop_prefab_path(path)) {
                uint32_t sock1 = *reinterpret_cast<const uint32_t*>(entry + 0x20);
                uint32_t sock2 = *reinterpret_cast<const uint32_t*>(entry + 0x24);
                g_rt.fn_detach_prefab(ctrl_e8, &str_handle, &sock1, &sock2);
                ++detached;
            }
            --idx;
            ++guard;
        }
        return detached;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void clear_kliff_idle_props_seh() noexcept {
    (void)detach_kliff_transition_prop_seh();
    (void)detach_kliff_prefab_props_seh();
}

bool should_block_kliff_idle_prop_seh(void** actor_wrap, void* ctx) noexcept {
    if (!actor_wrap || !ctx) return false;
    void* kliff = g_rt.kliff_actor.load(std::memory_order_relaxed);
    if (!kliff) return false;
    __try {
        if (*actor_wrap != kliff) return false;
        const uint8_t* r13 = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(ctx) + 8);
        if (!r13) return false;
        if (*(r13 + 0x1B) != 0 || *(r13 + 0x1C) != 0) return false;
        return *reinterpret_cast<const uint16_t*>(r13 + 0x14) != 0xFFFFu;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool should_block_kliff_prefab_seh(void** actor_wrap, void* ctx) noexcept {
    if (!actor_wrap || !ctx) return false;
    void* kliff = g_rt.kliff_actor.load(std::memory_order_relaxed);
    if (!kliff) return false;
    __try {
        if (*actor_wrap != kliff) return false;
        const auto* ctx_u8 = static_cast<const uint8_t*>(ctx);
        const uint8_t* rdi = *reinterpret_cast<const uint8_t* const*>(ctx_u8 + 8);
        if (!rdi || *(rdi + 0x17) == 0) return false;
        if (*reinterpret_cast<const uint16_t*>(rdi + 0x14) != 0xFFFFu) return false;
        const uint8_t* str_tbl = *reinterpret_cast<const uint8_t* const*>(ctx_u8 + 0x50);
        if (!str_tbl) return false;
        const uint16_t path_idx = *reinterpret_cast<const uint16_t*>(rdi + 0x0C);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(str_tbl + 0x10);
        if (path_idx >= count) return false;
        const char* base = *reinterpret_cast<const char* const*>(str_tbl);
        const uint32_t* offs = *reinterpret_cast<const uint32_t* const*>(str_tbl + 8);
        if (!base || !offs) return false;
        return core::is_idle_prop_prefab_path(base + offs[path_idx]);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void apply_world_speed_seh(const uint8_t* frame_loop, bool active, float scale) noexcept {
    if (!frame_loop || g_rt.off_timer_data == 0) return;
    __try {
        uint8_t* td = *reinterpret_cast<uint8_t* const*>(frame_loop + g_rt.off_timer_data);
        if (!td) return;
        g_rt.last_timer_data.store(td, std::memory_order_relaxed);
        if (active) {
            *(td + g_rt.off_timer_mode) = 1;
            *reinterpret_cast<float*>(td + g_rt.off_timer_scale) = scale;
            g_rt.world_speed_was_active.store(true, std::memory_order_relaxed);
        } else if (g_rt.world_speed_was_active.exchange(false, std::memory_order_relaxed)) {
            *(td + g_rt.off_timer_mode) = 1;
            *reinterpret_cast<float*>(td + g_rt.off_timer_scale) = 1.0f;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void restore_world_speed_on_reset_seh() noexcept {
    uint8_t* td = g_rt.last_timer_data.exchange(nullptr, std::memory_order_relaxed);
    if (!td || g_rt.off_timer_mode == 0 || g_rt.off_timer_scale == 0) return;
    if (!g_rt.world_speed_was_active.exchange(false, std::memory_order_relaxed)) return;
    __try {
        *(td + g_rt.off_timer_mode) = 1;
        *reinterpret_cast<float*>(td + g_rt.off_timer_scale) = 1.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void apply_wind_frame_vec3_seh(void* wind_frame, const core::Vec3& w) noexcept {
    if (!wind_frame) return;
    __try {
        auto* wf = static_cast<uint8_t*>(wind_frame);
        *reinterpret_cast<float*>(wf + 0x68) = w.x;
        *reinterpret_cast<float*>(wf + 0x6C) = w.y;
        *reinterpret_cast<float*>(wf + 0x70) = w.z;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void apply_cloth_state_overrides_seh(void* cloth_state_ptr, bool post_spline) noexcept {
    if (!cloth_state_ptr) return;
    __try {
        auto* cs = static_cast<uint8_t*>(cloth_state_ptr);
        const bool grav_on = g_rt.cloth_gravity_override.load(std::memory_order_relaxed);
        const float grav_scale = core::clampf(g_rt.cloth_gravity_scale.load(std::memory_order_relaxed), -5.0f, 5.0f);
        if (grav_on) {
            *(cs + 0x204) = 1;
            *reinterpret_cast<float*>(cs + 0x1FC) = grav_scale;
            if (post_spline) *reinterpret_cast<float*>(cs + 0x1F0) = grav_scale;
            g_rt.cloth_gravity_was_active.store(true, std::memory_order_relaxed);
        } else if (g_rt.cloth_gravity_was_active.exchange(false, std::memory_order_relaxed)) {
            *(cs + 0x204) = 0;
            *reinterpret_cast<float*>(cs + 0x1FC) = 0.0f;
        }
        if (g_rt.cloth_reset_frames.load(std::memory_order_relaxed) > 0) {
            *(cs + 0x20C) = 1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void clear_cloth_overrides_on_reset_seh() noexcept {
    void* cs = g_rt.kliff_cloth_state.load(std::memory_order_relaxed);
    if (!cs) {
        g_rt.cloth_gravity_was_active.store(false, std::memory_order_relaxed);
        return;
    }
    __try {
        if (g_rt.cloth_gravity_was_active.exchange(false, std::memory_order_relaxed)) {
            auto* p = static_cast<uint8_t*>(cs);
            *(p + 0x204) = 0;
            *reinterpret_cast<float*>(p + 0x1FC) = 0.0f;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void* read_ptr_seh(const void* base, size_t off) noexcept {
    if (!base) return nullptr;
    __try {
        return *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(base) + off);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* read_child_weak_owner_model_seh(void* child_model) noexcept {
    if (!child_model) return nullptr;
    __try {
        const auto* cm = static_cast<const uint8_t*>(child_model);
        const uint8_t* weak = *reinterpret_cast<const uint8_t* const*>(cm + 0x38);
        if (!weak) return nullptr;
        uint8_t* inner = *reinterpret_cast<uint8_t* const*>(weak + 8);
        return inner ? static_cast<void*>(inner - 0x28) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool is_kliff_child_model_seh(void* ptr) noexcept {
    return is_kliff_model_seh(read_child_weak_owner_model_seh(ptr)) || is_kliff_model_seh(ptr);
}

bool is_kliff_pbd_model_seh(void* ptr) noexcept {
    if (!ptr) return false;
    if (ptr == g_rt.kliff_pbd_model.load(std::memory_order_relaxed)) return true;
    void* weak_owner = read_child_weak_owner_model_seh(ptr);
    void* cached_owner = g_rt.kliff_pbd_owner.load(std::memory_order_relaxed);
    if (weak_owner && cached_owner && weak_owner == cached_owner) return true;
    return is_kliff_model_seh(weak_owner) || is_kliff_model_seh(ptr);
}

uint8_t* get_per_scene_obj_seh(void* owner_model) noexcept {
    if (!owner_model) return nullptr;
    __try {
        const uint8_t* m = static_cast<const uint8_t*>(owner_model);
        const uint8_t* rbx = *reinterpret_cast<const uint8_t* const*>(m + 0x1D8);
        if (!rbx) return nullptr;
        const uint8_t* rax = *reinterpret_cast<const uint8_t* const*>(rbx + 0x40);
        if (!rax) return nullptr;
        const uint8_t* const* ptr = *reinterpret_cast<const uint8_t* const* const*>(rax + 0x48);
        if (!ptr) return nullptr;
        const uint8_t* r = *ptr;
        if (!r) return nullptr;
        const uint8_t* r20 = *reinterpret_cast<const uint8_t* const*>(r + 0x20);
        if (!r20) return nullptr;
        uint8_t* base = *reinterpret_cast<uint8_t* const*>(r20 + 0x30);
        if (!base) return nullptr;
        const uint32_t idx = *reinterpret_cast<const uint32_t*>(r + 0x30);
        return base + static_cast<size_t>(idx) * 0x6C;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool read_u16_seh(const uint8_t* p, size_t off, uint16_t* out) noexcept {
    if (!p || !out) return false;
    __try {
        *out = *reinterpret_cast<const uint16_t*>(p + off);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void write_u16_seh(uint8_t* p, size_t off, uint16_t val) noexcept {
    if (!p) return;
    __try {
        *reinterpret_cast<uint16_t*>(p + off) = val;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

int suppress_kliff_lantern_lights_seh(void* mgr, const float kliff_waist[3], float radius_m) noexcept {
    if (!mgr || !kliff_waist) return 0;
    int suppressed = 0;
    __try {
        auto* m = static_cast<uint8_t*>(mgr);
        struct ArraySpec { size_t list_off; size_t count_off; uint32_t cap; };
        const ArraySpec specs[3] = {{0x28u, 0x30u, 1024u}, {0x38u, 0x40u, 1024u}, {0x58u, 0x60u, 32u}};
        for (int s = 0; s < 3; ++s) {
            uint8_t** arr = *reinterpret_cast<uint8_t***>(m + specs[s].list_off);
            const uint32_t count = *reinterpret_cast<const uint32_t*>(m + specs[s].count_off);
            if (!arr || count == 0 || count > specs[s].cap) continue;
            for (uint32_t i = 0; i < count; ++i) {
                uint8_t* entry = arr[i];
                if (!entry) continue;
                const float* lp = reinterpret_cast<const float*>(entry + 0x30);
                if (core::should_suppress_lantern_light(lp, kliff_waist, radius_m)) {
                    *reinterpret_cast<float*>(entry + 0x4C) = 0.0f;
                    *reinterpret_cast<float*>(entry + 0x3C) = 0.0f;
                    *reinterpret_cast<float*>(entry + 0x40) = 0.0f;
                    *reinterpret_cast<float*>(entry + 0x44) = 0.0f;
                    ++suppressed;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return suppressed;
}

void inject_studio_lights_seh(void* mgr, const core::StudioLightState snap[core::kStudioLightCount]) noexcept {
    if (!mgr || !g_rt.fn_add_light) return;
    __try {
        for (int i = 0; i < core::kStudioLightCount; ++i) {
            if (!snap[i].enabled) continue;
            core::StudioLightEmitter emitters[core::kMaxEmittersPerStudioLight]{};
            const int count = core::expand_studio_light_emitters(snap[i], emitters);
            for (int k = 0; k < count; ++k) {
                alignas(16) uint8_t desc[0x78];
                alignas(16) uint8_t entry[0xB8];
                core::build_studio_light_emitter_structs(emitters[k], desc, entry);
                g_rt.fn_add_light(mgr, entry, emitters[k].pos);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void inject_script_lights_seh(void* mgr, const script_lights::Pool::Shown& shown) noexcept {
    if (!mgr || !g_rt.fn_add_light) return;
    __try {
        for (std::size_t i = 0; i < shown.count; ++i) {
            const auto& l = shown.lights[i];
            core::StudioLightEmitter em{};
            std::memcpy(em.pos, l.pos, sizeof em.pos);
            em.r = l.r;
            em.g = l.g;
            em.b = l.b;
            em.intensity = l.intensity;
            em.range = l.range;
            em.inner_radius = l.softness;
            alignas(16) uint8_t desc[0x78];
            alignas(16) uint8_t entry[0xB8];
            core::build_studio_light_emitter_structs(em, desc, entry);
            g_rt.fn_add_light(mgr, entry, em.pos);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void* model_from_modifier_stack_seh(void* stack) noexcept {
    if (!stack) return nullptr;
    __try {
        const uintptr_t h = *reinterpret_cast<const uintptr_t*>(static_cast<const uint8_t*>(stack) + 0x270);
        const uintptr_t inner = h ? *reinterpret_cast<const uintptr_t*>(h + 8) : 0;
        return inner ? reinterpret_cast<void*>(inner - 0x28) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool read_lookat_mod_basis_seh(void* mod, LookAtCalibration& out) noexcept {
    if (!mod) return false;
    __try {
        const auto* m = static_cast<const uint8_t*>(mod);
        const float* sp_fwd = reinterpret_cast<const float*>(m + 0x60);
        const float* sp_up = reinterpret_cast<const float*>(m + 0x6C);
        const float* hd_fwd = reinterpret_cast<const float*>(m + 0x78);
        const float* hd_up = reinterpret_cast<const float*>(m + 0x84);
        const core::Vec3 hf = {hd_fwd[0], hd_fwd[1], hd_fwd[2]};
        const core::Vec3 hu = {hd_up[0], hd_up[1], hd_up[2]};
        const core::Vec3 sf = {sp_fwd[0], sp_fwd[1], sp_fwd[2]};
        const core::Vec3 su = {sp_up[0], sp_up[1], sp_up[2]};
        if (core::vec3_len(hf) > 0.5f && core::vec3_len(hu) > 0.5f) {
            out.head_local_fwd = core::vec3_normalize(hf, out.head_local_fwd);
            out.head_local_up = core::vec3_normalize(hu, out.head_local_up);
            if (core::vec3_len(sf) > 0.5f) out.spine1_local_fwd = core::vec3_normalize(sf, out.spine1_local_fwd);
            if (core::vec3_len(su) > 0.5f) out.spine1_local_up = core::vec3_normalize(su, out.spine1_local_up);
            out.captured_from_mod = true;
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void suppress_lookat_mod_seh(void* mod) noexcept {
    if (!mod) return;
    __try {
        *(static_cast<uint8_t*>(mod) + 0x30) = 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void inject_lookat_mod_seh(void* mod, const float cam[3]) noexcept {
    if (!mod) return;
    __try {
        auto* m = static_cast<uint8_t*>(mod);
        auto* target = reinterpret_cast<float*>(m + 0xA0);
        target[0] = cam[0];
        target[1] = cam[1];
        target[2] = cam[2];
        *(m + 0x30) = 1;
        *(m + 0xB0) = 0;
        *reinterpret_cast<float*>(m + 0xAC) = 0.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void inject_eyeat_mod_seh(void* mod, const float cam[3]) noexcept {
    if (!mod) return;
    __try {
        auto* m = static_cast<uint8_t*>(mod);
        auto* target = reinterpret_cast<float*>(m + 0x70);
        target[0] = cam[0];
        target[1] = cam[1];
        target[2] = cam[2];
        *(m + 0x88) = 0;
        *reinterpret_cast<float*>(m + 0x84) = 0.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

struct SceneEvalPointers {
    const uint8_t* a8;
    const uint8_t* render_data;
    const uint8_t* skeleton;
    const uint8_t* bone_info;
    const uint16_t* slot_to_bone;
    const uint16_t* bone_to_slot;
    int32_t active_count;
    core::Mat44* local_mats;
    core::Mat44* model_mats;
    core::Mat44 model_to_world;
};

bool read_scene_eval_pointers_seh(void* scene, SceneEvalPointers* out) noexcept {
    if (!scene || !out) return false;
    std::memset(out, 0, sizeof(*out));
    out->model_to_world = core::mat44_identity();
    __try {
        const auto* sc = static_cast<const uint8_t*>(scene);
        const uint8_t* a8 = *reinterpret_cast<const uint8_t* const*>(sc + 0xA8);
        if (!a8) return false;
        const uint8_t buf_idx = *(a8 + 0x28);
        if (buf_idx >= 2) return false;
        const uint8_t* rd = *reinterpret_cast<const uint8_t* const*>(a8 + 0x18 + static_cast<size_t>(buf_idx) * 8);
        if (!rd) return false;
        const uint8_t* skel = *reinterpret_cast<const uint8_t* const*>(rd + 0x68);
        if (!skel) return false;
        const uint8_t* lod_holder = *reinterpret_cast<const uint8_t* const*>(sc + 0x1C8);
        const int8_t lod = lod_holder ? *reinterpret_cast<const int8_t*>(lod_holder + 0x100) : 0;
        if (lod < 0 || lod > 1) return false;

        const int32_t active_count = *reinterpret_cast<const int32_t*>(skel + 0x50 + static_cast<size_t>(lod) * 4);
        const uint8_t* bone_info = *reinterpret_cast<const uint8_t* const*>(skel + 0x58);
        const uint16_t* slot_to_bone = *reinterpret_cast<const uint16_t* const*>(skel + 0x70 + static_cast<size_t>(lod) * 8);
        const uint16_t* bone_to_slot = *reinterpret_cast<const uint16_t* const*>(skel + 0x80 + static_cast<size_t>(lod) * 8);
        if (!bone_to_slot) {
            bone_to_slot = *reinterpret_cast<const uint16_t* const*>(rd + 0x80 + static_cast<size_t>(lod) * 8);
        }
        core::Mat44* const* local_ptr = *reinterpret_cast<core::Mat44* const* const*>(a8 + 0x88);
        core::Mat44* const* model_ptr = *reinterpret_cast<core::Mat44* const* const*>(a8 + 0x90);
        if (active_count <= 0 || active_count > 2048 || !bone_info || !slot_to_bone || !local_ptr) return false;

        out->a8 = a8;
        out->render_data = rd;
        out->skeleton = skel;
        out->bone_info = bone_info;
        out->slot_to_bone = slot_to_bone;
        out->bone_to_slot = bone_to_slot;
        out->active_count = active_count;
        out->local_mats = *local_ptr;
        out->model_mats = model_ptr ? *model_ptr : nullptr;
        if (!out->local_mats) return false;

        const uint8_t* stack = *reinterpret_cast<const uint8_t* const*>(sc + 0x230);
        if (stack) {
            core::Mat44 cand{};
            std::memcpy(&cand, stack + 0x174, sizeof(cand));
            if (std::isfinite(cand.m[3][3]) && std::fabs(cand.m[3][3]) > 0.1f &&
                std::isfinite(cand.m[3][0]) && std::isfinite(cand.m[3][1]) && std::isfinite(cand.m[3][2])) {
                out->model_to_world = cand;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int32_t bone_to_active_slot(const SceneEvalPointers& sep, int32_t bone_idx) noexcept {
    if (bone_idx < 0 || bone_idx >= 4096 || sep.active_count <= 0) return -1;
    if (sep.bone_to_slot) {
        const uint16_t slot = sep.bone_to_slot[bone_idx];
        if (static_cast<int32_t>(slot) < sep.active_count &&
            sep.slot_to_bone[slot] == static_cast<uint16_t>(bone_idx)) {
            return static_cast<int32_t>(slot);
        }
    }
    for (int32_t s = 0; s < sep.active_count; ++s) {
        if (sep.slot_to_bone[s] == static_cast<uint16_t>(bone_idx)) return s;
    }
    return -1;
}

bool compute_bone_model_matrix_seh(const SceneEvalPointers& sep, int32_t bone_idx, core::Mat44* out_model) noexcept {
    if (!out_model || bone_idx < 0) return false;
    *out_model = core::mat44_identity();
    __try {
        int32_t cur = bone_idx;
        for (int step = 0; step < 64 && cur >= 0; ++step) {
            const int32_t sl = bone_to_active_slot(sep, cur);
            if (sl < 0) return false;
            *out_model = core::mat44_mul(*out_model, sep.local_mats[sl]);
            cur = *reinterpret_cast<const int32_t*>(sep.bone_info + static_cast<size_t>(cur) * 0xB0 + 0x84);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool read_bone_world_matrix_seh(const SceneEvalPointers& sep, int32_t bone_idx, core::Mat44* out_world) noexcept {
    if (!out_world || bone_idx < 0) return false;
    core::Mat44 bm{};
    if (!compute_bone_model_matrix_seh(sep, bone_idx, &bm)) return false;
    *out_world = core::mat44_mul(bm, sep.model_to_world);
    return true;
}

void resolve_skeleton_bones_seh(const SceneEvalPointers& sep, ResolvedBonesCache* out) noexcept {
    if (!out) return;
    out->skeleton = sep.skeleton;
    for (int i = 0; i < core::kBoneCount; ++i) out->slot_bone_idx[i] = -1;
    out->spine1_idx = -1;
    out->neck_idx = -1;
    out->head_idx = -1;
    out->resolved_count = 0;

    __try {
        if (g_rt.fn_sorted_pair_lookup && g_rt.fn_hash_bytes32) {
            auto lookup_by_name = [&](const char* name) -> int32_t {
                if (!name || !name[0]) return -1;
                const uint32_t h = g_rt.fn_hash_bytes32(name, static_cast<uint64_t>(std::strlen(name)));
                const int32_t idx = g_rt.fn_sorted_pair_lookup(const_cast<uint8_t*>(sep.skeleton) + 0x20, h);
                return (idx >= 0 && idx < 4096) ? idx : -1;
            };
            out->spine1_idx = lookup_by_name("Bip01 Spine1");
            out->neck_idx = lookup_by_name("Bip01 Neck1");
            if (out->neck_idx < 0) out->neck_idx = lookup_by_name("Bip01 Neck");
            out->head_idx = lookup_by_name("Bip01 Head");
            for (int k = 0; k < core::kBoneCount; ++k) {
                const auto& spec = core::kBoneSlots[k];
                int32_t idx = lookup_by_name(spec.primary_name);
                if (idx < 0 && spec.fallback_name) idx = lookup_by_name(spec.fallback_name);
                out->slot_bone_idx[k] = idx;
            }
        }

        uint32_t cnt = 0;
        for (int i = 0; i < core::kBoneCount; ++i) {
            if (out->slot_bone_idx[i] >= 0) ++cnt;
        }

        if (cnt == 0 && g_rt.indexed_string_table_ptr) {
            const void* tbl = *g_rt.indexed_string_table_ptr;
            const uint8_t* entries = tbl ? *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(tbl) + 0x58) : nullptr;
            if (entries) {
                bool primary_matched[core::kBoneCount]{};
                for (int32_t s = 0; s < sep.active_count; ++s) {
                    const int32_t bone_idx = static_cast<int32_t>(sep.slot_to_bone[s]);
                    if (bone_idx < 0 || bone_idx >= 4096) continue;
                    const uint32_t name_id = *reinterpret_cast<const uint32_t*>(
                        sep.bone_info + static_cast<size_t>(bone_idx) * 0xB0 + 0x80);
                    const char* name = *reinterpret_cast<const char* const*>(entries + static_cast<size_t>(name_id) * 16);
                    if (!name || name[0] == '\0') continue;

                    if (std::strcmp(name, "Bip01 Spine1") == 0) out->spine1_idx = bone_idx;
                    if (std::strcmp(name, "Bip01 Neck1") == 0 || (std::strcmp(name, "Bip01 Neck") == 0 && out->neck_idx < 0)) {
                        out->neck_idx = bone_idx;
                    }
                    if (std::strcmp(name, "Bip01 Head") == 0) out->head_idx = bone_idx;

                    for (int k = 0; k < core::kBoneCount; ++k) {
                        const auto& spec = core::kBoneSlots[k];
                        if (spec.primary_name && std::strcmp(name, spec.primary_name) == 0) {
                            out->slot_bone_idx[k] = bone_idx;
                            primary_matched[k] = true;
                        } else if (!primary_matched[k] && spec.fallback_name && std::strcmp(name, spec.fallback_name) == 0) {
                            out->slot_bone_idx[k] = bone_idx;
                        }
                    }
                }
                for (int i = 0; i < core::kBoneCount; ++i) {
                    if (out->slot_bone_idx[i] >= 0) ++cnt;
                }
            }
        }
        out->resolved_count = cnt;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void apply_procedural_lookat_seh(const SceneEvalPointers& sep, const ResolvedBonesCache& rb,
                                 LookAtCalibration& calib, const core::Vec3& cam_pos,
                                 float strength, float wall_dt) noexcept {
    if (rb.head_idx < 0 || strength <= 0.001f) return;

    core::Mat44 head_model{};
    if (!compute_bone_model_matrix_seh(sep, rb.head_idx, &head_model)) return;
    const core::Mat44 head_world = core::mat44_mul(head_model, sep.model_to_world);
    const core::Vec3 head_pos = {head_world.m[3][0], head_world.m[3][1], head_world.m[3][2]};
    const core::Vec3 to_cam = core::vec3_sub(cam_pos, head_pos);
    if (core::vec3_len(to_cam) < 1e-3f) return;
    const core::Vec3 desired = core::vec3_normalize(to_cam);

    core::Vec3 ref_fwd = core::vec3_normalize(core::mat44_transform_dir(sep.model_to_world, {0.0f, 0.0f, -1.0f}));
    core::Vec3 ref_up = core::vec3_normalize(core::mat44_transform_dir(sep.model_to_world, {0.0f, 1.0f, 0.0f}));
    if (rb.spine1_idx >= 0) {
        core::Mat44 sp_model{};
        if (compute_bone_model_matrix_seh(sep, rb.spine1_idx, &sp_model)) {
            const core::Mat44 sp_world = core::mat44_mul(sp_model, sep.model_to_world);
            ref_fwd = core::vec3_normalize(core::mat44_transform_dir(sp_world, calib.spine1_local_fwd), ref_fwd);
            ref_up = core::vec3_normalize(core::mat44_transform_dir(sp_world, calib.spine1_local_up), ref_up);
        }
    }
    const core::Vec3 ref_right = core::vec3_normalize(core::vec3_cross(ref_up, ref_fwd), {1.0f, 0.0f, 0.0f});
    ref_up = core::vec3_normalize(core::vec3_cross(ref_fwd, ref_right), ref_up);

    const float comp_f = core::vec3_dot(desired, ref_fwd);
    const float comp_r = core::vec3_dot(desired, ref_right);
    const float comp_u = core::vec3_dot(desired, ref_up);

    constexpr float kMaxYawRad = 85.0f * core::kDegToRad;
    constexpr float kMaxPitchRad = 70.0f * core::kDegToRad;
    const float yaw = core::clampf(std::atan2(comp_r, comp_f), -kMaxYawRad, kMaxYawRad);
    const float horiz = std::sqrt(comp_f * comp_f + comp_r * comp_r);
    const float pitch = core::clampf(std::atan2(comp_u, (std::max)(1e-5f, horiz)), -kMaxPitchRad, kMaxPitchRad);

    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    core::Vec3 clamped_dir = core::vec3_add(
        core::vec3_scale(core::vec3_add(core::vec3_scale(ref_fwd, cy), core::vec3_scale(ref_right, sy)), cp),
        core::vec3_scale(ref_up, sp));
    clamped_dir = core::vec3_normalize(clamped_dir, desired);

    if (!calib.has_smoothed_dir) {
        calib.smoothed_world_dir = clamped_dir;
        calib.has_smoothed_dir = true;
    } else {
        const float alpha = 1.0f - std::exp(-12.0f * core::clampf(wall_dt, 0.001f, 0.05f));
        calib.smoothed_world_dir = core::vec3_normalize(
            core::vec3_add(core::vec3_scale(calib.smoothed_world_dir, 1.0f - alpha),
                           core::vec3_scale(clamped_dir, alpha)),
            clamped_dir);
    }
    const core::Vec3 target_dir = calib.smoothed_world_dir;

    const core::Vec3 head_fwd_world = core::vec3_normalize(
        core::mat44_transform_dir(head_world, calib.head_local_fwd), {0.0f, 0.0f, -1.0f});
    const core::Quat q_full = core::quat_from_to(head_fwd_world, target_dir);
    const core::Quat q_blended = core::quat_slerp(core::quat_identity(), q_full, core::clampf(strength, 0.0f, 1.0f));

    __try {
        const int32_t neck_slot = (rb.neck_idx >= 0) ? bone_to_active_slot(sep, rb.neck_idx) : -1;
        if (neck_slot >= 0) {
            core::Mat44 neck_model{};
            if (compute_bone_model_matrix_seh(sep, rb.neck_idx, &neck_model)) {
                const core::Mat44 neck_world = core::mat44_mul(neck_model, sep.model_to_world);
                const core::Quat q_neck = core::quat_slerp(core::quat_identity(), q_blended, 0.35f);
                float r_neck[3][3]{};
                core::quat_to_mat3x3(q_neck, r_neck);
                core::apply_world_delta_to_local(sep.local_mats[neck_slot], neck_world, r_neck);
            }
        }
        const int32_t head_slot = bone_to_active_slot(sep, rb.head_idx);
        if (head_slot >= 0) {
            core::Mat44 head_model2{};
            if (compute_bone_model_matrix_seh(sep, rb.head_idx, &head_model2)) {
                const core::Mat44 head_world2 = core::mat44_mul(head_model2, sep.model_to_world);
                const core::Vec3 head_fwd2 = core::vec3_normalize(
                    core::mat44_transform_dir(head_world2, calib.head_local_fwd), head_fwd_world);
                const core::Quat q_rem = core::quat_from_to(head_fwd2, target_dir);
                const core::Quat q_head = core::quat_slerp(core::quat_identity(), q_rem, core::clampf(strength, 0.0f, 1.0f));
                float r_head[3][3]{};
                core::quat_to_mat3x3(q_head, r_head);
                core::apply_world_delta_to_local(sep.local_mats[head_slot], head_world2, r_head);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void apply_bone_overrides_seh(const SceneEvalPointers& sep, const ResolvedBonesCache& rb,
                              const core::BonesState& bones) noexcept {
    __try {
        for (int i = 0; i < core::kBoneCount; ++i) {
            const int32_t b_idx = rb.slot_bone_idx[i];
            if (b_idx < 0) continue;
            const int32_t sl = bone_to_active_slot(sep, b_idx);
            if (sl < 0) continue;

            float pyr[3] = {bones.pyr_deg[i][0], bones.pyr_deg[i][1], bones.pyr_deg[i][2]};
            if (bones.anatomical_limits) core::clamp_bone_pyr_anatomical(i, pyr);
            if (std::fabs(pyr[0]) > 1e-3f || std::fabs(pyr[1]) > 1e-3f || std::fabs(pyr[2]) > 1e-3f) {
                float rot[3][3]{};
                core::euler_deg_to_mat3x3(pyr[0], pyr[1], pyr[2], rot);
                core::apply_local_prerot_3x3(sep.local_mats[sl], rot);
            }
            if (i == 0 && (std::fabs(bones.root_off[0]) > 1e-4f ||
                           std::fabs(bones.root_off[1]) > 1e-4f ||
                           std::fabs(bones.root_off[2]) > 1e-4f)) {
                sep.local_mats[sl].m[3][0] += bones.root_off[0];
                sep.local_mats[sl].m[3][1] += bones.root_off[1];
                sep.local_mats[sl].m[3][2] += bones.root_off[2];
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void apply_ik_overrides_seh(const SceneEvalPointers& sep, const ResolvedBonesCache& rb,
                            const LookAtCalibration& calib, const core::BonesState& bones) noexcept {
    bool any_ik = false;
    for (int c = 0; c < core::kIkChainCount; ++c) {
        if (bones.ik[c].active) { any_ik = true; break; }
    }
    if (!any_ik) return;

    auto mat_pos = [](const core::Mat44& m) noexcept -> core::Vec3 { return {m.m[3][0], m.m[3][1], m.m[3][2]}; };
    __try {
        core::Vec3 torso_fwd{sep.model_to_world.m[2][0], 0.0f, sep.model_to_world.m[2][2]};
        core::Mat44 sp_w{};
        if (rb.slot_bone_idx[2] >= 0 && read_bone_world_matrix_seh(sep, rb.slot_bone_idx[2], &sp_w)) {
            const core::Vec3 d = core::mat44_transform_dir(sp_w, calib.spine1_local_fwd);
            torso_fwd = {d.x, 0.0f, d.z};
        }
        torso_fwd = core::vec3_normalize(torso_fwd, {0.0f, 0.0f, 1.0f});

        core::Vec3 l_side = core::vec3_normalize(core::vec3_cross({0.0f, 1.0f, 0.0f}, torso_fwd), {1.0f, 0.0f, 0.0f});
        core::Mat44 l_sh{}, r_sh{};
        if (rb.slot_bone_idx[6] >= 0 && rb.slot_bone_idx[10] >= 0 &&
            read_bone_world_matrix_seh(sep, rb.slot_bone_idx[6], &l_sh) &&
            read_bone_world_matrix_seh(sep, rb.slot_bone_idx[10], &r_sh)) {
            const core::Vec3 diff = core::vec3_sub(mat_pos(l_sh), mat_pos(r_sh));
            if (core::vec3_len(diff) > 0.05f) l_side = core::vec3_normalize(diff, l_side);
        }

        struct LimbSpec { int root_slot; int mid_slot; int end_slot; bool is_arm; bool is_left; };
        const LimbSpec limbs[4] = {
            {6, 7, 8, true, true},
            {10, 11, 12, true, false},
            {13, 14, 15, false, true},
            {16, 17, 18, false, false}
        };

        for (int c = 0; c < 4; ++c) {
            if (!bones.ik[c].active) continue;
            const auto& sp = limbs[c];
            const int32_t b_root = rb.slot_bone_idx[sp.root_slot];
            const int32_t b_mid = rb.slot_bone_idx[sp.mid_slot];
            const int32_t b_end = rb.slot_bone_idx[sp.end_slot];
            if (b_root < 0 || b_mid < 0 || b_end < 0) continue;

            const int32_t root_sl = bone_to_active_slot(sep, b_root);
            const int32_t mid_sl = bone_to_active_slot(sep, b_mid);
            if (root_sl < 0 || mid_sl < 0) continue;

            core::Mat44 root_w{}, mid_w{}, end_w{};
            if (!read_bone_world_matrix_seh(sep, b_root, &root_w) ||
                !read_bone_world_matrix_seh(sep, b_mid, &mid_w) ||
                !read_bone_world_matrix_seh(sep, b_end, &end_w)) {
                continue;
            }
            const core::Vec3 p_root = mat_pos(root_w);
            const core::Vec3 p_mid = mat_pos(mid_w);
            const core::Vec3 p_end = mat_pos(end_w);

            const core::Vec3 side_dir = sp.is_left ? l_side : core::vec3_scale(l_side, -1.0f);
            const core::Vec3 bias = sp.is_arm
                ? core::vec3_add(core::vec3_scale(torso_fwd, -0.35f), core::vec3_scale(side_dir, 0.25f))
                : core::vec3_add(core::vec3_scale(torso_fwd, 0.45f), core::vec3_scale(side_dir, 0.15f));

            const core::Vec3 chord_dir = core::vec3_normalize(core::vec3_sub(p_end, p_root), torso_fwd);
            const core::Vec3 bend = core::vec3_sub(p_mid, p_root);
            const core::Vec3 bend_perp = core::vec3_sub(bend, core::vec3_scale(chord_dir, core::vec3_dot(bend, chord_dir)));
            core::Vec3 pole_hint = bias;
            if (core::vec3_len(bend_perp) > 0.02f) {
                pole_hint = core::vec3_add(core::vec3_normalize(bend_perp, bias), bias);
            }
            pole_hint = core::vec3_normalize(pole_hint, bias);

            core::Vec3 p_mid_des{}, p_end_clamped{};
            if (!core::solve_two_bone_ik_world(
                    p_root, p_mid, p_end, bones.ik[c].world_pos, pole_hint,
                    bones.anatomical_limits, &p_mid_des, &p_end_clamped)) {
                continue;
            }

            const core::Quat q1 = core::quat_from_to(
                core::vec3_normalize(core::vec3_sub(p_mid, p_root), {0.0f, -1.0f, 0.0f}),
                core::vec3_normalize(core::vec3_sub(p_mid_des, p_root), {0.0f, -1.0f, 0.0f}));
            float r1[3][3]{};
            core::quat_to_mat3x3(q1, r1);
            core::apply_world_delta_to_local(sep.local_mats[root_sl], root_w, r1);

            core::Mat44 mid_w2{}, end_w2{};
            if (!read_bone_world_matrix_seh(sep, b_mid, &mid_w2) ||
                !read_bone_world_matrix_seh(sep, b_end, &end_w2)) {
                continue;
            }
            const core::Vec3 p_mid2 = mat_pos(mid_w2);
            const core::Vec3 p_end2 = mat_pos(end_w2);
            const core::Quat q2 = core::quat_from_to(
                core::vec3_normalize(core::vec3_sub(p_end2, p_mid2), {0.0f, -1.0f, 0.0f}),
                core::vec3_normalize(core::vec3_sub(p_end_clamped, p_mid2), {0.0f, -1.0f, 0.0f}));
            float r2[3][3]{};
            core::quat_to_mat3x3(q2, r2);
            core::apply_world_delta_to_local(sep.local_mats[mid_sl], mid_w2, r2);
        }

        if (bones.ik[4].active && rb.slot_bone_idx[3] >= 0 && rb.slot_bone_idx[4] >= 0) {
            const int32_t neck_sl = bone_to_active_slot(sep, rb.slot_bone_idx[3]);
            const int32_t head_sl = bone_to_active_slot(sep, rb.slot_bone_idx[4]);
            core::Mat44 neck_w{}, head_w{};
            if (neck_sl >= 0 && head_sl >= 0 &&
                read_bone_world_matrix_seh(sep, rb.slot_bone_idx[3], &neck_w) &&
                read_bone_world_matrix_seh(sep, rb.slot_bone_idx[4], &head_w)) {
                const core::Vec3 head_pos = mat_pos(head_w);
                const core::Vec3 head_fwd = core::vec3_normalize(
                    core::mat44_transform_dir(head_w, calib.head_local_fwd), torso_fwd);
                core::Vec3 want_fwd = core::vec3_normalize(core::vec3_sub(bones.ik[4].world_pos, head_pos), head_fwd);

                if (bones.anatomical_limits) {
                    core::Vec3 ref_fwd = torso_fwd;
                    core::Mat44 sp_w2{};
                    if (rb.slot_bone_idx[2] >= 0 && read_bone_world_matrix_seh(sep, rb.slot_bone_idx[2], &sp_w2)) {
                        ref_fwd = core::vec3_normalize(
                            core::mat44_transform_dir(sp_w2, calib.spine1_local_fwd), torso_fwd);
                    }
                    const float dot = core::clampf(core::vec3_dot(ref_fwd, want_fwd), -1.0f, 1.0f);
                    const float ang = std::acos(dot);
                    constexpr float kMaxHeadTurnRad = 75.0f * core::kDegToRad;
                    if (ang > kMaxHeadTurnRad && ang > 1e-4f) {
                        const core::Quat q_max = core::quat_slerp(
                            core::quat_identity(), core::quat_from_to(ref_fwd, want_fwd), kMaxHeadTurnRad / ang);
                        float rm[3][3]{};
                        core::quat_to_mat3x3(q_max, rm);
                        want_fwd = core::vec3_normalize({
                            ref_fwd.x * rm[0][0] + ref_fwd.y * rm[1][0] + ref_fwd.z * rm[2][0],
                            ref_fwd.x * rm[0][1] + ref_fwd.y * rm[1][1] + ref_fwd.z * rm[2][1],
                            ref_fwd.x * rm[0][2] + ref_fwd.y * rm[1][2] + ref_fwd.z * rm[2][2]
                        }, want_fwd);
                    }
                }

                const core::Quat q_total = core::quat_from_to(head_fwd, want_fwd);
                const core::Quat q_neck = core::quat_slerp(core::quat_identity(), q_total, 0.35f);
                float r_neck[3][3]{};
                core::quat_to_mat3x3(q_neck, r_neck);
                core::apply_world_delta_to_local(sep.local_mats[neck_sl], neck_w, r_neck);

                core::Mat44 head_w2{};
                if (read_bone_world_matrix_seh(sep, rb.slot_bone_idx[4], &head_w2)) {
                    const core::Vec3 head_fwd2 = core::vec3_normalize(
                        core::mat44_transform_dir(head_w2, calib.head_local_fwd), head_fwd);
                    const core::Quat q_head = core::quat_from_to(head_fwd2, want_fwd);
                    float r_head[3][3]{};
                    core::quat_to_mat3x3(q_head, r_head);
                    core::apply_world_delta_to_local(sep.local_mats[head_sl], head_w2, r_head);
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool capture_bone_world_post_seh(void* scene, const ResolvedBonesCache& rb,
                                 int selected_slot, PhotoBonesSnapshot* out) noexcept {
    SceneEvalPointers sep{};
    if (!read_scene_eval_pointers_seh(scene, &sep) || !sep.model_mats) return false;
    std::memset(out, 0, sizeof(*out));
    out->resolved_count = rb.resolved_count;
    out->selected_slot = core::clampi(selected_slot, 0, core::kBoneCount - 1);
    out->sel_x = {1.0f, 0.0f, 0.0f};
    out->sel_y = {0.0f, 1.0f, 0.0f};
    out->sel_z = {0.0f, 0.0f, 1.0f};
    __try {
        for (int i = 0; i < core::kBoneCount; ++i) {
            const int32_t b_idx = rb.slot_bone_idx[i];
            const int32_t sl = (b_idx >= 0) ? bone_to_active_slot(sep, b_idx) : -1;
            if (sl < 0) continue;
            const core::Mat44 mw = core::mat44_mul(sep.model_mats[sl], sep.model_to_world);
            out->positions[i] = {mw.m[3][0], mw.m[3][1], mw.m[3][2]};
            if (i == out->selected_slot) {
                out->sel_x = core::vec3_normalize({mw.m[0][0], mw.m[0][1], mw.m[0][2]}, out->sel_x);
                out->sel_y = core::vec3_normalize({mw.m[1][0], mw.m[1][1], mw.m[1][2]}, out->sel_y);
                out->sel_z = core::vec3_normalize({mw.m[2][0], mw.m[2][1], mw.m[2][2]}, out->sel_z);
            }
        }
        out->valid = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out->valid = false;
        return false;
    }
}

uint8_t* player_movement_seh() noexcept {
    uint8_t* actor = get_controlled_actor_seh();
    if (!actor || g_rt.off_components == 0 || g_rt.off_transform_sync == 0) return nullptr;
    __try {
        uint8_t* blk = *reinterpret_cast<uint8_t**>(actor + g_rt.off_components);
        if (!blk) return nullptr;
        uint8_t* m = *reinterpret_cast<uint8_t**>(blk + g_rt.off_transform_sync);
        if (!m) return nullptr;
        return (*reinterpret_cast<uint8_t**>(m + kMoveOwner) == actor) ? m : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool ensure_move_base_seh(uint8_t* m) noexcept {
    if (!m) return false;
    __try {
        if (g_rt.have_base) {
            return m == g_rt.base_m;
        }
        if (m[kRotPriority] != 16 || m[kPosPriority] != 15) return false;
        const auto* q = reinterpret_cast<const float*>(m + kMoveRot);
        const float n = q[1] * q[1] + q[3] * q[3];
        if (!(std::fabs(q[0]) < 1e-3f && std::fabs(q[2]) < 1e-3f && std::fabs(n - 1.0f) < 1e-2f)) return false;
        const auto* p = reinterpret_cast<const float*>(m + kMovePos);
        if (!(std::fabs(p[0]) <= kCell && std::fabs(p[2]) <= kCell && std::fabs(p[1]) < 1e5f)) return false;
        g_rt.base_yaw = 2.0f * std::atan2(q[1], q[3]);
        std::memcpy(g_rt.base_pos, p, 16);
        g_rt.base_m = m;
        g_rt.have_base = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool flush_turn_seh() noexcept {
    if (!g_rt.dirty_turn) return true;
    uint8_t* m = player_movement_seh();
    if (!m) {
        g_rt.dirty_turn = false;
        return false;
    }
    __try {
        if (g_rt.have_base && m[kRotPriority] != 16) return false;
        if (!ensure_move_base_seh(m)) {
            g_rt.dirty_turn = false;
            return false;
        }
        const float half = (g_rt.base_yaw + g_rt.want_deg * core::kDegToRad) * 0.5f;
        const float q[4] = {0.0f, std::sin(half), 0.0f, std::cos(half)};
        if (g_rt.fn_set_pending_rotation) {
            g_rt.fn_set_pending_rotation(m, q, 5, 0);
        } else {
            auto* slot = reinterpret_cast<float*>(m + kRotSlot);
            slot[0] = q[0]; slot[1] = q[1]; slot[2] = q[2]; slot[3] = q[3];
            m[kRotFlag] = 0;
            m[kRotPriority] = 5;
        }
        g_rt.dirty_turn = false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_rt.dirty_turn = false;
        return false;
    }
}

bool flush_move_seh() noexcept {
    if (!g_rt.dirty_move) return true;
    uint8_t* m = player_movement_seh();
    if (!m) {
        g_rt.dirty_move = false;
        return false;
    }
    __try {
        if (g_rt.have_base && m[kPosPriority] != 15) return false;
        if (!ensure_move_base_seh(m)) {
            g_rt.dirty_move = false;
            return false;
        }
        if (m[kExtraOn] != 0) {
            g_rt.dirty_move = false;
            return false;
        }
        uint8_t* owner = *reinterpret_cast<uint8_t**>(m + kMoveOwner);
        uint8_t* blk = owner ? *reinterpret_cast<uint8_t**>(owner + g_rt.off_components) : nullptr;
        uint8_t* link = blk ? *reinterpret_cast<uint8_t**>(blk + kAttachLink) : nullptr;
        if (!link || *reinterpret_cast<uint32_t*>(link + kAttachFlag) != 0) {
            g_rt.dirty_move = false;
            return false;
        }
        float b[3];
        std::memcpy(b, g_rt.base_pos, 12);
        const float s = std::sin(g_rt.base_yaw);
        const float c = std::cos(g_rt.base_yaw);
        const float nx = b[0] + g_rt.want_right * c + g_rt.want_fwd * s;
        const float nz = b[2] - g_rt.want_right * s + g_rt.want_fwd * c;
        if (std::fabs(nx) > kCell - 1.0f || std::fabs(nz) > kCell - 1.0f ||
            (nx < 0.0f) != (b[0] < 0.0f) || (nz < 0.0f) != (b[2] < 0.0f)) {
            g_rt.dirty_move = false;
            return false;
        }
        uint8_t slot[16];
        std::memcpy(slot, g_rt.base_pos, 16);
        std::memcpy(slot, &nx, 4);
        std::memcpy(slot + 8, &nz, 4);
        std::memcpy(m + kPosSlot, slot, 16);
        m[kPosFlagA] = 0;
        m[kPosFlagB] = 0;
        m[kPosPriority] = 4;
        g_rt.dirty_move = false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_rt.dirty_move = false;
        return false;
    }
}

void write_waist_pos_from_actor_seh() noexcept {
    uint8_t* m = player_movement_seh();
    if (!m) return;
    __try {
        const auto* p = reinterpret_cast<const float*>(m + kMovePos);
        if (std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2])) {
            g_rt.kliff_waist_pos = {p[0], p[1] + 1.0f, p[2]};
            g_rt.kliff_waist_valid.store(true, std::memory_order_release);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// ---------------------------------------------------------------------------
// Detours and MidHooks
// ---------------------------------------------------------------------------

int32_t detour_play_clip(void* ap, void* req, uint8_t propagate) {
    if (!t_in_own_anim_call && req && is_kliff_anim_player_seh(ap)) {
        const uint8_t layer = *reinterpret_cast<const uint8_t*>(req);
        if (core::should_block_game_anim_layer(
                static_cast<int>(layer),
                g_rt.pose_override_active.load(std::memory_order_relaxed),
                g_rt.expr_override_active.load(std::memory_order_relaxed))) {
            return -1;
        }
    }
    return g_rt.hook_play_clip.original()(ap, req, propagate);
}

uint8_t detour_play_queued(void* ap, void* req, uint8_t arg3) {
    if (!t_in_own_anim_call && req && is_kliff_anim_player_seh(ap)) {
        const uint8_t layer = *reinterpret_cast<const uint8_t*>(req);
        if (core::should_block_game_anim_layer(
                static_cast<int>(layer),
                g_rt.pose_override_active.load(std::memory_order_relaxed),
                g_rt.expr_override_active.load(std::memory_order_relaxed))) {
            return 0;
        }
    }
    return g_rt.hook_play_queued.original()(ap, req, arg3);
}

uint8_t detour_stop_layer(void* ap, int8_t layer_idx, float fade_out, uint8_t propagate) {
    if (!t_in_own_anim_call && is_kliff_anim_player_seh(ap)) {
        if (core::should_block_game_anim_layer(
                static_cast<int>(layer_idx),
                g_rt.pose_override_active.load(std::memory_order_relaxed),
                g_rt.expr_override_active.load(std::memory_order_relaxed))) {
            return 0;
        }
    }
    return g_rt.hook_stop_layer.original()(ap, layer_idx, fade_out, propagate);
}

uint8_t detour_stop_alt(void* ap, int8_t layer_idx, uint8_t skip_stop) {
    if (!t_in_own_anim_call && skip_stop == 0 && is_kliff_anim_player_seh(ap)) {
        if (core::should_block_game_anim_layer(
                static_cast<int>(layer_idx),
                g_rt.pose_override_active.load(std::memory_order_relaxed),
                g_rt.expr_override_active.load(std::memory_order_relaxed))) {
            return 0;
        }
    }
    return g_rt.hook_stop_alt.original()(ap, layer_idx, skip_stop);
}

void detour_ap_update(void* ap, float dt, uint8_t cull) {
    const bool is_body = (ap != nullptr && ap == g_rt.kliff_body_ap.load(std::memory_order_relaxed));
    const bool is_kliff = is_body || is_kliff_anim_player_seh(ap);
    const float use_dt = is_kliff ? effective_kliff_pose_dt(dt, is_body, false) : dt;
    if (is_kliff &&
        g_rt.pose_override_active.load(std::memory_order_relaxed) &&
        g_rt.pose_clock_valid.load(std::memory_order_acquire) &&
        !g_rt.pose_apply_pending.load(std::memory_order_acquire)) {
        (void)seek_layer1_on_ap_seh(ap, g_rt.pose_clock_sec.load(std::memory_order_relaxed));
    }
    g_rt.hook_ap_update.original()(ap, use_dt, cull);
}

void detour_ap_pre_update(void* ap, float dt, float unscaled_dt) {
    const bool is_body = (ap != nullptr && ap == g_rt.kliff_body_ap.load(std::memory_order_relaxed));
    const bool is_kliff = is_body || is_kliff_anim_player_seh(ap);
    if (!is_kliff) {
        g_rt.hook_ap_pre_update.original()(ap, dt, unscaled_dt);
        return;
    }
    const float use_dt = effective_kliff_pose_dt(dt, false, true);
    g_rt.hook_ap_pre_update.original()(ap, use_dt, use_dt);
}

void detour_update_scene(void* model, float dt, float unscaled_dt) {
    if (!is_kliff_model_seh(model)) {
        g_rt.hook_update_scene.original()(model, dt, unscaled_dt);
        return;
    }
    const bool any_override =
        g_rt.pose_override_active.load(std::memory_order_relaxed) ||
        g_rt.expr_override_active.load(std::memory_order_relaxed) ||
        g_rt.look_at_mode.load(std::memory_order_relaxed) > 0 ||
        g_rt.bones_any_override.load(std::memory_order_relaxed) ||
        g_rt.gizmo_active.load(std::memory_order_relaxed);
    void* body_model = g_rt.kliff_body_model.load(std::memory_order_relaxed);
    if (any_override && body_model != nullptr && model == body_model) {
        update_kliff_ease_and_scrub_seh(model);
    }
    float use_dt = dt;
    if (g_rt.cloth_freeze.load(std::memory_order_relaxed)) {
        use_dt = (g_rt.scrub_sample_frames.load(std::memory_order_acquire) > 0) ? 1e-5f : 0.0f;
    } else if (use_dt <= 0.0f &&
               (g_rt.cloth_wind_override.load(std::memory_order_relaxed) ||
                g_rt.cloth_gravity_override.load(std::memory_order_relaxed) ||
                any_override)) {
        use_dt = g_rt.wall_dt.load(std::memory_order_relaxed);
    } else if (use_dt <= 0.0f && g_rt.scrub_sample_frames.load(std::memory_order_acquire) > 0) {
        use_dt = 1e-5f;
    }
    const float use_unscaled = g_rt.cloth_freeze.load(std::memory_order_relaxed) ? use_dt : unscaled_dt;
    g_rt.hook_update_scene.original()(model, use_dt, use_unscaled);
}

void detour_update_bones(void* model, float dt) {
    if (!is_kliff_model_seh(model)) {
        g_rt.hook_update_bones.original()(model, dt);
        return;
    }
    float use_dt = dt;
    if (g_rt.scrub_sample_frames.load(std::memory_order_acquire) > 0) {
        use_dt = 1e-5f;
    } else if (use_dt <= 0.0f &&
               (g_rt.pose_override_active.load(std::memory_order_relaxed) ||
                g_rt.expr_override_active.load(std::memory_order_relaxed) ||
                g_rt.look_at_mode.load(std::memory_order_relaxed) > 0 ||
                g_rt.bones_any_override.load(std::memory_order_relaxed) ||
                g_rt.gizmo_active.load(std::memory_order_relaxed))) {
        use_dt = g_rt.wall_dt.load(std::memory_order_relaxed);
    }
    g_rt.hook_update_bones.original()(model, use_dt);
}

uint32_t* detour_attach_socket(void* self, uint32_t* out_status, void* ctx, void* arg4, void** actor_wrap) {
    if (g_rt.hide_idle_props.load(std::memory_order_relaxed) &&
        should_block_kliff_idle_prop_seh(actor_wrap, ctx)) {
        if (out_status) *out_status = 0;
        return out_status;
    }
    return g_rt.hook_attach_socket.original()(self, out_status, ctx, arg4, actor_wrap);
}

uint32_t* detour_attach_prefab(void* self, uint32_t* out_status, void* ctx, void* arg4, void** actor_wrap) {
    if (g_rt.hide_idle_props.load(std::memory_order_relaxed) &&
        should_block_kliff_prefab_seh(actor_wrap, ctx)) {
        if (out_status) *out_status = 0;
        return out_status;
    }
    return g_rt.hook_attach_prefab.original()(self, out_status, ctx, arg4, actor_wrap);
}

uint8_t detour_lookat_update(void* mod, float dt, void* stack, void* eval_ctx) {
    void* model = model_from_modifier_stack_seh(stack);
    if (mod && is_kliff_model_seh(model)) {
        LookAtCalibration tmp{};
        if (read_lookat_mod_basis_seh(mod, tmp)) {
            std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
            g_rt.look_calib.head_local_fwd = tmp.head_local_fwd;
            g_rt.look_calib.head_local_up = tmp.head_local_up;
            g_rt.look_calib.spine1_local_fwd = tmp.spine1_local_fwd;
            g_rt.look_calib.spine1_local_up = tmp.spine1_local_up;
            g_rt.look_calib.captured_from_mod = true;
        }
        const int mode = g_rt.look_at_mode.load(std::memory_order_relaxed);
        bool procedural_ready = false;
        if (g_rt.bones_ready) {
            std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
            procedural_ready = (g_rt.resolved_bones.head_idx >= 0);
        }
        if ((mode == 2 || mode == 3) && procedural_ready) {
            suppress_lookat_mod_seh(mod);
        } else if (mode == 2 || mode == 3) {
            float cam[3]{};
            if (read_camera_world_pos_seh(cam)) inject_lookat_mod_seh(mod, cam);
            if (dt <= 0.0f) dt = g_rt.wall_dt.load(std::memory_order_relaxed);
        }
    }
    return g_rt.hook_lookat_update.original()(mod, dt, stack, eval_ctx);
}

uint8_t detour_eyeat_update(void* mod, float dt, void* stack, void* eval_ctx) {
    void* model = model_from_modifier_stack_seh(stack);
    if (mod && is_kliff_model_seh(model)) {
        const int mode = g_rt.look_at_mode.load(std::memory_order_relaxed);
        if (mode == 1 || mode == 3) {
            float cam[3]{};
            if (read_camera_world_pos_seh(cam)) inject_eyeat_mod_seh(mod, cam);
            if (dt <= 0.0f) dt = g_rt.wall_dt.load(std::memory_order_relaxed);
        }
    }
    return g_rt.hook_eyeat_update.original()(mod, dt, stack, eval_ctx);
}

void detour_local_to_model(void* scene, float dt) {
    if (!scene || !is_kliff_model_seh(scene)) {
        g_rt.hook_local_to_model.original()(scene, dt);
        return;
    }

    SceneEvalPointers sep{};
    if (!read_scene_eval_pointers_seh(scene, &sep)) {
        g_rt.hook_local_to_model.original()(scene, dt);
        return;
    }

    ResolvedBonesCache rb_copy{};
    core::BonesState bones_copy{};
    LookAtCalibration calib_copy{};
    {
        std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
        rb_copy = g_rt.resolved_bones;
        bones_copy = g_rt.lua_bones;
        calib_copy = g_rt.look_calib;
    }

    bool newly_resolved = false;
    if (rb_copy.skeleton != sep.skeleton) {
        resolve_skeleton_bones_seh(sep, &rb_copy);
        newly_resolved = true;
    }

    const int look_mode = g_rt.look_at_mode.load(std::memory_order_relaxed);
    const float look_str = g_rt.look_at_strength.load(std::memory_order_relaxed);
    if ((look_mode == 2 || look_mode == 3) && look_str > 0.001f && rb_copy.head_idx >= 0) {
        float cam[3]{};
        if (read_camera_world_pos_seh(cam)) {
            apply_procedural_lookat_seh(sep, rb_copy, calib_copy, {cam[0], cam[1], cam[2]},
                                        look_str, g_rt.wall_dt.load(std::memory_order_relaxed));
        }
    } else {
        calib_copy.has_smoothed_dir = false;
    }

    if (bones_copy.has_any_override()) {
        apply_bone_overrides_seh(sep, rb_copy, bones_copy);
        apply_ik_overrides_seh(sep, rb_copy, calib_copy, bones_copy);
    }

    {
        std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
        if (newly_resolved) g_rt.resolved_bones = rb_copy;
        g_rt.look_calib.smoothed_world_dir = calib_copy.smoothed_world_dir;
        g_rt.look_calib.has_smoothed_dir = calib_copy.has_smoothed_dir;
    }

    g_rt.hook_local_to_model.original()(scene, dt);

    bool captured_waist = false;
    core::Vec3 waist_pos{};
    if (g_rt.gizmo_active.load(std::memory_order_relaxed)) {
        PhotoBonesSnapshot world_out{};
        if (capture_bone_world_post_seh(scene, rb_copy, bones_copy.selected_slot, &world_out)) {
            if (world_out.valid && rb_copy.slot_bone_idx[0] >= 0) {
                const core::Vec3& p0 = world_out.positions[0];
                if (std::isfinite(p0.x) && std::isfinite(p0.y) && std::isfinite(p0.z) &&
                    (std::fabs(p0.x) > 1e-4f || std::fabs(p0.y) > 1e-4f || std::fabs(p0.z) > 1e-4f)) {
                    waist_pos = p0;
                    captured_waist = true;
                }
            }
            std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
            world_out.seq = g_rt.bone_world_snap.seq + 1;
            g_rt.bone_world_snap = world_out;
        }
    }
    if (!captured_waist) {
        const float wx = sep.model_to_world.m[3][0];
        const float wy = sep.model_to_world.m[3][1] + 1.0f;
        const float wz = sep.model_to_world.m[3][2];
        if (std::isfinite(wx) && std::isfinite(wy) && std::isfinite(wz)) {
            waist_pos = {wx, wy, wz};
            captured_waist = true;
        }
    }
    if (captured_waist) {
        std::lock_guard<std::mutex> lk(g_rt.waist_mutex);
        g_rt.kliff_waist_pos = waist_pos;
        g_rt.kliff_waist_valid.store(true, std::memory_order_release);
    }
}

void detour_wind_frame_update(void* scene_mgr, float dt, uint8_t flag, void* arg4, void* arg5) {
    g_rt.hook_wind_frame.original()(scene_mgr, dt, flag, arg4, arg5);
    if (g_rt.cloth_wind_override.load(std::memory_order_relaxed)) {
        void* wind_frame = read_ptr_seh(scene_mgr, 0x40098);
        if (wind_frame) {
            const core::Vec3 w = core::wind_dir_to_vec3(
                g_rt.cloth_wind_dir_deg.load(std::memory_order_relaxed),
                g_rt.cloth_wind_speed.load(std::memory_order_relaxed),
                g_rt.cloth_wind_lift.load(std::memory_order_relaxed));
            apply_wind_frame_vec3_seh(wind_frame, w);
        }
    }
}

void detour_spline_state_update(void* cloth_state, float dt) {
    const bool is_kliff = cloth_state != nullptr && cloth_state == g_rt.kliff_cloth_state.load(std::memory_order_relaxed);
    float use_dt = dt;
    if (is_kliff) {
        if (g_rt.cloth_freeze.load(std::memory_order_relaxed)) {
            use_dt = 0.0f;
        } else if (use_dt <= 0.0f &&
                   (g_rt.cloth_wind_override.load(std::memory_order_relaxed) ||
                    g_rt.cloth_gravity_override.load(std::memory_order_relaxed))) {
            use_dt = g_rt.wall_dt.load(std::memory_order_relaxed);
        }
    }
    g_rt.hook_spline_state.original()(cloth_state, use_dt);
    if (is_kliff) apply_cloth_state_overrides_seh(cloth_state, true);
}

void detour_pbd_update_all(void* child_model, float dt, float lod_scale, const float* cam_pos, const float* wind_vec3) {
    if (!is_kliff_pbd_model_seh(child_model)) {
        g_rt.hook_pbd_update_all.original()(child_model, dt, lod_scale, cam_pos, wind_vec3);
        return;
    }
    float use_dt = dt;
    if (g_rt.cloth_freeze.load(std::memory_order_relaxed)) {
        use_dt = 0.0f;
    } else if (use_dt <= 0.0f &&
               (g_rt.cloth_wind_override.load(std::memory_order_relaxed) ||
                g_rt.cloth_gravity_override.load(std::memory_order_relaxed))) {
        use_dt = g_rt.wall_dt.load(std::memory_order_relaxed);
    }
    float custom_wind[3]{};
    const float* use_wind = wind_vec3;
    if (g_rt.cloth_wind_override.load(std::memory_order_relaxed)) {
        const core::Vec3 w = core::wind_dir_to_vec3(
            g_rt.cloth_wind_dir_deg.load(std::memory_order_relaxed),
            g_rt.cloth_wind_speed.load(std::memory_order_relaxed),
            g_rt.cloth_wind_lift.load(std::memory_order_relaxed));
        custom_wind[0] = w.x; custom_wind[1] = w.y; custom_wind[2] = w.z;
        use_wind = custom_wind;
    }
    g_rt.hook_pbd_update_all.original()(child_model, use_dt, lod_scale, cam_pos, use_wind);
}

void detour_pbd_schedule_passes(void* scene_pbd, void* proxy, void* cloth_ctrl, void* a4, uint8_t a5) {
    void* child_model = read_ptr_seh(proxy, 0x1C8);
    void* kliff_ctrl = g_rt.kliff_cloth_ctrl.load(std::memory_order_relaxed);
    const bool matched =
        (cloth_ctrl && kliff_ctrl && cloth_ctrl == kliff_ctrl) ||
        is_kliff_child_model_seh(child_model) ||
        is_kliff_child_model_seh(proxy);
    if (!matched) {
        g_rt.hook_pbd_schedule_passes.original()(scene_pbd, proxy, cloth_ctrl, a4, a5);
        return;
    }
    void* match_child = child_model ? child_model : proxy;
    g_rt.kliff_pbd_model.store(match_child, std::memory_order_relaxed);
    if (void* wk = read_child_weak_owner_model_seh(match_child)) {
        g_rt.kliff_pbd_owner.store(wk, std::memory_order_relaxed);
    }
    void* cs = cloth_ctrl ? read_ptr_seh(cloth_ctrl, 0x28) : nullptr;
    if (!cs) cs = g_rt.kliff_cloth_state.load(std::memory_order_relaxed);
    apply_cloth_state_overrides_seh(cs, true);

    if (!g_rt.cloth_freeze.load(std::memory_order_relaxed)) {
        g_rt.hook_pbd_schedule_passes.original()(scene_pbd, proxy, cloth_ctrl, a4, a5);
        return;
    }
    uint8_t* pso = get_per_scene_obj_seh(match_child);
    uint16_t orig_5e = 0;
    const bool have_5e = read_u16_seh(pso, 0x5E, &orig_5e);
    if (have_5e) write_u16_seh(pso, 0x5E, 0);
    g_rt.hook_pbd_schedule_passes.original()(scene_pbd, proxy, cloth_ctrl, a4, a5);
    if (have_5e) write_u16_seh(pso, 0x5E, orig_5e);
}

void detour_pbd_write_params(void* scene_pbd, void* child_model, uint8_t a3) {
    if (is_kliff_pbd_model_seh(child_model)) {
        apply_cloth_state_overrides_seh(g_rt.kliff_cloth_state.load(std::memory_order_relaxed), true);
    }
    g_rt.hook_pbd_write_params.original()(scene_pbd, child_model, a3);
}

void detour_pbd_frame_params(void* scene_pbd, float game_dt, float unscaled_dt) {
    float use_game_dt = game_dt;
    float use_unscaled_dt = unscaled_dt;
    if (g_rt.cloth_freeze.load(std::memory_order_relaxed)) {
        use_game_dt = 0.0f;
        use_unscaled_dt = 0.0f;
    } else if (use_game_dt <= 0.0f &&
               (g_rt.cloth_wind_override.load(std::memory_order_relaxed) ||
                g_rt.cloth_gravity_override.load(std::memory_order_relaxed))) {
        use_game_dt = (unscaled_dt > 0.0f) ? unscaled_dt : g_rt.wall_dt.load(std::memory_order_relaxed);
    }
    g_rt.hook_pbd_frame_params.original()(scene_pbd, use_game_dt, use_unscaled_dt);
}

void on_world_speed_timer(cdal_context& ctx) {
    const bool frozen = g_rt.world_frozen.load(std::memory_order_relaxed);
    bool active = frozen || g_rt.world_speed_override.load(std::memory_order_relaxed);
    const float scale = frozen ? 0.0f : core::clampf(g_rt.world_speed.load(std::memory_order_relaxed), 0.0f, 3.0f);
    if (const auto gate = active ? g_rt.world_speed_gate.load(std::memory_order_acquire) : nullptr) active = gate(scale);
    apply_world_speed_seh(reinterpret_cast<const uint8_t*>(ctx.rdi), active, scale);
}

void* light_mgr_from_context(const cdal_context& ctx, bsx::lua::LightMgrReg reg) noexcept {
    switch (reg) {
    case bsx::lua::LightMgrReg::Rsi: return reinterpret_cast<void*>(ctx.rsi);
    case bsx::lua::LightMgrReg::Rbx: return reinterpret_cast<void*>(ctx.rbx);
    case bsx::lua::LightMgrReg::Rdi: return reinterpret_cast<void*>(ctx.rdi);
    default: return nullptr;
    }
}

double light_clock() noexcept {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void on_light_pack_begin_with_mgr(void* mgr) {
    if (!mgr || g_rt.shutting_down.load(std::memory_order_acquire)) return;
    const bool want_lights = g_rt.studio_lights_any_enabled.load(std::memory_order_acquire);
    const bool want_lantern_off = g_rt.suppress_lantern_light.load(std::memory_order_acquire);
    const bool want_script_lights = g_rt.script_lights_any.load(std::memory_order_acquire);
    if (!want_lights && !want_lantern_off && !want_script_lights) return;

    if (want_lantern_off && g_rt.kliff_waist_valid.load(std::memory_order_acquire)) {
        float waist[3]{};
        {
            std::lock_guard<std::mutex> lk(g_rt.waist_mutex);
            waist[0] = g_rt.kliff_waist_pos.x;
            waist[1] = g_rt.kliff_waist_pos.y;
            waist[2] = g_rt.kliff_waist_pos.z;
        }
        (void)suppress_kliff_lantern_lights_seh(mgr, waist, core::kLanternSuppressRadius);
    }

    if (want_script_lights) {
        script_lights::Pool::Shown shown;
        {
            std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
            shown = g_rt.script_lights.shown(light_clock());
            if (!shown.any) g_rt.script_lights_any.store(false, std::memory_order_release);
        }
        if (shown.count) inject_script_lights_seh(mgr, shown);
    }

    if (!want_lights || !g_rt.fn_add_light) return;
    core::StudioLightState snap[core::kStudioLightCount]{};
    bool any = false;
    {
        std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
        for (int i = 0; i < core::kStudioLightCount; ++i) {
            snap[i] = g_rt.studio_lights[i];
            if (snap[i].enabled) any = true;
        }
    }
    if (any) inject_studio_lights_seh(mgr, snap);
}

void on_light_pack_begin_sync(cdal_context& ctx) {
    on_light_pack_begin_with_mgr(light_mgr_from_context(ctx, g_rt.light_sync_reg));
}

void on_light_pack_begin_alt(cdal_context& ctx) {
    on_light_pack_begin_with_mgr(light_mgr_from_context(ctx, g_rt.light_alt_reg));
}

// ---------------------------------------------------------------------------
// Lazy subsystem installers (all hold g_rt.init_lock)
// ---------------------------------------------------------------------------

void refresh_kliff_cache_seh() noexcept;

bool ensure_shared_actor_offsets_locked(std::string& error) {
    if (g_rt.actor_offsets_attempted) {
        error = g_rt.actor_offsets_err;
        return g_rt.actor_offsets_ready;
    }
    g_rt.actor_offsets_attempted = true;
    std::string missing;
    if (!supports_all({
            ids::WorldSystem::sInstance,
            ids::WorldSystem::ActorManager,
            ids::ClientActorManager::ControlledActor,
            ids::Actor::Components,
            ids::ActorComponents::CharacterControl,
            ids::ActorComponents::TransformSync}, &missing)) {
        g_rt.actor_offsets_err = missing;
        error = missing;
        return false;
    }
    size_t off_mgr = 0, off_ctrl = 0, off_comp = 0, off_cctrl = 0, off_sync = 0;
    auto** wptr = cdal_addr_as<uint8_t**>(ids::WorldSystem::sInstance);
    if (!wptr ||
        !cdal_read_offset(ids::WorldSystem::ActorManager, off_mgr) ||
        !cdal_read_offset(ids::ClientActorManager::ControlledActor, off_ctrl) ||
        !cdal_read_offset(ids::Actor::Components, off_comp) ||
        !cdal_read_offset(ids::ActorComponents::CharacterControl, off_cctrl) ||
        !cdal_read_offset(ids::ActorComponents::TransformSync, off_sync)) {
        g_rt.actor_offsets_err = "missing shared actor offset value";
        error = g_rt.actor_offsets_err;
        return false;
    }
    g_rt.world_instance_ptr = wptr;
    g_rt.off_actor_mgr = off_mgr;
    g_rt.off_ctrl_actor = off_ctrl;
    g_rt.off_components = off_comp;
    g_rt.off_char_ctrl = off_cctrl;
    g_rt.off_transform_sync = off_sync;
    g_rt.actor_offsets_ready = true;
    refresh_kliff_cache_seh();
    return true;
}

bool ensure_anim_guard_hooks_locked(std::string& error) {
    if (g_rt.anim_guard_attempted) {
        error = g_rt.anim_guard_err;
        return g_rt.anim_guard_ready;
    }
    g_rt.anim_guard_attempted = true;
    std::string missing;
    if (!supports_all({
            ids::AnimPlayer::PlayLayerClip,
            ids::AnimPlayer::PlayLayerClipQueued,
            ids::AnimPlayer::StopLayer,
            ids::AnimPlayer::StopLayerAlt}, &missing)) {
        g_rt.anim_guard_err = missing;
        error = missing;
        return false;
    }
    std::string herr;
    const bool ok =
        g_rt.hook_play_clip.install(ids::AnimPlayer::PlayLayerClip, &detour_play_clip, kHookOpts, &herr) &&
        g_rt.hook_play_queued.install(ids::AnimPlayer::PlayLayerClipQueued, &detour_play_queued, kHookOpts, &herr) &&
        g_rt.hook_stop_layer.install(ids::AnimPlayer::StopLayer, &detour_stop_layer, kHookOpts, &herr) &&
        g_rt.hook_stop_alt.install(ids::AnimPlayer::StopLayerAlt, &detour_stop_alt, kHookOpts, &herr);
    if (!ok) {
        g_rt.hook_play_clip.reset();
        g_rt.hook_play_queued.reset();
        g_rt.hook_stop_layer.reset();
        g_rt.hook_stop_alt.reset();
        g_rt.anim_guard_err = herr.empty() ? "failed installing anim guard hooks" : herr;
        error = g_rt.anim_guard_err;
        return false;
    }
    g_rt.anim_guard_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    return true;
}

bool ensure_scene_dt_hooks_locked(std::string& error) {
    if (g_rt.scene_dt_attempted) {
        error = g_rt.scene_dt_err;
        return g_rt.scene_dt_ready;
    }
    g_rt.scene_dt_attempted = true;
    std::string missing;
    if (!supports_all({
            ids::Unclassified::CharacterSceneUpdateScene_Handler,
            ids::CharacterScene::UpdateBones,
            ids::AnimPlayer::Update,
            ids::EaseTarget::UpdateEntries}, &missing)) {
        g_rt.scene_dt_err = missing;
        error = missing;
        return false;
    }
    std::string herr;
    const bool ok =
        g_rt.hook_update_scene.install(ids::Unclassified::CharacterSceneUpdateScene_Handler, &detour_update_scene, kHookOpts, &herr) &&
        g_rt.hook_update_bones.install(ids::CharacterScene::UpdateBones, &detour_update_bones, kHookOpts, &herr) &&
        g_rt.hook_ap_update.install(ids::AnimPlayer::Update, &detour_ap_update, kHookOpts, &herr) &&
        g_rt.hook_ap_pre_update.install(ids::EaseTarget::UpdateEntries, &detour_ap_pre_update, kHookOpts, &herr);
    if (!ok) {
        g_rt.hook_ap_pre_update.reset();
        g_rt.hook_ap_update.reset();
        g_rt.hook_update_bones.reset();
        g_rt.hook_update_scene.reset();
        g_rt.scene_dt_err = herr.empty() ? "failed installing scene dt hooks" : herr;
        error = g_rt.scene_dt_err;
        return false;
    }
    g_rt.scene_dt_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    return true;
}

bool ensure_poses_feature(std::string& error) {
    SrwExclusiveGuard lk(g_rt.init_lock);
    if (g_rt.poses_attempted) {
        error = g_rt.poses_err;
        return g_rt.poses_ready;
    }
    g_rt.poses_attempted = true;
    if (!ensure_shared_actor_offsets_locked(error)) {
        g_rt.poses_err = error;
        return false;
    }
    std::string missing;
    if (!supports_all({
            ids::EnginePath::ConstructNormalized,
            ids::StringStorage::Release,
            ids::StringStorage::sEmptyString,
            ids::RefCountedHandle::Release,
            ids::AnimationManager::gInstance,
            ids::AnimationManager::LoadAnimationData,
            ids::AnimPlayRequest::Reset,
            ids::Model::EnsureAnimPlayer,
            ids::LayerNode::GetClipNode,
            ids::ClipNode::Seek}, &missing)) {
        g_rt.poses_err = missing;
        error = missing;
        return false;
    }
    if (!ensure_anim_guard_hooks_locked(error) || !ensure_scene_dt_hooks_locked(error)) {
        g_rt.poses_err = error;
        return false;
    }
    g_rt.anim_mgr_global = cdal_addr_as<void***>(ids::AnimationManager::gInstance);
    g_rt.empty_string_sentinel = cdal_addr_as<void*>(ids::StringStorage::sEmptyString);
    g_rt.fn_construct_normalized = cdal_addr_as<ConstructNormalizedFn>(ids::EnginePath::ConstructNormalized);
    g_rt.fn_string_release = cdal_addr_as<StringReleaseFn>(ids::StringStorage::Release);
    g_rt.fn_ref_release = cdal_addr_as<RefReleaseFn>(ids::RefCountedHandle::Release);
    g_rt.fn_load_anim_data = cdal_addr_as<LoadAnimationDataFn>(ids::AnimationManager::LoadAnimationData);
    g_rt.fn_req_reset = cdal_addr_as<ReqResetFn>(ids::AnimPlayRequest::Reset);
    g_rt.fn_ensure_anim_player = cdal_addr_as<EnsureAnimPlayerFn>(ids::Model::EnsureAnimPlayer);
    g_rt.fn_layer_get_clip_node = cdal_addr_as<LayerGetClipNodeFn>(ids::LayerNode::GetClipNode);
    g_rt.fn_clip_seek = cdal_addr_as<ClipNodeSeekFn>(ids::ClipNode::Seek);
    if (!g_rt.anim_mgr_global || !g_rt.empty_string_sentinel || !g_rt.fn_construct_normalized ||
        !g_rt.fn_string_release || !g_rt.fn_ref_release || !g_rt.fn_load_anim_data ||
        !g_rt.fn_req_reset || !g_rt.fn_ensure_anim_player || !g_rt.fn_layer_get_clip_node || !g_rt.fn_clip_seek) {
        g_rt.poses_err = "pose helper address is null";
        error = g_rt.poses_err;
        return false;
    }
    g_rt.poses_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    return true;
}

bool ensure_expressions_feature(std::string& error) {
    SrwExclusiveGuard lk(g_rt.init_lock);
    if (g_rt.expr_attempted) {
        error = g_rt.expr_err;
        return g_rt.expr_ready;
    }
    g_rt.expr_attempted = true;
    if (!ensure_shared_actor_offsets_locked(error)) {
        g_rt.expr_err = error;
        return false;
    }
    std::string missing;
    if (!supports_all({
            ids::StringStorage::sEmptyString,
            ids::Hash::Bytes32,
            ids::pa::IndexedStringA::Intern,
            ids::AnimPlayRequest::Reset,
            ids::AnimPlayer::SetLayerWeight,
            ids::Model::EnsureAnimPlayer,
            ids::EmotionAnimationSet::Lookup,
            ids::EmotionAnimationSet::sEmptyHandle,
            ids::FaceMask::sSystem}, &missing)) {
        g_rt.expr_err = missing;
        error = missing;
        return false;
    }
    if (!ensure_anim_guard_hooks_locked(error) || !ensure_scene_dt_hooks_locked(error)) {
        g_rt.expr_err = error;
        return false;
    }
    g_rt.empty_string_sentinel = cdal_addr_as<void*>(ids::StringStorage::sEmptyString);
    g_rt.fn_hash_bytes32 = cdal_addr_as<HashBytes32Fn>(ids::Hash::Bytes32);
    g_rt.fn_indexed_intern = cdal_addr_as<IndexedInternFn>(ids::pa::IndexedStringA::Intern);
    g_rt.fn_req_reset = cdal_addr_as<ReqResetFn>(ids::AnimPlayRequest::Reset);
    g_rt.fn_ensure_anim_player = cdal_addr_as<EnsureAnimPlayerFn>(ids::Model::EnsureAnimPlayer);
    g_rt.fn_set_layer_weight = cdal_addr_as<SetLayerWeightFn>(ids::AnimPlayer::SetLayerWeight);
    g_rt.fn_emotion_lookup = cdal_addr_as<EmotionLookupFn>(ids::EmotionAnimationSet::Lookup);
    g_rt.emotion_empty_handle = cdal_addr_as<void**>(ids::EmotionAnimationSet::sEmptyHandle);
    g_rt.face_mask_system = cdal_addr_as<const uint32_t*>(ids::FaceMask::sSystem);
    if (!g_rt.empty_string_sentinel || !g_rt.fn_hash_bytes32 || !g_rt.fn_indexed_intern ||
        !g_rt.fn_req_reset || !g_rt.fn_ensure_anim_player || !g_rt.fn_set_layer_weight ||
        !g_rt.fn_emotion_lookup || !g_rt.emotion_empty_handle || !g_rt.face_mask_system) {
        g_rt.expr_err = "expression helper address is null";
        error = g_rt.expr_err;
        return false;
    }
    g_rt.expr_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    return true;
}

bool ensure_bones_feature_locked(std::string& error) {
    if (g_rt.bones_attempted) {
        error = g_rt.bones_err;
        return g_rt.bones_ready;
    }
    g_rt.bones_attempted = true;
    if (!ensure_shared_actor_offsets_locked(error)) {
        g_rt.bones_err = error;
        return false;
    }
    std::string missing;
    if (!supports_all({
            ids::ViewRenderer::sInstance,
            ids::ViewRenderer::CameraPosition,
            ids::pa::IndexedStringA::sTable,
            ids::CharacterScene::LocalToModel}, &missing)) {
        g_rt.bones_err = missing;
        error = missing;
        return false;
    }
    size_t off_cam = 0;
    auto** vr = cdal_addr_as<uint8_t**>(ids::ViewRenderer::sInstance);
    auto** istr_table = cdal_addr_as<void**>(ids::pa::IndexedStringA::sTable);
    if (!cdal_read_offset(ids::ViewRenderer::CameraPosition, off_cam) || !vr || !istr_table) {
        g_rt.bones_err = "missing camera position offset";
        error = g_rt.bones_err;
        return false;
    }
    g_rt.view_renderer_ptr = vr;
    g_rt.off_camera_pos = off_cam;
    g_rt.indexed_string_table_ptr = istr_table;
    if (supports_all({ids::Hash::Bytes32, ids::Unclassified::SortedPairTableLookup})) {
        g_rt.fn_hash_bytes32 = cdal_addr_as<HashBytes32Fn>(ids::Hash::Bytes32);
        g_rt.fn_sorted_pair_lookup = cdal_addr_as<SortedPairLookupFn>(ids::Unclassified::SortedPairTableLookup);
    }
    std::string herr;
    if (!g_rt.hook_local_to_model.install(ids::CharacterScene::LocalToModel, &detour_local_to_model, kHookOpts, &herr)) {
        g_rt.bones_err = herr.empty() ? "failed hooking CharacterScene::LocalToModel" : herr;
        error = g_rt.bones_err;
        return false;
    }
    g_rt.bones_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    return true;
}

bool ensure_bones_feature(std::string& error) {
    SrwExclusiveGuard lk(g_rt.init_lock);
    if (!ensure_bones_feature_locked(error)) return false;
    std::string dt_err;
    (void)ensure_scene_dt_hooks_locked(dt_err);
    return true;
}

bool ensure_lookat_feature(std::string& error) {
    SrwExclusiveGuard lk(g_rt.init_lock);
    if (g_rt.lookat_attempted) {
        error = g_rt.lookat_err;
        return g_rt.lookat_ready;
    }
    g_rt.lookat_attempted = true;
    if (!ensure_shared_actor_offsets_locked(error)) {
        g_rt.lookat_err = error;
        return false;
    }
    std::string missing;
    if (!supports_all({
            ids::ViewRenderer::sInstance,
            ids::ViewRenderer::CameraPosition,
            ids::PoseModifierLookAt::Update,
            ids::PoseModifierEyeAt::Update}, &missing)) {
        g_rt.lookat_err = missing;
        error = missing;
        return false;
    }
    size_t off_cam = 0;
    auto** vr = cdal_addr_as<uint8_t**>(ids::ViewRenderer::sInstance);
    if (!cdal_read_offset(ids::ViewRenderer::CameraPosition, off_cam) || !vr) {
        g_rt.lookat_err = "missing camera position offset";
        error = g_rt.lookat_err;
        return false;
    }
    g_rt.view_renderer_ptr = vr;
    g_rt.off_camera_pos = off_cam;
    std::string herr;
    const bool ok =
        g_rt.hook_lookat_update.install(ids::PoseModifierLookAt::Update, &detour_lookat_update, kHookOpts, &herr) &&
        g_rt.hook_eyeat_update.install(ids::PoseModifierEyeAt::Update, &detour_eyeat_update, kHookOpts, &herr);
    if (!ok) {
        g_rt.hook_lookat_update.reset();
        g_rt.hook_eyeat_update.reset();
        g_rt.lookat_err = herr.empty() ? "failed hooking PoseModifierLookAt/EyeAt" : herr;
        error = g_rt.lookat_err;
        return false;
    }
    g_rt.lookat_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    std::string unused;
    (void)ensure_bones_feature_locked(unused);
    (void)ensure_scene_dt_hooks_locked(unused);
    return true;
}

bool ensure_transform_feature(std::string& error) {
    SrwExclusiveGuard lk(g_rt.init_lock);
    if (g_rt.transform_attempted) {
        error = g_rt.transform_err;
        return g_rt.transform_ready;
    }
    g_rt.transform_attempted = true;
    if (!ensure_shared_actor_offsets_locked(error)) {
        g_rt.transform_err = error;
        return false;
    }
    std::string missing;
    if (!supports_all({ids::pa::ClientTransformSyncActorComponent::SetPendingTransform}, &missing)) {
        g_rt.transform_err = missing;
        error = missing;
        return false;
    }
    if (supports_only({ids::Movement::SetPendingRotation})) {
        g_rt.fn_set_pending_rotation = cdal_addr_as<SetPendingRotationFn>(ids::Movement::SetPendingRotation);
    }
    g_rt.transform_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    return true;
}

bool ensure_idle_props_feature(std::string& error) {
    SrwExclusiveGuard lk(g_rt.init_lock);
    if (g_rt.idle_props_attempted) {
        error = g_rt.idle_props_err;
        return g_rt.idle_props_ready;
    }
    g_rt.idle_props_attempted = true;
    if (!ensure_shared_actor_offsets_locked(error)) {
        g_rt.idle_props_err = error;
        return false;
    }
    std::string missing;
    if (!supports_all({
            ids::ClientFrameEventModelAttachmentSocket::Process,
            ids::pa::ClientFrameEventPrefab::Slot1,
            ids::Appearance::DetachTransitionProp,
            ids::Appearance::DetachPrefab}, &missing)) {
        g_rt.idle_props_err = missing;
        error = missing;
        return false;
    }
    g_rt.fn_detach_transition_prop = cdal_addr_as<DetachTransitionPropFn>(ids::Appearance::DetachTransitionProp);
    g_rt.fn_detach_prefab = cdal_addr_as<DetachPrefabFn>(ids::Appearance::DetachPrefab);
    if (!g_rt.fn_detach_transition_prop || !g_rt.fn_detach_prefab) {
        g_rt.idle_props_err = "idle props helper address is null";
        error = g_rt.idle_props_err;
        return false;
    }
    std::string herr;
    if (!g_rt.hook_attach_socket.install(ids::ClientFrameEventModelAttachmentSocket::Process, &detour_attach_socket, kHookOpts, &herr)) {
        g_rt.idle_props_err = herr.empty() ? "failed hooking attach socket event" : herr;
        error = g_rt.idle_props_err;
        return false;
    }
    if (!g_rt.hook_attach_prefab.install(ids::pa::ClientFrameEventPrefab::Slot1, &detour_attach_prefab, kHookOpts, &herr)) {
        g_rt.hook_attach_socket.reset();
        g_rt.idle_props_err = herr.empty() ? "failed hooking attach prefab event" : herr;
        error = g_rt.idle_props_err;
        return false;
    }
    g_rt.idle_props_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    return true;
}

bool ensure_cloth_feature(std::string& error) {
    SrwExclusiveGuard lk(g_rt.init_lock);
    if (g_rt.cloth_attempted) {
        error = g_rt.cloth_err;
        return g_rt.cloth_ready;
    }
    g_rt.cloth_attempted = true;
    if (!ensure_shared_actor_offsets_locked(error)) {
        g_rt.cloth_err = error;
        return false;
    }
    std::string missing;
    if (!supports_all({
            ids::Cloth::WindFrameUpdate,
            ids::Cloth::SplineStateUpdate,
            ids::Pbd::UpdateAll,
            ids::Pbd::SchedulePasses,
            ids::Pbd::WriteSceneObjParams,
            ids::Pbd::UpdateFrameParams}, &missing)) {
        g_rt.cloth_err = missing;
        error = missing;
        return false;
    }
    std::string herr;
    const bool ok =
        g_rt.hook_wind_frame.install(ids::Cloth::WindFrameUpdate, &detour_wind_frame_update, kHookOpts, &herr) &&
        g_rt.hook_spline_state.install(ids::Cloth::SplineStateUpdate, &detour_spline_state_update, kHookOpts, &herr) &&
        g_rt.hook_pbd_update_all.install(ids::Pbd::UpdateAll, &detour_pbd_update_all, kHookOpts, &herr) &&
        g_rt.hook_pbd_schedule_passes.install(ids::Pbd::SchedulePasses, &detour_pbd_schedule_passes, kHookOpts, &herr) &&
        g_rt.hook_pbd_write_params.install(ids::Pbd::WriteSceneObjParams, &detour_pbd_write_params, kHookOpts, &herr) &&
        g_rt.hook_pbd_frame_params.install(ids::Pbd::UpdateFrameParams, &detour_pbd_frame_params, kHookOpts, &herr);
    if (!ok) {
        g_rt.hook_pbd_frame_params.reset();
        g_rt.hook_pbd_write_params.reset();
        g_rt.hook_pbd_schedule_passes.reset();
        g_rt.hook_pbd_update_all.reset();
        g_rt.hook_spline_state.reset();
        g_rt.hook_wind_frame.reset();
        g_rt.cloth_err = herr.empty() ? "failed hooking Cloth/PBD simulation" : herr;
        error = g_rt.cloth_err;
        return false;
    }
    g_rt.cloth_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    std::string unused;
    (void)ensure_scene_dt_hooks_locked(unused);
    return true;
}

bool ensure_world_speed_feature(std::string& error) {
    SrwExclusiveGuard lk(g_rt.init_lock);
    if (g_rt.world_speed_attempted) {
        error = g_rt.world_speed_err;
        return g_rt.world_speed_ready;
    }
    g_rt.world_speed_attempted = true;
    std::string missing;
    if (!supports_all({
            ids::FrameTimer::Update_AfterOptionalScale,
            ids::FrameLoop::TimerData,
            ids::FrameTimer::Mode,
            ids::FrameTimer::Scale}, &missing)) {
        g_rt.world_speed_err = missing;
        error = missing;
        return false;
    }
    size_t off_td = 0, off_mode = 0, off_scale = 0;
    if (!cdal_read_offset(ids::FrameLoop::TimerData, off_td) ||
        !cdal_read_offset(ids::FrameTimer::Mode, off_mode) ||
        !cdal_read_offset(ids::FrameTimer::Scale, off_scale) ||
        off_td == 0 || off_mode == 0 || off_scale == 0) {
        g_rt.world_speed_err = "missing FrameTimer offset value";
        error = g_rt.world_speed_err;
        return false;
    }
    g_rt.off_timer_data = off_td;
    g_rt.off_timer_mode = off_mode;
    g_rt.off_timer_scale = off_scale;

    std::string herr;
    g_rt.hook_world_speed = cdal::hooks::MidHook::create(
        ids::FrameTimer::Update_AfterOptionalScale, on_world_speed_timer, kHookOpts, &herr);
    if (!g_rt.hook_world_speed) {
        g_rt.world_speed_err = herr.empty() ? "failed installing world speed MidHook" : herr;
        error = g_rt.world_speed_err;
        return false;
    }
    g_rt.world_speed_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    return true;
}

uint32_t resolve_light_pack_sync_id() noexcept {
    if (cdal_build_supports(ids::LightRenderBuffers::PackBegin_Mid, 0)) {
        return ids::LightRenderBuffers::PackBegin_Mid;
    }
    if (cdal_build_supports(ids::LightRenderBuffers::PackBeginRbx_Mid, 0)) {
        return ids::LightRenderBuffers::PackBeginRbx_Mid;
    }
    return 0u;
}

uint32_t resolve_light_pack_alt_id() noexcept {
    if (cdal_build_supports(ids::LightRenderBuffers::AltPackBegin_Mid, 0)) {
        return ids::LightRenderBuffers::AltPackBegin_Mid;
    }
    if (cdal_build_supports(ids::LightRenderBuffers::AltPackBeginRdi_Mid, 0)) {
        return ids::LightRenderBuffers::AltPackBeginRdi_Mid;
    }
    return 0u;
}

bool ensure_lights_feature(std::string& error) {
    SrwExclusiveGuard lk(g_rt.init_lock);
    if (g_rt.lights_attempted) {
        error = g_rt.lights_err;
        return g_rt.lights_ready;
    }
    g_rt.lights_attempted = true;
    const uint32_t sync_id = resolve_light_pack_sync_id();
    const uint32_t alt_id = resolve_light_pack_alt_id();
    std::string missing;
    if (sync_id == 0u || alt_id == 0u) {
        missing = "LightRenderBuffers pack mid-hook ID is unavailable on this game build";
        g_rt.lights_err = missing;
        error = missing;
        return false;
    }
    if (!supports_all({sync_id, alt_id, ids::LightRenderBuffers::AddLight}, &missing)) {
        g_rt.lights_err = missing;
        error = missing;
        return false;
    }
    auto fn_add = cdal_addr_as<AddLightFn>(ids::LightRenderBuffers::AddLight);
    const auto addr_sync = cdal_address(sync_id);
    const auto addr_alt = cdal_address(alt_id);
    if (!fn_add || !addr_sync || !addr_alt) {
        g_rt.lights_err = !fn_add ? "LightRenderBuffers::AddLight address is null"
                                  : "LightRenderBuffers pack mid-hook address is null";
        error = g_rt.lights_err;
        return false;
    }
    std::string herr;
    const auto sync_bytes = cdal::hooks::read_original(addr_sync, 4, nullptr, &herr);
    const auto sync_reg = bsx::lua::decode_light_pack_sync_reg(sync_bytes.data(), sync_bytes.size());
    if (sync_reg == bsx::lua::LightMgrReg::Unknown) {
        g_rt.lights_err = herr.empty() ? "LightRenderBuffers::PackBegin_Mid prologue mismatch" : herr;
        error = g_rt.lights_err;
        return false;
    }
    const auto alt_bytes = cdal::hooks::read_original(addr_alt, 4, nullptr, &herr);
    const auto alt_reg = bsx::lua::decode_light_pack_alt_reg(alt_bytes.data(), alt_bytes.size());
    if (alt_reg == bsx::lua::LightMgrReg::Unknown) {
        g_rt.lights_err = herr.empty() ? "LightRenderBuffers::AltPackBegin_Mid prologue mismatch" : herr;
        error = g_rt.lights_err;
        return false;
    }
    g_rt.fn_add_light = fn_add;
    g_rt.light_sync_reg = sync_reg;
    g_rt.light_alt_reg = alt_reg;
    g_rt.hook_light_pack_sync = cdal::hooks::MidHook::create(
        sync_id, on_light_pack_begin_sync, kHookOpts, &herr);
    if (!g_rt.hook_light_pack_sync) {
        g_rt.light_sync_reg = bsx::lua::LightMgrReg::Unknown;
        g_rt.light_alt_reg = bsx::lua::LightMgrReg::Unknown;
        g_rt.fn_add_light = nullptr;
        g_rt.lights_err = herr.empty() ? "failed hooking LightRenderBuffers::PackBegin_Mid" : herr;
        error = g_rt.lights_err;
        return false;
    }
    g_rt.hook_light_pack_alt = cdal::hooks::MidHook::create(
        alt_id, on_light_pack_begin_alt, kHookOpts, &herr);
    if (!g_rt.hook_light_pack_alt) {
        g_rt.hook_light_pack_sync.reset();
        g_rt.light_sync_reg = bsx::lua::LightMgrReg::Unknown;
        g_rt.light_alt_reg = bsx::lua::LightMgrReg::Unknown;
        g_rt.fn_add_light = nullptr;
        g_rt.lights_err = herr.empty() ? "failed hooking LightRenderBuffers::AltPackBegin_Mid" : herr;
        error = g_rt.lights_err;
        return false;
    }
    g_rt.lights_ready = true;
    g_rt.any_feature_armed.store(true, std::memory_order_release);
    std::string unused;
    (void)ensure_shared_actor_offsets_locked(unused);
    (void)ensure_bones_feature_locked(unused);
    return true;
}

// ---------------------------------------------------------------------------
// Frame pose & expression execution (called on FRAME thread inside tick_frame)
// ---------------------------------------------------------------------------

void stop_native_pose_layer_locked(float fade_out) {
    g_rt.pose_override_active.store(false, std::memory_order_release);
    g_rt.pose_paused.store(false, std::memory_order_release);
    g_rt.pose_scrub_pending.store(false, std::memory_order_release);
    g_rt.pose_clock_sec.store(0.0f, std::memory_order_release);
    g_rt.pose_clock_valid.store(false, std::memory_order_release);
    g_rt.pose_clock_last_qpc.store(0, std::memory_order_release);
    g_rt.pose_apply_pending.store(false, std::memory_order_release);
    g_rt.pose_time_sec.store(0.0f, std::memory_order_relaxed);
    g_rt.pose_duration_sec.store(0.0f, std::memory_order_relaxed);
    g_rt.pose_play_requested = false;
    g_rt.requested_clip_path.clear();
    g_rt.pose_pending_path.clear();
    g_rt.pose_loaded_path.clear();
    g_rt.pose_pending_elapsed_sec = 0.0f;
    g_rt.pose_fallback_restore_pending = false;
    g_rt.pose_fallback_elapsed_sec = 0.0f;
    release_handle_seh(g_rt.pose_pending_handle);

    const float use_fade = core::pose_stop_fade_sec(g_rt.world_frozen.load(std::memory_order_relaxed), fade_out);
    void* ctrl = nullptr;
    void* body_model = nullptr;
    void* body_ap = nullptr;
    if (read_kliff_anim_chain_seh(false, &ctrl, &body_model, &body_ap) && body_ap) {
        bool restored = false;
        if (g_rt.pose_restore_handle.ptr) {
            AnimStateDiag rdiag{};
            if (check_anim_data_state_seh(g_rt.pose_restore_handle.ptr, &rdiag, false) == AnimLoadState::Ready) {
                restored = play_restore_clip_on_layer1_seh(
                    body_ap, g_rt.pose_restore_handle.ptr, use_fade,
                    g_rt.pose_restore_loop, g_rt.pose_restore_speed);
            }
            release_handle_seh(g_rt.pose_restore_handle);
        }
        if (!restored) {
            if (g_rt.pose_fallback_idle_handle.ptr) {
                AnimStateDiag fdiag{};
                const AnimLoadState fls = check_anim_data_state_seh(g_rt.pose_fallback_idle_handle.ptr, &fdiag, false);
                if (fls == AnimLoadState::Ready) {
                    restored = play_restore_clip_on_layer1_seh(
                        body_ap, g_rt.pose_fallback_idle_handle.ptr, use_fade, true, 1.0f);
                } else if (fls == AnimLoadState::Failed) {
                    release_handle_seh(g_rt.pose_fallback_idle_handle);
                } else {
                    g_rt.pose_fallback_restore_pending = true;
                    g_rt.pose_fallback_elapsed_sec = 0.0f;
                }
            }
            if (!restored && !g_rt.pose_fallback_idle_handle.ptr) {
                void* anim_mgr = get_animation_manager_seh();
                if (anim_mgr && g_rt.fn_construct_normalized && g_rt.fn_load_anim_data &&
                    g_rt.fn_string_release && g_rt.empty_string_sentinel) {
                    if (load_anim_data_seh(anim_mgr, &g_rt.pose_fallback_idle_handle, core::kFallbackIdleClipPath) &&
                        g_rt.pose_fallback_idle_handle.ptr) {
                        AnimStateDiag fdiag{};
                        if (check_anim_data_state_seh(g_rt.pose_fallback_idle_handle.ptr, &fdiag, false) ==
                            AnimLoadState::Ready) {
                            restored = play_restore_clip_on_layer1_seh(
                                body_ap, g_rt.pose_fallback_idle_handle.ptr, use_fade, true, 1.0f);
                        } else {
                            g_rt.pose_fallback_restore_pending = true;
                            g_rt.pose_fallback_elapsed_sec = 0.0f;
                        }
                    }
                }
            }
            if (!restored && g_rt.hook_stop_layer) {
                call_stop_layer_seh(body_ap, 1, use_fade, 0x1E);
            }
        }
        mark_ap_and_children_dirty_seh(body_ap);
        bump_scrub_sample_frames(4);
    } else {
        release_handle_seh(g_rt.pose_restore_handle);
    }
    release_handle_seh(g_rt.pose_active_handle);
    g_rt.last_clip_status = "stopped";
    g_rt.last_clip_error.clear();
}

void play_ready_pose_handle_locked(void* body_ap, void* anim_data, const AnimStateDiag& diag) {
    if (!body_ap || !anim_data || !g_rt.hook_play_clip || !g_rt.fn_req_reset || !g_rt.empty_string_sentinel) return;
    g_rt.pose_fallback_restore_pending = false;
    g_rt.pose_fallback_elapsed_sec = 0.0f;
    if (!g_rt.pose_override_active.load(std::memory_order_relaxed) && !g_rt.pose_restore_handle.ptr) {
        (void)capture_pre_pose_layer1_seh(
            body_ap, &g_rt.pose_restore_handle, &g_rt.pose_restore_loop, &g_rt.pose_restore_speed);
    }
    if (g_rt.hook_stop_layer) {
        for (int8_t lyr : {int8_t{0}, int8_t{2}, int8_t{3}, int8_t{4}, int8_t{7}, int8_t{8}}) {
            call_stop_layer_seh(body_ap, lyr, 0.0f, 1);
        }
    }
    alignas(16) uint8_t req[0xA0];
    init_anim_request_pod(req, 1, anim_data, 0.0f, true);
    const bool was_override = g_rt.pose_override_active.exchange(true, std::memory_order_release);
    if (!was_override && g_rt.hide_idle_props.load(std::memory_order_relaxed) && g_rt.idle_props_ready) {
        clear_kliff_idle_props_seh();
    }
    const int32_t token = call_play_clip_seh(body_ap, req, 1);
    *reinterpret_cast<void**>(req + 0x18) = nullptr;
    if (token < 0) {
        g_rt.pose_override_active.store(false, std::memory_order_release);
        g_rt.pose_requested_active = false;
        g_rt.last_clip_status = "failed";
        g_rt.last_clip_error = "PlayLayerClip rejected clip";
    } else {
        mark_ap_and_children_dirty_seh(body_ap);
        g_rt.last_clip_status = "playing";
        g_rt.last_clip_error.clear();
        g_rt.pose_duration_sec.store(diag.duration, std::memory_order_relaxed);
        g_rt.pose_clock_sec.store(0.0f, std::memory_order_release);
        g_rt.pose_clock_valid.store(true, std::memory_order_release);
        g_rt.pose_clock_last_qpc.store(0, std::memory_order_release);
        g_rt.pose_apply_pending.store(true, std::memory_order_release);
        g_rt.pose_time_sec.store(0.0f, std::memory_order_relaxed);
        bump_scrub_sample_frames(4);
    }
}

void fail_pose_load_locked(const char* err_text) {
    release_handle_seh(g_rt.pose_pending_handle);
    g_rt.pose_pending_path.clear();
    g_rt.pose_pending_elapsed_sec = 0.0f;
    g_rt.pose_play_requested = false;
    g_rt.pose_requested_active = false;
    g_rt.pose_override_active.store(false, std::memory_order_release);
    g_rt.last_clip_status = "failed";
    g_rt.last_clip_error = err_text ? err_text : "clip load failed";
}

void process_native_pose_frame_locked() {
    if (!g_rt.poses_ready) return;
    if (g_rt.pose_stop_requested) {
        g_rt.pose_stop_requested = false;
        stop_native_pose_layer_locked(0.2f);
        return;
    }
    if (!g_rt.pose_requested_active) {
        if (g_rt.pose_override_active.load(std::memory_order_relaxed)) {
            stop_native_pose_layer_locked(0.2f);
        } else if (g_rt.pose_fallback_restore_pending && g_rt.pose_fallback_idle_handle.ptr) {
            g_rt.pose_fallback_elapsed_sec += g_rt.wall_dt.load(std::memory_order_relaxed);
            AnimStateDiag fdiag{};
            const AnimLoadState fls = check_anim_data_state_seh(g_rt.pose_fallback_idle_handle.ptr, &fdiag, false);
            if (fls == AnimLoadState::Ready) {
                void* ctrl = nullptr;
                void* body_model = nullptr;
                void* body_ap = nullptr;
                if (read_kliff_anim_chain_seh(false, &ctrl, &body_model, &body_ap) && body_ap) {
                    const float use_fade = core::pose_stop_fade_sec(g_rt.world_frozen.load(std::memory_order_relaxed), 0.2f);
                    if (play_restore_clip_on_layer1_seh(
                            body_ap, g_rt.pose_fallback_idle_handle.ptr, use_fade, true, 1.0f)) {
                        bump_scrub_sample_frames(4);
                    }
                }
                g_rt.pose_fallback_restore_pending = false;
            } else if (fls == AnimLoadState::Failed || g_rt.pose_fallback_elapsed_sec > 3.0f) {
                g_rt.pose_fallback_restore_pending = false;
            }
        }
        return;
    }
    if (g_rt.requested_clip_path.empty()) return;
    const std::string& clip_path = g_rt.requested_clip_path;

    if (g_rt.pose_play_requested || g_rt.pose_loaded_path != clip_path) {
        AnimStateDiag cached_diag{};
        if (g_rt.pose_loaded_path == clip_path && g_rt.pose_active_handle.ptr &&
            check_anim_data_state_seh(g_rt.pose_active_handle.ptr, &cached_diag, false) == AnimLoadState::Ready) {
            void* ctrl = nullptr;
            void* body_model = nullptr;
            void* body_ap = nullptr;
            if (read_kliff_anim_chain_seh(true, &ctrl, &body_model, &body_ap) && body_ap) {
                play_ready_pose_handle_locked(body_ap, g_rt.pose_active_handle.ptr, cached_diag);
                g_rt.pose_play_requested = false;
            }
            return;
        }
        if (g_rt.pose_pending_path != clip_path || !g_rt.pose_pending_handle.ptr) {
            void* anim_mgr = get_animation_manager_seh();
            if (!anim_mgr || !g_rt.fn_construct_normalized || !g_rt.fn_load_anim_data ||
                !g_rt.fn_string_release || !g_rt.empty_string_sentinel) {
                return;
            }
            release_handle_seh(g_rt.pose_pending_handle);
            g_rt.pose_pending_path = clip_path;
            g_rt.pose_pending_elapsed_sec = 0.0f;
            g_rt.last_clip_status = "loading";
            g_rt.last_clip_error.clear();
            if (!load_anim_data_seh(anim_mgr, &g_rt.pose_pending_handle, clip_path.c_str())) {
                fail_pose_load_locked("LoadAnimationData faulted");
                return;
            }
            if (!g_rt.pose_pending_handle.ptr) {
                fail_pose_load_locked("LoadAnimationData returned null");
                return;
            }
        }
    }

    if (g_rt.pose_pending_handle.ptr) {
        g_rt.pose_pending_elapsed_sec += g_rt.wall_dt.load(std::memory_order_relaxed);
        AnimStateDiag diag{};
        const bool wait_lod0 = core::pose_load_wait_lod0(g_rt.pose_pending_elapsed_sec);
        const AnimLoadState ls = check_anim_data_state_seh(g_rt.pose_pending_handle.ptr, &diag, wait_lod0);
        if (ls == AnimLoadState::Ready) {
            void* ctrl = nullptr;
            void* body_model = nullptr;
            void* body_ap = nullptr;
            if (read_kliff_anim_chain_seh(true, &ctrl, &body_model, &body_ap) && body_ap) {
                release_handle_seh(g_rt.pose_active_handle);
                g_rt.pose_active_handle.ptr = g_rt.pose_pending_handle.ptr;
                g_rt.pose_pending_handle.ptr = nullptr;
                g_rt.pose_loaded_path = g_rt.pose_pending_path;
                g_rt.pose_pending_path.clear();
                g_rt.pose_pending_elapsed_sec = 0.0f;
                g_rt.pose_play_requested = false;
                play_ready_pose_handle_locked(body_ap, g_rt.pose_active_handle.ptr, diag);
            }
        } else if (ls == AnimLoadState::Failed) {
            fail_pose_load_locked("clip missing or invalid");
        } else if (core::pose_load_timed_out(g_rt.pose_pending_elapsed_sec)) {
            fail_pose_load_locked("clip load timed out");
        }
    }
}

int32_t apply_face_layer_on_players_seh(void* body_ap, void* anim_data, uint32_t face_mask_id, float fade_in) noexcept {
    if (!body_ap || !anim_data || !g_rt.hook_play_clip || !g_rt.fn_req_reset || !g_rt.empty_string_sentinel) return -1;
    alignas(16) uint8_t req[0xA0];
    init_anim_request_pod(req, 5, anim_data, fade_in, true);
    if (face_mask_id != 0) *reinterpret_cast<uint32_t*>(req + 0x68) = face_mask_id;
    const int32_t token = call_play_clip_seh(body_ap, req, 1);
    *reinterpret_cast<void**>(req + 0x18) = nullptr;
    if (token >= 0) {
        mark_ap_and_children_dirty_seh(body_ap);
    }
    return token;
}

void stop_face_layer_on_players_locked(float fade_out) {
    g_rt.expr_override_active.store(false, std::memory_order_release);
    g_rt.expr_pending_anim_data = nullptr;
    g_rt.expr_pending_frames = 0;
    void* ctrl = nullptr;
    void* body_model = nullptr;
    void* body_ap = nullptr;
    if (read_kliff_anim_chain_seh(false, &ctrl, &body_model, &body_ap) && body_ap && g_rt.hook_stop_layer) {
        call_stop_layer_seh(body_ap, 5, fade_out, 0x1E);
        call_stop_layer_seh(body_ap, 6, fade_out, 0x1E);
        mark_ap_and_children_dirty_seh(body_ap);
        if (fade_out <= 0.001f ||
            g_rt.pose_override_active.load(std::memory_order_relaxed) ||
            g_rt.pose_paused.load(std::memory_order_relaxed) ||
            g_rt.world_frozen.load(std::memory_order_relaxed) ||
            g_rt.cloth_freeze.load(std::memory_order_relaxed)) {
            bump_scrub_sample_frames(4);
        }
    }
}

void process_native_expression_frame_locked() {
    if (!g_rt.expr_ready) return;

    const bool pose_override = g_rt.pose_override_active.load(std::memory_order_relaxed);
    const bool eff_paused = g_rt.pose_paused.load(std::memory_order_relaxed) ||
                            (pose_override &&
                             core::is_pose_effectively_paused(false, g_rt.pose_speed.load(std::memory_order_relaxed)));
    const bool world_frozen = g_rt.world_frozen.load(std::memory_order_relaxed);
    const bool cloth_frozen = g_rt.cloth_freeze.load(std::memory_order_relaxed);
    const float fade_in = core::face_layer_fade_sec(eff_paused, world_frozen, 0.15f);
    const float fade_out = core::face_layer_stop_fade_sec(pose_override, eff_paused, world_frozen, 0.2f);

    if (g_rt.expr_pending_anim_data && !g_rt.expr_apply_requested) {
        AnimStateDiag diag{};
        const AnimLoadState ls = check_anim_data_state_seh(g_rt.expr_pending_anim_data, &diag, false);
        if (ls == AnimLoadState::Ready) {
            void* ctrl = nullptr;
            void* body_model = nullptr;
            void* body_ap = nullptr;
            if (read_kliff_anim_chain_seh(true, &ctrl, &body_model, &body_ap) && body_ap) {
                const uint32_t mask_id = read_face_mask_id_seh();
                (void)apply_face_layer_on_players_seh(body_ap, g_rt.expr_pending_anim_data, mask_id, fade_in);
                if (eff_paused || world_frozen || cloth_frozen) {
                    bump_scrub_sample_frames(4);
                }
                g_rt.expr_pending_anim_data = nullptr;
                g_rt.expr_pending_frames = 0;
            }
        } else if (ls == AnimLoadState::Failed || ++g_rt.expr_pending_frames > 180) {
            g_rt.expr_pending_anim_data = nullptr;
            g_rt.expr_pending_frames = 0;
        }
    }

    if (!g_rt.expr_apply_requested) return;
    g_rt.expr_apply_requested = false;
    g_rt.expr_pending_anim_data = nullptr;
    g_rt.expr_pending_frames = 0;

    const int32_t expr_idx = core::clampi(g_rt.requested_expr_idx, 0, core::kEmotionCount - 1);
    if (expr_idx == 0) {
        stop_face_layer_on_players_locked(fade_out);
        g_rt.applied_expr_idx = 0;
        return;
    }

    void* ctrl = nullptr;
    void* body_model = nullptr;
    void* body_ap = nullptr;
    if (!read_kliff_anim_chain_seh(true, &ctrl, &body_model, &body_ap) || !ctrl || !body_ap) return;

    void* anim_data = lookup_emotion_clip_seh(ctrl, core::kEmotionNames[expr_idx]);
    if (!anim_data) return;

    AnimStateDiag diag{};
    const AnimLoadState ls = check_anim_data_state_seh(anim_data, &diag, false);
    const uint32_t mask_id = read_face_mask_id_seh();
    g_rt.expr_override_active.store(true, std::memory_order_release);
    (void)apply_face_layer_on_players_seh(body_ap, anim_data, mask_id, fade_in);
    if (eff_paused || world_frozen || cloth_frozen) {
        bump_scrub_sample_frames(4);
    }
    g_rt.applied_expr_idx = expr_idx;
    if (ls == AnimLoadState::Pending) {
        g_rt.expr_pending_anim_data = anim_data;
        g_rt.expr_pending_frames = 0;
    }
}

}  // namespace

PhotoAvailability availability() noexcept {
    PhotoAvailability a{};
    if (!cdal_build_matched()) return a;

    const bool actor_ok = supports_only({
        ids::WorldSystem::sInstance,
        ids::WorldSystem::ActorManager,
        ids::ClientActorManager::ControlledActor,
        ids::Actor::Components,
        ids::ActorComponents::CharacterControl,
        ids::ActorComponents::TransformSync});

    const bool anim_guard_ok = supports_only({
        ids::AnimPlayer::PlayLayerClip,
        ids::AnimPlayer::PlayLayerClipQueued,
        ids::AnimPlayer::StopLayer,
        ids::AnimPlayer::StopLayerAlt});

    const bool scene_dt_ok = supports_only({
        ids::Unclassified::CharacterSceneUpdateScene_Handler,
        ids::CharacterScene::UpdateBones,
        ids::AnimPlayer::Update,
        ids::EaseTarget::UpdateEntries});

    a.poses = actor_ok && anim_guard_ok && scene_dt_ok && supports_only({
        ids::EnginePath::ConstructNormalized,
        ids::StringStorage::Release,
        ids::StringStorage::sEmptyString,
        ids::RefCountedHandle::Release,
        ids::AnimationManager::gInstance,
        ids::AnimationManager::LoadAnimationData,
        ids::AnimPlayRequest::Reset,
        ids::Model::EnsureAnimPlayer,
        ids::LayerNode::GetClipNode,
        ids::ClipNode::Seek});

    a.expressions = actor_ok && anim_guard_ok && scene_dt_ok && supports_only({
        ids::StringStorage::sEmptyString,
        ids::Hash::Bytes32,
        ids::pa::IndexedStringA::Intern,
        ids::AnimPlayRequest::Reset,
        ids::AnimPlayer::SetLayerWeight,
        ids::Model::EnsureAnimPlayer,
        ids::EmotionAnimationSet::Lookup,
        ids::EmotionAnimationSet::sEmptyHandle,
        ids::FaceMask::sSystem});

    a.look_at = actor_ok && supports_only({
        ids::ViewRenderer::sInstance,
        ids::ViewRenderer::CameraPosition,
        ids::PoseModifierLookAt::Update,
        ids::PoseModifierEyeAt::Update});

    a.transform = actor_ok && supports_only({
        ids::pa::ClientTransformSyncActorComponent::SetPendingTransform});

    a.idle_props = actor_ok && supports_only({
        ids::ClientFrameEventModelAttachmentSocket::Process,
        ids::pa::ClientFrameEventPrefab::Slot1,
        ids::Appearance::DetachTransitionProp,
        ids::Appearance::DetachPrefab});

    a.bones = actor_ok && supports_only({
        ids::ViewRenderer::sInstance,
        ids::ViewRenderer::CameraPosition,
        ids::pa::IndexedStringA::sTable,
        ids::CharacterScene::LocalToModel});

    a.cloth = actor_ok && supports_only({
        ids::Cloth::WindFrameUpdate,
        ids::Cloth::SplineStateUpdate,
        ids::Pbd::UpdateAll,
        ids::Pbd::SchedulePasses,
        ids::Pbd::WriteSceneObjParams,
        ids::Pbd::UpdateFrameParams});

    a.world_speed = supports_only({
        ids::FrameTimer::Update_AfterOptionalScale,
        ids::FrameLoop::TimerData,
        ids::FrameTimer::Mode,
        ids::FrameTimer::Scale});

    a.lights = resolve_light_pack_sync_id() != 0u && resolve_light_pack_alt_id() != 0u &&
               supports_only({ids::LightRenderBuffers::AddLight});

    return a;
}

PhotoStatus status() noexcept {
    PhotoStatus s{};
    {
        std::lock_guard<std::mutex> lk(g_rt.pose_mutex);
        s.pose_active = g_rt.pose_requested_active || g_rt.pose_override_active.load(std::memory_order_relaxed);
        std::snprintf(s.clip_path, sizeof(s.clip_path), "%s", g_rt.requested_clip_path.c_str());
        std::snprintf(s.clip_status, sizeof(s.clip_status), "%s", g_rt.last_clip_status.c_str());
        std::snprintf(s.clip_error, sizeof(s.clip_error), "%s", g_rt.last_clip_error.c_str());
        s.expression_idx = g_rt.requested_expr_idx;
        s.yaw_deg = g_rt.want_deg;
        s.offset_x = g_rt.want_right;
        s.offset_z = g_rt.want_fwd;
    }
    s.pose_paused = g_rt.pose_paused.load(std::memory_order_relaxed);
    s.pose_speed = g_rt.pose_speed.load(std::memory_order_relaxed);
    s.pose_time_sec = g_rt.pose_time_sec.load(std::memory_order_relaxed);
    s.pose_duration_sec = g_rt.pose_duration_sec.load(std::memory_order_relaxed);
    if (s.pose_duration_sec > 0.01f) {
        s.scrub_norm = core::clampf(
            std::fmod((std::max)(0.0f, s.pose_time_sec), s.pose_duration_sec) / s.pose_duration_sec, 0.0f, 1.0f);
    } else {
        s.scrub_norm = g_rt.pose_scrub_norm.load(std::memory_order_relaxed);
    }
    s.look_at_mode = g_rt.look_at_mode.load(std::memory_order_relaxed);
    s.look_at_strength = g_rt.look_at_strength.load(std::memory_order_relaxed);
    s.hide_idle_props = g_rt.hide_idle_props.load(std::memory_order_relaxed);
    s.world_frozen = g_rt.world_frozen.load(std::memory_order_relaxed);
    s.world_speed = g_rt.world_speed.load(std::memory_order_relaxed);
    s.cloth_freeze = g_rt.cloth_freeze.load(std::memory_order_relaxed);
    s.cloth_wind_override = g_rt.cloth_wind_override.load(std::memory_order_relaxed);
    s.cloth_wind_dir_deg = g_rt.cloth_wind_dir_deg.load(std::memory_order_relaxed);
    s.cloth_wind_speed = g_rt.cloth_wind_speed.load(std::memory_order_relaxed);
    s.cloth_wind_lift = g_rt.cloth_wind_lift.load(std::memory_order_relaxed);
    s.cloth_gravity_override = g_rt.cloth_gravity_override.load(std::memory_order_relaxed);
    s.cloth_gravity_scale = g_rt.cloth_gravity_scale.load(std::memory_order_relaxed);
    s.anatomical_limits = g_rt.anatomical_limits.load(std::memory_order_relaxed);
    s.lantern_suppressed = g_rt.suppress_lantern_light.load(std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
        s.gizmo_active = g_rt.lua_bones.gizmo_active;
        s.selected_bone = g_rt.lua_bones.selected_slot;
    }
    {
        std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
        for (int i = 0; i < core::kStudioLightCount; ++i) {
            s.light_enabled[i] = g_rt.studio_lights[i].enabled;
        }
    }
    return s;
}

PhotoBonesSnapshot bones() noexcept {
    std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
    return g_rt.bone_world_snap;
}

bool play_pose(std::string_view clip_path,
               bool has_speed, float speed,
               bool has_paused, bool paused,
               std::string& error) {
    if (!is_valid_clip_path(clip_path)) {
        error = "clip_path must be a normalized character/motion/*.paa path";
        return false;
    }
    if (!ensure_poses_feature(error)) return false;

    std::lock_guard<std::mutex> lk(g_rt.pose_mutex);
    g_rt.requested_clip_path.assign(clip_path);
    g_rt.pose_requested_active = true;
    g_rt.pose_play_requested = true;
    g_rt.pose_stop_requested = false;
    if (has_speed) g_rt.pose_speed.store(core::clampf(speed, 0.0f, 2.0f), std::memory_order_release);
    if (has_paused) g_rt.pose_paused.store(paused, std::memory_order_release);
    g_rt.pose_scrub_pending.store(false, std::memory_order_release);
    g_rt.pose_clock_last_qpc.store(0, std::memory_order_release);
    return true;
}

bool stop_pose(std::string& error) {
    if (!ensure_poses_feature(error)) return false;
    std::lock_guard<std::mutex> lk(g_rt.pose_mutex);
    g_rt.pose_requested_active = false;
    g_rt.pose_play_requested = false;
    g_rt.pose_stop_requested = true;
    return true;
}

bool set_pose_control(bool has_paused, bool paused,
                      bool has_speed, float speed,
                      bool has_scrub, float scrub_norm,
                      std::string& error) {
    if (!ensure_poses_feature(error)) return false;
    if (has_speed) g_rt.pose_speed.store(core::clampf(speed, 0.0f, 2.0f), std::memory_order_release);
    if (has_paused) {
        g_rt.pose_paused.store(paused, std::memory_order_release);
        if (!paused) g_rt.pose_clock_last_qpc.store(0, std::memory_order_release);
    }
    if (has_scrub) {
        const float n = core::clampf(scrub_norm, 0.0f, 1.0f);
        g_rt.pose_scrub_norm.store(n, std::memory_order_release);
        g_rt.pose_scrub_pending.store(true, std::memory_order_release);
    }
    return true;
}

bool set_expression(int32_t expr_idx, std::string& error) {
    if (expr_idx < 0 || expr_idx >= core::kEmotionCount) {
        error = "expression index out of range";
        return false;
    }
    if (!ensure_expressions_feature(error)) return false;
    std::lock_guard<std::mutex> lk(g_rt.pose_mutex);
    g_rt.requested_expr_idx = expr_idx;
    g_rt.expr_apply_requested = true;
    return true;
}

bool set_look_at(int32_t mode, bool has_strength, float strength, std::string& error) {
    if (mode < 0 || mode >= core::kLookCount) {
        error = "look_at mode must be 0..3";
        return false;
    }
    if (!ensure_lookat_feature(error)) return false;
    g_rt.look_at_mode.store(mode, std::memory_order_release);
    if (has_strength) g_rt.look_at_strength.store(core::clampf(strength, 0.0f, 1.0f), std::memory_order_release);
    return true;
}

void maybe_release_move_base_locked() noexcept {
    if (g_rt.have_base && !g_rt.dirty_turn && !g_rt.dirty_move &&
        std::fabs(g_rt.want_deg) < 1e-4f &&
        std::fabs(g_rt.want_right) < 1e-4f &&
        std::fabs(g_rt.want_fwd) < 1e-4f) {
        g_rt.have_base = false;
        g_rt.base_m = nullptr;
    }
}

bool set_character_transform(bool has_yaw, float yaw_deg,
                             bool has_ox, float offset_x,
                             bool has_oz, float offset_z,
                             bool reset_transform,
                             std::string& error) {
    if (!ensure_transform_feature(error)) return false;
    std::lock_guard<std::mutex> lk(g_rt.pose_mutex);
    if (reset_transform) {
        g_rt.want_deg = 0.0f;
        g_rt.want_right = 0.0f;
        g_rt.want_fwd = 0.0f;
        g_rt.dirty_turn = true;
        g_rt.dirty_move = true;
        (void)flush_turn_seh();
        (void)flush_move_seh();
        g_rt.have_base = false;
        g_rt.base_m = nullptr;
        return true;
    }
    if (has_yaw) {
        const float ny = core::clampf(yaw_deg, -180.0f, 180.0f);
        if (!g_rt.have_base || std::fabs(ny - g_rt.want_deg) > 1e-4f) {
            g_rt.want_deg = ny;
            g_rt.dirty_turn = true;
            (void)flush_turn_seh();
        }
    }
    if (has_ox || has_oz) {
        const float nox = has_ox ? core::clampf(offset_x, -4.0f, 4.0f) : g_rt.want_right;
        const float noz = has_oz ? core::clampf(offset_z, -4.0f, 4.0f) : g_rt.want_fwd;
        if (!g_rt.have_base || std::fabs(nox - g_rt.want_right) > 1e-4f || std::fabs(noz - g_rt.want_fwd) > 1e-4f) {
            g_rt.want_right = nox;
            g_rt.want_fwd = noz;
            g_rt.dirty_move = true;
            (void)flush_move_seh();
        }
    }
    maybe_release_move_base_locked();
    return true;
}

bool set_idle_props(bool has_hide, bool hide, bool clear_now, std::string& error) {
    if (!ensure_idle_props_feature(error)) return false;
    if (has_hide) {
        const bool prev = g_rt.hide_idle_props.exchange(hide, std::memory_order_release);
        if (!prev && hide) g_rt.clear_props_requested.store(true, std::memory_order_release);
    }
    if (clear_now) {
        g_rt.clear_props_requested.store(true, std::memory_order_release);
    }
    return true;
}

bool set_bone_gizmo(const PhotoBoneGizmoUpdate& upd, std::string& error) {
    if (!ensure_bones_feature(error)) return false;
    std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
    if (upd.has_visible) g_rt.lua_bones.gizmo_active = upd.visible;
    if (upd.has_selected_bone) {
        g_rt.lua_bones.selected_slot = core::clampi(upd.selected_bone, 0, core::kBoneCount - 1);
    }
    if (upd.has_anatomical_limits) {
        g_rt.lua_bones.anatomical_limits = upd.anatomical_limits;
        g_rt.anatomical_limits.store(upd.anatomical_limits, std::memory_order_release);
    }
    if (upd.has_bone_pyr) {
        const int slot = core::clampi(upd.pyr_bone, 0, core::kBoneCount - 1);
        g_rt.lua_bones.pyr_deg[slot][0] = core::clampf(upd.pitch_deg, -180.0f, 180.0f);
        g_rt.lua_bones.pyr_deg[slot][1] = core::clampf(upd.yaw_deg, -180.0f, 180.0f);
        g_rt.lua_bones.pyr_deg[slot][2] = core::clampf(upd.roll_deg, -180.0f, 180.0f);
    }
    if (upd.bone_pyr_mask != 0) {
        for (int slot = 0; slot < core::kBoneCount; ++slot) {
            if ((upd.bone_pyr_mask & (1u << slot)) == 0) continue;
            g_rt.lua_bones.pyr_deg[slot][0] = core::clampf(upd.bone_pyr[slot][0], -180.0f, 180.0f);
            g_rt.lua_bones.pyr_deg[slot][1] = core::clampf(upd.bone_pyr[slot][1], -180.0f, 180.0f);
            g_rt.lua_bones.pyr_deg[slot][2] = core::clampf(upd.bone_pyr[slot][2], -180.0f, 180.0f);
        }
    }
    if (upd.has_root_offset) {
        g_rt.lua_bones.root_off[0] = core::clampf(upd.root_x, -1.5f, 1.5f);
        g_rt.lua_bones.root_off[1] = core::clampf(upd.root_y, -1.5f, 1.5f);
        g_rt.lua_bones.root_off[2] = core::clampf(upd.root_z, -1.5f, 1.5f);
    }
    const bool any_ov = g_rt.lua_bones.has_any_override();
    g_rt.bones_any_override.store(any_ov, std::memory_order_release);
    g_rt.gizmo_active.store(g_rt.lua_bones.gizmo_active || any_ov, std::memory_order_release);
    if (upd.has_visible && upd.visible && g_rt.hide_idle_props.load(std::memory_order_relaxed)) {
        g_rt.clear_props_requested.store(true, std::memory_order_release);
    }
    return true;
}

bool clear_bones(std::string& error) {
    if (!ensure_bones_feature(error)) return false;
    std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
    g_rt.lua_bones.clear_overrides();
    g_rt.bones_any_override.store(false, std::memory_order_release);
    g_rt.gizmo_active.store(g_rt.lua_bones.gizmo_active, std::memory_order_release);
    return true;
}

bool set_ik_target(int32_t chain, float x, float y, float z, std::string& error) {
    if (chain < 0 || chain >= core::kIkChainCount) {
        error = "IK chain must be 0..4";
        return false;
    }
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
        error = "IK target coordinates must be finite";
        return false;
    }
    if (!ensure_bones_feature(error)) return false;
    std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
    g_rt.lua_bones.ik[chain].active = true;
    g_rt.lua_bones.ik[chain].world_pos = {x, y, z};
    const bool any_ov = g_rt.lua_bones.has_any_override();
    g_rt.bones_any_override.store(any_ov, std::memory_order_release);
    g_rt.gizmo_active.store(g_rt.lua_bones.gizmo_active || any_ov, std::memory_order_release);
    return true;
}

bool clear_ik(int32_t chain, std::string& error) {
    if (chain >= core::kIkChainCount) {
        error = "IK chain must be 0..4 or -1 for all";
        return false;
    }
    if (!ensure_bones_feature(error)) return false;
    std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
    if (chain < 0) {
        for (int c = 0; c < core::kIkChainCount; ++c) g_rt.lua_bones.ik[c] = {};
    } else {
        g_rt.lua_bones.ik[chain] = {};
    }
    const bool any_ov = g_rt.lua_bones.has_any_override();
    g_rt.bones_any_override.store(any_ov, std::memory_order_release);
    g_rt.gizmo_active.store(g_rt.lua_bones.gizmo_active || any_ov, std::memory_order_release);
    return true;
}

bool set_cloth(const PhotoClothUpdate& upd, std::string& error) {
    if (!ensure_cloth_feature(error)) return false;
    if (upd.has_freeze) g_rt.cloth_freeze.store(upd.freeze, std::memory_order_release);
    if (upd.has_wind) {
        g_rt.cloth_wind_override.store(upd.wind_override, std::memory_order_release);
        g_rt.cloth_wind_dir_deg.store(core::clampf(upd.wind_dir_deg, -360.0f, 360.0f), std::memory_order_release);
        g_rt.cloth_wind_speed.store(core::clampf(upd.wind_speed, 0.0f, 50.0f), std::memory_order_release);
        g_rt.cloth_wind_lift.store(core::clampf(upd.wind_lift, -20.0f, 20.0f), std::memory_order_release);
    }
    if (upd.has_gravity) {
        g_rt.cloth_gravity_override.store(upd.gravity_override, std::memory_order_release);
        g_rt.cloth_gravity_scale.store(core::clampf(upd.gravity_scale, -5.0f, 5.0f), std::memory_order_release);
    }
    if (upd.reset_cloth) {
        g_rt.cloth_reset_frames.store(8, std::memory_order_release);
    }
    return true;
}

bool reset_cloth(std::string& error) {
    if (!ensure_cloth_feature(error)) return false;
    g_rt.cloth_freeze.store(false, std::memory_order_release);
    g_rt.cloth_wind_override.store(false, std::memory_order_release);
    g_rt.cloth_gravity_override.store(false, std::memory_order_release);
    g_rt.cloth_gravity_scale.store(1.0f, std::memory_order_release);
    clear_cloth_overrides_on_reset_seh();
    g_rt.cloth_reset_frames.store(8, std::memory_order_release);
    return true;
}

bool set_world_speed(bool active, float speed, bool frozen, std::string& error) {
    if (!ensure_world_speed_feature(error)) return false;
    const float clamped = core::clampf(speed, 0.0f, 3.0f);
    g_rt.world_frozen.store(active && frozen, std::memory_order_release);
    g_rt.world_speed.store(active ? clamped : 1.0f, std::memory_order_release);
    const bool ov = active && (frozen || std::fabs(clamped - 1.0f) >= 0.005f);
    g_rt.world_speed_override.store(ov, std::memory_order_release);
    if (!ov) restore_world_speed_on_reset_seh();
    return true;
}

float world_speed_override() noexcept {
    if (g_rt.world_frozen.load(std::memory_order_acquire)) return 0.0f;
    return g_rt.world_speed_override.load(std::memory_order_acquire) ? g_rt.world_speed.load(std::memory_order_acquire) : 1.0f;
}

void set_world_speed_gate(bool (*gate)(float speed) noexcept) noexcept {
    g_rt.world_speed_gate.store(gate, std::memory_order_release);
}

bool set_light(int32_t slot, const core::StudioLightState& state, std::string& error) {
    if (slot < 0 || slot >= core::kStudioLightCount) {
        error = "light slot must be 0..2";
        return false;
    }
    if (!ensure_lights_feature(error)) return false;
    bool any_enabled = false;
    {
        std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
        g_rt.studio_lights[slot] = state;
        for (int i = 0; i < core::kStudioLightCount; ++i) {
            if (g_rt.studio_lights[i].enabled) any_enabled = true;
        }
    }
    g_rt.studio_lights_any_enabled.store(any_enabled, std::memory_order_release);
    return true;
}

bool spawn_script_light(uint64_t owner, const script_lights::Spec& spec, uint64_t& id, std::string& error) {
    if (!ensure_lights_feature(error)) return false;
    std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
    switch (g_rt.script_lights.add(owner, spec, light_clock(), id)) {
    case script_lights::Pool::Add::ScriptFull: error = "this script already has 8 lights"; return false;
    case script_lights::Pool::Add::Full: error = "all 24 script lights are in use"; return false;
    case script_lights::Pool::Add::Ok: break;
    }
    g_rt.script_lights_any.store(true, std::memory_order_release);
    return true;
}

bool change_script_light(uint64_t owner, uint64_t id, const script_lights::Change& change) {
    std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
    return g_rt.script_lights.change(owner, id, change, light_clock());
}

bool stop_script_light(uint64_t owner, uint64_t id, float fade) {
    std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
    return g_rt.script_lights.stop(owner, id, fade, light_clock());
}

bool script_light_alive(uint64_t owner, uint64_t id) {
    std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
    return g_rt.script_lights.alive(owner, id, light_clock());
}

uint32_t stop_script_lights(uint64_t owner, float fade) {
    std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
    return g_rt.script_lights.stop_owner(owner, fade, light_clock());
}

void clear_script_lights() noexcept {
    std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
    g_rt.script_lights.clear();
    g_rt.script_lights_any.store(false, std::memory_order_release);
}

bool set_lantern_suppressed(bool suppressed, std::string& error) {
    if (!ensure_lights_feature(error)) return false;
    g_rt.suppress_lantern_light.store(suppressed, std::memory_order_release);
    return true;
}

void tick_frame() noexcept {
    if (g_rt.shutting_down.load(std::memory_order_acquire)) return;
    if (!g_rt.any_feature_armed.load(std::memory_order_relaxed)) return;

    const float dt = sample_qpc_delta_sec(g_rt.frame_qpc_prev);
    if (dt > 0.0f) {
        g_rt.wall_dt.store(core::clampf(dt, 1e-4f, 0.05f), std::memory_order_relaxed);
    }

    const int crf = g_rt.cloth_reset_frames.load(std::memory_order_relaxed);
    if (crf > 0) g_rt.cloth_reset_frames.fetch_sub(1, std::memory_order_relaxed);

    if (g_rt.actor_offsets_ready) {
        refresh_kliff_cache_seh();
    }

    if (g_rt.suppress_lantern_light.load(std::memory_order_acquire) &&
        !g_rt.kliff_waist_valid.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lk(g_rt.waist_mutex);
        write_waist_pos_from_actor_seh();
    }

    if (g_rt.clear_props_requested.exchange(false, std::memory_order_acq_rel) && g_rt.idle_props_ready) {
        clear_kliff_idle_props_seh();
    }

    {
        std::lock_guard<std::mutex> lk(g_rt.pose_mutex);
        process_native_pose_frame_locked();
        process_native_expression_frame_locked();
        (void)flush_turn_seh();
        (void)flush_move_seh();
        maybe_release_move_base_locked();
    }
}

void reset_overrides(bool restore_live_actor) noexcept {
    if (!g_rt.any_feature_armed.load(std::memory_order_acquire)) return;

    {
        std::lock_guard<std::mutex> lk(g_rt.pose_mutex);
        if (restore_live_actor && (g_rt.pose_requested_active || g_rt.pose_override_active.load(std::memory_order_relaxed))) {
            g_rt.pose_requested_active = false;
            g_rt.pose_play_requested = false;
            g_rt.pose_stop_requested = false;
            stop_native_pose_layer_locked(0.2f);
        } else {
            g_rt.pose_override_active.store(false, std::memory_order_release);
            g_rt.pose_requested_active = false;
            g_rt.pose_play_requested = false;
            g_rt.pose_stop_requested = false;
            g_rt.pose_paused.store(false, std::memory_order_release);
            g_rt.pose_scrub_pending.store(false, std::memory_order_release);
            g_rt.pose_clock_sec.store(0.0f, std::memory_order_release);
            g_rt.pose_clock_valid.store(false, std::memory_order_release);
            g_rt.pose_clock_last_qpc.store(0, std::memory_order_release);
            g_rt.pose_apply_pending.store(false, std::memory_order_release);
            g_rt.pose_time_sec.store(0.0f, std::memory_order_relaxed);
            g_rt.pose_duration_sec.store(0.0f, std::memory_order_relaxed);
            g_rt.scrub_sample_frames.store(0, std::memory_order_relaxed);
            g_rt.pose_pending_path.clear();
            g_rt.pose_loaded_path.clear();
            g_rt.pose_pending_elapsed_sec = 0.0f;
            g_rt.pose_fallback_restore_pending = false;
            g_rt.pose_fallback_elapsed_sec = 0.0f;
            g_rt.requested_clip_path.clear();
            release_handle_seh(g_rt.pose_pending_handle);
            release_handle_seh(g_rt.pose_active_handle);
            release_handle_seh(g_rt.pose_restore_handle);
            g_rt.last_clip_status = "idle";
            g_rt.last_clip_error.clear();
        }
        g_rt.pose_speed.store(1.0f, std::memory_order_release);

        if (restore_live_actor && (g_rt.expr_override_active.load(std::memory_order_relaxed) || g_rt.requested_expr_idx != 0)) {
            stop_face_layer_on_players_locked(core::face_layer_stop_fade_sec(
                g_rt.pose_override_active.load(std::memory_order_relaxed),
                g_rt.pose_paused.load(std::memory_order_relaxed),
                g_rt.world_frozen.load(std::memory_order_relaxed),
                0.2f));
        } else {
            g_rt.expr_override_active.store(false, std::memory_order_release);
            g_rt.expr_pending_anim_data = nullptr;
            g_rt.expr_pending_frames = 0;
        }
        g_rt.requested_expr_idx = 0;
        g_rt.applied_expr_idx = 0;
        g_rt.expr_apply_requested = false;

        if (restore_live_actor && g_rt.transform_ready && g_rt.have_base) {
            g_rt.want_deg = 0.0f;
            g_rt.want_right = 0.0f;
            g_rt.want_fwd = 0.0f;
            g_rt.dirty_turn = true;
            g_rt.dirty_move = true;
            (void)flush_turn_seh();
            (void)flush_move_seh();
        }
        g_rt.have_base = false;
        g_rt.base_m = nullptr;
        g_rt.dirty_turn = false;
        g_rt.dirty_move = false;
        g_rt.want_deg = 0.0f;
        g_rt.want_right = 0.0f;
        g_rt.want_fwd = 0.0f;
        g_rt.pose_fallback_restore_pending = false;
        g_rt.pose_fallback_elapsed_sec = 0.0f;
        release_handle_seh(g_rt.pose_fallback_idle_handle);
    }

    g_rt.look_at_mode.store(0, std::memory_order_release);
    g_rt.look_at_strength.store(1.0f, std::memory_order_release);
    g_rt.hide_idle_props.store(core::kDefaultHideIdleProps, std::memory_order_release);
    g_rt.clear_props_requested.store(false, std::memory_order_release);

    g_rt.world_speed_override.store(false, std::memory_order_release);
    g_rt.world_frozen.store(false, std::memory_order_release);
    g_rt.world_speed.store(1.0f, std::memory_order_release);
    restore_world_speed_on_reset_seh();

    g_rt.cloth_freeze.store(false, std::memory_order_release);
    g_rt.cloth_gravity_override.store(false, std::memory_order_release);
    g_rt.cloth_gravity_scale.store(1.0f, std::memory_order_release);
    g_rt.cloth_wind_override.store(false, std::memory_order_release);
    g_rt.cloth_wind_dir_deg.store(90.0f, std::memory_order_release);
    g_rt.cloth_wind_speed.store(8.0f, std::memory_order_release);
    g_rt.cloth_wind_lift.store(0.0f, std::memory_order_release);
    g_rt.cloth_reset_frames.store(0, std::memory_order_release);
    clear_cloth_overrides_on_reset_seh();

    {
        std::lock_guard<std::mutex> lk(g_rt.lights_mutex);
        for (int i = 0; i < core::kStudioLightCount; ++i) g_rt.studio_lights[i] = core::StudioLightState{};
    }
    g_rt.studio_lights_any_enabled.store(false, std::memory_order_release);
    g_rt.suppress_lantern_light.store(false, std::memory_order_release);
    g_rt.kliff_waist_valid.store(false, std::memory_order_release);

    {
        std::lock_guard<std::mutex> lk(g_rt.bones_mutex);
        g_rt.lua_bones = core::BonesState{};
        g_rt.resolved_bones = ResolvedBonesCache{};
        g_rt.bone_world_snap = PhotoBonesSnapshot{};
        g_rt.look_calib.has_smoothed_dir = false;
    }
    g_rt.gizmo_active.store(false, std::memory_order_release);
    g_rt.bones_any_override.store(false, std::memory_order_release);
    g_rt.anatomical_limits.store(true, std::memory_order_release);

    g_rt.kliff_actor.store(nullptr, std::memory_order_relaxed);
    g_rt.kliff_body_model.store(nullptr, std::memory_order_relaxed);
    g_rt.kliff_body_ap.store(nullptr, std::memory_order_relaxed);
    g_rt.kliff_cloth_state.store(nullptr, std::memory_order_relaxed);
    g_rt.kliff_cloth_ctrl.store(nullptr, std::memory_order_relaxed);
    g_rt.kliff_pbd_model.store(nullptr, std::memory_order_relaxed);
    g_rt.kliff_pbd_owner.store(nullptr, std::memory_order_relaxed);
}

void shutdown() noexcept {
    g_rt.shutting_down.store(true, std::memory_order_release);
    reset_overrides(false);
    clear_script_lights();

    SrwExclusiveGuard lk(g_rt.init_lock);
    g_rt.hook_light_pack_alt.reset();
    g_rt.hook_light_pack_sync.reset();
    g_rt.hook_world_speed.reset();
    g_rt.hook_pbd_frame_params.reset();
    g_rt.hook_pbd_write_params.reset();
    g_rt.hook_pbd_schedule_passes.reset();
    g_rt.hook_pbd_update_all.reset();
    g_rt.hook_spline_state.reset();
    g_rt.hook_wind_frame.reset();
    g_rt.hook_local_to_model.reset();
    g_rt.hook_attach_prefab.reset();
    g_rt.hook_attach_socket.reset();
    g_rt.hook_eyeat_update.reset();
    g_rt.hook_lookat_update.reset();
    g_rt.hook_ap_pre_update.reset();
    g_rt.hook_ap_update.reset();
    g_rt.hook_update_bones.reset();
    g_rt.hook_update_scene.reset();
    g_rt.hook_stop_alt.reset();
    g_rt.hook_stop_layer.reset();
    g_rt.hook_play_queued.reset();
    g_rt.hook_play_clip.reset();

    {
        std::lock_guard<std::mutex> pk(g_rt.pose_mutex);
        release_handle_seh(g_rt.pose_pending_handle);
        release_handle_seh(g_rt.pose_active_handle);
        release_handle_seh(g_rt.pose_restore_handle);
        release_handle_seh(g_rt.pose_fallback_idle_handle);
    }
    g_rt.any_feature_armed.store(false, std::memory_order_release);
    g_rt.poses_ready = false;
    g_rt.expr_ready = false;
    g_rt.lookat_ready = false;
    g_rt.transform_ready = false;
    g_rt.idle_props_ready = false;
    g_rt.bones_ready = false;
    g_rt.cloth_ready = false;
    g_rt.world_speed_ready = false;
    g_rt.lights_ready = false;
    g_rt.anim_guard_ready = false;
    g_rt.scene_dt_ready = false;
}

#else

PhotoAvailability availability() noexcept { return {}; }
PhotoStatus status() noexcept { return {}; }
PhotoBonesSnapshot bones() noexcept { return {}; }
bool play_pose(std::string_view, bool, float, bool, bool, std::string& error) {
    error = "CDAL hooks unavailable";
    return false;
}
bool stop_pose(std::string& error) { error = "CDAL hooks unavailable"; return false; }
bool set_pose_control(bool, bool, bool, float, bool, float, std::string& error) {
    error = "CDAL hooks unavailable";
    return false;
}
bool set_expression(int32_t, std::string& error) { error = "CDAL hooks unavailable"; return false; }
bool set_look_at(int32_t, bool, float, std::string& error) { error = "CDAL hooks unavailable"; return false; }
bool set_character_transform(bool, float, bool, float, bool, float, bool, std::string& error) {
    error = "CDAL hooks unavailable";
    return false;
}
bool set_idle_props(bool, bool, bool, std::string& error) { error = "CDAL hooks unavailable"; return false; }
bool set_bone_gizmo(const PhotoBoneGizmoUpdate&, std::string& error) {
    error = "CDAL hooks unavailable";
    return false;
}
bool clear_bones(std::string& error) { error = "CDAL hooks unavailable"; return false; }
bool set_ik_target(int32_t, float, float, float, std::string& error) {
    error = "CDAL hooks unavailable";
    return false;
}
bool clear_ik(int32_t, std::string& error) { error = "CDAL hooks unavailable"; return false; }
bool set_cloth(const PhotoClothUpdate&, std::string& error) { error = "CDAL hooks unavailable"; return false; }
bool reset_cloth(std::string& error) { error = "CDAL hooks unavailable"; return false; }
bool set_world_speed(bool, float, bool, std::string& error) { error = "CDAL hooks unavailable"; return false; }
float world_speed_override() noexcept { return 1.0f; }
void set_world_speed_gate(bool (*)(float) noexcept) noexcept {}
bool set_light(int32_t, const photo_pose_core::StudioLightState&, std::string& error) {
    error = "CDAL hooks unavailable";
    return false;
}
bool set_lantern_suppressed(bool, std::string& error) { error = "CDAL hooks unavailable"; return false; }
bool spawn_script_light(uint64_t, const script_lights::Spec&, uint64_t&, std::string& error) {
    error = "CDAL hooks unavailable";
    return false;
}
bool change_script_light(uint64_t, uint64_t, const script_lights::Change&) { return false; }
bool stop_script_light(uint64_t, uint64_t, float) { return false; }
bool script_light_alive(uint64_t, uint64_t) { return false; }
uint32_t stop_script_lights(uint64_t, float) { return 0; }
void clear_script_lights() noexcept {}
void tick_frame() noexcept {}
void reset_overrides(bool) noexcept {}
void shutdown() noexcept {}

#endif
}  // namespace bsx::lua::photo_pose_runtime
