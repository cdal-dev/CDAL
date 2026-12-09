/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef CDAL_SHARED
#define CDAL_SHARED
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cdal/cdal.hpp>
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>

#include <bsx/bsx.h>
#include <bsx/hotkeys.h>
#include <bsx/locale.h>
#include <bsx/ui.h>
#include <bsx/lua_service.h>
#include <bsx/world.h>

#include "photo-pose-bridge-ids.hpp"
#include "photo_pose_core.h"
#include "photo_pose_service.h"

#if __has_include("faps_api.h")
#include "faps_api.h"
#define PHOTO_POSE_HAS_FAPS_SDK 1
#else
#define PHOTO_POSE_HAS_FAPS_SDK 0
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

namespace ids = cdal::ids;
namespace pack_ids = cdal::packs::photo_pose_bridge;

constexpr const char* kOwner = "PhotoPoseBridge";
const cdal::hooks::Options kHookOpts{kOwner, 0};

const bsx_interface* g_bsx = nullptr;
const bsx_overlay_ui_service_v1* g_ui = nullptr;
const bsx_lua_ui_service_v5* g_lua_ui = nullptr;
std::vector<bsx_lua_ui_panel_v5> g_lua_ui_panels(BSX_LUA_UI_V5_MAX_PANELS);
const bsx_lua_bus_service_v1* g_lua_bus = nullptr;
uint64_t g_lua_bus_sub = 0;
bool g_lua_bus_active = false;
const bsx_locale_service_v1* g_locale = nullptr;
const pb4::BridgeStrings* g_strings = &pb4::kBridgeStrings[0];
uint64_t g_locale_rev = 0;
const bsx_hotkeys_service_v1* g_hotkeys = nullptr;
const bsx_world_service_v1* g_world_svc = nullptr;

cdal::Pack g_pack;
cdal::Feature g_feat_menu{kOwner, "Native Photo Menu"};
cdal::Feature g_feat_move{kOwner, "Character Turn and Move"};
cdal::Feature g_feat_poses{kOwner, "Native Poses"};
cdal::Feature g_feat_expr{kOwner, "Native Expressions"};
cdal::Feature g_feat_lookat{kOwner, "Native LookAt"};
cdal::Feature g_feat_probe{kOwner, "Photo Mode dt=0 Telemetry"};
cdal::Feature g_feat_idle_props{kOwner, "Idle Prop Suppression"};
cdal::Feature g_feat_bones{kOwner, "Skeleton Bone Posing"};
cdal::Feature g_feat_world_speed{kOwner, "World Speed and Freeze"};
cdal::Feature g_feat_cloth{kOwner, "Wind and Cloth Physics"};
cdal::Feature g_feat_studio_lights{kOwner, "Studio Lights"};

// Config snapshot from PhotoPoseBridge.dll.ini.
bool g_cfg_enabled = true;
int g_cfg_key_prev = 'Q';
int g_cfg_key_next = 'E';
bool g_cfg_native_poses = true;
bool g_cfg_native_expr = true;
bool g_cfg_native_lookat = true;
bool g_cfg_probe_ticks = true;
bool g_cfg_sync_enabled = true;
bool g_cfg_faps_adapter = false;
std::string g_cfg_sync_folder = "photo_studio_pose";

std::atomic<bool> g_unloading{false};
std::atomic<unsigned long> g_frame_thread_id{0};
std::recursive_mutex g_state_mutex;

// CDAL shared function hooks for UIGamePlayControlPhotoMode.
cdal::hooks::FunctionHook<pg::OpenFn> g_hook_open;
cdal::hooks::FunctionHook<pg::OpenFn> g_hook_close;
cdal::hooks::FunctionHook<pg::HandlerFn> g_hook_handler;
cdal::hooks::FunctionHook<pg::SliderFn> g_hook_slider;
cdal::hooks::FunctionHook<pg::ValueFn> g_hook_value;
cdal::hooks::FunctionHook<pg::RowFn> g_hook_row;

// Phase 2 native animation, dt == 0 / freeze-frame, and Look-At hooks.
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
using WindFrameUpdateFn = void (*)(void* wind_frame, float dt, uint8_t flag, void* arg4, void* arg5);
using ClothSplineStateUpdateFn = void (*)(void* cloth_state, float dt);
using PbdUpdateAllFn = void (*)(void* model, float dt, float lod_scale, const float* cam_pos, const float* wind_vec3);
using PbdSchedulePassesFn = void (*)(void* a1, void* child_model, void* a3, void* a4, uint8_t a5);
using PbdWriteSceneObjParamsFn = void (*)(void* a1, void* model, uint8_t a3);
using PbdUpdateFrameParamsFn = void (*)(void* scene_pbd, float game_dt, float unscaled_dt);

cdal::hooks::FunctionHook<PlayLayerClipFn> g_hook_play_clip;
cdal::hooks::FunctionHook<PlayLayerClipQueuedFn> g_hook_play_queued;
cdal::hooks::FunctionHook<StopLayerFn> g_hook_stop_layer;
cdal::hooks::FunctionHook<StopLayerAltFn> g_hook_stop_alt;
cdal::hooks::FunctionHook<UpdateSceneFn> g_hook_update_scene;
cdal::hooks::FunctionHook<UpdateBonesFn> g_hook_update_bones;
cdal::hooks::FunctionHook<AnimPlayerUpdateFn> g_hook_ap_update;
cdal::hooks::FunctionHook<AnimPlayerPreUpdateFn> g_hook_ap_pre_update;
cdal::hooks::FunctionHook<PoseModifierUpdateFn> g_hook_lookat_update;
cdal::hooks::FunctionHook<PoseModifierUpdateFn> g_hook_eyeat_update;
cdal::hooks::FunctionHook<FrameEventProcessFn> g_hook_attach_socket;
cdal::hooks::FunctionHook<FrameEventProcessFn> g_hook_attach_prefab;
cdal::hooks::FunctionHook<LocalToModelFn> g_hook_local_to_model;
cdal::hooks::FunctionHook<WindFrameUpdateFn> g_hook_wind_frame;
cdal::hooks::FunctionHook<ClothSplineStateUpdateFn> g_hook_spline_state;
cdal::hooks::FunctionHook<PbdUpdateAllFn> g_hook_pbd_update_all;
cdal::hooks::FunctionHook<PbdSchedulePassesFn> g_hook_pbd_schedule_passes;
cdal::hooks::FunctionHook<PbdWriteSceneObjParamsFn> g_hook_pbd_write_params;
cdal::hooks::FunctionHook<PbdUpdateFrameParamsFn> g_hook_pbd_frame_params;

bool g_anim_hooks_installed = false;
bool g_scene_hooks_installed = false;

// Read-only dt == 0 telemetry MidHooks, FrameTimer MidHook, and Studio Lights MidHooks.
cdal::hooks::MidHook g_probe_game_update;
cdal::hooks::MidHook g_probe_field_tick;
cdal::hooks::MidHook g_probe_pose_upload;
cdal::hooks::MidHook g_hook_world_speed;
cdal::hooks::MidHook g_hook_light_pack_sync;
cdal::hooks::MidHook g_hook_light_pack_alt;

using AddLightFn = void (*)(void* mgr, const void* entry_b8, const float* ref_pos);
AddLightFn g_fn_add_light = nullptr;

// Telemetry counters.
std::atomic<bool> g_photo_active{false};
std::atomic<bool> g_last_game_dt_zero{false};
std::atomic<uint64_t> g_game_update_total{0};
std::atomic<uint64_t> g_game_update_dt_zero{0};
std::atomic<uint64_t> g_field_time_total{0};
std::atomic<uint64_t> g_field_time_dt_zero{0};
std::atomic<uint64_t> g_pose_upload_total{0};
std::atomic<uint64_t> g_pose_upload_dt_zero{0};
std::atomic<float> g_last_game_dt{0.0f};
std::atomic<float> g_last_field_dt{0.0f};

// Native pose / expression / look-at runtime state.
std::atomic<bool> g_pose_override_active{false};
std::atomic<bool> g_expr_override_active{false};
std::atomic<bool> g_pose_paused{false};
std::atomic<int> g_look_at_mode{0};
std::atomic<float> g_look_at_strength{1.0f};
std::atomic<float> g_pose_speed{1.0f};
std::atomic<float> g_pose_scrub_norm{0.0f};
std::atomic<bool> g_pose_scrub_pending{false};
std::atomic<int> g_scrub_sample_frames{0};
std::atomic<float> g_pose_time_sec{0.0f};
std::atomic<float> g_pose_duration_sec{0.0f};
std::atomic<float> g_pose_clock_sec{0.0f};
std::atomic<bool> g_pose_clock_valid{false};
std::atomic<int64_t> g_pose_clock_last_qpc{0};
std::atomic<bool> g_pose_apply_pending{false};
std::atomic<bool> g_hide_idle_props{false};
std::atomic<bool> g_clear_props_requested{false};
std::atomic<uint32_t> g_blocked_prop_log_count{0};
std::atomic<bool> g_gizmo_active{false};
std::atomic<bool> g_bones_any_override{false};
std::atomic<bool> g_scrub_sync_dirty{false};
std::atomic<bool> g_pose_scrub_pinned{false};
std::atomic<float> g_pose_scrub_pinned_norm{0.0f};
std::atomic<bool> g_scrub_diag_logged_pose{false};
std::atomic<bool> g_scrub_drift_logged_pose{false};
std::atomic<bool> g_pose_layer_diag_logged{false};
std::atomic<uint64_t> g_pose_wall_pre_frame{0};
std::atomic<uint64_t> g_pose_wall_upd_frame{0};
std::atomic<bool> g_anatomical_limits{true};
std::atomic<float> g_wall_dt{1.0f / 60.0f};
std::atomic<bool> g_lookat_seen{false};
std::atomic<bool> g_eyeat_seen{false};

// World Speed & World Freeze runtime state (Phase 5).
std::atomic<bool> g_world_speed_override{false};
std::atomic<float> g_world_speed{1.0f};
std::atomic<bool> g_world_frozen{false};
std::atomic<bool> g_world_speed_was_active{false};
std::atomic<uint8_t*> g_last_timer_data{nullptr};
size_t g_off_timer_data = 0;
size_t g_off_timer_mode = 0;
size_t g_off_timer_scale = 0;

// Wind & Cloth Physics runtime state (Phase 5).
std::atomic<bool> g_cloth_freeze{false};
std::atomic<bool> g_cloth_gravity_override{false};
std::atomic<float> g_cloth_gravity_scale{1.0f};
std::atomic<bool> g_cloth_wind_override{false};
std::atomic<float> g_cloth_wind_dir_deg{0.0f};
std::atomic<float> g_cloth_wind_speed{0.0f};
std::atomic<float> g_cloth_wind_lift{0.0f};
std::atomic<int> g_cloth_reset_frames{0};
std::atomic<bool> g_cloth_gravity_was_active{false};

std::atomic<void*> g_kliff_actor{nullptr};
std::atomic<void*> g_kliff_body_model{nullptr};
std::atomic<void*> g_kliff_body_ap{nullptr};
std::atomic<void*> g_kliff_cloth_state{nullptr};
std::atomic<void*> g_kliff_cloth_ctrl{nullptr};
std::atomic<void*> g_kliff_pbd_model{nullptr};
std::atomic<void*> g_kliff_pbd_owner{nullptr};

thread_local bool t_in_own_anim_call = false;

// Stock localized row label lookup.
using LookupFn = void* (*)(void* table, uintptr_t id);
using TextFn = const char* (*)(void* obj, uintptr_t zero);
void** g_loc_table_ptr = nullptr;
LookupFn g_loc_lookup = nullptr;
void** g_loc_fallback = nullptr;
const uint16_t* g_label_ids = nullptr;
long g_label_faults = 0;

// Actor/world/camera offsets and native helpers resolved via CDAL IDs + pack.
uint8_t** g_world_instance_ptr = nullptr;
size_t g_off_actor_mgr = 0;
size_t g_off_ctrl_actor = 0;
size_t g_off_components = 0;
size_t g_off_char_ctrl = 0;
size_t g_off_transform_sync = 0;

uint8_t** g_view_renderer_ptr = nullptr;
size_t g_off_camera_pos = 0;

struct StringStorage {
    void* rec;
};

struct RefHandle {
    void* ptr;
};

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
using NodeTypeVirtualFn = uint8_t (*)(void* node);
using SortedPairLookupFn = int32_t (*)(void* sorted_table, uint32_t hash32);

void*** g_anim_mgr_global = nullptr;
void* g_empty_string_sentinel = nullptr;
void** g_emotion_empty_handle = nullptr;
const uint32_t* g_face_mask_system = nullptr;
void** g_indexed_string_table_ptr = nullptr;

ConstructNormalizedFn g_fn_construct_normalized = nullptr;
StringReleaseFn g_fn_string_release = nullptr;
RefReleaseFn g_fn_ref_release = nullptr;
HashBytes32Fn g_fn_hash_bytes32 = nullptr;
LoadAnimationDataFn g_fn_load_anim_data = nullptr;
ReqResetFn g_fn_req_reset = nullptr;
EnsureAnimPlayerFn g_fn_ensure_anim_player = nullptr;
SetLayerWeightFn g_fn_set_layer_weight = nullptr;
EmotionLookupFn g_fn_emotion_lookup = nullptr;
SetPendingRotationFn g_set_pending_rotation = nullptr;
IndexedInternFn g_fn_indexed_intern = nullptr;
DetachTransitionPropFn g_fn_detach_transition_prop = nullptr;
DetachPrefabFn g_fn_detach_prefab = nullptr;
LayerGetClipNodeFn g_fn_layer_get_clip_node = nullptr;
ClipNodeSeekFn g_fn_clip_seek = nullptr;
SortedPairLookupFn g_fn_sorted_pair_lookup = nullptr;

// Cached native pose loading state (accessed on FRAME thread).
RefHandle g_pose_pending_handle{nullptr};
RefHandle g_pose_active_handle{nullptr};
std::string g_pose_pending_path;
std::string g_pose_loaded_path;
float g_pose_pending_elapsed_sec = 0.0f;
bool g_pose_diag_wait_logged = false;
bool g_pose_play_requested = false;
bool g_pose_stop_requested = false;
bool g_expr_apply_requested = false;
int g_requested_expr_idx = 0;
int g_applied_expr_idx = -1;
void* g_expr_pending_anim_data = nullptr;
int g_expr_pending_frames = 0;
int g_last_sel_cat = 0;
int g_last_sel_pose = 0;

// Wall-clock timer for dt == 0 override.
LARGE_INTEGER g_qpc_freq{};
LARGE_INTEGER g_qpc_prev{};
bool g_qpc_init = false;

// Movement pending-slot offsets verified on 1.0.0.3850.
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

float g_want_deg = 0.0f;
float g_base_yaw = 0.0f;
float g_want_right = 0.0f;
float g_want_fwd = 0.0f;
uint8_t g_base_pos[16] = {};
bool g_dirty_turn = false;
bool g_dirty_move = false;
bool g_have_base = false;
uint8_t* g_base_m = nullptr;
long g_turn_logs = 0;
long g_turn_refusals = 0;
long g_turn_writes = 0;
long g_move_logs = 0;
long g_move_writes = 0;
long g_edge_refusals = 0;

// Hotkey tokens.
uint64_t g_hotkey_prev = 0;
uint64_t g_hotkey_next = 0;

// Overlay panel and widget IDs (22 widgets <= BSX_OVERLAY_UI_MAX_WIDGETS 32).
uint64_t g_panel_id = 0;
uint64_t g_w_status = 0;
uint64_t g_w_xform = 0;
uint64_t g_w_cat = 0;
uint64_t g_w_pose_text = 0;
uint64_t g_w_prev_pose = 0;
uint64_t g_w_next_pose = 0;
uint64_t g_w_stop_pose = 0;
uint64_t g_w_freeze = 0;
uint64_t g_w_expr = 0;
uint64_t g_w_look = 0;
uint64_t g_w_yaw = 0;
uint64_t g_w_right = 0;
uint64_t g_w_fwd = 0;
uint64_t g_w_reset = 0;
uint64_t g_w_page = 0;
uint64_t g_w_probe_tick = 0;
uint64_t g_w_probe_pose = 0;
uint64_t g_w_native_status = 0;

// Bidirectional data/ INI file sync state (zero Lua reload).
struct SyncSnapshot {
    int cat = 0;
    int pose = 0;
    int expr = 0;
    int look = 0;
    float yaw = 0.0f;
    float ox = 0.0f;
    float oz = 0.0f;
    float pose_time_sec = 0.0f;
    float pose_duration_sec = 0.0f;
    int photo_active = 0;
    int bridge_ready = 0;
    int pose_active = 0;
    int pose_paused = 0;
    int world_speed_ready = 0;
    int cloth_ready = 0;
    uint32_t pose_stop_seq = 0;
    uint64_t ack_lua_seq = 0;
    uint64_t bridge_event_seq = 0;
    std::string ack_session_id;
    std::string clip_path;
    std::string last_clip_status;
    std::string last_clip_error;
    bool valid = false;
};

SyncSnapshot g_last_pushed{};
bool g_sync_dirty = false;
bool g_applying_from_lua = false;
bool g_cpp_event_pending = false;
bool g_sync_paths_ready = false;
std::wstring g_sync_data_dir;
std::wstring g_lua_to_bridge_path;
std::wstring g_bridge_to_lua_path;
std::wstring g_bridge_to_lua_tmp_path;
std::wstring g_lua_bones_path;
std::wstring g_bridge_bones_path;
std::wstring g_bridge_bones_tmp_path;
FILETIME g_last_lua_mtime{};
DWORD g_last_lua_size_lo = 0;
DWORD g_last_lua_size_hi = 0;
bool g_have_lua_file_stat = false;
FILETIME g_last_bones_mtime{};
DWORD g_last_bones_size_lo = 0;
DWORD g_last_bones_size_hi = 0;
bool g_have_bones_file_stat = false;
uint64_t g_ack_lua_seq = 0;
std::string g_last_lua_session_id;
uint64_t g_bridge_event_seq = 0;
uint32_t g_last_lua_stop_seq = 0;
uint32_t g_last_clear_props_seq = 0;
uint32_t g_last_scrub_seq = 0;
uint32_t g_last_cloth_reset_seq = 0;
uint32_t g_last_ram_pose_seq = 0;
uint64_t g_last_bones_parsed_seq = 0;
bool g_have_bones_parsed_seq = false;
uint64_t g_frame_count = 0;
uint64_t g_last_push_frame = 0;
uint64_t g_last_bones_push_frame = 0;
bool g_logged_gizmo_on = false;
bool g_logged_bones_written = false;
std::string g_active_clip_override;
std::string g_last_clip_status = "idle";
std::string g_last_clip_error;

// Phase 4 LookAt calibration + 19-bone posing/gizmo state (g_bones_mutex protects POD state across threads).
struct ResolvedBonesCache {
    const void* skeleton = nullptr;
    int32_t slot_bone_idx[pb4::kBoneSlotCount] = {
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1
    };
    int32_t spine1_idx = -1;
    int32_t neck_idx = -1;
    int32_t head_idx = -1;
    uint32_t resolved_count = 0;
    int sample_count = 0;
    char sample_names[6][48]{};
    bool logged_once = false;
};

std::atomic<const char*> g_local_to_model_fail_reason{nullptr};
bool g_local_to_model_fail_logged = false;

std::mutex g_studio_lights_mutex;
pb4::StudioLightState g_studio_lights[pb4::kStudioLightCount]{};
std::atomic<bool> g_studio_lights_any_enabled{false};
std::atomic<bool> g_studio_lights_logged_once{false};
std::atomic<bool> g_suppress_lantern_light{false};
std::atomic<bool> g_suppress_lantern_logged_once{false};
std::mutex g_kliff_waist_mutex;
pb4::Vec3 g_kliff_waist_pos{0.0f, 0.0f, 0.0f};
std::atomic<bool> g_kliff_waist_valid{false};

void reset_studio_lights_state() {
    {
        std::lock_guard<std::mutex> lk(g_studio_lights_mutex);
        for (int i = 0; i < pb4::kStudioLightCount; ++i) {
            g_studio_lights[i] = pb4::StudioLightState{};
        }
    }
    g_studio_lights_any_enabled.store(false, std::memory_order_release);
    g_suppress_lantern_light.store(false, std::memory_order_release);
}

struct BoneWorldSnapshot {
    uint32_t resolved_count = 0;
    int selected_slot = 4;
    pb4::Vec3 positions[pb4::kBoneSlotCount]{};
    pb4::Vec3 sel_x{1.0f, 0.0f, 0.0f};
    pb4::Vec3 sel_y{0.0f, 1.0f, 0.0f};
    pb4::Vec3 sel_z{0.0f, 0.0f, 1.0f};
    uint64_t seq = 0;
    bool valid = false;
};

struct LookAtCalibration {
    pb4::Vec3 head_local_fwd{0.0f, 0.0f, -1.0f};
    pb4::Vec3 head_local_up{0.0f, 1.0f, 0.0f};
    pb4::Vec3 spine1_local_fwd{0.0f, 0.0f, -1.0f};
    pb4::Vec3 spine1_local_up{0.0f, 1.0f, 0.0f};
    pb4::Vec3 smoothed_world_dir{0.0f, 0.0f, 0.0f};
    bool has_smoothed_dir = false;
    bool captured_from_mod = false;
};

std::mutex g_bones_mutex;
pb4::LuaBonesState g_lua_bones{};
ResolvedBonesCache g_resolved_bones{};
BoneWorldSnapshot g_bone_world_snap{};
pb4::BoneWorldData g_last_bones_pushed_data{};
bool g_have_bones_pushed_data = false;
uint64_t g_last_bones_written_seq = 0;
LookAtCalibration g_look_calib{};

// Optional dynamic FAPS.asi state.
using FapsGetApiFn = const void* (*)(int version);
bool g_faps_probed = false;
bool g_faps_available = false;
bool g_faps_playing = false;
const void* g_faps_api = nullptr;

long g_note_lines = 0;
constexpr long kMaxNoteLines = 600;

void log_msg(bsx_log_level level, const char* fmt, ...) {
    if (!g_bsx || !g_bsx->log || !g_bsx->self) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = '\0';
    g_bsx->log(g_bsx->self, level, buf);
}

void set_status(const char* text) {
    if (g_bsx && g_bsx->set_status && g_bsx->self) {
        g_bsx->set_status(g_bsx->self, text);
    }
}

void copy_cstr(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    std::snprintf(dst, cap, "%s", src);
}

bool safe_read_vptr(const void* obj, uintptr_t* out_vptr) {
    if (!obj || !out_vptr) return false;
    __try {
        *out_vptr = *reinterpret_cast<const uintptr_t*>(obj);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

void core_note(const char* what, long a, long b, long c) {
    if (g_note_lines >= kMaxNoteLines) return;
    if (++g_note_lines == kMaxNoteLines) {
        log_msg(BSX_LOG_INFO, "note limit reached: suppressing further verbose menu notes");
        return;
    }
    if (std::strcmp(what, "open") == 0) {
        log_msg(BSX_LOG_INFO, "open #%ld: list count %ld, visible %ld, thread %ld", pg::g.opens, a, b, c);
    } else if (std::strcmp(what, "close") == 0) {
        log_msg(BSX_LOG_INFO,
                "close: selects=%ld turns=%ld moves=%ld | dt=0 probe: Game=%llu/%llu Field=%llu/%llu Pose1906=%llu/%llu | lookAtSeen=%d eyeAtSeen=%d",
                pg::g.selects, pg::g.turns, pg::g.moves,
                static_cast<unsigned long long>(g_game_update_total.load()),
                static_cast<unsigned long long>(g_game_update_dt_zero.load()),
                static_cast<unsigned long long>(g_field_time_total.load()),
                static_cast<unsigned long long>(g_field_time_dt_zero.load()),
                static_cast<unsigned long long>(g_pose_upload_total.load()),
                static_cast<unsigned long long>(g_pose_upload_dt_zero.load()),
                g_lookat_seen.load() ? 1 : 0,
                g_eyeat_seen.load() ? 1 : 0);
    } else if (std::strcmp(what, "page") == 0) {
        log_msg(BSX_LOG_INFO, "page -> %ld (%s), list count %ld", a, a ? "Pose" : "Camera", b);
    } else if (std::strcmp(what, "select") == 0) {
        log_msg(BSX_LOG_DEBUG, "select row=%ld val=%ld extra=%ld", a, b, c);
    } else if (std::strcmp(what, "key-other-thread") == 0) {
        log_msg(BSX_LOG_WARN, "page key arrived on thread %ld, photo screen runs on thread %ld: ignored", a, b);
    }
}

unsigned long current_thread_id() {
    return ::GetCurrentThreadId();
}

const char* stock_label_lookup(uint32_t row) {
    if (row >= pg::kStockRows || !g_loc_table_ptr || !g_loc_lookup || !g_label_ids) return nullptr;
    __try {
        void* table = *g_loc_table_ptr;
        if (!table) return nullptr;
        void* entry = g_loc_lookup(table, g_label_ids[row]);
        if (!entry && g_loc_fallback) entry = *g_loc_fallback;
        void* obj = entry ? *reinterpret_cast<void**>(reinterpret_cast<char*>(entry) + 0x10) : nullptr;
        if (!obj) return nullptr;
        auto* vt = *reinterpret_cast<void***>(obj);
        if (!vt || !vt[1]) return nullptr;
        return reinterpret_cast<TextFn>(vt[1])(obj, 0);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        if (++g_label_faults == 1) {
            log_msg(BSX_LOG_WARN, "stock label lookup faulted; Camera page focus marker disabled");
        }
        return nullptr;
    }
}

// ---- Controlled actor / Model* / AnimPlayer* / Camera helpers ----

uint8_t* get_controlled_actor_raw() {
    if (!g_world_instance_ptr) return nullptr;
    __try {
        uint8_t* world = *g_world_instance_ptr;
        if (!world) return nullptr;
        uint8_t* mgr = *reinterpret_cast<uint8_t**>(world + g_off_actor_mgr);
        if (!mgr) return nullptr;
        return *reinterpret_cast<uint8_t**>(mgr + g_off_ctrl_actor);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return nullptr;
    }
}

bool get_kliff_anim_chain(void** out_ctrl, void** out_body_model, void** out_body_ap, bool ensure_ap) {
    if (out_ctrl) *out_ctrl = nullptr;
    if (out_body_model) *out_body_model = nullptr;
    if (out_body_ap) *out_body_ap = nullptr;
    uint8_t* actor = get_controlled_actor_raw();
    if (!actor) return false;
    __try {
        uint8_t* blk = *reinterpret_cast<uint8_t**>(actor + g_off_components);
        if (!blk) return false;
        uint8_t* ctrl = *reinterpret_cast<uint8_t**>(blk + g_off_char_ctrl);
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
        if ((!body_ap || *(body_ap + 0x15) == 1) && ensure_ap && g_fn_ensure_anim_player) {
            g_fn_ensure_anim_player(body_model);
            body_ap = *reinterpret_cast<uint8_t**>(body_model + 0x210);
        }
        if (body_ap && *(body_ap + 0x15) != 1 && out_body_ap) {
            *out_body_ap = body_ap;
        }
        g_kliff_actor.store(actor, std::memory_order_relaxed);
        g_kliff_body_model.store(body_model, std::memory_order_relaxed);
        g_kliff_body_ap.store((body_ap && *(body_ap + 0x15) != 1) ? body_ap : nullptr, std::memory_order_relaxed);
        uint8_t* cloth_ctrl = aux ? *reinterpret_cast<uint8_t**>(aux + 0xB8) : *reinterpret_cast<uint8_t**>(v + 0xE0);
        uint8_t* cloth_state = cloth_ctrl ? *reinterpret_cast<uint8_t**>(cloth_ctrl + 0x28) : nullptr;
        g_kliff_cloth_ctrl.store(cloth_ctrl, std::memory_order_relaxed);
        g_kliff_cloth_state.store(cloth_state, std::memory_order_relaxed);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

void refresh_kliff_cache() {
    void* ctrl = nullptr;
    void* body_model = nullptr;
    void* body_ap = nullptr;
    if (!get_kliff_anim_chain(&ctrl, &body_model, &body_ap, false)) {
        g_kliff_actor.store(nullptr, std::memory_order_relaxed);
        g_kliff_body_model.store(nullptr, std::memory_order_relaxed);
        g_kliff_body_ap.store(nullptr, std::memory_order_relaxed);
        g_kliff_cloth_ctrl.store(nullptr, std::memory_order_relaxed);
        g_kliff_cloth_state.store(nullptr, std::memory_order_relaxed);
    }
}

bool is_kliff_model(void* model) {
    if (!model) return false;
    if (model == g_kliff_body_model.load(std::memory_order_relaxed)) return true;
    void* actor = g_kliff_actor.load(std::memory_order_relaxed);
    if (!actor) return false;
    __try {
        auto* m = static_cast<const uint8_t*>(model);
        auto* h = *reinterpret_cast<const uint8_t* const*>(m + 0xA8);
        if (!h) return false;
        const uint8_t idx = *(h + 0x28);
        if (idx >= 2) return false;
        void* owner = *reinterpret_cast<void* const*>(h + 0x18 + static_cast<size_t>(idx) * 8);
        return owner == actor;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

bool is_kliff_anim_player(void* ap) {
    if (!ap) return false;
    void* body_ap = g_kliff_body_ap.load(std::memory_order_relaxed);
    if (!body_ap) return false;
    if (ap == body_ap) return true;
    __try {
        auto* bap = static_cast<const uint8_t*>(body_ap);
        void* const* children = *reinterpret_cast<void* const* const*>(bap + 0x228);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(bap + 0x230);
        if (!children || count == 0 || count > 64) return false;
        for (uint32_t i = 0; i < count; ++i) {
            if (children[i] == ap) return true;
        }
        return false;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

bool read_camera_world_pos(float out_pos[3]) {
    if (!g_view_renderer_ptr || g_off_camera_pos == 0) return false;
    __try {
        uint8_t* vr = *g_view_renderer_ptr;
        if (!vr) return false;
        const auto* pos = reinterpret_cast<const float*>(vr + g_off_camera_pos);
        const float x = pos[0];
        const float y = pos[1];
        const float z = pos[2];
        if (x != x || y != y || z != z) return false;
        out_pos[0] = x;
        out_pos[1] = y;
        out_pos[2] = z;
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// ---- Native .paa pose loading, playback, ActionChart guard, dt == 0 ----

void push_sync_to_lua(bool force);
void refresh_overlay_widgets();

bool is_valid_clip_path(const std::string& path) {
    if (path.empty() || path.size() >= 240) return false;
    if (path.rfind("character/motion/", 0) != 0) return false;
    if (path.size() < 4 || path.compare(path.size() - 4, 4, ".paa") != 0) return false;
    if (path.find("..") != std::string::npos) return false;
    if (path.find('\\') != std::string::npos) return false;
    for (unsigned char ch : path) {
        if (ch < 0x20 || ch > 0x7E) return false;
    }
    return true;
}

const char* effective_clip_path() {
    if (!g_active_clip_override.empty()) return g_active_clip_override.c_str();
    return pg::CurrentPose().clip_path;
}

enum class AnimLoadState {
    Pending,
    Ready,
    Failed
};

struct AnimStateDiag {
    int8_t idx = -1;
    uint8_t state = 0;
    float duration = -1.0f;
    uint32_t tracks = 0;
    uint32_t payload_bytes = 0;
};

AnimLoadState check_anim_data_state(const void* anim_data, AnimStateDiag* out_diag = nullptr, bool wait_for_full_lod = false) {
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
        if (state == 3 || state != 2) {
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
        if (duration < 0.0f || tracks == nullptr || !pb4::is_valid_anim_track_payload(track_count, payload_bytes)) {
            return AnimLoadState::Failed;
        }
        if (wait_for_full_lod && idx == 1) {
            const uint8_t state0 = *(p + 0xA8 + 0);
            if (state0 == 0 || state0 == 1) {
                return AnimLoadState::Pending;
            }
        }
        return AnimLoadState::Ready;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        if (out_diag) *out_diag = diag;
        return AnimLoadState::Failed;
    }
}

void* get_animation_manager() {
    if (!g_anim_mgr_global) return nullptr;
    __try {
        void** root = *g_anim_mgr_global;
        if (!root) return nullptr;
        auto* sub = reinterpret_cast<uint8_t*>(root[0x18 / 8]);
        if (!sub) return nullptr;
        return *reinterpret_cast<void**>(sub + 0x1018);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return nullptr;
    }
}

void release_handle_safe(RefHandle& h) {
    if (!h.ptr) return;
    if (g_fn_ref_release) {
        __try {
            g_fn_ref_release(&h);
        } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
            h.ptr = nullptr;
        }
    } else {
        h.ptr = nullptr;
    }
}

void init_anim_request(uint8_t req[0xA0], uint8_t layer_idx, void* anim_data, float fade_in, bool loop) {
    std::memset(req, 0, 0xA0);
    *reinterpret_cast<void**>(req + 0x08) = g_empty_string_sentinel;
    g_fn_req_reset(req);
    req[0x00] = layer_idx;
    *reinterpret_cast<void**>(req + 0x18) = anim_data;
    *reinterpret_cast<float*>(req + 0x28) = 1.0f;
    *reinterpret_cast<float*>(req + 0x2C) = 0.0f;
    req[0x41] = loop ? 1 : 0;
    *reinterpret_cast<float*>(req + 0x58) = fade_in;
    req[0x6E] = 0;
    *reinterpret_cast<float*>(req + 0x74) = fade_in;
}

bool load_anim_data_seh(void* anim_mgr, RefHandle* out, const char* path) {
    StringStorage norm{g_empty_string_sentinel};
    __try {
        g_fn_construct_normalized(&norm, path, 0);
        g_fn_load_anim_data(anim_mgr, out, &norm, 0, 0, 0);
        g_fn_string_release(&norm);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        out->ptr = nullptr;
        return false;
    }
}

void call_stop_layer_seh(void* ap, int8_t layer, float fade_out, uint8_t prop) {
    const bool prev = t_in_own_anim_call;
    t_in_own_anim_call = true;
    __try {
        (void)g_hook_stop_layer.original()(ap, layer, fade_out, prop);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
    t_in_own_anim_call = prev;
}

int32_t call_play_clip_seh(void* ap, uint8_t req[0xA0], uint8_t prop) {
    int32_t token = -1;
    const bool prev = t_in_own_anim_call;
    t_in_own_anim_call = true;
    __try {
        token = g_hook_play_clip.original()(ap, req, prop);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        token = -1;
    }
    t_in_own_anim_call = prev;
    return token;
}

int32_t apply_face_layer_seh(void* body_ap, uint8_t req[0xA0]) {
    int32_t token = -1;
    const bool prev = t_in_own_anim_call;
    t_in_own_anim_call = true;
    __try {
        token = g_hook_play_clip.original()(body_ap, req, 1);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        token = -1;
    }
    t_in_own_anim_call = prev;
    return token;
}

void stop_face_layer_seh(void* body_ap, float fade_out) {
    const bool prev = t_in_own_anim_call;
    t_in_own_anim_call = true;
    __try {
        (void)g_hook_stop_layer.original()(body_ap, 5, fade_out, 1);
        (void)g_hook_stop_layer.original()(body_ap, 6, fade_out, 1);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
    t_in_own_anim_call = prev;
}

uint32_t read_face_mask_id_seh() {
    uint32_t id = 0;
    __try {
        if (g_face_mask_system) {
            id = *g_face_mask_system;
        }
        if (id == 0 && g_fn_indexed_intern) {
            g_fn_indexed_intern(&id, "FaceMask_System", 0, 0);
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        id = 0;
    }
    return id;
}

bool detach_kliff_transition_prop_seh() {
    if (!g_fn_detach_transition_prop || g_off_components == 0 || g_off_char_ctrl == 0) return false;
    uint8_t* actor = get_controlled_actor_raw();
    if (!actor) return false;
    __try {
        uint8_t* blk = *reinterpret_cast<uint8_t**>(actor + g_off_components);
        if (!blk) return false;
        uint8_t* ctrl = *reinterpret_cast<uint8_t**>(blk + g_off_char_ctrl);
        void* equip_comp = *reinterpret_cast<void**>(blk + 0x38);
        uint8_t* comp_e8 = ctrl ? *reinterpret_cast<uint8_t**>(ctrl + 0xE8) : nullptr;
        uint8_t* comp_88 = comp_e8 ? *reinterpret_cast<uint8_t**>(comp_e8 + 0x88) : nullptr;
        uint8_t* prop = comp_88 ? *reinterpret_cast<uint8_t**>(comp_88 + 0x220) : nullptr;
        if (!equip_comp || !prop || *(prop + 0x15) == 1) return false;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(prop + 0x2C);
        if (count == 0) return false;
        g_fn_detach_transition_prop(equip_comp, 0.0f);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

int detach_kliff_prefab_props_seh() {
    if (!g_fn_detach_prefab || g_off_components == 0 || g_off_char_ctrl == 0) return 0;
    uint8_t* actor = get_controlled_actor_raw();
    if (!actor) return 0;
    __try {
        uint8_t* blk = *reinterpret_cast<uint8_t**>(actor + g_off_components);
        if (!blk) return 0;
        uint8_t* ctrl = *reinterpret_cast<uint8_t**>(blk + g_off_char_ctrl);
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
            if (idx >= static_cast<int>(cur_count)) {
                idx = static_cast<int>(cur_count) - 1;
            }
            uint8_t* entry = arr + static_cast<size_t>(idx) * 0x30;
            void* str_handle = *reinterpret_cast<void**>(entry + 0x18);
            const char* path = str_handle ? *reinterpret_cast<const char* const*>(str_handle) : nullptr;
            if (path && pb4::is_idle_prop_prefab_path(path)) {
                uint32_t sock1 = *reinterpret_cast<const uint32_t*>(entry + 0x20);
                uint32_t sock2 = *reinterpret_cast<const uint32_t*>(entry + 0x24);
                g_fn_detach_prefab(ctrl_e8, &str_handle, &sock1, &sock2);
                ++detached;
            }
            --idx;
            ++guard;
        }
        return detached;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return 0;
    }
}

void clear_kliff_idle_props(const char* reason) {
    const bool tr = detach_kliff_transition_prop_seh();
    const int pf = detach_kliff_prefab_props_seh();
    if (tr || pf > 0) {
        log_msg(BSX_LOG_INFO, "cleared Kliff idle props (%s): transition=%d prefabs=%d",
                reason ? reason : "", tr ? 1 : 0, pf);
    }
}

void mark_ap_and_children_dirty_seh(void* body_ap);

void stop_native_pose_layer(float fade_out) {
    g_pose_override_active.store(false, std::memory_order_release);
    g_pose_paused.store(false, std::memory_order_release);
    g_pose_scrub_pending.store(false, std::memory_order_release);
    g_pose_scrub_pinned.store(false, std::memory_order_release);
    g_pose_wall_pre_frame.store(0, std::memory_order_relaxed);
    g_pose_wall_upd_frame.store(0, std::memory_order_relaxed);
    g_pose_clock_sec.store(0.0f, std::memory_order_release);
    g_pose_clock_valid.store(false, std::memory_order_release);
    g_pose_clock_last_qpc.store(0, std::memory_order_release);
    g_pose_apply_pending.store(false, std::memory_order_release);
    g_pose_time_sec.store(0.0f, std::memory_order_relaxed);
    g_pose_duration_sec.store(0.0f, std::memory_order_relaxed);
    g_scrub_sample_frames.store(0, std::memory_order_relaxed);
    g_pose_play_requested = false;
    g_pose_pending_path.clear();
    g_pose_loaded_path.clear();
    g_pose_pending_elapsed_sec = 0.0f;
    g_pose_diag_wait_logged = false;
    release_handle_safe(g_pose_pending_handle);

    void* ctrl = nullptr;
    void* body_model = nullptr;
    void* body_ap = nullptr;
    if (!get_kliff_anim_chain(&ctrl, &body_model, &body_ap, false) || !body_ap) {
        release_handle_safe(g_pose_active_handle);
        g_last_clip_status = "stopped";
        g_last_clip_error.clear();
        if (!g_unloading.load(std::memory_order_acquire)) push_sync_to_lua(false);
        return;
    }
    if (g_hook_stop_layer) {
        call_stop_layer_seh(body_ap, 1, fade_out, 1);
        mark_ap_and_children_dirty_seh(body_ap);
    }
    release_handle_safe(g_pose_active_handle);
    g_last_clip_status = "stopped";
    g_last_clip_error.clear();
    if (!g_unloading.load(std::memory_order_acquire)) push_sync_to_lua(false);
}

void play_ready_pose_handle(void* body_ap, void* anim_data, const AnimStateDiag& diag) {
    if (!body_ap || !anim_data || !g_hook_play_clip || !g_fn_req_reset || !g_empty_string_sentinel) return;

    if (g_hook_stop_layer) {
        for (int8_t lyr : {int8_t{0}, int8_t{2}, int8_t{3}, int8_t{4}}) {
            call_stop_layer_seh(body_ap, lyr, 0.0f, 1);
        }
    }
    alignas(16) uint8_t req[0xA0];
    init_anim_request(req, 1, anim_data, 0.0f, true);
    g_pose_scrub_pending.store(false, std::memory_order_release);
    g_pose_scrub_pinned.store(false, std::memory_order_release);
    g_scrub_diag_logged_pose.store(false, std::memory_order_release);
    g_scrub_drift_logged_pose.store(false, std::memory_order_release);
    const bool was_override = g_pose_override_active.exchange(true, std::memory_order_release);
    if (!was_override) {
        g_pose_layer_diag_logged.store(false, std::memory_order_release);
        if (g_hide_idle_props.load(std::memory_order_relaxed) && g_feat_idle_props.is_on()) {
            clear_kliff_idle_props("pose start");
        }
    }
    const int32_t token = call_play_clip_seh(body_ap, req, 1);
    *reinterpret_cast<void**>(req + 0x18) = nullptr;
    if (token < 0) {
        g_pose_override_active.store(false, std::memory_order_release);
        pg::g.poseActive = false;
        g_last_clip_status = "failed";
        g_last_clip_error = "PlayLayerClip rejected clip";
        log_msg(BSX_LOG_WARN, "PlayLayerClip returned %d for %s", token, g_pose_loaded_path.c_str());
    } else {
        mark_ap_and_children_dirty_seh(body_ap);
        g_last_clip_status = "playing";
        g_last_clip_error.clear();
        g_pose_duration_sec.store(diag.duration, std::memory_order_relaxed);
        g_pose_clock_sec.store(0.0f, std::memory_order_release);
        g_pose_clock_valid.store(true, std::memory_order_release);
        g_pose_clock_last_qpc.store(0, std::memory_order_release);
        g_pose_apply_pending.store(true, std::memory_order_release);
        g_pose_time_sec.store(0.0f, std::memory_order_relaxed);
        g_scrub_sample_frames.store(2, std::memory_order_release);
        log_msg(BSX_LOG_INFO, "playing native pose token=%d layer=1 idx=%d dur=%.2fs tracks=%u clip=%s",
                token, static_cast<int>(diag.idx), diag.duration, diag.tracks, g_pose_loaded_path.c_str());
    }
    push_sync_to_lua(false);
    refresh_overlay_widgets();
}

void fail_pose_load(const char* clip, const char* err_text) {
    log_msg(BSX_LOG_WARN, "pose load failed (%s): %s", err_text, clip ? clip : "");
    release_handle_safe(g_pose_pending_handle);
    g_pose_pending_path.clear();
    g_pose_pending_elapsed_sec = 0.0f;
    g_pose_diag_wait_logged = false;
    g_pose_play_requested = false;
    pg::g.poseActive = false;
    g_pose_override_active.store(false, std::memory_order_release);
    g_last_clip_status = "failed";
    g_last_clip_error = err_text ? err_text : "clip load failed";
    push_sync_to_lua(false);
    refresh_overlay_widgets();
}

void process_native_pose_frame() {
    if (!g_feat_poses.is_on()) return;

    if (g_pose_stop_requested) {
        g_pose_stop_requested = false;
        stop_native_pose_layer(0.2f);
        return;
    }

    if (!pg::g.poseActive) {
        if (g_pose_override_active.load(std::memory_order_relaxed)) {
            stop_native_pose_layer(0.2f);
        }
        return;
    }

    const char* clip_path = effective_clip_path();
    if (!clip_path || !clip_path[0]) return;

    if (g_pose_play_requested || g_pose_loaded_path != clip_path) {
        AnimStateDiag cached_diag{};
        if (g_pose_loaded_path == clip_path && g_pose_active_handle.ptr &&
            check_anim_data_state(g_pose_active_handle.ptr, &cached_diag) == AnimLoadState::Ready) {
            void* ctrl = nullptr;
            void* body_model = nullptr;
            void* body_ap = nullptr;
            if (get_kliff_anim_chain(&ctrl, &body_model, &body_ap, true) && body_ap) {
                play_ready_pose_handle(body_ap, g_pose_active_handle.ptr, cached_diag);
                g_pose_play_requested = false;
                g_pose_diag_wait_logged = false;
            } else if (!g_pose_diag_wait_logged) {
                g_pose_diag_wait_logged = true;
                log_msg(BSX_LOG_INFO, "pose ready but waiting for Kliff anim chain: %s", clip_path);
            }
            return;
        }

        if (g_pose_pending_path != clip_path || !g_pose_pending_handle.ptr) {
            void* anim_mgr = get_animation_manager();
            if (!anim_mgr || !g_fn_construct_normalized || !g_fn_load_anim_data ||
                !g_fn_string_release || !g_empty_string_sentinel) {
                if (!g_pose_diag_wait_logged) {
                    g_pose_diag_wait_logged = true;
                    log_msg(BSX_LOG_INFO, "waiting for AnimationManager to start pose: %s", clip_path);
                }
                return;
            }
            release_handle_safe(g_pose_pending_handle);
            g_pose_pending_path = clip_path;
            g_pose_pending_elapsed_sec = 0.0f;
            g_pose_diag_wait_logged = false;
            g_last_clip_status = "loading";
            g_last_clip_error.clear();
            push_sync_to_lua(false);

            if (!load_anim_data_seh(anim_mgr, &g_pose_pending_handle, clip_path)) {
                fail_pose_load(clip_path, "LoadAnimationData faulted");
                return;
            }
            if (!g_pose_pending_handle.ptr) {
                fail_pose_load(clip_path, "LoadAnimationData returned null");
                return;
            }
        }
    }

    if (g_pose_pending_handle.ptr) {
        g_pose_pending_elapsed_sec += g_wall_dt.load(std::memory_order_relaxed);
        AnimStateDiag diag{};
        const bool wait_lod0 = pb4::pose_load_wait_lod0(g_pose_pending_elapsed_sec);
        const AnimLoadState load_state = check_anim_data_state(g_pose_pending_handle.ptr, &diag, wait_lod0);
        if (load_state == AnimLoadState::Ready) {
            void* ctrl = nullptr;
            void* body_model = nullptr;
            void* body_ap = nullptr;
            if (get_kliff_anim_chain(&ctrl, &body_model, &body_ap, true) && body_ap) {
                release_handle_safe(g_pose_active_handle);
                g_pose_active_handle.ptr = g_pose_pending_handle.ptr;
                g_pose_pending_handle.ptr = nullptr;
                g_pose_loaded_path = g_pose_pending_path;
                g_pose_pending_path.clear();
                g_pose_pending_elapsed_sec = 0.0f;
                g_pose_diag_wait_logged = false;
                g_pose_play_requested = false;
                play_ready_pose_handle(body_ap, g_pose_active_handle.ptr, diag);
            } else if (!g_pose_diag_wait_logged) {
                g_pose_diag_wait_logged = true;
                log_msg(BSX_LOG_INFO, "pose ready but waiting for Kliff anim chain: %s", g_pose_pending_path.c_str());
            }
        } else if (load_state == AnimLoadState::Failed) {
            const std::string failed_path = g_pose_pending_path;
            char reason[160];
            std::snprintf(reason, sizeof(reason),
                          "clip missing/invalid (idx=%d state=%u dur=%.2f tracks=%u)",
                          static_cast<int>(diag.idx), static_cast<unsigned>(diag.state),
                          diag.duration, diag.tracks);
            fail_pose_load(failed_path.c_str(), reason);
        } else if (pb4::pose_load_timed_out(g_pose_pending_elapsed_sec)) {
            const std::string failed_path = g_pose_pending_path;
            char reason[160];
            std::snprintf(reason, sizeof(reason),
                          "clip load timed out after %.1fs (idx=%d state=%u dur=%.2f tracks=%u)",
                          pb4::kPoseLoadTimeoutSec, static_cast<int>(diag.idx), static_cast<unsigned>(diag.state),
                          diag.duration, diag.tracks);
            fail_pose_load(failed_path.c_str(), reason);
        }
    }
}

int32_t apply_face_layer_on_players(void* body_ap, void* anim_data, uint32_t face_mask_id) {
    if (!body_ap || !anim_data || !g_hook_play_clip || !g_fn_req_reset || !g_empty_string_sentinel) return -1;
    alignas(16) uint8_t req[0xA0];
    init_anim_request(req, 5, anim_data, 0.15f, true);
    if (face_mask_id != 0) {
        *reinterpret_cast<uint32_t*>(req + 0x68) = face_mask_id;
    }
    const int32_t token = apply_face_layer_seh(body_ap, req);
    *reinterpret_cast<void**>(req + 0x18) = nullptr;
    return token;
}

void stop_face_layer_on_players(float fade_out) {
    g_expr_override_active.store(false, std::memory_order_release);
    g_expr_pending_anim_data = nullptr;
    g_expr_pending_frames = 0;
    void* ctrl = nullptr;
    void* body_model = nullptr;
    void* body_ap = nullptr;
    if (!get_kliff_anim_chain(&ctrl, &body_model, &body_ap, false) || !body_ap || !g_hook_stop_layer) return;
    stop_face_layer_seh(body_ap, fade_out);
}

void process_native_expression_frame() {
    if (!g_feat_expr.is_on()) return;

    if (g_expr_pending_anim_data && !g_expr_apply_requested) {
        AnimStateDiag diag{};
        const AnimLoadState ls = check_anim_data_state(g_expr_pending_anim_data, &diag);
        if (ls == AnimLoadState::Ready) {
            void* ctrl = nullptr;
            void* body_model = nullptr;
            void* body_ap = nullptr;
            if (get_kliff_anim_chain(&ctrl, &body_model, &body_ap, true) && body_ap) {
                const uint32_t mask_id = read_face_mask_id_seh();
                const int32_t token = apply_face_layer_on_players(body_ap, g_expr_pending_anim_data, mask_id);
                log_msg(BSX_LOG_INFO,
                        "facial expression streamed ready: expr='%s' idx=%d state=%u dur=%.2fs tracks=%u bytes=%u mask=0x%X token=%d",
                        pg::CurrentEmotionName(), static_cast<int>(diag.idx), static_cast<unsigned>(diag.state),
                        diag.duration, diag.tracks, diag.payload_bytes, mask_id, token);
                g_expr_pending_anim_data = nullptr;
                g_expr_pending_frames = 0;
            }
        } else if (ls == AnimLoadState::Failed || ++g_expr_pending_frames > 180) {
            log_msg(BSX_LOG_WARN,
                    "facial expression load incomplete/failed: expr='%s' idx=%d state=%u dur=%.2f tracks=%u bytes=%u",
                    pg::CurrentEmotionName(), static_cast<int>(diag.idx), static_cast<unsigned>(diag.state),
                    diag.duration, diag.tracks, diag.payload_bytes);
            g_expr_pending_anim_data = nullptr;
            g_expr_pending_frames = 0;
        }
    }

    if (!g_expr_apply_requested) return;
    g_expr_apply_requested = false;
    g_expr_pending_anim_data = nullptr;
    g_expr_pending_frames = 0;

    const int expr_idx = pg::ClampInt(g_requested_expr_idx, 0, pg::kEmotionCount - 1);
    if (expr_idx == 0) {
        stop_face_layer_on_players(0.2f);
        g_applied_expr_idx = 0;
        return;
    }

    void* ctrl = nullptr;
    void* body_model = nullptr;
    void* body_ap = nullptr;
    if (!get_kliff_anim_chain(&ctrl, &body_model, &body_ap, true) || !ctrl || !body_ap) return;
    if (!g_fn_hash_bytes32 || !g_fn_emotion_lookup || !g_emotion_empty_handle) return;

    const char* name = pg::kEmotions[expr_idx];
    void* anim_data = nullptr;
    __try {
        void* set_holder = *reinterpret_cast<void**>(static_cast<uint8_t*>(ctrl) + 0xB8);
        void* emo_set = set_holder ? *reinterpret_cast<void**>(static_cast<uint8_t*>(set_holder) + 0x30) : nullptr;
        if (emo_set) {
            const uint32_t h = g_fn_hash_bytes32(name, static_cast<uint64_t>(std::strlen(name)));
            const RefHandle* found = g_fn_emotion_lookup(emo_set, h);
            if (found && found->ptr && found->ptr != *g_emotion_empty_handle) {
                anim_data = found->ptr;
            }
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        anim_data = nullptr;
    }

    if (!anim_data) {
        log_msg(BSX_LOG_WARN, "EmotionAnimationSet::Lookup found no clip for '%s'", name);
        return;
    }

    AnimStateDiag diag{};
    const AnimLoadState ls = check_anim_data_state(anim_data, &diag);
    const uint32_t mask_id = read_face_mask_id_seh();
    g_expr_override_active.store(true, std::memory_order_release);
    const int32_t token = apply_face_layer_on_players(body_ap, anim_data, mask_id);
    g_applied_expr_idx = expr_idx;
    if (ls == AnimLoadState::Pending) {
        g_expr_pending_anim_data = anim_data;
        g_expr_pending_frames = 0;
    }
    log_msg(BSX_LOG_INFO,
            "applied native facial expression '%s' (layer 5, idx=%d state=%u dur=%.2fs tracks=%u mask=0x%X token=%d)",
            name, static_cast<int>(diag.idx), static_cast<unsigned>(diag.state),
            diag.duration, diag.tracks, mask_id, token);
}

// ---- Phase 2 Detours ----

int32_t detour_play_clip(void* ap, void* req, uint8_t propagate) {
    if (!t_in_own_anim_call && req && is_kliff_anim_player(ap)) {
        const uint8_t layer = *reinterpret_cast<const uint8_t*>(req);
        if (g_pose_override_active.load(std::memory_order_relaxed) && layer <= 4) {
            return -1;
        }
        if (g_expr_override_active.load(std::memory_order_relaxed) && (layer == 5 || layer == 6)) {
            return -1;
        }
    }
    return g_hook_play_clip.original()(ap, req, propagate);
}

uint8_t detour_play_queued(void* ap, void* req, uint8_t arg3) {
    if (!t_in_own_anim_call && req && is_kliff_anim_player(ap)) {
        const uint8_t layer = *reinterpret_cast<const uint8_t*>(req);
        if (g_pose_override_active.load(std::memory_order_relaxed) && layer <= 4) {
            return 0;
        }
        if (g_expr_override_active.load(std::memory_order_relaxed) && (layer == 5 || layer == 6)) {
            return 0;
        }
    }
    return g_hook_play_queued.original()(ap, req, arg3);
}

uint8_t detour_stop_layer(void* ap, int8_t layer_idx, float fade_out, uint8_t propagate) {
    if (!t_in_own_anim_call && is_kliff_anim_player(ap)) {
        if (g_pose_override_active.load(std::memory_order_relaxed) && layer_idx >= 0 && layer_idx <= 4) {
            return 0;
        }
        if (g_expr_override_active.load(std::memory_order_relaxed) && (layer_idx == 5 || layer_idx == 6)) {
            return 0;
        }
    }
    return g_hook_stop_layer.original()(ap, layer_idx, fade_out, propagate);
}

uint8_t detour_stop_alt(void* ap, int8_t layer_idx, uint8_t skip_stop) {
    if (!t_in_own_anim_call && skip_stop == 0 && is_kliff_anim_player(ap)) {
        if (g_pose_override_active.load(std::memory_order_relaxed) && layer_idx >= 0 && layer_idx <= 4) {
            return 0;
        }
        if (g_expr_override_active.load(std::memory_order_relaxed) && (layer_idx == 5 || layer_idx == 6)) {
            return 0;
        }
    }
    return g_hook_stop_alt.original()(ap, layer_idx, skip_stop);
}

bool should_block_kliff_idle_prop_seh(void** actor_wrap, void* ctx) {
    if (!actor_wrap || !ctx) return false;
    void* kliff = g_kliff_actor.load(std::memory_order_relaxed);
    if (!kliff) return false;
    __try {
        if (*actor_wrap != kliff) return false;
        const uint8_t* r13 = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(ctx) + 8);
        if (!r13) return false;
        if (*(r13 + 0x1B) != 0 || *(r13 + 0x1C) != 0) return false;
        return *reinterpret_cast<const uint16_t*>(r13 + 0x14) != 0xFFFFu;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

uint32_t* detour_attach_socket(void* self, uint32_t* out_status, void* ctx, void* arg4, void** actor_wrap) {
    if (g_hide_idle_props.load(std::memory_order_relaxed) &&
        should_block_kliff_idle_prop_seh(actor_wrap, ctx)) {
        if (g_blocked_prop_log_count.fetch_add(1, std::memory_order_relaxed) < 5) {
            log_msg(BSX_LOG_INFO, "blocked Kliff socket idle prop attach");
        }
        if (out_status) *out_status = 0;
        return out_status;
    }
    return g_hook_attach_socket.original()(self, out_status, ctx, arg4, actor_wrap);
}

bool should_block_kliff_prefab_seh(void** actor_wrap, void* ctx, char* out_path, size_t out_cap) {
    if (out_path && out_cap > 0) out_path[0] = '\0';
    if (!actor_wrap || !ctx) return false;
    void* kliff = g_kliff_actor.load(std::memory_order_relaxed);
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
        const char* prefab_path = base + offs[path_idx];
        if (!pb4::is_idle_prop_prefab_path(prefab_path)) return false;
        if (out_path && out_cap > 1) {
            size_t n = 0;
            while (prefab_path[n] && n + 1 < out_cap) {
                out_path[n] = prefab_path[n];
                ++n;
            }
            out_path[n] = '\0';
        }
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

uint32_t* detour_attach_prefab(void* self, uint32_t* out_status, void* ctx, void* arg4, void** actor_wrap) {
    if (g_hide_idle_props.load(std::memory_order_relaxed)) {
        char path_buf[160]{};
        if (should_block_kliff_prefab_seh(actor_wrap, ctx, path_buf, sizeof(path_buf))) {
            if (g_blocked_prop_log_count.fetch_add(1, std::memory_order_relaxed) < 5) {
                log_msg(BSX_LOG_INFO, "blocked Kliff idle prefab prop: %s", path_buf);
            }
            if (out_status) *out_status = 0;
            return out_status;
        }
    }
    return g_hook_attach_prefab.original()(self, out_status, ctx, arg4, actor_wrap);
}

struct SeekDiag {
    uint8_t node_type = 0;
    float before108 = -1.0f;
    float after108 = -1.0f;
    float after10c = -1.0f;
    float dur = 0.0f;
    void* inner28 = nullptr;
    float inner58 = -1.0f;
    void* sync120 = nullptr;
    uint8_t ln48 = 0;
    float ln5c = -1.0f;
};

struct LayerBlendSnapDiag {
    bool valid = false;
    uint32_t layer_count = 0;
    uint32_t sec_count = 0;
    uint8_t states[16]{};
    float weights[16]{};
};

bool snap_pose_layer_blends_raw_seh(void* ap, LayerBlendSnapDiag* out_diag) {
    if (!ap) return false;
    __try {
        auto* ap_u8 = static_cast<uint8_t*>(ap);
        if (*(ap_u8 + 0x15) == 1) return false;
        if (*(ap_u8 + 0x21) != 0) return false;
        uint8_t* const* layers = *reinterpret_cast<uint8_t* const* const*>(ap_u8 + 0x1C8);
        const uint32_t layer_count = *reinterpret_cast<const uint32_t*>(ap_u8 + 0x1E0);
        if (!layers || layer_count < 2 || layer_count > 32) return false;

        if (out_diag) {
            out_diag->valid = true;
            out_diag->layer_count = layer_count;
            out_diag->sec_count = *reinterpret_cast<const uint32_t*>(ap_u8 + 0x29C);
        }

        for (uint32_t lyr = 0; lyr < layer_count; ++lyr) {
            uint8_t* blend = *reinterpret_cast<uint8_t* const*>(layers + lyr * 4);
            if (!blend) continue;
            const uint8_t state = *(blend + 0xAD);
            const float weight = *reinterpret_cast<const float*>(blend + 0xBC);
            if (out_diag && lyr < 16) {
                out_diag->states[lyr] = state;
                out_diag->weights[lyr] = weight;
            }
            if (pb4::is_suppressed_body_layer(static_cast<int>(lyr))) {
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
            }
        }
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

void snap_pose_layer_blends_seh(void* ap, bool log_once_diag) {
    if (!ap) return;
    const bool want_diag = log_once_diag && !g_pose_layer_diag_logged.load(std::memory_order_relaxed);
    LayerBlendSnapDiag diag{};
    if (!snap_pose_layer_blends_raw_seh(ap, want_diag ? &diag : nullptr)) return;
    if (want_diag && diag.valid && !g_pose_layer_diag_logged.exchange(true, std::memory_order_relaxed)) {
        char buf[224]{};
        size_t pos = static_cast<size_t>(std::snprintf(buf, sizeof(buf), "layers=%u sec=%u",
                                                       diag.layer_count, diag.sec_count));
        const uint32_t lim = (std::min)(diag.layer_count, 16u);
        for (uint32_t i = 0; i < lim && pos + 20 < sizeof(buf); ++i) {
            if (diag.states[i] != 1 || diag.weights[i] > 0.001f) {
                const int n = std::snprintf(buf + pos, sizeof(buf) - pos, " L%u(s=%u,w=%.3f)",
                                            i, static_cast<unsigned>(diag.states[i]), diag.weights[i]);
                if (n > 0) pos += static_cast<size_t>(n);
            }
        }
        log_msg(BSX_LOG_INFO, "pose layer diag: %s", buf);
    }
}

void mark_ap_and_children_dirty_seh(void* body_ap) {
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
                if (ch && *(ch + 0x15) != 1) {
                    *(ch + 0x20) = 1;
                }
            }
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

bool seek_layer1_on_ap_seh(void* ap, float target, SeekDiag* out_diag) {
    if (!ap || !g_fn_layer_get_clip_node) return false;
    snap_pose_layer_blends_seh(ap, out_diag != nullptr || ap == g_kliff_body_ap.load(std::memory_order_relaxed));
    __try {
        auto* ap_u8 = static_cast<uint8_t*>(ap);
        if (*(ap_u8 + 0x15) == 1) return false;
        if (*(ap_u8 + 0x21) != 0) return false;
        uint8_t* layers = *reinterpret_cast<uint8_t**>(ap_u8 + 0x1C8);
        void* layer_node = layers ? *reinterpret_cast<void**>(layers + 1 * 0x20 + 0x08) : nullptr;
        if (!layer_node) return false;
        auto* clip = static_cast<uint8_t*>(g_fn_layer_get_clip_node(layer_node));
        if (!clip) return false;

        SeekDiag diag{};
        if (out_diag) {
            diag.before108 = *reinterpret_cast<const float*>(clip + 0x108);
            diag.dur = *reinterpret_cast<const float*>(clip + 0xF8);
            const auto* ln_u8 = static_cast<const uint8_t*>(layer_node);
            diag.ln48 = *(ln_u8 + 0x48);
            diag.ln5c = *reinterpret_cast<const float*>(ln_u8 + 0x5C);
            diag.sync120 = *reinterpret_cast<void* const*>(clip + 0x120);
        }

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
        } else if (g_fn_clip_seek) {
            g_fn_clip_seek(clip, target);
        }

        *(ap_u8 + 0x20) = 1;

        if (out_diag) {
            diag.after108 = *reinterpret_cast<const float*>(clip + 0x108);
            diag.after10c = *reinterpret_cast<const float*>(clip + 0x10C);
            if (clip_vt && clip_vt[0x08 / sizeof(void*)]) {
                auto fn_type = reinterpret_cast<NodeTypeVirtualFn>(clip_vt[0x08 / sizeof(void*)]);
                diag.node_type = fn_type(clip);
            }
            if (diag.node_type == 4) {
                const uint8_t* inner = *reinterpret_cast<const uint8_t* const*>(clip + 0x128);
                if (inner) {
                    diag.inner28 = *reinterpret_cast<void* const*>(inner + 0x28);
                    diag.inner58 = *reinterpret_cast<const float*>(inner + 0x58);
                }
            }
            *out_diag = diag;
        }
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

uint32_t seek_kliff_body_and_children_seh(void* body_ap, float target, SeekDiag* out_diag) {
    if (!body_ap) return 0;
    (void)seek_layer1_on_ap_seh(body_ap, target, out_diag);
    uint32_t seeked = 0;
    __try {
        const auto* bap = static_cast<const uint8_t*>(body_ap);
        void* const* children = *reinterpret_cast<void* const* const*>(bap + 0x228);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(bap + 0x230);
        if (children && count > 0 && count <= 64) {
            for (uint32_t i = 0; i < count; ++i) {
                if (children[i] && seek_layer1_on_ap_seh(children[i], target, nullptr)) {
                    ++seeked;
                }
            }
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
    return seeked;
}

bool read_ease_and_clip_time_seh(void* model, void** out_body_ap, float* out_dur, float* out_cur,
                                 bool* out_pending_req = nullptr) {
    if (out_pending_req) *out_pending_req = false;
    if (!model || !out_body_ap || !out_dur || !out_cur) return false;
    *out_body_ap = nullptr;
    *out_dur = -1.0f;
    *out_cur = -1.0f;
    __try {
        uint8_t* body_ap = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(model) + 0x210);
        if (!body_ap || *(body_ap + 0x15) == 1) return false;
        if (out_pending_req) *out_pending_req = (*(body_ap + 0x21) != 0);

        *reinterpret_cast<float*>(body_ap + 0x40) = 1.0f;
        *reinterpret_cast<float*>(body_ap + 0x44) = 0.0f;
        *reinterpret_cast<float*>(body_ap + 0x48) = 0.0f;
        *reinterpret_cast<float*>(body_ap + 0x4C) = 0.0f;
        *reinterpret_cast<float*>(body_ap + 0x50) = 0.0f;
        *(body_ap + 0x54) = 0;
        *out_body_ap = body_ap;

        uint8_t* layers = *reinterpret_cast<uint8_t**>(body_ap + 0x1C8);
        void* layer_node = layers ? *reinterpret_cast<void**>(layers + 1 * 0x20 + 0x08) : nullptr;
        if (!layer_node || !g_fn_layer_get_clip_node) return false;
        auto* clip = static_cast<uint8_t*>(g_fn_layer_get_clip_node(layer_node));
        if (!clip) return false;

        float dur = *reinterpret_cast<const float*>(clip + 0xF8);
        if (!(dur > 0.0f) || !std::isfinite(dur)) {
            const float clip_len = *reinterpret_cast<const float*>(clip + 0x80);
            if (clip_len > 0.0f && std::isfinite(clip_len)) {
                dur = clip_len;
            }
        }
        *out_dur = dur;
        *out_cur = *reinterpret_cast<const float*>(clip + 0x108);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

float sample_pose_clock_qpc_dt() {
    static std::atomic<int64_t> s_freq{0};
    int64_t freq = s_freq.load(std::memory_order_acquire);
    if (freq <= 0) {
        LARGE_INTEGER fi{};
        if (::QueryPerformanceFrequency(&fi) && fi.QuadPart > 0) {
            freq = fi.QuadPart;
            s_freq.store(freq, std::memory_order_release);
        } else {
            return 0.0f;
        }
    }
    LARGE_INTEGER now{};
    if (!::QueryPerformanceCounter(&now) || now.QuadPart <= 0) return 0.0f;
    const int64_t prev = g_pose_clock_last_qpc.exchange(now.QuadPart, std::memory_order_acq_rel);
    if (prev <= 0 || now.QuadPart <= prev) return 0.0f;
    const double dt = static_cast<double>(now.QuadPart - prev) / static_cast<double>(freq);
    return pb4::clampf(static_cast<float>(dt), 0.0f, 0.05f);
}

void update_kliff_ease_and_scrub_seh(void* model, bool allow_scrub) {
    void* body_ap = nullptr;
    float dur = -1.0f;
    float cur = -1.0f;
    bool has_pending_req = false;
    const bool read_ok = read_ease_and_clip_time_seh(model, &body_ap, &dur, &cur, &has_pending_req);
    if (has_pending_req) {
        mark_ap_and_children_dirty_seh(body_ap);
        g_pose_apply_pending.store(true, std::memory_order_release);
        g_pose_clock_last_qpc.store(0, std::memory_order_release);
        return;
    }
    if (!read_ok) return;
    g_pose_apply_pending.store(false, std::memory_order_release);

    if (!(dur > 0.0f) || !std::isfinite(dur)) {
        const float cached_dur = g_pose_duration_sec.load(std::memory_order_relaxed);
        if (cached_dur > 0.0f && std::isfinite(cached_dur)) {
            dur = cached_dur;
        }
    }
    if (dur >= 0.0f && std::isfinite(dur)) {
        g_pose_duration_sec.store(dur, std::memory_order_relaxed);
    }

    if (!allow_scrub || !g_pose_override_active.load(std::memory_order_relaxed) || !body_ap || !(dur > 0.0f)) {
        if (cur >= 0.0f && std::isfinite(cur)) {
            g_pose_time_sec.store(cur, std::memory_order_relaxed);
        }
        return;
    }

    const bool paused = g_pose_paused.load(std::memory_order_relaxed);
    const float spd = g_pose_speed.load(std::memory_order_relaxed);
    const bool eff_paused = pb4::is_pose_effectively_paused(paused, spd);
    const bool scrub_now = g_pose_scrub_pending.exchange(false, std::memory_order_acq_rel);

    if (scrub_now) {
        const float norm = g_pose_scrub_norm.load(std::memory_order_relaxed);
        const float target = pb4::clamp_scrub_time(norm, pb4::scrub_end_limit(dur));
        g_pose_clock_sec.store(target, std::memory_order_release);
        g_pose_clock_valid.store(true, std::memory_order_release);
        (void)sample_pose_clock_qpc_dt();
        g_pose_scrub_pinned_norm.store(norm, std::memory_order_release);
        g_pose_scrub_pinned.store(eff_paused, std::memory_order_release);
        g_scrub_sample_frames.store(eff_paused ? 2 : 0, std::memory_order_release);
        g_scrub_sync_dirty.store(true, std::memory_order_release);

        SeekDiag diag{};
        const uint32_t children_seeked = seek_kliff_body_and_children_seh(body_ap, target, &diag);
        g_pose_time_sec.store(target, std::memory_order_relaxed);
        if (!g_scrub_diag_logged_pose.exchange(true, std::memory_order_relaxed)) {
            log_msg(BSX_LOG_INFO,
                    "scrub diag: target=%.3f dur=%.3f type=%u before108=%.3f after108=%.3f after10c=%.3f "
                    "inner28=%p inner58=%.3f sync120=%p ln48=%u ln5c=%.3f children=%u",
                    target, dur, static_cast<unsigned>(diag.node_type),
                    diag.before108, diag.after108, diag.after10c,
                    diag.inner28, diag.inner58, diag.sync120,
                    static_cast<unsigned>(diag.ln48), diag.ln5c, children_seeked);
        }
    } else {
        const float qpc_dt = sample_pose_clock_qpc_dt();
        const float cur_clk = g_pose_clock_valid.load(std::memory_order_acquire)
            ? g_pose_clock_sec.load(std::memory_order_relaxed)
            : ((cur >= 0.0f && std::isfinite(cur)) ? cur : 0.0f);
        const float target = pb4::advance_pose_clock(cur_clk, dur, qpc_dt, paused, spd);
        g_pose_clock_sec.store(target, std::memory_order_release);
        g_pose_clock_valid.store(true, std::memory_order_release);
        if (!eff_paused) {
            g_pose_scrub_pinned.store(false, std::memory_order_release);
        }
        (void)seek_kliff_body_and_children_seh(body_ap, target, nullptr);
        g_pose_time_sec.store(target, std::memory_order_relaxed);
    }
}

float effective_kliff_pose_dt(float dt, bool is_body_update, bool is_body_preupdate) {
    const int scrub_frames = g_scrub_sample_frames.load(std::memory_order_acquire);
    if (scrub_frames > 0) {
        if (is_body_update) {
            g_scrub_sample_frames.fetch_sub(1, std::memory_order_acq_rel);
        }
        return 1e-5f;
    }

    const float spd = g_pose_speed.load(std::memory_order_relaxed);
    const bool paused = g_pose_paused.load(std::memory_order_relaxed);
    if (paused || (g_pose_override_active.load(std::memory_order_relaxed) && spd <= 0.0001f)) {
        return 0.0f;
    }
    if (g_pose_override_active.load(std::memory_order_relaxed)) {
        if (is_body_preupdate) {
            return g_expr_override_active.load(std::memory_order_relaxed)
                ? g_wall_dt.load(std::memory_order_relaxed)
                : 0.0f;
        }
        const float step = (std::max)(g_wall_dt.load(std::memory_order_relaxed), 1e-5f);
        if (is_body_update) {
            (void)dt;
            return step;
        }
        return step;
    }
    if (dt <= 0.0f && (g_expr_override_active.load(std::memory_order_relaxed) ||
                       g_look_at_mode.load(std::memory_order_relaxed) > 0)) {
        return g_wall_dt.load(std::memory_order_relaxed);
    }
    return dt;
}

void detour_ap_update(void* ap, float dt, uint8_t cull) {
    const bool is_body = (ap != nullptr && ap == g_kliff_body_ap.load(std::memory_order_relaxed));
    const bool is_kliff = is_body || is_kliff_anim_player(ap);
    const float use_dt = is_kliff ? effective_kliff_pose_dt(dt, is_body, false) : dt;
    if (is_kliff &&
        g_pose_override_active.load(std::memory_order_relaxed) &&
        g_pose_clock_valid.load(std::memory_order_acquire) &&
        !g_pose_apply_pending.load(std::memory_order_acquire)) {
        (void)seek_layer1_on_ap_seh(ap, g_pose_clock_sec.load(std::memory_order_relaxed), nullptr);
    }
    g_hook_ap_update.original()(ap, use_dt, cull);
}

void detour_ap_pre_update(void* ap, float dt, float unscaled_dt) {
    const bool is_body = (ap != nullptr && ap == g_kliff_body_ap.load(std::memory_order_relaxed));
    const bool is_kliff = is_body || is_kliff_anim_player(ap);
    if (!is_kliff) {
        g_hook_ap_pre_update.original()(ap, dt, unscaled_dt);
        return;
    }
    const float use_dt = effective_kliff_pose_dt(dt, false, is_body);
    g_hook_ap_pre_update.original()(ap, use_dt, use_dt);
}

void detour_update_scene(void* model, float dt, float unscaled_dt) {
    if (!is_kliff_model(model)) {
        g_hook_update_scene.original()(model, dt, unscaled_dt);
        return;
    }
    const bool any_override =
        g_pose_override_active.load(std::memory_order_relaxed) ||
        g_expr_override_active.load(std::memory_order_relaxed) ||
        g_look_at_mode.load(std::memory_order_relaxed) > 0 ||
        g_bones_any_override.load(std::memory_order_relaxed) ||
        g_gizmo_active.load(std::memory_order_relaxed);
    if (any_override) {
        update_kliff_ease_and_scrub_seh(model, true);
    }
    float use_dt = dt;
    if (g_cloth_freeze.load(std::memory_order_relaxed)) {
        use_dt = (g_scrub_sample_frames.load(std::memory_order_acquire) > 0) ? 1e-5f : 0.0f;
    } else if (use_dt <= 0.0f &&
               (g_cloth_wind_override.load(std::memory_order_relaxed) ||
                g_cloth_gravity_override.load(std::memory_order_relaxed) ||
                any_override)) {
        use_dt = g_wall_dt.load(std::memory_order_relaxed);
    }
    const float use_unscaled = g_cloth_freeze.load(std::memory_order_relaxed) ? use_dt : unscaled_dt;
    g_hook_update_scene.original()(model, use_dt, use_unscaled);
}

void detour_update_bones(void* model, float dt) {
    if (!is_kliff_model(model)) {
        g_hook_update_bones.original()(model, dt);
        return;
    }
    float use_dt = dt;
    if (g_scrub_sample_frames.load(std::memory_order_acquire) > 0) {
        use_dt = 1e-5f;
    } else if (use_dt <= 0.0f &&
               (g_pose_override_active.load(std::memory_order_relaxed) ||
                g_expr_override_active.load(std::memory_order_relaxed) ||
                g_look_at_mode.load(std::memory_order_relaxed) > 0 ||
                g_bones_any_override.load(std::memory_order_relaxed) ||
                g_gizmo_active.load(std::memory_order_relaxed))) {
        use_dt = g_wall_dt.load(std::memory_order_relaxed);
    }
    g_hook_update_bones.original()(model, use_dt);
}

// ---- Phase 5: World Speed (0.00x .. 3.00x) & Wind/Cloth Physics ----

void apply_world_speed_seh(const uint8_t* frame_loop, bool active, float scale) {
    if (!frame_loop || g_off_timer_data == 0) return;
    __try {
        uint8_t* td = *reinterpret_cast<uint8_t* const*>(frame_loop + g_off_timer_data);
        if (!td) return;
        g_last_timer_data.store(td, std::memory_order_relaxed);
        if (active) {
            *(td + g_off_timer_mode) = 1;
            *reinterpret_cast<float*>(td + g_off_timer_scale) = scale;
            g_world_speed_was_active.store(true, std::memory_order_relaxed);
        } else if (g_world_speed_was_active.exchange(false, std::memory_order_relaxed)) {
            *(td + g_off_timer_mode) = 1;
            *reinterpret_cast<float*>(td + g_off_timer_scale) = 1.0f;
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

void restore_world_speed_on_reset_seh() {
    uint8_t* td = g_last_timer_data.exchange(nullptr, std::memory_order_relaxed);
    if (!td || g_off_timer_mode == 0 || g_off_timer_scale == 0) return;
    if (!g_world_speed_was_active.exchange(false, std::memory_order_relaxed)) return;
    __try {
        *(td + g_off_timer_mode) = 1;
        *reinterpret_cast<float*>(td + g_off_timer_scale) = 1.0f;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

void on_world_speed_timer(cdal_context& ctx) {
    if (!g_feat_world_speed.is_on()) return;
    const bool frozen = g_world_frozen.load(std::memory_order_relaxed);
    const bool active = frozen || g_world_speed_override.load(std::memory_order_relaxed);
    const float scale = frozen ? 0.0f : pb4::clampf(g_world_speed.load(std::memory_order_relaxed), 0.0f, 3.0f);
    apply_world_speed_seh(reinterpret_cast<const uint8_t*>(ctx.rdi), active, scale);
}

int suppress_kliff_lantern_lights_seh(void* mgr, const float kliff_waist[3], float radius_m) {
    if (!mgr || !kliff_waist) return 0;
    int suppressed = 0;
    __try {
        uint8_t* m = static_cast<uint8_t*>(mgr);
        struct ArraySpec {
            size_t list_off;
            size_t count_off;
            uint32_t cap;
        };
        const ArraySpec specs[3] = {
            {0x28u, 0x30u, 1024u},  // Point lights
            {0x38u, 0x40u, 1024u},  // Spot lights
            {0x58u, 0x60u, 32u},    // Area lights
        };
        for (int s = 0; s < 3; ++s) {
            uint8_t** arr = *reinterpret_cast<uint8_t***>(m + specs[s].list_off);
            const uint32_t count = *reinterpret_cast<const uint32_t*>(m + specs[s].count_off);
            if (!arr || count == 0 || count > specs[s].cap) continue;
            for (uint32_t i = 0; i < count; ++i) {
                uint8_t* entry = arr[i];
                if (!entry) continue;
                const float* lp = reinterpret_cast<const float*>(entry + 0x30);
                if (pb4::should_suppress_lantern_light(lp, kliff_waist, radius_m)) {
                    *reinterpret_cast<float*>(entry + 0x4C) = 0.0f;
                    *reinterpret_cast<float*>(entry + 0x3C) = 0.0f;
                    *reinterpret_cast<float*>(entry + 0x40) = 0.0f;
                    *reinterpret_cast<float*>(entry + 0x44) = 0.0f;
                    ++suppressed;
                }
            }
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
    return suppressed;
}

int inject_studio_lights_seh(void* mgr,
                           const pb4::StudioLightState snap[pb4::kStudioLightCount],
                           int* out_active_slots = nullptr) {
    if (out_active_slots) *out_active_slots = 0;
    if (!mgr || !g_fn_add_light) return 0;
    int injected = 0;
    int active_slots = 0;
    __try {
        for (int i = 0; i < pb4::kStudioLightCount; ++i) {
            if (!snap[i].enabled) continue;
            pb4::StudioLightEmitter emitters[pb4::kMaxEmittersPerStudioLight];
            const int count = pb4::expand_studio_light_emitters(snap[i], emitters);
            if (count <= 0) continue;
            ++active_slots;
            for (int k = 0; k < count; ++k) {
                alignas(16) uint8_t desc[0x78];
                alignas(16) uint8_t entry[0xB8];
                pb4::build_studio_light_emitter_structs(emitters[k], desc, entry);
                g_fn_add_light(mgr, entry, emitters[k].pos);
                ++injected;
            }
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
    if (out_active_slots) *out_active_slots = active_slots;
    return injected;
}

void on_light_pack_begin(cdal_context& ctx) {
    if (!g_feat_studio_lights.is_on() || g_unloading.load(std::memory_order_acquire)) return;
    const bool want_lights = g_studio_lights_any_enabled.load(std::memory_order_acquire);
    const bool want_lantern_off = g_suppress_lantern_light.load(std::memory_order_acquire);
    if (!want_lights && !want_lantern_off) return;
    void* mgr = reinterpret_cast<void*>(ctx.rsi);
    if (!mgr) return;

    // Suppress native lantern/body light near Kliff BEFORE injecting Studio Lights so placed rigs are preserved.
    if (want_lantern_off && g_kliff_waist_valid.load(std::memory_order_acquire)) {
        float waist[3]{};
        {
            std::lock_guard<std::mutex> lk(g_kliff_waist_mutex);
            waist[0] = g_kliff_waist_pos.x;
            waist[1] = g_kliff_waist_pos.y;
            waist[2] = g_kliff_waist_pos.z;
        }
        const int suppressed = suppress_kliff_lantern_lights_seh(mgr, waist, pb4::kLanternSuppressRadius);
        if (suppressed > 0 && !g_suppress_lantern_logged_once.exchange(true, std::memory_order_acq_rel)) {
            log_msg(BSX_LOG_INFO, "Studio Lights muting Kliff lantern/body light (%d light(s) within %.2fm)",
                    suppressed, pb4::kLanternSuppressRadius);
        }
    }

    if (!want_lights || !g_fn_add_light) return;

    pb4::StudioLightState snap[pb4::kStudioLightCount]{};
    bool any = false;
    {
        std::lock_guard<std::mutex> lk(g_studio_lights_mutex);
        for (int i = 0; i < pb4::kStudioLightCount; ++i) {
            snap[i] = g_studio_lights[i];
            if (snap[i].enabled) any = true;
        }
    }
    if (!any) return;

    int active_slots = 0;
    const int injected = inject_studio_lights_seh(mgr, snap, &active_slots);
    if (injected > 0 && !g_studio_lights_logged_once.exchange(true, std::memory_order_acq_rel)) {
        log_msg(BSX_LOG_INFO, "Studio Lights injecting into LightRenderBuffers (%d active slots, %d emitters)",
                active_slots, injected);
    }
}

void apply_wind_frame_vec3_seh(void* wind_frame, const pb4::Vec3& w) {
    if (!wind_frame) return;
    __try {
        auto* wf = static_cast<uint8_t*>(wind_frame);
        *reinterpret_cast<float*>(wf + 0x68) = w.x;
        *reinterpret_cast<float*>(wf + 0x6C) = w.y;
        *reinterpret_cast<float*>(wf + 0x70) = w.z;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

void apply_cloth_state_overrides_seh(void* cloth_state_ptr, bool post_spline) {
    if (!cloth_state_ptr) return;
    __try {
        auto* cs = static_cast<uint8_t*>(cloth_state_ptr);
        const bool grav_on = g_cloth_gravity_override.load(std::memory_order_relaxed);
        const float grav_scale = pb4::clampf(g_cloth_gravity_scale.load(std::memory_order_relaxed), -5.0f, 5.0f);
        if (grav_on) {
            *(cs + 0x204) = 1;
            *reinterpret_cast<float*>(cs + 0x1FC) = grav_scale;
            if (post_spline) {
                *reinterpret_cast<float*>(cs + 0x1F0) = grav_scale;
            }
            g_cloth_gravity_was_active.store(true, std::memory_order_relaxed);
        } else if (g_cloth_gravity_was_active.exchange(false, std::memory_order_relaxed)) {
            *(cs + 0x204) = 0;
            *reinterpret_cast<float*>(cs + 0x1FC) = 0.0f;
        }
        if (g_cloth_reset_frames.load(std::memory_order_relaxed) > 0) {
            *(cs + 0x20C) = 1;
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

void clear_cloth_overrides_on_reset_seh() {
    void* cs = g_kliff_cloth_state.load(std::memory_order_relaxed);
    if (!cs) {
        g_cloth_gravity_was_active.store(false, std::memory_order_relaxed);
        return;
    }
    __try {
        if (g_cloth_gravity_was_active.exchange(false, std::memory_order_relaxed)) {
            auto* p = static_cast<uint8_t*>(cs);
            *(p + 0x204) = 0;
            *reinterpret_cast<float*>(p + 0x1FC) = 0.0f;
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

void* read_ptr_seh(const void* base, size_t off) {
    if (!base) return nullptr;
    __try {
        return *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(base) + off);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return nullptr;
    }
}

void* read_child_owner_model_seh(void* proxy) {
    return read_ptr_seh(proxy, 0x1C8);
}

void* read_child_weak_owner_model_seh(void* child_model) {
    if (!child_model) return nullptr;
    __try {
        const auto* cm = static_cast<const uint8_t*>(child_model);
        const uint8_t* weak = *reinterpret_cast<const uint8_t* const*>(cm + 0x38);
        if (!weak) return nullptr;
        uint8_t* inner = *reinterpret_cast<uint8_t* const*>(weak + 8);
        return inner ? static_cast<void*>(inner - 0x28) : nullptr;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return nullptr;
    }
}

bool is_kliff_child_model(void* ptr) {
    return is_kliff_model(read_child_weak_owner_model_seh(ptr)) || is_kliff_model(ptr);
}

bool is_kliff_pbd_model(void* ptr) {
    if (!ptr) return false;
    if (ptr == g_kliff_pbd_model.load(std::memory_order_relaxed)) return true;
    void* weak_owner = read_child_weak_owner_model_seh(ptr);
    void* cached_owner = g_kliff_pbd_owner.load(std::memory_order_relaxed);
    if (weak_owner && cached_owner && weak_owner == cached_owner) return true;
    return is_kliff_model(weak_owner) || is_kliff_model(ptr);
}

std::atomic<bool> g_logged_wind_frame{false};
std::atomic<bool> g_logged_pbd_update{false};
std::atomic<bool> g_logged_pbd_write{false};
std::atomic<bool> g_logged_pbd_sched{false};

uint8_t* get_per_scene_obj_seh(void* owner_model) {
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
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return nullptr;
    }
}

bool read_u16_seh(const uint8_t* p, size_t off, uint16_t* out) {
    if (!p || !out) return false;
    __try {
        *out = *reinterpret_cast<const uint16_t*>(p + off);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

void write_u16_seh(uint8_t* p, size_t off, uint16_t val) {
    if (!p) return;
    __try {
        *reinterpret_cast<uint16_t*>(p + off) = val;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

void detour_wind_frame_update(void* scene_mgr, float dt, uint8_t flag, void* arg4, void* arg5) {
    g_hook_wind_frame.original()(scene_mgr, dt, flag, arg4, arg5);
    if (g_feat_cloth.is_on() && g_cloth_wind_override.load(std::memory_order_relaxed)) {
        void* wind_frame = read_ptr_seh(scene_mgr, 0x40098);
        if (wind_frame) {
            const pb4::Vec3 w = pb4::wind_dir_to_vec3(
                g_cloth_wind_dir_deg.load(std::memory_order_relaxed),
                g_cloth_wind_speed.load(std::memory_order_relaxed),
                g_cloth_wind_lift.load(std::memory_order_relaxed));
            apply_wind_frame_vec3_seh(wind_frame, w);
            if (!g_logged_wind_frame.exchange(true, std::memory_order_relaxed)) {
                log_msg(BSX_LOG_INFO, "Cloth::WindFrameUpdate matched scene_mgr=%p wind_frame=%p vec=(%.2f,%.2f,%.2f)",
                        scene_mgr, wind_frame, w.x, w.y, w.z);
            }
        }
    }
}

void detour_spline_state_update(void* cloth_state, float dt) {
    const bool is_kliff =
        g_feat_cloth.is_on() && cloth_state != nullptr &&
        cloth_state == g_kliff_cloth_state.load(std::memory_order_relaxed);
    float use_dt = dt;
    if (is_kliff) {
        if (g_cloth_freeze.load(std::memory_order_relaxed)) {
            use_dt = 0.0f;
        } else if (use_dt <= 0.0f &&
                   (g_cloth_wind_override.load(std::memory_order_relaxed) ||
                    g_cloth_gravity_override.load(std::memory_order_relaxed))) {
            use_dt = g_wall_dt.load(std::memory_order_relaxed);
        }
    }
    g_hook_spline_state.original()(cloth_state, use_dt);
    if (is_kliff) {
        apply_cloth_state_overrides_seh(cloth_state, true);
    }
}

void detour_pbd_update_all(void* child_model, float dt, float lod_scale, const float* cam_pos, const float* wind_vec3) {
    if (!g_feat_cloth.is_on() || !is_kliff_pbd_model(child_model)) {
        g_hook_pbd_update_all.original()(child_model, dt, lod_scale, cam_pos, wind_vec3);
        return;
    }
    if (!g_logged_pbd_update.exchange(true, std::memory_order_relaxed)) {
        log_msg(BSX_LOG_INFO, "Pbd::UpdateAll matched Kliff child_model=%p", child_model);
    }
    float use_dt = dt;
    if (g_cloth_freeze.load(std::memory_order_relaxed)) {
        use_dt = 0.0f;
    } else if (use_dt <= 0.0f &&
               (g_cloth_wind_override.load(std::memory_order_relaxed) ||
                g_cloth_gravity_override.load(std::memory_order_relaxed))) {
        use_dt = g_wall_dt.load(std::memory_order_relaxed);
    }
    float custom_wind[3]{};
    const float* use_wind = wind_vec3;
    if (g_cloth_wind_override.load(std::memory_order_relaxed)) {
        const pb4::Vec3 w = pb4::wind_dir_to_vec3(
            g_cloth_wind_dir_deg.load(std::memory_order_relaxed),
            g_cloth_wind_speed.load(std::memory_order_relaxed),
            g_cloth_wind_lift.load(std::memory_order_relaxed));
        custom_wind[0] = w.x;
        custom_wind[1] = w.y;
        custom_wind[2] = w.z;
        use_wind = custom_wind;
    }
    g_hook_pbd_update_all.original()(child_model, use_dt, lod_scale, cam_pos, use_wind);
}

void detour_pbd_schedule_passes(void* scene_pbd, void* proxy, void* cloth_ctrl, void* a4, uint8_t a5) {
    if (!g_feat_cloth.is_on()) {
        g_hook_pbd_schedule_passes.original()(scene_pbd, proxy, cloth_ctrl, a4, a5);
        return;
    }
    void* child_model = read_child_owner_model_seh(proxy);
    void* kliff_ctrl = g_kliff_cloth_ctrl.load(std::memory_order_relaxed);
    const bool matched =
        (cloth_ctrl && kliff_ctrl && cloth_ctrl == kliff_ctrl) ||
        is_kliff_child_model(child_model) ||
        is_kliff_child_model(proxy);
    if (!matched) {
        g_hook_pbd_schedule_passes.original()(scene_pbd, proxy, cloth_ctrl, a4, a5);
        return;
    }
    void* match_child = child_model ? child_model : proxy;
    g_kliff_pbd_model.store(match_child, std::memory_order_relaxed);
    if (void* wk = read_child_weak_owner_model_seh(match_child)) {
        g_kliff_pbd_owner.store(wk, std::memory_order_relaxed);
    }
    if (!g_logged_pbd_sched.exchange(true, std::memory_order_relaxed)) {
        log_msg(BSX_LOG_INFO, "Pbd::SchedulePasses matched Kliff proxy=%p child_model=%p cloth_ctrl=%p",
                proxy, match_child, cloth_ctrl);
    }
    void* cs = cloth_ctrl ? read_ptr_seh(cloth_ctrl, 0x28) : nullptr;
    if (!cs) cs = g_kliff_cloth_state.load(std::memory_order_relaxed);
    apply_cloth_state_overrides_seh(cs, true);

    if (!g_cloth_freeze.load(std::memory_order_relaxed)) {
        g_hook_pbd_schedule_passes.original()(scene_pbd, proxy, cloth_ctrl, a4, a5);
        return;
    }
    uint8_t* pso = get_per_scene_obj_seh(match_child);
    uint16_t orig_5e = 0;
    const bool have_5e = read_u16_seh(pso, 0x5E, &orig_5e);
    if (have_5e) write_u16_seh(pso, 0x5E, 0);
    g_hook_pbd_schedule_passes.original()(scene_pbd, proxy, cloth_ctrl, a4, a5);
    if (have_5e) write_u16_seh(pso, 0x5E, orig_5e);
}

void detour_pbd_write_params(void* scene_pbd, void* child_model, uint8_t a3) {
    if (g_feat_cloth.is_on() && is_kliff_pbd_model(child_model)) {
        if (!g_logged_pbd_write.exchange(true, std::memory_order_relaxed)) {
            log_msg(BSX_LOG_INFO, "Pbd::WriteSceneObjParams matched Kliff child_model=%p", child_model);
        }
        apply_cloth_state_overrides_seh(g_kliff_cloth_state.load(std::memory_order_relaxed), true);
    }
    g_hook_pbd_write_params.original()(scene_pbd, child_model, a3);
}

void detour_pbd_frame_params(void* scene_pbd, float game_dt, float unscaled_dt) {
    float use_game_dt = game_dt;
    float use_unscaled_dt = unscaled_dt;
    if (g_feat_cloth.is_on()) {
        if (g_cloth_freeze.load(std::memory_order_relaxed)) {
            use_game_dt = 0.0f;
            use_unscaled_dt = 0.0f;
        } else if (use_game_dt <= 0.0f &&
                   (g_cloth_wind_override.load(std::memory_order_relaxed) ||
                    g_cloth_gravity_override.load(std::memory_order_relaxed))) {
            use_game_dt = (unscaled_dt > 0.0f) ? unscaled_dt : g_wall_dt.load(std::memory_order_relaxed);
        }
    }
    g_hook_pbd_frame_params.original()(scene_pbd, use_game_dt, use_unscaled_dt);
}

void* model_from_modifier_stack(void* stack) {
    if (!stack) return nullptr;
    __try {
        const uintptr_t h = *reinterpret_cast<const uintptr_t*>(static_cast<const uint8_t*>(stack) + 0x270);
        const uintptr_t inner = h ? *reinterpret_cast<const uintptr_t*>(h + 8) : 0;
        return inner ? reinterpret_cast<void*>(inner - 0x28) : nullptr;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return nullptr;
    }
}

bool read_lookat_mod_basis_seh(void* mod, LookAtCalibration& out) {
    if (!mod) return false;
    __try {
        const auto* m = static_cast<const uint8_t*>(mod);
        const float* sp_fwd = reinterpret_cast<const float*>(m + 0x60);
        const float* sp_up = reinterpret_cast<const float*>(m + 0x6C);
        const float* hd_fwd = reinterpret_cast<const float*>(m + 0x78);
        const float* hd_up = reinterpret_cast<const float*>(m + 0x84);
        const pb4::Vec3 hf = {hd_fwd[0], hd_fwd[1], hd_fwd[2]};
        const pb4::Vec3 hu = {hd_up[0], hd_up[1], hd_up[2]};
        const pb4::Vec3 sf = {sp_fwd[0], sp_fwd[1], sp_fwd[2]};
        const pb4::Vec3 su = {sp_up[0], sp_up[1], sp_up[2]};
        if (pb4::vec3_len(hf) > 0.5f && pb4::vec3_len(hu) > 0.5f) {
            out.head_local_fwd = pb4::vec3_normalize(hf, out.head_local_fwd);
            out.head_local_up = pb4::vec3_normalize(hu, out.head_local_up);
            if (pb4::vec3_len(sf) > 0.5f) out.spine1_local_fwd = pb4::vec3_normalize(sf, out.spine1_local_fwd);
            if (pb4::vec3_len(su) > 0.5f) out.spine1_local_up = pb4::vec3_normalize(su, out.spine1_local_up);
            out.captured_from_mod = true;
            return true;
        }
        return false;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

void suppress_lookat_mod_seh(void* mod) {
    if (!mod) return;
    __try {
        *(static_cast<uint8_t*>(mod) + 0x30) = 0;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

void inject_lookat_mod_seh(void* mod, const float cam[3]) {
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
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

uint8_t detour_lookat_update(void* mod, float dt, void* stack, void* eval_ctx) {
    void* model = model_from_modifier_stack(stack);
    if (mod && is_kliff_model(model)) {
        g_lookat_seen.store(true, std::memory_order_relaxed);
        LookAtCalibration tmp{};
        if (read_lookat_mod_basis_seh(mod, tmp)) {
            std::lock_guard<std::mutex> lk(g_bones_mutex);
            g_look_calib.head_local_fwd = tmp.head_local_fwd;
            g_look_calib.head_local_up = tmp.head_local_up;
            g_look_calib.spine1_local_fwd = tmp.spine1_local_fwd;
            g_look_calib.spine1_local_up = tmp.spine1_local_up;
            g_look_calib.captured_from_mod = true;
        }

        const int mode = g_look_at_mode.load(std::memory_order_relaxed);
        bool procedural_ready = false;
        if (g_feat_bones.is_on()) {
            std::lock_guard<std::mutex> lk(g_bones_mutex);
            procedural_ready = (g_resolved_bones.head_idx >= 0);
        }

        if ((mode == 2 || mode == 3) && procedural_ready) {
            // Suppress native PoseModifierLookAt +/-40 deg clamp so procedural LocalToModel Look-At takes over cleanly.
            suppress_lookat_mod_seh(mod);
        } else if (mode == 2 || mode == 3) {
            float cam[3]{};
            if (read_camera_world_pos(cam)) {
                inject_lookat_mod_seh(mod, cam);
            }
            if (dt <= 0.0f) dt = g_wall_dt.load(std::memory_order_relaxed);
        }
    }
    return g_hook_lookat_update.original()(mod, dt, stack, eval_ctx);
}

uint8_t detour_eyeat_update(void* mod, float dt, void* stack, void* eval_ctx) {
    void* model = model_from_modifier_stack(stack);
    if (mod && is_kliff_model(model)) {
        g_eyeat_seen.store(true, std::memory_order_relaxed);
        const int mode = g_look_at_mode.load(std::memory_order_relaxed);
        if (mode == 1 || mode == 3) {
            float cam[3]{};
            if (read_camera_world_pos(cam)) {
                __try {
                    auto* m = static_cast<uint8_t*>(mod);
                    auto* target = reinterpret_cast<float*>(m + 0x70);
                    target[0] = cam[0];
                    target[1] = cam[1];
                    target[2] = cam[2];
                    *(m + 0x88) = 0;
                    *reinterpret_cast<float*>(m + 0x84) = 0.0f;
                } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
            }
            if (dt <= 0.0f) dt = g_wall_dt.load(std::memory_order_relaxed);
        }
    }
    return g_hook_eyeat_update.original()(mod, dt, stack, eval_ctx);
}

// ---- Phase 4 Procedural Look-At + 19-Bone Custom Posing (CharacterScene::LocalToModel) ----

struct SceneEvalPointers {
    const uint8_t* a8;
    const uint8_t* render_data;
    const uint8_t* skeleton;
    const uint8_t* bone_info;
    const uint16_t* slot_to_bone;
    const uint16_t* bone_to_slot;
    int32_t active_count;
    pb4::Mat44* local_mats;
    pb4::Mat44* model_mats;
    pb4::Mat44 model_to_world;
};

bool read_scene_eval_pointers_seh(void* scene, SceneEvalPointers* out, const char** out_fail_reason = nullptr) {
    auto set_fail = [&](const char* why) {
        if (out_fail_reason) *out_fail_reason = why;
        return false;
    };
    if (!scene || !out) return set_fail("null scene");
    std::memset(out, 0, sizeof(*out));
    out->model_to_world = pb4::mat44_identity();
    __try {
        const auto* sc = static_cast<const uint8_t*>(scene);
        const uint8_t* a8 = *reinterpret_cast<const uint8_t* const*>(sc + 0xA8);
        if (!a8) return set_fail("null scene+0xA8");
        const uint8_t buf_idx = *(a8 + 0x28);
        if (buf_idx >= 2) return set_fail("bad buf_idx");
        const uint8_t* rd = *reinterpret_cast<const uint8_t* const*>(a8 + 0x18 + static_cast<size_t>(buf_idx) * 8);
        if (!rd) return set_fail("null render_data");
        const uint8_t* skel = *reinterpret_cast<const uint8_t* const*>(rd + 0x68);
        if (!skel) return set_fail("null skeleton");
        const uint8_t* lod_holder = *reinterpret_cast<const uint8_t* const*>(sc + 0x1C8);
        const int8_t lod = lod_holder ? *reinterpret_cast<const int8_t*>(lod_holder + 0x100) : 0;
        if (lod < 0 || lod > 1) return set_fail("bad lod");

        const int32_t active_count = *reinterpret_cast<const int32_t*>(skel + 0x50 + static_cast<size_t>(lod) * 4);
        const uint8_t* bone_info = *reinterpret_cast<const uint8_t* const*>(skel + 0x58);
        const uint16_t* slot_to_bone = *reinterpret_cast<const uint16_t* const*>(skel + 0x70 + static_cast<size_t>(lod) * 8);
        const uint16_t* bone_to_slot = *reinterpret_cast<const uint16_t* const*>(skel + 0x80 + static_cast<size_t>(lod) * 8);
        if (!bone_to_slot) {
            bone_to_slot = *reinterpret_cast<const uint16_t* const*>(rd + 0x80 + static_cast<size_t>(lod) * 8);
        }
        pb4::Mat44* const* local_ptr = *reinterpret_cast<pb4::Mat44* const* const*>(a8 + 0x88);
        pb4::Mat44* const* model_ptr = *reinterpret_cast<pb4::Mat44* const* const*>(a8 + 0x90);
        if (active_count <= 0 || active_count > 2048) return set_fail("bad active_count");
        if (!bone_info) return set_fail("null bone_info");
        if (!slot_to_bone) return set_fail("null slot_to_bone");
        if (!local_ptr) return set_fail("null local_ptr");

        out->a8 = a8;
        out->render_data = rd;
        out->skeleton = skel;
        out->bone_info = bone_info;
        out->slot_to_bone = slot_to_bone;
        out->bone_to_slot = bone_to_slot;
        out->active_count = active_count;
        out->local_mats = *local_ptr;
        out->model_mats = model_ptr ? *model_ptr : nullptr;
        if (!out->local_mats) return set_fail("null local_mats");

        const uint8_t* stack = *reinterpret_cast<const uint8_t* const*>(sc + 0x230);
        if (stack) {
            pb4::Mat44 cand{};
            std::memcpy(&cand, stack + 0x174, sizeof(cand));
            if (std::isfinite(cand.m[3][3]) && std::fabs(cand.m[3][3]) > 0.1f &&
                std::isfinite(cand.m[3][0]) && std::isfinite(cand.m[3][1]) && std::isfinite(cand.m[3][2])) {
                out->model_to_world = cand;
            }
        }
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return set_fail("exception reading scene eval pointers");
    }
}

int32_t bone_to_active_slot(const SceneEvalPointers& sep, int32_t bone_idx) {
    if (bone_idx < 0 || bone_idx >= 4096 || sep.active_count <= 0) return -1;
    if (sep.bone_to_slot) {
        const uint16_t slot = sep.bone_to_slot[bone_idx];
        if (static_cast<int32_t>(slot) < sep.active_count &&
            sep.slot_to_bone[slot] == static_cast<uint16_t>(bone_idx)) {
            return static_cast<int32_t>(slot);
        }
    }
    for (int32_t s = 0; s < sep.active_count; ++s) {
        if (sep.slot_to_bone[s] == static_cast<uint16_t>(bone_idx)) {
            return s;
        }
    }
    return -1;
}

bool compute_bone_model_matrix_seh(const SceneEvalPointers& sep, int32_t bone_idx, pb4::Mat44* out_model) {
    if (!out_model || bone_idx < 0) return false;
    *out_model = pb4::mat44_identity();
    __try {
        int32_t cur = bone_idx;
        for (int step = 0; step < 64 && cur >= 0; ++step) {
            const int32_t sl = bone_to_active_slot(sep, cur);
            if (sl < 0) return false;
            *out_model = pb4::mat44_mul(*out_model, sep.local_mats[sl]);
            cur = *reinterpret_cast<const int32_t*>(sep.bone_info + static_cast<size_t>(cur) * 0xB0 + 0x84);
        }
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

void resolve_skeleton_bones_seh(const SceneEvalPointers& sep, ResolvedBonesCache* out) {
    if (!out) return;
    out->skeleton = sep.skeleton;
    for (int i = 0; i < pb4::kBoneSlotCount; ++i) out->slot_bone_idx[i] = -1;
    out->spine1_idx = -1;
    out->neck_idx = -1;
    out->head_idx = -1;
    out->resolved_count = 0;
    out->sample_count = 0;
    std::memset(out->sample_names, 0, sizeof(out->sample_names));

    __try {
        // Primary lookup via ID 6135 (SortedPairTableLookup) + ID 1020 (Hash::Bytes32) on skeleton + 0x20.
        if (g_fn_sorted_pair_lookup && g_fn_hash_bytes32) {
            auto lookup_by_name = [&](const char* name) -> int32_t {
                if (!name || !name[0]) return -1;
                const uint32_t h = g_fn_hash_bytes32(name, static_cast<uint64_t>(std::strlen(name)));
                const int32_t idx = g_fn_sorted_pair_lookup(const_cast<uint8_t*>(sep.skeleton) + 0x20, h);
                return (idx >= 0 && idx < 4096) ? idx : -1;
            };

            out->spine1_idx = lookup_by_name("Bip01 Spine1");
            out->neck_idx = lookup_by_name("Bip01 Neck1");
            if (out->neck_idx < 0) out->neck_idx = lookup_by_name("Bip01 Neck");
            out->head_idx = lookup_by_name("Bip01 Head");

            for (int k = 0; k < pb4::kBoneSlotCount; ++k) {
                const auto& spec = pb4::kBoneSlots[k];
                int32_t idx = lookup_by_name(spec.primary_name);
                if (idx < 0 && spec.fallback_name) idx = lookup_by_name(spec.fallback_name);
                out->slot_bone_idx[k] = idx;
            }
        }

        uint32_t cnt = 0;
        for (int i = 0; i < pb4::kBoneSlotCount; ++i) {
            if (out->slot_bone_idx[i] >= 0) ++cnt;
        }

        // Scan ID 51 IndexedStringA::sTable as fallback if ID 6135 returned 0 matches, or to collect sample names if < 19.
        if ((cnt == 0 || cnt < static_cast<uint32_t>(pb4::kBoneSlotCount)) && g_indexed_string_table_ptr) {
            const void* tbl = *g_indexed_string_table_ptr;
            const uint8_t* entries = tbl ? *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(tbl) + 0x58) : nullptr;
            if (entries) {
                bool primary_matched[pb4::kBoneSlotCount]{};
                for (int32_t s = 0; s < sep.active_count; ++s) {
                    const int32_t bone_idx = static_cast<int32_t>(sep.slot_to_bone[s]);
                    if (bone_idx < 0 || bone_idx >= 4096) continue;
                    const uint32_t name_id = *reinterpret_cast<const uint32_t*>(
                        sep.bone_info + static_cast<size_t>(bone_idx) * 0xB0 + 0x80);
                    const char* name = *reinterpret_cast<const char* const*>(entries + static_cast<size_t>(name_id) * 16);
                    if (!name || name[0] == '\0') continue;

                    if (out->sample_count < 6) {
                        std::snprintf(out->sample_names[out->sample_count], sizeof(out->sample_names[0]), "%s", name);
                        ++out->sample_count;
                    }
                    if (cnt == 0) {
                        if (std::strcmp(name, "Bip01 Spine1") == 0) out->spine1_idx = bone_idx;
                        if (std::strcmp(name, "Bip01 Neck1") == 0 || (std::strcmp(name, "Bip01 Neck") == 0 && out->neck_idx < 0)) {
                            out->neck_idx = bone_idx;
                        }
                        if (std::strcmp(name, "Bip01 Head") == 0) out->head_idx = bone_idx;

                        for (int k = 0; k < pb4::kBoneSlotCount; ++k) {
                            const auto& spec = pb4::kBoneSlots[k];
                            if (spec.primary_name && std::strcmp(name, spec.primary_name) == 0) {
                                out->slot_bone_idx[k] = bone_idx;
                                primary_matched[k] = true;
                            } else if (!primary_matched[k] && spec.fallback_name && std::strcmp(name, spec.fallback_name) == 0) {
                                out->slot_bone_idx[k] = bone_idx;
                            }
                        }
                    }
                }
                if (cnt == 0) {
                    for (int i = 0; i < pb4::kBoneSlotCount; ++i) {
                        if (out->slot_bone_idx[i] >= 0) ++cnt;
                    }
                }
            }
        }
        out->resolved_count = cnt;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

void apply_procedural_lookat_seh(const SceneEvalPointers& sep, const ResolvedBonesCache& rb,
                                 LookAtCalibration& calib, const pb4::Vec3& cam_pos,
                                 float strength, float wall_dt) {
    if (rb.head_idx < 0 || strength <= 0.001f) return;

    pb4::Mat44 head_model{};
    if (!compute_bone_model_matrix_seh(sep, rb.head_idx, &head_model)) return;
    const pb4::Mat44 head_world = pb4::mat44_mul(head_model, sep.model_to_world);
    const pb4::Vec3 head_pos = {head_world.m[3][0], head_world.m[3][1], head_world.m[3][2]};
    const pb4::Vec3 to_cam = pb4::vec3_sub(cam_pos, head_pos);
    if (pb4::vec3_len(to_cam) < 1e-3f) return;
    pb4::Vec3 desired = pb4::vec3_normalize(to_cam);

    // Clamp yaw (+/-85 deg) and pitch (+/-70 deg) relative to Spine1 torso orientation so head does not flip backward.
    pb4::Vec3 ref_fwd = pb4::vec3_normalize(pb4::mat44_transform_dir(sep.model_to_world, {0.0f, 0.0f, -1.0f}));
    pb4::Vec3 ref_up = pb4::vec3_normalize(pb4::mat44_transform_dir(sep.model_to_world, {0.0f, 1.0f, 0.0f}));
    if (rb.spine1_idx >= 0) {
        pb4::Mat44 sp_model{};
        if (compute_bone_model_matrix_seh(sep, rb.spine1_idx, &sp_model)) {
            const pb4::Mat44 sp_world = pb4::mat44_mul(sp_model, sep.model_to_world);
            ref_fwd = pb4::vec3_normalize(pb4::mat44_transform_dir(sp_world, calib.spine1_local_fwd), ref_fwd);
            ref_up = pb4::vec3_normalize(pb4::mat44_transform_dir(sp_world, calib.spine1_local_up), ref_up);
        }
    }
    const pb4::Vec3 ref_right = pb4::vec3_normalize(pb4::vec3_cross(ref_up, ref_fwd), {1.0f, 0.0f, 0.0f});
    ref_up = pb4::vec3_normalize(pb4::vec3_cross(ref_fwd, ref_right), ref_up);

    const float comp_f = pb4::vec3_dot(desired, ref_fwd);
    const float comp_r = pb4::vec3_dot(desired, ref_right);
    const float comp_u = pb4::vec3_dot(desired, ref_up);

    constexpr float kMaxYawRad = 85.0f * pb4::kDegToRad;
    constexpr float kMaxPitchRad = 70.0f * pb4::kDegToRad;
    const float yaw = pb4::clampf(std::atan2(comp_r, comp_f), -kMaxYawRad, kMaxYawRad);
    const float horiz = std::sqrt(comp_f * comp_f + comp_r * comp_r);
    const float pitch = pb4::clampf(std::atan2(comp_u, (std::max)(1e-5f, horiz)), -kMaxPitchRad, kMaxPitchRad);

    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    pb4::Vec3 clamped_dir = pb4::vec3_add(
        pb4::vec3_scale(pb4::vec3_add(pb4::vec3_scale(ref_fwd, cy), pb4::vec3_scale(ref_right, sy)), cp),
        pb4::vec3_scale(ref_up, sp));
    clamped_dir = pb4::vec3_normalize(clamped_dir, desired);

    if (!calib.has_smoothed_dir) {
        calib.smoothed_world_dir = clamped_dir;
        calib.has_smoothed_dir = true;
    } else {
        const float alpha = 1.0f - std::exp(-12.0f * pb4::clampf(wall_dt, 0.001f, 0.05f));
        calib.smoothed_world_dir = pb4::vec3_normalize(
            pb4::vec3_add(pb4::vec3_scale(calib.smoothed_world_dir, 1.0f - alpha),
                          pb4::vec3_scale(clamped_dir, alpha)),
            clamped_dir);
    }
    const pb4::Vec3 target_dir = calib.smoothed_world_dir;

    const pb4::Vec3 head_fwd_world = pb4::vec3_normalize(
        pb4::mat44_transform_dir(head_world, calib.head_local_fwd), {0.0f, 0.0f, -1.0f});
    const pb4::Quat q_full = pb4::quat_from_to(head_fwd_world, target_dir);
    const pb4::Quat q_blended = pb4::quat_slerp(pb4::quat_identity(), q_full, pb4::clampf(strength, 0.0f, 1.0f));

    __try {
        const int32_t neck_slot = (rb.neck_idx >= 0) ? bone_to_active_slot(sep, rb.neck_idx) : -1;
        if (neck_slot >= 0) {
            pb4::Mat44 neck_model{};
            if (compute_bone_model_matrix_seh(sep, rb.neck_idx, &neck_model)) {
                const pb4::Mat44 neck_world = pb4::mat44_mul(neck_model, sep.model_to_world);
                const pb4::Quat q_neck = pb4::quat_slerp(pb4::quat_identity(), q_blended, 0.35f);
                float r_neck[3][3]{};
                pb4::quat_to_mat3x3(q_neck, r_neck);
                pb4::apply_world_delta_to_local(sep.local_mats[neck_slot], neck_world, r_neck);
            }
        }

        const int32_t head_slot = bone_to_active_slot(sep, rb.head_idx);
        if (head_slot >= 0) {
            pb4::Mat44 head_model2{};
            if (compute_bone_model_matrix_seh(sep, rb.head_idx, &head_model2)) {
                const pb4::Mat44 head_world2 = pb4::mat44_mul(head_model2, sep.model_to_world);
                const pb4::Vec3 head_fwd2 = pb4::vec3_normalize(
                    pb4::mat44_transform_dir(head_world2, calib.head_local_fwd), head_fwd_world);
                const pb4::Quat q_rem = pb4::quat_from_to(head_fwd2, target_dir);
                const float rem_blend = (neck_slot >= 0) ? pb4::clampf(strength, 0.0f, 1.0f) : pb4::clampf(strength, 0.0f, 1.0f);
                const pb4::Quat q_head = pb4::quat_slerp(pb4::quat_identity(), q_rem, rem_blend);
                float r_head[3][3]{};
                pb4::quat_to_mat3x3(q_head, r_head);
                pb4::apply_world_delta_to_local(sep.local_mats[head_slot], head_world2, r_head);
            }
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

void apply_bone_overrides_seh(const SceneEvalPointers& sep, const ResolvedBonesCache& rb,
                              const pb4::LuaBonesState& bones) {
    __try {
        for (int i = 0; i < pb4::kBoneSlotCount; ++i) {
            const int32_t b_idx = rb.slot_bone_idx[i];
            if (b_idx < 0) continue;
            const int32_t sl = bone_to_active_slot(sep, b_idx);
            if (sl < 0) continue;

            float pyr[3] = {bones.pyr_deg[i][0], bones.pyr_deg[i][1], bones.pyr_deg[i][2]};
            if (bones.anatomical_limits) {
                pb4::clamp_bone_pyr_anatomical(i, pyr);
            }
            if (std::fabs(pyr[0]) > 1e-3f || std::fabs(pyr[1]) > 1e-3f || std::fabs(pyr[2]) > 1e-3f) {
                float rot[3][3]{};
                pb4::euler_deg_to_mat3x3(pyr[0], pyr[1], pyr[2], rot);
                pb4::apply_local_prerot_3x3(sep.local_mats[sl], rot);
            }
            if (i == 0 && (std::fabs(bones.root_off[0]) > 1e-4f ||
                           std::fabs(bones.root_off[1]) > 1e-4f ||
                           std::fabs(bones.root_off[2]) > 1e-4f)) {
                sep.local_mats[sl].m[3][0] += bones.root_off[0];
                sep.local_mats[sl].m[3][1] += bones.root_off[1];
                sep.local_mats[sl].m[3][2] += bones.root_off[2];
            }
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

bool read_bone_world_matrix_seh(const SceneEvalPointers& sep, int32_t bone_idx, pb4::Mat44* out_world) {
    if (!out_world || bone_idx < 0) return false;
    pb4::Mat44 bm{};
    if (!compute_bone_model_matrix_seh(sep, bone_idx, &bm)) return false;
    *out_world = pb4::mat44_mul(bm, sep.model_to_world);
    return true;
}

void apply_ik_overrides_seh(const SceneEvalPointers& sep, const ResolvedBonesCache& rb,
                            const LookAtCalibration& calib, const pb4::LuaBonesState& bones) {
    bool any_ik = false;
    for (int c = 0; c < pb4::kIkChainCount; ++c) {
        if (bones.ik[c].active) {
            any_ik = true;
            break;
        }
    }
    if (!any_ik) return;

    auto vec_sub = [](const pb4::Vec3& a, const pb4::Vec3& b) -> pb4::Vec3 {
        return {a.x - b.x, a.y - b.y, a.z - b.z};
    };
    auto vec_add = [](const pb4::Vec3& a, const pb4::Vec3& b) -> pb4::Vec3 {
        return {a.x + b.x, a.y + b.y, a.z + b.z};
    };
    auto vec_scale = [](const pb4::Vec3& a, float s) -> pb4::Vec3 {
        return {a.x * s, a.y * s, a.z * s};
    };
    auto mat_pos = [](const pb4::Mat44& m) -> pb4::Vec3 {
        return {m.m[3][0], m.m[3][1], m.m[3][2]};
    };

    __try {
        pb4::Vec3 torso_fwd{sep.model_to_world.m[2][0], 0.0f, sep.model_to_world.m[2][2]};
        pb4::Mat44 sp_w{};
        if (rb.slot_bone_idx[2] >= 0 && read_bone_world_matrix_seh(sep, rb.slot_bone_idx[2], &sp_w)) {
            const pb4::Vec3 d = pb4::mat44_transform_dir(sp_w, calib.spine1_local_fwd);
            torso_fwd = {d.x, 0.0f, d.z};
        }
        torso_fwd = pb4::vec3_normalize(torso_fwd, {0.0f, 0.0f, 1.0f});

        pb4::Vec3 l_side = pb4::vec3_normalize(pb4::vec3_cross({0.0f, 1.0f, 0.0f}, torso_fwd), {1.0f, 0.0f, 0.0f});
        pb4::Mat44 l_sh{}, r_sh{};
        if (rb.slot_bone_idx[6] >= 0 && rb.slot_bone_idx[10] >= 0 &&
            read_bone_world_matrix_seh(sep, rb.slot_bone_idx[6], &l_sh) &&
            read_bone_world_matrix_seh(sep, rb.slot_bone_idx[10], &r_sh)) {
            const pb4::Vec3 diff = vec_sub(mat_pos(l_sh), mat_pos(r_sh));
            if (pb4::vec3_len(diff) > 0.05f) {
                l_side = pb4::vec3_normalize(diff, l_side);
            }
        }

        struct LimbSpec {
            int root_slot;
            int mid_slot;
            int end_slot;
            bool is_arm;
            bool is_left;
        };
        const LimbSpec limbs[4] = {
            {6, 7, 8, true, true},     // 0: L_Arm
            {10, 11, 12, true, false}, // 1: R_Arm
            {13, 14, 15, false, true}, // 2: L_Leg
            {16, 17, 18, false, false} // 3: R_Leg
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

            pb4::Mat44 root_w{}, mid_w{}, end_w{};
            if (!read_bone_world_matrix_seh(sep, b_root, &root_w) ||
                !read_bone_world_matrix_seh(sep, b_mid, &mid_w) ||
                !read_bone_world_matrix_seh(sep, b_end, &end_w)) {
                continue;
            }
            const pb4::Vec3 p_root = mat_pos(root_w);
            const pb4::Vec3 p_mid = mat_pos(mid_w);
            const pb4::Vec3 p_end = mat_pos(end_w);

            const pb4::Vec3 side_dir = sp.is_left ? l_side : vec_scale(l_side, -1.0f);
            const pb4::Vec3 bias = sp.is_arm
                ? vec_add(vec_scale(torso_fwd, -0.35f), vec_scale(side_dir, 0.25f))
                : vec_add(vec_scale(torso_fwd, 0.45f), vec_scale(side_dir, 0.15f));

            const pb4::Vec3 chord_dir = pb4::vec3_normalize(vec_sub(p_end, p_root), torso_fwd);
            const pb4::Vec3 bend = vec_sub(p_mid, p_root);
            const pb4::Vec3 bend_perp = vec_sub(bend, vec_scale(chord_dir, pb4::vec3_dot(bend, chord_dir)));
            pb4::Vec3 pole_hint = bias;
            if (pb4::vec3_len(bend_perp) > 0.02f) {
                pole_hint = vec_add(pb4::vec3_normalize(bend_perp, bias), bias);
            }
            pole_hint = pb4::vec3_normalize(pole_hint, bias);

            pb4::Vec3 p_mid_des{}, p_end_clamped{};
            if (!pb4::solve_two_bone_ik_world(
                    p_root, p_mid, p_end, bones.ik[c].world_pos, pole_hint,
                    bones.anatomical_limits, &p_mid_des, &p_end_clamped)) {
                continue;
            }

            const pb4::Quat q1 = pb4::quat_from_to(
                pb4::vec3_normalize(vec_sub(p_mid, p_root), {0.0f, -1.0f, 0.0f}),
                pb4::vec3_normalize(vec_sub(p_mid_des, p_root), {0.0f, -1.0f, 0.0f}));
            float r1[3][3]{};
            pb4::quat_to_mat3x3(q1, r1);
            pb4::apply_world_delta_to_local(sep.local_mats[root_sl], root_w, r1);

            pb4::Mat44 mid_w2{}, end_w2{};
            if (!read_bone_world_matrix_seh(sep, b_mid, &mid_w2) ||
                !read_bone_world_matrix_seh(sep, b_end, &end_w2)) {
                continue;
            }
            const pb4::Vec3 p_mid2 = mat_pos(mid_w2);
            const pb4::Vec3 p_end2 = mat_pos(end_w2);
            const pb4::Quat q2 = pb4::quat_from_to(
                pb4::vec3_normalize(vec_sub(p_end2, p_mid2), {0.0f, -1.0f, 0.0f}),
                pb4::vec3_normalize(vec_sub(p_end_clamped, p_mid2), {0.0f, -1.0f, 0.0f}));
            float r2[3][3]{};
            pb4::quat_to_mat3x3(q2, r2);
            pb4::apply_world_delta_to_local(sep.local_mats[mid_sl], mid_w2, r2);
        }

        // Chain 4: HeadAim (Neck 35% + Head 65%, clamped <= 75 deg when anatomical_limits is on).
        if (bones.ik[4].active && rb.slot_bone_idx[3] >= 0 && rb.slot_bone_idx[4] >= 0) {
            const int32_t neck_sl = bone_to_active_slot(sep, rb.slot_bone_idx[3]);
            const int32_t head_sl = bone_to_active_slot(sep, rb.slot_bone_idx[4]);
            pb4::Mat44 neck_w{}, head_w{};
            if (neck_sl >= 0 && head_sl >= 0 &&
                read_bone_world_matrix_seh(sep, rb.slot_bone_idx[3], &neck_w) &&
                read_bone_world_matrix_seh(sep, rb.slot_bone_idx[4], &head_w)) {
                const pb4::Vec3 head_pos = mat_pos(head_w);
                const pb4::Vec3 head_fwd = pb4::vec3_normalize(
                    pb4::mat44_transform_dir(head_w, calib.head_local_fwd), torso_fwd);
                pb4::Vec3 want_fwd = pb4::vec3_normalize(vec_sub(bones.ik[4].world_pos, head_pos), head_fwd);

                if (bones.anatomical_limits) {
                    pb4::Vec3 ref_fwd = torso_fwd;
                    pb4::Mat44 sp_w2{};
                    if (rb.slot_bone_idx[2] >= 0 && read_bone_world_matrix_seh(sep, rb.slot_bone_idx[2], &sp_w2)) {
                        ref_fwd = pb4::vec3_normalize(
                            pb4::mat44_transform_dir(sp_w2, calib.spine1_local_fwd), torso_fwd);
                    }
                    const float dot = pb4::clampf(pb4::vec3_dot(ref_fwd, want_fwd), -1.0f, 1.0f);
                    const float ang = std::acos(dot);
                    constexpr float kMaxHeadTurnRad = 75.0f * pb4::kDegToRad;
                    if (ang > kMaxHeadTurnRad && ang > 1e-4f) {
                        const pb4::Quat q_max = pb4::quat_slerp(
                            pb4::quat_identity(), pb4::quat_from_to(ref_fwd, want_fwd), kMaxHeadTurnRad / ang);
                        float rm[3][3]{};
                        pb4::quat_to_mat3x3(q_max, rm);
                        want_fwd = pb4::vec3_normalize({
                            ref_fwd.x * rm[0][0] + ref_fwd.y * rm[1][0] + ref_fwd.z * rm[2][0],
                            ref_fwd.x * rm[0][1] + ref_fwd.y * rm[1][1] + ref_fwd.z * rm[2][1],
                            ref_fwd.x * rm[0][2] + ref_fwd.y * rm[1][2] + ref_fwd.z * rm[2][2]
                        }, want_fwd);
                    }
                }

                const pb4::Quat q_total = pb4::quat_from_to(head_fwd, want_fwd);
                const pb4::Quat q_neck = pb4::quat_slerp(pb4::quat_identity(), q_total, 0.35f);
                float r_neck[3][3]{};
                pb4::quat_to_mat3x3(q_neck, r_neck);
                pb4::apply_world_delta_to_local(sep.local_mats[neck_sl], neck_w, r_neck);

                pb4::Mat44 head_w2{};
                if (read_bone_world_matrix_seh(sep, rb.slot_bone_idx[4], &head_w2)) {
                    const pb4::Vec3 head_fwd2 = pb4::vec3_normalize(
                        pb4::mat44_transform_dir(head_w2, calib.head_local_fwd), head_fwd);
                    const pb4::Quat q_head = pb4::quat_from_to(head_fwd2, want_fwd);
                    float r_head[3][3]{};
                    pb4::quat_to_mat3x3(q_head, r_head);
                    pb4::apply_world_delta_to_local(sep.local_mats[head_sl], head_w2, r_head);
                }
            }
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

bool capture_bone_world_post_seh(void* scene, const ResolvedBonesCache& rb,
                                 int selected_slot, BoneWorldSnapshot* out) {
    SceneEvalPointers sep{};
    if (!read_scene_eval_pointers_seh(scene, &sep) || !sep.model_mats) return false;
    std::memset(out, 0, sizeof(*out));
    out->resolved_count = rb.resolved_count;
    out->selected_slot = pb4::clampi(selected_slot, 0, pb4::kBoneSlotCount - 1);
    out->sel_x = {1.0f, 0.0f, 0.0f};
    out->sel_y = {0.0f, 1.0f, 0.0f};
    out->sel_z = {0.0f, 0.0f, 1.0f};

    __try {
        for (int i = 0; i < pb4::kBoneSlotCount; ++i) {
            const int32_t b_idx = rb.slot_bone_idx[i];
            const int32_t sl = (b_idx >= 0) ? bone_to_active_slot(sep, b_idx) : -1;
            if (sl < 0) continue;
            const pb4::Mat44 mw = pb4::mat44_mul(sep.model_mats[sl], sep.model_to_world);
            out->positions[i] = {mw.m[3][0], mw.m[3][1], mw.m[3][2]};
            if (i == out->selected_slot) {
                out->sel_x = pb4::vec3_normalize({mw.m[0][0], mw.m[0][1], mw.m[0][2]}, out->sel_x);
                out->sel_y = pb4::vec3_normalize({mw.m[1][0], mw.m[1][1], mw.m[1][2]}, out->sel_y);
                out->sel_z = pb4::vec3_normalize({mw.m[2][0], mw.m[2][1], mw.m[2][2]}, out->sel_z);
            }
        }
        out->valid = true;
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        out->valid = false;
        return false;
    }
}

void detour_local_to_model(void* scene, float dt) {
    if (!scene || !is_kliff_model(scene)) {
        g_hook_local_to_model.original()(scene, dt);
        return;
    }

    SceneEvalPointers sep{};
    const char* fail_reason = nullptr;
    if (!read_scene_eval_pointers_seh(scene, &sep, &fail_reason)) {
        if (fail_reason) {
            g_local_to_model_fail_reason.store(fail_reason, std::memory_order_relaxed);
        }
        g_hook_local_to_model.original()(scene, dt);
        return;
    }

    ResolvedBonesCache rb_copy{};
    pb4::LuaBonesState bones_copy{};
    LookAtCalibration calib_copy{};
    {
        std::lock_guard<std::mutex> lk(g_bones_mutex);
        rb_copy = g_resolved_bones;
        bones_copy = g_lua_bones;
        calib_copy = g_look_calib;
    }

    bool newly_resolved = false;
    if (rb_copy.skeleton != sep.skeleton) {
        resolve_skeleton_bones_seh(sep, &rb_copy);
        rb_copy.logged_once = false;
        newly_resolved = true;
    }

    const int look_mode = g_look_at_mode.load(std::memory_order_relaxed);
    const float look_str = g_look_at_strength.load(std::memory_order_relaxed);
    if ((look_mode == 2 || look_mode == 3) && look_str > 0.001f && rb_copy.head_idx >= 0) {
        float cam[3]{};
        if (read_camera_world_pos(cam)) {
            apply_procedural_lookat_seh(sep, rb_copy, calib_copy, {cam[0], cam[1], cam[2]},
                                        look_str, g_wall_dt.load(std::memory_order_relaxed));
        }
    } else {
        calib_copy.has_smoothed_dir = false;
    }

    if (bones_copy.has_any_override()) {
        apply_bone_overrides_seh(sep, rb_copy, bones_copy);
        apply_ik_overrides_seh(sep, rb_copy, calib_copy, bones_copy);
    }

    {
        std::lock_guard<std::mutex> lk(g_bones_mutex);
        if (newly_resolved) {
            g_resolved_bones = rb_copy;
        }
        g_look_calib.smoothed_world_dir = calib_copy.smoothed_world_dir;
        g_look_calib.has_smoothed_dir = calib_copy.has_smoothed_dir;
    }

    g_hook_local_to_model.original()(scene, dt);

    bool captured_waist = false;
    pb4::Vec3 waist_pos{0.0f, 0.0f, 0.0f};
    if (g_gizmo_active.load(std::memory_order_relaxed)) {
        BoneWorldSnapshot world_out{};
        if (capture_bone_world_post_seh(scene, rb_copy, bones_copy.selected_slot, &world_out)) {
            if (world_out.valid && rb_copy.slot_bone_idx[0] >= 0) {
                const pb4::Vec3& p0 = world_out.positions[0];
                if (std::isfinite(p0.x) && std::isfinite(p0.y) && std::isfinite(p0.z) &&
                    (std::fabs(p0.x) > 1e-4f || std::fabs(p0.y) > 1e-4f || std::fabs(p0.z) > 1e-4f)) {
                    waist_pos = p0;
                    captured_waist = true;
                }
            }
            std::lock_guard<std::mutex> lk(g_bones_mutex);
            world_out.seq = g_bone_world_snap.seq + 1;
            g_bone_world_snap = world_out;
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
        std::lock_guard<std::mutex> lk(g_kliff_waist_mutex);
        g_kliff_waist_pos = waist_pos;
        g_kliff_waist_valid.store(true, std::memory_order_release);
    }
}

// ---- Character movement & rotation via CDAL IDs + verified 1.0.0.3850 slots ----

uint8_t* player_movement() {
    if (!g_feat_move.is_on()) return nullptr;
    uint8_t* actor = get_controlled_actor_raw();
    if (!actor) return nullptr;
    __try {
        uint8_t* blk = *reinterpret_cast<uint8_t**>(actor + g_off_components);
        if (!blk) return nullptr;
        uint8_t* m = *reinterpret_cast<uint8_t**>(blk + g_off_transform_sync);
        if (!m) return nullptr;
        return (*reinterpret_cast<uint8_t**>(m + kMoveOwner) == actor) ? m : nullptr;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return nullptr;
    }
}

void refuse_move(const char* why) {
    g_dirty_turn = false;
    g_dirty_move = false;
    if (++g_turn_refusals <= 5) {
        log_msg(BSX_LOG_WARN, "turn / move not written: %s", why);
    }
}

bool ensure_base(uint8_t* m) {
    if (g_have_base) {
        if (m == g_base_m) return true;
        refuse_move("controlled actor changed during photo session");
        return false;
    }
    if (m[kRotPriority] != 16 || m[kPosPriority] != 15) {
        refuse_move("pending request active or unexpected movement slot state");
        return false;
    }
    const auto* q = reinterpret_cast<const float*>(m + kMoveRot);
    const float n = q[1] * q[1] + q[3] * q[3];
    if (!(std::fabs(q[0]) < 1e-3f && std::fabs(q[2]) < 1e-3f && std::fabs(n - 1.0f) < 1e-2f)) {
        refuse_move("current facing is not a vertical yaw rotation");
        return false;
    }
    const auto* p = reinterpret_cast<const float*>(m + kMovePos);
    if (!(std::fabs(p[0]) <= kCell && std::fabs(p[2]) <= kCell && std::fabs(p[1]) < 1e5f)) {
        refuse_move("current position is outside expected cell bounds");
        return false;
    }
    g_base_yaw = 2.0f * std::atan2(q[1], q[3]);
    std::memcpy(g_base_pos, p, 16);
    g_base_m = m;
    g_have_base = true;
    log_msg(BSX_LOG_INFO, "session base: yaw=%.1f deg pos=(%.2f, %.2f, %.2f)",
            g_base_yaw * 57.29578f, p[0], p[1], p[2]);
    return true;
}

void flush_move() {
    if (!g_dirty_move || !g_feat_move.is_on()) return;
    uint8_t* m = player_movement();
    if (!m) {
        refuse_move("player movement component unavailable");
        return;
    }
    __try {
        if (g_have_base && m[kPosPriority] != 15) return;
        if (!ensure_base(m)) return;
        if (m[kExtraOn] != 0) {
            refuse_move("position request with extra data is active");
            return;
        }
        uint8_t* owner = *reinterpret_cast<uint8_t**>(m + kMoveOwner);
        uint8_t* blk = owner ? *reinterpret_cast<uint8_t**>(owner + g_off_components) : nullptr;
        uint8_t* link = blk ? *reinterpret_cast<uint8_t**>(blk + kAttachLink) : nullptr;
        if (!link || *reinterpret_cast<uint32_t*>(link + kAttachFlag) != 0) {
            refuse_move("character is mounted or attached");
            return;
        }
        float b[3];
        std::memcpy(b, g_base_pos, 12);
        const float s = std::sin(g_base_yaw);
        const float c = std::cos(g_base_yaw);
        const float nx = b[0] + g_want_right * c + g_want_fwd * s;
        const float nz = b[2] - g_want_right * s + g_want_fwd * c;
        if (std::fabs(nx) > kCell - 1.0f || std::fabs(nz) > kCell - 1.0f ||
            (nx < 0.0f) != (b[0] < 0.0f) || (nz < 0.0f) != (b[2] < 0.0f)) {
            g_dirty_move = false;
            if (++g_edge_refusals <= 3) log_msg(BSX_LOG_WARN, "move skipped near map cell boundary");
            return;
        }
        uint8_t slot[16];
        std::memcpy(slot, g_base_pos, 16);
        std::memcpy(slot, &nx, 4);
        std::memcpy(slot + 8, &nz, 4);
        std::memcpy(m + kPosSlot, slot, 16);
        m[kPosFlagA] = 0;
        m[kPosFlagB] = 0;
        m[kPosPriority] = 4;
        g_dirty_move = false;
        ++g_move_writes;
        if (g_move_logs++ < 12) {
            log_msg(BSX_LOG_DEBUG, "move #%ld: right=%.2f m fwd=%.2f m", g_move_writes, g_want_right, g_want_fwd);
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        refuse_move("memory fault in flush_move");
    }
}

void flush_turn() {
    if (!g_dirty_turn || !g_feat_move.is_on()) return;
    uint8_t* m = player_movement();
    if (!m) {
        refuse_move("player movement component unavailable");
        return;
    }
    __try {
        if (g_have_base && m[kRotPriority] != 16) return;
        if (!ensure_base(m)) return;
        const float half = (g_base_yaw + g_want_deg * 0.01745329252f) * 0.5f;
        const float q[4] = {0.0f, std::sin(half), 0.0f, std::cos(half)};
        if (g_set_pending_rotation) {
            g_set_pending_rotation(m, q, 5, 0);
        } else {
            auto* slot = reinterpret_cast<float*>(m + kRotSlot);
            slot[0] = q[0];
            slot[1] = q[1];
            slot[2] = q[2];
            slot[3] = q[3];
            m[kRotFlag] = 0;
            m[kRotPriority] = 5;
        }
        g_dirty_turn = false;
        ++g_turn_writes;
        if (g_turn_logs++ < 12) {
            log_msg(BSX_LOG_DEBUG, "turn #%ld: yaw=%.1f deg", g_turn_writes, g_want_deg);
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        refuse_move("memory fault in flush_turn");
    }
}

void request_turn(float deg) {
    g_want_deg = deg;
    g_dirty_turn = true;
    flush_turn();
}

void request_move(float right, float fwd) {
    g_want_right = right;
    g_want_fwd = fwd;
    g_dirty_move = true;
    flush_move();
}

void session_start() {
    if (!g_dirty_turn && !g_dirty_move) {
        g_have_base = false;
        g_base_m = nullptr;
        g_want_deg = 0.0f;
        g_want_right = 0.0f;
        g_want_fwd = 0.0f;
    }
}

// ---- Optional dynamic FAPS.asi (Faps_GetApi(2)) fallback adapter ----

void probe_faps_once() {
    if (g_faps_probed) return;
    g_faps_probed = true;
    if (!g_cfg_faps_adapter) return;
    const HMODULE mod = ::GetModuleHandleW(L"FAPS.asi");
    if (!mod) {
        log_msg(BSX_LOG_INFO, "FAPS.asi not loaded; using native CDAL/BSX pose engine");
        return;
    }
    const auto get_api = reinterpret_cast<FapsGetApiFn>(
        reinterpret_cast<void (*)()>(::GetProcAddress(mod, "Faps_GetApi")));
    if (!get_api) {
        log_msg(BSX_LOG_WARN, "FAPS.asi loaded but export Faps_GetApi not found");
        return;
    }
    __try {
        g_faps_api = get_api(2);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        g_faps_api = nullptr;
        log_msg(BSX_LOG_WARN, "Faps_GetApi(2) faulted; FAPS adapter disabled");
        return;
    }
    if (!g_faps_api) {
        log_msg(BSX_LOG_WARN, "Faps_GetApi(2) returned NULL; incompatible FAPS version");
        return;
    }
    g_faps_available = true;
    log_msg(BSX_LOG_INFO, "FAPS.asi detected via Faps_GetApi(2)");
}

void trigger_faps_selection() {
    probe_faps_once();
    if (!g_faps_available || !g_faps_api) return;
#if PHOTO_POSE_HAS_FAPS_SDK
    if (!g_feat_poses.is_on()) {
        const auto* faps = static_cast<const FapsApiV2*>(g_faps_api);
        const pt::Pose& p = pg::CurrentPose();
        const char* expr = pg::CurrentEmotionName();
        if (faps->play_pack) faps->play_pack(p.clip_path);
        if (faps->add_expression && expr) faps->add_expression(expr);
        g_faps_playing = true;
    }
#else
    g_faps_playing = false;
#endif
}

void stop_faps_if_active() {
    if (!g_faps_available || !g_faps_api || !g_faps_playing) return;
#if PHOTO_POSE_HAS_FAPS_SDK
    const auto* faps = static_cast<const FapsApiV2*>(g_faps_api);
    if (faps->stop) faps->stop();
#endif
    g_faps_playing = false;
}

// ---- Overlay panel helpers ----

std::vector<char> build_category_combo() {
    std::vector<char> buf;
    for (int i = 0; i < pt::kFamilyCount; ++i) {
        const char* s = pt::kFamilies[i];
        buf.insert(buf.end(), s, s + std::strlen(s) + 1);
    }
    buf.push_back('\0');
    return buf;
}

std::vector<char> build_expression_combo() {
    std::vector<char> buf;
    for (int i = 0; i < pg::kEmotionCount; ++i) {
        const char* s = pg::kEmotions[i];
        buf.insert(buf.end(), s, s + std::strlen(s) + 1);
    }
    buf.push_back('\0');
    return buf;
}

void refresh_overlay_widgets() {
    if (!g_ui || !g_panel_id || g_unloading.load(std::memory_order_acquire)) return;

    char buf[128];
    const char* pose_state = pg::g.posePaused ? g_strings->pose_paused
                                              : (pg::g.poseActive ? g_strings->pose_active : g_strings->pose_idle);
    std::snprintf(buf, sizeof(buf), "Photo: %s | %s: %s | %s: %s",
                  pg::g.open ? g_strings->photo_open : g_strings->photo_closed,
                  g_strings->toggle_page,
                  pg::g.page ? g_strings->page_poses : g_strings->page_camera,
                  g_strings->page_poses,
                  pose_state);
    (void)g_ui->set_text(g_ui->context, g_panel_id, g_w_status, buf);

    std::snprintf(buf, sizeof(buf), "Yaw: %.1f deg | X: %.2f m | Z: %.2f m",
                  pg::g.turnDeg, pg::g.moveRight, pg::g.moveFwd);
    (void)g_ui->set_text(g_ui->context, g_panel_id, g_w_xform, buf);

    const pt::Pose& p = pg::CurrentPose();
    const int count = pg::PoseCountIn(pg::g.cat);
    if (!g_active_clip_override.empty()) {
        std::snprintf(buf, sizeof(buf), "Pose: %s", g_active_clip_override.c_str());
    } else if (p.variant) {
        std::snprintf(buf, sizeof(buf), "Pose: %s %d (%d/%d)", p.label, p.variant, pg::g.pose + 1, count);
    } else {
        std::snprintf(buf, sizeof(buf), "Pose: %s (%d/%d)", p.label, pg::g.pose + 1, count);
    }
    (void)g_ui->set_text(g_ui->context, g_panel_id, g_w_pose_text, buf);

    (void)g_ui->set_value(g_ui->context, g_panel_id, g_w_cat, 0, 0.0f, pg::g.cat);
    (void)g_ui->set_value(g_ui->context, g_panel_id, g_w_freeze, pg::g.posePaused ? 1 : 0, 0.0f, 0);
    (void)g_ui->set_value(g_ui->context, g_panel_id, g_w_expr, 0, 0.0f, pg::g.expr);
    (void)g_ui->set_value(g_ui->context, g_panel_id, g_w_look, 0, 0.0f, pg::g.look);
    (void)g_ui->set_value(g_ui->context, g_panel_id, g_w_yaw, 0, pg::ClampFloat(pg::g.turnDeg, -180.0f, 180.0f), 0);
    (void)g_ui->set_value(g_ui->context, g_panel_id, g_w_right, 0, pg::ClampFloat(pg::g.moveRight, -4.0f, 4.0f), 0);
    (void)g_ui->set_value(g_ui->context, g_panel_id, g_w_fwd, 0, pg::ClampFloat(pg::g.moveFwd, -4.0f, 4.0f), 0);

    std::snprintf(buf, sizeof(buf), "dt=0 Probe: Game %llu/%llu | Field %llu/%llu",
                  static_cast<unsigned long long>(g_game_update_dt_zero.load()),
                  static_cast<unsigned long long>(g_game_update_total.load()),
                  static_cast<unsigned long long>(g_field_time_dt_zero.load()),
                  static_cast<unsigned long long>(g_field_time_total.load()));
    (void)g_ui->set_text(g_ui->context, g_panel_id, g_w_probe_tick, buf);

    std::snprintf(buf, sizeof(buf), "Pose Upload (1906): %llu (dt=0: %llu)",
                  static_cast<unsigned long long>(g_pose_upload_total.load()),
                  static_cast<unsigned long long>(g_pose_upload_dt_zero.load()));
    (void)g_ui->set_text(g_ui->context, g_panel_id, g_w_probe_pose, buf);

    std::snprintf(buf, sizeof(buf), "P:%d E:%d L:%d WS:%d C:%d (%d/%d) FAPS:%d",
                  g_feat_poses.is_on() ? 1 : 0,
                  g_feat_expr.is_on() ? 1 : 0,
                  g_feat_lookat.is_on() ? 1 : 0,
                  g_feat_world_speed.is_on() ? 1 : 0,
                  g_feat_cloth.is_on() ? 1 : 0,
                  g_lookat_seen.load() ? 1 : 0,
                  g_eyeat_seen.load() ? 1 : 0,
                  g_faps_available ? 1 : 0);
    (void)g_ui->set_text(g_ui->context, g_panel_id, g_w_native_status, buf);
}

// ---- Bidirectional data/ INI file sync (zero Lua reload) ----

bool is_safe_folder_name(const std::string& folder) {
    if (folder.empty() || folder.size() >= 120) return false;
    if (folder.find("..") != std::string::npos) return false;
    for (unsigned char ch : folder) {
        if (ch < 0x20 || ch > 0x7E) return false;
        if (ch == '/' || ch == '\\' || ch == ':') return false;
    }
    return true;
}

void ensure_dir_exists(const std::wstring& path) {
    if (!::CreateDirectoryW(path.c_str(), nullptr)) {
        const DWORD err = ::GetLastError();
        if (err != ERROR_ALREADY_EXISTS) {
            log_msg(BSX_LOG_WARN, "CreateDirectoryW failed (err=%lu)", static_cast<unsigned long>(err));
        }
    }
}

void init_sync_paths() {
    g_sync_paths_ready = false;
    if (!g_cfg_sync_enabled) return;

    const std::string folder = is_safe_folder_name(g_cfg_sync_folder) ? g_cfg_sync_folder : std::string("photo_studio_pose");
    wchar_t exe_buf[MAX_PATH]{};
    const DWORD n = ::GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        log_msg(BSX_LOG_WARN, "GetModuleFileNameW failed; file sync disabled");
        return;
    }
    std::wstring exe_dir(exe_buf, n);
    const size_t slash = exe_dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return;
    exe_dir.resize(slash);

    int wlen = ::MultiByteToWideChar(CP_UTF8, 0, folder.c_str(), static_cast<int>(folder.size()), nullptr, 0);
    if (wlen <= 0) return;
    std::wstring wfolder(static_cast<size_t>(wlen), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, folder.c_str(), static_cast<int>(folder.size()), &wfolder[0], wlen);

    const std::wstring dir_bsx = exe_dir + L"\\BSX";
    const std::wstring dir_scripts = dir_bsx + L"\\scripts";
    const std::wstring dir_mod = dir_scripts + L"\\" + wfolder;
    const std::wstring dir_data = dir_mod + L"\\data";
    ensure_dir_exists(dir_bsx);
    ensure_dir_exists(dir_scripts);
    ensure_dir_exists(dir_mod);
    ensure_dir_exists(dir_data);

    g_sync_data_dir = dir_data;
    g_lua_to_bridge_path = dir_data + L"\\lua_to_bridge.ini";
    g_bridge_to_lua_path = dir_data + L"\\bridge_to_lua.ini";
    g_bridge_to_lua_tmp_path = dir_data + L"\\.bridge_to_lua.tmp";
    g_lua_bones_path = dir_data + L"\\lua_bones.ini";
    g_bridge_bones_path = dir_data + L"\\bridge_bones.ini";
    g_bridge_bones_tmp_path = dir_data + L"\\.bridge_bones.tmp";

    // Remove stale IPC files from any prior process (never touch bookmarks.json or custom_poses.json).
    ::DeleteFileW(g_lua_to_bridge_path.c_str());
    ::DeleteFileW(g_bridge_to_lua_path.c_str());
    ::DeleteFileW(g_bridge_to_lua_tmp_path.c_str());
    ::DeleteFileW(g_lua_bones_path.c_str());
    ::DeleteFileW(g_bridge_bones_path.c_str());
    ::DeleteFileW(g_bridge_bones_tmp_path.c_str());

    g_last_lua_mtime = FILETIME{};
    g_last_lua_size_lo = 0;
    g_last_lua_size_hi = 0;
    g_have_lua_file_stat = false;
    g_last_bones_mtime = FILETIME{};
    g_last_bones_size_lo = 0;
    g_last_bones_size_hi = 0;
    g_have_bones_file_stat = false;
    g_have_bones_pushed_data = false;
    g_last_bones_parsed_seq = 0;
    g_have_bones_parsed_seq = false;
    g_last_cloth_reset_seq = 0;
    g_last_ram_pose_seq = 0;
    g_ack_lua_seq = 0;
    g_last_lua_session_id.clear();
    g_logged_gizmo_on = false;
    g_logged_bones_written = false;
    g_sync_paths_ready = true;
}

std::string sanitize_ini_value(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (c == '\r' || c == '\n') continue;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

bool snapshot_differs(const SyncSnapshot& a, const SyncSnapshot& b) {
    return a.cat != b.cat || a.pose != b.pose || a.expr != b.expr || a.look != b.look ||
           std::fabs(a.yaw - b.yaw) > 1e-3f || std::fabs(a.ox - b.ox) > 1e-3f ||
           std::fabs(a.oz - b.oz) > 1e-3f ||
           std::fabs(a.pose_time_sec - b.pose_time_sec) > 0.01f ||
           std::fabs(a.pose_duration_sec - b.pose_duration_sec) > 0.01f ||
           a.photo_active != b.photo_active ||
           a.bridge_ready != b.bridge_ready || a.pose_active != b.pose_active ||
           a.pose_paused != b.pose_paused || a.world_speed_ready != b.world_speed_ready ||
           a.cloth_ready != b.cloth_ready || a.pose_stop_seq != b.pose_stop_seq ||
           a.ack_lua_seq != b.ack_lua_seq || a.bridge_event_seq != b.bridge_event_seq ||
           a.ack_session_id != b.ack_session_id ||
           a.clip_path != b.clip_path || a.last_clip_status != b.last_clip_status ||
           a.last_clip_error != b.last_clip_error;
}

bool write_bridge_file_atomic(const SyncSnapshot& cur) {
    if (!g_sync_paths_ready) return false;
    const std::string clip_clean = sanitize_ini_value(cur.clip_path);
    const std::string err_clean = sanitize_ini_value(cur.last_clip_error);
    const std::string sid_clean = sanitize_ini_value(cur.ack_session_id);
    char buf[2048];
    const int len = std::snprintf(
        buf, sizeof(buf),
        "[PhotoPoseSync]\r\n"
        "SyncSource=plugin\r\n"
        "BridgeEventSeq=%llu\r\n"
        "AckLuaSeq=%llu\r\n"
        "AckSessionId=%s\r\n"
        "BridgeReady=%d\r\n"
        "PhotoModeActive=%d\r\n"
        "WorldSpeedReady=%d\r\n"
        "ClothReady=%d\r\n"
        "CategoryIdx=%d\r\n"
        "PoseIdx=%d\r\n"
        "ExpressionIdx=%d\r\n"
        "LookAtIdx=%d\r\n"
        "YawDeg=%.3f\r\n"
        "OffsetX=%.3f\r\n"
        "OffsetZ=%.3f\r\n"
        "PoseActive=%d\r\n"
        "PosePaused=%d\r\n"
        "PoseStopSeq=%u\r\n"
        "PoseTimeSec=%.3f\r\n"
        "PoseDurationSec=%.3f\r\n"
        "ClipPath=%s\r\n"
        "LastClipStatus=%s\r\n"
        "LastClipError=%s\r\n",
        static_cast<unsigned long long>(cur.bridge_event_seq),
        static_cast<unsigned long long>(cur.ack_lua_seq),
        sid_clean.c_str(),
        cur.bridge_ready,
        cur.photo_active,
        cur.world_speed_ready,
        cur.cloth_ready,
        cur.cat,
        cur.pose,
        cur.expr,
        cur.look,
        cur.yaw,
        cur.ox,
        cur.oz,
        cur.pose_active,
        cur.pose_paused,
        cur.pose_stop_seq,
        cur.pose_time_sec,
        cur.pose_duration_sec,
        clip_clean.c_str(),
        cur.last_clip_status.c_str(),
        err_clean.c_str());
    if (len <= 0 || len >= static_cast<int>(sizeof(buf))) return false;

    HANDLE h = ::CreateFileW(g_bridge_to_lua_tmp_path.c_str(), GENERIC_WRITE, 0, nullptr,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok_write = ::WriteFile(h, buf, static_cast<DWORD>(len), &written, nullptr);
    ::CloseHandle(h);
    if (!ok_write || written != static_cast<DWORD>(len)) {
        ::DeleteFileW(g_bridge_to_lua_tmp_path.c_str());
        return false;
    }
    if (!::MoveFileExW(g_bridge_to_lua_tmp_path.c_str(), g_bridge_to_lua_path.c_str(),
                       MOVEFILE_REPLACE_EXISTING)) {
        ::DeleteFileW(g_bridge_to_lua_tmp_path.c_str());
        return false;
    }
    return true;
}

void push_sync_to_lua_ex(bool force, bool bridge_ready) {
    if (!g_cfg_sync_enabled || !g_sync_paths_ready) return;
    if (g_applying_from_lua && !force) return;

    if (g_cpp_event_pending) {
        ++g_bridge_event_seq;
        g_cpp_event_pending = false;
    }

    SyncSnapshot cur{};
    cur.cat = pg::g.cat;
    cur.pose = pg::g.pose;
    cur.expr = pg::g.expr;
    cur.look = pg::g.look;
    cur.yaw = pg::g.turnDeg;
    cur.ox = pg::g.moveRight;
    cur.oz = pg::g.moveFwd;
    cur.pose_time_sec = g_pose_time_sec.load(std::memory_order_relaxed);
    cur.pose_duration_sec = g_pose_duration_sec.load(std::memory_order_relaxed);
    cur.photo_active = pg::g.open ? 1 : 0;
    cur.bridge_ready = bridge_ready ? 1 : 0;
    cur.world_speed_ready = g_feat_world_speed.is_on() ? 1 : 0;
    cur.cloth_ready = g_feat_cloth.is_on() ? 1 : 0;
    cur.pose_active = pg::g.poseActive ? 1 : 0;
    cur.pose_paused = pg::g.posePaused ? 1 : 0;
    cur.pose_stop_seq = pg::g.poseStopSeq;
    cur.ack_lua_seq = g_ack_lua_seq;
    cur.bridge_event_seq = g_bridge_event_seq;
    cur.ack_session_id = g_last_lua_session_id;
    cur.clip_path = effective_clip_path() ? effective_clip_path() : "";
    cur.last_clip_status = g_last_clip_status;
    cur.last_clip_error = g_last_clip_error;
    cur.valid = true;

    if (force || !g_last_pushed.valid || snapshot_differs(cur, g_last_pushed)) {
        if (write_bridge_file_atomic(cur)) {
            g_last_pushed = cur;
            g_sync_dirty = false;
            g_last_push_frame = g_frame_count;
        }
    }
}

void push_sync_to_lua(bool force) {
    push_sync_to_lua_ex(force, true);
}

void schedule_selection_effects(bool pose_restart_needed, bool expr_changed, bool look_changed) {
    if (pose_restart_needed) {
        if (pg::g.poseActive) g_pose_play_requested = true;
        trigger_faps_selection();
    }
    if (expr_changed) {
        g_requested_expr_idx = pg::g.expr;
        g_expr_apply_requested = true;
        trigger_faps_selection();
    }
    if (look_changed) {
        g_look_at_mode.store(pg::ClampInt(pg::g.look, 0, pg::kLookCount - 1), std::memory_order_release);
    }
    g_pose_paused.store(pg::g.posePaused, std::memory_order_release);
}

std::string trim_ascii(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r')) ++start;
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r')) --end;
    return s.substr(start, end - start);
}

struct LuaUiRamBaseline {
    bool has_p1 = false;
    bool p1_wf = false;
    float p1_ws = 1.0f;

    bool has_p2 = false;
    float p2_pose_speed = 1.0f;
    float p2_timeline = 0.0f;
    bool p2_pose_paused = false;
    int p2_expr = 0;
    int p2_look = 0;
    float p2_look_str = 100.0f;
    bool p2_hide_props = false;
    float p2_yaw = 0.0f;

    bool has_p4 = false;
    bool has_p4_ws = false;
    bool p4_wf = false;
    float p4_ws = 1.0f;
    bool p4_show_gizmo = false;
    int p4_bone = 4;
    float p4_pitch = 0.0f;
    float p4_yaw = 0.0f;
    float p4_roll = 0.0f;
    float p4_rx = 0.0f;
    float p4_ry = 0.0f;
    float p4_rz = 0.0f;

    bool has_p5 = false;
    bool p5_freeze = false;
    bool p5_wind_ov = false;
    float p5_wind_dir = 0.0f;
    float p5_wind_spd = 0.0f;
    float p5_wind_lift = 0.0f;
    bool p5_grav_ov = false;
    float p5_grav_scale = 1.0f;
};

pb4::TitleResetGate g_title_reset_gate{};
LuaUiRamBaseline g_ram_ui{};
uint32_t g_last_ram_scrub_seq = 0;
uint32_t g_last_ram_ik_seq = 0;

void reset_lua_ui_baselines() {
    g_ram_ui = LuaUiRamBaseline{};
    g_last_ram_scrub_seq = 0;
    g_last_ram_ik_seq = 0;
}

void sync_ram_sync_baselines(float scrub_norm) {
    g_ram_ui.p1_wf = g_world_frozen.load(std::memory_order_relaxed);
    g_ram_ui.p1_ws = g_world_speed.load(std::memory_order_relaxed);
    g_ram_ui.p4_wf = g_ram_ui.p1_wf;
    g_ram_ui.p4_ws = g_ram_ui.p1_ws;

    g_ram_ui.p2_pose_speed = g_pose_speed.load(std::memory_order_relaxed);
    g_ram_ui.p2_timeline = scrub_norm;
    g_ram_ui.p2_pose_paused = pg::g.posePaused;
    g_ram_ui.p2_expr = pg::g.expr;
    g_ram_ui.p2_look = pg::g.look;
    g_ram_ui.p2_look_str = g_look_at_strength.load(std::memory_order_relaxed) * 100.0f;
    g_ram_ui.p2_hide_props = g_hide_idle_props.load(std::memory_order_relaxed);
    g_ram_ui.p2_yaw = pg::g.turnDeg;

    g_ram_ui.p5_freeze = g_cloth_freeze.load(std::memory_order_relaxed);
    g_ram_ui.p5_wind_ov = g_cloth_wind_override.load(std::memory_order_relaxed);
    g_ram_ui.p5_wind_dir = g_cloth_wind_dir_deg.load(std::memory_order_relaxed);
    g_ram_ui.p5_wind_spd = g_cloth_wind_speed.load(std::memory_order_relaxed);
    g_ram_ui.p5_wind_lift = g_cloth_wind_lift.load(std::memory_order_relaxed);
    g_ram_ui.p5_grav_ov = g_cloth_gravity_override.load(std::memory_order_relaxed);
    g_ram_ui.p5_grav_scale = g_cloth_gravity_scale.load(std::memory_order_relaxed);
}

void sync_ram_bones_baselines(const pb4::LuaBonesState& b) {
    const int slot = pb4::clampi(b.selected_slot, 0, pb4::kBoneSlotCount - 1);
    g_ram_ui.p4_show_gizmo = b.gizmo_active;
    g_ram_ui.p4_bone = slot;
    g_ram_ui.p4_pitch = b.pyr_deg[slot][0];
    g_ram_ui.p4_yaw = b.pyr_deg[slot][1];
    g_ram_ui.p4_roll = b.pyr_deg[slot][2];
    g_ram_ui.p4_rx = b.root_off[0];
    g_ram_ui.p4_ry = b.root_off[1];
    g_ram_ui.p4_rz = b.root_off[2];
}

void poll_sync_from_lua() {
    if (!g_cfg_sync_enabled || !g_sync_paths_ready) return;

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!::GetFileAttributesExW(g_lua_to_bridge_path.c_str(), GetFileExInfoStandard, &fad)) {
        return;
    }
    if (g_have_lua_file_stat &&
        fad.ftLastWriteTime.dwLowDateTime == g_last_lua_mtime.dwLowDateTime &&
        fad.ftLastWriteTime.dwHighDateTime == g_last_lua_mtime.dwHighDateTime &&
        fad.nFileSizeLow == g_last_lua_size_lo &&
        fad.nFileSizeHigh == g_last_lua_size_hi) {
        return;
    }

    HANDLE h = ::CreateFileW(g_lua_to_bridge_path.c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;

    char raw[8192];
    DWORD bytes_read = 0;
    const BOOL ok_read = ::ReadFile(h, raw, sizeof(raw) - 1, &bytes_read, nullptr);
    ::CloseHandle(h);
    if (!ok_read || bytes_read == 0) return;
    raw[bytes_read] = '\0';

    g_last_lua_mtime = fad.ftLastWriteTime;
    g_last_lua_size_lo = fad.nFileSizeLow;
    g_last_lua_size_hi = fad.nFileSizeHigh;
    g_have_lua_file_stat = true;

    int cat = pg::g.cat;
    int pose = pg::g.pose;
    int expr = pg::g.expr;
    int look = pg::g.look;
    float yaw = pg::g.turnDeg;
    float ox = pg::g.moveRight;
    float oz = pg::g.moveFwd;
    bool pose_active = pg::g.poseActive;
    bool pose_paused = pg::g.posePaused;
    uint32_t stop_seq = g_last_lua_stop_seq;
    bool hide_idle_props = g_hide_idle_props.load(std::memory_order_relaxed);
    uint32_t clear_props_seq = g_last_clear_props_seq;
    float pose_speed = g_pose_speed.load(std::memory_order_relaxed);
    float scrub_norm = g_pose_scrub_norm.load(std::memory_order_relaxed);
    uint32_t scrub_seq = g_last_scrub_seq;
    float look_strength = g_look_at_strength.load(std::memory_order_relaxed);
    bool world_speed_active = g_world_speed_override.load(std::memory_order_relaxed);
    float world_speed = g_world_speed.load(std::memory_order_relaxed);
    bool world_frozen = g_world_frozen.load(std::memory_order_relaxed);
    bool cloth_freeze = g_cloth_freeze.load(std::memory_order_relaxed);
    bool cloth_grav_ov = g_cloth_gravity_override.load(std::memory_order_relaxed);
    float cloth_grav_scale = g_cloth_gravity_scale.load(std::memory_order_relaxed);
    bool cloth_wind_ov = g_cloth_wind_override.load(std::memory_order_relaxed);
    float cloth_wind_dir = g_cloth_wind_dir_deg.load(std::memory_order_relaxed);
    float cloth_wind_spd = g_cloth_wind_speed.load(std::memory_order_relaxed);
    float cloth_wind_lift = g_cloth_wind_lift.load(std::memory_order_relaxed);
    uint32_t cloth_reset_seq = g_last_cloth_reset_seq;
    std::string source;
    std::string session_id;
    std::string clip_path_raw;
    bool has_clip_path = false;
    uint32_t ini_pose_cmd_seq = 0;
    bool has_pose_cmd_seq = false;
    uint64_t lua_seq = 0;
    bool has_lua_seq = false;
    uint64_t legacy_seq = 0;
    bool has_seq = false;

    bool in_section = false;
    size_t pos = 0;
    const std::string text(raw, bytes_read);
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = trim_ascii(text.substr(pos, nl - pos));
        pos = nl + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            in_section = (line == "[PhotoPoseSync]");
            continue;
        }
        if (!in_section) continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim_ascii(line.substr(0, eq));
        const std::string val = trim_ascii(line.substr(eq + 1));

        if (key == "CategoryIdx") cat = std::atoi(val.c_str());
        else if (key == "PoseIdx") pose = std::atoi(val.c_str());
        else if (key == "ExpressionIdx") expr = std::atoi(val.c_str());
        else if (key == "LookAtIdx") look = std::atoi(val.c_str());
        else if (key == "YawDeg") yaw = static_cast<float>(std::atof(val.c_str()));
        else if (key == "OffsetX") ox = static_cast<float>(std::atof(val.c_str()));
        else if (key == "OffsetZ") oz = static_cast<float>(std::atof(val.c_str()));
        else if (key == "PoseActive") pose_active = (std::atoi(val.c_str()) != 0);
        else if (key == "PosePaused") pose_paused = (std::atoi(val.c_str()) != 0);
        else if (key == "PoseStopSeq") stop_seq = static_cast<uint32_t>(std::strtoul(val.c_str(), nullptr, 10));
        else if (key == "PoseCmdSeq") {
            ini_pose_cmd_seq = static_cast<uint32_t>(std::strtoul(val.c_str(), nullptr, 10));
            has_pose_cmd_seq = true;
        }
        else if (key == "HideIdleProps") hide_idle_props = (std::atoi(val.c_str()) != 0);
        else if (key == "ClearPropsSeq") clear_props_seq = static_cast<uint32_t>(std::strtoul(val.c_str(), nullptr, 10));
        else if (key == "PoseSpeed") pose_speed = pb4::clampf(static_cast<float>(std::atof(val.c_str())), 0.0f, 2.0f);
        else if (key == "PoseScrubNorm") scrub_norm = pb4::clampf(static_cast<float>(std::atof(val.c_str())), 0.0f, 1.0f);
        else if (key == "PoseScrubSeq") scrub_seq = static_cast<uint32_t>(std::strtoul(val.c_str(), nullptr, 10));
        else if (key == "LookAtStrength") look_strength = pb4::clampf(static_cast<float>(std::atof(val.c_str())), 0.0f, 1.0f);
        else if (key == "WorldSpeedActive") world_speed_active = (std::atoi(val.c_str()) != 0);
        else if (key == "WorldSpeed") world_speed = pb4::clampf(static_cast<float>(std::atof(val.c_str())), 0.0f, 3.0f);
        else if (key == "WorldFrozen") world_frozen = (std::atoi(val.c_str()) != 0);
        else if (key == "ClothFreeze") cloth_freeze = (std::atoi(val.c_str()) != 0);
        else if (key == "ClothGravityOverride") cloth_grav_ov = (std::atoi(val.c_str()) != 0);
        else if (key == "ClothGravityScale") cloth_grav_scale = pb4::clampf(static_cast<float>(std::atof(val.c_str())), -5.0f, 5.0f);
        else if (key == "ClothWindOverride") cloth_wind_ov = (std::atoi(val.c_str()) != 0);
        else if (key == "ClothWindDirDeg") cloth_wind_dir = pb4::clampf(static_cast<float>(std::atof(val.c_str())), -360.0f, 360.0f);
        else if (key == "ClothWindSpeed") cloth_wind_spd = pb4::clampf(static_cast<float>(std::atof(val.c_str())), 0.0f, 50.0f);
        else if (key == "ClothWindLift") cloth_wind_lift = pb4::clampf(static_cast<float>(std::atof(val.c_str())), -20.0f, 20.0f);
        else if (key == "ClothResetSeq") cloth_reset_seq = static_cast<uint32_t>(std::strtoul(val.c_str(), nullptr, 10));
        else if (key == "ClipPath") { clip_path_raw = val; has_clip_path = true; }
        else if (key == "SyncSource") source = val;
        else if (key == "SessionId") session_id = val;
        else if (key == "LuaSeq") { lua_seq = std::strtoull(val.c_str(), nullptr, 10); has_lua_seq = true; }
        else if (key == "Seq") { legacy_seq = std::strtoull(val.c_str(), nullptr, 10); has_seq = true; }
    }

    if (!source.empty() && source != "lua") return;
    if (!has_lua_seq && !has_seq) return;
    const uint64_t effective_seq = has_lua_seq ? lua_seq : legacy_seq;
    bool new_session = false;
    if (!pb4::should_accept_lua_sync(effective_seq, session_id.c_str(),
                                     g_ack_lua_seq, g_last_lua_session_id, new_session)) {
        return;
    }
    g_ack_lua_seq = effective_seq;
    if (new_session) {
        g_last_lua_stop_seq = 0;
        g_last_clear_props_seq = 0;
        g_last_scrub_seq = 0;
        g_last_cloth_reset_seq = 0;
        reset_lua_ui_baselines();
        log_msg(BSX_LOG_INFO, "Lua sync session connected: session=%s seq=%llu",
                g_last_lua_session_id.empty() ? "(none)" : g_last_lua_session_id.c_str(),
                static_cast<unsigned long long>(effective_seq));
    }

    const bool prev_hide_props = g_hide_idle_props.exchange(hide_idle_props, std::memory_order_release);
    if (clear_props_seq > g_last_clear_props_seq) {
        g_last_clear_props_seq = clear_props_seq;
        g_clear_props_requested.store(true, std::memory_order_release);
    } else if (!prev_hide_props && hide_idle_props) {
        g_clear_props_requested.store(true, std::memory_order_release);
    }

    g_pose_speed.store(pose_speed, std::memory_order_release);
    const bool had_new_scrub = pb4::accept_scrub_seq_synced(scrub_seq, g_last_scrub_seq, g_last_ram_scrub_seq);
    if (had_new_scrub) {
        g_pose_scrub_norm.store(scrub_norm, std::memory_order_release);
        g_pose_scrub_pending.store(true, std::memory_order_release);
    }
    if (!pose_paused && pose_speed > 0.0001f) {
        g_pose_scrub_pinned.store(false, std::memory_order_release);
        g_pose_clock_last_qpc.store(0, std::memory_order_release);
    }
    g_look_at_strength.store(look_strength, std::memory_order_release);

    g_world_speed_override.store(world_speed_active, std::memory_order_release);
    g_world_speed.store(world_speed, std::memory_order_release);
    g_world_frozen.store(world_frozen, std::memory_order_release);

    g_cloth_freeze.store(cloth_freeze, std::memory_order_release);
    g_cloth_gravity_override.store(cloth_grav_ov, std::memory_order_release);
    g_cloth_gravity_scale.store(cloth_grav_scale, std::memory_order_release);
    g_cloth_wind_override.store(cloth_wind_ov, std::memory_order_release);
    g_cloth_wind_dir_deg.store(cloth_wind_dir, std::memory_order_release);
    g_cloth_wind_speed.store(cloth_wind_spd, std::memory_order_release);
    g_cloth_wind_lift.store(cloth_wind_lift, std::memory_order_release);
    if (cloth_reset_seq > g_last_cloth_reset_seq) {
        g_last_cloth_reset_seq = cloth_reset_seq;
        g_cloth_reset_frames.store(2, std::memory_order_release);
    }

    const int old_cat = pg::g.cat;
    const int old_pose = pg::g.pose;
    const int old_expr = pg::g.expr;
    const int old_look = pg::g.look;
    const bool was_pose_active = pg::g.poseActive;
    const std::string old_override = g_active_clip_override;
    const bool ram_owns_pose_cmd =
        has_pose_cmd_seq && g_last_ram_pose_seq > 0 && ini_pose_cmd_seq <= g_last_ram_pose_seq;
    if (has_pose_cmd_seq && ini_pose_cmd_seq > g_last_ram_pose_seq) {
        g_last_ram_pose_seq = ini_pose_cmd_seq;
    }

    bool stop_now = false;
    bool invalid_clip = false;
    bool sel_changed = false;
    bool ctrl_changed = false;
    bool xform_changed = false;
    bool pose_sel_changed = false;

    g_applying_from_lua = true;
    if (ram_owns_pose_cmd) {
        sel_changed = pg::apply_selection_state(pg::g.cat, pg::g.pose, expr, look, true);
        ctrl_changed = pg::apply_pose_control_state(pg::g.poseActive, pose_paused, false);
        xform_changed = pg::apply_transform_state(yaw, ox, oz);
    } else {
        stop_now = stop_seq > g_last_lua_stop_seq;
        if (stop_now) g_last_lua_stop_seq = stop_seq;

        sel_changed = pg::apply_selection_state(cat, pose, expr, look, true);

        if (has_clip_path && !clip_path_raw.empty()) {
            if (!is_valid_clip_path(clip_path_raw)) {
                invalid_clip = true;
                g_active_clip_override.clear();
                log_msg(BSX_LOG_WARN, "rejected invalid ClipPath from Lua: %s", clip_path_raw.c_str());
                g_last_clip_status = "failed";
                g_last_clip_error = "invalid ClipPath";
                pose_active = false;
                stop_now = true;
            } else if (pg::CurrentPose().clip_path && clip_path_raw == pg::CurrentPose().clip_path) {
                g_active_clip_override.clear();
            } else {
                g_active_clip_override = clip_path_raw;
            }
        } else {
            g_active_clip_override.clear();
        }

        ctrl_changed = pg::apply_pose_control_state(pose_active, pose_paused, stop_now);
        xform_changed = pg::apply_transform_state(yaw, ox, oz);
        pose_sel_changed =
            (pg::g.cat != old_cat || pg::g.pose != old_pose || g_active_clip_override != old_override);
        if (pose_sel_changed) {
            g_last_sel_cat = pg::g.cat;
            g_last_sel_pose = pg::g.pose;
        }
    }
    g_applying_from_lua = false;

    const bool expr_changed = (pg::g.expr != old_expr);
    const bool look_changed = (pg::g.look != old_look);

    bool should_play_pose = false;
    if (!ram_owns_pose_cmd) {
        if (invalid_clip) {
            if (g_pose_override_active.load(std::memory_order_relaxed)) {
                stop_native_pose_layer(0.2f);
            }
            g_pose_stop_requested = false;
            g_pose_play_requested = false;
            g_last_clip_status = "failed";
            g_last_clip_error = "invalid ClipPath";
            stop_faps_if_active();
        } else if (stop_now || !pg::g.poseActive) {
            g_pose_stop_requested = true;
            stop_faps_if_active();
        } else {
            g_pose_stop_requested = false;
        }

        should_play_pose =
            !invalid_clip &&
            pb4::should_restart_pose_playback(
                was_pose_active,
                pg::g.poseActive,
                pose_sel_changed,
                g_pose_override_active.load(std::memory_order_relaxed));
    }
    schedule_selection_effects(should_play_pose, expr_changed, look_changed);
    const float sync_tl = (g_ram_ui.has_p2 && !had_new_scrub) ? g_ram_ui.p2_timeline : scrub_norm;
    sync_ram_sync_baselines(sync_tl);

    push_sync_to_lua(false);

    if (sel_changed || ctrl_changed || xform_changed || g_active_clip_override != old_override) {
        refresh_overlay_widgets();
    }
}

void poll_bones_from_lua() {
    if (!g_cfg_sync_enabled || !g_sync_paths_ready) return;

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!::GetFileAttributesExW(g_lua_bones_path.c_str(), GetFileExInfoStandard, &fad)) {
        return;
    }
    if (g_have_bones_file_stat &&
        fad.ftLastWriteTime.dwLowDateTime == g_last_bones_mtime.dwLowDateTime &&
        fad.ftLastWriteTime.dwHighDateTime == g_last_bones_mtime.dwHighDateTime &&
        fad.nFileSizeLow == g_last_bones_size_lo &&
        fad.nFileSizeHigh == g_last_bones_size_hi) {
        return;
    }

    HANDLE h = ::CreateFileW(g_lua_bones_path.c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;

    char raw[8192];
    DWORD bytes_read = 0;
    const BOOL ok_read = ::ReadFile(h, raw, sizeof(raw) - 1, &bytes_read, nullptr);
    ::CloseHandle(h);
    if (!ok_read || bytes_read == 0) return;
    raw[bytes_read] = '\0';

    g_last_bones_mtime = fad.ftLastWriteTime;
    g_last_bones_size_lo = fad.nFileSizeLow;
    g_last_bones_size_hi = fad.nFileSizeHigh;
    g_have_bones_file_stat = true;

    pb4::LuaBonesState parsed{};
    {
        std::lock_guard<std::mutex> lk(g_bones_mutex);
        parsed = g_lua_bones;
    }
    parsed.has_seq = false;
    pb4::parse_lua_bones_ini(raw, static_cast<size_t>(bytes_read), parsed);
    if (!parsed.has_seq) return;
    if (g_have_bones_parsed_seq && parsed.seq == g_last_bones_parsed_seq) return;
    g_have_bones_parsed_seq = true;
    g_last_bones_parsed_seq = parsed.seq;

    const bool prev_gizmo = g_gizmo_active.exchange(parsed.gizmo_active, std::memory_order_release);
    const bool any_ov = parsed.has_any_override();
    g_anatomical_limits.store(parsed.anatomical_limits, std::memory_order_release);
    g_bones_any_override.store(any_ov, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lk(g_bones_mutex);
        g_lua_bones = parsed;
    }
    sync_ram_bones_baselines(parsed);
    if (parsed.gizmo_active && (!prev_gizmo || !g_logged_gizmo_on)) {
        g_logged_gizmo_on = true;
        log_msg(BSX_LOG_INFO, "received lua_bones.ini: gizmoActive=1 selected=%d overrides=%d",
                parsed.selected_slot, any_ov ? 1 : 0);
    }
}

void push_bones_to_lua() {
    if (!g_cfg_sync_enabled || !g_sync_paths_ready || !g_gizmo_active.load(std::memory_order_relaxed)) return;

    BoneWorldSnapshot snap{};
    {
        std::lock_guard<std::mutex> lk(g_bones_mutex);
        snap = g_bone_world_snap;
    }
    if (!snap.valid || snap.seq == g_last_bones_written_seq) return;

    pb4::BoneWorldData cur_data{};
    cur_data.resolved_count = snap.resolved_count;
    cur_data.selected_slot = snap.selected_slot;
    std::memcpy(cur_data.positions, snap.positions, sizeof(cur_data.positions));
    cur_data.sel_x = snap.sel_x;
    cur_data.sel_y = snap.sel_y;
    cur_data.sel_z = snap.sel_z;
    if (g_have_bones_pushed_data && !pb4::bone_world_changed(cur_data, g_last_bones_pushed_data, 0.001f)) {
        g_last_bones_written_seq = snap.seq;
        return;
    }

    char buf[2048];
    const int len = pb4::format_bridge_bones_ini(
        buf, sizeof(buf), snap.resolved_count, snap.selected_slot,
        snap.positions, snap.sel_x, snap.sel_y, snap.sel_z, snap.seq);
    if (len <= 0) return;

    HANDLE h = ::CreateFileW(g_bridge_bones_tmp_path.c_str(), GENERIC_WRITE, 0, nullptr,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    const BOOL ok_write = ::WriteFile(h, buf, static_cast<DWORD>(len), &written, nullptr);
    ::CloseHandle(h);
    if (!ok_write || written != static_cast<DWORD>(len)) {
        ::DeleteFileW(g_bridge_bones_tmp_path.c_str());
        return;
    }
    if (!::MoveFileExW(g_bridge_bones_tmp_path.c_str(), g_bridge_bones_path.c_str(),
                       MOVEFILE_REPLACE_EXISTING)) {
        ::DeleteFileW(g_bridge_bones_tmp_path.c_str());
        return;
    }
    g_last_bones_written_seq = snap.seq;
    g_last_bones_pushed_data = cur_data;
    g_have_bones_pushed_data = true;
    g_last_bones_push_frame = g_frame_count;
    if (!g_logged_bones_written) {
        g_logged_bones_written = true;
        log_msg(BSX_LOG_INFO, "wrote bridge_bones.ini: resolved=%u seq=%llu",
                snap.resolved_count, static_cast<unsigned long long>(snap.seq));
    }
}

void on_core_state_changed(const char* reason) {
    g_photo_active.store(pg::g.open, std::memory_order_release);
    g_pose_paused.store(pg::g.posePaused, std::memory_order_release);
    g_look_at_mode.store(pg::ClampInt(pg::g.look, 0, pg::kLookCount - 1), std::memory_order_release);

    if (!g_applying_from_lua) {
        g_sync_dirty = true;
        g_cpp_event_pending = true;
        if (reason && (std::strcmp(reason, "open") == 0 || std::strcmp(reason, "close") == 0 ||
                       std::strcmp(reason, "reset") == 0 || std::strcmp(reason, "pose_stop") == 0 ||
                       std::strcmp(reason, "page") == 0)) {
            if (std::strcmp(reason, "close") == 0 || std::strcmp(reason, "reset") == 0 ||
                std::strcmp(reason, "pose_stop") == 0) {
                g_pose_stop_requested = true;
                stop_faps_if_active();
            }
            if (std::strcmp(reason, "close") == 0 || std::strcmp(reason, "reset") == 0) {
                g_active_clip_override.clear();
                g_requested_expr_idx = 0;
                g_expr_apply_requested = true;
                g_look_at_mode.store(0, std::memory_order_release);
            }
            push_sync_to_lua(false);
        }
    }
    refresh_overlay_widgets();
}

void on_core_selection_changed() {
    if (g_applying_from_lua) return;
    const bool pose_changed = (pg::g.cat != g_last_sel_cat || pg::g.pose != g_last_sel_pose);
    if (pose_changed) {
        g_last_sel_cat = pg::g.cat;
        g_last_sel_pose = pg::g.pose;
        g_active_clip_override.clear();
        if (pg::g.poseActive) {
            g_pose_stop_requested = false;
            g_pose_play_requested = true;
        }
        trigger_faps_selection();
    }
    if (pg::g.expr != g_applied_expr_idx) {
        g_requested_expr_idx = pg::g.expr;
        g_expr_apply_requested = true;
        trigger_faps_selection();
    }
    g_look_at_mode.store(pg::ClampInt(pg::g.look, 0, pg::kLookCount - 1), std::memory_order_release);
}

void on_core_pose_control_changed() {
    if (g_applying_from_lua) return;
    g_pose_paused.store(pg::g.posePaused, std::memory_order_release);
    if (!pg::g.poseActive) {
        g_pose_stop_requested = true;
        stop_faps_if_active();
    } else {
        g_pose_stop_requested = false;
        g_pose_play_requested = true;
    }
}

// ---- Overlay UI callback (already deferred onto FRAME by BSX.Overlay) ----

void on_ui_action(uint64_t panel_id, uint64_t widget_id, uint32_t kind,
                  uint8_t bool_value, float float_value, int32_t int_value, const char*, void*) {
    if (panel_id != g_panel_id || g_unloading.load(std::memory_order_acquire)) return;
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);

    bool handled = false;
    if (widget_id == g_w_cat && kind == BSX_OVERLAY_UI_COMBO) {
        g_active_clip_override.clear();
        g_pose_stop_requested = false;
        pg::g.poseActive = true;
        pg::apply_selection_state(int_value, 0, pg::g.expr, pg::g.look, true);
        g_pose_play_requested = true;
        handled = true;
    } else if (widget_id == g_w_prev_pose && kind == BSX_OVERLAY_UI_BUTTON) {
        g_active_clip_override.clear();
        g_pose_stop_requested = false;
        const int count = pg::PoseCountIn(pg::g.cat);
        pg::g.poseActive = true;
        pg::apply_selection_state(pg::g.cat, pg::Stepped(pg::g.pose, -1, count), pg::g.expr, pg::g.look, true);
        g_pose_play_requested = true;
        handled = true;
    } else if (widget_id == g_w_next_pose && kind == BSX_OVERLAY_UI_BUTTON) {
        g_active_clip_override.clear();
        g_pose_stop_requested = false;
        const int count = pg::PoseCountIn(pg::g.cat);
        pg::g.poseActive = true;
        pg::apply_selection_state(pg::g.cat, pg::Stepped(pg::g.pose, 1, count), pg::g.expr, pg::g.look, true);
        g_pose_play_requested = true;
        handled = true;
    } else if (widget_id == g_w_stop_pose && kind == BSX_OVERLAY_UI_BUTTON) {
        pg::apply_pose_control_state(false, false, true);
        handled = true;
    } else if (widget_id == g_w_freeze && kind == BSX_OVERLAY_UI_CHECKBOX) {
        pg::apply_pose_control_state(pg::g.poseActive, bool_value != 0, false);
        handled = true;
    } else if (widget_id == g_w_expr && kind == BSX_OVERLAY_UI_COMBO) {
        pg::apply_selection_state(pg::g.cat, pg::g.pose, int_value, pg::g.look, true);
        handled = true;
    } else if (widget_id == g_w_look && kind == BSX_OVERLAY_UI_COMBO) {
        pg::apply_selection_state(pg::g.cat, pg::g.pose, pg::g.expr, int_value, true);
        handled = true;
    } else if (widget_id == g_w_yaw && kind == BSX_OVERLAY_UI_SLIDER) {
        pg::apply_transform_state(float_value, pg::g.moveRight, pg::g.moveFwd);
        handled = true;
    } else if (widget_id == g_w_right && kind == BSX_OVERLAY_UI_SLIDER) {
        pg::apply_transform_state(pg::g.turnDeg, float_value, pg::g.moveFwd);
        handled = true;
    } else if (widget_id == g_w_fwd && kind == BSX_OVERLAY_UI_SLIDER) {
        pg::apply_transform_state(pg::g.turnDeg, pg::g.moveRight, float_value);
        handled = true;
    } else if (widget_id == g_w_reset && kind == BSX_OVERLAY_UI_BUTTON) {
        g_active_clip_override.clear();
        pg::reset_pose_state();
        handled = true;
    } else if (widget_id == g_w_page && kind == BSX_OVERLAY_UI_BUTTON) {
        (void)pg::KeyPress();
        handled = true;
    }
    if (handled) {
        g_cpp_event_pending = true;
        push_sync_to_lua(false);
        refresh_overlay_widgets();
    }
}

std::vector<char> build_look_combo(const pb4::BridgeStrings* s) {
    std::vector<char> out;
    const char* items[4] = {s->look_off, s->look_eyes, s->look_head, s->look_all};
    for (const char* item : items) {
        const size_t n = std::strlen(item);
        out.insert(out.end(), item, item + n);
        out.push_back('\0');
    }
    out.push_back('\0');
    return out;
}

bool sync_locale() {
    if (!g_locale) return false;
    const uint64_t rev = g_locale->revision(g_locale->context);
    if (rev == g_locale_rev) return false;
    bsx_locale_snapshot_v1 snap{};
    snap.struct_size = sizeof(snap);
    if (g_locale->snapshot(g_locale->context, &snap) != BSX_OK) return false;
    g_locale_rev = snap.revision;
    const pb4::BridgeStrings* next = pb4::bridge_strings_for_code(snap.code);
    if (next == g_strings) return false;
    g_strings = next;
    return true;
}

void rebuild_native_panel() {
    if (!g_ui) return;
    if (g_panel_id && g_ui->remove_panel) {
        (void)g_ui->remove_panel(g_ui->context, g_panel_id);
        g_panel_id = 0;
    }
    if (g_panel_id) return;
    if (g_ui->create_panel(g_ui->context, kOwner, g_strings->title, &g_panel_id) == BSX_OK && g_panel_id) {
        const auto cats = build_category_combo();
        const auto exprs = build_expression_combo();
        const auto looks = build_look_combo(g_strings);
        uint64_t sep_id = 0, same1 = 0, same2 = 0, same3 = 0;
        (void)g_ui->add_text(g_ui->context, g_panel_id, "Photo: --", &g_w_status);
        (void)g_ui->add_text(g_ui->context, g_panel_id, "Yaw: 0.0 deg | X: 0.00 m | Z: 0.00 m", &g_w_xform);
        (void)g_ui->add_combo(g_ui->context, g_panel_id, g_strings->category, cats.data(), pg::g.cat, on_ui_action, nullptr, &g_w_cat);
        (void)g_ui->add_text(g_ui->context, g_panel_id, "Pose: --", &g_w_pose_text);
        (void)g_ui->add_button(g_ui->context, g_panel_id, g_strings->prev_pose, on_ui_action, nullptr, &g_w_prev_pose);
        (void)g_ui->add_same_line(g_ui->context, g_panel_id, &same1);
        (void)g_ui->add_button(g_ui->context, g_panel_id, g_strings->next_pose, on_ui_action, nullptr, &g_w_next_pose);
        (void)g_ui->add_same_line(g_ui->context, g_panel_id, &same2);
        (void)g_ui->add_button(g_ui->context, g_panel_id, g_strings->stop_pose, on_ui_action, nullptr, &g_w_stop_pose);
        (void)g_ui->add_checkbox(g_ui->context, g_panel_id, g_strings->freeze_pose, pg::g.posePaused ? 1 : 0, on_ui_action, nullptr, &g_w_freeze);
        (void)g_ui->add_combo(g_ui->context, g_panel_id, g_strings->expression, exprs.data(), pg::g.expr, on_ui_action, nullptr, &g_w_expr);
        (void)g_ui->add_combo(g_ui->context, g_panel_id, g_strings->look_at, looks.data(), pg::g.look, on_ui_action, nullptr, &g_w_look);
        (void)g_ui->add_slider(g_ui->context, g_panel_id, g_strings->yaw_deg, -180.0f, 180.0f, pg::g.turnDeg, on_ui_action, nullptr, &g_w_yaw);
        (void)g_ui->add_slider(g_ui->context, g_panel_id, g_strings->left_right, -4.0f, 4.0f, pg::g.moveRight, on_ui_action, nullptr, &g_w_right);
        (void)g_ui->add_slider(g_ui->context, g_panel_id, g_strings->close_far, -4.0f, 4.0f, pg::g.moveFwd, on_ui_action, nullptr, &g_w_fwd);
        (void)g_ui->add_button(g_ui->context, g_panel_id, g_strings->reset_pose, on_ui_action, nullptr, &g_w_reset);
        (void)g_ui->add_same_line(g_ui->context, g_panel_id, &same3);
        (void)g_ui->add_button(g_ui->context, g_panel_id, g_strings->toggle_page, on_ui_action, nullptr, &g_w_page);
        (void)g_ui->add_separator(g_ui->context, g_panel_id, &sep_id);
        (void)g_ui->add_text(g_ui->context, g_panel_id, "dt=0 Probe: Game 0/0 | Field 0/0", &g_w_probe_tick);
        (void)g_ui->add_text(g_ui->context, g_panel_id, "Pose Upload (1906): 0 (dt=0: 0)", &g_w_probe_pose);
        (void)g_ui->add_text(g_ui->context, g_panel_id, "Native P:0 E:0 L:0 (seen 0/0) FAPS:0", &g_w_native_status);
        refresh_overlay_widgets();
    }
}

void ensure_services() {
    if (!g_bsx || !g_bsx->get_service || g_unloading.load(std::memory_order_acquire)) return;

    if (!g_locale) {
        const auto* loc = static_cast<const bsx_locale_service_v1*>(g_bsx->get_service(BSX_LOCALE_SERVICE_V1));
        if (loc && loc->struct_size >= sizeof(*loc) && loc->api_version >= BSX_LOCALE_VERSION &&
            loc->revision && loc->snapshot) {
            g_locale = loc;
        }
    }
    (void)sync_locale();

    if (!g_ui) {
        const auto* u = static_cast<const bsx_overlay_ui_service_v1*>(g_bsx->get_service(BSX_OVERLAY_UI_SERVICE_V1));
        if (u && u->struct_size >= sizeof(*u) && u->api_version >= 1) {
            g_ui = u;
        }
    }

    if (!g_lua_ui) {
        const auto* lu = static_cast<const bsx_lua_ui_service_v5*>(g_bsx->get_service(BSX_LUA_UI_SERVICE_V5));
        if (lu && lu->struct_size >= sizeof(*lu) && lu->api_version >= BSX_LUA_UI_V5_VERSION && lu->snapshot) {
            g_lua_ui = lu;
        }
    }

    if (!g_lua_bus) {
        const auto* lb = static_cast<const bsx_lua_bus_service_v1*>(g_bsx->get_service(BSX_LUA_BUS_SERVICE_V1));
        if (lb && lb->struct_size >= sizeof(*lb) && lb->api_version >= BSX_LUA_BUS_V1_VERSION &&
            lb->subscribe && lb->unsubscribe && lb->poll) {
            g_lua_bus = lb;
        }
    }
    if (g_lua_bus && !g_lua_bus_sub) {
        uint64_t sid = 0;
        if (g_lua_bus->subscribe(g_lua_bus->context, "photo_pose:ram.*", &sid) == BSX_LUA_BUS_OK && sid) {
            g_lua_bus_sub = sid;
        }
    }

    if (!g_world_svc) {
        const auto* ws = static_cast<const bsx_world_service_v1*>(g_bsx->get_service(BSX_WORLD_SERVICE_V1));
        if (ws && ws->struct_size >= sizeof(*ws) && ws->api_version >= 1 && ws->snapshot_player_state) {
            g_world_svc = ws;
        }
    }

    if (g_ui && !g_panel_id) {
        rebuild_native_panel();
    }
}

// ---- CDAL hook detours for UIGamePlayControlPhotoMode ----

uintptr_t detour_open(void* self) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    uintptr_t vptr = 0;
    if (!safe_read_vptr(self, &vptr) || (pg::g.photoVtable && vptr != pg::g.photoVtable)) {
        return g_hook_open.original()(self);
    }
    return pg::OpenWrapper(self);
}

uintptr_t detour_close(void* self) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    uintptr_t vptr = 0;
    if (!safe_read_vptr(self, &vptr) || (pg::g.photoVtable && vptr != pg::g.photoVtable)) {
        return g_hook_close.original()(self);
    }
    return pg::CloseWrapper(self);
}

uintptr_t detour_handler(void* self, void* a, void* ctl, uintptr_t d, uintptr_t e, uintptr_t f, uintptr_t g7, uintptr_t h8) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    uintptr_t vptr = 0;
    if (!safe_read_vptr(self, &vptr) || (pg::g.photoVtable && vptr != pg::g.photoVtable)) {
        return g_hook_handler.original()(self, a, ctl, d, e, f, g7, h8);
    }
    return pg::HandlerWrapper(self, a, ctl, d, e, f, g7, h8);
}

uintptr_t detour_slider(void* self, void* slider, uintptr_t phase, float value) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    uintptr_t vptr = 0;
    if (!safe_read_vptr(self, &vptr) || (pg::g.photoVtable && vptr != pg::g.photoVtable)) {
        return g_hook_slider.original()(self, slider, phase, value);
    }
    return pg::SliderWrapper(self, slider, phase, value);
}

uintptr_t detour_value(void* self, void* a, uintptr_t b, uintptr_t c) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    uintptr_t vptr = 0;
    if (!safe_read_vptr(self, &vptr) || (pg::g.photoVtable && vptr != pg::g.photoVtable)) {
        return g_hook_value.original()(self, a, b, c);
    }
    return pg::ValueWrapper(self, a, b, c);
}

uintptr_t detour_row(void* self, void* list, uintptr_t phase, void* item, uintptr_t index) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    uintptr_t vptr = 0;
    if (!safe_read_vptr(self, &vptr) || (pg::g.photoVtable && vptr != pg::g.photoVtable)) {
        return g_hook_row.original()(self, list, phase, item, index);
    }
    return pg::RowWrapper(self, list, phase, item, index);
}

// ---- Read-only dt == 0 probe MidHooks ----

void on_probe_game_update(cdal_context& ctx) {
    const float dt = ctx.xmm1.f32[0];
    const bool dt_zero = (dt == 0.0f);
    g_last_game_dt.store(dt, std::memory_order_relaxed);
    g_last_game_dt_zero.store(dt_zero, std::memory_order_relaxed);
    if (!g_photo_active.load(std::memory_order_relaxed)) return;
    g_game_update_total.fetch_add(1, std::memory_order_relaxed);
    if (dt_zero) g_game_update_dt_zero.fetch_add(1, std::memory_order_relaxed);
}

void on_probe_field_tick(cdal_context& ctx) {
    const float dt = ctx.xmm1.f32[0];
    g_last_field_dt.store(dt, std::memory_order_relaxed);
    if (!g_photo_active.load(std::memory_order_relaxed)) return;
    g_field_time_total.fetch_add(1, std::memory_order_relaxed);
    if (dt == 0.0f) g_field_time_dt_zero.fetch_add(1, std::memory_order_relaxed);
}

void on_probe_pose_upload(cdal_context&) {
    if (!g_photo_active.load(std::memory_order_relaxed)) return;
    g_pose_upload_total.fetch_add(1, std::memory_order_relaxed);
    if (g_last_game_dt_zero.load(std::memory_order_relaxed)) {
        g_pose_upload_dt_zero.fetch_add(1, std::memory_order_relaxed);
    }
}

// ---- BSX event & hotkey callbacks ----

void on_page_hotkey(uint32_t event, const void* data, void*) {
    if (event != BSX_EVENT_KEY || !data || g_unloading.load(std::memory_order_acquire)) return;
    const auto* ke = static_cast<const bsx_key_event*>(data);
    if (!ke->down || ke->repeat) return;
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    if (pg::KeyPress()) {
        g_cpp_event_pending = true;
        push_sync_to_lua(false);
        refresh_overlay_widgets();
    }
}

void on_plugins_loaded(uint32_t, const void*, void*) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    probe_faps_once();
    ensure_services();
}

void update_wall_dt() {
    if (!g_qpc_init) {
        ::QueryPerformanceFrequency(&g_qpc_freq);
        ::QueryPerformanceCounter(&g_qpc_prev);
        g_qpc_init = true;
        g_wall_dt.store(1.0f / 60.0f, std::memory_order_relaxed);
        return;
    }
    LARGE_INTEGER now{};
    ::QueryPerformanceCounter(&now);
    const double elapsed = (g_qpc_freq.QuadPart > 0)
        ? static_cast<double>(now.QuadPart - g_qpc_prev.QuadPart) / static_cast<double>(g_qpc_freq.QuadPart)
        : (1.0 / 60.0);
    g_qpc_prev = now;
    const float clamped = (std::max)(0.001f, (std::min)(0.05f, static_cast<float>(elapsed)));
    g_wall_dt.store(clamped, std::memory_order_relaxed);
}

void apply_pose_command_state(const pb4::PoseCommand& cmd, bool pose_paused) {
    if (cmd.seq < g_last_ram_pose_seq) {
        g_last_ram_pose_seq = 0;
    }
    if (cmd.seq <= g_last_ram_pose_seq) return;
    g_last_ram_pose_seq = cmd.seq;
    if (cmd.kind == pb4::PoseCommand::Stop) {
        g_applying_from_lua = true;
        pg::apply_pose_control_state(false, false, true);
        g_applying_from_lua = false;
        g_pose_stop_requested = true;
        g_pose_play_requested = false;
        stop_faps_if_active();
        refresh_overlay_widgets();
    } else if (cmd.kind == pb4::PoseCommand::Play && is_valid_clip_path(cmd.clip_path)) {
        g_active_clip_override = cmd.clip_path;
        g_applying_from_lua = true;
        pg::apply_pose_control_state(true, pose_paused, false);
        g_applying_from_lua = false;
        g_pose_stop_requested = false;
        g_pose_play_requested = true;
        g_pose_paused.store(pose_paused, std::memory_order_release);
        g_pose_diag_wait_logged = false;
        trigger_faps_selection();
        refresh_overlay_widgets();
    }
}

void apply_ik_command_state_locked(const pb4::IkCommand& cmd) {
    if (cmd.seq <= g_last_ram_ik_seq) return;
    g_last_ram_ik_seq = cmd.seq;
    if (cmd.kind == pb4::IkCommand::Set && cmd.chain >= 0 && cmd.chain < pb4::kIkChainCount) {
        g_lua_bones.ik[cmd.chain].active = true;
        g_lua_bones.ik[cmd.chain].world_pos = cmd.pos;
    } else if (cmd.kind == pb4::IkCommand::ClearOne && cmd.chain >= 0 && cmd.chain < pb4::kIkChainCount) {
        g_lua_bones.ik[cmd.chain].active = false;
    } else if (cmd.kind == pb4::IkCommand::ClearAll) {
        for (int c = 0; c < pb4::kIkChainCount; ++c) {
            g_lua_bones.ik[c].active = false;
        }
    }
}

void apply_ram_cloth_state(const pb4::RamClothState& st) {
    const bool first_p5 = !g_ram_ui.has_p5;
    const bool apply_init = first_p5 && (st.freeze || st.wind_ov || st.grav_ov);
    if (apply_init || (!first_p5 && st.freeze != g_ram_ui.p5_freeze)) {
        g_cloth_freeze.store(st.freeze, std::memory_order_release);
    }
    if (apply_init || (!first_p5 && st.wind_ov != g_ram_ui.p5_wind_ov)) {
        g_cloth_wind_override.store(st.wind_ov, std::memory_order_release);
    }
    if (apply_init || (!first_p5 && std::fabs(st.dir - g_ram_ui.p5_wind_dir) > 0.05f)) {
        g_cloth_wind_dir_deg.store(pb4::clampf(st.dir, -360.0f, 360.0f), std::memory_order_release);
    }
    if (apply_init || (!first_p5 && std::fabs(st.speed - g_ram_ui.p5_wind_spd) > 0.05f)) {
        g_cloth_wind_speed.store(pb4::clampf(st.speed, 0.0f, 50.0f), std::memory_order_release);
    }
    if (apply_init || (!first_p5 && std::fabs(st.lift - g_ram_ui.p5_wind_lift) > 0.05f)) {
        g_cloth_wind_lift.store(pb4::clampf(st.lift, -20.0f, 20.0f), std::memory_order_release);
    }
    if (apply_init || (!first_p5 && st.grav_ov != g_ram_ui.p5_grav_ov)) {
        g_cloth_gravity_override.store(st.grav_ov, std::memory_order_release);
    }
    if (apply_init || (!first_p5 && std::fabs(st.grav_scale - g_ram_ui.p5_grav_scale) > 0.01f)) {
        g_cloth_gravity_scale.store(pb4::clampf(st.grav_scale, -5.0f, 5.0f), std::memory_order_release);
    }
    g_ram_ui.has_p5 = true;
    g_ram_ui.p5_freeze = st.freeze;
    g_ram_ui.p5_wind_ov = st.wind_ov;
    g_ram_ui.p5_wind_dir = st.dir;
    g_ram_ui.p5_wind_spd = st.speed;
    g_ram_ui.p5_wind_lift = st.lift;
    g_ram_ui.p5_grav_ov = st.grav_ov;
    g_ram_ui.p5_grav_scale = st.grav_scale;
}

void poll_lua_bus_live_ram() {
    if (!g_cfg_sync_enabled) return;
    if (!g_lua_bus) ensure_services();
    if (!g_lua_bus || !g_lua_bus_sub) return;

    char topic[BSX_LUA_BUS_MAX_TOPIC + 1]{};
    char json_buf[512]{};
    char payload[512]{};
    size_t need_bytes = 0;
    uint64_t dropped = 0;
    for (int iter = 0; iter < 64; ++iter) {
        const int32_t rc = g_lua_bus->poll(
            g_lua_bus->context, g_lua_bus_sub,
            topic, sizeof(topic), json_buf, sizeof(json_buf), &need_bytes, &dropped);
        if (rc != BSX_LUA_BUS_OK) break;
        if (!pb4::unquote_json_string(json_buf, payload, sizeof(payload))) continue;

        if (std::strcmp(topic, "photo_pose:ram.reset") == 0) {
            g_hide_idle_props.store(false, std::memory_order_release);
            g_clear_props_requested.store(false, std::memory_order_release);
            reset_lua_ui_baselines();
            reset_studio_lights_state();
            g_lua_bus_active = false;
            continue;
        }
        g_lua_bus_active = true;

        if (std::strcmp(topic, "photo_pose:ram.world") == 0) {
            bool wf = false;
            float ws = 1.0f;
            if (pb4::parse_ram_world(payload, &wf, &ws)) {
                g_world_frozen.store(wf, std::memory_order_release);
                g_world_speed.store(ws, std::memory_order_release);
                g_world_speed_override.store(wf || std::fabs(ws - 1.0f) >= 0.005f, std::memory_order_release);
                g_ram_ui.has_p1 = true;
                g_ram_ui.p1_wf = wf;
                g_ram_ui.p1_ws = ws;
            }
        } else if (std::strcmp(topic, "photo_pose:ram.pose") == 0) {
            pb4::RamPoseState st{};
            if (pb4::parse_ram_pose_state(payload, &st)) {
                const bool first = !g_ram_ui.has_p2;
                g_pose_speed.store(pb4::clampf(st.pose_speed, 0.0f, 2.0f), std::memory_order_release);
                if (!st.pose_paused && st.pose_speed > 0.0001f &&
                    (std::fabs(st.pose_speed - g_ram_ui.p2_pose_speed) > 0.005f || st.pose_paused != g_ram_ui.p2_pose_paused)) {
                    g_pose_scrub_pinned.store(false, std::memory_order_release);
                    g_pose_clock_last_qpc.store(0, std::memory_order_release);
                }
                if ((first && st.pose_paused) || (!first && st.pose_paused != g_ram_ui.p2_pose_paused)) {
                    g_applying_from_lua = true;
                    pg::apply_pose_control_state(pg::g.poseActive, st.pose_paused, false);
                    g_applying_from_lua = false;
                    g_pose_paused.store(st.pose_paused, std::memory_order_release);
                }
                if (first) {
                    g_last_ram_scrub_seq = st.scrub_seq;
                    if (st.scrub_seq > g_last_scrub_seq) g_last_scrub_seq = st.scrub_seq;
                } else if (pb4::accept_scrub_seq_synced(st.scrub_seq, g_last_ram_scrub_seq, g_last_scrub_seq)) {
                    g_pose_scrub_norm.store(pb4::clampf(st.timeline, 0.0f, 1.0f), std::memory_order_release);
                    g_pose_scrub_pending.store(true, std::memory_order_release);
                }
                const int ne = pg::ClampInt(st.expr, 0, pg::kEmotionCount - 1);
                if ((first && ne > 0) || (!first && ne != g_ram_ui.p2_expr)) {
                    g_applying_from_lua = true;
                    pg::apply_selection_state(pg::g.cat, pg::g.pose, ne, pg::g.look, true);
                    g_applying_from_lua = false;
                    g_requested_expr_idx = pg::g.expr;
                    g_expr_apply_requested = true;
                    if (!first) trigger_faps_selection();
                }
                const int nl = pg::ClampInt(st.look, 0, pg::kLookCount - 1);
                if ((first && nl > 0) || (!first && nl != g_ram_ui.p2_look)) {
                    g_applying_from_lua = true;
                    pg::apply_selection_state(pg::g.cat, pg::g.pose, pg::g.expr, nl, true);
                    g_applying_from_lua = false;
                    g_look_at_mode.store(pg::ClampInt(pg::g.look, 0, pg::kLookCount - 1), std::memory_order_release);
                }
                g_look_at_strength.store(pb4::clampf(st.look_str / 100.0f, 0.0f, 1.0f), std::memory_order_release);
                const bool prev_hp = g_hide_idle_props.exchange(st.hide_props, std::memory_order_release);
                if (!first && !prev_hp && st.hide_props) {
                    g_clear_props_requested.store(true, std::memory_order_release);
                }
                if (!first && std::fabs(st.char_yaw - g_ram_ui.p2_yaw) > 0.05f) {
                    g_applying_from_lua = true;
                    pg::apply_transform_state(pb4::clampf(st.char_yaw, -180.0f, 180.0f), pg::g.moveRight, pg::g.moveFwd);
                    g_applying_from_lua = false;
                }
                g_ram_ui.has_p2 = true;
                g_ram_ui.p2_pose_speed = st.pose_speed;
                g_ram_ui.p2_timeline = st.timeline;
                g_ram_ui.p2_pose_paused = st.pose_paused;
                g_ram_ui.p2_expr = ne;
                g_ram_ui.p2_look = nl;
                g_ram_ui.p2_look_str = st.look_str;
                g_ram_ui.p2_hide_props = st.hide_props;
                g_ram_ui.p2_yaw = st.char_yaw;
            }
        } else if (std::strcmp(topic, "photo_pose:ram.pcmd") == 0) {
            pb4::PoseCommand cmd{};
            if (pb4::parse_ram_pose_command(payload, &cmd)) {
                apply_pose_command_state(cmd, g_ram_ui.p2_pose_paused);
            }
        } else if (std::strcmp(topic, "photo_pose:ram.gizmo") == 0) {
            pb4::RamGizmoState st{};
            if (pb4::parse_ram_gizmo_state(payload, &st)) {
                std::lock_guard<std::mutex> lk(g_bones_mutex);
                const bool first = !g_ram_ui.has_p4;
                g_lua_bones.gizmo_active = st.show_gizmo;
                g_lua_bones.selected_slot = st.bone;
                g_lua_bones.anatomical_limits = st.anat_limits;
                g_anatomical_limits.store(st.anat_limits, std::memory_order_release);
                if (!first || st.show_gizmo ||
                    std::fabs(st.pitch) > 0.01f || std::fabs(st.yaw) > 0.01f || std::fabs(st.roll) > 0.01f ||
                    std::fabs(st.rx) > 0.0005f || std::fabs(st.ry) > 0.0005f || std::fabs(st.rz) > 0.0005f) {
                    if (first || st.bone == g_ram_ui.p4_bone) {
                        g_lua_bones.pyr_deg[st.bone][0] = st.pitch;
                        g_lua_bones.pyr_deg[st.bone][1] = st.yaw;
                        g_lua_bones.pyr_deg[st.bone][2] = st.roll;
                    }
                    g_lua_bones.root_off[0] = st.rx;
                    g_lua_bones.root_off[1] = st.ry;
                    g_lua_bones.root_off[2] = st.rz;
                }
                const bool any_ov = g_lua_bones.has_any_override();
                g_gizmo_active.store(st.show_gizmo || any_ov, std::memory_order_release);
                g_bones_any_override.store(any_ov, std::memory_order_release);
                if (st.show_gizmo && (!g_ram_ui.has_p4 || !g_ram_ui.p4_show_gizmo) &&
                    g_hide_idle_props.load(std::memory_order_relaxed)) {
                    g_clear_props_requested.store(true, std::memory_order_release);
                }
                g_ram_ui.has_p4 = true;
                g_ram_ui.has_p4_ws = false;
                g_ram_ui.p4_show_gizmo = st.show_gizmo;
                g_ram_ui.p4_bone = st.bone;
                g_ram_ui.p4_pitch = st.pitch;
                g_ram_ui.p4_yaw = st.yaw;
                g_ram_ui.p4_roll = st.roll;
                g_ram_ui.p4_rx = st.rx;
                g_ram_ui.p4_ry = st.ry;
                g_ram_ui.p4_rz = st.rz;
            }
        } else if (std::strcmp(topic, "photo_pose:ram.ik") == 0) {
            pb4::IkCommand cmd{};
            if (pb4::parse_ram_ik_command(payload, &cmd)) {
                std::lock_guard<std::mutex> lk(g_bones_mutex);
                apply_ik_command_state_locked(cmd);
                const bool any_ov = g_lua_bones.has_any_override();
                g_gizmo_active.store(g_lua_bones.gizmo_active || any_ov, std::memory_order_release);
                g_bones_any_override.store(any_ov, std::memory_order_release);
            }
        } else if (std::strcmp(topic, "photo_pose:ram.cloth") == 0) {
            pb4::RamClothState st{};
            if (pb4::parse_ram_cloth_state(payload, &st)) {
                apply_ram_cloth_state(st);
            }
        } else if (std::strcmp(topic, "photo_pose:ram.light") == 0) {
            int slot = -1;
            pb4::StudioLightState st{};
            if (pb4::parse_ram_studio_light(payload, &slot, &st) &&
                slot >= 0 && slot < pb4::kStudioLightCount) {
                bool any_enabled = false;
                {
                    std::lock_guard<std::mutex> lk(g_studio_lights_mutex);
                    g_studio_lights[slot] = st;
                    for (int s = 0; s < pb4::kStudioLightCount; ++s) {
                        if (g_studio_lights[s].enabled) any_enabled = true;
                    }
                }
                g_studio_lights_any_enabled.store(any_enabled, std::memory_order_release);
            }
        } else if (std::strcmp(topic, "photo_pose:ram.lantern") == 0) {
            g_suppress_lantern_light.store(payload[0] == '1', std::memory_order_release);
        }
    }

    // If BSX.Lua.UI/5 reports no active panel owned by this script, revert active overrides.
    if (g_lua_bus_active && g_lua_ui && g_lua_ui->snapshot && !g_lua_ui_panels.empty()) {
        const size_t total = g_lua_ui->snapshot(g_lua_ui->context, g_lua_ui_panels.data(), g_lua_ui_panels.size());
        const size_t count = (std::min)(total, g_lua_ui_panels.size());
        bool owner_present = false;
        for (size_t i = 0; i < count; ++i) {
            const auto& pnl = g_lua_ui_panels[i];
            if (std::strcmp(pnl.owner, "photo_studio_pose") == 0 ||
                std::strcmp(pnl.owner, g_cfg_sync_folder.c_str()) == 0) {
                owner_present = true;
                break;
            }
        }
        if (!owner_present) {
            g_hide_idle_props.store(false, std::memory_order_release);
            g_clear_props_requested.store(false, std::memory_order_release);
            reset_lua_ui_baselines();
            reset_studio_lights_state();
            g_lua_bus_active = false;
        }
    }
}

void poll_lua_ui_live_ram() {
    if (!g_cfg_sync_enabled) return;
    if (!g_lua_ui) ensure_services();
    if (!g_lua_ui || !g_lua_ui->snapshot || g_lua_ui_panels.empty()) return;

    const size_t total = g_lua_ui->snapshot(g_lua_ui->context, g_lua_ui_panels.data(), g_lua_ui_panels.size());
    const size_t count = (std::min)(total, g_lua_ui_panels.size());

    bool found_p1 = false, found_p2 = false, found_p4 = false, found_p4_ws = false, found_p5 = false, found_p6 = false;
    pb4::StudioLightState p6_lights[pb4::kStudioLightCount]{};
    bool p6_has_slot[pb4::kStudioLightCount]{};
    bool p6_disable_lantern = false;
    bool p1_wf = false; float p1_ws = 1.0f;
    float p2_ps = 1.0f, p2_tl = 0.0f, p2_ls = 100.0f, p2_yaw = 0.0f;
    bool p2_pp = false, p2_hp = false;
    int p2_expr = 0, p2_look = 0;
    uint32_t p2_scrub_seq = 0;
    bool found_p2_scrub_seq = false;
    pb4::PoseCommand p2_pose_cmd{};
    bool found_p2_pose_cmd = false;

    bool p4_wf = false, p4_show_gizmo = false, p4_anat_limits = g_anatomical_limits.load(std::memory_order_relaxed);
    float p4_ws = 1.0f, p4_pitch = 0.0f, p4_yaw = 0.0f, p4_roll = 0.0f, p4_rx = 0.0f, p4_ry = 0.0f, p4_rz = 0.0f;
    int p4_bone = 4;
    char p4_ik_text[BSX_LUA_UI_MAX_TEXT]{};
    bool found_p4_ik = false;

    bool p5_freeze = false, p5_wind_ov = false, p5_grav_ov = false;
    float p5_wind_dir = 0.0f, p5_wind_spd = 0.0f, p5_wind_lift = 0.0f, p5_grav_scale = 1.0f;

    for (size_t i = 0; i < count; ++i) {
        const auto& pnl = g_lua_ui_panels[i];
        if (std::strcmp(pnl.owner, "photo_studio_pose") != 0 &&
            std::strcmp(pnl.owner, g_cfg_sync_folder.c_str()) != 0) {
            continue;
        }
        const uint32_t wc = (std::min)(pnl.widget_count, static_cast<uint32_t>(BSX_LUA_UI_V5_MAX_WIDGETS));
        const pb4::LuaPanelRoles roles = pb4::classify_lua_panel_roles(pnl.title);
        if (roles.camera_world) {
            found_p1 = true;
            for (uint32_t wi = 0; wi < wc; ++wi) {
                const auto& w = pnl.widgets[wi];
                if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Freeze World (0x)") == 0) {
                    p1_wf = (w.bool_value != 0);
                } else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "World Speed") == 0) {
                    p1_ws = w.float_value;
                }
            }
        }
        if (roles.pose) {
            found_p2 = true;
            for (uint32_t wi = 0; wi < wc; ++wi) {
                const auto& w = pnl.widgets[wi];
                if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Pose Speed") == 0) p2_ps = w.float_value;
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Timeline") == 0) p2_tl = w.float_value;
                else if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Freeze Pose") == 0) p2_pp = (w.bool_value != 0);
                else if (w.kind == BSX_LUA_UI_COMBO && std::strcmp(w.label, "Expression") == 0) p2_expr = pg::ClampInt(w.int_value, 0, pg::kEmotionCount - 1);
                else if (w.kind == BSX_LUA_UI_COMBO && std::strcmp(w.label, "Look At") == 0) p2_look = pg::ClampInt(w.int_value, 0, pg::kLookCount - 1);
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Look Str %") == 0) p2_ls = w.float_value;
                else if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Hide Idle Props") == 0) p2_hp = (w.bool_value != 0);
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Char Yaw") == 0) p2_yaw = w.float_value;
                else if (w.kind == BSX_LUA_UI_TEXT && std::strncmp(w.label, "Time:", 5) == 0) {
                    if (pb4::parse_ram_scrub_seq(w.label, &p2_scrub_seq)) {
                        found_p2_scrub_seq = true;
                    }
                } else if (w.kind == BSX_LUA_UI_TEXT && w.label[0] == 'P' && w.label[1] == ':') {
                    if (pb4::parse_ram_pose_command(w.label, &p2_pose_cmd)) {
                        found_p2_pose_cmd = true;
                    }
                }
            }
        }
        if (roles.gizmo) {
            found_p4 = true;
            for (uint32_t wi = 0; wi < wc; ++wi) {
                const auto& w = pnl.widgets[wi];
                if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Freeze World") == 0) {
                    p4_wf = (w.bool_value != 0);
                    found_p4_ws = true;
                } else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "World Speed") == 0) {
                    p4_ws = w.float_value;
                    found_p4_ws = true;
                } else if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Show 3D Gizmo") == 0) p4_show_gizmo = (w.bool_value != 0);
                else if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Anatomical Limits") == 0) p4_anat_limits = (w.bool_value != 0);
                else if (w.kind == BSX_LUA_UI_COMBO && std::strcmp(w.label, "Bone") == 0) p4_bone = pb4::clampi(w.int_value, 0, pb4::kBoneSlotCount - 1);
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Pitch") == 0) p4_pitch = w.float_value;
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Yaw") == 0) p4_yaw = w.float_value;
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Roll") == 0) p4_roll = w.float_value;
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Root X (m)") == 0) p4_rx = w.float_value;
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Root Lift (m)") == 0) p4_ry = w.float_value;
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Root Z (m)") == 0) p4_rz = w.float_value;
                else if (w.kind == BSX_LUA_UI_TEXT && std::strncmp(w.label, "IK:", 3) == 0) {
                    std::snprintf(p4_ik_text, sizeof(p4_ik_text), "%s", w.label);
                    found_p4_ik = true;
                }
            }
        }
        if (roles.cloth) {
            found_p5 = true;
            for (uint32_t wi = 0; wi < wc; ++wi) {
                const auto& w = pnl.widgets[wi];
                if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Freeze Cloak / Cloth") == 0) p5_freeze = (w.bool_value != 0);
                else if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Override Wind") == 0) p5_wind_ov = (w.bool_value != 0);
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Wind Direction (deg)") == 0) p5_wind_dir = w.float_value;
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Wind Speed") == 0) p5_wind_spd = w.float_value;
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Cloth Wind Lift") == 0) p5_wind_lift = w.float_value;
                else if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Override Cloth Gravity") == 0) p5_grav_ov = (w.bool_value != 0);
                else if (w.kind == BSX_LUA_UI_SLIDER && std::strcmp(w.label, "Cloth Gravity") == 0) p5_grav_scale = w.float_value;
            }
        }
        if (roles.lights) {
            found_p6 = true;
            for (uint32_t wi = 0; wi < wc; ++wi) {
                const auto& w = pnl.widgets[wi];
                if (w.kind == BSX_LUA_UI_TEXT) {
                    int slot = -1;
                    pb4::StudioLightState st{};
                    if (pb4::parse_ram_studio_light(w.label, &slot, &st) &&
                        slot >= 0 && slot < pb4::kStudioLightCount) {
                        p6_lights[slot] = st;
                        p6_has_slot[slot] = true;
                    }
                } else if (w.kind == BSX_LUA_UI_CHECKBOX && std::strcmp(w.label, "Disable Lantern Light") == 0) {
                    p6_disable_lantern = (w.bool_value != 0);
                }
            }
        }
    }

    if (!found_p1 && !found_p2 && !found_p4 && !found_p5 && !found_p6) {
        g_hide_idle_props.store(false, std::memory_order_release);
        g_clear_props_requested.store(false, std::memory_order_release);
        if (g_ram_ui.has_p1 || g_ram_ui.has_p2 || g_ram_ui.has_p4 || g_ram_ui.has_p5) {
            reset_lua_ui_baselines();
        }
        reset_studio_lights_state();
        return;
    }

    // Reconcile World Speed & Freeze across General & Camera and legacy Bone Gizmo panels.
    const bool p1_changed = found_p1 && g_ram_ui.has_p1 &&
                            (p1_wf != g_ram_ui.p1_wf || std::fabs(p1_ws - g_ram_ui.p1_ws) > 0.005f);
    const bool p4_ws_changed = found_p4_ws && g_ram_ui.has_p4_ws &&
                               (p4_wf != g_ram_ui.p4_wf || std::fabs(p4_ws - g_ram_ui.p4_ws) > 0.005f);
    const bool p1_first_ov = found_p1 && !g_ram_ui.has_p1 && (p1_wf || std::fabs(p1_ws - 1.0f) >= 0.01f);
    const bool p4_first_ov = found_p4_ws && !g_ram_ui.has_p4_ws && (p4_wf || std::fabs(p4_ws - 1.0f) >= 0.01f);
    if (p4_ws_changed || p1_changed || p4_first_ov || p1_first_ov) {
        const bool use_p4 = p4_ws_changed || (!p1_changed && p4_first_ov);
        const bool wf = use_p4 ? p4_wf : p1_wf;
        const float ws = pb4::clampf(use_p4 ? p4_ws : p1_ws, 0.0f, 3.0f);
        g_world_frozen.store(wf, std::memory_order_release);
        g_world_speed.store(ws, std::memory_order_release);
        g_world_speed_override.store(wf || std::fabs(ws - 1.0f) >= 0.005f, std::memory_order_release);
    }
    if (found_p1) {
        g_ram_ui.has_p1 = true;
        g_ram_ui.p1_wf = p1_wf;
        g_ram_ui.p1_ws = p1_ws;
    } else {
        g_ram_ui.has_p1 = false;
    }

    // Panel 2: Character & Pose controls.
    if (found_p2) {
        if (!g_ram_ui.has_p2) {
            g_ram_ui.has_p2 = true;
            g_ram_ui.p2_pose_speed = p2_ps;
            g_ram_ui.p2_timeline = p2_tl;
            g_ram_ui.p2_pose_paused = p2_pp;
            g_ram_ui.p2_expr = p2_expr;
            g_ram_ui.p2_look = p2_look;
            g_ram_ui.p2_look_str = p2_ls;
            g_ram_ui.p2_hide_props = p2_hp;
            g_ram_ui.p2_yaw = p2_yaw;

            g_pose_speed.store(pb4::clampf(p2_ps, 0.0f, 2.0f), std::memory_order_release);
            g_look_at_strength.store(pb4::clampf(p2_ls / 100.0f, 0.0f, 1.0f), std::memory_order_release);
            g_hide_idle_props.store(p2_hp, std::memory_order_release);
            if (found_p2_scrub_seq) {
                g_last_ram_scrub_seq = p2_scrub_seq;
                if (p2_scrub_seq > g_last_scrub_seq) {
                    g_last_scrub_seq = p2_scrub_seq;
                }
            }
            if (p2_pp) {
                g_applying_from_lua = true;
                pg::apply_pose_control_state(pg::g.poseActive, true, false);
                g_applying_from_lua = false;
                g_pose_paused.store(true, std::memory_order_release);
            }
            if (p2_expr > 0) {
                g_applying_from_lua = true;
                pg::apply_selection_state(pg::g.cat, pg::g.pose, p2_expr, pg::g.look, true);
                g_applying_from_lua = false;
                g_requested_expr_idx = pg::g.expr;
                g_expr_apply_requested = true;
            }
            if (p2_look > 0) {
                g_applying_from_lua = true;
                pg::apply_selection_state(pg::g.cat, pg::g.pose, pg::g.expr, p2_look, true);
                g_applying_from_lua = false;
                g_look_at_mode.store(pg::ClampInt(pg::g.look, 0, pg::kLookCount - 1), std::memory_order_release);
            }
        } else {
            if (std::fabs(p2_ps - g_ram_ui.p2_pose_speed) > 0.005f) {
                g_pose_speed.store(pb4::clampf(p2_ps, 0.0f, 2.0f), std::memory_order_release);
                if (!p2_pp && p2_ps > 0.0001f) {
                    g_pose_scrub_pinned.store(false, std::memory_order_release);
                    g_pose_clock_last_qpc.store(0, std::memory_order_release);
                }
                g_ram_ui.p2_pose_speed = p2_ps;
            }
            if (p2_pp != g_ram_ui.p2_pose_paused) {
                g_applying_from_lua = true;
                pg::apply_pose_control_state(pg::g.poseActive, p2_pp, false);
                g_applying_from_lua = false;
                g_pose_paused.store(p2_pp, std::memory_order_release);
                if (!p2_pp && g_pose_speed.load(std::memory_order_relaxed) > 0.0001f) {
                    g_pose_scrub_pinned.store(false, std::memory_order_release);
                    g_pose_clock_last_qpc.store(0, std::memory_order_release);
                }
                g_ram_ui.p2_pose_paused = p2_pp;
            }
            if (found_p2_scrub_seq && pb4::accept_scrub_seq_synced(p2_scrub_seq, g_last_ram_scrub_seq, g_last_scrub_seq)) {
                g_pose_scrub_norm.store(pb4::clampf(p2_tl, 0.0f, 1.0f), std::memory_order_release);
                g_pose_scrub_pending.store(true, std::memory_order_release);
            }
            g_ram_ui.p2_timeline = p2_tl;
            if (p2_expr != g_ram_ui.p2_expr) {
                g_applying_from_lua = true;
                pg::apply_selection_state(pg::g.cat, pg::g.pose, p2_expr, pg::g.look, true);
                g_applying_from_lua = false;
                g_requested_expr_idx = pg::g.expr;
                g_expr_apply_requested = true;
                trigger_faps_selection();
                g_ram_ui.p2_expr = p2_expr;
            }
            if (p2_look != g_ram_ui.p2_look) {
                g_applying_from_lua = true;
                pg::apply_selection_state(pg::g.cat, pg::g.pose, pg::g.expr, p2_look, true);
                g_applying_from_lua = false;
                g_look_at_mode.store(pg::ClampInt(pg::g.look, 0, pg::kLookCount - 1), std::memory_order_release);
                g_ram_ui.p2_look = p2_look;
            }
            if (std::fabs(p2_ls - g_ram_ui.p2_look_str) > 0.25f) {
                g_look_at_strength.store(pb4::clampf(p2_ls / 100.0f, 0.0f, 1.0f), std::memory_order_release);
                g_ram_ui.p2_look_str = p2_ls;
            }
            if (p2_hp != g_ram_ui.p2_hide_props) {
                const bool prev_hp = g_hide_idle_props.exchange(p2_hp, std::memory_order_release);
                if (!prev_hp && p2_hp) {
                    g_clear_props_requested.store(true, std::memory_order_release);
                }
                g_ram_ui.p2_hide_props = p2_hp;
            }
            if (std::fabs(p2_yaw - g_ram_ui.p2_yaw) > 0.05f) {
                g_applying_from_lua = true;
                pg::apply_transform_state(pb4::clampf(p2_yaw, -180.0f, 180.0f), pg::g.moveRight, pg::g.moveFwd);
                g_applying_from_lua = false;
                g_ram_ui.p2_yaw = p2_yaw;
            }
        }
        if (found_p2_pose_cmd) {
            apply_pose_command_state(p2_pose_cmd, p2_pp);
        }
    } else {
        g_ram_ui.has_p2 = false;
    }

    // Panel 4: Bone Gizmo (keep bone angles intact across Bone combo switches).
    if (found_p4) {
        std::lock_guard<std::mutex> lk(g_bones_mutex);
        if (!g_ram_ui.has_p4) {
            const bool init_non_zero = p4_show_gizmo ||
                std::fabs(p4_pitch) > 0.01f || std::fabs(p4_yaw) > 0.01f || std::fabs(p4_roll) > 0.01f ||
                std::fabs(p4_rx) > 0.0005f || std::fabs(p4_ry) > 0.0005f || std::fabs(p4_rz) > 0.0005f;
            if (init_non_zero) {
                g_lua_bones.gizmo_active = p4_show_gizmo;
                g_lua_bones.selected_slot = p4_bone;
                g_lua_bones.pyr_deg[p4_bone][0] = pb4::clampf(p4_pitch, -180.0f, 180.0f);
                g_lua_bones.pyr_deg[p4_bone][1] = pb4::clampf(p4_yaw, -180.0f, 180.0f);
                g_lua_bones.pyr_deg[p4_bone][2] = pb4::clampf(p4_roll, -180.0f, 180.0f);
                g_lua_bones.root_off[0] = pb4::clampf(p4_rx, -1.5f, 1.5f);
                g_lua_bones.root_off[1] = pb4::clampf(p4_ry, -1.5f, 1.5f);
                g_lua_bones.root_off[2] = pb4::clampf(p4_rz, -1.5f, 1.5f);
            }
        } else {
            g_lua_bones.gizmo_active = p4_show_gizmo;
            g_lua_bones.selected_slot = p4_bone;
            if (p4_bone == g_ram_ui.p4_bone) {
                if (std::fabs(p4_pitch - g_ram_ui.p4_pitch) > 0.01f ||
                    std::fabs(p4_yaw - g_ram_ui.p4_yaw) > 0.01f ||
                    std::fabs(p4_roll - g_ram_ui.p4_roll) > 0.01f) {
                    g_lua_bones.pyr_deg[p4_bone][0] = pb4::clampf(p4_pitch, -180.0f, 180.0f);
                    g_lua_bones.pyr_deg[p4_bone][1] = pb4::clampf(p4_yaw, -180.0f, 180.0f);
                    g_lua_bones.pyr_deg[p4_bone][2] = pb4::clampf(p4_roll, -180.0f, 180.0f);
                }
            }
            if (std::fabs(p4_rx - g_ram_ui.p4_rx) > 0.0005f ||
                std::fabs(p4_ry - g_ram_ui.p4_ry) > 0.0005f ||
                std::fabs(p4_rz - g_ram_ui.p4_rz) > 0.0005f) {
                g_lua_bones.root_off[0] = pb4::clampf(p4_rx, -1.5f, 1.5f);
                g_lua_bones.root_off[1] = pb4::clampf(p4_ry, -1.5f, 1.5f);
                g_lua_bones.root_off[2] = pb4::clampf(p4_rz, -1.5f, 1.5f);
            }
        }
        g_lua_bones.anatomical_limits = p4_anat_limits;
        g_anatomical_limits.store(p4_anat_limits, std::memory_order_release);
        if (found_p4_ik) {
            pb4::IkCommand cmd{};
            if (pb4::parse_ram_ik_command(p4_ik_text, &cmd)) {
                apply_ik_command_state_locked(cmd);
            }
        }
        const bool any_ov = g_lua_bones.has_any_override();
        g_gizmo_active.store(p4_show_gizmo || any_ov, std::memory_order_release);
        g_bones_any_override.store(any_ov, std::memory_order_release);
        if (p4_show_gizmo && (!g_ram_ui.has_p4 || !g_ram_ui.p4_show_gizmo) &&
            g_hide_idle_props.load(std::memory_order_relaxed)) {
            g_clear_props_requested.store(true, std::memory_order_release);
        }

        g_ram_ui.has_p4 = true;
        g_ram_ui.has_p4_ws = found_p4_ws;
        g_ram_ui.p4_wf = p4_wf;
        g_ram_ui.p4_ws = p4_ws;
        g_ram_ui.p4_show_gizmo = p4_show_gizmo;
        g_ram_ui.p4_bone = p4_bone;
        g_ram_ui.p4_pitch = p4_pitch;
        g_ram_ui.p4_yaw = p4_yaw;
        g_ram_ui.p4_roll = p4_roll;
        g_ram_ui.p4_rx = p4_rx;
        g_ram_ui.p4_ry = p4_ry;
        g_ram_ui.p4_rz = p4_rz;
    } else {
        g_ram_ui.has_p4 = false;
        g_ram_ui.has_p4_ws = false;
    }

    // Panel 5: Wind & Cloth Physics.
    if (found_p5) {
        const pb4::RamClothState st{p5_freeze, p5_wind_ov, p5_wind_dir, p5_wind_spd, p5_wind_lift, p5_grav_ov, p5_grav_scale};
        apply_ram_cloth_state(st);
    } else {
        g_ram_ui.has_p5 = false;
    }

    // Panel 6: Studio Lights.
    if (found_p6) {
        bool any_enabled = false;
        {
            std::lock_guard<std::mutex> lk(g_studio_lights_mutex);
            for (int s = 0; s < pb4::kStudioLightCount; ++s) {
                if (p6_has_slot[s]) {
                    g_studio_lights[s] = p6_lights[s];
                }
                if (g_studio_lights[s].enabled) {
                    any_enabled = true;
                }
            }
        }
        g_studio_lights_any_enabled.store(any_enabled, std::memory_order_release);
        g_suppress_lantern_light.store(p6_disable_lantern, std::memory_order_release);
    } else {
        reset_studio_lights_state();
    }
}

void on_frame(uint32_t, const void*, void*) {
    if (g_unloading.load(std::memory_order_acquire)) return;
    g_frame_thread_id.store(::GetCurrentThreadId(), std::memory_order_relaxed);
    ++g_frame_count;
    update_wall_dt();

    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    if (g_frame_count == 1) {
        probe_faps_once();
        ensure_services();
    }
    refresh_kliff_cache();
    if (g_dirty_turn || g_dirty_move) {
        flush_turn();
        flush_move();
    }
    if (!pg::g.open && !g_dirty_turn && !g_dirty_move &&
        std::fabs(g_want_deg) < 1e-4f && std::fabs(g_want_right) < 1e-4f && std::fabs(g_want_fwd) < 1e-4f) {
        g_have_base = false;
        g_base_m = nullptr;
    }
    if (g_scrub_sync_dirty.exchange(false, std::memory_order_acq_rel)) {
        g_sync_dirty = true;
    }
    if (g_cloth_reset_frames.load(std::memory_order_relaxed) > 0) {
        g_cloth_reset_frames.fetch_sub(1, std::memory_order_acq_rel);
    }

    if (!g_locale || !g_lua_bus) ensure_services();
    if (sync_locale() && g_ui && g_panel_id) {
        rebuild_native_panel();
    }

    poll_lua_bus_live_ram();
    if (!g_lua_bus_active) {
        poll_lua_ui_live_ram();
    }
    if (g_suppress_lantern_light.load(std::memory_order_acquire) &&
        !g_kliff_waist_valid.load(std::memory_order_acquire)) {
        if (!g_world_svc) ensure_services();
        if (g_world_svc && g_world_svc->snapshot_player_state) {
            bsx_world_player_state_v1 ps{};
            ps.struct_size = sizeof(ps);
            if (g_world_svc->snapshot_player_state(g_world_svc->context, &ps, nullptr, 0) == BSX_OK &&
                ps.has_position && std::isfinite(ps.position[0]) && std::isfinite(ps.position[1]) &&
                std::isfinite(ps.position[2])) {
                std::lock_guard<std::mutex> lk(g_kliff_waist_mutex);
                g_kliff_waist_pos = {
                    static_cast<float>(ps.position[0]),
                    static_cast<float>(ps.position[1]) + 1.0f,
                    static_cast<float>(ps.position[2]),
                };
                g_kliff_waist_valid.store(true, std::memory_order_release);
            }
        }
    }
    if (g_frame_count % 6 == 0) {
        poll_sync_from_lua();
        poll_bones_from_lua();
    }
    if (g_clear_props_requested.exchange(false, std::memory_order_acq_rel) && g_feat_idle_props.is_on()) {
        clear_kliff_idle_props("clear request");
    }
    process_native_pose_frame();
    process_native_expression_frame();

    {
        if (!g_local_to_model_fail_logged) {
            const char* fail_why = g_local_to_model_fail_reason.load(std::memory_order_relaxed);
            if (fail_why) {
                g_local_to_model_fail_logged = true;
                log_msg(BSX_LOG_WARN, "LocalToModel skipped Kliff: %s", fail_why);
            }
        }
        bool log_bones = false;
        ResolvedBonesCache rb_snap{};
        {
            std::lock_guard<std::mutex> lk(g_bones_mutex);
            if (g_resolved_bones.skeleton && !g_resolved_bones.logged_once) {
                g_resolved_bones.logged_once = true;
                log_bones = true;
                rb_snap = g_resolved_bones;
            }
        }
        if (log_bones) {
            log_msg(BSX_LOG_INFO, "resolved %u/%d humanoid bones (spine1=%d neck=%d head=%d)",
                    rb_snap.resolved_count, pb4::kBoneSlotCount,
                    rb_snap.spine1_idx, rb_snap.neck_idx, rb_snap.head_idx);
            if (rb_snap.resolved_count < static_cast<uint32_t>(pb4::kBoneSlotCount) && rb_snap.sample_count > 0) {
                log_msg(BSX_LOG_WARN, "sample bone names (%d): %s | %s | %s | %s | %s | %s",
                        rb_snap.sample_count,
                        rb_snap.sample_names[0], rb_snap.sample_names[1], rb_snap.sample_names[2],
                        rb_snap.sample_names[3], rb_snap.sample_names[4], rb_snap.sample_names[5]);
            }
        }
    }

    if (g_gizmo_active.load(std::memory_order_relaxed) && (g_frame_count - g_last_bones_push_frame >= 4)) {
        push_bones_to_lua();
    }

    if (g_pose_override_active.load(std::memory_order_relaxed) &&
        (g_frame_count - g_last_push_frame >= 12) &&
        std::fabs(g_pose_time_sec.load(std::memory_order_relaxed) - g_last_pushed.pose_time_sec) > 0.02f) {
        g_sync_dirty = true;
    }

    const bool status_transition =
        !g_last_pushed.valid || (g_last_clip_status != g_last_pushed.last_clip_status);
    if (g_sync_dirty && (status_transition || (g_frame_count - g_last_push_frame >= 12))) {
        push_sync_to_lua(false);
    }
    if (g_frame_count % 30 == 0) {
        refresh_overlay_widgets();
    }
}

void on_world_reset(uint32_t, const void*, void*) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    const bool had_state =
        pg::g.open || pg::g.poseActive || pg::g.posePaused ||
        g_pose_override_active.load(std::memory_order_relaxed) ||
        g_expr_override_active.load(std::memory_order_relaxed) ||
        g_look_at_mode.load(std::memory_order_relaxed) != 0 ||
        g_world_speed_override.load(std::memory_order_relaxed) ||
        g_world_frozen.load(std::memory_order_relaxed) ||
        g_cloth_freeze.load(std::memory_order_relaxed) ||
        g_cloth_gravity_override.load(std::memory_order_relaxed) ||
        g_cloth_wind_override.load(std::memory_order_relaxed) ||
        g_pose_pending_handle.ptr != nullptr || g_pose_active_handle.ptr != nullptr ||
        !g_active_clip_override.empty() || g_last_clip_status != "idle" ||
        std::fabs(pg::g.turnDeg) > 1e-4f || std::fabs(pg::g.moveRight) > 1e-4f ||
        std::fabs(pg::g.moveFwd) > 1e-4f;

    pg::g.open = false;
    pg::g.screen = nullptr;
    pg::g.page = 0;
    if (pg::g.poseActive || pg::g.posePaused) {
        pg::g.poseActive = false;
        pg::g.posePaused = false;
        ++pg::g.poseStopSeq;
    }
    g_photo_active.store(false, std::memory_order_release);
    g_pose_override_active.store(false, std::memory_order_release);
    g_expr_override_active.store(false, std::memory_order_release);
    g_pose_paused.store(false, std::memory_order_release);
    g_look_at_mode.store(0, std::memory_order_release);
    g_applied_expr_idx = -1;
    g_expr_pending_anim_data = nullptr;
    g_expr_pending_frames = 0;
    g_pose_play_requested = false;
    g_pose_stop_requested = false;
    g_expr_apply_requested = false;
    g_pose_scrub_pending.store(false, std::memory_order_release);
    g_pose_scrub_pinned.store(false, std::memory_order_release);
    g_scrub_sample_frames.store(0, std::memory_order_release);
    g_pose_clock_sec.store(0.0f, std::memory_order_release);
    g_pose_clock_valid.store(false, std::memory_order_release);
    g_pose_clock_last_qpc.store(0, std::memory_order_release);
    g_pose_apply_pending.store(false, std::memory_order_release);
    g_pose_time_sec.store(0.0f, std::memory_order_relaxed);
    g_pose_duration_sec.store(0.0f, std::memory_order_relaxed);
    g_hide_idle_props.store(false, std::memory_order_release);
    g_clear_props_requested.store(false, std::memory_order_release);
    g_scrub_sync_dirty.store(false, std::memory_order_release);
    g_world_speed_override.store(false, std::memory_order_release);
    g_world_frozen.store(false, std::memory_order_release);
    g_world_speed.store(1.0f, std::memory_order_release);
    restore_world_speed_on_reset_seh();
    g_cloth_freeze.store(false, std::memory_order_release);
    g_cloth_gravity_override.store(false, std::memory_order_release);
    g_cloth_gravity_scale.store(1.0f, std::memory_order_release);
    g_cloth_wind_override.store(false, std::memory_order_release);
    g_cloth_wind_dir_deg.store(0.0f, std::memory_order_release);
    g_cloth_wind_speed.store(0.0f, std::memory_order_release);
    g_cloth_wind_lift.store(0.0f, std::memory_order_release);
    g_cloth_reset_frames.store(0, std::memory_order_release);
    clear_cloth_overrides_on_reset_seh();
    reset_studio_lights_state();
    g_kliff_waist_valid.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lk(g_bones_mutex);
        g_resolved_bones = ResolvedBonesCache{};
        g_bone_world_snap.valid = false;
        g_look_calib.has_smoothed_dir = false;
        for (int c = 0; c < pb4::kIkChainCount; ++c) {
            g_lua_bones.ik[c].active = false;
        }
    }
    g_pose_wall_pre_frame.store(0, std::memory_order_relaxed);
    g_pose_wall_upd_frame.store(0, std::memory_order_relaxed);
    g_anatomical_limits.store(true, std::memory_order_release);
    g_pose_pending_path.clear();
    g_pose_loaded_path.clear();
    g_pose_pending_elapsed_sec = 0.0f;
    g_pose_diag_wait_logged = false;
    release_handle_safe(g_pose_pending_handle);
    release_handle_safe(g_pose_active_handle);
    g_kliff_actor.store(nullptr, std::memory_order_relaxed);
    g_kliff_body_model.store(nullptr, std::memory_order_relaxed);
    g_kliff_body_ap.store(nullptr, std::memory_order_relaxed);
    g_kliff_cloth_state.store(nullptr, std::memory_order_relaxed);
    g_kliff_cloth_ctrl.store(nullptr, std::memory_order_relaxed);
    g_kliff_pbd_model.store(nullptr, std::memory_order_relaxed);
    g_kliff_pbd_owner.store(nullptr, std::memory_order_relaxed);
    reset_lua_ui_baselines();
    g_have_base = false;
    g_base_m = nullptr;
    g_dirty_turn = false;
    g_dirty_move = false;
    g_want_deg = 0.0f;
    g_want_right = 0.0f;
    g_want_fwd = 0.0f;
    pg::g.turnDeg = 0.0f;
    pg::g.moveRight = 0.0f;
    pg::g.moveFwd = 0.0f;
    g_active_clip_override.clear();
    g_last_clip_status = "idle";
    g_last_clip_error.clear();
    stop_faps_if_active();
    if (had_state) {
        g_cpp_event_pending = true;
        push_sync_to_lua(false);
        refresh_overlay_widgets();
    }
}

void on_save_load(uint32_t, const void*, void*) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    g_title_reset_gate.on_save_load();
    on_world_reset(0, nullptr, nullptr);
}

void on_title_screen(uint32_t, const void*, void*) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    if (!g_title_reset_gate.on_title_screen_tick()) return;
    on_world_reset(0, nullptr, nullptr);
}

void on_world_ready(uint32_t, const void*, void*) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    g_title_reset_gate.on_world_ready();
}

// ---- Public C ABI service: "PhotoPose.Bridge/1" ----

bsx_result svc_get_state(void*, photo_pose_state_v1* out) {
    if (!out || out->struct_size < offsetof(photo_pose_state_v1, expression_name) + 64) return BSX_E_ARGS;
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    out->photo_mode_active = pg::g.open ? 1 : 0;
    out->page = static_cast<uint8_t>(pg::g.page);
    out->faps_available = g_faps_available ? 1 : 0;
    out->faps_playing = g_faps_playing ? 1 : 0;
    out->category_index = pg::g.cat;
    out->pose_index = pg::g.pose;
    out->expression_index = pg::g.expr;
    out->look_at_mode = pg::g.look;
    out->yaw_deg = pg::g.turnDeg;
    out->right_m = pg::g.moveRight;
    out->forward_m = pg::g.moveFwd;
    copy_cstr(out->category_name, sizeof(out->category_name), pg::CurrentCategoryName());
    const pt::Pose& p = pg::CurrentPose();
    if (p.variant) {
        std::snprintf(out->pose_name, sizeof(out->pose_name), "%s %d", p.label, p.variant);
    } else {
        copy_cstr(out->pose_name, sizeof(out->pose_name), p.label);
    }
    copy_cstr(out->expression_name, sizeof(out->expression_name), pg::CurrentEmotionName());
    if (out->struct_size >= sizeof(photo_pose_state_v1)) {
        out->pose_active = pg::g.poseActive ? 1 : 0;
        out->pose_paused = pg::g.posePaused ? 1 : 0;
        out->look_at_seen = g_lookat_seen.load(std::memory_order_relaxed) ? 1 : 0;
        out->eye_at_seen = g_eyeat_seen.load(std::memory_order_relaxed) ? 1 : 0;
        out->pose_stop_seq = pg::g.poseStopSeq;
    }
    return BSX_OK;
}

struct DeferredSelection {
    int32_t cat, pose, expr, look;
};

struct DeferredTransform {
    float yaw, right_m, fwd_m;
};

struct DeferredPoseControl {
    uint8_t active, paused, stop_now;
};

void apply_selection_locked(int32_t cat, int32_t pose, int32_t expr, int32_t look) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    g_active_clip_override.clear();
    if (pg::apply_selection_state(cat, pose, expr, look, true)) {
        g_cpp_event_pending = true;
        push_sync_to_lua(false);
        refresh_overlay_widgets();
    }
}

void apply_transform_locked(float yaw, float right_m, float fwd_m) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    if (pg::apply_transform_state(yaw, right_m, fwd_m)) {
        g_cpp_event_pending = true;
        push_sync_to_lua(false);
        refresh_overlay_widgets();
    }
}

void apply_pose_control_locked(uint8_t active, uint8_t paused, uint8_t stop_now) {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    if (pg::apply_pose_control_state(active != 0, paused != 0, stop_now != 0)) {
        g_cpp_event_pending = true;
        push_sync_to_lua(false);
        refresh_overlay_widgets();
    }
}

void reset_pose_locked() {
    std::lock_guard<std::recursive_mutex> lock(g_state_mutex);
    g_active_clip_override.clear();
    pg::reset_pose_state();
    g_cpp_event_pending = true;
    push_sync_to_lua(false);
    refresh_overlay_widgets();
}

bsx_result svc_set_selection(void*, int32_t cat, int32_t pose, int32_t expr, int32_t look) {
    if (g_unloading.load(std::memory_order_acquire)) return BSX_E_UNAVAILABLE;
    const unsigned long frame_tid = g_frame_thread_id.load(std::memory_order_relaxed);
    if (frame_tid == 0 || ::GetCurrentThreadId() == frame_tid) {
        apply_selection_locked(cat, pose, expr, look);
        return BSX_OK;
    }
    if (!g_bsx || !g_bsx->defer) return BSX_E_UNAVAILABLE;
    auto* args = new DeferredSelection{cat, pose, expr, look};
    const bsx_result rc = g_bsx->defer(
        g_bsx->self,
        [](void* u) {
            auto* a = static_cast<DeferredSelection*>(u);
            if (!g_unloading.load(std::memory_order_acquire)) {
                apply_selection_locked(a->cat, a->pose, a->expr, a->look);
            }
            delete a;
        },
        args);
    if (rc != BSX_OK) delete args;
    return rc;
}

bsx_result svc_set_transform(void*, float yaw_deg, float right_m, float forward_m) {
    if (g_unloading.load(std::memory_order_acquire)) return BSX_E_UNAVAILABLE;
    const unsigned long frame_tid = g_frame_thread_id.load(std::memory_order_relaxed);
    if (frame_tid == 0 || ::GetCurrentThreadId() == frame_tid) {
        apply_transform_locked(yaw_deg, right_m, forward_m);
        return BSX_OK;
    }
    if (!g_bsx || !g_bsx->defer) return BSX_E_UNAVAILABLE;
    auto* args = new DeferredTransform{yaw_deg, right_m, forward_m};
    const bsx_result rc = g_bsx->defer(
        g_bsx->self,
        [](void* u) {
            auto* a = static_cast<DeferredTransform*>(u);
            if (!g_unloading.load(std::memory_order_acquire)) {
                apply_transform_locked(a->yaw, a->right_m, a->fwd_m);
            }
            delete a;
        },
        args);
    if (rc != BSX_OK) delete args;
    return rc;
}

bsx_result svc_reset_pose(void*) {
    if (g_unloading.load(std::memory_order_acquire)) return BSX_E_UNAVAILABLE;
    const unsigned long frame_tid = g_frame_thread_id.load(std::memory_order_relaxed);
    if (frame_tid == 0 || ::GetCurrentThreadId() == frame_tid) {
        reset_pose_locked();
        return BSX_OK;
    }
    if (!g_bsx || !g_bsx->defer) return BSX_E_UNAVAILABLE;
    return g_bsx->defer(
        g_bsx->self,
        [](void*) {
            if (!g_unloading.load(std::memory_order_acquire)) reset_pose_locked();
        },
        nullptr);
}

bsx_result svc_read_tick_stats(void*, photo_pose_tick_stats_v1* out) {
    if (!out || out->struct_size < sizeof(*out)) return BSX_E_ARGS;
    out->probe_enabled = g_feat_probe.is_on() ? 1 : 0;
    out->photo_mode_active = g_photo_active.load(std::memory_order_relaxed) ? 1 : 0;
    out->reserved[0] = 0;
    out->reserved[1] = 0;
    out->game_update_total = g_game_update_total.load(std::memory_order_relaxed);
    out->game_update_dt_zero = g_game_update_dt_zero.load(std::memory_order_relaxed);
    out->field_time_total = g_field_time_total.load(std::memory_order_relaxed);
    out->field_time_dt_zero = g_field_time_dt_zero.load(std::memory_order_relaxed);
    out->pose_upload_total = g_pose_upload_total.load(std::memory_order_relaxed);
    out->pose_upload_dt_zero = g_pose_upload_dt_zero.load(std::memory_order_relaxed);
    out->last_game_dt = g_last_game_dt.load(std::memory_order_relaxed);
    out->last_field_dt = g_last_field_dt.load(std::memory_order_relaxed);
    return BSX_OK;
}

bsx_result svc_set_pose_control(void*, uint8_t active, uint8_t paused, uint8_t stop_now) {
    if (g_unloading.load(std::memory_order_acquire)) return BSX_E_UNAVAILABLE;
    const unsigned long frame_tid = g_frame_thread_id.load(std::memory_order_relaxed);
    if (frame_tid == 0 || ::GetCurrentThreadId() == frame_tid) {
        apply_pose_control_locked(active, paused, stop_now);
        return BSX_OK;
    }
    if (!g_bsx || !g_bsx->defer) return BSX_E_UNAVAILABLE;
    auto* args = new DeferredPoseControl{active, paused, stop_now};
    const bsx_result rc = g_bsx->defer(
        g_bsx->self,
        [](void* u) {
            auto* a = static_cast<DeferredPoseControl*>(u);
            if (!g_unloading.load(std::memory_order_acquire)) {
                apply_pose_control_locked(a->active, a->paused, a->stop_now);
            }
            delete a;
        },
        args);
    if (rc != BSX_OK) delete args;
    return rc;
}

photo_pose_bridge_service_v1 g_bridge_service = {
    sizeof(photo_pose_bridge_service_v1),
    PHOTO_POSE_BRIDGE_API_VERSION,
    nullptr,
    svc_get_state,
    svc_set_selection,
    svc_set_transform,
    svc_reset_pose,
    svc_read_tick_stats,
    svc_set_pose_control
};

// ---- Shared actor-chain / anim-hook setup ----

bool init_shared_actor_offsets() {
    const auto off_mgr = cdal::value(ids::WorldSystem::ActorManager);
    const auto off_ctrl = cdal::value(ids::ClientActorManager::ControlledActor);
    const auto off_comp = cdal::value(ids::Actor::Components);
    const auto off_cctrl = cdal::value(ids::ActorComponents::CharacterControl);
    const auto off_sync = cdal::value(ids::ActorComponents::TransformSync);
    if (!off_mgr || !off_ctrl || !off_comp || !off_cctrl || !off_sync) return false;

    g_world_instance_ptr = cdal::ptr<uint8_t**>(ids::WorldSystem::sInstance);
    g_off_actor_mgr = static_cast<size_t>(*off_mgr);
    g_off_ctrl_actor = static_cast<size_t>(*off_ctrl);
    g_off_components = static_cast<size_t>(*off_comp);
    g_off_char_ctrl = static_cast<size_t>(*off_cctrl);
    g_off_transform_sync = static_cast<size_t>(*off_sync);
    return g_world_instance_ptr != nullptr;
}

bool ensure_anim_guard_hooks(std::string* err_out) {
    if (g_anim_hooks_installed) return true;
    const bool ok =
        g_hook_play_clip.install_at(g_pack.address(pack_ids::AnimPlayer::PlayLayerClip), &detour_play_clip, kHookOpts, err_out) &&
        g_hook_play_queued.install_at(g_pack.address(pack_ids::AnimPlayer::PlayLayerClipQueued), &detour_play_queued, kHookOpts, err_out) &&
        g_hook_stop_layer.install_at(g_pack.address(pack_ids::AnimPlayer::StopLayer), &detour_stop_layer, kHookOpts, err_out) &&
        g_hook_stop_alt.install_at(g_pack.address(pack_ids::AnimPlayer::StopLayerAlt), &detour_stop_alt, kHookOpts, err_out);
    if (!ok) {
        g_hook_play_clip.reset();
        g_hook_play_queued.reset();
        g_hook_stop_layer.reset();
        g_hook_stop_alt.reset();
        return false;
    }
    g_anim_hooks_installed = true;
    return true;
}

bool ensure_scene_dt_hooks(std::string* err_out) {
    if (g_scene_hooks_installed) return true;
    const bool ok =
        g_hook_update_scene.install(ids::Unclassified::CharacterSceneUpdateScene_Handler, &detour_update_scene, kHookOpts, err_out) &&
        g_hook_update_bones.install_at(g_pack.address(pack_ids::CharacterScene::UpdateBones), &detour_update_bones, kHookOpts, err_out) &&
        g_hook_ap_update.install_at(g_pack.address(pack_ids::AnimPlayer::Update), &detour_ap_update, kHookOpts, err_out) &&
        g_hook_ap_pre_update.install_at(g_pack.address(pack_ids::AnimPlayer::PreUpdate), &detour_ap_pre_update, kHookOpts, err_out);
    if (!ok) {
        g_hook_ap_pre_update.reset();
        g_hook_ap_update.reset();
        g_hook_update_scene.reset();
        g_hook_update_bones.reset();
        return false;
    }
    g_scene_hooks_installed = true;
    return true;
}

// ---- Feature setup ----

void install_menu_feature() {
    std::string missing;
    if (!g_feat_menu.require({
            ids::UiControl::SetTextWithMode,
            ids::LocalStringInfoManager::sInstance,
            ids::pa::UIGamePlayControlCommonGridList::Slot181},
            &missing)) {
        log_msg(BSX_LOG_ERROR, "Native Photo Menu off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    if (!g_pack.ready()) {
        const std::string reason = "site pack photo-pose-bridge unavailable: " + g_pack.last_error();
        log_msg(BSX_LOG_ERROR, "%s", reason.c_str());
        g_feat_menu.off(reason, cdal::FeatureError::Dependency);
        return;
    }

    std::string pack_missing;
    if (!g_pack.require({
            pack_ids::PhotoMode::vftable,
            pack_ids::PhotoMode::Open,
            pack_ids::PhotoMode::Close,
            pack_ids::PhotoMode::InputHandler,
            pack_ids::PhotoMode::SliderChanged,
            pack_ids::PhotoMode::ValueChanged,
            pack_ids::PhotoMode::RowUpdate,
            pack_ids::PhotoMode::StockLabelIds,
            pack_ids::LocalString::Lookup,
            pack_ids::LocalString::FallbackEntry,
            pack_ids::CommonGridList::vftable,
            pack_ids::CommonGridList::BuildSlots,
            pack_ids::CommonGridList::PlaceThumb,
            pack_ids::CommonGridList::SizeScrollBar,
            pack_ids::CommonGridList::Refresh},
            &pack_missing)) {
        const std::string reason = "site pack missing on " + g_pack.build() + ": " + pack_missing;
        log_msg(BSX_LOG_ERROR, "%s", reason.c_str());
        g_feat_menu.off(reason, cdal::FeatureError::MissingId);
        return;
    }

    const uintptr_t photo_vt = g_pack.address(pack_ids::PhotoMode::vftable);
    const uintptr_t rtti_vt = cdal::find_vtable("pa::uiCommonScript::UIGamePlayControlPhotoMode");
    if (rtti_vt && rtti_vt != photo_vt) {
        const char* reason = "UIGamePlayControlPhotoMode RTTI vtable disagrees with site pack";
        log_msg(BSX_LOG_ERROR, "%s", reason);
        g_feat_menu.off(reason, cdal::FeatureError::Unsupported);
        return;
    }

    pg::g.photoVtable = photo_vt;
    pg::g.listVtable = g_pack.address(pack_ids::CommonGridList::vftable);
    pg::g.fnBuild = g_pack.address(pack_ids::CommonGridList::BuildSlots);
    pg::g.fnSetCount = cdal::address(ids::pa::UIGamePlayControlCommonGridList::Slot181);
    pg::g.fnBarSize = g_pack.address(pack_ids::CommonGridList::SizeScrollBar);
    pg::g.fnThumbPos = g_pack.address(pack_ids::CommonGridList::PlaceThumb);
    pg::g.refresh = reinterpret_cast<pg::RefreshFn>(g_pack.address(pack_ids::CommonGridList::Refresh));
    pg::g.setLabel = cdal::ptr<pg::LabelFn>(ids::UiControl::SetTextWithMode);
    pg::g.stockLabel = &stock_label_lookup;
    pg::g.thread = &current_thread_id;
    pg::g.note = &core_note;
    pg::g.turn = &request_turn;
    pg::g.move = &request_move;
    pg::g.sessionStart = &session_start;
    pg::g.onStateChanged = &on_core_state_changed;
    pg::g.onSelectionChanged = &on_core_selection_changed;
    pg::g.onPoseControlChanged = &on_core_pose_control_changed;

    pg::g.origOpen = [](void* s) -> uintptr_t { return g_hook_open.original()(s); };
    pg::g.origClose = [](void* s) -> uintptr_t { return g_hook_close.original()(s); };
    pg::g.origHandler = [](void* s, void* a, void* ctl, uintptr_t d, uintptr_t e, uintptr_t f, uintptr_t g7, uintptr_t h8) -> uintptr_t {
        return g_hook_handler.original()(s, a, ctl, d, e, f, g7, h8);
    };
    pg::g.origSlider = [](void* s, void* sl, uintptr_t ph, float v) -> uintptr_t {
        return g_hook_slider.original()(s, sl, ph, v);
    };
    pg::g.origValue = [](void* s, void* a, uintptr_t b, uintptr_t c) -> uintptr_t {
        return g_hook_value.original()(s, a, b, c);
    };
    pg::g.origRow = [](void* s, void* l, uintptr_t ph, void* item, uintptr_t idx) -> uintptr_t {
        return g_hook_row.original()(s, l, ph, item, idx);
    };

    g_loc_table_ptr = cdal::ptr<void**>(ids::LocalStringInfoManager::sInstance);
    g_loc_lookup = reinterpret_cast<LookupFn>(g_pack.address(pack_ids::LocalString::Lookup));
    g_loc_fallback = reinterpret_cast<void**>(g_pack.address(pack_ids::LocalString::FallbackEntry));
    g_label_ids = reinterpret_cast<const uint16_t*>(g_pack.address(pack_ids::PhotoMode::StockLabelIds));

    std::string err;
    const bool ok =
        g_hook_row.install_at(g_pack.address(pack_ids::PhotoMode::RowUpdate), &detour_row, kHookOpts, &err) &&
        g_hook_value.install_at(g_pack.address(pack_ids::PhotoMode::ValueChanged), &detour_value, kHookOpts, &err) &&
        g_hook_slider.install_at(g_pack.address(pack_ids::PhotoMode::SliderChanged), &detour_slider, kHookOpts, &err) &&
        g_hook_handler.install_at(g_pack.address(pack_ids::PhotoMode::InputHandler), &detour_handler, kHookOpts, &err) &&
        g_hook_close.install_at(g_pack.address(pack_ids::PhotoMode::Close), &detour_close, kHookOpts, &err) &&
        g_hook_open.install_at(g_pack.address(pack_ids::PhotoMode::Open), &detour_open, kHookOpts, &err);

    if (!ok) {
        g_hook_open.reset();
        g_hook_close.reset();
        g_hook_handler.reset();
        g_hook_slider.reset();
        g_hook_value.reset();
        g_hook_row.reset();
        log_msg(BSX_LOG_ERROR, "Native Photo Menu hook failed: %s", err.c_str());
        g_feat_menu.off(err, cdal::FeatureError::HookFailed);
        return;
    }

    log_msg(BSX_LOG_INFO, "Native Photo Menu hooks installed (pack build %s, exact=%d)",
            g_pack.build().c_str(), g_pack.exact_match() ? 1 : 0);
}

void install_move_feature() {
    std::string missing;
    if (!g_feat_move.require({
            ids::WorldSystem::sInstance,
            ids::WorldSystem::ActorManager,
            ids::ClientActorManager::ControlledActor,
            ids::Actor::Components,
            ids::ActorComponents::CharacterControl,
            ids::ActorComponents::TransformSync,
            ids::pa::ClientTransformSyncActorComponent::SetPendingTransform},
            &missing)) {
        log_msg(BSX_LOG_ERROR, "Character Turn and Move off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    if (!init_shared_actor_offsets()) {
        g_feat_move.off("missing offset value", cdal::FeatureError::MissingId);
        return;
    }

    if (g_pack.ready()) {
        g_set_pending_rotation = reinterpret_cast<SetPendingRotationFn>(
            g_pack.address(pack_ids::Movement::SetPendingRotation));
    }
    log_msg(BSX_LOG_INFO, "Character Turn and Move ready (SetPendingRotation=%s)",
            g_set_pending_rotation ? "pack" : "slot-fallback");
}

void install_poses_feature() {
    if (!g_cfg_native_poses) {
        g_feat_poses.off("disabled by NativePoses=0", cdal::FeatureError::Disabled);
        return;
    }
    if (!g_pack.ready()) {
        g_feat_poses.off("site pack photo-pose-bridge unavailable", cdal::FeatureError::Dependency);
        return;
    }

    std::string missing;
    if (!g_feat_poses.require({
            ids::WorldSystem::sInstance,
            ids::WorldSystem::ActorManager,
            ids::ClientActorManager::ControlledActor,
            ids::Actor::Components,
            ids::ActorComponents::CharacterControl,
            ids::EnginePath::ConstructNormalized,
            ids::StringStorage::Release,
            ids::StringStorage::sEmptyString,
            ids::RefCountedHandle::Release,
            ids::Unclassified::CharacterSceneUpdateScene_Handler},
            &missing)) {
        log_msg(BSX_LOG_WARN, "Native Poses off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    std::string pack_missing;
    if (!g_pack.require({
            pack_ids::AnimationManager::gInstance,
            pack_ids::AnimationManager::LoadAnimationData,
            pack_ids::AnimPlayRequest::Reset,
            pack_ids::AnimPlayer::PlayLayerClip,
            pack_ids::AnimPlayer::PlayLayerClipQueued,
            pack_ids::AnimPlayer::StopLayer,
            pack_ids::AnimPlayer::StopLayerAlt,
            pack_ids::Model::EnsureAnimPlayer,
            pack_ids::LayerNode::GetClipNode,
            pack_ids::ClipNode::Seek,
            pack_ids::CharacterScene::UpdateBones,
            pack_ids::AnimPlayer::Update,
            pack_ids::AnimPlayer::PreUpdate},
            &pack_missing)) {
        g_feat_poses.off(pack_missing, cdal::FeatureError::MissingId);
        log_msg(BSX_LOG_WARN, "Native Poses site pack missing: %s", pack_missing.c_str());
        return;
    }

    if (!init_shared_actor_offsets()) {
        g_feat_poses.off("missing actor offset value", cdal::FeatureError::MissingId);
        return;
    }

    g_anim_mgr_global = reinterpret_cast<void***>(g_pack.address(pack_ids::AnimationManager::gInstance));
    g_empty_string_sentinel = cdal::ptr<void*>(ids::StringStorage::sEmptyString);
    g_fn_construct_normalized = cdal::ptr<ConstructNormalizedFn>(ids::EnginePath::ConstructNormalized);
    g_fn_string_release = cdal::ptr<StringReleaseFn>(ids::StringStorage::Release);
    g_fn_ref_release = cdal::ptr<RefReleaseFn>(ids::RefCountedHandle::Release);
    g_fn_load_anim_data = reinterpret_cast<LoadAnimationDataFn>(g_pack.address(pack_ids::AnimationManager::LoadAnimationData));
    g_fn_req_reset = reinterpret_cast<ReqResetFn>(g_pack.address(pack_ids::AnimPlayRequest::Reset));
    g_fn_ensure_anim_player = reinterpret_cast<EnsureAnimPlayerFn>(g_pack.address(pack_ids::Model::EnsureAnimPlayer));
    g_fn_layer_get_clip_node = reinterpret_cast<LayerGetClipNodeFn>(g_pack.address(pack_ids::LayerNode::GetClipNode));
    g_fn_clip_seek = reinterpret_cast<ClipNodeSeekFn>(g_pack.address(pack_ids::ClipNode::Seek));

    std::string err;
    if (!ensure_anim_guard_hooks(&err) || !ensure_scene_dt_hooks(&err)) {
        g_feat_poses.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "Native Poses hooks failed: %s", err.c_str());
        return;
    }

    log_msg(BSX_LOG_INFO, "Native Poses active (.paa async loader + ActionChart guard + dt=0/freeze hooks)");
}

void install_expressions_feature() {
    if (!g_cfg_native_expr) {
        g_feat_expr.off("disabled by NativeExpressions=0", cdal::FeatureError::Disabled);
        return;
    }
    if (!g_pack.ready()) {
        g_feat_expr.off("site pack photo-pose-bridge unavailable", cdal::FeatureError::Dependency);
        return;
    }

    std::string missing;
    if (!g_feat_expr.require({
            ids::WorldSystem::sInstance,
            ids::WorldSystem::ActorManager,
            ids::ClientActorManager::ControlledActor,
            ids::Actor::Components,
            ids::ActorComponents::CharacterControl,
            ids::StringStorage::sEmptyString,
            ids::Hash::Bytes32,
            ids::pa::IndexedStringA::Intern,
            ids::Unclassified::CharacterSceneUpdateScene_Handler},
            &missing)) {
        log_msg(BSX_LOG_WARN, "Native Expressions off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    std::string pack_missing;
    if (!g_pack.require({
            pack_ids::AnimPlayRequest::Reset,
            pack_ids::AnimPlayer::PlayLayerClip,
            pack_ids::AnimPlayer::PlayLayerClipQueued,
            pack_ids::AnimPlayer::StopLayer,
            pack_ids::AnimPlayer::StopLayerAlt,
            pack_ids::AnimPlayer::SetLayerWeight,
            pack_ids::Model::EnsureAnimPlayer,
            pack_ids::EmotionAnimationSet::Lookup,
            pack_ids::EmotionAnimationSet::sEmptyHandle,
            pack_ids::FaceMask_System,
            pack_ids::CharacterScene::UpdateBones},
            &pack_missing)) {
        g_feat_expr.off(pack_missing, cdal::FeatureError::MissingId);
        log_msg(BSX_LOG_WARN, "Native Expressions site pack missing: %s", pack_missing.c_str());
        return;
    }

    if (!init_shared_actor_offsets()) {
        g_feat_expr.off("missing actor offset value", cdal::FeatureError::MissingId);
        return;
    }

    g_empty_string_sentinel = cdal::ptr<void*>(ids::StringStorage::sEmptyString);
    g_fn_hash_bytes32 = cdal::ptr<HashBytes32Fn>(ids::Hash::Bytes32);
    g_fn_indexed_intern = cdal::ptr<IndexedInternFn>(ids::pa::IndexedStringA::Intern);
    g_fn_req_reset = reinterpret_cast<ReqResetFn>(g_pack.address(pack_ids::AnimPlayRequest::Reset));
    g_fn_ensure_anim_player = reinterpret_cast<EnsureAnimPlayerFn>(g_pack.address(pack_ids::Model::EnsureAnimPlayer));
    g_fn_set_layer_weight = reinterpret_cast<SetLayerWeightFn>(g_pack.address(pack_ids::AnimPlayer::SetLayerWeight));
    g_fn_emotion_lookup = reinterpret_cast<EmotionLookupFn>(g_pack.address(pack_ids::EmotionAnimationSet::Lookup));
    g_emotion_empty_handle = reinterpret_cast<void**>(g_pack.address(pack_ids::EmotionAnimationSet::sEmptyHandle));
    g_face_mask_system = reinterpret_cast<const uint32_t*>(g_pack.address(pack_ids::FaceMask_System));

    std::string err;
    if (!ensure_anim_guard_hooks(&err) || !ensure_scene_dt_hooks(&err)) {
        g_feat_expr.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "Native Expressions hooks failed: %s", err.c_str());
        return;
    }

    log_msg(BSX_LOG_INFO, "Native Expressions active (EmotionAnimationSet::Lookup + FaceMask_System + layers 5/6)");
}

void install_lookat_feature() {
    if (!g_cfg_native_lookat) {
        g_feat_lookat.off("disabled by NativeLookAt=0", cdal::FeatureError::Disabled);
        return;
    }
    if (!g_pack.ready()) {
        g_feat_lookat.off("site pack photo-pose-bridge unavailable", cdal::FeatureError::Dependency);
        return;
    }

    std::string missing;
    if (!g_feat_lookat.require({
            ids::WorldSystem::sInstance,
            ids::WorldSystem::ActorManager,
            ids::ClientActorManager::ControlledActor,
            ids::ViewRenderer::sInstance,
            ids::ViewRenderer::CameraPosition},
            &missing)) {
        log_msg(BSX_LOG_WARN, "Native LookAt off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    std::string pack_missing;
    if (!g_pack.require({
            pack_ids::PoseModifierLookAt::Update,
            pack_ids::PoseModifierEyeAt::Update},
            &pack_missing)) {
        g_feat_lookat.off(pack_missing, cdal::FeatureError::MissingId);
        log_msg(BSX_LOG_WARN, "Native LookAt site pack missing: %s", pack_missing.c_str());
        return;
    }

    const auto off_cam = cdal::value(ids::ViewRenderer::CameraPosition);
    if (!off_cam || !init_shared_actor_offsets()) {
        g_feat_lookat.off("missing camera/actor offset", cdal::FeatureError::MissingId);
        return;
    }
    g_view_renderer_ptr = cdal::ptr<uint8_t**>(ids::ViewRenderer::sInstance);
    g_off_camera_pos = static_cast<size_t>(*off_cam);

    std::string err;
    const bool ok =
        g_hook_lookat_update.install_at(g_pack.address(pack_ids::PoseModifierLookAt::Update),
                                        &detour_lookat_update, kHookOpts, &err) &&
        g_hook_eyeat_update.install_at(g_pack.address(pack_ids::PoseModifierEyeAt::Update),
                                       &detour_eyeat_update, kHookOpts, &err);
    if (!ok) {
        g_hook_lookat_update.reset();
        g_hook_eyeat_update.reset();
        g_feat_lookat.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "Native LookAt hooks failed: %s", err.c_str());
        return;
    }

    log_msg(BSX_LOG_INFO, "Native LookAt active (PoseModifierLookAt/EyeAt + ViewRenderer camera pos)");
}

void install_idle_props_feature() {
    if (!g_cfg_native_poses) {
        g_feat_idle_props.off("disabled by NativePoses=0", cdal::FeatureError::Disabled);
        return;
    }
    if (!g_pack.ready()) {
        g_feat_idle_props.off("site pack photo-pose-bridge unavailable", cdal::FeatureError::Dependency);
        return;
    }

    std::string missing;
    if (!g_feat_idle_props.require({
            ids::WorldSystem::sInstance,
            ids::WorldSystem::ActorManager,
            ids::ClientActorManager::ControlledActor,
            ids::Actor::Components,
            ids::ActorComponents::CharacterControl,
            ids::ClientFrameEventModelAttachmentSocket::Process,
            ids::pa::ClientFrameEventPrefab::Slot1},
            &missing)) {
        log_msg(BSX_LOG_WARN, "Idle Prop Suppression off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    std::string pack_missing;
    if (!g_pack.require({pack_ids::Appearance::DetachTransitionProp,
                         pack_ids::Appearance::DetachPrefab},
                        &pack_missing)) {
        g_feat_idle_props.off(pack_missing, cdal::FeatureError::MissingId);
        log_msg(BSX_LOG_WARN, "Idle Prop Suppression site pack missing: %s", pack_missing.c_str());
        return;
    }

    if (!init_shared_actor_offsets()) {
        g_feat_idle_props.off("missing actor offset value", cdal::FeatureError::MissingId);
        return;
    }

    g_fn_detach_transition_prop = reinterpret_cast<DetachTransitionPropFn>(
        g_pack.address(pack_ids::Appearance::DetachTransitionProp));
    g_fn_detach_prefab = reinterpret_cast<DetachPrefabFn>(
        g_pack.address(pack_ids::Appearance::DetachPrefab));

    std::string err;
    if (!g_hook_attach_socket.install(ids::ClientFrameEventModelAttachmentSocket::Process,
                                      &detour_attach_socket, kHookOpts, &err)) {
        g_feat_idle_props.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "Idle Prop Suppression hook failed: %s", err.c_str());
        return;
    }

    if (!g_hook_attach_prefab.install(ids::pa::ClientFrameEventPrefab::Slot1,
                                      &detour_attach_prefab, kHookOpts, &err)) {
        g_hook_attach_socket.reset();
        g_feat_idle_props.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "Idle Prop Suppression prefab hook failed: %s", err.c_str());
        return;
    }

    log_msg(BSX_LOG_INFO, "Idle Prop Suppression active (IDs 1288 + 2358 + DetachTransitionProp/DetachPrefab)");
}

void install_bones_feature() {
    if (!g_pack.ready()) {
        g_feat_bones.off("site pack photo-pose-bridge unavailable", cdal::FeatureError::Dependency);
        return;
    }

    std::string missing;
    if (!g_feat_bones.require({
            ids::WorldSystem::sInstance,
            ids::WorldSystem::ActorManager,
            ids::ClientActorManager::ControlledActor,
            ids::Actor::Components,
            ids::ActorComponents::CharacterControl,
            ids::ViewRenderer::sInstance,
            ids::ViewRenderer::CameraPosition,
            ids::pa::IndexedStringA::sTable},
            &missing)) {
        log_msg(BSX_LOG_WARN, "Skeleton Bone Posing off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    std::string pack_missing;
    if (!g_pack.require({pack_ids::CharacterScene::LocalToModel}, &pack_missing)) {
        g_feat_bones.off(pack_missing, cdal::FeatureError::MissingId);
        log_msg(BSX_LOG_WARN, "Skeleton Bone Posing site pack missing: %s", pack_missing.c_str());
        return;
    }

    const auto off_cam = cdal::value(ids::ViewRenderer::CameraPosition);
    if (!off_cam || !init_shared_actor_offsets()) {
        g_feat_bones.off("missing camera/actor offset", cdal::FeatureError::MissingId);
        return;
    }
    g_view_renderer_ptr = cdal::ptr<uint8_t**>(ids::ViewRenderer::sInstance);
    g_off_camera_pos = static_cast<size_t>(*off_cam);
    g_indexed_string_table_ptr = cdal::ptr<void**>(ids::pa::IndexedStringA::sTable);
    if (cdal::require({ids::Hash::Bytes32, ids::Unclassified::SortedPairTableLookup})) {
        g_fn_hash_bytes32 = cdal::ptr<HashBytes32Fn>(ids::Hash::Bytes32);
        g_fn_sorted_pair_lookup = cdal::ptr<SortedPairLookupFn>(ids::Unclassified::SortedPairTableLookup);
    }

    std::string err;
    if (!g_hook_local_to_model.install_at(g_pack.address(pack_ids::CharacterScene::LocalToModel),
                                          &detour_local_to_model, kHookOpts, &err)) {
        g_feat_bones.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "Skeleton Bone Posing LocalToModel hook failed: %s", err.c_str());
        return;
    }

    log_msg(BSX_LOG_INFO, "Skeleton Bone Posing active (CharacterScene::LocalToModel + 19-bone gizmo + unlimited LookAt)");
}

void install_probe_feature() {
    if (!g_cfg_probe_ticks) {
        g_feat_probe.off("disabled by ProbeTicksInPhoto=0", cdal::FeatureError::Disabled);
        log_msg(BSX_LOG_INFO, "dt=0 probe disabled by INI (ProbeTicksInPhoto=0)");
        return;
    }

    std::string missing;
    if (!g_feat_probe.require({
            ids::Game::Update,
            ids::FieldTime::Tick,
            ids::Unclassified::Copy64ByteBlocks},
            &missing)) {
        log_msg(BSX_LOG_WARN, "dt=0 probe off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    std::string err;
    g_probe_game_update = cdal::hooks::MidHook::create(ids::Game::Update, on_probe_game_update, kHookOpts, &err);
    if (!g_probe_game_update) {
        g_feat_probe.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "dt=0 probe Game::Update MidHook failed: %s", err.c_str());
        return;
    }
    g_probe_field_tick = cdal::hooks::MidHook::create(ids::FieldTime::Tick, on_probe_field_tick, kHookOpts, &err);
    if (!g_probe_field_tick) {
        g_probe_game_update.reset();
        g_feat_probe.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "dt=0 probe FieldTime::Tick MidHook failed: %s", err.c_str());
        return;
    }
    g_probe_pose_upload = cdal::hooks::MidHook::create(ids::Unclassified::Copy64ByteBlocks, on_probe_pose_upload, kHookOpts, &err);
    if (!g_probe_pose_upload) {
        g_probe_field_tick.reset();
        g_probe_game_update.reset();
        g_feat_probe.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "dt=0 probe Copy64ByteBlocks MidHook failed: %s", err.c_str());
        return;
    }

    log_msg(BSX_LOG_INFO, "dt=0 telemetry probes active on IDs 33, 158, 1906");
}

void install_world_speed_feature() {
    std::string missing;
    if (!g_feat_world_speed.require({
            ids::FrameTimer::Update_AfterOptionalScale,
            ids::FrameLoop::TimerData,
            ids::FrameTimer::Mode,
            ids::FrameTimer::Scale,
            ids::FrameTimer::GameDelta,
            ids::FrameTimer::UnscaledDelta},
            &missing)) {
        log_msg(BSX_LOG_WARN, "World Speed off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    const auto off_td = cdal::value(ids::FrameLoop::TimerData);
    const auto off_mode = cdal::value(ids::FrameTimer::Mode);
    const auto off_scale = cdal::value(ids::FrameTimer::Scale);
    if (!off_td || !off_mode || !off_scale || *off_td == 0 || *off_mode == 0 || *off_scale == 0) {
        g_feat_world_speed.off("missing timer offset value", cdal::FeatureError::MissingId);
        return;
    }
    g_off_timer_data = static_cast<size_t>(*off_td);
    g_off_timer_mode = static_cast<size_t>(*off_mode);
    g_off_timer_scale = static_cast<size_t>(*off_scale);

    std::string err;
    g_hook_world_speed = cdal::hooks::MidHook::create(
        ids::FrameTimer::Update_AfterOptionalScale, on_world_speed_timer, kHookOpts, &err);
    if (!g_hook_world_speed) {
        g_feat_world_speed.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "World Speed MidHook failed: %s", err.c_str());
        return;
    }

    log_msg(BSX_LOG_INFO, "World Speed & Freeze active (FrameTimer::Update_AfterOptionalScale)");
}

void install_cloth_feature() {
    if (!g_pack.ready()) {
        g_feat_cloth.off("site pack photo-pose-bridge unavailable", cdal::FeatureError::Dependency);
        return;
    }

    std::string missing;
    if (!g_feat_cloth.require({
            ids::WorldSystem::sInstance,
            ids::WorldSystem::ActorManager,
            ids::ClientActorManager::ControlledActor,
            ids::Actor::Components,
            ids::ActorComponents::CharacterControl},
            &missing)) {
        log_msg(BSX_LOG_WARN, "Wind & Cloth Physics off on CDAL %s: %s", cdal::build().c_str(), missing.c_str());
        return;
    }

    std::string pack_missing;
    if (!g_pack.require({
            pack_ids::AnimationManager::gInstance,
            pack_ids::Cloth::WindFrameUpdate,
            pack_ids::Cloth::SplineStateUpdate,
            pack_ids::Pbd::UpdateAll,
            pack_ids::Pbd::SchedulePasses,
            pack_ids::Pbd::WriteSceneObjParams,
            pack_ids::Pbd::UpdateFrameParams},
            &pack_missing)) {
        g_feat_cloth.off(pack_missing, cdal::FeatureError::MissingId);
        log_msg(BSX_LOG_WARN, "Wind & Cloth Physics site pack missing: %s", pack_missing.c_str());
        return;
    }

    if (!init_shared_actor_offsets()) {
        g_feat_cloth.off("missing actor offset value", cdal::FeatureError::MissingId);
        return;
    }

    std::string err;
    if (!g_hook_wind_frame.install_at(g_pack.address(pack_ids::Cloth::WindFrameUpdate), &detour_wind_frame_update, kHookOpts, &err) ||
        !g_hook_spline_state.install_at(g_pack.address(pack_ids::Cloth::SplineStateUpdate), &detour_spline_state_update, kHookOpts, &err) ||
        !g_hook_pbd_update_all.install_at(g_pack.address(pack_ids::Pbd::UpdateAll), &detour_pbd_update_all, kHookOpts, &err) ||
        !g_hook_pbd_schedule_passes.install_at(g_pack.address(pack_ids::Pbd::SchedulePasses), &detour_pbd_schedule_passes, kHookOpts, &err) ||
        !g_hook_pbd_write_params.install_at(g_pack.address(pack_ids::Pbd::WriteSceneObjParams), &detour_pbd_write_params, kHookOpts, &err) ||
        !g_hook_pbd_frame_params.install_at(g_pack.address(pack_ids::Pbd::UpdateFrameParams), &detour_pbd_frame_params, kHookOpts, &err)) {
        g_hook_pbd_frame_params.reset();
        g_hook_pbd_write_params.reset();
        g_hook_pbd_schedule_passes.reset();
        g_hook_pbd_update_all.reset();
        g_hook_spline_state.reset();
        g_hook_wind_frame.reset();
        g_feat_cloth.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "Wind & Cloth Physics hook failed: %s", err.c_str());
        return;
    }

    log_msg(BSX_LOG_INFO, "Wind & Cloth Physics active (6 Cloth/PBD hooks)");
}

void install_studio_lights_feature() {
    if (!g_pack.ready()) {
        g_feat_studio_lights.off("site pack photo-pose-bridge unavailable", cdal::FeatureError::Dependency);
        return;
    }

    std::string pack_missing;
    if (!g_pack.require({
            pack_ids::LightRenderBuffers::PackBegin_Mid,
            pack_ids::LightRenderBuffers::AltPackBegin_Mid,
            pack_ids::LightRenderBuffers::AddLight},
            &pack_missing)) {
        g_feat_studio_lights.off(pack_missing, cdal::FeatureError::MissingId);
        log_msg(BSX_LOG_WARN, "Studio Lights site pack missing: %s", pack_missing.c_str());
        return;
    }

    const uintptr_t addr_add = g_pack.address(pack_ids::LightRenderBuffers::AddLight);
    const uintptr_t addr_pack = g_pack.address(pack_ids::LightRenderBuffers::PackBegin_Mid);
    const uintptr_t addr_alt = g_pack.address(pack_ids::LightRenderBuffers::AltPackBegin_Mid);
    if (!addr_add || !addr_pack || !addr_alt) {
        g_feat_studio_lights.off("null LightRenderBuffers site address", cdal::FeatureError::MissingId);
        return;
    }
    g_fn_add_light = reinterpret_cast<AddLightFn>(addr_add);

    std::string err;
    g_hook_light_pack_sync = cdal::hooks::MidHook::create_at(addr_pack, on_light_pack_begin, kHookOpts, &err);
    if (!g_hook_light_pack_sync) {
        g_fn_add_light = nullptr;
        g_feat_studio_lights.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "Studio Lights PackBegin MidHook failed: %s", err.c_str());
        return;
    }

    g_hook_light_pack_alt = cdal::hooks::MidHook::create_at(addr_alt, on_light_pack_begin, kHookOpts, &err);
    if (!g_hook_light_pack_alt) {
        g_hook_light_pack_sync.reset();
        g_fn_add_light = nullptr;
        g_feat_studio_lights.off(err, cdal::FeatureError::HookFailed);
        log_msg(BSX_LOG_WARN, "Studio Lights AltPackBegin MidHook failed: %s", err.c_str());
        return;
    }

    g_feat_studio_lights.on();
    log_msg(BSX_LOG_INFO, "Studio Lights active (PackBegin + AltPackBegin MidHooks)");
}

void read_config() {
    if (!g_bsx || !g_bsx->config_int || !g_bsx->config_string || !g_bsx->self) return;
    g_cfg_enabled = g_bsx->config_int(g_bsx->self, "PhotoPoseBridge", "Enabled", 1) != 0;
    const int kp = g_bsx->config_int(g_bsx->self, "PhotoPoseBridge", "KeyPrev", 'Q');
    const int kn = g_bsx->config_int(g_bsx->self, "PhotoPoseBridge", "KeyNext", 'E');
    g_cfg_key_prev = (kp >= 8 && kp <= 254) ? kp : 'Q';
    g_cfg_key_next = (kn >= 8 && kn <= 254) ? kn : 'E';
    g_cfg_native_poses = g_bsx->config_int(g_bsx->self, "PhotoPoseBridge", "NativePoses", 1) != 0;
    g_cfg_native_expr = g_bsx->config_int(g_bsx->self, "PhotoPoseBridge", "NativeExpressions", 1) != 0;
    g_cfg_native_lookat = g_bsx->config_int(g_bsx->self, "PhotoPoseBridge", "NativeLookAt", 1) != 0;
    g_cfg_probe_ticks = g_bsx->config_int(g_bsx->self, "PhotoPoseBridge", "ProbeTicksInPhoto", 1) != 0;
    g_cfg_sync_enabled = g_bsx->config_int(g_bsx->self, "PhotoPoseBridge", "SyncEnabled", 1) != 0;
    g_cfg_faps_adapter = g_bsx->config_int(g_bsx->self, "PhotoPoseBridge", "FapsAdapter", 0) != 0;

    char folder[128] = {};
    g_bsx->config_string(g_bsx->self, "PhotoPoseBridge", "SyncScriptFolder",
                         "photo_studio_pose", folder, sizeof(folder));
    if (folder[0] != '\0') g_cfg_sync_folder = folder;
}

const bsx_plugin_info kPluginInfo = {
    sizeof(bsx_plugin_info),
    BSX_API_VERSION,
    kOwner,
    "0.2.0",
    "CDAL",
    nullptr,
    0,
    nullptr,
    nullptr,
    0,
    3,
};

}  // namespace

extern "C" BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) {
    return &kPluginInfo;
}

extern "C" BSX_EXPORT int bsx_plugin_load(const bsx_interface* iface) {
    if (!iface || iface->struct_size < sizeof(*iface) || iface->api_version < 3) return 0;
    g_bsx = iface;
    g_unloading.store(false, std::memory_order_release);

    read_config();
    if (!g_cfg_enabled) {
        g_feat_menu.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_move.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_poses.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_expr.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_lookat.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_probe.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_idle_props.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_bones.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_world_speed.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_cloth.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        g_feat_studio_lights.off("disabled by Enabled=0", cdal::FeatureError::Disabled);
        set_status("off: Enabled=0 in PhotoPoseBridge.dll.ini");
        log_msg(BSX_LOG_INFO, "disabled by Enabled=0");
        return 1;
    }

    if (!cdal::init()) {
        const std::string err = cdal::last_error();
        log_msg(BSX_LOG_ERROR, "cdal::init failed: %s", err.c_str());
        set_status("off: CDAL init failed");
        return 0;
    }

    if (!g_pack.open("photo-pose-bridge")) {
        log_msg(BSX_LOG_WARN, "site pack photo-pose-bridge failed to open: %s", g_pack.last_error().c_str());
    }

    pg::g.allowStandaloneTransform = true;
    g_title_reset_gate = pb4::TitleResetGate{};
    init_sync_paths();
    g_last_clip_status = "idle";
    g_last_clip_error.clear();

    install_menu_feature();
    install_move_feature();
    install_poses_feature();
    install_expressions_feature();
    install_lookat_feature();
    install_idle_props_feature();
    install_bones_feature();
    install_probe_feature();
    install_world_speed_feature();
    install_cloth_feature();
    install_studio_lights_feature();
    probe_faps_once();

    push_sync_to_lua_ex(true, true);

    if (g_bsx->get_service) {
        const auto* hk = static_cast<const bsx_hotkeys_service_v1*>(g_bsx->get_service(BSX_HOTKEYS_SERVICE));
        if (hk && hk->struct_size >= sizeof(*hk) && hk->api_version >= 1 && hk->register_key && hk->remove) {
            g_hotkeys = hk;
            (void)g_hotkeys->register_key(g_bsx->self, static_cast<uint32_t>(g_cfg_key_prev), 0,
                                          on_page_hotkey, nullptr, "PhotoPose Prev Page", &g_hotkey_prev);
            if (g_cfg_key_next != g_cfg_key_prev) {
                (void)g_hotkeys->register_key(g_bsx->self, static_cast<uint32_t>(g_cfg_key_next), 0,
                                              on_page_hotkey, nullptr, "PhotoPose Next Page", &g_hotkey_next);
            }
        } else {
            log_msg(BSX_LOG_WARN, "BSX.Hotkeys/1 unavailable; Q/E page toggle disabled");
        }
    }

    if (g_bsx->register_service) {
        (void)g_bsx->register_service(g_bsx->self, PHOTO_POSE_BRIDGE_SERVICE_V1, &g_bridge_service);
    }

    ensure_services();
    (void)g_bsx->subscribe(g_bsx->self, BSX_EVENT_PLUGINS_LOADED, on_plugins_loaded, nullptr);
    (void)g_bsx->subscribe(g_bsx->self, BSX_EVENT_FRAME, on_frame, nullptr);
    (void)g_bsx->subscribe(g_bsx->self, BSX_EVENT_SAVE_LOAD, on_save_load, nullptr);
    (void)g_bsx->subscribe(g_bsx->self, BSX_EVENT_TITLE_SCREEN, on_title_screen, nullptr);
    (void)g_bsx->subscribe(g_bsx->self, BSX_EVENT_WORLD_READY, on_world_ready, nullptr);

    if (g_feat_menu.is_on() && g_feat_poses.is_on()) {
        set_status("on: native Photo Pose menu + .paa posing");
    } else if (g_feat_menu.is_on()) {
        set_status("on: native Photo Pose menu + bridge");
    } else {
        set_status("partial: check bsx.log / hooks.log");
    }
    return 1;
}

extern "C" BSX_EXPORT void bsx_plugin_unload(void) {
    g_unloading.store(true, std::memory_order_release);

    stop_native_pose_layer(0.2f);
    stop_face_layer_on_players(0.2f);
    stop_faps_if_active();

    if (g_hotkeys && g_bsx && g_bsx->self && g_hotkeys->remove) {
        if (g_hotkey_prev) {
            (void)g_hotkeys->remove(g_bsx->self, g_hotkey_prev);
            g_hotkey_prev = 0;
        }
        if (g_hotkey_next) {
            (void)g_hotkeys->remove(g_bsx->self, g_hotkey_next);
            g_hotkey_next = 0;
        }
    }

    if (g_bsx && g_bsx->unsubscribe && g_bsx->self) {
        (void)g_bsx->unsubscribe(g_bsx->self, BSX_EVENT_PLUGINS_LOADED, on_plugins_loaded);
        (void)g_bsx->unsubscribe(g_bsx->self, BSX_EVENT_FRAME, on_frame);
        (void)g_bsx->unsubscribe(g_bsx->self, BSX_EVENT_SAVE_LOAD, on_save_load);
        (void)g_bsx->unsubscribe(g_bsx->self, BSX_EVENT_TITLE_SCREEN, on_title_screen);
        (void)g_bsx->unsubscribe(g_bsx->self, BSX_EVENT_WORLD_READY, on_world_ready);
    }

    if (g_ui && g_panel_id && g_ui->remove_panel) {
        (void)g_ui->remove_panel(g_ui->context, g_panel_id);
        g_panel_id = 0;
    }
    if (g_lua_bus && g_lua_bus_sub && g_lua_bus->unsubscribe) {
        (void)g_lua_bus->unsubscribe(g_lua_bus->context, g_lua_bus_sub);
        g_lua_bus_sub = 0;
    }
    g_lua_bus = nullptr;
    g_lua_bus_active = false;
    g_locale = nullptr;
    g_strings = &pb4::kBridgeStrings[0];
    g_locale_rev = 0;

    g_hook_open.reset();
    g_hook_close.reset();
    g_hook_handler.reset();
    g_hook_slider.reset();
    g_hook_value.reset();
    g_hook_row.reset();
    g_hook_play_clip.reset();
    g_hook_play_queued.reset();
    g_hook_stop_layer.reset();
    g_hook_stop_alt.reset();
    g_hook_ap_pre_update.reset();
    g_hook_ap_update.reset();
    g_hook_update_scene.reset();
    g_hook_update_bones.reset();
    g_hook_lookat_update.reset();
    g_hook_eyeat_update.reset();
    g_hook_attach_socket.reset();
    g_hook_attach_prefab.reset();
    g_blocked_prop_log_count.store(0, std::memory_order_relaxed);
    g_hook_local_to_model.reset();
    g_hook_pbd_frame_params.reset();
    g_hook_pbd_write_params.reset();
    g_hook_pbd_schedule_passes.reset();
    g_hook_pbd_update_all.reset();
    g_hook_spline_state.reset();
    reset_studio_lights_state();
    g_kliff_waist_valid.store(false, std::memory_order_release);
    g_world_svc = nullptr;
    g_hook_light_pack_sync.reset();
    g_hook_light_pack_alt.reset();
    g_fn_add_light = nullptr;
    g_hook_wind_frame.reset();
    g_hook_world_speed.reset();
    g_anim_hooks_installed = false;
    g_scene_hooks_installed = false;
    g_gizmo_active.store(false, std::memory_order_release);
    g_bones_any_override.store(false, std::memory_order_release);
    g_pose_wall_pre_frame.store(0, std::memory_order_relaxed);
    g_pose_wall_upd_frame.store(0, std::memory_order_relaxed);
    g_pose_clock_sec.store(0.0f, std::memory_order_release);
    g_pose_clock_valid.store(false, std::memory_order_release);
    g_pose_clock_last_qpc.store(0, std::memory_order_release);
    g_pose_apply_pending.store(false, std::memory_order_release);
    g_pose_time_sec.store(0.0f, std::memory_order_relaxed);
    g_anatomical_limits.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lk(g_bones_mutex);
        for (int c = 0; c < pb4::kIkChainCount; ++c) {
            g_lua_bones.ik[c].active = false;
        }
    }
    g_world_speed_override.store(false, std::memory_order_release);
    g_world_frozen.store(false, std::memory_order_release);
    g_world_speed.store(1.0f, std::memory_order_release);
    restore_world_speed_on_reset_seh();
    g_cloth_freeze.store(false, std::memory_order_release);
    g_cloth_gravity_override.store(false, std::memory_order_release);
    g_cloth_wind_override.store(false, std::memory_order_release);
    g_cloth_reset_frames.store(0, std::memory_order_release);
    clear_cloth_overrides_on_reset_seh();
    g_kliff_cloth_state.store(nullptr, std::memory_order_relaxed);
    g_kliff_cloth_ctrl.store(nullptr, std::memory_order_relaxed);
    g_kliff_pbd_model.store(nullptr, std::memory_order_relaxed);
    g_kliff_pbd_owner.store(nullptr, std::memory_order_relaxed);
    g_lua_ui = nullptr;
    g_hide_idle_props.store(false, std::memory_order_release);
    g_clear_props_requested.store(false, std::memory_order_release);
    reset_lua_ui_baselines();
    g_last_ram_pose_seq = 0;

    g_probe_game_update.reset();
    g_probe_field_tick.reset();
    g_probe_pose_upload.reset();

    pg::g.open = false;
    pg::g.poseActive = false;
    pg::g.posePaused = false;
    g_last_clip_status = "stopped";
    g_last_clip_error.clear();
    push_sync_to_lua_ex(true, false);
}
