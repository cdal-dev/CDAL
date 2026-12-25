// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "blood_physics_runtime.hpp"
#include "combat_anim_runtime.hpp"
#include "cutscene_handle.hpp"
#include "havok_powers_runtime.hpp"
#include "transform_math.hpp"
#include "vfx_runtime.hpp"
#include <cdal/cdal.h>
#include <cdal/ids.hpp>
#if defined(CDAL_HAS_HOOKS) && defined(_WIN32)
#include <cdal/hooks.hpp>
#endif
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "../src/physics_ray.hpp"
#endif

namespace bsx::lua::blood_physics_runtime {
namespace {
std::atomic<DiagnosticLogFn> g_diag_log_fn{nullptr};
std::atomic<QueueServerFallFn> g_server_fall_queue{nullptr};

void emit_diag_log(const char* msg) noexcept {
    if (!msg || msg[0] == '\0') return;
    const auto fn = g_diag_log_fn.load(std::memory_order_acquire);
    if (!fn) return;
    try {
        fn(msg);
    } catch (...) {}
}
}  // namespace

void set_diagnostic_log_fn(DiagnosticLogFn fn) noexcept {
    g_diag_log_fn.store(fn, std::memory_order_release);
}

void set_server_fall_queue(QueueServerFallFn queue) noexcept {
    g_server_fall_queue.store(queue, std::memory_order_release);
}

#if defined(CDAL_HAS_HOOKS) && defined(_WIN32)
namespace {

using detail::is_canon_ptr;

class SrwExclusiveGuard {
    SRWLOCK& lock_;
public:
    explicit SrwExclusiveGuard(SRWLOCK& lock) noexcept : lock_(lock) { AcquireSRWLockExclusive(&lock_); }
    ~SrwExclusiveGuard() { ReleaseSRWLockExclusive(&lock_); }
    SrwExclusiveGuard(const SrwExclusiveGuard&) = delete;
    SrwExclusiveGuard& operator=(const SrwExclusiveGuard&) = delete;
};

using TryCreateDecalFn = uint8_t(__fastcall*)(std::uintptr_t list, std::uintptr_t owner_comp,
                                              std::uintptr_t desc_78, std::uintptr_t out_byte);
using SkinnedDecalUpdateFn = void(__fastcall*)(std::uintptr_t list, float dt,
                                               std::uintptr_t owner_actor, std::uintptr_t r9_unused,
                                               uint8_t flag);
using UpdateMaterialFadeFn = void(__fastcall*)(std::uintptr_t rcx, std::uintptr_t owner_actor,
                                               std::uintptr_t elem, std::uintptr_t r9);
using BuildSkinnedDecalInstanceFn = void(__fastcall*)(std::uintptr_t decal_elem, std::uintptr_t out_gpu_inst,
                                                      std::uintptr_t skinned_mesh_ctx);
using ApplyEffectOverridesFn = void(__fastcall*)(std::uintptr_t spawn_param, const void* var_param_94,
                                                 const char* emitter_name);
using ApplySpawnParamsFn = void(__fastcall*)(std::uintptr_t effect_comp);
using EmitterInitFn = void(__fastcall*)(std::uintptr_t emitter_inst, std::uintptr_t init_ctx,
                                        float* total_duration_ptr, float* max_life_ptr);
using EmitterInitRenderBucketFn = void(__fastcall*)(std::uintptr_t emitter_inst, uint8_t preserve_194);
using EffectLimitRegisterFn = void(__fastcall*)(std::uintptr_t limit_mgr, std::uintptr_t effect_inst);
using AddSkinnedDecalFn = void(__fastcall*)(
    std::uintptr_t effect_comp, uint32_t uid, const void* pa_str_ptr, const void* transform_40,
    uint64_t created_ms, uint64_t stain_life_ms, uint64_t wet_life_ms,
    uint8_t flag_50, uint32_t flag_68);
using ActorLockAcquireFn = void*(__fastcall*)(void* lock_scope, void* lock_obj, uint8_t retain_flag);
using ActorLockReleaseFn = void(__fastcall*)(void* lock_scope);
using CollectHitsByModeFn = uint8_t(__fastcall*)(void* phys_ctx, const void* qdesc,
                                                 uint8_t mode, void** out_handle);
using CanActorsCollideFn = uint8_t(__fastcall*)(std::uintptr_t ctx, std::uintptr_t other_actor);
using SetRagdollPresetFn = uint8_t(__fastcall*)(std::uintptr_t comp, uint32_t source_tag,
                                                std::uintptr_t r8_arg, const void* r9_rec);
using EnqueueImpulseFn = void*(__fastcall*)(std::uintptr_t phys_comp, std::uintptr_t req);
using GetDefaultRagdollPresetNameFn = const std::uintptr_t*(__fastcall*)(uint32_t preset_index);
using RequestRagdollPresetFn = uint8_t(__fastcall*)(std::uintptr_t ragdoll_ctrl, const void* req_38);
using RagdollTickFn = void(__fastcall*)(std::uintptr_t ragdoll_ctrl, std::uintptr_t tick_ctx);
using ApplyRagdollPresetFn = void(__fastcall*)(std::uintptr_t dataset, std::uintptr_t preset_name_ptr,
                                               std::uintptr_t state_mgr, float transition_time,
                                               uint8_t arg4, uint8_t arg5);
using RagdollSetStrengthFn = void(__fastcall*)(std::uintptr_t state, std::uintptr_t state_mgr, float strength);
using FindCompEntryFn = std::uintptr_t(__fastcall*)(std::uintptr_t comp_table, const uint32_t* type_id);
using CastPhysicsOwnerFn = std::uintptr_t(__fastcall*)(std::uintptr_t comp_obj);
using ApplyHitDirImpulseFn = void(__fastcall*)(std::uintptr_t comp, float min_speed, float max_speed);
using GetRequiredBreakLevelFn = uint8_t(__fastcall*)(std::uintptr_t obj);
using IsLevelBreakableFn = uint8_t(__fastcall*)(std::uintptr_t obj, uint8_t attack_level);
using TriggerBreakFn = void(__fastcall*)(std::uintptr_t comp, std::uintptr_t break_req,
                                         uint8_t flag, std::uintptr_t filter_body);
using RegisterDebrisBodyFn = void(__fastcall*)(std::uintptr_t unused_rcx, const uint64_t* body_handle_ptr);
using BreakableInfoLookupFn = const void*(__fastcall*)(std::uintptr_t mgr, uint16_t key);
using SceneNodeGetMeshCompFn = std::uintptr_t(__fastcall*)(std::uintptr_t scene_node);
using MeshCompGetActiveMeshDataFn = std::uintptr_t(__fastcall*)(std::uintptr_t mesh_comp);
using GimmickInfoGetByRowFn = const void*(__fastcall*)(std::uintptr_t gimmick_mgr, uint32_t row);
using TryApplyAttackImpulseFn = uint8_t(__fastcall*)(
    std::uintptr_t obj, uint32_t arg1, uint32_t arg2, uint8_t attack_level,
    uint8_t break_mode, const uint32_t* attacker_id_ptr, uint64_t ctx_key,
    uint8_t allow_accum, uint8_t sub_flag, uint8_t* out_did_accum,
    const uint32_t* extra_id_ptr, uint8_t ignore_block_bit0);
using AddAttackImpulseCountFn = uint32_t(__fastcall*)(std::uintptr_t obj, uint32_t tag_hash);
using IsUnbreakableOrBlockedFn = uint8_t(__fastcall*)(std::uintptr_t obj, uint8_t ignore_block_bit0);
using CheckBreakableGimmickFn = uint8_t(__fastcall*)(std::uintptr_t obj, uint8_t attack_level);
using TryApplyPhysicsBreakFn = uint8_t(__fastcall*)(
    std::uintptr_t obj, float divisor, float threshold, float impulse,
    float mult, const uint32_t* attacker_id_ptr, uint8_t flag);
using TryApplyPhysicsBreakByPresetFn = uint8_t(__fastcall*)(
    std::uintptr_t obj, float threshold, float delta_vel, uint32_t unused_r9, uint8_t flag);
using TriggerRadialBreakFn = uint8_t(__fastcall*)(
    std::uintptr_t breakable_mgr, std::uintptr_t instigator_actor, uint64_t owner_key,
    const float* center_xyz, float radius, const void* impulse_desc_90,
    uint8_t attack_level, uint8_t use_dist_falloff);
using HknpMaterialDefaultCtorFn = void*(__fastcall*)(void* mat_50);
using PhysicsAllocateMaterialFn = uint16_t*(__fastcall*)(
    std::uintptr_t world, uint16_t* out_id, const void* mat_50);
using PhysicsSetBodyMaterialFn = void(__fastcall*)(
    std::uintptr_t world, uint64_t body_handle, uint16_t mat_id,
    uint32_t activation_mode, uint32_t update_caches_mode);
using PhysicsReaderGetMaterialLibFn = std::uintptr_t(__fastcall*)(std::uintptr_t reader);
using PhysicsReaderGetBodyFn = std::uintptr_t(__fastcall*)(std::uintptr_t reader, uint64_t body_handle);
using PhysicsReaderGetMotionFn = std::uintptr_t(__fastcall*)(std::uintptr_t reader, uint32_t motion_id);
using PhysicsReaderGetBodyVelFn = void(__fastcall*)(
    std::uintptr_t reader, uint64_t body_handle, float* out_lin4, float* out_ang4);
using PhysicsReaderGetBodyMassFn = float(__fastcall*)(std::uintptr_t reader, uint64_t body_handle);
using ActorGcRunFn = void(__fastcall*)(std::uintptr_t a1, std::uintptr_t a2,
                                       std::uintptr_t a3, std::uintptr_t a4);
using ServerActorLogoutFn = int32_t*(__fastcall*)(
    std::uintptr_t server_actor, int32_t* out_err, uint8_t reason, uint32_t err_no);
using ServerActorDoLogoutFn = int32_t*(__fastcall*)(
    std::uintptr_t server_actor, int32_t* out_err);
using PhysicsSetGravityFn = void(__fastcall*)(std::uintptr_t world, const float* vec4);
using PhysicsApplyImpulseFn = void(__fastcall*)(std::uintptr_t world, uint64_t body_handle,
                                                const float* vec4, uint32_t flags);
using PhysicsSetBodyVec4Fn = void(__fastcall*)(std::uintptr_t world, uint64_t body_handle,
                                               const float* vec4, uint32_t flags);
using PhysicsSetBodyFloatFn = void(__fastcall*)(std::uintptr_t world, uint64_t body_handle,
                                                float val, uint32_t flags);
using PhysicsActivateAabbFn = void(__fastcall*)(std::uintptr_t world, const float* aabb_8,
                                                uint64_t ignore_body_id);
using ClientNotifyDeadFn = void(__fastcall*)(std::uintptr_t status_comp, std::uintptr_t source_actor,
                                             uint64_t native_time, uint8_t reason, uint8_t flag_a);
using ClientReviveFn = int32_t*(__fastcall*)(std::uintptr_t status_comp, int32_t* out_result,
                                             uint64_t native_time);
using ApplyHpDeltaFn = uint8_t(__fastcall*)(std::uintptr_t stat_container, uint64_t native_time,
                                            int64_t requested_delta, std::uintptr_t source_actor,
                                            uint8_t f0, uint8_t f1, uint8_t f2, uint8_t f3,
                                            uint8_t f4, uint8_t f5, int64_t* out_hp);
using ApplyStatValueFn = void(__fastcall*)(std::uintptr_t stat_container, uint8_t flag,
                                           uint16_t stat_id, std::uintptr_t src_ctx,
                                           int64_t val_or_delta, std::uintptr_t out_ptr,
                                           uint8_t a7, uint8_t a8, uint16_t a9,
                                           std::uintptr_t a10);
using GetStatEntryFn = void*(__fastcall*)(std::uintptr_t stat_container, uint16_t stat_id);
using FrameEventSlot1Fn = uint32_t*(__fastcall*)(std::uintptr_t self, uint32_t* out_err,
                                                 std::uintptr_t event_wrap, std::uintptr_t ctx,
                                                 std::uintptr_t* actor_ctx);
using HandleTargetResultFn = void(__fastcall*)(std::uintptr_t attack_comp, std::uintptr_t decoded_result);
using BuildStateSpecsFn = void(__fastcall*)(std::uintptr_t dataset, std::uintptr_t preset_data,
                                             std::uintptr_t state_mgr, uint8_t arg3, uint8_t arg4,
                                             std::uintptr_t out_spec);
using CharStaticLookupFn = const void*(__fastcall*)(std::uintptr_t table, uint16_t char_id);
using ActorIsInBattleFn = uint8_t(__fastcall*)(std::uintptr_t actor);
using GetDamageCtxFn = std::uintptr_t(__fastcall*)(std::uintptr_t status_comp);
using RequestFallFn = uint8_t(__fastcall*)(std::uintptr_t tsync_comp, const void* fall_param_38);
using FindCharacterScopeFn = void*(__fastcall*)(std::uintptr_t mgr, void* out_scope, uint32_t actor_key);
using ActorScopeReleaseFn = void(__fastcall*)(void* scope);

struct ActorOffsets {
    bool resolved = false;
    bool valid = false;
    std::uintptr_t world_g = 0;
    std::uintptr_t off_am = 0;
    std::uintptr_t off_ctrl = 0;
    std::uintptr_t off_ak = 0;
    std::uintptr_t off_comp = 0;
    std::uintptr_t vt_cn = 0;
    std::uintptr_t vt_cc = 0;
    std::uintptr_t off_tsync_comp = 0;
    std::uintptr_t off_tsync_snap = 0;
    std::uintptr_t off_tsync_rel = 0;
    std::uintptr_t off_dead_flag = 0x293u;
    std::uintptr_t off_stat_container = 0;
    std::uintptr_t off_stat_current = 0;
    std::uintptr_t off_stat_max = 0;
};

enum class GlobalKind : uint8_t {
    IntMaxPieces = 1,
    BoolEarlyCull = 3,
    BoolStandinOpt = 4,
    FloatLifetime = 5,
    FloatFadeDuration = 6,
    FloatFadeDistance = 7,
    FloatLargeSizeThreshold = 8,
    FloatStandinFadeStart = 12,
    FloatStandinBodyThreshold = 9,
    FloatStandinMaxSize = 10,
    FloatFadeGate = 11,
    BoolDebrisNoCull = 13,
};

struct GlobalSlot {
    uint32_t id = 0;
    GlobalKind kind = GlobalKind::FloatLifetime;
    std::uintptr_t base_addr = 0;
    bool orig_saved = false;
    bool dirty = false;
    int32_t orig_i32 = 0;
    float orig_f32 = 0.0f;
    uint8_t orig_u8 = 1;
};

constexpr std::uintptr_t kGlobalValueOffset = 0x38u;

struct PendingPenetrationBypass {
    std::uintptr_t ctrl = 0;
    uint8_t ticks_left = 4u;
    std::chrono::steady_clock::time_point created_at{};
};

struct PendingRagdollImpulse {
    uint64_t job_id = 0;
    std::uintptr_t ctrl = 0;  // 0 = broadcast once to next ticking controller(s)
    uint32_t actor_key = 0;
    float ix = 0.0f;
    float iy = 0.0f;
    float iz = 0.0f;
    float pre_clamp_max_speed = 0.0f;  // > 0: clamp residual bone linear speed (m/s) before applying delta-V
    bool is_delta_vel = false;  // true = mass-proportional delta-V (m/s) per bone; false = raw N*s
    bool living_only = false;   // true = drop if target dies before impulse fires
    uint8_t wait_ticks = 0u;
    std::chrono::steady_clock::time_point created_at{};
};

struct RagdollBodyPropEntry {
    std::uintptr_t ctrl = 0;
    std::uintptr_t rd = 0;
    std::uintptr_t bodies = 0;
    uint32_t gen = 0;
    float orig_lin_damp = 0.05f;
    float orig_ang_damp = 0.05f;
    bool orig_damps_saved = false;
    bool dirty_gf = false;
    bool dirty_ld = false;
    bool dirty_ad = false;
};
constexpr std::size_t kMaxRagdollBodyPropEntries = 512u;

struct PendingStateOverride {
    std::uintptr_t ctrl = 0;
    std::uintptr_t state_mgr = 0;
    int32_t target_pa_state = -1;
    std::chrono::steady_clock::time_point created_at{};
};

struct ActiveFlinchMgr {
    std::uintptr_t ctrl = 0;
    std::uintptr_t state_mgr = 0;
    uint64_t expires_ms = 0;
};

struct RecentServerDeathEntry {
    uint32_t actor_key = 0;
    uint64_t expires_ms = 0;
};

struct RecentDeathLiftEntry {
    std::uintptr_t ctrl = 0;
    uint64_t timestamp_ms = 0;
};

struct RecentDeathLaunchEntry {
    std::uintptr_t ctrl = 0;
    std::uintptr_t rd = 0;
    uint64_t timestamp_ms = 0;
};

struct RecentDamageEntry {
    uint32_t actor_key = 0;
    int64_t damage = 0;
    uint64_t timestamp_ms = 0;
};

struct RecentHitTargetEntry {
    uint32_t actor_key = 0;
    std::uintptr_t client_actor = 0;
    float dir_x = 0.0f;
    float dir_z = 1.0f;
    uint64_t timestamp_ms = 0;
};

// A confirmed hit that waits for the target to lose health before it bleeds or flinches.
struct DeferredHit {
    std::uintptr_t target_actor = 0;
    uint32_t target_key = 0;
    bool flinch = false;  // false = blood
    bool is_heavy = false;
    float dir_x = 0.0f;
    float dir_z = 1.0f;
    uint64_t hit_ms = 0;
};

struct RecentDeathCompEntry {
    std::uintptr_t ragdoll_comp = 0;
    uint64_t timestamp_ms = 0;
};

struct DeadRagdollLockEntry {
    std::uintptr_t ctrl = 0;
    std::uintptr_t ragdoll_comp = 0;
    std::uintptr_t state_mgr = 0;
    uint32_t actor_key = 0;
    uint64_t locked_ms = 0;
    uint32_t min_tick_count = 0;
    uint8_t zero_spin_ticks = 0;
    uint8_t frame0_clamp_ticks = 0;
    bool pure_dynamic = false;
};

struct ActorCooldownEntry {
    uint32_t actor_key = 0;
    uint64_t next_allowed_ms = 0;
};

struct PendingFallJob {
    LivingFallRequest req{};
    uint32_t bump_player_key = 0;  // Zero for a heavy-hit trip.
    std::chrono::steady_clock::time_point created_at{};
};

// What the server thread reports back to the FRAME thread about a queued fall.
struct ServerFallResult {
    LivingFallRequest req{};
    detail::FallOutcome outcome = detail::FallOutcome::unavailable;
    std::chrono::steady_clock::time_point created_at{};
};

struct PendingFlinchJob {
    std::uintptr_t target_actor = 0;
    uint32_t actor_key = 0;
    float ix = 0.0f;
    float iy = 0.0f;
    float iz = 0.0f;
    std::chrono::steady_clock::time_point created_at{};
};

struct PendingRadialBreakJob {
    float cx = 0.0f;
    float cy = 0.0f;
    float cz = 0.0f;
    float radius = 5.0f;
    uint8_t attack_level = 10u;
    std::chrono::steady_clock::time_point created_at{};
};

struct VerifiedFractureGuidEntry {
    uint64_t guid_lo = 0;
    uint64_t guid_hi = 0;
    bool valid = false;
    bool has_fracture = false;
};

struct VerifiedFractureGimmickEntry {
    uint16_t gimmick_idx = 0xFFFFu;
    bool valid = false;
    bool has_fracture = false;
};

struct SyntheticChipEntry {
    std::uintptr_t obj_ptr = 0;
    uint64_t guid_lo = 0;
    uint64_t guid_hi = 0;
    float accum_hp = 0.0f;
    uint64_t last_chip_ms = 0;
    bool valid = false;
};

struct RecentDecalListEntry {
    std::uintptr_t list = 0;
    uint64_t created_ms = 0;
};
constexpr std::size_t kMaxRecentDecalLists = 64u;

struct StaticImmortalPaString {
    struct Header {
        const char* data;
        uint32_t length;
        uint32_t capacity;
        int32_t refcount;
    };
    Header hdr{};
    char buf[192]{};
};
constexpr std::size_t kMaxCapturedBloodMi = 8u;

struct PendingPlayerSpatterJob {
    bool is_kill = false;
    uint64_t created_ms = 0;
};

enum class BloodVfxKind : uint8_t {
    HitFloorPool = 0,
    WallSplatter = 1,
    ArterialSpray = 2,
    CorpseBleedPool = 3,
    FootprintL = 4,
    FootprintR = 5,
};

struct PendingBloodSpawnJob {
    BloodVfxKind kind = BloodVfxKind::HitFloorPool;
    float ox = 0.0f, oy = 0.0f, oz = 0.0f;
    float dx = 0.0f, dy = -1.0f, dz = 0.0f;
    float ground_fallback_y = 0.0f;
    bool has_ground_fallback = false;
    bool is_heavy_or_kill = false;
    uint8_t fp_step_index = 0;
    float fp_step_frac = 0.0f;
    uint64_t created_ms = 0;
    std::uintptr_t target_actor = 0;
    uint32_t target_key = 0;
    std::uintptr_t target_ctrl = 0;
};

struct BloodTargetCooldownEntry {
    uint32_t target_key = 0;
    uint64_t last_hit_ms = 0;
    uint64_t last_kill_ms = 0;
};
constexpr std::size_t kMaxBloodTargetCooldowns = 16u;

struct RecentBloodSiteEntry {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    uint64_t created_ms = 0;
};
constexpr std::size_t kMaxRecentBloodSites = 24u;

struct BloodEffectHandle24 {
    void* ref0 = nullptr;
    void* ref1 = nullptr;
    void* ref2 = nullptr;
};
static_assert(sizeof(BloodEffectHandle24) == 24, "BloodEffectHandle24 size mismatch");

struct SpawnedBloodVfxEntry {
    BloodEffectHandle24 handle{};
    std::uintptr_t comp_ptr = 0;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
    float start_sx = 1.0f, start_sz = 1.0f;
    float cur_sx = 1.0f, cur_sy = 1.0f, cur_sz = 1.0f;
    float target_sx = 1.0f, target_sy = 1.0f, target_sz = 1.0f;
    float grow_elapsed = 0.0f;
    float grow_duration = 0.0f;
    uint64_t last_grow_ms = 0;
    bool reapply_on_prepared = true;
    bool is_pool = false;
    float target_max_diam = 0.0f;
    std::uintptr_t follow_actor = 0;
    uint32_t follow_actor_key = 0;
    std::uintptr_t follow_ctrl = 0;
    uint64_t follow_until_ms = 0;
    uint64_t created_ms = 0;
    uint64_t expires_ms = 0;
};

struct BloodVfxCompTag {
    std::uintptr_t comp = 0;
    uint8_t kind = 0;              // 1=HitFloorPool, 2=WallSplatter, 3=ArterialSpray, 4=Footprint, 5=CorpseBleedPool
    bool is_wall_decal = false;    // true when snapped to a steep/vertical surface (|ny| < 0.65)
    float lifetime_sec = 0.0f;     // Same expiry for the scene handle and async emitter initialization
    float target_max_diam = 0.0f;  // Exact desired world-space XZ diameter in meters
    float asset_native_xz = 1.0f;  // Known native asset max XZ dimension (3.0m / 5.0m / 1.0m)
    float scale_mult = 1.0f;       // Spray scale multiplier written to clone +0x2E4/+0x2E8
    float opacity_mult = 1.0f;     // Per-spawn opacity multiplier (e.g. exponential footprint fade)
    float fp_step_frac = 0.0f;     // Normalized footprint step fraction [0.0, 1.0] for drying darken/shrink
};
constexpr std::size_t kMaxBloodVfxCompTags = 256u;

struct CorpseBleedTracker {
    std::uintptr_t actor = 0;
    uint32_t actor_key = 0;
    std::uintptr_t ctrl = 0;
    float last_x = 0.0f, last_y = 0.0f, last_z = 0.0f;
    bool has_last_pos = false;
    uint8_t settled_samples = 0;
    uint64_t created_ms = 0;
    uint64_t last_sample_ms = 0;
};

struct RuntimeState {
    SRWLOCK init_lock = SRWLOCK_INIT;
    SRWLOCK data_lock = SRWLOCK_INIT;

    ActorOffsets actor_offs{};

    // Blood hooks & settings
    bool blood_attempted = false;
    bool blood_ready = false;
    bool blood_effect_hooks_ready = false;
    std::string blood_err;
    cdal::hooks::FunctionHook<TryCreateDecalFn> hook_decal_create;
    cdal::hooks::FunctionHook<SkinnedDecalUpdateFn> hook_decal_update;
    cdal::hooks::FunctionHook<UpdateMaterialFadeFn> hook_decal_fade;
    cdal::hooks::FunctionHook<BuildSkinnedDecalInstanceFn> hook_decal_build_inst;
    cdal::hooks::FunctionHook<ApplySpawnParamsFn> hook_apply_spawn_params;
    cdal::hooks::FunctionHook<EmitterInitFn> hook_emitter_init;
    cdal::hooks::FunctionHook<EffectLimitRegisterFn> hook_effect_limit_register;
    ApplyEffectOverridesFn fn_apply_overrides_695 = nullptr;
    EmitterInitRenderBucketFn fn_init_render_bucket_6284 = nullptr;
    AddSkinnedDecalFn fn_add_skinned_decal_6280 = nullptr;
    ActorLockAcquireFn fn_actor_lock_acquire_1173 = nullptr;
    ActorLockReleaseFn fn_actor_lock_release_2761 = nullptr;
    std::uintptr_t addr_multi_hit_blood_count = 0;
    bool orig_multi_hit_blood_saved = false;
    uint8_t orig_multi_hit_blood_count = 3u;
    bool dirty_multi_hit_blood = false;
    bool effect_limit_hook_ready = false;

    // Native BloodVfxPool & raycast resolved addresses
    bool blood_vfx_addrs_resolved = false;
    std::uintptr_t addr_vfx_spawn = 0;
    std::uintptr_t addr_vfx_init_param = 0;
    std::uintptr_t addr_vfx_assign_path = 0;
    std::uintptr_t addr_vfx_destroy_desc = 0;
    std::uintptr_t addr_vfx_construct_desc = 0;
    std::uintptr_t addr_vfx_set_local_xf = 0;
    std::uintptr_t addr_collect_hits_5916 = 0;
    uint32_t layer_static_surface = 0;  // ground, rocks and buildings, without small objects and dead bodies
    uint32_t layer_landscape = 0;
    vfx_runtime::detail::EffectSpawnDescLayoutPod vfx_desc_layout{};
    std::atomic<DWORD> frame_tid{0};

    std::atomic<float> decal_lifetime_scale{1.0f};
    std::atomic<float> decal_fade_scale{1.0f};
    std::atomic<float> splatter_scale{1.0f};
    std::atomic<float> splatter_lifetime_scale{1.0f};
    std::atomic<float> pool_scale{1.0f};
    std::atomic<float> pool_lifetime_scale{1.0f};
    std::atomic<int32_t> max_body_decals{6};
    std::atomic<bool> max_body_decals_explicit{false};
    std::atomic<bool> orig_decal_caps_saved{false};
    std::atomic<int32_t> orig_decal_cap{6};
    std::atomic<int32_t> orig_decal_thresh{4};
    std::atomic<float> decal_hook_scale{1.0f};
    std::atomic<float> splatter_hook_scale{1.0f};
    std::atomic<float> droplet_count_scale{1.0f};
    std::atomic<float> spray_velocity_scale{1.0f};
    std::atomic<float> gravity_scale{1.0f};
    std::atomic<float> sim_speed_scale{1.0f};
    std::atomic<float> opacity_scale{1.0f};
    std::atomic<bool> decal_all_surfaces{false};
    std::atomic<float> wetness_duration_scale{1.0f};
    std::atomic<bool> wetness_user_set{false};
    std::atomic<bool> player_only{false};
    std::atomic<bool> npc_only{false};
    // ID 6275 has no actor. Carry only the UID and owner category from 692, never game pointers.
    static constexpr std::size_t kDecalOwnerSlots = 16384;
    std::atomic<uint64_t> decal_owners[kDecalOwnerSlots]{};
    std::atomic<uint32_t> active_decals_observed{0};
    std::atomic<uint32_t> body_decals_created{0};
    std::atomic<uint32_t> blood_effects_matched{0};
    std::atomic<uint32_t> ground_decals_matched{0};
    std::atomic<uint32_t> decal_emitters_extended{0};
    std::atomic<bool> crisp_blood_decals{false};
    std::atomic<float> blood_tint_r{-1.0f};
    std::atomic<float> blood_tint_g{-1.0f};
    std::atomic<float> blood_tint_b{-1.0f};
    std::atomic<float> body_wet_gloss{-1.0f};
    std::atomic<float> body_stain_opacity{-1.0f};
    std::atomic<float> body_slope_sharpness{-1.0f};
    std::atomic<float> body_blood_scale{1.0f};
    std::atomic<uint32_t> body_blood_instances_tuned{0};

    // Full Creative Control Blood & Gore settings & state
    std::atomic<bool> unlimited_blood_pools{false};
    std::atomic<int32_t> multi_hit_blood_count{3};
    std::atomic<float> weapon_blood_lifetime_scale{1.0f};
    std::atomic<float> weapon_blood_opacity_scale{1.0f};
    std::atomic<bool> player_attacker_spatter{false};
    std::atomic<float> player_spatter_intensity{1.0f};
    std::atomic<float> player_blood_duration_sec{90.0f};
    std::atomic<bool> spawn_hit_blood_pools{false};
    std::atomic<bool> corpse_bleed_pools{false};
    std::atomic<bool> arterial_spray_bursts{false};
    std::atomic<bool> bloody_footprints{false};
    std::atomic<int32_t> max_spawned_blood_pools{128};
    std::atomic<float> spawned_blood_scale{1.0f};
    std::atomic<uint32_t> spawned_blood_active{0};
    std::atomic<uint32_t> spawned_blood_total{0};
    std::atomic<uint32_t> player_spatters_applied{0};
    std::atomic<uint32_t> pool_evictions_blocked{0};
    std::atomic<uint32_t> popin_refreshes{0};
    std::atomic<uint32_t> footprints_spawned{0};
    std::atomic<bool> logged_footprint_emitter_init{false};

    // SkinnedDecal pop-in retry + player spatter + BloodVfxPool queues
    std::atomic<uint64_t> streaming_retry_until_ms{0};
    std::atomic<uint64_t> clean_player_blood_until_ms{0};
    std::mutex decal_list_track_mutex;
    RecentDecalListEntry recent_decal_lists[kMaxRecentDecalLists]{};
    std::size_t recent_decal_list_cursor = 0;

    std::mutex captured_mi_mutex;
    StaticImmortalPaString captured_blood_mi[kMaxCapturedBloodMi]{};
    std::atomic<uint32_t> captured_blood_mi_count{0};
    std::atomic<uint32_t> next_player_spatter_uid{1};
    std::atomic<uint64_t> last_player_spatter_queue_ms{0};
    std::mutex player_spatter_mutex;
    std::vector<PendingPlayerSpatterJob> pending_player_spatters;
    std::atomic<uint32_t> pending_player_spatter_count{0};

    std::mutex blood_vfx_mutex;
    std::mutex blood_vfx_tag_mutex;
    BloodVfxCompTag blood_vfx_comp_tags[kMaxBloodVfxCompTags]{};
    std::size_t blood_vfx_comp_tag_cursor = 0;
    std::vector<PendingBloodSpawnJob> pending_blood_spawns;
    std::atomic<uint32_t> pending_blood_spawn_count{0};
    std::vector<SpawnedBloodVfxEntry> spawned_blood_pool;
    std::vector<CorpseBleedTracker> corpse_bleed_trackers;
    std::atomic<uint32_t> corpse_bleed_tracker_count{0};
    std::atomic<bool> clear_spawned_blood_requested{false};
    BloodTargetCooldownEntry blood_target_cooldowns[kMaxBloodTargetCooldowns]{};
    std::size_t blood_target_cooldown_cursor = 0;
    RecentBloodSiteEntry recent_blood_sites[kMaxRecentBloodSites]{};
    std::size_t recent_blood_site_cursor = 0;
    uint32_t footprint_steps_remaining = 0;
    uint32_t footprint_total_steps = 0;
    float footprint_next_stride = 0.64f;
    bool footprint_next_right = false;
    bool footprint_has_last_pos = false;
    float footprint_last_x = 0.0f;
    float footprint_last_z = 0.0f;
    uint32_t blood_rng_state = 0x5A17B00Du;

    // Destruction globals
    // PF-116: keep Instance_6765133B (6007, BoolLifetimeEnabled), Instance_48F7AFB3 (6011),
    // Instance_848DCD01 (6012, tree-fall settle timers), and Instance_1FC59269 (6027, non-tree
    // settle timer at DestructionComponent+0x2C4) at vanilla values so felled tree trunks fire
    // their PostUpdate +0x128 transform-collection callback and spawn choppable logs.
    bool destruction_resolved = false;
    GlobalSlot globals[17] = {
        {cdal::ids::pa::GlobalVariableInt::Instance_AE5BFBA3, GlobalKind::IntMaxPieces},
        {cdal::ids::pa::GlobalVariableInt::Instance_74B0B9F0, GlobalKind::IntMaxPieces},
        {cdal::ids::pa::GlobalVariableBool::Instance_D76571B3, GlobalKind::BoolEarlyCull},
        {cdal::ids::pa::GlobalVariableBool::Instance_9F30FC2D, GlobalKind::BoolStandinOpt},
        {cdal::ids::pa::GlobalVariableBool::Instance_BD547646, GlobalKind::BoolDebrisNoCull},
        {cdal::ids::pa::GlobalVariableFloat::Instance_E2273E50, GlobalKind::FloatLifetime},
        {cdal::ids::pa::GlobalVariableFloat::Instance_55B2085E, GlobalKind::FloatLifetime},
        {cdal::ids::pa::GlobalVariableFloat::Instance_D135AF0F, GlobalKind::FloatLifetime},
        {cdal::ids::pa::GlobalVariableFloat::Instance_29D66521, GlobalKind::FloatLifetime},
        {cdal::ids::pa::GlobalVariableFloat::Instance_BCEB20CC, GlobalKind::FloatLifetime},
        {cdal::ids::pa::GlobalVariableFloat::Instance_DA6737F6, GlobalKind::FloatFadeGate},
        {cdal::ids::pa::GlobalVariableFloat::Instance_E6A6789B, GlobalKind::FloatFadeDuration},
        {cdal::ids::pa::GlobalVariableFloat::Instance_BA627390, GlobalKind::FloatFadeDistance},
        {cdal::ids::pa::GlobalVariableFloat::Instance_18412A41, GlobalKind::FloatLargeSizeThreshold},
        {cdal::ids::pa::GlobalVariableFloat::Instance_FE235D1F, GlobalKind::FloatStandinFadeStart},
        {cdal::ids::pa::GlobalVariableFloat::Instance_56EB8EED, GlobalKind::FloatStandinBodyThreshold},
        {cdal::ids::pa::GlobalVariableFloat::Instance_C18085F9, GlobalKind::FloatStandinMaxSize},
    };
    bool persistent = false;
    bool full_physics_debris = false;
    bool debris_no_cull = false;
    float destruction_lifetime_scale = 1.0f;
    float destruction_hook_scale = 1.0f;
    int32_t max_pieces = 100000;
    bool max_pieces_user_set = false;
    float debris_fade_scale = 1.0f;
    float distance_scale = 1.0f;

    bool breakable_attempted = false;
    bool breakable_ready = false;
    std::string breakable_err;
    cdal::hooks::FunctionHook<GetRequiredBreakLevelFn> hook_breakable;
    cdal::hooks::FunctionHook<IsLevelBreakableFn> hook_is_breakable;
    cdal::hooks::FunctionHook<CheckBreakableGimmickFn> hook_check_breakable_gimmick;
    std::atomic<int32_t> destruction_fragility{0};
    std::atomic<bool> destruction_easy_shatter{false};
    std::atomic<uint32_t> breakable_checks_boosted{0};

    bool breakable_info_resolved = false;
    std::uintptr_t addr_breakable_info_mgr = 0;
    std::uintptr_t addr_breakable_empty_row = 0;
    BreakableInfoLookupFn fn_breakable_info_lookup = nullptr;
    IsUnbreakableOrBlockedFn fn_is_unbreakable_or_blocked = nullptr;
    SceneNodeGetMeshCompFn fn_scene_node_get_mesh_comp = nullptr;
    MeshCompGetActiveMeshDataFn fn_mesh_comp_get_active_mesh_data = nullptr;
    std::uintptr_t addr_gimmick_info_mgr = 0;
    GimmickInfoGetByRowFn fn_gimmick_info_get_by_row = nullptr;
    std::uintptr_t addr_gimmick_empty_row = 0;

    bool unlock_disabled_attempted = false;
    bool unlock_disabled_ready = false;
    std::string unlock_disabled_err;
    cdal::hooks::FunctionHook<IsUnbreakableOrBlockedFn> hook_is_unbreakable_or_blocked;
    cdal::hooks::FunctionHook<TriggerRadialBreakFn> hook_trigger_radial_break;
    std::atomic<int32_t> unlock_disabled_destructibles{0};
    std::atomic<uint32_t> disabled_destructibles_unlocked{0};
    std::atomic<bool> destruction_persistent_flag{false};
    std::atomic<bool> destruction_full_physics_flag{false};
    std::mutex fracture_cache_mutex;
    VerifiedFractureGuidEntry verified_guid_fractures[512]{};
    std::size_t verified_guid_cursor = 0;
    VerifiedFractureGimmickEntry verified_gimmick_fractures[256]{};
    std::size_t verified_gimmick_cursor = 0;
    std::mutex synthetic_chip_mutex;
    SyntheticChipEntry synthetic_chip_entries[256]{};
    std::size_t synthetic_chip_cursor = 0;

    bool prop_hp_attempted = false;
    bool prop_hp_ready = false;
    std::string prop_hp_err;
    cdal::hooks::FunctionHook<TryApplyAttackImpulseFn> hook_try_attack_impulse;
    cdal::hooks::FunctionHook<AddAttackImpulseCountFn> hook_add_impulse_count;
    std::atomic<float> destruction_damage_scale{1.0f};
    std::atomic<bool> destruction_one_hit_destroy{false};
    std::atomic<uint32_t> attack_impulses_boosted{0};

    bool chain_reaction_attempted = false;
    bool chain_reaction_ready = false;
    std::string chain_reaction_err;
    cdal::hooks::FunctionHook<TryApplyPhysicsBreakFn> hook_try_physics_break;
    cdal::hooks::FunctionHook<TryApplyPhysicsBreakByPresetFn> hook_try_physics_break_preset;
    std::atomic<float> destruction_chain_reaction_scale{1.0f};
    bool chain_globals_resolved = false;
    std::uintptr_t addr_phys_break_delta_vel = 0;
    bool orig_phys_break_delta_vel_saved = false;
    float orig_phys_break_delta_vel = 7.668116f;
    bool dirty_phys_break_delta_vel = false;
    std::uintptr_t addr_compound_spread_enabled = 0;
    bool orig_compound_spread_enabled_saved = false;
    uint8_t orig_compound_spread_enabled = 1u;
    bool dirty_compound_spread_enabled = false;
    std::uintptr_t addr_compound_spread_divisor = 0;
    bool orig_compound_spread_divisor_saved = false;
    float orig_compound_spread_divisor = 100.0f;
    bool dirty_compound_spread_divisor = false;

    bool radial_break_resolved = false;
    EnqueueImpulseFn fn_enqueue_impulse = nullptr;
    TriggerRadialBreakFn fn_trigger_radial_break = nullptr;
    std::uintptr_t addr_client_world_mgr = 0;
    std::mutex radial_break_mutex;
    std::vector<PendingRadialBreakJob> pending_radial_breaks;
    std::atomic<uint32_t> pending_radial_break_count{0};
    std::atomic<uint32_t> radial_breaks_triggered{0};
    std::atomic<uint64_t> radial_break_ctx_seq{1u};
    std::atomic<uint32_t> diag_try_atk_logs{0};
    std::atomic<uint32_t> diag_unbrk_logs{0};
    std::atomic<uint32_t> diag_trig_brk_logs{0};
    std::atomic<uint32_t> diag_debris_logs{0};
    std::atomic<uint32_t> debris_bodies_seen{0};
    std::atomic<std::uintptr_t> addr_id_6014{0};

    bool destruction_fx_attempted = false;
    bool destruction_fx_ready = false;
    std::string destruction_fx_err;
    cdal::hooks::FunctionHook<TriggerBreakFn> hook_trigger_break;
    cdal::hooks::FunctionHook<RegisterDebrisBodyFn> hook_register_debris_body;
    cdal::hooks::MidHook hook_contact_break;
    std::atomic<float> destruction_contact_break_scale{1.0f};
    std::atomic<float> destruction_debris_scatter_scale{1.0f};
    std::atomic<float> debris_gravity_factor{1.0f};
    std::atomic<float> debris_linear_damping{-1.0f};
    std::atomic<float> debris_angular_damping{-1.0f};
    std::atomic<float> debris_mass{-1.0f};
    std::atomic<float> debris_restitution{-1.0f};
    std::atomic<float> debris_friction{-1.0f};
    std::atomic<float> debris_max_linear_speed{-1.0f};
    std::atomic<float> debris_max_angular_speed{-1.0f};
    std::atomic<float> debris_density{-1.0f};
    std::atomic<uint32_t> breaks_triggered{0};
    std::atomic<uint32_t> contact_breaks_triggered{0};
    std::atomic<uint32_t> debris_bodies_tuned{0};

    std::mutex debris_mat_mutex;
    std::uintptr_t debris_mat_world_hw = 0;
    uint16_t debris_mat_id = 0xFFFFu;
    uint32_t debris_mat_applied_gen = 0u;
    std::atomic<uint32_t> debris_mat_gen{1u};

    bool physics_world_resolved = false;
    std::uintptr_t addr_physics_world = 0;
    std::uintptr_t addr_physics_world_mgr = 0;
    std::uintptr_t addr_physics_world_reader = 0;
    std::atomic<std::uintptr_t> addr_physics_floating_origin{0};
    HknpMaterialDefaultCtorFn fn_hknp_material_default_ctor = nullptr;
    std::atomic<float> world_gravity_scale{1.0f};
    std::atomic<bool> world_gravity_dirty{false};
    std::atomic<bool> world_gravity_modified{false};

    // NPC collision
    bool collision_attempted = false;
    bool collision_ready = false;
    std::string collision_err;
    cdal::hooks::FunctionHook<CanActorsCollideFn> hook_collision;
    std::atomic<bool> npc_collision{true};

    // Ragdoll tuning, free-fall, stiffness, corpse GC & safe trigger
    bool ragdoll_attempted = false;
    bool ragdoll_ready = false;
    std::string ragdoll_err;
    cdal::hooks::FunctionHook<SetRagdollPresetFn> hook_ragdoll;
    std::uintptr_t ragdoll_stub_body = 0;

    bool impulse_attempted = false;
    bool impulse_ready = false;
    std::string impulse_err;
    cdal::hooks::FunctionHook<EnqueueImpulseFn> hook_impulse;

    bool ragdoll_trigger_attempted = false;
    bool ragdoll_trigger_ready = false;
    std::string ragdoll_trigger_err;
    cdal::hooks::FunctionHook<RagdollTickFn> hook_ragdoll_tick;
    GetDefaultRagdollPresetNameFn fn_get_default_preset_name = nullptr;
    RequestRagdollPresetFn fn_request_ragdoll_preset = nullptr;
    std::uintptr_t ragdoll_type_id_addr = 0;
    FindCompEntryFn fn_find_comp_entry = nullptr;
    CastPhysicsOwnerFn fn_cast_phys_owner = nullptr;

    bool ragdoll_apply_attempted = false;
    bool ragdoll_apply_ready = false;
    cdal::hooks::FunctionHook<ApplyRagdollPresetFn> hook_apply_ragdoll_preset;

    bool ragdoll_stiffness_attempted = false;
    bool ragdoll_stiffness_ready = false;
    cdal::hooks::FunctionHook<RagdollSetStrengthFn> hook_hier_set_strength;
    cdal::hooks::FunctionHook<RagdollSetStrengthFn> hook_pow_set_strength;

    bool death_launch_attempted = false;
    bool death_launch_ready = false;
    std::string death_launch_err;
    cdal::hooks::FunctionHook<ApplyHitDirImpulseFn> hook_death_launch;

    // Stage 1: Frame-0 Death, Fatal Bypass, Slow-Mo & Camera Suppression
    bool notify_dead_attempted = false;
    bool notify_dead_ready = false;
    std::string notify_dead_err;
    cdal::hooks::FunctionHook<ClientNotifyDeadFn> hook_notify_dead;

    bool request_preset_attempted = false;
    bool request_preset_ready = false;
    std::string request_preset_err;
    cdal::hooks::FunctionHook<RequestRagdollPresetFn> hook_request_preset;

    bool revive_attempted = false;
    bool revive_ready = false;
    std::string revive_err;
    cdal::hooks::FunctionHook<ClientReviveFn> hook_revive;

    bool hp_delta_attempted = false;
    bool hp_delta_ready = false;
    bool apply_stat_value_ready = false;
    std::string hp_delta_err;
    cdal::hooks::FunctionHook<ApplyHpDeltaFn> hook_hp_delta;
    cdal::hooks::FunctionHook<ApplyStatValueFn> hook_apply_stat_value;

    struct DmgCtxBypassSlot {
        std::uintptr_t ctx = 0;
        uint32_t refs = 0;
        uint8_t orig_val = 0;
    };
    std::mutex dmg_ctx_mutex;
    DmgCtxBypassSlot dmg_ctx_slots[16]{};

    std::mutex pen_bypass_mutex;
    uint32_t pen_bypass_refs = 0;
    uint8_t pen_bypass_orig = 1u;
    bool pen_bypass_wrote = false;

    bool fx_suppress_attempted = false;
    bool fx_suppress_ready = false;
    std::string fx_suppress_err;
    cdal::hooks::FunctionHook<FrameEventSlot1Fn> hook_fe_timescale;
    cdal::hooks::FunctionHook<FrameEventSlot1Fn> hook_fe_cam_anim;
    cdal::hooks::FunctionHook<FrameEventSlot1Fn> hook_fe_cam_gameplay;

    // Stage 2: PARagdollState 0..16, BuildStateSpecs & Hit Flinches
    bool build_specs_attempted = false;
    bool build_specs_ready = false;
    std::string build_specs_err;
    cdal::hooks::FunctionHook<BuildStateSpecsFn> hook_build_specs;

    bool hit_flinch_attempted = false;
    bool hit_flinch_ready = false;
    std::string hit_flinch_err;
    cdal::hooks::FunctionHook<HandleTargetResultFn> hook_target_result;

    // Stage 3 & Shared Helper Addresses
    bool extra_addrs_resolved = false;
    std::uintptr_t addr_char_static_table = 0;
    CharStaticLookupFn fn_char_static_lookup = nullptr;
    std::uintptr_t addr_server_status_vt = 0;
    std::uintptr_t addr_preset_dataset_holder = 0;
    std::atomic<std::uintptr_t> cached_preset_dataset{0};
    ActorIsInBattleFn fn_is_in_battle = nullptr;
    bsx::cutscene::Reader cutscene;  // 334, or 6324 + owner read scope from 1.0.0.3999
    ApplyHitDirImpulseFn fn_apply_hit_dir_impulse = nullptr;
    GetStatEntryFn fn_get_stat_entry = nullptr;
    std::uintptr_t addr_server_actor_mgr = 0;
    FindCharacterScopeFn fn_find_char_scope = nullptr;
    ActorScopeReleaseFn fn_actor_scope_release = nullptr;
    RequestFallFn fn_client_request_fall = nullptr;
    RequestFallFn fn_server_request_fall = nullptr;
    RequestFallFn fn_server_process_fall = nullptr;

    std::mutex trigger_queue_mutex;
    std::vector<PendingPenetrationBypass> pending_bypasses;
    std::atomic<uint32_t> pending_bypass_count{0};

    std::mutex dead_lock_mutex;
    DeadRagdollLockEntry dead_ragdoll_locks[64]{};
    std::size_t dead_ragdoll_lock_cursor = 0;
    std::atomic<uint32_t> dead_ragdoll_lock_active{0};

    std::mutex impulse_queue_mutex;
    std::vector<PendingRagdollImpulse> pending_impulses;
    std::atomic<uint32_t> pending_impulse_count{0};
    uint64_t next_impulse_job_id = 1;

    std::mutex body_props_mutex;
    RagdollBodyPropEntry body_prop_entries[kMaxRagdollBodyPropEntries]{};
    std::size_t body_prop_cursor = 0;
    std::atomic<uint32_t> ragdoll_body_props_gen{1};

    std::mutex state_override_mutex;
    std::mutex build_specs_swap_mutex;
    std::vector<PendingStateOverride> pending_state_overrides;
    std::atomic<uint32_t> pending_state_override_count{0};
    std::atomic<bool> logged_dataset_presets{false};
    std::atomic<uint32_t> logged_partial_state_mask{0};

    std::mutex flinch_mgr_mutex;
    ActiveFlinchMgr active_flinch_mgrs[32]{};
    std::size_t flinch_mgr_cursor = 0;

    std::mutex combat_track_mutex;
    RecentDamageEntry recent_damages[32]{};
    std::size_t recent_damage_cursor = 0;
    RecentHitTargetEntry recent_hit_targets[32]{};
    std::size_t recent_hit_target_cursor = 0;
    detail::HealthLossLog health_losses;
    RecentDeathCompEntry frame0_death_dedup[32]{};
    std::size_t frame0_death_cursor = 0;
    RecentServerDeathEntry recent_server_deaths[32]{};
    std::size_t recent_server_death_cursor = 0;
    RecentDeathLiftEntry recent_death_lifts[32]{};
    std::size_t recent_death_lift_cursor = 0;
    RecentDeathLaunchEntry recent_death_launches[16]{};
    std::size_t recent_death_launch_cursor = 0;
    std::atomic<uint32_t> recent_death_launch_active{0};
    ActorCooldownEntry flinch_cooldowns[64]{};
    std::size_t flinch_cooldown_cursor = 0;
    ActorCooldownEntry heavy_trip_cooldowns[64]{};
    std::size_t heavy_trip_cooldown_cursor = 0;
    ActorCooldownEntry bump_trip_cooldowns[64]{};
    std::size_t bump_trip_cooldown_cursor = 0;

    std::mutex fall_queue_mutex;
    std::vector<PendingFallJob> pending_falls;
    std::atomic<uint32_t> pending_fall_count{0};
    std::vector<ServerFallResult> server_fall_results;  // also under fall_queue_mutex
    std::atomic<uint32_t> server_fall_result_count{0};
    std::atomic<bool> server_fall_fault{false};  // stays set until the game restarts
    uint32_t fall_outcomes_logged = 0;           // FRAME only

    std::mutex flinch_queue_mutex;
    std::vector<PendingFlinchJob> pending_flinches;
    std::atomic<uint32_t> pending_flinch_count{0};

    std::atomic<bool> health_loss_observed{false};  // the ApplyHpDelta hook sees server health
    std::mutex deferred_hit_mutex;
    std::vector<DeferredHit> deferred_hits;
    std::atomic<uint32_t> deferred_hit_count{0};

    // Smoothed player horizontal velocity for sprint-bump trips (updated on FRAME)
    bool has_prev_player_pos = false;
    float prev_px = 0.0f;
    float prev_pz = 0.0f;
    std::chrono::steady_clock::time_point prev_pos_time{};
    std::atomic<float> player_vx{0.0f};
    std::atomic<float> player_vz{0.0f};
    std::atomic<float> player_horiz_speed{0.0f};

    std::atomic<uint64_t> last_npc_death_ms{0};

    int32_t last_ragdoll_preset = -1;
    std::uintptr_t ragdoll_sub1_off = 0x40u;
    std::uintptr_t ragdoll_sub2_off = 0xE0u;

    std::atomic<float> ragdoll_impulse_scale{1.0f};
    std::atomic<float> ragdoll_horizontal_scale{1.0f};
    std::atomic<float> ragdoll_upward_lift{0.0f};
    std::atomic<float> ragdoll_velocity_scale{1.0f};
    std::atomic<float> ragdoll_transition_scale{1.0f};
    std::atomic<bool> ragdoll_instant_free_fall{false};
    std::atomic<float> ragdoll_motor_stiffness{1.0f};
    std::atomic<bool> ragdoll_never_freeze{false};
    std::atomic<bool> ragdoll_unclamp_speed{false};
    std::atomic<float> ragdoll_death_launch_scale{1.0f};
    std::atomic<float> ragdoll_gravity_factor{1.0f};
    std::atomic<float> ragdoll_linear_damping{-1.0f};
    std::atomic<float> ragdoll_angular_damping{-1.0f};

    // Stage 1 atomics
    std::atomic<bool> frame0_death_ragdoll{false};
    std::atomic<bool> no_kill_animations{false};
    std::atomic<bool> bypass_fatal_bleedout{false};
    std::atomic<int32_t> suppress_kill_slowmo{0};
    std::atomic<int32_t> suppress_finisher_camera{0};
    std::atomic<int32_t> reduce_hit_reactions{0};

    // Stage 2 atomics
    std::atomic<bool> hit_flinch_enabled{false};
    std::atomic<int32_t> hit_flinch_preset{7};
    std::atomic<float> hit_flinch_duration{0.28f};
    std::atomic<float> hit_flinch_stiffness{0.45f};
    std::atomic<float> hit_flinch_impulse{2.5f};
    std::atomic<float> hit_flinch_cooldown{0.35f};

    // Stage 3 atomics
    std::atomic<bool> heavy_hit_trips{false};
    std::atomic<float> heavy_hit_min_damage{40.0f};
    std::atomic<float> heavy_hit_chance{0.35f};
    std::atomic<float> heavy_hit_cooldown{3.0f};
    std::atomic<float> heavy_hit_impulse{4.5f};
    std::atomic<bool> sprint_bump_trips{false};
    std::atomic<int32_t> sprint_bump_target{0};
    std::atomic<float> sprint_bump_min_speed{5.2f};
    std::atomic<float> sprint_bump_cooldown{3.0f};
    std::atomic<float> sprint_bump_impulse{5.0f};

    std::atomic<uint32_t> impulses_applied{0};
    std::atomic<uint32_t> observed_impulses{0};
    std::atomic<uint32_t> observed_ragdolls{0};
    std::atomic<uint32_t> frame0_deaths_triggered{0};
    std::atomic<uint32_t> fatal_bypasses{0};
    std::atomic<uint32_t> slowmo_suppressed{0};
    std::atomic<uint32_t> camera_cuts_suppressed{0};
    std::atomic<uint32_t> hit_flinches_triggered{0};
    std::atomic<uint32_t> living_falls_triggered{0};
    std::atomic<uint32_t> kill_anims_blocked{0};
    std::atomic<uint32_t> hit_reactions_reduced{0};

    // Corpse GC & Ragdoll engine globals (capture baselines on first read/attach)
    bool ragdoll_globals_resolved = false;
    std::uintptr_t addr_dead_age_ms = 0;
    bool orig_dead_age_saved = false;
    int32_t orig_dead_age_ms = 10000;
    bool dirty_dead_age = false;

    std::uintptr_t addr_max_dead_bodies = 0;
    bool orig_max_dead_saved = false;
    int32_t orig_max_dead_bodies = 30;
    bool dirty_max_dead = false;

    std::uintptr_t addr_marked_grace_ms = 0;
    bool orig_marked_grace_saved = false;
    int32_t orig_marked_grace_ms = 10000;
    bool dirty_marked_grace = false;

    std::uintptr_t addr_client_max_dead = 0;
    bool orig_client_max_dead_saved = false;
    int32_t orig_client_max_dead = 20;
    bool dirty_client_max_dead = false;

    struct CorpseTrackEntry {
        uint32_t key = 0;
        uint64_t first_seen_ms = 0;
        uint64_t last_seen_pass = 0;
        uint64_t last_seen_ms = 0;
        bool over_cap = false;
    };
    bool corpse_gc_attempted = false;
    bool corpse_gc_ready = false;
    bool corpse_logout_ready = false;
    bool corpse_do_logout_ready = false;
    std::string corpse_gc_err;
    cdal::hooks::FunctionHook<ActorGcRunFn> hook_actor_gc_run;
    cdal::hooks::MidHook hook_actor_gc_excl;
    cdal::hooks::FunctionHook<ServerActorLogoutFn> hook_server_actor_logout;
    cdal::hooks::FunctionHook<ServerActorDoLogoutFn> hook_server_actor_do_logout;
    std::atomic<bool> corpse_gc_protect_active{false};
    std::atomic<int32_t> target_max_dead_bodies{30};
    std::atomic<float> target_corpse_lifetime_sec{10.0f};
    std::atomic<uint32_t> corpses_protected{0};
    std::mutex corpse_track_mutex;
    std::vector<CorpseTrackEntry> corpse_tracks;
    uint64_t gc_pass_id = 0;
    uint32_t gc_pass_protected = 0;

    std::uintptr_t addr_use_baked_die_pose = 0;
    bool orig_use_baked_saved = false;
    uint8_t orig_use_baked_die_pose = 1;
    bool dirty_use_baked = false;

    std::uintptr_t addr_enable_penetration_check = 0;
    bool orig_penetration_saved = false;
    uint8_t orig_enable_penetration_check = 1;

    std::uintptr_t addr_die_impulse_min = 0;
    bool orig_die_impulse_min_saved = false;
    float orig_die_impulse_min = 2.0f;
    bool dirty_die_impulse_min = false;

    std::uintptr_t addr_die_impulse_max = 0;
    bool orig_die_impulse_max_saved = false;
    float orig_die_impulse_max = 8.0f;
    bool dirty_die_impulse_max = false;

    std::uintptr_t addr_enable_vel_stabilizer = 0;
    bool orig_vel_stabilizer_saved = false;
    uint8_t orig_vel_stabilizer = 1;
    bool dirty_vel_stabilizer = false;

    std::uintptr_t addr_enable_early_freeze = 0;
    bool orig_early_freeze_saved = false;
    uint8_t orig_early_freeze = 1;
    bool dirty_early_freeze = false;

    std::uintptr_t addr_max_active_sim_sec = 0;
    bool orig_max_active_sim_saved = false;
    float orig_max_active_sim_sec = 10.0f;
    bool dirty_max_active_sim = false;

    std::uintptr_t addr_settled_freeze_delay_sec = 0;
    bool orig_settled_freeze_saved = false;
    float orig_settled_freeze_delay_sec = 5.0f;
    bool dirty_settled_freeze = false;

    std::uintptr_t addr_static_freeze_timeout_sec = 0;
    bool orig_static_freeze_saved = false;
    float orig_static_freeze_timeout_sec = 10.0f;
    bool dirty_static_freeze = false;

    std::uintptr_t addr_max_lin_speed_clamp = 0;
    bool orig_max_lin_speed_saved = false;
    float orig_max_lin_speed_clamp = 60.0f;
    bool dirty_max_lin_speed = false;

    std::uintptr_t addr_max_ang_speed_clamp = 0;
    bool orig_max_ang_speed_saved = false;
    float orig_max_ang_speed_clamp = 720.0f;
    bool dirty_max_ang_speed = false;

    float corpse_lifetime_sec = 10.0f;
    bool corpse_lifetime_user_set = false;
    int32_t max_dead_bodies = 30;
    bool max_dead_bodies_user_set = false;
};

RuntimeState g_bp;
thread_local bool t_in_frame0_death_launch = false;
thread_local bool t_in_death_launch_impulse = false;
thread_local std::uintptr_t t_current_ragdoll_tick_ctrl = 0;
thread_local int32_t t_override_pa_state = -1;
thread_local std::uintptr_t t_override_ctrl = 0;
thread_local int t_fatal_bypass_depth = 0;
thread_local bool t_in_mod_request_preset = false;
thread_local std::uintptr_t t_tick_dead_locked_ctrl = 0;
thread_local std::uintptr_t t_tick_pure_dead_ctrl = 0;
thread_local std::uintptr_t t_tick_flinch_ctrl = 0;
thread_local bool t_allow_explicit_logout = false;

struct ScopedBoolGuard {
    bool& ref_;
    bool prev_;
    ScopedBoolGuard(bool& ref, bool val) noexcept : ref_(ref), prev_(ref) { ref_ = val; }
    ~ScopedBoolGuard() { ref_ = prev_; }
    ScopedBoolGuard(const ScopedBoolGuard&) = delete;
    ScopedBoolGuard& operator=(const ScopedBoolGuard&) = delete;
};

struct ScopedPtrGuard {
    std::uintptr_t& ref_;
    std::uintptr_t prev_;
    ScopedPtrGuard(std::uintptr_t& ref, std::uintptr_t val) noexcept : ref_(ref), prev_(ref) { ref_ = val; }
    ~ScopedPtrGuard() { ref_ = prev_; }
    ScopedPtrGuard(const ScopedPtrGuard&) = delete;
    ScopedPtrGuard& operator=(const ScopedPtrGuard&) = delete;
};

struct ScopedIntGuard {
    int32_t& ref_;
    int32_t prev_;
    ScopedIntGuard(int32_t& ref, int32_t val) noexcept : ref_(ref), prev_(ref) { ref_ = val; }
    ~ScopedIntGuard() { ref_ = prev_; }
    ScopedIntGuard(const ScopedIntGuard&) = delete;
    ScopedIntGuard& operator=(const ScopedIntGuard&) = delete;
};

bool seh_read_f32(std::uintptr_t addr, float& out) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const volatile float*>(addr);
        return std::isfinite(out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_f32(std::uintptr_t addr, float v) noexcept {
    if (!is_canon_ptr(addr) || !std::isfinite(v)) return false;
    __try {
        *reinterpret_cast<volatile float*>(addr) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_i32(std::uintptr_t addr, int32_t& out) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const volatile int32_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_i32(std::uintptr_t addr, int32_t v) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        *reinterpret_cast<volatile int32_t*>(addr) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_u32(std::uintptr_t addr, uint32_t v) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        *reinterpret_cast<volatile uint32_t*>(addr) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_ragdoll_has_instance(std::uintptr_t ctrl) noexcept {
    if (!is_canon_ptr(ctrl)) return false;
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        return is_canon_ptr(sub);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_u8(std::uintptr_t addr, uint8_t& out) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const volatile uint8_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_u8(std::uintptr_t addr, uint8_t v) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        *reinterpret_cast<volatile uint8_t*>(addr) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_ptr(std::uintptr_t addr, std::uintptr_t& out) noexcept {
    out = 0;
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const std::uintptr_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

bool seh_read_controlled_actor(const ActorOffsets& offs, std::uintptr_t& out_actor,
                               uint32_t& out_key, std::uintptr_t& out_comps) noexcept {
    out_actor = 0;
    out_key = 0;
    out_comps = 0;
    if (!offs.valid) return false;
    __try {
        const auto world = *reinterpret_cast<const std::uintptr_t*>(offs.world_g);
        if (!is_canon_ptr(world)) return false;
        const auto am = *reinterpret_cast<const std::uintptr_t*>(world + offs.off_am);
        if (!is_canon_ptr(am)) return false;
        const auto actor = *reinterpret_cast<const std::uintptr_t*>(am + offs.off_ctrl);
        if (!is_canon_ptr(actor)) return false;
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(actor);
        if (vt != offs.vt_cn && vt != offs.vt_cc) return false;
        const auto key = *reinterpret_cast<const uint32_t*>(actor + offs.off_ak);
        if (key == 0u) return false;
        const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + offs.off_comp);
        if (!is_canon_ptr(comps)) return false;
        out_actor = actor;
        out_key = key;
        out_comps = comps;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_actor = 0;
        out_key = 0;
        out_comps = 0;
        return false;
    }
}

bool seh_read_actor_key(std::uintptr_t actor, std::uintptr_t off_ak, uint32_t& out_key) noexcept {
    out_key = 0;
    if (!is_canon_ptr(actor) || !off_ak) return false;
    __try {
        out_key = *reinterpret_cast<const uint32_t*>(actor + off_ak);
        return out_key != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_key = 0;
        return false;
    }
}

void resolve_actor_offsets() noexcept {
    if (g_bp.actor_offs.resolved) return;
    ActorOffsets o{};
    o.resolved = true;
    uint64_t am = 0, ctrl = 0, ak = 0, comp = 0;
    if (cdal_build_supports(cdal::ids::WorldSystem::sInstance, 0) &&
        cdal_build_supports(cdal::ids::WorldSystem::ActorManager, 0) &&
        cdal_build_supports(cdal::ids::ClientActorManager::ControlledActor, 0) &&
        cdal_build_supports(cdal::ids::Actor::Key, 0) &&
        cdal_build_supports(cdal::ids::Actor::Components, 0) &&
        cdal_build_supports(cdal::ids::pa::ClientNormalInGameActor::vftable, 0) &&
        cdal_build_supports(cdal::ids::pa::ClientChildOnlyInGameActor::vftable, 0) &&
        cdal_value(cdal::ids::WorldSystem::ActorManager, &am) == CDAL_OK &&
        cdal_value(cdal::ids::ClientActorManager::ControlledActor, &ctrl) == CDAL_OK &&
        cdal_value(cdal::ids::Actor::Key, &ak) == CDAL_OK &&
        cdal_value(cdal::ids::Actor::Components, &comp) == CDAL_OK) {
        o.world_g = cdal_address(cdal::ids::WorldSystem::sInstance);
        o.vt_cn = cdal_address(cdal::ids::pa::ClientNormalInGameActor::vftable);
        o.vt_cc = cdal_address(cdal::ids::pa::ClientChildOnlyInGameActor::vftable);
        o.off_am = static_cast<std::uintptr_t>(am);
        o.off_ctrl = static_cast<std::uintptr_t>(ctrl);
        o.off_ak = static_cast<std::uintptr_t>(ak);
        o.off_comp = static_cast<std::uintptr_t>(comp);
        uint64_t tc = 0, ts = 0, tr = 0, df = 0;
        if (cdal_build_supports(cdal::ids::ActorComponents::TransformSync, 0) &&
            cdal_value(cdal::ids::ActorComponents::TransformSync, &tc) == CDAL_OK) {
            o.off_tsync_comp = static_cast<std::uintptr_t>(tc);
        } else {
            o.off_tsync_comp = 0x1A0u;
        }
        if (cdal_build_supports(cdal::ids::CommonTransformSyncActorComponent::TransformSnapshot, 0) &&
            cdal_value(cdal::ids::CommonTransformSyncActorComponent::TransformSnapshot, &ts) == CDAL_OK) {
            o.off_tsync_snap = static_cast<std::uintptr_t>(ts);
        }
        if (cdal_build_supports(cdal::ids::TransformSnapshot::RelativeFrame, 0) &&
            cdal_value(cdal::ids::TransformSnapshot::RelativeFrame, &tr) == CDAL_OK) {
            o.off_tsync_rel = static_cast<std::uintptr_t>(tr);
        }
        if (cdal_build_supports(cdal::ids::CommonStatusActorComponent::DeadFlag, 0) &&
            cdal_value(cdal::ids::CommonStatusActorComponent::DeadFlag, &df) == CDAL_OK &&
            df >= 1u && df <= 0x10000u) {
            o.off_dead_flag = static_cast<std::uintptr_t>(df);
        }
        uint64_t sc = 0, scur = 0;
        if (cdal_build_supports(cdal::ids::CommonStatusActorComponent::StatContainer, 0) &&
            cdal_value(cdal::ids::CommonStatusActorComponent::StatContainer, &sc) == CDAL_OK &&
            sc <= 0x10000u) {
            o.off_stat_container = static_cast<std::uintptr_t>(sc);
        }
        if (cdal_build_supports(cdal::ids::StatEntry::Current, 0) &&
            cdal_value(cdal::ids::StatEntry::Current, &scur) == CDAL_OK &&
            scur <= 0x1000u) {
            o.off_stat_current = static_cast<std::uintptr_t>(scur);
        }
        uint64_t smax = 0;
        if (cdal_build_supports(cdal::ids::StatEntry::Max, 0) &&
            cdal_value(cdal::ids::StatEntry::Max, &smax) == CDAL_OK &&
            smax <= 0x1000u) {
            o.off_stat_max = static_cast<std::uintptr_t>(smax);
        }
        o.valid = (o.world_g && o.vt_cn && o.vt_cc && o.off_am && o.off_ctrl && o.off_ak && o.off_comp);
    }
    g_bp.actor_offs = o;
}

std::uintptr_t resolve_jmp_stub(std::uintptr_t addr) noexcept {
    if (!addr) return 0;
    const auto bytes = cdal::hooks::read_original(addr, 8);
    if (bytes.size() >= 5 && bytes[0] == 0xE9) {
        int32_t rel = 0;
        std::memcpy(&rel, &bytes[1], 4);
        const std::uintptr_t target = addr + 5 + static_cast<std::intptr_t>(rel);
        if (is_canon_ptr(target)) return target;
    }
    return addr;
}

void resolve_extra_addrs_locked() noexcept {
    if (g_bp.extra_addrs_resolved) return;
    g_bp.extra_addrs_resolved = true;
    if (cdal_build_supports(cdal::ids::CharacterStaticStatus::Table, 0)) {
        g_bp.addr_char_static_table = cdal_address(cdal::ids::CharacterStaticStatus::Table);
    }
    if (cdal_build_supports(cdal::ids::CharacterStaticStatus::Lookup, 0)) {
        g_bp.fn_char_static_lookup = reinterpret_cast<CharStaticLookupFn>(
            cdal_address(cdal::ids::CharacterStaticStatus::Lookup));
    }
    if (cdal_build_supports(cdal::ids::pa::ServerStatusActorComponent::vftable, 0)) {
        g_bp.addr_server_status_vt = cdal_address(cdal::ids::pa::ServerStatusActorComponent::vftable);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::PresetDataSetHolder, 0)) {
        g_bp.addr_preset_dataset_holder = cdal_address(cdal::ids::Ragdoll::PresetDataSetHolder);
    }
    if (cdal_build_supports(cdal::ids::Actor::IsInBattle, 0)) {
        g_bp.fn_is_in_battle = reinterpret_cast<ActorIsInBattleFn>(
            cdal_address(cdal::ids::Actor::IsInBattle));
    }
    g_bp.cutscene = bsx::cutscene::resolve();
    if (cdal_build_supports(cdal::ids::ClientRagdollSubComp::ApplyHitDirectionImpulse, 0)) {
        g_bp.fn_apply_hit_dir_impulse = reinterpret_cast<ApplyHitDirImpulseFn>(
            cdal_address(cdal::ids::ClientRagdollSubComp::ApplyHitDirectionImpulse));
    }
    if (cdal_build_supports(cdal::ids::StatusComponent::GetStatEntry, 0)) {
        g_bp.fn_get_stat_entry = reinterpret_cast<GetStatEntryFn>(
            cdal_address(cdal::ids::StatusComponent::GetStatEntry));
    }
    if (cdal_build_supports(cdal::ids::ServerActorManager::CharacterManagerRoot, 0)) {
        g_bp.addr_server_actor_mgr = cdal_address(cdal::ids::ServerActorManager::CharacterManagerRoot);
    }
    if (cdal_build_supports(cdal::ids::ServerActorManager::FindCharacterScope, 0)) {
        g_bp.fn_find_char_scope = reinterpret_cast<FindCharacterScopeFn>(
            cdal_address(cdal::ids::ServerActorManager::FindCharacterScope));
    }
    if (cdal_build_supports(cdal::ids::ActorScope::Release, 0)) {
        g_bp.fn_actor_scope_release = reinterpret_cast<ActorScopeReleaseFn>(
            cdal_address(cdal::ids::ActorScope::Release));
    }
    if (cdal_build_supports(cdal::ids::ClientTransformSyncActorComponent::RequestFall, 0)) {
        g_bp.fn_client_request_fall = reinterpret_cast<RequestFallFn>(
            resolve_jmp_stub(cdal_address(cdal::ids::ClientTransformSyncActorComponent::RequestFall)));
    }
    if (cdal_build_supports(cdal::ids::ServerTransformSyncActorComponent::RequestFall, 0)) {
        g_bp.fn_server_request_fall = reinterpret_cast<RequestFallFn>(
            cdal_address(cdal::ids::ServerTransformSyncActorComponent::RequestFall));
    }
    if (cdal_build_supports(cdal::ids::ServerTransformSyncActorComponent::ProcessFall, 0)) {
        g_bp.fn_server_process_fall = reinterpret_cast<RequestFallFn>(
            cdal_address(cdal::ids::ServerTransformSyncActorComponent::ProcessFall));
    }
}

uint64_t steady_ms_now() noexcept {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

uint32_t current_player_key() noexcept {
    std::uintptr_t actor = 0, comps = 0;
    uint32_t key = 0;
    if (seh_read_controlled_actor(g_bp.actor_offs, actor, key, comps)) return key;
    return 0;
}

bool seh_read_i64(std::uintptr_t addr, int64_t& out) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const volatile int64_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_any_actor_comps(std::uintptr_t actor, std::uintptr_t off_comp,
                              std::uintptr_t& out_comps) noexcept {
    out_comps = 0;
    if (!is_canon_ptr(actor) || !off_comp) return false;
    __try {
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(actor);
        if (!is_canon_ptr(vt)) return false;
        const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + off_comp);
        if (!is_canon_ptr(comps)) return false;
        out_comps = comps;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_comps = 0;
        return false;
    }
}

bool seh_read_actor_type_byte(std::uintptr_t actor, uint8_t& out_type) noexcept {
    out_type = 0;
    if (!is_canon_ptr(actor)) return false;
    __try {
        const auto desc = *reinterpret_cast<const std::uintptr_t*>(actor + 0x88u);
        if (!is_canon_ptr(desc)) return false;
        out_type = *reinterpret_cast<const uint8_t*>(desc + 1u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_type = 0;
        return false;
    }
}

bool seh_is_actor_in_catch(std::uintptr_t comps) noexcept {
    if (!is_canon_ptr(comps)) return false;
    __try {
        const auto catch_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x70u);
        if (!is_canon_ptr(catch_comp)) return false;
        return (*reinterpret_cast<const uint32_t*>(catch_comp + 0x28u) != 0u) ||
               (*reinterpret_cast<const uint32_t*>(catch_comp + 0x38u) != 0u) ||
               (*reinterpret_cast<const uint32_t*>(catch_comp + 0x44u) != 0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_is_actor_falling(std::uintptr_t comps) noexcept {
    if (!is_canon_ptr(comps)) return false;
    __try {
        const auto act_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x58u);
        if (!is_canon_ptr(act_comp)) return false;
        return *reinterpret_cast<const uint8_t*>(act_comp + 0x4CEu) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_is_actor_dead_or_fatal(std::uintptr_t comps, std::uintptr_t dead_off,
                                bool& out_dead, bool& out_fatal) noexcept {
    out_dead = false;
    out_fatal = false;
    if (!is_canon_ptr(comps) || dead_off < 1u) return false;
    __try {
        const auto status_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x20u);
        if (!is_canon_ptr(status_comp)) return false;
        out_dead = *reinterpret_cast<const uint8_t*>(status_comp + dead_off) != 0u;
        out_fatal = *reinterpret_cast<const uint8_t*>(status_comp + dead_off - 1u) != 0u;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_dead = false;
        out_fatal = false;
        return false;
    }
}

bool seh_is_actor_boss(std::uintptr_t status_comp, std::uintptr_t table_addr,
                       CharStaticLookupFn lookup_fn) noexcept {
    if (!is_canon_ptr(status_comp) || !is_canon_ptr(table_addr) || !lookup_fn) return false;
    __try {
        const auto table = *reinterpret_cast<const std::uintptr_t*>(table_addr);
        if (!is_canon_ptr(table)) return false;
        const uint16_t char_id = *reinterpret_cast<const uint16_t*>(status_comp + 0x30u);
        const auto info = reinterpret_cast<std::uintptr_t>(lookup_fn(table, char_id));
        if (!is_canon_ptr(info)) return false;
        return *reinterpret_cast<const uint8_t*>(info + 0x22u) == 1u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_actor_in_battle(ActorIsInBattleFn fn, std::uintptr_t actor) noexcept {
    if (!fn || !is_canon_ptr(actor)) return false;
    __try {
        return fn(actor) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_actor_mounted(std::uintptr_t actor, std::uintptr_t off_comp) noexcept {
    if (!is_canon_ptr(actor)) return false;
    __try {
        const auto type_desc = *reinterpret_cast<const std::uintptr_t*>(actor + 0x88u);
        if (is_canon_ptr(type_desc) && *reinterpret_cast<const uint8_t*>(type_desc + 0x01u) == 7u) {
            return true;
        }
        if (off_comp != 0u) {
            const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + off_comp);
            if (is_canon_ptr(comps)) {
                const auto ride_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x48u);
                if (is_canon_ptr(ride_comp)) {
                    const auto ride_sub = *reinterpret_cast<const std::uintptr_t*>(ride_comp + 0x18u);
                    if (is_canon_ptr(ride_sub) &&
                        *reinterpret_cast<const uint32_t*>(ride_sub + 0x10u) != 0u) {
                        return true;
                    }
                }
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_actor_in_cutscene(const bsx::cutscene::Reader& reader, std::uintptr_t actor) noexcept {
    uint64_t handle = 0;
    return bsx::cutscene::seh_cutscene_handle(reader, actor, handle) && handle != 0ULL;
}

bool seh_read_actor_world_pos_and_yaw(const ActorOffsets& offs, std::uintptr_t actor,
                                      double (&out_pos)[3], bool& out_has_yaw,
                                      double& out_yaw_deg) noexcept {
    out_pos[0] = out_pos[1] = out_pos[2] = 0.0;
    out_has_yaw = false;
    out_yaw_deg = 0.0;
    if (!is_canon_ptr(actor) || !offs.off_comp || !offs.off_tsync_comp ||
        !offs.off_tsync_snap || offs.off_tsync_rel < sizeof(PositionPackedTransform) ||
        offs.off_tsync_rel > 0x78u - sizeof(PositionPackedTransform)) {
        return false;
    }
    unsigned char raw[0x78]{};
    __try {
        const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + offs.off_comp);
        if (!is_canon_ptr(comps)) return false;
        const auto tsync = *reinterpret_cast<const std::uintptr_t*>(comps + offs.off_tsync_comp);
        if (!is_canon_ptr(tsync)) return false;
        std::memcpy(raw, reinterpret_cast<const void*>(tsync + offs.off_tsync_snap), sizeof raw);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    const char* reason = nullptr;
    return compute_world_transform(raw, static_cast<std::size_t>(offs.off_tsync_rel),
                                   out_pos, out_has_yaw, out_yaw_deg, reason);
}

bool seh_call_damage_ctx_1a8(std::uintptr_t status_comp, std::uintptr_t& out_ctx) noexcept {
    out_ctx = 0;
    if (!is_canon_ptr(status_comp)) return false;
    __try {
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(status_comp);
        if (!is_canon_ptr(vt)) return false;
        const auto fn = *reinterpret_cast<const GetDamageCtxFn*>(vt + 0x1A8u);
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn))) return false;
        out_ctx = fn(status_comp);
        return is_canon_ptr(out_ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ctx = 0;
        return false;
    }
}

bool seh_read_actor_cur_hp(std::uintptr_t status_comp, const ActorOffsets& offs,
                           GetStatEntryFn fn_get_stat, int64_t& out_hp) noexcept {
    out_hp = 1;
    if (!is_canon_ptr(status_comp) || !fn_get_stat || !offs.off_stat_container ||
        !offs.off_stat_current || !offs.off_stat_max) {
        return false;
    }
    __try {
        return detail::read_health(status_comp, offs.off_stat_container, offs.off_stat_current,
                                   offs.off_stat_max, fn_get_stat, out_hp);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_hp = 1;
        return false;
    }
}

struct ScopedPenetrationBypass {
    bool active = false;
    explicit ScopedPenetrationBypass(bool enable) noexcept {
        if (!enable || g_bp.addr_enable_penetration_check == 0u) return;
        std::lock_guard<std::mutex> lk(g_bp.pen_bypass_mutex);
        if (g_bp.pen_bypass_refs == 0u) {
            uint8_t prev = 1u;
            g_bp.pen_bypass_wrote = false;
            if (seh_read_u8(g_bp.addr_enable_penetration_check, prev) && prev != 0u) {
                if (seh_write_u8(g_bp.addr_enable_penetration_check, 0u)) {
                    g_bp.pen_bypass_orig = prev;
                    g_bp.pen_bypass_wrote = true;
                }
            }
        }
        ++g_bp.pen_bypass_refs;
        active = true;
    }
    ~ScopedPenetrationBypass() noexcept {
        if (!active) return;
        std::lock_guard<std::mutex> lk(g_bp.pen_bypass_mutex);
        if (g_bp.pen_bypass_refs > 0u) --g_bp.pen_bypass_refs;
        if (g_bp.pen_bypass_refs == 0u && g_bp.pen_bypass_wrote &&
            g_bp.addr_enable_penetration_check != 0u) {
            (void)seh_write_u8(g_bp.addr_enable_penetration_check, g_bp.pen_bypass_orig);
            g_bp.pen_bypass_wrote = false;
        }
    }
    ScopedPenetrationBypass(const ScopedPenetrationBypass&) = delete;
    ScopedPenetrationBypass& operator=(const ScopedPenetrationBypass&) = delete;
};

struct DmgCtxFatalBypass {
    std::uintptr_t ctx = 0;
    bool active = false;
    void begin(std::uintptr_t dmg_ctx) noexcept {
        if (!is_canon_ptr(dmg_ctx)) return;
        std::lock_guard<std::mutex> lk(g_bp.dmg_ctx_mutex);
        RuntimeState::DmgCtxBypassSlot* slot = nullptr;
        for (auto& s : g_bp.dmg_ctx_slots) {
            if (s.ctx == dmg_ctx) {
                slot = &s;
                break;
            }
        }
        if (!slot) {
            for (auto& s : g_bp.dmg_ctx_slots) {
                if (s.ctx == 0u) {
                    slot = &s;
                    break;
                }
            }
        }
        if (!slot) return;
        if (slot->refs == 0u) {
            uint8_t orig_v = 0u;
            if (!seh_read_u8(dmg_ctx + 0x4Fu, orig_v)) return;
            slot->ctx = dmg_ctx;
            slot->orig_val = orig_v;
            if (orig_v == 0u) {
                if (!seh_write_u8(dmg_ctx + 0x4Fu, 1u)) {
                    slot->ctx = 0u;
                    return;
                }
            }
        }
        ++slot->refs;
        ctx = dmg_ctx;
        active = true;
    }
    void end() noexcept {
        if (!active || !ctx) return;
        std::lock_guard<std::mutex> lk(g_bp.dmg_ctx_mutex);
        for (auto& s : g_bp.dmg_ctx_slots) {
            if (s.ctx == ctx) {
                if (s.refs > 0u) --s.refs;
                if (s.refs == 0u) {
                    if (s.orig_val == 0u) {
                        (void)seh_write_u8(ctx + 0x4Fu, 0u);
                    }
                    s.ctx = 0u;
                    s.orig_val = 0u;
                }
                break;
            }
        }
    }
};

// The game's call can fault and be caught further up. This DLL is built with
// /EHs, which runs no destructors then, so a scope object would leave the depth
// and the slot behind for the rest of the session. __finally always runs.
template<class Call>
void with_fatal_bypass(std::uintptr_t dmg_ctx, Call& call) {
    DmgCtxFatalBypass bypass{};
    bypass.begin(dmg_ctx);
    ++t_fatal_bypass_depth;
    __try {
        call();
    } __finally {
        --t_fatal_bypass_depth;
        bypass.end();
    }
}

bool seh_call_apply_hit_dir_impulse(ApplyHitDirImpulseFn fn, std::uintptr_t ragdoll_comp,
                                    float min_spd, float max_spd) noexcept {
    if (!fn || !is_canon_ptr(ragdoll_comp)) return false;
    __try {
        fn(ragdoll_comp, min_spd, max_spd);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::uintptr_t resolve_live_preset_dataset() noexcept {
    std::uintptr_t cached = g_bp.cached_preset_dataset.load(std::memory_order_acquire);
    if (is_canon_ptr(cached)) return cached;
    if (!is_canon_ptr(g_bp.addr_preset_dataset_holder)) return 0;
    __try {
        const auto mgr = *reinterpret_cast<const std::uintptr_t*>(g_bp.addr_preset_dataset_holder);
        if (!is_canon_ptr(mgr)) return 0;
        const auto ds = *reinterpret_cast<const std::uintptr_t*>(mgr + 0x10780u);
        if (!is_canon_ptr(ds)) return 0;
        g_bp.cached_preset_dataset.store(ds, std::memory_order_release);
        return ds;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool equals_ci_cstr(const char* a, const char* b) noexcept {
    if (!a || !b) return false;
    while (*a && *b) {
        if (std::tolower(static_cast<unsigned char>(*a)) !=
            std::tolower(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool contains_ci_cstr(const char* haystack, const char* needle) noexcept {
    if (!haystack || !needle || !*needle) return false;
    for (const char* p = haystack; *p; ++p) {
        const char* h = p;
        const char* n = needle;
        while (*h && *n &&
               std::tolower(static_cast<unsigned char>(*h)) ==
                   std::tolower(static_cast<unsigned char>(*n))) {
            ++h;
            ++n;
        }
        if (*n == '\0') return true;
    }
    return false;
}

const char* canonical_pa_state_preset_name(int32_t pa_state) noexcept {
    switch (pa_state) {
    case 0: return "off";
    case 1: return "keyframed";
    case 2: return "pulse";
    case 3: return "spring";
    case 4: return "dynamic";
    case 5: return "die";
    case 6: return "freezing";
    case 7: return "upper_additive_pulse";
    case 8: return "upper_body_spring";
    case 9: return "lower_body_spring";
    case 10: return "limbs_spring";
    case 11: return "hold_pelvis_spring";
    case 12: return "hold_limbs_spring";
    case 13: return "hold_hands_spring";
    case 14: return "hold_left_hand_spring";
    case 15: return "hold_right_hand_spring";
    case 16: return "hold_rope_grip_dynamic";
    default: return nullptr;
    }
}

// Maps single-state PARagdollState values (0..6) to hknpRagdollState::StateId slots
// populated by CreateStateMgr (table 0x61B0FC0: [0, 1, 2, 3, 4, 14, 15, 6]).
// Partial PARagdollState values (7..16) are MIXED_STATE (slot 6, n_states > 1) XML presets,
// NOT singletons in state_mgr + 0x2C0.
int32_t pa_state_to_single_hknp_state_id(int32_t pa_state) noexcept {
    switch (pa_state) {
    case 0: return 15;  // KEYFRAMED_NO_BODIES
    case 1: return 0;   // KEYFRAMED
    case 2: return 2;   // PULSE
    case 3: return 3;   // SPRING
    case 4: return 1;   // DYNAMIC
    case 5: return 4;   // DIE
    case 6: return 14;  // FREEZING
    default: return -1;
    }
}

bool is_populated_hknp_slot(int32_t slot) noexcept {
    switch (slot) {
    case 0:   // KEYFRAMED
    case 1:   // DYNAMIC
    case 2:   // PULSE
    case 3:   // SPRING
    case 4:   // DIE
    case 6:   // MIXED_STATE
    case 14:  // FREEZING
    case 15:  // KEYFRAMED_NO_BODIES
        return true;
    default:
        return false;
    }
}

bool seh_collect_dataset_preset_summary(std::uintptr_t dataset, char* out_buf,
                                        std::size_t out_cap) noexcept {
    if (!is_canon_ptr(dataset) || !out_buf || out_cap < 64u) return false;
    out_buf[0] = '\0';
    __try {
        const std::uintptr_t map = dataset + 0x50u;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(map + 0x34u);
        const auto entries = *reinterpret_cast<const std::uintptr_t*>(map + 0x48u);
        if (count == 0u || count > 4096u || !is_canon_ptr(entries)) return false;
        std::size_t pos = 0;
        int n = std::snprintf(out_buf, out_cap, "RagdollPresetDataSet+0x50 (%u presets):", count);
        if (n <= 0) return false;
        pos = (static_cast<std::size_t>(n) < out_cap) ? static_cast<std::size_t>(n) : (out_cap - 1u);
        uint32_t printed = 0;
        for (uint32_t i = 0; i < count && pos + 48u < out_cap; ++i) {
            const auto entry = *reinterpret_cast<const std::uintptr_t*>(
                entries + static_cast<std::uintptr_t>(i) * 8u);
            if (!is_canon_ptr(entry)) continue;
            const auto pdata = *reinterpret_cast<const std::uintptr_t*>(entry + 0x10u);
            const auto pa_str = *reinterpret_cast<const std::uintptr_t*>(entry + 0x08u);
            if (!is_canon_ptr(pdata) || !is_canon_ptr(pa_str)) continue;
            const auto cstr = *reinterpret_cast<const char* const*>(pa_str);
            if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(cstr))) continue;
            const uint32_t n_states = *reinterpret_cast<const uint32_t*>(pdata + 0x20u);
            const uint32_t m_kf = *reinterpret_cast<const uint32_t*>(pdata + 0x38u) & 0x3FFFFFu;
            const uint32_t m_dyn = *reinterpret_cast<const uint32_t*>(pdata + 0x3Cu) & 0x3FFFFFu;
            const uint32_t m_pul = *reinterpret_cast<const uint32_t*>(pdata + 0x40u) & 0x3FFFFFu;
            const uint32_t m_spr = *reinterpret_cast<const uint32_t*>(pdata + 0x44u) & 0x3FFFFFu;
            int w = 0;
            if (n_states > 1u) {
                w = std::snprintf(out_buf + pos, out_cap - pos, "%s %s(n=%u,m=%x/%x/%x/%x)",
                                  printed == 0u ? "" : ",", cstr, n_states, m_kf, m_dyn, m_pul, m_spr);
            } else {
                int32_t slot = -1;
                const auto desc = *reinterpret_cast<const std::uintptr_t*>(pdata + 0x18u);
                if (is_canon_ptr(desc)) slot = *reinterpret_cast<const int32_t*>(desc + 0x10u);
                w = std::snprintf(out_buf + pos, out_cap - pos, "%s %s(n=%u,id=%d)",
                                  printed == 0u ? "" : ",", cstr, n_states, slot);
            }
            if (w <= 0) break;
            if (pos + static_cast<std::size_t>(w) >= out_cap - 1u) {
                pos = out_cap - 1u;
                break;
            }
            pos += static_cast<std::size_t>(w);
            ++printed;
        }
        return printed > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        return false;
    }
}

void log_dataset_presets_once(std::uintptr_t dataset) noexcept {
    if (!is_canon_ptr(dataset)) return;
    if (g_bp.logged_dataset_presets.exchange(true, std::memory_order_acq_rel)) return;
    char summary[2048]{};
    if (seh_collect_dataset_preset_summary(dataset, summary, sizeof(summary))) {
        emit_diag_log(summary);
    } else {
        g_bp.logged_dataset_presets.store(false, std::memory_order_release);
    }
}

bool seh_find_preset_in_dataset(std::uintptr_t dataset, const char* target_name,
                                int32_t target_pa_state, std::uintptr_t& out_pa_str,
                                char* out_matched_name = nullptr,
                                std::size_t out_matched_cap = 0u) noexcept {
    out_pa_str = 0;
    if (out_matched_name && out_matched_cap > 0u) out_matched_name[0] = '\0';
    if (!is_canon_ptr(dataset)) return false;
    __try {
        const std::uintptr_t map = dataset + 0x50u;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(map + 0x34u);
        const auto entries = *reinterpret_cast<const std::uintptr_t*>(map + 0x48u);
        if (count == 0u || count > 4096u || !is_canon_ptr(entries)) return false;
        const char* canon_name = (target_name == nullptr && target_pa_state >= 0)
            ? canonical_pa_state_preset_name(target_pa_state)
            : nullptr;
        const int32_t single_hknp_id = (target_name == nullptr && target_pa_state >= 0)
            ? pa_state_to_single_hknp_state_id(target_pa_state)
            : -1;

        // 22-bit BoneGroup bitmasks verified from BoneGroupBitEnum (0x29FEA10):
        // Pelvis=0x1, Body=0x2, Head=0x4, Neck=0x8, Arms=0x3FF0, Legs=0xFC000, RopeGrip=0x200000.
        constexpr uint32_t kMaskPelvis    = 0x000001u;
        constexpr uint32_t kMaskCore      = 0x00000Eu;  // Body | Head | Neck
        constexpr uint32_t kMaskArms      = 0x003FF0u;
        constexpr uint32_t kMaskUpperBody = 0x003FFEu;  // Body | Head | Neck | Arms
        constexpr uint32_t kMaskLegs      = 0x0FC000u;
        constexpr uint32_t kMaskRopeGrip  = 0x200000u;

        std::uintptr_t best_pa_str = 0;
        const char* best_cstr = nullptr;
        int best_score = 0;

        auto consider = [&](std::uintptr_t pa_s, const char* cs, int score) {
            if (score > best_score) {
                best_score = score;
                best_pa_str = pa_s;
                best_cstr = cs;
            }
        };

        for (uint32_t i = 0; i < count; ++i) {
            const auto entry = *reinterpret_cast<const std::uintptr_t*>(
                entries + static_cast<std::uintptr_t>(i) * 8u);
            if (!is_canon_ptr(entry)) continue;
            const auto pdata = *reinterpret_cast<const std::uintptr_t*>(entry + 0x10u);
            if (!is_canon_ptr(pdata)) continue;
            const auto pa_str = *reinterpret_cast<const std::uintptr_t*>(entry + 0x08u);
            if (!is_canon_ptr(pa_str)) continue;
            const auto cstr = *reinterpret_cast<const char* const*>(pa_str);
            if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(cstr))) continue;

            if (target_name != nullptr) {
                if (equals_ci_cstr(cstr, target_name)) {
                    out_pa_str = pa_str;
                    if (out_matched_name && out_matched_cap > 0u) {
                        std::snprintf(out_matched_name, out_matched_cap, "%s", cstr);
                    }
                    return true;
                }
                continue;
            }

            if (target_pa_state < 0) continue;

            // Exclude traversal / mount presets (such as CharacterClimbStiff) from automatic
            // combat ragdoll state matching (states 2..15; state 16 is rope grip).
            const bool is_traversal_preset =
                contains_ci_cstr(cstr, "climb") || contains_ci_cstr(cstr, "ladder") ||
                contains_ci_cstr(cstr, "mount") || contains_ci_cstr(cstr, "ride") ||
                contains_ci_cstr(cstr, "swim") || contains_ci_cstr(cstr, "horse");
            if (is_traversal_preset && target_pa_state >= 2 && target_pa_state <= 15) {
                continue;
            }

            if (canon_name && equals_ci_cstr(cstr, canon_name)) {
                consider(pa_str, cstr, 100);
                break;
            }

            const uint32_t n_states = *reinterpret_cast<const uint32_t*>(pdata + 0x20u);
            const auto desc_arr = *reinterpret_cast<const std::uintptr_t*>(pdata + 0x18u);

            if (single_hknp_id >= 0) {
                if (target_pa_state == 2) {
                    if (equals_ci_cstr(cstr, "FullBodyPulseLoose")) {
                        consider(pa_str, cstr, 96);
                    } else if (contains_ci_cstr(cstr, "FullBodyPulse")) {
                        consider(pa_str, cstr, 92);
                    } else if (equals_ci_cstr(cstr, "CharacterSlip_Pulse")) {
                        consider(pa_str, cstr, 88);
                    }
                }
                if (n_states <= 1u && is_canon_ptr(desc_arr)) {
                    const int32_t slot = *reinterpret_cast<const int32_t*>(desc_arr + 0x10u);
                    if (slot == single_hknp_id) {
                        consider(pa_str, cstr, 90);
                    }
                }
                if (canon_name && contains_ci_cstr(cstr, canon_name)) {
                    consider(pa_str, cstr, 40);
                }
                continue;
            }

            // Partial PARagdollState (7..16): prioritize verified combat XML presets from
            // RagdollPresetDataSet+0x50, then name tokens, then MIXED_STATE (n_states > 1) masks.
            if (canon_name && contains_ci_cstr(cstr, canon_name)) {
                consider(pa_str, cstr, 95);
            }
            const bool has_upper = contains_ci_cstr(cstr, "upper");
            const bool has_lower = contains_ci_cstr(cstr, "lower");
            const bool has_limb = contains_ci_cstr(cstr, "limb");
            const bool has_pelvis = contains_ci_cstr(cstr, "pelvis");
            const bool has_hand = contains_ci_cstr(cstr, "hand");
            const bool has_left = contains_ci_cstr(cstr, "left");
            const bool has_right = contains_ci_cstr(cstr, "right");
            const bool has_hold = contains_ci_cstr(cstr, "hold");
            const bool has_add = contains_ci_cstr(cstr, "add");
            const bool has_pulse = contains_ci_cstr(cstr, "pulse");
            const bool has_spring = contains_ci_cstr(cstr, "spring");
            const bool has_hit = contains_ci_cstr(cstr, "hit");
            const bool has_rope = contains_ci_cstr(cstr, "rope") || contains_ci_cstr(cstr, "grip");

            switch (target_pa_state) {
            case 7:  // UPPER_ADDITIVE_PULSE
                if (equals_ci_cstr(cstr, "UpperBodyHitRagdoll")) consider(pa_str, cstr, 97);
                else if (equals_ci_cstr(cstr, "CharacterHit")) consider(pa_str, cstr, 94);
                else if (equals_ci_cstr(cstr, "PULSE_BUT_PELVIS")) consider(pa_str, cstr, 91);
                else if (has_upper && has_pulse) consider(pa_str, cstr, has_add ? 92 : 88);
                else if (has_upper && has_hit) consider(pa_str, cstr, 89);
                else if (has_add && has_pulse) consider(pa_str, cstr, 84);
                break;
            case 8:  // UPPER_BODY_SPRING
                if (has_upper && has_spring) consider(pa_str, cstr, 96);
                else if (equals_ci_cstr(cstr, "UpperBodyHitRagdoll")) consider(pa_str, cstr, 92);
                else if (equals_ci_cstr(cstr, "CharacterHit")) consider(pa_str, cstr, 89);
                else if (equals_ci_cstr(cstr, "PULSE_BUT_PELVIS")) consider(pa_str, cstr, 86);
                break;
            case 9:  // LOWER_BODY_SPRING
                if (has_lower && has_spring) consider(pa_str, cstr, 90);
                break;
            case 10: // LIMBS_SPRING
                if (has_limb && has_spring && !has_hold) consider(pa_str, cstr, 90);
                break;
            case 11: // HOLD_PELVIS_SPRING
                if (has_pelvis && has_spring) consider(pa_str, cstr, has_hold ? 90 : 84);
                break;
            case 12: // HOLD_LIMBS_SPRING
                if (has_hold && has_limb) consider(pa_str, cstr, has_spring ? 90 : 84);
                break;
            case 13: // HOLD_HANDS_SPRING
                if (has_hand && has_spring && !has_left && !has_right) consider(pa_str, cstr, has_hold ? 90 : 84);
                break;
            case 14: // HOLD_LEFT_HAND_SPRING
                if (has_left && has_hand) consider(pa_str, cstr, has_spring ? 90 : 84);
                break;
            case 15: // HOLD_RIGHT_HAND_SPRING
                if (has_right && has_hand) consider(pa_str, cstr, has_spring ? 90 : 84);
                break;
            case 16: // HOLD_ROPE_GRIP_DYNAMIC
                if (has_rope) consider(pa_str, cstr, 90);
                break;
            default:
                break;
            }

            if (n_states > 1u && n_states <= 16u && is_canon_ptr(desc_arr)) {
                uint32_t kf_mask = *reinterpret_cast<const uint32_t*>(pdata + 0x38u) & 0x3FFFFFu;
                uint32_t dyn_mask = *reinterpret_cast<const uint32_t*>(pdata + 0x3Cu) & 0x3FFFFFu;
                uint32_t pul_mask = *reinterpret_cast<const uint32_t*>(pdata + 0x40u) & 0x3FFFFFu;
                uint32_t spr_mask = *reinterpret_cast<const uint32_t*>(pdata + 0x44u) & 0x3FFFFFu;
                bool has_kf_desc = false;
                bool has_pul_desc = (pul_mask != 0u);
                bool has_spr_desc = (spr_mask != 0u);
                bool has_dyn_desc = (dyn_mask != 0u);

                for (uint32_t s = 0; s < n_states; ++s) {
                    const std::uintptr_t d = desc_arr + static_cast<std::uintptr_t>(s) * 0x28u;
                    const int32_t slot = *reinterpret_cast<const int32_t*>(d + 0x10u);
                    const uint32_t smask = (slot >= 0 && slot < 16)
                        ? (*reinterpret_cast<const uint32_t*>(pdata + 0x38u + static_cast<std::uintptr_t>(slot) * 4u) & 0x3FFFFFu)
                        : 0u;
                    const char* sname = nullptr;
                    const auto s_pa_str = *reinterpret_cast<const std::uintptr_t*>(d + 0x08u);
                    if (is_canon_ptr(s_pa_str)) {
                        const auto s_cs = *reinterpret_cast<const char* const*>(s_pa_str);
                        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(s_cs))) sname = s_cs;
                    }
                    if (slot == 0) {
                        has_kf_desc = true;
                        kf_mask |= smask;
                    } else if (slot == 1 || (sname && contains_ci_cstr(sname, "dynamic"))) {
                        has_dyn_desc = true;
                        dyn_mask |= smask;
                    } else if (slot == 2 || (sname && contains_ci_cstr(sname, "pulse"))) {
                        has_pul_desc = true;
                        pul_mask |= smask;
                    } else if (slot == 3 || (sname && contains_ci_cstr(sname, "spring"))) {
                        has_spr_desc = true;
                        spr_mask |= smask;
                    }
                }

                if (target_pa_state == 7) {
                    if (has_pul_desc && (pul_mask & kMaskUpperBody) != 0u &&
                        (pul_mask & kMaskLegs) == 0u && (kf_mask & kMaskLegs) != 0u) {
                        consider(pa_str, cstr, 75);
                    } else if (has_pul_desc && has_kf_desc) {
                        consider(pa_str, cstr, 55);
                    }
                } else if (target_pa_state == 8) {
                    if (has_spr_desc && (spr_mask & kMaskUpperBody) != 0u &&
                        (spr_mask & kMaskLegs) == 0u && (kf_mask & kMaskLegs) != 0u) {
                        consider(pa_str, cstr, 75);
                    } else if (has_spr_desc && has_kf_desc) {
                        consider(pa_str, cstr, 50);
                    }
                } else if (target_pa_state == 9) {
                    if (has_spr_desc && (spr_mask & kMaskLegs) != 0u &&
                        (spr_mask & kMaskCore) == 0u && (kf_mask & kMaskUpperBody) != 0u) {
                        consider(pa_str, cstr, 75);
                    } else if (has_spr_desc && has_kf_desc) {
                        consider(pa_str, cstr, 45);
                    }
                } else if (target_pa_state == 10) {
                    if (has_spr_desc && (spr_mask & kMaskArms) != 0u && (spr_mask & kMaskLegs) != 0u &&
                        (kf_mask & (kMaskPelvis | kMaskCore)) != 0u) {
                        consider(pa_str, cstr, 75);
                    } else if (has_spr_desc && has_kf_desc) {
                        consider(pa_str, cstr, 45);
                    }
                } else if (target_pa_state >= 11 && target_pa_state <= 15) {
                    if (has_spr_desc && has_kf_desc) {
                        consider(pa_str, cstr, 45);
                    }
                } else if (target_pa_state == 16) {
                    if (has_dyn_desc && (dyn_mask & kMaskRopeGrip) != 0u) {
                        consider(pa_str, cstr, 75);
                    } else if (has_dyn_desc && has_kf_desc) {
                        consider(pa_str, cstr, 45);
                    }
                }
            }
        }

        if (best_pa_str != 0u) {
            out_pa_str = best_pa_str;
            if (out_matched_name && out_matched_cap > 0u && best_cstr) {
                std::snprintf(out_matched_name, out_matched_cap, "%s", best_cstr);
            }
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_pa_str = 0;
        if (out_matched_name && out_matched_cap > 0u) out_matched_name[0] = '\0';
        return false;
    }
}

enum class DatasetLookupResult : uint8_t {
    Found = 0,
    Missing = 1,
    Unreadable = 2,
};

// Exact case-sensitive lookup against RagdollPresetDataSet+0x50 entries,
// matching the engine's preset map find + StringStorage comparison contract.
DatasetLookupResult seh_dataset_lookup_pa_str(std::uintptr_t dataset,
                                              std::uintptr_t pa_str) noexcept {
    if (!is_canon_ptr(dataset) || !is_canon_ptr(pa_str)) {
        return DatasetLookupResult::Unreadable;
    }
    __try {
        const auto target_cstr_addr = *reinterpret_cast<const std::uintptr_t*>(pa_str);
        if (target_cstr_addr != 0u && !is_canon_ptr(target_cstr_addr)) {
            return DatasetLookupResult::Missing;
        }
        const auto* target_cstr = reinterpret_cast<const char*>(target_cstr_addr);
        const bool target_empty = (target_cstr == nullptr || target_cstr[0] == '\0');

        const std::uintptr_t map = dataset + 0x50u;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(map + 0x34u);
        const auto entries = *reinterpret_cast<const std::uintptr_t*>(map + 0x48u);
        if (count == 0u || count > 4096u || !is_canon_ptr(entries)) {
            return DatasetLookupResult::Unreadable;
        }

        bool saw_unreadable = false;
        for (uint32_t i = 0; i < count; ++i) {
            const auto entry = *reinterpret_cast<const std::uintptr_t*>(
                entries + static_cast<std::uintptr_t>(i) * 8u);
            if (!is_canon_ptr(entry)) {
                saw_unreadable = true;
                continue;
            }
            const auto entry_pa_str = *reinterpret_cast<const std::uintptr_t*>(entry + 0x08u);
            if (!is_canon_ptr(entry_pa_str)) {
                saw_unreadable = true;
                continue;
            }
            bool key_match = (entry_pa_str == pa_str);
            if (!key_match) {
                const auto cstr_addr = *reinterpret_cast<const std::uintptr_t*>(entry_pa_str);
                if (cstr_addr != 0u && !is_canon_ptr(cstr_addr)) {
                    saw_unreadable = true;
                    continue;
                }
                const auto* cstr = reinterpret_cast<const char*>(cstr_addr);
                const bool entry_empty = (cstr == nullptr || cstr[0] == '\0');
                if (target_empty && entry_empty) {
                    key_match = true;
                } else if (!target_empty && !entry_empty) {
                    std::size_t k = 0;
                    while (k < 256u && cstr[k] == target_cstr[k] && cstr[k] != '\0') {
                        ++k;
                    }
                    key_match = (k < 256u && cstr[k] == target_cstr[k]);
                }
            }
            if (key_match) {
                const auto pdata = *reinterpret_cast<const std::uintptr_t*>(entry + 0x10u);
                return is_canon_ptr(pdata) ? DatasetLookupResult::Found
                                           : DatasetLookupResult::Missing;
            }
        }
        return saw_unreadable ? DatasetLookupResult::Unreadable
                              : DatasetLookupResult::Missing;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return DatasetLookupResult::Unreadable;
    }
}

bool seh_read_state_mgr(std::uintptr_t ctrl, std::uintptr_t& out_mgr) noexcept {
    out_mgr = 0;
    if (!is_canon_ptr(ctrl)) return false;
    __try {
        const auto mgr = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(mgr)) return false;
        out_mgr = mgr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_mgr = 0;
        return false;
    }
}

bool seh_build_specs_swap_and_call(BuildStateSpecsFn orig, std::uintptr_t dataset,
                                   std::uintptr_t preset_data, std::uintptr_t state_mgr,
                                   uint8_t arg3, uint8_t arg4, std::uintptr_t out_spec,
                                   int32_t target_hknp_slot) noexcept {
    if (!orig || !is_canon_ptr(preset_data) || !is_canon_ptr(state_mgr) ||
        !is_populated_hknp_slot(target_hknp_slot)) {
        return false;
    }
    std::uintptr_t desc = 0;
    int32_t orig_state = 0;
    bool swapped = false;
    __try {
        const uint32_t n_states = *reinterpret_cast<const uint32_t*>(preset_data + 0x20u);
        if (n_states <= 1u) {
            const auto slot_ptr = *reinterpret_cast<const std::uintptr_t*>(
                state_mgr + static_cast<std::uintptr_t>(target_hknp_slot) * 8u + 0x2C0u);
            if (is_canon_ptr(slot_ptr)) {
                desc = *reinterpret_cast<const std::uintptr_t*>(preset_data + 0x18u);
                if (is_canon_ptr(desc)) {
                    orig_state = *reinterpret_cast<const int32_t*>(desc + 0x10u);
                    *reinterpret_cast<int32_t*>(desc + 0x10u) = target_hknp_slot;
                    swapped = true;
                }
            }
        }
        orig(dataset, preset_data, state_mgr, arg3, arg4, out_spec);
        if (swapped) {
            *reinterpret_cast<int32_t*>(desc + 0x10u) = orig_state;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (swapped && is_canon_ptr(desc)) {
            __try {
                *reinterpret_cast<int32_t*>(desc + 0x10u) = orig_state;
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        return false;
    }
}

bool seh_call_client_request_fall(RequestFallFn fn, const ActorOffsets& offs,
                                  std::uintptr_t actor, const void* fall_param_38,
                                  uint8_t& out_ok) noexcept {
    out_ok = 0;
    if (!fn || !is_canon_ptr(actor) || !offs.off_comp || !offs.off_tsync_comp || !fall_param_38) {
        return false;
    }
    __try {
        const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + offs.off_comp);
        if (!is_canon_ptr(comps)) return false;
        const auto tsync = *reinterpret_cast<const std::uintptr_t*>(comps + offs.off_tsync_comp);
        if (!is_canon_ptr(tsync)) return false;
        out_ok = fn(tsync, fall_param_38);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ok = 0;
        return false;
    }
}

// Server thread only. ProcessFall (6211) tells nearby clients about the fall through the thread's
// own context pool, which no other thread has (PF-846).
detail::FallOutcome seh_call_server_fall_for_key(std::uintptr_t mgr_addr, FindCharacterScopeFn find_fn,
                                                 ActorScopeReleaseFn release_fn, RequestFallFn fall_fn,
                                                 const ActorOffsets& offs, uint32_t actor_key,
                                                 const void* fall_param_38) noexcept {
    using detail::FallOutcome;
    if (!is_canon_ptr(mgr_addr) || !find_fn || !release_fn || !fall_fn ||
        !offs.off_comp || !offs.off_tsync_comp || !actor_key || !fall_param_38) {
        return FallOutcome::unavailable;
    }
    FallOutcome outcome = FallOutcome::refused;
    alignas(16) uint8_t scope[0x30]{};
    bool scope_acquired = false;
    __try {
        // ID 338 (ServerActorManager::CharacterManagerRoot) requires a double dereference:
        // [CharacterManagerRoot] -> root holder -> ServerActorManager*.
        const auto mgr_holder = *reinterpret_cast<const std::uintptr_t*>(mgr_addr);
        if (!is_canon_ptr(mgr_holder)) return FallOutcome::unavailable;
        const auto mgr = *reinterpret_cast<const std::uintptr_t*>(mgr_holder);
        if (!is_canon_ptr(mgr)) return FallOutcome::unavailable;
        find_fn(mgr, scope, actor_key);
        scope_acquired = true;
        const uint8_t valid = scope[0x10u];
        const auto srv_actor = *reinterpret_cast<const std::uintptr_t*>(scope + 0x08u);
        if (valid != 0u && is_canon_ptr(srv_actor)) {
            const auto comps = *reinterpret_cast<const std::uintptr_t*>(srv_actor + offs.off_comp);
            if (is_canon_ptr(comps)) {
                const auto act_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x58u);
                const bool falling = is_canon_ptr(act_comp) &&
                                     (*reinterpret_cast<const uint8_t*>(act_comp + 0x4CEu) != 0u);
                const auto catch_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x70u);
                const bool in_catch = is_canon_ptr(catch_comp) &&
                                      ((*reinterpret_cast<const uint32_t*>(catch_comp + 0x28u) != 0u) ||
                                       (*reinterpret_cast<const uint32_t*>(catch_comp + 0x38u) != 0u) ||
                                       (*reinterpret_cast<const uint32_t*>(catch_comp + 0x44u) != 0u));
                if (!falling && !in_catch) {
                    const auto tsync = *reinterpret_cast<const std::uintptr_t*>(comps + offs.off_tsync_comp);
                    if (is_canon_ptr(tsync) && fall_fn(tsync, fall_param_38) != 0u) {
                        outcome = FallOutcome::accepted;
                    }
                }
            }
        }
        scope_acquired = false;
        release_fn(scope);
        return outcome;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (scope_acquired) {
            __try {
                release_fn(scope);
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        return FallOutcome::fault;
    }
}

bool seh_read_actor_from_comp(std::uintptr_t comp, std::uintptr_t& out_actor) noexcept {
    out_actor = 0;
    if (!is_canon_ptr(comp)) return false;
    __try {
        const auto actor = *reinterpret_cast<const std::uintptr_t*>(comp + 0x08u);
        if (!is_canon_ptr(actor)) return false;
        out_actor = actor;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_actor = 0;
        return false;
    }
}

bool seh_check_state_mgr_slot(std::uintptr_t state_mgr, int32_t pa_state) noexcept {
    if (!is_canon_ptr(state_mgr) || pa_state < 0 || pa_state > 16) return false;
    __try {
        const auto slot_ptr = *reinterpret_cast<const std::uintptr_t*>(
            state_mgr + static_cast<std::uintptr_t>(pa_state) * 8u + 0x2C0u);
        return is_canon_ptr(slot_ptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_stat_comp_owner(std::uintptr_t stat_container, std::uintptr_t& out_status_comp,
                              std::uintptr_t& out_vt) noexcept {
    out_status_comp = 0;
    out_vt = 0;
    if (!is_canon_ptr(stat_container)) return false;
    __try {
        const auto sc = *reinterpret_cast<const std::uintptr_t*>(stat_container);
        if (!is_canon_ptr(sc)) return false;
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(sc);
        if (!is_canon_ptr(vt)) return false;
        out_status_comp = sc;
        out_vt = vt;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_status_comp = 0;
        out_vt = 0;
        return false;
    }
}

bool is_active_flinch_mgr(std::uintptr_t state_mgr) noexcept {
    if (!is_canon_ptr(state_mgr)) return false;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.flinch_mgr_mutex);
    for (auto& e : g_bp.active_flinch_mgrs) {
        if (e.state_mgr == state_mgr) {
            if (now <= e.expires_ms) return true;
            e.ctrl = 0;
            e.state_mgr = 0;
            e.expires_ms = 0;
            return false;
        }
    }
    return false;
}

bool is_active_flinch_ctrl(std::uintptr_t ctrl, std::uintptr_t bind_mgr) noexcept {
    if (!is_canon_ptr(ctrl)) return false;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.flinch_mgr_mutex);
    for (auto& e : g_bp.active_flinch_mgrs) {
        if (e.ctrl == ctrl) {
            if (now <= e.expires_ms) {
                if (is_canon_ptr(bind_mgr)) e.state_mgr = bind_mgr;
                return true;
            }
            e.ctrl = 0;
            e.state_mgr = 0;
            e.expires_ms = 0;
            return false;
        }
    }
    return false;
}

void register_flinch_mgr(std::uintptr_t ctrl, std::uintptr_t state_mgr, uint64_t duration_ms) noexcept {
    if (!is_canon_ptr(ctrl) && !is_canon_ptr(state_mgr)) return;
    const uint64_t exp = steady_ms_now() + duration_ms;
    std::lock_guard<std::mutex> lk(g_bp.flinch_mgr_mutex);
    for (auto& e : g_bp.active_flinch_mgrs) {
        if ((ctrl != 0u && e.ctrl == ctrl) || (state_mgr != 0u && e.state_mgr == state_mgr)) {
            if (ctrl != 0u) e.ctrl = ctrl;
            if (state_mgr != 0u) e.state_mgr = state_mgr;
            e.expires_ms = exp;
            return;
        }
    }
    auto& slot = g_bp.active_flinch_mgrs[g_bp.flinch_mgr_cursor % 32u];
    g_bp.flinch_mgr_cursor = (g_bp.flinch_mgr_cursor + 1u) % 32u;
    slot.ctrl = ctrl;
    slot.state_mgr = state_mgr;
    slot.expires_ms = exp;
}

void record_recent_damage(uint32_t actor_key, int64_t dmg) noexcept {
    if (actor_key == 0u || dmg <= 0) return;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.recent_damages) {
        if (e.actor_key == actor_key) {
            if (now - e.timestamp_ms <= 250ULL) {
                e.damage += dmg;
            } else {
                e.damage = dmg;
            }
            e.timestamp_ms = now;
            return;
        }
    }
    auto& slot = g_bp.recent_damages[g_bp.recent_damage_cursor % 32u];
    g_bp.recent_damage_cursor = (g_bp.recent_damage_cursor + 1u) % 32u;
    slot.actor_key = actor_key;
    slot.damage = dmg;
    slot.timestamp_ms = now;
}

int64_t consume_recent_damage(uint32_t actor_key, uint64_t max_age_ms) noexcept {
    if (actor_key == 0u) return 0;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.recent_damages) {
        if (e.actor_key == actor_key) {
            const int64_t dmg = (now >= e.timestamp_ms && (now - e.timestamp_ms) <= max_age_ms)
                ? e.damage : 0;
            e.actor_key = 0;
            e.damage = 0;
            e.timestamp_ms = 0;
            return dmg;
        }
    }
    return 0;
}

void record_health_loss(uint32_t actor_key) noexcept {
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    g_bp.health_losses.record(actor_key, now);
}

uint64_t last_health_loss_ms(uint32_t actor_key) noexcept {
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    return g_bp.health_losses.last(actor_key);
}

void defer_hit(const DeferredHit& hit) noexcept {
    std::lock_guard<std::mutex> lk(g_bp.deferred_hit_mutex);
    if (g_bp.deferred_hits.size() >= 64u) return;
    g_bp.deferred_hits.push_back(hit);
    g_bp.deferred_hit_count.store(static_cast<uint32_t>(g_bp.deferred_hits.size()),
                                  std::memory_order_release);
}

void drop_deferred_flinches(uint32_t actor_key) noexcept {
    if (g_bp.deferred_hit_count.load(std::memory_order_relaxed) == 0u) return;
    std::lock_guard<std::mutex> lk(g_bp.deferred_hit_mutex);
    g_bp.deferred_hits.erase(
        std::remove_if(g_bp.deferred_hits.begin(), g_bp.deferred_hits.end(),
                       [actor_key](const DeferredHit& h) { return h.flinch && h.target_key == actor_key; }),
        g_bp.deferred_hits.end());
    g_bp.deferred_hit_count.store(static_cast<uint32_t>(g_bp.deferred_hits.size()),
                                  std::memory_order_release);
}

void clear_deferred_hits() noexcept {
    std::lock_guard<std::mutex> lk(g_bp.deferred_hit_mutex);
    g_bp.deferred_hits.clear();
    g_bp.deferred_hit_count.store(0u, std::memory_order_release);
}

void record_frame0_death_comp(std::uintptr_t ragdoll_comp) noexcept {
    if (!is_canon_ptr(ragdoll_comp)) return;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.frame0_death_dedup) {
        if (e.ragdoll_comp == ragdoll_comp) {
            e.timestamp_ms = now;
            return;
        }
    }
    auto& slot = g_bp.frame0_death_dedup[g_bp.frame0_death_cursor % 32u];
    g_bp.frame0_death_cursor = (g_bp.frame0_death_cursor + 1u) % 32u;
    slot.ragdoll_comp = ragdoll_comp;
    slot.timestamp_ms = now;
}

bool is_recent_frame0_death_comp(std::uintptr_t ragdoll_comp) noexcept {
    if (!is_canon_ptr(ragdoll_comp)) return false;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.frame0_death_dedup) {
        if (e.ragdoll_comp == ragdoll_comp && now >= e.timestamp_ms && (now - e.timestamp_ms) <= 4000ULL) {
            return true;
        }
    }
    return false;
}

void record_recent_server_death(uint32_t actor_key, uint64_t ttl_ms) noexcept {
    if (actor_key == 0u) return;
    const uint64_t exp = steady_ms_now() + ttl_ms;
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.recent_server_deaths) {
        if (e.actor_key == actor_key) {
            e.expires_ms = exp;
            return;
        }
    }
    auto& slot = g_bp.recent_server_deaths[g_bp.recent_server_death_cursor % 32u];
    g_bp.recent_server_death_cursor = (g_bp.recent_server_death_cursor + 1u) % 32u;
    slot.actor_key = actor_key;
    slot.expires_ms = exp;
}

bool is_recent_server_death(uint32_t actor_key) noexcept {
    if (actor_key == 0u) return false;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (const auto& e : g_bp.recent_server_deaths) {
        if (e.actor_key == actor_key && now <= e.expires_ms) {
            return true;
        }
    }
    return false;
}

bool try_claim_death_upward_lift(std::uintptr_t ctrl, uint64_t cooldown_ms) noexcept {
    if (!is_canon_ptr(ctrl)) return false;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.recent_death_lifts) {
        if (e.ctrl == ctrl) {
            if (now >= e.timestamp_ms && (now - e.timestamp_ms) <= cooldown_ms) {
                return false;
            }
            e.timestamp_ms = now;
            return true;
        }
    }
    auto& slot = g_bp.recent_death_lifts[g_bp.recent_death_lift_cursor % 32u];
    g_bp.recent_death_lift_cursor = (g_bp.recent_death_lift_cursor + 1u) % 32u;
    slot.ctrl = ctrl;
    slot.timestamp_ms = now;
    return true;
}

bool check_and_arm_cooldown(ActorCooldownEntry (&table)[64], std::size_t& cursor,
                            uint32_t actor_key, float cooldown_sec) noexcept {
    if (actor_key == 0u) return false;
    const uint64_t now = steady_ms_now();
    const uint64_t cd_ms = (std::isfinite(cooldown_sec) && cooldown_sec > 0.0f)
        ? static_cast<uint64_t>(std::llround(std::clamp(cooldown_sec, 0.0f, 60.0f) * 1000.0f))
        : 0ULL;
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : table) {
        if (e.actor_key == actor_key) {
            if (now < e.next_allowed_ms) return false;
            e.next_allowed_ms = now + cd_ms;
            return true;
        }
    }
    auto& slot = table[cursor % 64u];
    cursor = (cursor + 1u) % 64u;
    slot.actor_key = actor_key;
    slot.next_allowed_ms = now + cd_ms;
    return true;
}

bool random_chance_hit(float prob) noexcept {
    if (!std::isfinite(prob) || prob <= 0.0f) return false;
    if (prob >= 1.0f) return true;
    static std::atomic<uint32_t> s_rng{0x9E3779B9u};
    uint32_t x = s_rng.load(std::memory_order_relaxed);
    x ^= static_cast<uint32_t>(steady_ms_now()) + 0x85EBCA6Bu;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng.store(x, std::memory_order_relaxed);
    const float u = static_cast<float>(x & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    return u < prob;
}

void record_recent_hit_target(uint32_t actor_key, std::uintptr_t client_actor,
                              float dir_x, float dir_z) noexcept {
    if (actor_key == 0u || !is_canon_ptr(client_actor)) return;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.recent_hit_targets) {
        if (e.actor_key == actor_key) {
            e.client_actor = client_actor;
            e.dir_x = dir_x;
            e.dir_z = dir_z;
            e.timestamp_ms = now;
            return;
        }
    }
    auto& slot = g_bp.recent_hit_targets[g_bp.recent_hit_target_cursor % 32u];
    g_bp.recent_hit_target_cursor = (g_bp.recent_hit_target_cursor + 1u) % 32u;
    slot.actor_key = actor_key;
    slot.client_actor = client_actor;
    slot.dir_x = dir_x;
    slot.dir_z = dir_z;
    slot.timestamp_ms = now;
}

bool consume_recent_hit_target(uint32_t actor_key, uint64_t max_age_ms,
                               RecentHitTargetEntry& out) noexcept {
    out = RecentHitTargetEntry{};
    if (actor_key == 0u) return false;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.recent_hit_targets) {
        if (e.actor_key == actor_key) {
            const bool valid = (now >= e.timestamp_ms && (now - e.timestamp_ms) <= max_age_ms &&
                                is_canon_ptr(e.client_actor));
            if (valid) out = e;
            e = RecentHitTargetEntry{};
            return valid;
        }
    }
    return false;
}

bool seh_read_collision_owner_actor(std::uintptr_t ctx, std::uintptr_t& out_actor) noexcept {
    out_actor = 0;
    if (!is_canon_ptr(ctx)) return false;
    __try {
        const auto holder = *reinterpret_cast<const std::uintptr_t*>(ctx + 0x18u);
        if (!is_canon_ptr(holder)) return false;
        const auto actor = *reinterpret_cast<const std::uintptr_t*>(holder + 0x08u);
        if (!is_canon_ptr(actor)) return false;
        out_actor = actor;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_actor = 0;
        return false;
    }
}

bool seh_read_ragdoll_instance_ptrs(std::uintptr_t ctrl, std::uintptr_t& out_rd,
                                     std::uintptr_t& out_bodies) noexcept {
    out_rd = 0;
    out_bodies = 0;
    if (!is_canon_ptr(ctrl)) return false;
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(sub)) return false;
        const auto rd = *reinterpret_cast<const std::uintptr_t*>(sub + 0x80u);
        if (!is_canon_ptr(rd)) return false;
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t count = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(bodies) || count <= 0 || count > 128) return false;
        out_rd = rd;
        out_bodies = bodies;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_rd = 0;
        out_bodies = 0;
        return false;
    }
}

bool seh_read_decoded_hit_info(std::uintptr_t decoded_result,
                               uint32_t& out_attacker_key,
                               uint32_t& out_raw_flags,
                               uint32_t& out_hit_enum,
                               uint8_t& out_hit_bits) noexcept {
    out_attacker_key = 0u;
    out_raw_flags = 0u;
    out_hit_enum = 0u;
    out_hit_bits = 0u;
    if (!is_canon_ptr(decoded_result)) return false;
    __try {
        out_attacker_key = *reinterpret_cast<const uint32_t*>(decoded_result + 0x00u);
        out_raw_flags = *reinterpret_cast<const uint32_t*>(decoded_result + 0x04u);
        out_hit_enum = *reinterpret_cast<const uint32_t*>(decoded_result + 0x0Cu);
        out_hit_bits = *reinterpret_cast<const uint8_t*>(decoded_result + 0x1Cu);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_attacker_key = 0u;
        out_raw_flags = 0u;
        out_hit_enum = 0u;
        out_hit_bits = 0u;
        return false;
    }
}

bool seh_mask_decoded_result(std::uintptr_t decoded_result, uint32_t clear_bits,
                             uint32_t& out_orig_flags, uint8_t& out_orig_push,
                             bool& out_modified) noexcept {
    out_orig_flags = 0u;
    out_orig_push = 0u;
    out_modified = false;
    if (!is_canon_ptr(decoded_result) || clear_bits == 0u) return false;
    __try {
        auto* flags_ptr = reinterpret_cast<uint32_t*>(decoded_result + 0x04u);
        auto* push_ptr = reinterpret_cast<uint8_t*>(decoded_result + 0x2Cu);
        const uint32_t orig_flags = *flags_ptr;
        const uint8_t orig_push = *push_ptr;
        out_orig_flags = orig_flags;
        out_orig_push = orig_push;
        const bool clear_push = ((clear_bits & 0x10u) != 0u) && (orig_push != 0u);
        if ((orig_flags & clear_bits) != 0u || clear_push) {
            *flags_ptr = orig_flags & ~clear_bits;
            if (clear_push) *push_ptr = 0u;
            out_modified = true;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_modified = false;
        return false;
    }
}

void seh_restore_decoded_result(std::uintptr_t decoded_result, uint32_t orig_flags,
                                uint8_t orig_push) noexcept {
    if (!is_canon_ptr(decoded_result)) return;
    __try {
        *reinterpret_cast<uint32_t*>(decoded_result + 0x04u) = orig_flags;
        *reinterpret_cast<uint8_t*>(decoded_result + 0x2Cu) = orig_push;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void build_fall_param(bool cliff_fall, float vx, float vy, float vz,
                      uint8_t (&out_38)[0x38]) noexcept {
    std::memset(out_38, 0, sizeof(out_38));
    out_38[0x05u] = cliff_fall ? 1u : 0u;  // 0 = CommonFalling, 1 = CommonCliffFall
    out_38[0x06u] = 0u;                    // skip cliff-height gate for flat-ground trips
    out_38[0x07u] = 1u;                    // read actor's live TransformSync position
    out_38[0x09u] = 1u;                    // bypass strict standing gate 0x24BDFE0 and use launch vel
    out_38[0x0Bu] = 0xFFu;                 // int8_t delay_frames = -1 (send immediately, matches vanilla ctor)
    float vel[3]{0.0f, 1.5f, 1.5f};
    if (std::isfinite(vx) && std::isfinite(vy) && std::isfinite(vz) &&
        (vx * vx + vy * vy + vz * vz) >= 1e-4f) {
        vel[0] = std::clamp(vx, -25.0f, 25.0f);
        vel[1] = std::clamp(vy, -25.0f, 25.0f);
        vel[2] = std::clamp(vz, -25.0f, 25.0f);
    }
    std::memcpy(out_38 + 0x28u, vel, sizeof(vel));
}

// --- Body Blood POD SEH helpers (IDs 692, 693, 694, 6275, 6279, 6280, 6281) ---
enum class BloodOwner : uint32_t { unknown, player, npc };

BloodOwner body_blood_filter() noexcept {
    if (g_bp.player_only.load(std::memory_order_acquire)) return BloodOwner::player;
    if (g_bp.npc_only.load(std::memory_order_acquire)) return BloodOwner::npc;
    return BloodOwner::unknown;
}

BloodOwner body_blood_owner(std::uintptr_t actor) noexcept {
    uint32_t key = 0;
    if (!seh_read_actor_key(actor, g_bp.actor_offs.off_ak, key) || key == 0u) return BloodOwner::unknown;
    const uint32_t player = current_player_key();
    if (player == 0u) return BloodOwner::unknown;
    return key == player ? BloodOwner::player : BloodOwner::npc;
}

// UIDs need not be unique across actors. Remember conflicting observations as unknown until
// world reset. Keep renderer lookups bounded and leave untracked decals at their native look.
BloodOwner decal_owner_for_uid(uint32_t uid, bool record = false, BloodOwner owner = BloodOwner::unknown) noexcept {
    if (!uid) return BloodOwner::unknown;
    const uint64_t tag = static_cast<uint64_t>(uid) << 32;
    for (std::size_t i = 0; i < 8; ++i) {
        auto& slot = g_bp.decal_owners[(uid + i) % g_bp.kDecalOwnerSlots];
        uint64_t entry = slot.load(std::memory_order_acquire);
        if (!entry) {
            if (!record) return BloodOwner::unknown;
            if (slot.compare_exchange_strong(entry, tag | static_cast<uint32_t>(owner))) return owner;
        }
        if ((entry >> 32) != uid) continue;
        const auto known = static_cast<BloodOwner>(static_cast<uint32_t>(entry));
        if (record && known != owner) {
            slot.compare_exchange_strong(entry, tag);
            return BloodOwner::unknown;
        }
        return known;
    }
    return BloodOwner::unknown;
}

void desired_body_decal_caps(bool matches, int32_t& out_cap, int32_t& out_thresh) noexcept {
    const int32_t orig_cap = g_bp.orig_decal_cap.load(std::memory_order_acquire);
    const int32_t orig_thresh = g_bp.orig_decal_thresh.load(std::memory_order_acquire);
    if (!matches) {
        out_cap = orig_cap;
        out_thresh = orig_thresh;
        return;
    }
    const int32_t cfg_cap = g_bp.max_body_decals.load(std::memory_order_acquire);
    const bool explicit_cap = g_bp.max_body_decals_explicit.load(std::memory_order_acquire);
    const float eff_life = g_bp.decal_lifetime_scale.load(std::memory_order_acquire) *
                           g_bp.decal_hook_scale.load(std::memory_order_acquire);
    const float eff_fade = g_bp.decal_fade_scale.load(std::memory_order_acquire);
    const auto filter = body_blood_filter();
    const bool tuning_active = (std::fabs(eff_life - 1.0f) > 1e-4f) ||
                               (std::fabs(eff_fade - 1.0f) > 1e-4f) ||
                               (filter != BloodOwner::npc && g_bp.player_attacker_spatter.load(std::memory_order_acquire)) ||
                               (filter == BloodOwner::unknown && g_bp.multi_hit_blood_count.load(std::memory_order_acquire) != 3);
    // TryCreateElement (ID 692) rejects when cap <= total + 1 (off-by-one); add +1 so
    // all 24 GPU slots fill cleanly without stalling _retryQueue.
    if (cfg_cap > orig_cap || (explicit_cap && tuning_active)) {
        out_cap = std::clamp(cfg_cap + 1, 7, 33);
        out_thresh = out_cap;
    } else if (tuning_active && !explicit_cap) {
        out_cap = 25;
        out_thresh = 25;
    } else {
        out_cap = orig_cap;
        out_thresh = orig_thresh;
    }
}

void record_recent_decal_list(std::uintptr_t list, uint64_t now_ms) noexcept {
    if (!is_canon_ptr(list)) return;
    std::lock_guard<std::mutex> lk(g_bp.decal_list_track_mutex);
    for (auto& e : g_bp.recent_decal_lists) {
        if (e.list == list) {
            e.created_ms = now_ms;
            return;
        }
    }
    const std::size_t idx = g_bp.recent_decal_list_cursor % kMaxRecentDecalLists;
    g_bp.recent_decal_lists[idx].list = list;
    g_bp.recent_decal_lists[idx].created_ms = now_ms;
    g_bp.recent_decal_list_cursor = (idx + 1u) % kMaxRecentDecalLists;
}

bool is_recent_decal_list(std::uintptr_t list, uint64_t now_ms, uint64_t window_ms) noexcept {
    if (!is_canon_ptr(list)) return false;
    std::lock_guard<std::mutex> lk(g_bp.decal_list_track_mutex);
    for (const auto& e : g_bp.recent_decal_lists) {
        if (e.list == list && e.created_ms != 0ULL &&
            now_ms >= e.created_ms && (now_ms - e.created_ms) <= window_ms) {
            return true;
        }
    }
    return false;
}

bool seh_read_desc692_uid_and_mi(std::uintptr_t desc_78, uint32_t& out_uid,
                                 char (&out_mi)[192]) noexcept {
    out_uid = 0u;
    out_mi[0] = '\0';
    if (!is_canon_ptr(desc_78)) return false;
    __try {
        out_uid = *reinterpret_cast<const uint32_t*>(desc_78 + 0x30u);
        const auto hdr = *reinterpret_cast<const std::uintptr_t*>(desc_78 + 0x28u);
        if (is_canon_ptr(hdr)) {
            const auto cstr = *reinterpret_cast<const std::uintptr_t*>(hdr + 0x00u);
            if (is_canon_ptr(cstr)) {
                const char* src = reinterpret_cast<const char*>(cstr);
                std::size_t i = 0;
                while (i + 1u < sizeof(out_mi) && src[i] != '\0') {
                    out_mi[i] = src[i];
                    ++i;
                }
                out_mi[i] = '\0';
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_uid = 0u;
        out_mi[0] = '\0';
        return false;
    }
}

bool seh_mark_desc692_fading(std::uintptr_t desc_78) noexcept {
    if (!is_canon_ptr(desc_78)) return false;
    __try {
        *reinterpret_cast<uint8_t*>(desc_78 + 0x51u) = 1u;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_is_player_spatter_elem694(std::uintptr_t elem) noexcept;

bool seh_expire_player_fading_decals(std::uintptr_t list) noexcept {
    if (!is_canon_ptr(list)) return false;
    __try {
        const uint32_t count = *reinterpret_cast<const uint32_t*>(list + 0x20u);
        if (count == 0u || count > 256u) return false;
        const auto arr = *reinterpret_cast<const std::uintptr_t*>(list + 0x18u);
        if (!is_canon_ptr(arr)) return false;
        const uint32_t n = (count < 64u) ? count : 64u;
        bool any = false;
        for (uint32_t i = 0; i < n; ++i) {
            const auto elem = *reinterpret_cast<const std::uintptr_t*>(arr + static_cast<std::uintptr_t>(i) * 8u);
            if (!seh_is_player_spatter_elem694(elem)) continue;
            *reinterpret_cast<float*>(elem + 0xBCu) = 999999.0f;
            *reinterpret_cast<float*>(elem + 0xC0u) = 999999.0f;
            any = true;
        }
        return any;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t seh_refresh_streaming_active_decals(std::uintptr_t list, std::uintptr_t owner_actor,
                                             UpdateMaterialFadeFn orig_fade) noexcept {
    if (!is_canon_ptr(list) || !is_canon_ptr(owner_actor) || !orig_fade) return 0u;
    uint32_t refreshed = 0u;
    __try {
        const uint32_t count = *reinterpret_cast<const uint32_t*>(list + 0x10u);
        if (count == 0u || count > 256u) return 0u;
        const auto arr = *reinterpret_cast<const std::uintptr_t*>(list + 0x08u);
        if (!is_canon_ptr(arr)) return 0u;
        const uint32_t n = (count < 64u) ? count : 64u;
        for (uint32_t i = 0; i < n; ++i) {
            const auto elem = *reinterpret_cast<const std::uintptr_t*>(arr + static_cast<std::uintptr_t>(i) * 8u);
            if (!is_canon_ptr(elem)) continue;
            // Active buff decals have flag_50 (+0x90) != 0 and skip UpdateFade in vanilla 693.
            // Guard life80 > 0 && life88 > 0 to avoid 0/0 NaN in UpdateMaterialFade (0x5B5832).
            if (*reinterpret_cast<const uint8_t*>(elem + 0x90u) == 0u) continue;
            const uint64_t life80 = *reinterpret_cast<const uint64_t*>(elem + 0x80u);
            const uint64_t life88 = *reinterpret_cast<const uint64_t*>(elem + 0x88u);
            if (life80 == 0ULL || life88 == 0ULL) continue;
            orig_fade(0u, owner_actor, elem, 0u);
            ++refreshed;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return refreshed;
}

bool seh_is_blood_decal_streaming_incomplete(std::uintptr_t out_gpu_inst) noexcept {
    if (!is_canon_ptr(out_gpu_inst)) return false;
    __try {
        const uint32_t flags58 = *reinterpret_cast<const uint32_t*>(out_gpu_inst + 0x58u);
        return ((flags58 & 0x80u) != 0u) && ((flags58 & 0x1Fu) == 0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void resolve_multi_hit_blood_addr_locked() noexcept {
    if (g_bp.addr_multi_hit_blood_count != 0u) return;
    if (cdal_build_supports(cdal::ids::SkinnedDecal::MultiHitBloodCount, 0)) {
        g_bp.addr_multi_hit_blood_count = cdal_address(cdal::ids::SkinnedDecal::MultiHitBloodCount);
    }
    if (g_bp.addr_multi_hit_blood_count != 0u && !g_bp.orig_multi_hit_blood_saved) {
        uint8_t cur = 3u;
        if (seh_read_u8(g_bp.addr_multi_hit_blood_count, cur)) {
            g_bp.orig_multi_hit_blood_count = (cur >= 1u && cur <= 16u) ? cur : 3u;
            g_bp.orig_multi_hit_blood_saved = true;
        }
    }
}

void restore_multi_hit_blood_count_locked() noexcept {
    if (g_bp.addr_multi_hit_blood_count && g_bp.orig_multi_hit_blood_saved && g_bp.dirty_multi_hit_blood) {
        (void)seh_write_u8(g_bp.addr_multi_hit_blood_count, g_bp.orig_multi_hit_blood_count);
        g_bp.dirty_multi_hit_blood = false;
    }
}

void sync_multi_hit_blood_count_locked() noexcept {
    // ID 6281 controls all actors. Retain the requested count and resume it when both filters clear.
    if (body_blood_filter() != BloodOwner::unknown) {
        restore_multi_hit_blood_count_locked();
        return;
    }
    resolve_multi_hit_blood_addr_locked();
    if (!g_bp.addr_multi_hit_blood_count || !g_bp.orig_multi_hit_blood_saved) return;
    const int32_t count = g_bp.multi_hit_blood_count.load(std::memory_order_acquire);
    const uint8_t desired = static_cast<uint8_t>(std::clamp(count, 1, 5));
    if (seh_write_u8(g_bp.addr_multi_hit_blood_count, desired)) {
        g_bp.dirty_multi_hit_blood = (desired != g_bp.orig_multi_hit_blood_count);
    }
}

void seh_sync_decal_list_caps(std::uintptr_t list, bool capture_orig, bool matches) noexcept {
    if (!is_canon_ptr(list)) return;
    __try {
        int32_t* cap_p = reinterpret_cast<int32_t*>(list + 0x00u);
        int32_t* thr_p = reinterpret_cast<int32_t*>(list + 0x04u);
        const int32_t cur_cap = *cap_p;
        const int32_t cur_thr = *thr_p;
        if (capture_orig && !g_bp.orig_decal_caps_saved.load(std::memory_order_acquire)) {
            if (cur_cap >= 1 && cur_cap <= 64 && cur_thr >= 0 && cur_thr <= 64) {
                g_bp.orig_decal_cap.store(cur_cap, std::memory_order_release);
                g_bp.orig_decal_thresh.store(cur_thr, std::memory_order_release);
                g_bp.orig_decal_caps_saved.store(true, std::memory_order_release);
            }
        }
        int32_t target_cap = 6, target_thresh = 4;
        desired_body_decal_caps(matches, target_cap, target_thresh);
        if (cur_cap != target_cap) *cap_p = target_cap;
        if (cur_thr != target_thresh) *thr_p = target_thresh;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

struct SavedDecalDesc692 {
    bool active = false;
    bool scaled_life = false;
    bool scaled_xyz = false;
    uint64_t val40 = 0;
    uint64_t val48 = 0;
    float scale_xyz[3] = {1.0f, 1.0f, 1.0f};
};

bool seh_scale_decal_desc692(std::uintptr_t desc, float stain_scale, float wetness_scale,
                             float body_scale, SavedDecalDesc692& saved) noexcept {
    saved = SavedDecalDesc692{};
    const bool scale_stain = std::fabs(stain_scale - 1.0f) > 1e-4f;
    const bool scale_wet = std::fabs(wetness_scale - 1.0f) > 1e-4f;
    const bool scale_size = std::fabs(body_scale - 1.0f) > 1e-4f;
    if (!is_canon_ptr(desc) || (!scale_stain && !scale_wet && !scale_size)) return false;
    __try {
        if (scale_stain || scale_wet) {
            const auto v40 = *reinterpret_cast<const uint64_t*>(desc + 0x40u);
            const auto v48 = *reinterpret_cast<const uint64_t*>(desc + 0x48u);
            saved.val40 = v40;
            saved.val48 = v48;
            auto scale_ms = [](uint64_t ms, float sc) -> uint64_t {
                if (ms == 0u || ms > 86400000ULL) return ms;
                const double scaled = std::clamp(static_cast<double>(ms) * static_cast<double>(sc),
                                                 100.0, 86400000.0);
                return static_cast<uint64_t>(std::llround(scaled));
            };
            if (scale_stain && v40 != 0u) *reinterpret_cast<uint64_t*>(desc + 0x40u) = scale_ms(v40, stain_scale);
            if (scale_wet && v48 != 0u) *reinterpret_cast<uint64_t*>(desc + 0x48u) = scale_ms(v48, wetness_scale);
            saved.scaled_life = true;
        }
        if (scale_size) {
            auto* s = reinterpret_cast<float*>(desc + 0x00u);
            const float sx = s[0];
            const float sy = s[1];
            const float sz = s[2];
            if (std::isfinite(sx) && std::isfinite(sy) && std::isfinite(sz) &&
                sx > 1e-4f && sx < 100.0f && sy > 1e-4f && sy < 100.0f && sz > 1e-4f && sz < 100.0f) {
                const float bs = std::clamp(body_scale, 0.25f, 3.0f);
                saved.scale_xyz[0] = sx;
                saved.scale_xyz[1] = sy;
                saved.scale_xyz[2] = sz;
                s[0] = std::clamp(sx * bs, 0.01f, 20.0f);
                s[1] = std::clamp(sy * bs, 0.01f, 20.0f);
                s[2] = std::clamp(sz * bs, 0.01f, 20.0f);
                saved.scaled_xyz = true;
            }
        }
        saved.active = saved.scaled_life || saved.scaled_xyz;
        return saved.active;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        saved = SavedDecalDesc692{};
        return false;
    }
}

void seh_restore_decal_desc692(std::uintptr_t desc, const SavedDecalDesc692& saved) noexcept {
    if (!saved.active || !is_canon_ptr(desc)) return;
    __try {
        if (saved.scaled_life) {
            *reinterpret_cast<uint64_t*>(desc + 0x40u) = saved.val40;
            *reinterpret_cast<uint64_t*>(desc + 0x48u) = saved.val48;
        }
        if (saved.scaled_xyz) {
            auto* s = reinterpret_cast<float*>(desc + 0x00u);
            s[0] = saved.scale_xyz[0];
            s[1] = saved.scale_xyz[1];
            s[2] = saved.scale_xyz[2];
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

uint32_t seh_decal_uid6275(std::uintptr_t decal_elem) noexcept {
    if (!is_canon_ptr(decal_elem)) return 0u;
    __try {
        // SkinnedDecalData + 0x50 holds uid copied from desc_78 + 0x30 at 0x031F1114.
        return *reinterpret_cast<const uint32_t*>(decal_elem + 0x50u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

void seh_zero_skinned_decal_emissive6265(std::uintptr_t decal_elem, std::uintptr_t out_gpu_inst) noexcept {
    if (!is_canon_ptr(out_gpu_inst)) return;
    __try {
        // PF-103: out_gpu_inst + 0x64 is packed _emissiveTintColor (RGB) + _emissiveIntensity (A),
        // and out_gpu_inst + 0x58 bit 4 (0x10) is the _decalEmissiveTexture (slot 4) valid bit.
        *reinterpret_cast<uint32_t*>(out_gpu_inst + 0x64u) = 0u;
        auto* flags58_p = reinterpret_cast<uint32_t*>(out_gpu_inst + 0x58u);
        *flags58_p = (*flags58_p) & ~0x10u;
        if (is_canon_ptr(decal_elem)) {
            const auto sub28 = *reinterpret_cast<const std::uintptr_t*>(decal_elem + 0x28u);
            if (is_canon_ptr(sub28)) {
                *reinterpret_cast<float*>(sub28 + 0x44u) = 0.0f;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool seh_is_player_spatter_elem694(std::uintptr_t elem) noexcept {
    if (!is_canon_ptr(elem)) return false;
    __try {
        // GameSkinnedDecalElement + 0x70 holds uid copied from desc_78 + 0x30 at 0x005B61D6.
        const uint32_t uid = *reinterpret_cast<const uint32_t*>(elem + 0x70u);
        return (uid >= 0x7A000000u && uid <= 0x7AFFFFFFu);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_tune_body_blood_gpu_instance(std::uintptr_t out_gpu_inst,
                                      float tint_r, float tint_g, float tint_b,
                                      float /*wet_gloss*/, float stain_op,
                                      float slope_sharp) noexcept {
    if (!is_canon_ptr(out_gpu_inst)) return false;
    __try {
        auto* flags58_p = reinterpret_cast<uint32_t*>(out_gpu_inst + 0x58u);
        uint32_t flags58 = *flags58_p;
        // Native blood classification flag (strstr(tex_path, "blood") at 0x31F08B5).
        // Non-blood skinned decals (mud, snow, tattoos, scars) are never modified.
        if ((flags58 & 0x80u) == 0u) return false;

        bool changed = false;
        if (stain_op >= 0.0f) {
            const uint32_t cur_op = (flags58 >> 24u) & 0xFFu;
            const uint32_t next_op = static_cast<uint32_t>(
                std::clamp<long long>(std::llround(static_cast<double>(cur_op) * static_cast<double>(stain_op)),
                                      0LL, 255LL));
            flags58 = (flags58 & 0x00FFFFFFu) | (next_op << 24u);
            changed = true;
        }
        if (slope_sharp >= 0.0f) {
            const uint32_t next_slope = static_cast<uint32_t>(
                std::clamp<long long>(std::llround(static_cast<double>(slope_sharp) * 255.0), 0LL, 255LL));
            flags58 = (flags58 & 0xFF00FFFFu) | (next_slope << 16u);
            changed = true;
        }
        if (changed) {
            *flags58_p = flags58;
        }

        if (tint_r >= 0.0f || tint_g >= 0.0f || tint_b >= 0.0f) {
            // Linear 0xAARRGGBB packed by 0x31EA9C0 (B=bits 0..7, G=8..15, R=16..23, A=24..31).
            auto* c60_p = reinterpret_cast<uint32_t*>(out_gpu_inst + 0x60u);
            const uint32_t c60 = *c60_p;
            const uint32_t a = (c60 >> 24u) & 0xFFu;
            uint32_t r = (c60 >> 16u) & 0xFFu;
            uint32_t g = (c60 >> 8u) & 0xFFu;
            uint32_t b = c60 & 0xFFu;
            if (tint_r >= 0.0f) {
                r = static_cast<uint32_t>(
                    std::clamp<long long>(std::llround(static_cast<double>(r) * static_cast<double>(tint_r)),
                                          0LL, 255LL));
            }
            if (tint_g >= 0.0f) {
                g = static_cast<uint32_t>(
                    std::clamp<long long>(std::llround(static_cast<double>(g) * static_cast<double>(tint_g)),
                                          0LL, 255LL));
            }
            if (tint_b >= 0.0f) {
                b = static_cast<uint32_t>(
                    std::clamp<long long>(std::llround(static_cast<double>(b) * static_cast<double>(tint_b)),
                                          0LL, 255LL));
            }
            *c60_p = (a << 24u) | (r << 16u) | (g << 8u) | b;
            changed = true;
        }

        // PF-103: Do NOT write body_wet_gloss into out_gpu_inst + 0x64. Reflection (0x031EE392,
        // 0x031EA612) proved +0x64 is _emissiveTintColor + _emissiveIntensity (not PBR wetness);
        // raising its alpha forces permanent neon-red emissive slash glow on characters.
        return changed;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct SavedFadeElem694 {
    bool active = false;
    float elapsed_bc = 0.0f;
    float elapsed_c0 = 0.0f;
};

bool seh_prepare_fade694(std::uintptr_t elem, float fade_scale, SavedFadeElem694& saved) noexcept {
    saved = SavedFadeElem694{};
    if (!is_canon_ptr(elem) || std::fabs(fade_scale - 1.0f) <= 1e-4f) return false;
    __try {
        const auto life80 = *reinterpret_cast<const uint64_t*>(elem + 0x80u);
        const float bc = *reinterpret_cast<const float*>(elem + 0xBCu);
        const float c0 = *reinterpret_cast<const float*>(elem + 0xC0u);
        if (!std::isfinite(bc) || !std::isfinite(c0)) return false;

        saved.elapsed_bc = bc;
        saved.elapsed_c0 = c0;

        // Remap stain fade elapsed time (elem + 0xBC) synchronized with 692 expiry; leave
        // elem + 0xC0 (_emissiveIntensity fade) untouched at vanilla speed so slow fade never
        // holds bright wound emissive glow.
        const float fs = std::clamp(fade_scale, 0.05f, 20.0f);
        auto remap_elapsed = [fs](float elapsed, uint64_t life_ms) -> float {
            if (elapsed <= 0.0f) return elapsed;
            if (life_ms > 0u && life_ms <= 86400000ULL) {
                const float life_sec = static_cast<float>(life_ms) / 1000.0f;
                if (life_sec > 1e-4f) {
                    const float u = std::clamp(elapsed / life_sec, 0.0f, 1.0f);
                    const float u_eff = std::pow(u, 1.0f / fs);
                    return u_eff * life_sec;
                }
            }
            return elapsed * fs;
        };

        *reinterpret_cast<float*>(elem + 0xBCu) = remap_elapsed(bc, life80);
        saved.active = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        saved = SavedFadeElem694{};
        return false;
    }
}

bool seh_prepare_zero_emissive694(std::uintptr_t elem, SavedFadeElem694& saved) noexcept {
    saved = SavedFadeElem694{};
    if (!is_canon_ptr(elem)) return false;
    __try {
        // PF-103: Force elapsed_c0 >= emissive_life_ms so ID 694 writes _emissiveIntensity = 0.0f
        // into [sub28 + 0x44] on every tick (even frame 0), keeping Kliff spatter strictly dark blood.
        saved.elapsed_bc = *reinterpret_cast<const float*>(elem + 0xBCu);
        saved.elapsed_c0 = *reinterpret_cast<const float*>(elem + 0xC0u);
        *reinterpret_cast<float*>(elem + 0xC0u) = 999999.0f;
        saved.active = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        saved = SavedFadeElem694{};
        return false;
    }
}

void seh_restore_fade694(std::uintptr_t elem, const SavedFadeElem694& saved) noexcept {
    if (!saved.active || !is_canon_ptr(elem)) return;
    __try {
        *reinterpret_cast<float*>(elem + 0xBCu) = saved.elapsed_bc;
        *reinterpret_cast<float*>(elem + 0xC0u) = saved.elapsed_c0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// --- Ground Blood, Weapon Blood & Splatter POD SEH helpers (IDs 6180, 6181, 695, 6279) ---
bool needs_effect_override() noexcept {
    const float splat_sc = g_bp.splatter_scale.load(std::memory_order_acquire) *
                           g_bp.splatter_hook_scale.load(std::memory_order_acquire);
    const float splat_lf = g_bp.splatter_lifetime_scale.load(std::memory_order_acquire);
    const float pool_sc = g_bp.pool_scale.load(std::memory_order_acquire);
    const float pool_lf = g_bp.pool_lifetime_scale.load(std::memory_order_acquire);
    const float drop_sc = g_bp.droplet_count_scale.load(std::memory_order_acquire);
    const float vel_sc = g_bp.spray_velocity_scale.load(std::memory_order_acquire);
    const float grav_sc = g_bp.gravity_scale.load(std::memory_order_acquire);
    const float sim_sc = g_bp.sim_speed_scale.load(std::memory_order_acquire);
    const float op_sc = g_bp.opacity_scale.load(std::memory_order_acquire);
    const bool all_surf = g_bp.decal_all_surfaces.load(std::memory_order_acquire);
    const bool crisp = g_bp.crisp_blood_decals.load(std::memory_order_acquire);
    const bool unlim = g_bp.unlimited_blood_pools.load(std::memory_order_acquire);
    const bool spawn_hit = g_bp.spawn_hit_blood_pools.load(std::memory_order_acquire);
    const bool corpse_bleed = g_bp.corpse_bleed_pools.load(std::memory_order_acquire);
    const bool art_spray = g_bp.arterial_spray_bursts.load(std::memory_order_acquire);
    const bool footprints = g_bp.bloody_footprints.load(std::memory_order_acquire);
    const bool has_tint = (g_bp.blood_tint_r.load(std::memory_order_acquire) >= 0.0f) ||
                          (g_bp.blood_tint_g.load(std::memory_order_acquire) >= 0.0f) ||
                          (g_bp.blood_tint_b.load(std::memory_order_acquire) >= 0.0f);
    return (std::fabs(splat_sc - 1.0f) > 1e-4f) ||
           (std::fabs(splat_lf - 1.0f) > 1e-4f) ||
           (std::fabs(pool_sc - 1.0f) > 1e-4f) ||
           (std::fabs(pool_lf - 1.0f) > 1e-4f) ||
           (std::fabs(drop_sc - 1.0f) > 1e-4f) ||
           (std::fabs(vel_sc - 1.0f) > 1e-4f) ||
           (std::fabs(grav_sc - 1.0f) > 1e-4f) ||
           (std::fabs(sim_sc - 1.0f) > 1e-4f) ||
           (std::fabs(op_sc - 1.0f) > 1e-4f) ||
           all_surf || crisp || unlim || spawn_hit || corpse_bleed || art_spray || footprints || has_tint;
}

thread_local BloodVfxCompTag t_blood_vfx_spawn_tag{};

void register_blood_vfx_comp_tag(const BloodVfxCompTag& tag) noexcept {
    if (!tag.comp || tag.kind == 0u) return;
    std::lock_guard<std::mutex> lk(g_bp.blood_vfx_tag_mutex);
    for (auto& e : g_bp.blood_vfx_comp_tags) {
        if (e.comp == tag.comp) {
            e = tag;
            return;
        }
    }
    const std::size_t idx = g_bp.blood_vfx_comp_tag_cursor % kMaxBloodVfxCompTags;
    g_bp.blood_vfx_comp_tags[idx] = tag;
    g_bp.blood_vfx_comp_tag_cursor = idx + 1u;
}

void unregister_blood_vfx_comp_tag(std::uintptr_t comp) noexcept {
    if (!comp) return;
    std::lock_guard<std::mutex> lk(g_bp.blood_vfx_tag_mutex);
    for (auto& e : g_bp.blood_vfx_comp_tags) {
        if (e.comp == comp) {
            e = BloodVfxCompTag{};
        }
    }
}

bool lookup_blood_vfx_comp_tag(std::uintptr_t comp, BloodVfxCompTag& out) noexcept {
    out = BloodVfxCompTag{};
    if (!comp) return false;
    std::lock_guard<std::mutex> lk(g_bp.blood_vfx_tag_mutex);
    for (const auto& e : g_bp.blood_vfx_comp_tags) {
        if (e.comp == comp && e.kind != 0u) {
            out = e;
            return true;
        }
    }
    return false;
}

bool needs_weapon_blood_override() noexcept {
    const float w_life = g_bp.weapon_blood_lifetime_scale.load(std::memory_order_acquire);
    const float w_op = g_bp.weapon_blood_opacity_scale.load(std::memory_order_acquire);
    const bool has_tint = (g_bp.blood_tint_r.load(std::memory_order_acquire) >= 0.0f) ||
                          (g_bp.blood_tint_g.load(std::memory_order_acquire) >= 0.0f) ||
                          (g_bp.blood_tint_b.load(std::memory_order_acquire) >= 0.0f);
    return (std::fabs(w_life - 1.0f) > 1e-4f) ||
           (std::fabs(w_op - 1.0f) > 1e-4f) ||
           has_tint;
}

bool contains_ci(const char* haystack, const char* needle) noexcept {
    if (!haystack || !needle || !needle[0]) return false;
    const std::size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        std::size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               std::tolower(static_cast<unsigned char>(p[i])) ==
               std::tolower(static_cast<unsigned char>(needle[i]))) {
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

bool is_weapon_blood_effect_path(const char* path) noexcept {
    if (!path || !path[0]) return false;
    if (contains_ci(path, "_off") || contains_ci(path, "trail")) return false;
    return contains_ci(path, "fx_weapondecal_") || contains_ci(path, "weapon_blood");
}

bool is_blood_effect_path(const char* path) noexcept {
    if (!path || !path[0]) return false;
    if (!contains_ci(path, "_blood_") || contains_ci(path, "_off")) return false;
    // Allow fx_blood_swordlong_a / fx_blood_decal_swordlong_a (primary sword combat blood);
    // weapon blade decals use fx_weapondecal_* / weapon_blood and are routed separately.
    if (contains_ci(path, "fx_weapondecal_") || contains_ci(path, "weapon_blood") ||
        contains_ci(path, "trail") || contains_ci(path, "equip") ||
        contains_ci(path, "_wp_")) {
        return false;
    }
    return true;
}

void capture_blood_mi_name(const char* name) noexcept {
    if (!name || !name[0]) return;
    // PF-103: Restrict Kliff spatter materials strictly to standard crimson blood decals
    // (skinneddecal_blood_001a..006a, skinneddecal_blood_007); reject special/elemental/emissive
    // or non-standard blood materials (yellow, rapier, bridge, titan, finish, emissive, fire, etc.).
    if (!contains_ci(name, "skinneddecal_blood_00")) return;
    if (contains_ci(name, "yellow") || contains_ci(name, "rapier") ||
        contains_ci(name, "bridge") || contains_ci(name, "titan") ||
        contains_ci(name, "finish") || contains_ci(name, "emissive") ||
        contains_ci(name, "fire") || contains_ci(name, "ice") ||
        contains_ci(name, "electric") || contains_ci(name, "bismuth")) {
        return;
    }
    if (g_bp.captured_blood_mi_count.load(std::memory_order_acquire) >= kMaxCapturedBloodMi) return;
    const std::size_t len = std::strlen(name);
    if (len == 0u || len >= sizeof(StaticImmortalPaString::buf)) return;
    std::lock_guard<std::mutex> lk(g_bp.captured_mi_mutex);
    const uint32_t cur = g_bp.captured_blood_mi_count.load(std::memory_order_relaxed);
    if (cur >= kMaxCapturedBloodMi) return;
    for (uint32_t i = 0; i < cur; ++i) {
        if (equals_ci_cstr(g_bp.captured_blood_mi[i].buf, name)) return;
    }
    auto& slot = g_bp.captured_blood_mi[cur];
    std::memcpy(slot.buf, name, len + 1u);
    slot.hdr.data = slot.buf;
    slot.hdr.length = static_cast<uint32_t>(len);
    slot.hdr.capacity = 0xFFFFFFFFu;
    slot.hdr.refcount = -1;  // immortal PaStringHeader: test eax,eax; js skip
    g_bp.captured_blood_mi_count.store(cur + 1u, std::memory_order_release);
}

bool seh_copy_effect_path_from_comp_d0(std::uintptr_t comp, char* out_buf, std::size_t cap) noexcept {
    if (out_buf && cap > 0u) out_buf[0] = '\0';
    if (!is_canon_ptr(comp) || !out_buf || cap < 2u) return false;
    __try {
        const auto str_hdr = *reinterpret_cast<const std::uintptr_t*>(comp + 0xD0u);
        if (!is_canon_ptr(str_hdr)) return false;
        const auto cstr_addr = *reinterpret_cast<const std::uintptr_t*>(str_hdr);
        if (!is_canon_ptr(cstr_addr)) return false;
        const char* src = reinterpret_cast<const char*>(cstr_addr);
        std::size_t i = 0;
        while (i + 1u < cap && src[i] != '\0') {
            out_buf[i] = src[i];
            ++i;
        }
        out_buf[i] = '\0';
        return i > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        return false;
    }
}

bool seh_copy_effect_path_from_comp(std::uintptr_t comp, char* out_buf, std::size_t cap,
                                    std::uintptr_t* out_param) noexcept {
    if (out_buf && cap > 0u) out_buf[0] = '\0';
    if (out_param) *out_param = 0;
    if (!is_canon_ptr(comp) || !out_buf || cap < 2u) return false;
    __try {
        const auto param = *reinterpret_cast<const std::uintptr_t*>(comp + 0x240u);
        if (!is_canon_ptr(param)) return false;
        if (out_param) *out_param = param;
        const auto str_node = *reinterpret_cast<const std::uintptr_t*>(param + 0x28u);
        if (!is_canon_ptr(str_node)) return false;
        const auto cstr_addr = *reinterpret_cast<const std::uintptr_t*>(str_node);
        if (!is_canon_ptr(cstr_addr)) return false;
        const char* src = reinterpret_cast<const char*>(cstr_addr);
        std::size_t i = 0;
        while (i + 1u < cap && src[i] != '\0') {
            out_buf[i] = src[i];
            ++i;
        }
        out_buf[i] = '\0';
        return i > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        if (out_param) *out_param = 0;
        return false;
    }
}

bool seh_param_has_wildcard_entry(std::uintptr_t param) noexcept {
    if (!is_canon_ptr(param)) return false;
    __try {
        const uint32_t count = *reinterpret_cast<const uint32_t*>(param + 0xC8u);
        if (count == 0u || count > 256u) return false;
        const auto entries = *reinterpret_cast<const std::uintptr_t*>(param + 0xC0u);
        if (!is_canon_ptr(entries)) return false;
        for (uint32_t i = 0; i < count; ++i) {
            const auto node = *reinterpret_cast<const std::uintptr_t*>(entries + static_cast<std::uintptr_t>(i) * 0x18u);
            if (!is_canon_ptr(node)) continue;
            const auto s_addr = *reinterpret_cast<const std::uintptr_t*>(node);
            if (is_canon_ptr(s_addr) && *reinterpret_cast<const char*>(s_addr) == '\0') {
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seh_inject_wildcard_clone_trigger(ApplyEffectOverridesFn fn_695, std::uintptr_t param) noexcept {
    if (!fn_695 || !is_canon_ptr(param)) return;
    __try {
        alignas(16) uint8_t vp[0x94]{};
        // Matches defaultTemplate (1.0f, 1.0f): 0x1632FE0 diff-copies 0 fields,
        // preserving native min/max scale while guaranteeing per-emitter clone in 6181.
        // Do not set vp[0x90] |= 0x02 (Color) here: emitter color tinting runs
        // multiplicatively in seh_apply_cloned_emitter_overrides after emitter guards.
        vp[0x91] = 0x40u;
        *reinterpret_cast<float*>(vp + 0x80u) = 1.0f;
        *reinterpret_cast<float*>(vp + 0x84u) = 1.0f;
        fn_695(param, vp, "");
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void seh_enable_override_emitter_data(std::uintptr_t effect_comp) noexcept {
    if (!is_canon_ptr(effect_comp)) return;
    __try {
        // PF-107: EffectComponent::_useOverrideEmitterData (+0x118, setter 0x03410F90).
        // EffectComponent::OnPrepared (0x03418612..0x03418658) only clears static_mode
        // ([comp + 0x290]) on _canBeStaticEffect == 1 assets (such as fx_action_footprint_normal_a)
        // when override_count > 0 AND [comp + 0x118] != 0. Without this, CreateInstance routes to
        // StaticEffectManager::Add (0x0343F190) and skips EffectEmitterInstance::Init (ID 6181).
        *reinterpret_cast<uint8_t*>(effect_comp + 0x118u) = 1u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

struct ClonedEmitterOverrides {
    float pool_scale = 1.0f;
    float pool_life = 1.0f;
    float splat_scale = 1.0f;
    float splat_life = 1.0f;
    float droplet_count_scale = 1.0f;
    float spray_velocity_scale = 1.0f;
    float gravity_scale = 1.0f;
    float sim_speed_scale = 1.0f;
    float opacity_scale = 1.0f;
    bool decal_all_surfaces = false;
    bool crisp_blood_decals = false;
    bool from_blood_vfx_pool = false;
    bool is_arterial_spray_spawn = false;
    bool is_footprint_spawn = false;
    bool is_wall_decal = false;
    float target_max_diam = 0.0f;
    float asset_native_xz = 1.0f;
    float spawn_scale_mult = 1.0f;
    float spawn_opacity_mult = 1.0f;
    float fp_step_frac = 0.0f;
    float min_pool_life_sec = 0.0f;
    float tint_r = -1.0f;
    float tint_g = -1.0f;
    float tint_b = -1.0f;
};

bool seh_apply_cloned_emitter_overrides(std::uintptr_t emitter_inst, std::uintptr_t orig_template,
                                        float* total_duration_ptr, float* max_life_ptr,
                                        const ClonedEmitterOverrides& ov,
                                        bool& out_is_decal, bool& out_life_extended,
                                        bool& out_fp_converted, bool& out_grass_bucket_rebuilt) noexcept {
    out_is_decal = false;
    out_life_extended = false;
    out_fp_converted = false;
    out_grass_bucket_rebuilt = false;
    if (!is_canon_ptr(emitter_inst)) return false;
    __try {
        const auto slot40 = *reinterpret_cast<const std::uintptr_t*>(emitter_inst + 0x40u);
        // Hard safety guard: never mutate if still pointing at the shared asset template.
        if (!is_canon_ptr(slot40) || slot40 == orig_template + 0x28u) return false;
        const std::uintptr_t clone = slot40 - 0x28u;
        const uint8_t spawn_vol = *reinterpret_cast<const uint8_t*>(clone + 0x16Au);
        const uint32_t gpu_render_flags = *reinterpret_cast<const uint32_t*>(clone + 0x320u);
        const uint32_t orig_decal_flags = *reinterpret_cast<const uint32_t*>(clone + 0x324u);
        const uint32_t particle_render_flags = *reinterpret_cast<const uint32_t*>(clone + 0x328u);
        const uint8_t render_group = *reinterpret_cast<const uint8_t*>(clone + 0x32Cu);
        const uint8_t geom = *reinterpret_cast<const uint8_t*>(clone + 0x32Du);
        const uint8_t blend_mode = *reinterpret_cast<const uint8_t*>(clone + 0x33Cu);

        // Skip non-rendering / light-only emitters (e.g. light_001a).
        if (gpu_render_flags == 0u && particle_render_flags == 0u) {
            return false;
        }

        // _enableAttachParticleToParent (uint8_t, +0x10B, reflection getter 0x03362620) lives on
        // EmitterVariationData ([emitter_inst + 0x30]); ev + 0x90 is float _trackingRotationSpeed.
        // Do not reject ev+0x7F or ev+0x92: real directional ground decals and sprays use tracking.
        const auto ev = *reinterpret_cast<const std::uintptr_t*>(emitter_inst + 0x30u);
        const uint8_t ev_attach_parent = is_canon_ptr(ev)
            ? *reinterpret_cast<const uint8_t*>(ev + 0x10Bu)
            : 0u;

        // Skip parent-attached, owner/viewport-spawned, and post-process (2=RENDER_AFTER_POST_PROCESS)
        // emitters. Never test clone+0x432 (_overrideVolumeRendering): it defaults to 1 in ctor 0x0F990185.
        const bool is_attached_or_viewport =
            (ev_attach_parent != 0u) || (spawn_vol == 6u) || (spawn_vol == 9u) || (render_group == 2u);
        // Skip moving smoke/mist/cloud (0x20000 ENABLE_CUSTOM_DEPTH_TEST | 0x40000 DISABLE_DEPTH_TEST),
        // froxel volumetric (0x10000 on +0x320), and fluid2d/metaball (0x0108 on +0x328).
        // Never mask 0x108 on +0x320: bit 3 (0x08) IS IS_BLOOD_PARTICLE and bit 8 (0x100) IS IS_THIN_PARTICLE.
        const bool is_smoke_or_volumetric =
            ((gpu_render_flags & 0x00070000u) != 0u) ||
            ((particle_render_flags & 0x0108u) != 0u);
        if (is_attached_or_viewport || is_smoke_or_volumetric) {
            return false;
        }

        constexpr uint32_t kDecalGroundMask = 0x00Fu;       // OBJECT|GRASS|TREE|TERRAIN
        constexpr uint32_t kDecalParticleBit = 0x200u;      // PARTICLE
        const bool is_decal_geom = (geom == 3u || geom == 5u || geom == 7u);
        // Real ground blood pools (0x012F, 0x002F), directional ground decals (0x003F, which
        // also sets CHARACTER bit 0x10), and flat human footprints (fx_action_footprint_normal_a__human_*,
        // 0x0109) all have geom==3, (flags & 0x0F)!=0, (flags & 0x200)==0, and blend_mode==3 (OPAQUE).
        const bool is_ground_decal =
            (geom == 3u) && ((orig_decal_flags & kDecalGroundMask) != 0u) &&
            ((orig_decal_flags & kDecalParticleBit) == 0u) &&
            (blend_mode == 3u);
        if (is_decal_geom && !is_ground_decal) {
            return false;
        }
        out_is_decal = is_ground_decal;

        if (ov.is_footprint_spawn) {
            // PF-107: fx_action_footprint_normal_a__human_left/right Emitter 0 ships with
            // _emitterSpawnType = 2 (SpawnByEvent, clone+0x19C). Convert post-orig on the
            // per-instance clone to finite single-shot SpawnByTime (0) so exactly 1 flat, matte
            // bootprint emits on tick 0 (0x0342E2B0: last_spawn_time <= 0 -> immediate spawn)
            // and stops cleanly after _spawnableTime (0.25s, safe against hitch frames) without
            // stacking overlapping decals.
            // Verified layout: +0x19C uint8 _emitterSpawnType, +0x1A0 int32 _loopCount,
            // +0x1A4 float _spawnTime, +0x1A8 uint8 _delayFirstLoopOnly (never overwrite as float),
            // +0x1AC/+0x1B0 float _spawnDelayMin/Max, +0x1B4/+0x1B8 float _spawnTermMin/Max,
            // +0x1C0/+0x1C4 int32 _spawnCountMin/Max, +0x1E1 uint8 _infinityLoop,
            // +0x1F4 float _spawnableTime, +0x1F8 int32 _maxParticleCount.
            if (*reinterpret_cast<const uint8_t*>(clone + 0x19Cu) == 2u) {
                *reinterpret_cast<uint8_t*>(clone + 0x19Cu) = 0u;
                *reinterpret_cast<int32_t*>(clone + 0x1A0u) = 1;
                *reinterpret_cast<float*>(clone + 0x1A4u) = 0.25f;
                *reinterpret_cast<float*>(clone + 0x1ACu) = 0.0f;
                *reinterpret_cast<float*>(clone + 0x1B0u) = 0.0f;
                *reinterpret_cast<float*>(clone + 0x1B4u) = 0.25f;
                *reinterpret_cast<float*>(clone + 0x1B8u) = 0.25f;
                *reinterpret_cast<int32_t*>(clone + 0x1C0u) = 1;
                *reinterpret_cast<int32_t*>(clone + 0x1C4u) = 1;
                *reinterpret_cast<uint8_t*>(clone + 0x1E1u) = 0u;
                *reinterpret_cast<float*>(clone + 0x1F4u) = 0.25f;
                *reinterpret_cast<int32_t*>(clone + 0x1F8u) = 1;
                // Update cached emitter spawn expiry timer copied at 0x0342CB14..0x0342CB38
                // (native 0.01667f expires immediately on hitch frames).
                *reinterpret_cast<float*>(emitter_inst + 0x74u) = 0.25f;
                *reinterpret_cast<uint8_t*>(emitter_inst + 0x60u) &= ~0x40u;
                *reinterpret_cast<uint8_t*>(emitter_inst + 0x61u) &= ~0x02u;
                // Keep event queue pointer [emitter_inst + 0xC0] intact (never null/leak),
                // and set queue + 0x10 = 1 so the 0x034314B4 hitch-frame guard never drops emission.
                const auto ev_queue = *reinterpret_cast<const std::uintptr_t*>(emitter_inst + 0xC0u);
                if (is_canon_ptr(ev_queue)) {
                    *reinterpret_cast<uint32_t*>(ev_queue + 0x10u) = 1u;
                }
                // Match EffectEmitterInstance::Init SpawnByTime state ([inst + 0x20] & 0x40 -> 1, else 0)
                // and clear EffectInstance + 0x23 bit 0x10 ("all emitters SpawnByEvent", latched at
                // 0x0355ED05..0x0355ED30) so EffectInstance::Update ticks this emitter normally.
                const auto inst = *reinterpret_cast<const std::uintptr_t*>(emitter_inst + 0x00u);
                const bool is_batched = is_canon_ptr(inst) &&
                    ((*reinterpret_cast<const uint8_t*>(inst + 0x20u) & 0x40u) != 0u);
                *reinterpret_cast<uint32_t*>(emitter_inst + 0x144u) = is_batched ? 1u : 0u;
                if (is_canon_ptr(inst)) {
                    *reinterpret_cast<uint8_t*>(inst + 0x23u) &= ~0x10u;
                }
                out_fp_converted = true;
            }
        }

        const float scale_mult = is_ground_decal ? ov.pool_scale : ov.splat_scale;
        const float life_mult = is_ground_decal ? ov.pool_life : ov.splat_life;

        if (ov.from_blood_vfx_pool) {
            if (is_ground_decal && ov.target_max_diam > 0.0f) {
                // Directly normalize clone horizontal XZ (+0x2CC/+0x2D4/+0x2D8/+0x2E0) to exact
                // target world meters so GPU decals obey sizing deterministically (zero double-scaling
                // and independent of ID 3386 SceneObject local scale).
                const float raw_rmin = *reinterpret_cast<const float*>(clone + 0x2E4u);
                const float raw_rmax = *reinterpret_cast<const float*>(clone + 0x2E8u);
                const float rmin = (std::isfinite(raw_rmin) && raw_rmin > 1e-3f && raw_rmin <= 100.0f) ? raw_rmin : 1.0f;
                const float rmax = (std::isfinite(raw_rmax) && raw_rmax > 1e-3f && raw_rmax <= 100.0f) ? raw_rmax : 1.0f;
                auto* min_x = reinterpret_cast<float*>(clone + 0x2CCu);
                auto* min_z = reinterpret_cast<float*>(clone + 0x2D4u);
                auto* max_x = reinterpret_cast<float*>(clone + 0x2D8u);
                auto* max_z = reinterpret_cast<float*>(clone + 0x2E0u);
                float eff_max_xz = 0.0f;
                auto acc_max = [&eff_max_xz](float v, float r) {
                    if (std::isfinite(v) && v > 0.0f && v <= 100.0f) {
                        const float e = v * r;
                        if (e > eff_max_xz) eff_max_xz = e;
                    }
                };
                acc_max(*min_x, rmin);
                acc_max(*min_z, rmin);
                acc_max(*max_x, rmax);
                acc_max(*max_z, rmax);
                if (eff_max_xz > 1e-3f) {
                    const float denom = (ov.is_footprint_spawn || ov.asset_native_xz <= 1.05f)
                        ? eff_max_xz
                        : (std::max)(ov.asset_native_xz, eff_max_xz);
                    float norm = ov.target_max_diam / denom;
                    if (!ov.is_footprint_spawn && ov.asset_native_xz > 1.05f &&
                        eff_max_xz < ov.asset_native_xz * 0.95f) {
                        // Prevent dense inner puddles on multi-emitter assets (e.g. decal1) from
                        // collapsing to tiny specks when normalized against a 3.0m outer ring.
                        const float min_sub_norm = (ov.target_max_diam * 0.48f) / eff_max_xz;
                        if (norm < min_sub_norm) norm = min_sub_norm;
                    }
                    norm = std::clamp(norm, 0.01f, 10.0f);
                    auto apply_norm = [norm](float* p) {
                        if (std::isfinite(*p) && *p > 0.0f && *p <= 100.0f) {
                            *p = std::clamp(*p * norm, 0.02f, 20.0f);
                        }
                    };
                    apply_norm(min_x);
                    apply_norm(min_z);
                    apply_norm(max_x);
                    apply_norm(max_z);
                }
            } else if (!is_ground_decal && std::fabs(ov.spawn_scale_mult - 1.0f) > 1e-4f) {
                auto* smin = reinterpret_cast<float*>(clone + 0x2E4u);
                auto* smax = reinterpret_cast<float*>(clone + 0x2E8u);
                if (std::isfinite(*smin) && *smin > 0.0f) {
                    *smin = std::clamp(*smin * ov.spawn_scale_mult, 0.05f, 20.0f);
                }
                if (std::isfinite(*smax) && *smax > 0.0f) {
                    *smax = std::clamp(*smax * ov.spawn_scale_mult, 0.05f, 20.0f);
                }
            }
        } else if (std::fabs(scale_mult - 1.0f) > 1e-4f) {
            if (is_ground_decal) {
                // Scale ONLY horizontal X (+0x2CC/+0x2D8) and Z (+0x2D4/+0x2E0) on ground/wall decals;
                // never multiply vertical projection depth Y via +0x2E4/+0x2E8 so boxes never pierce pillars.
                auto scale_axis = [scale_mult](float* p) {
                    if (std::isfinite(*p) && *p > 0.0f && *p <= 100.0f) {
                        *p = std::clamp(*p * scale_mult, 0.02f, 20.0f);
                    }
                };
                scale_axis(reinterpret_cast<float*>(clone + 0x2CCu));
                scale_axis(reinterpret_cast<float*>(clone + 0x2D4u));
                scale_axis(reinterpret_cast<float*>(clone + 0x2D8u));
                scale_axis(reinterpret_cast<float*>(clone + 0x2E0u));
            } else {
                auto* smin = reinterpret_cast<float*>(clone + 0x2E4u);
                auto* smax = reinterpret_cast<float*>(clone + 0x2E8u);
                if (std::isfinite(*smin) && *smin > 0.0f) {
                    *smin = std::clamp(*smin * scale_mult, 0.05f, 20.0f);
                }
                if (std::isfinite(*smax) && *smax > 0.0f) {
                    *smax = std::clamp(*smax * scale_mult, 0.05f, 20.0f);
                }
            }
        }
        if (ov.is_arterial_spray_spawn && !is_ground_decal) {
            // Keep BloodVfxPool arterial bursts crisp and compact (<= 0.35s emission, <= 0.85s droplet life)
            // so droplets arc out and drop under gravity without lingering suspended in empty air.
            auto* spawn_t = reinterpret_cast<float*>(clone + 0x1A4u);
            if (std::isfinite(*spawn_t) && *spawn_t > 0.35f) {
                *spawn_t = 0.35f;
            }
            auto* lmin = reinterpret_cast<float*>(clone + 0x1D8u);
            auto* lmax = reinterpret_cast<float*>(clone + 0x1DCu);
            if (std::isfinite(*lmin) && std::isfinite(*lmax) && *lmax > 0.0f) {
                const float eff_mult = std::clamp(life_mult, 0.1f, 1.25f);
                const float new_min = std::clamp(*lmin * eff_mult, 0.05f, 0.70f);
                const float new_max = std::clamp(*lmax * eff_mult, new_min, 0.85f);
                *lmin = new_min;
                *lmax = new_max;
            }
        } else if (is_ground_decal) {
            const bool need_min_pool_life = ov.from_blood_vfx_pool && (ov.min_pool_life_sec > 0.0f);
            if (std::fabs(life_mult - 1.0f) > 1e-4f || need_min_pool_life) {
                auto* lmin = reinterpret_cast<float*>(clone + 0x1D8u);
                auto* lmax = reinterpret_cast<float*>(clone + 0x1DCu);
                if (std::isfinite(*lmin) && std::isfinite(*lmax) && *lmax > 0.0f) {
                    const float orig_max = *lmax;
                    float new_min = std::clamp(*lmin * life_mult, 0.05f, 600.0f);
                    float new_max = std::clamp(*lmax * life_mult, new_min, 600.0f);
                    if (need_min_pool_life) {
                        new_min = (std::max)(new_min, ov.min_pool_life_sec);
                        new_max = (std::max)(new_max, ov.min_pool_life_sec);
                    }
                    *lmin = new_min;
                    *lmax = new_max;
                    const float spawn_time = *reinterpret_cast<const float*>(clone + 0x1A4u);
                    const float spawn_delay_min = *reinterpret_cast<const float*>(clone + 0x1ACu);
                    const float spawn_delay_max = *reinterpret_cast<const float*>(clone + 0x1B0u);
                    if (std::isfinite(spawn_time) && std::isfinite(spawn_delay_min) &&
                        std::isfinite(spawn_delay_max)) {
                        const float delay_span = (std::max)(0.0f, spawn_delay_max - spawn_delay_min);
                        const float needed = (std::max)(
                            delay_span + new_max,
                            (std::max)(0.0f, spawn_delay_max) + (std::max)(0.0f, spawn_time) + new_max);
                        if (std::isfinite(needed)) {
                            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(max_life_ptr)) &&
                                needed > *max_life_ptr) {
                                *max_life_ptr = needed;
                            }
                            // EffectEmitterInstance::Init (0x0342CB38) writes [emitter_inst+0x74] + xmm6
                            // to *r8 (total_duration_ptr), which feeds EffectInstance +0x168/+0x16C.
                            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(total_duration_ptr))) {
                                const float start_delay_74 = *reinterpret_cast<const float*>(emitter_inst + 0x74u);
                                const float total_needed =
                                    (std::isfinite(start_delay_74) ? (std::max)(0.0f, start_delay_74) : 0.0f) + needed;
                                if (std::isfinite(total_needed) && total_needed > *total_duration_ptr) {
                                    *total_duration_ptr = total_needed;
                                }
                            }
                        }
                    }
                    out_life_extended = (new_max > orig_max + 0.01f);
                }
            }
        } else if (std::fabs(life_mult - 1.0f) > 1e-4f) {
            // Non-decal vanilla airborne sprays: never extend _spawnTime (+0x1A4), and cap extended
            // droplet lifetime at <= 1.25s so sprays fall cleanly instead of hanging in mid-air.
            auto* lmin = reinterpret_cast<float*>(clone + 0x1D8u);
            auto* lmax = reinterpret_cast<float*>(clone + 0x1DCu);
            if (std::isfinite(*lmin) && std::isfinite(*lmax) && *lmax > 0.0f) {
                const float orig_max = *lmax;
                const float air_cap = (life_mult > 1.0f) ? (std::max)(orig_max, 1.25f) : 600.0f;
                const float new_min = std::clamp(*lmin * life_mult, 0.05f, air_cap);
                const float new_max = std::clamp(*lmax * life_mult, new_min, air_cap);
                *lmin = new_min;
                *lmax = new_max;
                if (new_max > orig_max + 0.01f) {
                    const float spawn_time = *reinterpret_cast<const float*>(clone + 0x1A4u);
                    const float spawn_delay_min = *reinterpret_cast<const float*>(clone + 0x1ACu);
                    const float spawn_delay_max = *reinterpret_cast<const float*>(clone + 0x1B0u);
                    if (std::isfinite(spawn_time) && std::isfinite(spawn_delay_min) &&
                        std::isfinite(spawn_delay_max)) {
                        const float delay_span = (std::max)(0.0f, spawn_delay_max - spawn_delay_min);
                        const float needed = (std::max)(
                            delay_span + new_max,
                            (std::max)(0.0f, spawn_delay_max) + (std::max)(0.0f, spawn_time) + new_max);
                        if (std::isfinite(needed)) {
                            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(max_life_ptr)) &&
                                needed > *max_life_ptr) {
                                *max_life_ptr = needed;
                            }
                            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(total_duration_ptr))) {
                                const float start_delay_74 = *reinterpret_cast<const float*>(emitter_inst + 0x74u);
                                const float total_needed =
                                    (std::isfinite(start_delay_74) ? (std::max)(0.0f, start_delay_74) : 0.0f) + needed;
                                if (std::isfinite(total_needed) && total_needed > *total_duration_ptr) {
                                    *total_duration_ptr = total_needed;
                                }
                            }
                        }
                    }
                    out_life_extended = true;
                }
            }
        }
        if (!ov.is_footprint_spawn && std::fabs(ov.droplet_count_scale - 1.0f) > 1e-4f) {
            auto* cmin = reinterpret_cast<int32_t*>(clone + 0x1C0u);
            auto* cmax = reinterpret_cast<int32_t*>(clone + 0x1C4u);
            auto* ccap = reinterpret_cast<int32_t*>(clone + 0x1F8u);
            const float dc = std::clamp(ov.droplet_count_scale, 0.05f, 20.0f);
            if (*cmin > 0 && *cmin <= 100000) {
                *cmin = std::clamp(static_cast<int32_t>(std::llround(static_cast<double>(*cmin) * dc)), 1, 4096);
            }
            if (*cmax > 0 && *cmax <= 100000) {
                const int32_t scaled_max = std::clamp(static_cast<int32_t>(std::llround(static_cast<double>(*cmax) * dc)),
                                                    std::max(1, *cmin), 4096);
                *cmax = scaled_max;
            }
            if (*ccap > 0 && *ccap <= 100000) {
                int32_t scaled_cap = std::clamp(static_cast<int32_t>(std::llround(static_cast<double>(*ccap) * dc)),
                                                1, 4096);
                if (*cmax > 0 && scaled_cap < *cmax) scaled_cap = *cmax;
                *ccap = scaled_cap;
            }
        }
        if (std::fabs(ov.spray_velocity_scale - 1.0f) > 1e-4f) {
            auto* vmin = reinterpret_cast<float*>(clone + 0x230u);
            auto* vmax = reinterpret_cast<float*>(clone + 0x234u);
            const float vs = std::clamp(ov.spray_velocity_scale, 0.0f, 20.0f);
            if (std::isfinite(*vmin) && std::isfinite(*vmax) && std::fabs(*vmax) <= 10000.0f) {
                *vmin = std::clamp(*vmin * vs, 0.0f, 500.0f);
                *vmax = std::clamp(*vmax * vs, *vmin, 500.0f);
            }
        }
        if (std::fabs(ov.gravity_scale - 1.0f) > 1e-4f) {
            auto* grav = reinterpret_cast<float*>(clone + 0x284u);
            if (std::isfinite(*grav) && std::fabs(*grav) <= 10000.0f) {
                *grav = std::clamp(*grav * std::clamp(ov.gravity_scale, -5.0f, 10.0f), -200.0f, 200.0f);
            }
        }
        if (std::fabs(ov.sim_speed_scale - 1.0f) > 1e-4f) {
            auto* sim = reinterpret_cast<float*>(clone + 0x228u);
            if (std::isfinite(*sim) && *sim > 0.0f && *sim <= 1000.0f) {
                *sim = std::clamp(*sim * std::clamp(ov.sim_speed_scale, 0.05f, 10.0f), 0.05f, 20.0f);
            }
        }
        const float eff_opacity_mult = std::clamp(ov.opacity_scale * ov.spawn_opacity_mult, 0.0f, 10.0f);
        if (ov.is_footprint_spawn) {
            // PF-107: Scale native _opacity (0.65 on normal_a Emitter 0) by the per-step
            // exponential + jitter weight and blood opacity_scale for a subtle damp print.
            auto* alpha = reinterpret_cast<float*>(clone + 0x360u);
            if (std::isfinite(*alpha) && *alpha >= 0.0f && *alpha <= 1000.0f) {
                const float base_a = (*alpha > 1e-4f) ? *alpha : 0.65f;
                *alpha = std::clamp(base_a * ov.spawn_opacity_mult * ov.opacity_scale, 0.0f, 20.0f);
            }
        } else if (std::fabs(eff_opacity_mult - 1.0f) > 1e-4f) {
            // Scale _opacity (+0x360) linearly; +0x364 (_baseColorOpacityScale) multiplies on top.
            auto* alpha = reinterpret_cast<float*>(clone + 0x360u);
            if (std::isfinite(*alpha) && *alpha >= 0.0f && *alpha <= 1000.0f) {
                *alpha = std::clamp(*alpha * eff_opacity_mult, 0.0f, 20.0f);
            }
        }
        if (is_ground_decal) {
            // Surface-specific vertical projection thickness (_scaleMin.y * rmin, _scaleMax.y * rmax):
            // - Floor/corpse/vanilla ground decals: [0.55m, 0.75m] (+-27.5..37.5 cm) reaches across
            //   25-35 deg open-world slopes and 15-35 cm grass canopy while keeping 0x40 OFF so
            //   90-degree walls still fade cleanly with zero barcode stripes.
            // - Footprints: [0.40m, 0.50m] for open-world grass & sloped hills.
            // - Wall splatters (|hit.ny| < 0.65): razor-thin [0.20m, 0.30m] so pillars/corners never bleed.
            const float raw_rmin = *reinterpret_cast<const float*>(clone + 0x2E4u);
            const float raw_rmax = *reinterpret_cast<const float*>(clone + 0x2E8u);
            const float rmin = (std::isfinite(raw_rmin) && raw_rmin > 1e-3f && raw_rmin <= 100.0f) ? raw_rmin : 1.0f;
            const float rmax = (std::isfinite(raw_rmax) && raw_rmax > 1e-3f && raw_rmax <= 100.0f) ? raw_rmax : 1.0f;
            float min_y_depth = 0.55f;
            float max_y_depth = 0.75f;
            if (ov.is_wall_decal) {
                min_y_depth = 0.20f;
                max_y_depth = 0.30f;
            } else if (ov.is_footprint_spawn) {
                min_y_depth = 0.40f;
                max_y_depth = 0.50f;
            }
            auto* min_y = reinterpret_cast<float*>(clone + 0x2D0u);
            auto* max_y = reinterpret_cast<float*>(clone + 0x2DCu);
            if (std::isfinite(*min_y) && *min_y >= 0.0f && *min_y <= 100.0f) {
                *min_y = std::clamp(*min_y * rmin, min_y_depth, max_y_depth) / rmin;
            }
            if (std::isfinite(*max_y) && *max_y >= 0.0f && *max_y <= 100.0f) {
                *max_y = std::clamp(*max_y * rmax, min_y_depth, max_y_depth) / rmax;
            }
            // Preserve native GPU normal-angle slope blending (NEVER set bit 0x40 DISABLE_SLOPE_BLEND)
            // so wall/floor decals fade cleanly across 90-degree corners with zero barcode stripes.
            uint32_t new_decal_flags = orig_decal_flags & ~0x040u;
            if (ov.is_footprint_spawn) {
                // PF-105: Native blood bootprint has 0x12F; keep 0x40 cleared and ensure
                // OBJECT|GRASS|TREE|TERRAIN|SNOW (0x02F) so bootprints project cleanly on grass/hills.
                new_decal_flags |= 0x02Fu;
            } else if (ov.from_blood_vfx_pool && !ov.is_wall_decal) {
                new_decal_flags |= 0x00Bu;  // OBJECT | GRASS | TERRAIN
            }
            if (ov.decal_all_surfaces) {
                new_decal_flags |= 0x02Fu;  // OBJECT | GRASS | TREE | TERRAIN | SNOW
            }
            *reinterpret_cast<uint32_t*>(clone + 0x324u) = new_decal_flags;
            // PF-105 / PF-107: EffectEmitterInstance::Init (0x0342C946..0x0342C9DB) latched
            // [emitter_inst+0x61] bit 0x20 == 0 iff (orig_decal_flags & 0x12) != 0 (GRASS|CHARACTER pass),
            // then called EffectEmitterInstance::InitRenderBucket (ID 6284) to intern [emitter_inst+0x224/+0x228].
            // Clear bit 0x20 and re-invoke InitRenderBucket(emitter_inst, 0) whenever overrides newly add
            // GRASS (0x02) or CHARACTER (0x10) so decals actually join the grass/terrain GPU bucket.
            if (((orig_decal_flags & 0x12u) == 0u) && ((new_decal_flags & 0x12u) != 0u)) {
                *reinterpret_cast<uint8_t*>(emitter_inst + 0x61u) &= ~0x20u;
                if (g_bp.fn_init_render_bucket_6284 != nullptr) {
                    g_bp.fn_init_render_bucket_6284(emitter_inst, 0u);
                    out_grass_bucket_rebuilt = true;
                }
            }
        }
        if (ov.crisp_blood_decals && is_ground_decal) {
            // Verified EmitterRenderData (+0x2F8) sub-object fields:
            // +0x3D0 (+0x2F8+0xD8) _shadingRate (uint16_t) = 0 (full rate, no VRS blur)
            // +0x42E (+0x2F8+0x136) _ignoreDecalVRS = 1
            *reinterpret_cast<uint16_t*>(clone + 0x3D0u) = 0u;
            *reinterpret_cast<uint8_t*>(clone + 0x42Eu) = 1u;
        }
        if (ov.is_footprint_spawn) {
            // PF-107: Tint pure-white normal_a Emitter 0 to deep dark oxblood crimson matching
            // blood pools, subtly darkening across steps, then apply any active blood_tint_r/g/b.
            const float u = std::clamp(ov.fp_step_frac, 0.0f, 1.0f);
            const float mr = (ov.tint_r >= 0.0f) ? std::clamp(ov.tint_r, 0.05f, 2.0f) : 1.0f;
            const float mg = (ov.tint_g >= 0.0f) ? std::clamp(ov.tint_g, 0.05f, 2.0f) : 1.0f;
            const float mb = (ov.tint_b >= 0.0f) ? std::clamp(ov.tint_b, 0.05f, 2.0f) : 1.0f;
            const float base_r = 0.095f + (0.042f - 0.095f) * u;
            auto* col = reinterpret_cast<float*>(clone + 0x348u);
            col[0] = std::clamp(base_r * mr, 0.0f, 4.0f);
            col[1] = std::clamp(0.0022f * mg, 0.0f, 4.0f);
            col[2] = std::clamp(0.0022f * mb, 0.0f, 4.0f);
        } else if (ov.tint_r >= 0.0f || ov.tint_g >= 0.0f || ov.tint_b >= 0.0f) {
            // Verified linear RGB _color at clone+0x348 (+0x2F8+0x50).
            // clone+0x354 is compile-time _brightness (already baked into _color at 0x033C1E11).
            const float mr = (ov.tint_r >= 0.0f) ? std::clamp(ov.tint_r, 0.05f, 2.0f) : 1.0f;
            const float mg = (ov.tint_g >= 0.0f) ? std::clamp(ov.tint_g, 0.05f, 2.0f) : 1.0f;
            const float mb = (ov.tint_b >= 0.0f) ? std::clamp(ov.tint_b, 0.05f, 2.0f) : 1.0f;
            auto* col = reinterpret_cast<float*>(clone + 0x348u);
            if (std::isfinite(col[0]) && std::isfinite(col[1]) && std::isfinite(col[2]) &&
                col[0] >= 0.0f && col[0] <= 100.0f &&
                col[1] >= 0.0f && col[1] <= 100.0f &&
                col[2] >= 0.0f && col[2] <= 100.0f) {
                float r = col[0] * mr;
                float g = col[1] * mg;
                float b = col[2] * mb;
                // Combat ground blood emitters (e.g. cdem_standard_blood_decal_center_01a) bake
                // near-black linear RGB (~0.0185); apply a sensible minimum linear crimson floor
                // so Dark Coagulated stays rich dark red on dark stone instead of crushing to black.
                if (is_ground_decal && col[0] > 1e-4f && col[0] < 0.05f) {
                    const float min_r = std::clamp(0.065f * mr, 0.035f, 0.25f);
                    if (r < min_r) {
                        const float boost = min_r / (std::max)(r, 1e-5f);
                        r = min_r;
                        g = (std::min)(g * boost, min_r * 0.28f);
                        b = (std::min)(b * boost, min_r * 0.28f);
                    }
                }
                col[0] = std::clamp(r, 0.0f, 4.0f);
                col[1] = std::clamp(g, 0.0f, 4.0f);
                col[2] = std::clamp(b, 0.0f, 4.0f);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_is_decal = false;
        out_life_extended = false;
        out_fp_converted = false;
        out_grass_bucket_rebuilt = false;
        return false;
    }
}

bool seh_apply_weapon_blood_overrides(std::uintptr_t emitter_inst, std::uintptr_t orig_template,
                                      float* total_duration_ptr, float* max_life_ptr,
                                      float life_scale, float opacity_scale,
                                      float tint_r, float tint_g, float tint_b,
                                      bool& out_life_extended) noexcept {
    out_life_extended = false;
    if (!is_canon_ptr(emitter_inst)) return false;
    __try {
        const auto slot40 = *reinterpret_cast<const std::uintptr_t*>(emitter_inst + 0x40u);
        if (!is_canon_ptr(slot40) || slot40 == orig_template + 0x28u) return false;
        const std::uintptr_t clone = slot40 - 0x28u;
        const uint32_t gpu_render_flags = *reinterpret_cast<const uint32_t*>(clone + 0x320u);
        const uint32_t orig_decal_flags = *reinterpret_cast<const uint32_t*>(clone + 0x324u);
        const uint32_t particle_render_flags = *reinterpret_cast<const uint32_t*>(clone + 0x328u);
        const uint8_t render_group = *reinterpret_cast<const uint8_t*>(clone + 0x32Cu);
        const uint8_t geom = *reinterpret_cast<const uint8_t*>(clone + 0x32Du);
        if (gpu_render_flags == 0u && particle_render_flags == 0u) return false;
        if (render_group == 2u) return false;
        if (((gpu_render_flags & 0x00070000u) != 0u) || ((particle_render_flags & 0x0108u) != 0u)) {
            return false;
        }
        // Allow parent-attached weapon blade decals (df 0x12F/0x130, bits 0x110) and weapon drips.
        if (geom == 3u && (orig_decal_flags & 0x110u) == 0u && (orig_decal_flags & 0x00Fu) == 0u) {
            return false;
        }
        // Never modify blade scale/projection box (+0x2CC..+0x2E8) so weapon decals fit the blade tightly.
        if (std::fabs(life_scale - 1.0f) > 1e-4f) {
            auto* lmin = reinterpret_cast<float*>(clone + 0x1D8u);
            auto* lmax = reinterpret_cast<float*>(clone + 0x1DCu);
            if (std::isfinite(*lmin) && std::isfinite(*lmax) && *lmax > 0.0f) {
                const float ls = std::clamp(life_scale, 0.5f, 10.0f);
                const float new_min = std::clamp(*lmin * ls, 0.05f, 600.0f);
                const float new_max = std::clamp(*lmax * ls, new_min, 600.0f);
                *lmin = new_min;
                *lmax = new_max;
                const float spawn_time = *reinterpret_cast<const float*>(clone + 0x1A4u);
                const float spawn_delay_min = *reinterpret_cast<const float*>(clone + 0x1ACu);
                const float spawn_delay_max = *reinterpret_cast<const float*>(clone + 0x1B0u);
                if (std::isfinite(spawn_time) && std::isfinite(spawn_delay_min) &&
                    std::isfinite(spawn_delay_max)) {
                    const float delay_span = (std::max)(0.0f, spawn_delay_max - spawn_delay_min);
                    const float needed = (std::max)(
                        delay_span + new_max,
                        (std::max)(0.0f, spawn_delay_max) + (std::max)(0.0f, spawn_time) + new_max);
                    if (std::isfinite(needed)) {
                        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(max_life_ptr)) &&
                            needed > *max_life_ptr) {
                            *max_life_ptr = needed;
                        }
                        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(total_duration_ptr))) {
                            const float start_delay_74 = *reinterpret_cast<const float*>(emitter_inst + 0x74u);
                            const float total_needed =
                                (std::isfinite(start_delay_74) ? (std::max)(0.0f, start_delay_74) : 0.0f) + needed;
                            if (std::isfinite(total_needed) && total_needed > *total_duration_ptr) {
                                *total_duration_ptr = total_needed;
                            }
                        }
                    }
                }
                out_life_extended = (ls > 1.0f);
            }
        }
        if (std::fabs(opacity_scale - 1.0f) > 1e-4f) {
            const float os = std::clamp(opacity_scale, 0.5f, 3.0f);
            auto* alpha = reinterpret_cast<float*>(clone + 0x360u);
            if (std::isfinite(*alpha) && *alpha >= 0.0f && *alpha <= 1000.0f) {
                *alpha = std::clamp(*alpha * os, 0.0f, 20.0f);
            }
        }
        if (tint_r >= 0.0f || tint_g >= 0.0f || tint_b >= 0.0f) {
            const float mr = (tint_r >= 0.0f) ? std::clamp(tint_r, 0.05f, 2.0f) : 1.0f;
            const float mg = (tint_g >= 0.0f) ? std::clamp(tint_g, 0.05f, 2.0f) : 1.0f;
            const float mb = (tint_b >= 0.0f) ? std::clamp(tint_b, 0.05f, 2.0f) : 1.0f;
            auto* col = reinterpret_cast<float*>(clone + 0x348u);
            if (std::isfinite(col[0]) && std::isfinite(col[1]) && std::isfinite(col[2]) &&
                col[0] >= 0.0f && col[0] <= 100.0f &&
                col[1] >= 0.0f && col[1] <= 100.0f &&
                col[2] >= 0.0f && col[2] <= 100.0f) {
                col[0] = std::clamp(col[0] * mr, 0.0f, 4.0f);
                col[1] = std::clamp(col[1] * mg, 0.0f, 4.0f);
                col[2] = std::clamp(col[2] * mb, 0.0f, 4.0f);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_life_extended = false;
        return false;
    }
}

void seh_guard_effect_instance_explicit_duration(std::uintptr_t inst, const float* total_duration_ptr) noexcept {
    if (!is_canon_ptr(inst) || !is_canon_ptr(reinterpret_cast<std::uintptr_t>(total_duration_ptr))) return;
    __try {
        const float target = *total_duration_ptr;
        if (!std::isfinite(target) || target <= 0.0f) return;
        auto* dur78 = reinterpret_cast<float*>(inst + 0x78u);
        const float cur = *dur78;
        if (std::isfinite(cur) && cur >= 0.0f && cur < target) {
            *dur78 = target;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

uint8_t __fastcall detour_try_create_decal(std::uintptr_t list, std::uintptr_t owner_comp,
                                           std::uintptr_t desc_78, std::uintptr_t out_byte) {
    const auto orig = g_bp.hook_decal_create.original();
    uint32_t desc_uid = 0u;
    char desc_mi[192]{};
    const bool have_desc_meta = seh_read_desc692_uid_and_mi(desc_78, desc_uid, desc_mi);
    const bool is_player_spatter = have_desc_meta && (desc_uid >= 0x7A000000u && desc_uid <= 0x7AFFFFFFu);
    if (is_player_spatter) {
        // Place injected player spatter decals into _fadingElements (+0x18) so native
        // SkinnedDecalList::Update smoothly fades and removes them after player_blood_duration_sec.
        (void)seh_mark_desc692_fading(desc_78);
    } else if (have_desc_meta && desc_mi[0] != '\0') {
        capture_blood_mi_name(desc_mi);
    }

    const auto filter = body_blood_filter();
    auto owner = is_player_spatter ? BloodOwner::player : BloodOwner::unknown;
    if (!is_player_spatter && (desc_uid || filter != BloodOwner::unknown)) {
        std::uintptr_t owner_actor = 0;
        if (is_canon_ptr(owner_comp) && seh_read_ptr(owner_comp + 0x08u, owner_actor)) {
            owner = body_blood_owner(owner_actor);
        }
        decal_owner_for_uid(desc_uid, true, owner);
    }
    const bool actor_matches = filter == BloodOwner::unknown || owner == filter;
    seh_sync_decal_list_caps(list, true, actor_matches);

    SavedDecalDesc692 saved{};
    if (actor_matches && !is_player_spatter) {
        const float eff_life = std::clamp(
            g_bp.decal_lifetime_scale.load(std::memory_order_acquire) *
            g_bp.decal_hook_scale.load(std::memory_order_acquire), 0.05f, 100.0f);
        const float eff_fade = std::clamp(
            g_bp.decal_fade_scale.load(std::memory_order_acquire), 0.05f, 20.0f);
        // Keep 693 expiry synchronized with decal_fade (lifetime / fade_scale).
        // PF-103: Leave desc_78 + 0x48 (emissive_fade_duration_ms, NOT wetness) untouched at 1.0x
        // so enemy combat wounds never keep glowing neon-red emissive cut outlines for minutes.
        const float stain_scale = std::clamp(eff_life / eff_fade, 0.05f, 200.0f);
        const float body_scale = std::clamp(g_bp.body_blood_scale.load(std::memory_order_acquire), 0.25f, 3.0f);
        (void)seh_scale_decal_desc692(desc_78, stain_scale, 1.0f, body_scale, saved);
    }
    const uint8_t ok = orig ? orig(list, owner_comp, desc_78, out_byte) : 0u;
    seh_restore_decal_desc692(desc_78, saved);
    if (ok != 0u) {
        record_recent_decal_list(list, steady_ms_now());
        g_bp.active_decals_observed.fetch_add(1u, std::memory_order_relaxed);
        g_bp.body_decals_created.fetch_add(1u, std::memory_order_relaxed);
    }
    return ok;
}

void __fastcall detour_update_decal_list(std::uintptr_t list, float dt,
                                         std::uintptr_t owner_actor, std::uintptr_t r9_unused,
                                         uint8_t flag) {
    if (g_bp.orig_decal_caps_saved.load(std::memory_order_acquire)) {
        const auto filter = body_blood_filter();
        seh_sync_decal_list_caps(list, false,
                                 filter == BloodOwner::unknown || body_blood_owner(owner_actor) == filter);
    }
    const uint64_t now_ms = steady_ms_now();
    const uint64_t clean_until = g_bp.clean_player_blood_until_ms.load(std::memory_order_acquire);
    if (clean_until != 0ULL && now_ms <= clean_until && is_canon_ptr(owner_actor)) {
        const uint32_t pkey = current_player_key();
        uint32_t owner_key = 0u;
        if (pkey != 0u && seh_read_actor_key(owner_actor, g_bp.actor_offs.off_ak, owner_key) &&
            owner_key == pkey) {
            (void)seh_expire_player_fading_decals(list);
        }
    }
    const auto orig = g_bp.hook_decal_update.original();
    if (orig) orig(list, dt, owner_actor, r9_unused, flag);

    // Fix SkinnedDecal async .dds streaming pop-in freeze: while streaming retry window is armed
    // for a recently created list, force controller->dirty = 1 via orig_fade_694 on active buff
    // elements (guarded by life80 > 0 && life88 > 0) so wounds appear immediately on hit.
    const uint64_t retry_until = g_bp.streaming_retry_until_ms.load(std::memory_order_acquire);
    if (retry_until != 0ULL && now_ms <= retry_until && is_canon_ptr(owner_actor) &&
        is_recent_decal_list(list, now_ms, 2500ULL)) {
        const auto orig_fade = g_bp.hook_decal_fade.original();
        if (orig_fade) {
            const uint32_t n = seh_refresh_streaming_active_decals(list, owner_actor, orig_fade);
            if (n > 0u) {
                g_bp.popin_refreshes.fetch_add(n, std::memory_order_relaxed);
            }
        }
    }
}

void __fastcall detour_update_material_fade(std::uintptr_t rcx, std::uintptr_t owner_actor,
                                            std::uintptr_t elem, std::uintptr_t r9) {
    const auto orig = g_bp.hook_decal_fade.original();
    const bool is_player_spatter = seh_is_player_spatter_elem694(elem);
    const float fade = g_bp.decal_fade_scale.load(std::memory_order_acquire);
    SavedFadeElem694 saved{};
    if (!is_player_spatter && std::fabs(fade - 1.0f) > 1e-4f) {
        const auto filter = body_blood_filter();
        if (filter == BloodOwner::unknown || body_blood_owner(owner_actor) == filter)
            (void)seh_prepare_fade694(elem, fade, saved);
    } else if (is_player_spatter) {
        (void)seh_prepare_zero_emissive694(elem, saved);
    }
    if (orig) orig(rcx, owner_actor, elem, r9);
    seh_restore_fade694(elem, saved);
}

void __fastcall detour_build_skinned_decal_instance(std::uintptr_t decal_elem,
                                                    std::uintptr_t out_gpu_inst,
                                                    std::uintptr_t skinned_mesh_ctx) {
    const auto orig = g_bp.hook_decal_build_inst.original();
    if (orig) orig(decal_elem, out_gpu_inst, skinned_mesh_ctx);

    if (seh_is_blood_decal_streaming_incomplete(out_gpu_inst)) {
        g_bp.streaming_retry_until_ms.store(steady_ms_now() + 2500ULL, std::memory_order_release);
    }

    const uint32_t uid = seh_decal_uid6275(decal_elem);
    const bool spatter = uid >= 0x7A000000u && uid <= 0x7AFFFFFFu;
    if (spatter) {
        // PF-103: Unconditionally suppress emissive output on injected Kliff spatter (even on frame 0
        // and even when all tint/opacity sliders are vanilla -1.0).
        seh_zero_skinned_decal_emissive6265(decal_elem, out_gpu_inst);
    }

    const auto filter = body_blood_filter();
    if (filter != BloodOwner::unknown &&
        (spatter ? BloodOwner::player : decal_owner_for_uid(uid)) != filter) return;

    const float tr = g_bp.blood_tint_r.load(std::memory_order_acquire);
    const float tg = g_bp.blood_tint_g.load(std::memory_order_acquire);
    const float tb = g_bp.blood_tint_b.load(std::memory_order_acquire);
    const float wg = g_bp.body_wet_gloss.load(std::memory_order_acquire);
    const float so = g_bp.body_stain_opacity.load(std::memory_order_acquire);
    const float ss = g_bp.body_slope_sharpness.load(std::memory_order_acquire);
    if (tr < 0.0f && tg < 0.0f && tb < 0.0f && so < 0.0f && ss < 0.0f) {
        return;
    }
    if (seh_tune_body_blood_gpu_instance(out_gpu_inst, tr, tg, tb, wg, so, ss)) {
        g_bp.body_blood_instances_tuned.fetch_add(1u, std::memory_order_relaxed);
    }
}

// PF-106 / PF-107: Suppress ONLY secondary Emitter 1 on footprint spawns:
// - fx_action_footprint_normal_a__human_left/right: Emitter 0 ("opaque_standard", _emitterVariationID
//   0 left / 1 right, _isOverrideEmitter == 1) is the flat matte bootprint; Emitter 1
//   ("opaque_standard_2" / "opaque_standard_3", _emitterVariationID 4 / 5) is the 2s dust layer.
// - Legacy fx_blood_common_a_tpl__foot_l/r: Emitter 1 ("blood_decal_center") is the 1.0m blob.
// Never match (ev_var_id == 1 && is_override != 0): normal_a__human_right Emitter 0 uses id 1 with
// _isOverrideEmitter == 1. Never read [ev + 0x17C]: _alias is empty on both emitters.
bool seh_suppress_footprint_center_emitter(std::uintptr_t emitter_inst,
                                           std::uintptr_t init_ctx,
                                           std::uintptr_t orig_template) noexcept {
    if (!is_canon_ptr(emitter_inst) || !is_canon_ptr(init_ctx)) return false;
    __try {
        std::uintptr_t ev = *reinterpret_cast<const std::uintptr_t*>(init_ctx + 0x08u);
        if (!is_canon_ptr(ev)) {
            ev = *reinterpret_cast<const std::uintptr_t*>(emitter_inst + 0x30u);
        }
        if (!is_canon_ptr(ev)) return false;

        char emitter_name[128]{};
        const auto name_node = *reinterpret_cast<const std::uintptr_t*>(ev + 0x40u);
        if (is_canon_ptr(name_node)) {
            const auto cstr_addr = *reinterpret_cast<const std::uintptr_t*>(name_node);
            if (is_canon_ptr(cstr_addr)) {
                const char* src = reinterpret_cast<const char*>(cstr_addr);
                std::size_t i = 0;
                while (i + 1u < sizeof(emitter_name) && src[i] != '\0') {
                    emitter_name[i] = src[i];
                    ++i;
                }
                emitter_name[i] = '\0';
            }
        }
        const uint32_t ev_var_id = *reinterpret_cast<const uint32_t*>(ev + 0x6Cu);
        const bool is_secondary_emitter =
            (emitter_name[0] != '\0' &&
             (contains_ci(emitter_name, "blood_decal_center") ||
              contains_ci(emitter_name, "opaque_standard_2") ||
              contains_ci(emitter_name, "opaque_standard_3"))) ||
            (ev_var_id >= 4u);
        if (is_secondary_emitter) {
            // Clear active gate bit 0 (checked at 0x0342C6EB..0x0342C731) so Emitter 1 spawns nothing.
            *reinterpret_cast<uint8_t*>(emitter_inst + 0x61u) &= ~0x01u;
            const auto slot40 = *reinterpret_cast<const std::uintptr_t*>(emitter_inst + 0x40u);
            // Hard safety guard: never mutate if still pointing at the shared asset template.
            if (is_canon_ptr(slot40) && slot40 != orig_template + 0x28u) {
                const std::uintptr_t clone = slot40 - 0x28u;
                *reinterpret_cast<int32_t*>(clone + 0x1F8u) = 0;   // _maxParticleCount
                *reinterpret_cast<int32_t*>(clone + 0x1C0u) = 0;   // _spawnCountMin
                *reinterpret_cast<int32_t*>(clone + 0x1C4u) = 0;   // _spawnCountMax
                *reinterpret_cast<float*>(clone + 0x1D8u) = 0.0f;  // _lifeTimeMin
                *reinterpret_cast<float*>(clone + 0x1DCu) = 0.0f;  // _lifeTimeMax
                *reinterpret_cast<float*>(clone + 0x360u) = 0.0f;  // _opacity
                *reinterpret_cast<float*>(clone + 0x2CCu) = 0.0f;  // _scaleMin.x
                *reinterpret_cast<float*>(clone + 0x2D0u) = 0.0f;  // _scaleMin.y
                *reinterpret_cast<float*>(clone + 0x2D4u) = 0.0f;  // _scaleMin.z
                *reinterpret_cast<float*>(clone + 0x2D8u) = 0.0f;  // _scaleMax.x
                *reinterpret_cast<float*>(clone + 0x2DCu) = 0.0f;  // _scaleMax.y
                *reinterpret_cast<float*>(clone + 0x2E0u) = 0.0f;  // _scaleMax.z
            }
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall detour_effect_limit_register(std::uintptr_t limit_mgr, std::uintptr_t effect_inst) {
    const bool unlim = g_bp.unlimited_blood_pools.load(std::memory_order_acquire);
    const bool fp_on = g_bp.bloody_footprints.load(std::memory_order_acquire);
    if ((unlim || fp_on) && is_canon_ptr(effect_inst)) {
        std::uintptr_t comp = 0;
        if (seh_read_ptr(effect_inst + 0x28u, comp) && is_canon_ptr(comp)) {
            bool block_evict = false;
            // PF-105: Bypass _limitEffectInstanceCount = 5 on native blood footprints even when
            // unlimited_blood_pools is off, matching by spawn tag, comp tag, or "__foot_" path.
            if (fp_on) {
                if (t_blood_vfx_spawn_tag.kind == 4u) {
                    block_evict = true;
                } else {
                    BloodVfxCompTag tag{};
                    if (lookup_blood_vfx_comp_tag(comp, tag) && tag.kind == 4u) {
                        block_evict = true;
                    }
                }
            }
            if (!block_evict) {
                char path[256]{};
                const bool have_path =
                    seh_copy_effect_path_from_comp_d0(comp, path, sizeof(path)) ||
                    seh_copy_effect_path_from_comp(comp, path, sizeof(path), nullptr);
                if (have_path) {
                    if (unlim && (is_blood_effect_path(path) || is_weapon_blood_effect_path(path))) {
                        block_evict = true;
                    } else if (fp_on && contains_ci(path, "__foot_")) {
                        block_evict = true;
                    }
                }
            }
            if (block_evict) {
                g_bp.pool_evictions_blocked.fetch_add(1u, std::memory_order_relaxed);
                return;
            }
        }
    }
    const auto orig = g_bp.hook_effect_limit_register.original();
    if (orig) orig(limit_mgr, effect_inst);
}

void __fastcall detour_apply_spawn_params(std::uintptr_t effect_comp) {
    // Eagerly bind active BloodVfxPool spawn tag to effect_comp before spawning returns so
    // async EmitterInit callbacks always match kind==4 (and vanilla dry normal_a footprints stay untouched).
    if (t_blood_vfx_spawn_tag.kind != 0u && is_canon_ptr(effect_comp)) {
        BloodVfxCompTag early_tag = t_blood_vfx_spawn_tag;
        early_tag.comp = effect_comp;
        register_blood_vfx_comp_tag(early_tag);
    }
    const bool want_blood = needs_effect_override();
    const bool want_weapon = needs_weapon_blood_override();
    if ((want_blood || want_weapon) && g_bp.fn_apply_overrides_695 != nullptr) {
        const bool fp_on = g_bp.bloody_footprints.load(std::memory_order_acquire);
        BloodVfxCompTag tag{};
        bool is_tagged_footprint = (t_blood_vfx_spawn_tag.kind == 4u);
        if (!is_tagged_footprint && lookup_blood_vfx_comp_tag(effect_comp, tag)) {
            is_tagged_footprint = (tag.kind == 4u);
        }
        char path[256]{};
        std::uintptr_t param = 0;
        if (seh_copy_effect_path_from_comp(effect_comp, path, sizeof(path), &param)) {
            const bool is_footprint = is_tagged_footprint || (fp_on && contains_ci(path, "__foot_"));
            const bool match = (want_blood && (is_blood_effect_path(path) || is_footprint)) ||
                               (want_weapon && is_weapon_blood_effect_path(path));
            if (match) {
                seh_enable_override_emitter_data(effect_comp);
                if (!seh_param_has_wildcard_entry(param)) {
                    seh_inject_wildcard_clone_trigger(g_bp.fn_apply_overrides_695, param);
                }
            }
        }
    }
    const auto orig = g_bp.hook_apply_spawn_params.original();
    if (orig) orig(effect_comp);
}

void __fastcall detour_emitter_init(std::uintptr_t emitter_inst, std::uintptr_t init_ctx,
                                    float* total_duration_ptr, float* max_life_ptr) {
    std::uintptr_t orig_template = 0;
    if (is_canon_ptr(init_ctx)) {
        (void)seh_read_ptr(init_ctx + 0x10u, orig_template);
    }
    const auto orig = g_bp.hook_emitter_init.original();
    if (orig) orig(emitter_inst, init_ctx, total_duration_ptr, max_life_ptr);

    const bool want_blood = needs_effect_override();
    const bool want_weapon = needs_weapon_blood_override();
    if ((!want_blood && !want_weapon) || !is_canon_ptr(emitter_inst) || !is_canon_ptr(init_ctx)) return;
    std::uintptr_t inst = 0, comp = 0;
    if (!seh_read_ptr(init_ctx + 0x00u, inst) || !is_canon_ptr(inst)) return;
    if (!seh_read_ptr(inst + 0x28u, comp) || !is_canon_ptr(comp)) return;
    char path[256]{};
    const bool have_path =
        seh_copy_effect_path_from_comp(comp, path, sizeof(path), nullptr) ||
        seh_copy_effect_path_from_comp_d0(comp, path, sizeof(path));
    if (!have_path) {
        return;
    }

    if (want_weapon && is_weapon_blood_effect_path(path)) {
        bool w_ext = false;
        if (seh_apply_weapon_blood_overrides(
                emitter_inst, orig_template, total_duration_ptr, max_life_ptr,
                g_bp.weapon_blood_lifetime_scale.load(std::memory_order_acquire),
                g_bp.weapon_blood_opacity_scale.load(std::memory_order_acquire),
                g_bp.blood_tint_r.load(std::memory_order_acquire),
                g_bp.blood_tint_g.load(std::memory_order_acquire),
                g_bp.blood_tint_b.load(std::memory_order_acquire),
                w_ext)) {
            if (w_ext) {
                seh_guard_effect_instance_explicit_duration(inst, total_duration_ptr);
            }
            g_bp.blood_effects_matched.fetch_add(1u, std::memory_order_relaxed);
        }
        return;
    }

    BloodVfxCompTag tag{};
    if (t_blood_vfx_spawn_tag.kind != 0u) {
        tag = t_blood_vfx_spawn_tag;
    } else {
        (void)lookup_blood_vfx_comp_tag(comp, tag);
    }

    const bool fp_on = g_bp.bloody_footprints.load(std::memory_order_acquire);
    const bool is_legacy_blood_foot_path = fp_on && contains_ci(path, "__foot_");
    // Only treat footprint_normal_a__human_* as bloody when tagged (tag.kind == 4u) so vanilla dry
    // walking footprints stay untouched matte grey dust.
    const bool is_tagged_footprint =
        (tag.kind == 4u &&
         (contains_ci(path, "footprint_normal_a__human_") || contains_ci(path, "__foot_"))) ||
        is_legacy_blood_foot_path;
    if (!want_blood || (!is_blood_effect_path(path) && !is_tagged_footprint)) {
        return;
    }

    if (is_tagged_footprint &&
        seh_suppress_footprint_center_emitter(emitter_inst, init_ctx, orig_template)) {
        return;
    }

    ClonedEmitterOverrides ov{};
    ov.from_blood_vfx_pool = (tag.kind != 0u) || is_legacy_blood_foot_path;
    ov.is_arterial_spray_spawn = (tag.kind == 3u) || contains_ci(path, "fx_blood_spurt_a__");
    ov.is_footprint_spawn = is_tagged_footprint;
    ov.is_wall_decal = tag.is_wall_decal;
    if (tag.target_max_diam > 0.0f) {
        ov.target_max_diam = tag.target_max_diam;
    } else if (is_tagged_footprint) {
        const float fp_sc = std::clamp(g_bp.spawned_blood_scale.load(std::memory_order_acquire), 0.55f, 1.45f);
        ov.target_max_diam = 0.38f * fp_sc;
    }
    ov.asset_native_xz = (tag.asset_native_xz > 0.0f)
        ? tag.asset_native_xz
        : (is_tagged_footprint ? 0.42f : 1.0f);
    ov.spawn_scale_mult = (tag.scale_mult > 0.0f) ? tag.scale_mult : 1.0f;
    ov.spawn_opacity_mult = (tag.opacity_mult > 0.0f)
        ? tag.opacity_mult
        : (is_tagged_footprint ? 0.90f : 1.0f);
    ov.fp_step_frac = tag.fp_step_frac;
    ov.pool_scale = ov.from_blood_vfx_pool
        ? 1.0f
        : std::clamp(g_bp.pool_scale.load(std::memory_order_acquire), 0.05f, 10.0f);
    ov.splat_scale = ov.from_blood_vfx_pool
        ? 1.0f
        : std::clamp(
            g_bp.splatter_scale.load(std::memory_order_acquire) *
            g_bp.splatter_hook_scale.load(std::memory_order_acquire), 0.05f, 10.0f);
    ov.splat_life = std::clamp(g_bp.splatter_lifetime_scale.load(std::memory_order_acquire), 0.05f, 100.0f);
    // Both vertical and floor hits from the directional splatter job follow the splatter slider.
    ov.pool_life = tag.kind == 2u ? ov.splat_life
        : std::clamp(g_bp.pool_lifetime_scale.load(std::memory_order_acquire), 0.1f, 30.0f);
    if (tag.kind == 1u || tag.kind == 2u || tag.kind == 5u) {
        ov.min_pool_life_sec = tag.lifetime_sec;
    } else if (ov.is_footprint_spawn) {
        ov.min_pool_life_sec = 25.0f * std::clamp(ov.pool_life, 0.5f, 8.0f);
    }
    ov.droplet_count_scale = std::clamp(g_bp.droplet_count_scale.load(std::memory_order_acquire), 0.05f, 20.0f);
    ov.spray_velocity_scale = std::clamp(g_bp.spray_velocity_scale.load(std::memory_order_acquire), 0.0f, 20.0f);
    ov.gravity_scale = std::clamp(g_bp.gravity_scale.load(std::memory_order_acquire), -5.0f, 10.0f);
    ov.sim_speed_scale = std::clamp(g_bp.sim_speed_scale.load(std::memory_order_acquire), 0.05f, 10.0f);
    ov.opacity_scale = std::clamp(g_bp.opacity_scale.load(std::memory_order_acquire), 0.0f, 10.0f);
    ov.decal_all_surfaces = g_bp.decal_all_surfaces.load(std::memory_order_acquire);
    ov.crisp_blood_decals = g_bp.crisp_blood_decals.load(std::memory_order_acquire);
    ov.tint_r = g_bp.blood_tint_r.load(std::memory_order_acquire);
    ov.tint_g = g_bp.blood_tint_g.load(std::memory_order_acquire);
    ov.tint_b = g_bp.blood_tint_b.load(std::memory_order_acquire);

    bool is_decal = false;
    bool life_extended = false;
    bool fp_converted = false;
    bool grass_bucket_rebuilt = false;
    if (seh_apply_cloned_emitter_overrides(emitter_inst, orig_template, total_duration_ptr,
                                           max_life_ptr, ov, is_decal, life_extended,
                                           fp_converted, grass_bucket_rebuilt)) {
        if (fp_converted &&
            !g_bp.logged_footprint_emitter_init.exchange(true, std::memory_order_acq_rel)) {
            char msg[320]{};
            std::snprintf(
                msg, sizeof(msg),
                "BSX.Lua.Blood: footprint Emitter 0 converted in ID 6181 (SpawnByEvent->SpawnByTime, grass_bucket_rebuilt=%u, path=%s)",
                grass_bucket_rebuilt ? 1u : 0u, path);
            emit_diag_log(msg);
        }
        if (life_extended) {
            seh_guard_effect_instance_explicit_duration(inst, total_duration_ptr);
        }
        g_bp.blood_effects_matched.fetch_add(1u, std::memory_order_relaxed);
        if (is_decal) {
            g_bp.ground_decals_matched.fetch_add(1u, std::memory_order_relaxed);
            if (life_extended) {
                g_bp.decal_emitters_extended.fetch_add(1u, std::memory_order_relaxed);
            }
        }
    }
}

bool ensure_blood_hooks(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    if (g_bp.blood_ready) return true;
    if (g_bp.blood_attempted) {
        error = g_bp.blood_err;
        return false;
    }
    g_bp.blood_attempted = true;
    if (!cdal_build_supports(cdal::ids::SkinnedDecalList::TryCreateElement, 0) ||
        !cdal_build_supports(cdal::ids::GameSkinnedDecalElement::UpdateMaterialFade, 0)) {
        g_bp.blood_err = "blood/decal CDAL IDs unavailable on this build";
        error = g_bp.blood_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_decal_create.install(cdal::ids::SkinnedDecalList::TryCreateElement,
                                        &detour_try_create_decal, {"BSX.Lua.Blood.DecalCreate", 0}, &h_err)) {
        g_bp.blood_err = h_err.empty() ? "failed hooking SkinnedDecalList::TryCreateElement" : h_err;
        error = g_bp.blood_err;
        return false;
    }
    if (cdal_build_supports(cdal::ids::SkinnedDecalList::Update, 0)) {
        std::string u_err;
        (void)g_bp.hook_decal_update.install(cdal::ids::SkinnedDecalList::Update,
                                             &detour_update_decal_list, {"BSX.Lua.Blood.DecalUpdate", 0}, &u_err);
    }
    h_err.clear();
    if (!g_bp.hook_decal_fade.install(cdal::ids::GameSkinnedDecalElement::UpdateMaterialFade,
                                      &detour_update_material_fade, {"BSX.Lua.Blood.DecalFade", 0}, &h_err)) {
        g_bp.blood_err = h_err.empty() ? "failed hooking GameSkinnedDecalElement::UpdateMaterialFade" : h_err;
        error = g_bp.blood_err;
        return false;
    }
    if (cdal_build_supports(cdal::ids::SkinnedDecalManager::BuildInstanceData, 0)) {
        std::string bi_err;
        (void)g_bp.hook_decal_build_inst.install(cdal::ids::SkinnedDecalManager::BuildInstanceData,
                                                 &detour_build_skinned_decal_instance,
                                                 {"BSX.Lua.Blood.BuildInstance", 0}, &bi_err);
    }
    if (cdal_build_supports(cdal::ids::EffectLimitManager::Register, 0)) {
        std::string lim_err;
        if (g_bp.hook_effect_limit_register.install(cdal::ids::EffectLimitManager::Register,
                                                    &detour_effect_limit_register,
                                                    {"BSX.Lua.Blood.EffectLimit", 0}, &lim_err)) {
            g_bp.effect_limit_hook_ready = true;
        }
    }
    if (cdal_build_supports(cdal::ids::ClientEffectActorComponent::AddSkinnedDecal, 0)) {
        g_bp.fn_add_skinned_decal_6280 = reinterpret_cast<AddSkinnedDecalFn>(
            cdal_address(cdal::ids::ClientEffectActorComponent::AddSkinnedDecal));
    }
    if (cdal_build_supports(cdal::ids::ReferencedLockScope::AcquireMode0, 0)) {
        g_bp.fn_actor_lock_acquire_1173 = reinterpret_cast<ActorLockAcquireFn>(
            cdal_address(cdal::ids::ReferencedLockScope::AcquireMode0));
    }
    if (cdal_build_supports(cdal::ids::pa::ServerFrameEventUseItem::Slot1_Callee, 0)) {
        g_bp.fn_actor_lock_release_2761 = reinterpret_cast<ActorLockReleaseFn>(
            cdal_address(cdal::ids::pa::ServerFrameEventUseItem::Slot1_Callee));
    }
    resolve_multi_hit_blood_addr_locked();
    // Ground blood, weapon blood and blood splatters via EffectComponent::ApplySpawnParameters (6180)
    // and EffectEmitterInstance::Init (6181), using EffectParameterMap::ApplyOverrides (695)
    // and EffectEmitterInstance::InitRenderBucket (6284) strictly as callable helpers.
    if (cdal_build_supports(cdal::ids::EffectEmitterInstance::InitRenderBucket, 0)) {
        g_bp.fn_init_render_bucket_6284 = reinterpret_cast<EmitterInitRenderBucketFn>(
            cdal_address(cdal::ids::EffectEmitterInstance::InitRenderBucket));
    }
    if (cdal_build_supports(cdal::ids::EffectParameterMap::ApplyOverrides, 0) &&
        cdal_build_supports(cdal::ids::EffectComponent::ApplySpawnParameters, 0) &&
        cdal_build_supports(cdal::ids::EffectEmitterInstance::Init, 0)) {
        const auto addr_695 = cdal_address(cdal::ids::EffectParameterMap::ApplyOverrides);
        if (addr_695) {
            g_bp.fn_apply_overrides_695 = reinterpret_cast<ApplyEffectOverridesFn>(addr_695);
            std::string e1, e2;
            if (g_bp.hook_apply_spawn_params.install(cdal::ids::EffectComponent::ApplySpawnParameters,
                                                     &detour_apply_spawn_params,
                                                     {"BSX.Lua.Blood.EffectParams", 0}, &e1) &&
                g_bp.hook_emitter_init.install(cdal::ids::EffectEmitterInstance::Init,
                                               &detour_emitter_init,
                                               {"BSX.Lua.Blood.EmitterInit", 0}, &e2)) {
                g_bp.blood_effect_hooks_ready = true;
            }
        }
    }
    g_bp.blood_ready = true;
    return true;
}

// --- Destruction breakable hooks (IDs 6200, 3280, 6226-6243) & PhysicsWorld Havok helpers ---
void resolve_breakable_info_addrs_locked() noexcept {
    if (g_bp.breakable_info_resolved) return;
    g_bp.breakable_info_resolved = true;
    if (cdal_build_supports(cdal::ids::BreakableObjectInfoManager::sInstance, 0)) {
        g_bp.addr_breakable_info_mgr = cdal_address(cdal::ids::BreakableObjectInfoManager::sInstance);
    }
    if (cdal_build_supports(cdal::ids::BreakableObjectInfoManager::Lookup, 0)) {
        g_bp.fn_breakable_info_lookup = reinterpret_cast<BreakableInfoLookupFn>(
            cdal_address(cdal::ids::BreakableObjectInfoManager::Lookup));
    }
    if (cdal_build_supports(cdal::ids::BreakableObjectInfo::sEmptyRow, 0)) {
        g_bp.addr_breakable_empty_row = cdal_address(cdal::ids::BreakableObjectInfo::sEmptyRow);
    }
    if (cdal_build_supports(cdal::ids::BreakableSceneObject::IsUnbreakableOrBlocked, 0)) {
        g_bp.fn_is_unbreakable_or_blocked = reinterpret_cast<IsUnbreakableOrBlockedFn>(
            cdal_address(cdal::ids::BreakableSceneObject::IsUnbreakableOrBlocked));
    }
    if (cdal_build_supports(cdal::ids::SceneNode::GetMeshComponent, 0)) {
        g_bp.fn_scene_node_get_mesh_comp = reinterpret_cast<SceneNodeGetMeshCompFn>(
            cdal_address(cdal::ids::SceneNode::GetMeshComponent));
    }
    if (cdal_build_supports(cdal::ids::MeshComponent::GetActiveMeshData, 0)) {
        g_bp.fn_mesh_comp_get_active_mesh_data = reinterpret_cast<MeshCompGetActiveMeshDataFn>(
            cdal_address(cdal::ids::MeshComponent::GetActiveMeshData));
    }
    if (cdal_build_supports(cdal::ids::GimmickInfoManager::sInstance, 0)) {
        g_bp.addr_gimmick_info_mgr = cdal_address(cdal::ids::GimmickInfoManager::sInstance);
    }
    if (cdal_build_supports(cdal::ids::GimmickInfo::GetByRow, 0)) {
        g_bp.fn_gimmick_info_get_by_row = reinterpret_cast<GimmickInfoGetByRowFn>(
            cdal_address(cdal::ids::GimmickInfo::GetByRow));
    }
    if (cdal_build_supports(cdal::ids::GimmickInfo::sEmptyRow, 0)) {
        g_bp.addr_gimmick_empty_row = cdal_address(cdal::ids::GimmickInfo::sEmptyRow);
    }
    if (cdal_build_supports(cdal::ids::pa::GlobalVariableFloat::Instance_DA6737F6, 0)) {
        g_bp.addr_id_6014.store(
            cdal_address(cdal::ids::pa::GlobalVariableFloat::Instance_DA6737F6),
            std::memory_order_release);
    }
}

bool seh_is_cutscene_break_blocked(std::uintptr_t obj) noexcept {
    if (!is_canon_ptr(obj)) return true;
    __try {
        const auto mgr = *reinterpret_cast<const std::uintptr_t*>(obj + 0x50u);
        if (!is_canon_ptr(mgr)) return true;
        const auto world = *reinterpret_cast<const std::uintptr_t*>(mgr + 0x210u);
        if (!is_canon_ptr(world)) return true;
        return *reinterpret_cast<const uint8_t*>(world + 0x170u) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

bool seh_read_bso_unlock_meta(std::uintptr_t obj, uint16_t& out_gimmick_idx,
                              uint8_t& out_force_unbreak, uint8_t& out_is_broken,
                              uint64_t& out_guid_lo, uint64_t& out_guid_hi) noexcept {
    out_gimmick_idx = 0xFFFFu;
    out_force_unbreak = 1u;
    out_is_broken = 1u;
    out_guid_lo = 0ULL;
    out_guid_hi = 0ULL;
    if (!is_canon_ptr(obj)) return false;
    __try {
        out_gimmick_idx = *reinterpret_cast<const uint16_t*>(obj + 0xB0u);
        out_force_unbreak = *reinterpret_cast<const uint8_t*>(obj + 0x1DBu);
        out_is_broken = *reinterpret_cast<const uint8_t*>(obj + 0x183u);
        out_guid_lo = *reinterpret_cast<const uint64_t*>(obj + 0x60u);
        out_guid_hi = *reinterpret_cast<const uint64_t*>(obj + 0x68u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_gimmick_idx = 0xFFFFu;
        out_force_unbreak = 1u;
        out_is_broken = 1u;
        out_guid_lo = 0ULL;
        out_guid_hi = 0ULL;
        return false;
    }
}

bool seh_probe_bso_fracture_geometry(std::uintptr_t obj, SceneNodeGetMeshCompFn fn_get_mesh,
                                     MeshCompGetActiveMeshDataFn fn_get_md,
                                     bool& out_has_node_ref, bool& out_has_fracture) noexcept {
    out_has_node_ref = false;
    out_has_fracture = false;
    if (!is_canon_ptr(obj) || !fn_get_mesh || !fn_get_md) return false;
    __try {
        const auto node_ref = *reinterpret_cast<const std::uintptr_t*>(obj + 0x58u);
        if (!is_canon_ptr(node_ref)) {
            out_has_node_ref = false;
            out_has_fracture = false;
            return true;
        }
        out_has_node_ref = true;
        if (*reinterpret_cast<const uint8_t*>(node_ref + 0x15u) != 0u) {
            return true;
        }
        const std::uintptr_t root_node = node_ref - 0x28u;
        if (!is_canon_ptr(root_node)) return true;

        // Walk root and child SceneNodes ([node + 0x220] / [node + 0x228]) to match
        // GimmickComponent::HasBreakableMesh (0x9977270) on multi-part prefabs.
        std::uintptr_t queue[64]{};
        uint32_t q_head = 0u;
        uint32_t q_tail = 0u;
        queue[q_tail++] = root_node;

        while (q_head < q_tail) {
            const std::uintptr_t scene_node = queue[q_head++];
            const std::uintptr_t mesh_comp = fn_get_mesh(scene_node);
            if (is_canon_ptr(mesh_comp)) {
                const std::uintptr_t md = fn_get_md(mesh_comp);
                if (is_canon_ptr(md)) {
                    const auto breakable_mesh = *reinterpret_cast<const std::uintptr_t*>(md + 0x3F8u);
                    if (is_canon_ptr(breakable_mesh)) {
                        const uint8_t is_brk = *reinterpret_cast<const uint8_t*>(md + 0x503u);
                        const uint8_t is_partial = *reinterpret_cast<const uint8_t*>(md + 0x504u);
                        if (is_brk != 0u || is_partial != 0u) {
                            out_has_fracture = true;
                            return true;
                        }
                        // Mirror HasBreakableMesh (0x38C4EE0): even when is_brk/is_partial are 0, treat the mesh
                        // as fractured if [breakable_mesh + 0x80] points to a loaded resource (+0x395/+0x396 == 5).
                        const auto res_ref = *reinterpret_cast<const std::uintptr_t*>(breakable_mesh + 0x80u);
                        if (is_canon_ptr(res_ref)) {
                            const std::uintptr_t res = res_ref - 0x28u;
                            if (is_canon_ptr(res) &&
                                *reinterpret_cast<const uint8_t*>(res + 0x395u) == 5u &&
                                *reinterpret_cast<const uint8_t*>(res + 0x396u) == 5u) {
                                out_has_fracture = true;
                                return true;
                            }
                        }
                    }
                }
            }
            const auto children_ptr = *reinterpret_cast<const std::uintptr_t*>(scene_node + 0x220u);
            const uint32_t child_count = *reinterpret_cast<const uint32_t*>(scene_node + 0x228u);
            if (is_canon_ptr(children_ptr) && child_count > 0u && child_count <= 256u) {
                for (uint32_t i = 0u; i < child_count && q_tail < 64u; ++i) {
                    const auto child = *reinterpret_cast<const std::uintptr_t*>(
                        children_ptr + static_cast<std::uintptr_t>(i) * 8u);
                    if (!is_canon_ptr(child)) continue;
                    bool seen = false;
                    for (uint32_t k = 0u; k < q_tail; ++k) {
                        if (queue[k] == child) {
                            seen = true;
                            break;
                        }
                    }
                    if (!seen) queue[q_tail++] = child;
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_has_node_ref = false;
        out_has_fracture = false;
        return false;
    }
}

bool seh_copy_gimmick_prefab_path(uint16_t gimmick_idx, std::uintptr_t addr_mgr,
                                  GimmickInfoGetByRowFn fn_get_row, std::uintptr_t addr_empty,
                                  char* out_buf, std::size_t cap) noexcept {
    if (out_buf && cap > 0u) out_buf[0] = '\0';
    if (!out_buf || cap < 2u || gimmick_idx == 0xFFFFu || !is_canon_ptr(addr_mgr) || !fn_get_row) {
        return false;
    }
    __try {
        const auto mgr = *reinterpret_cast<const std::uintptr_t*>(addr_mgr);
        if (!is_canon_ptr(mgr)) return false;
        const void* row = fn_get_row(mgr, static_cast<uint32_t>(gimmick_idx));
        if (!row && is_canon_ptr(addr_empty)) {
            row = *reinterpret_cast<const void* const*>(addr_empty);
        }
        const auto row_addr = reinterpret_cast<std::uintptr_t>(row);
        if (!is_canon_ptr(row_addr)) return false;
        const auto str_node = *reinterpret_cast<const std::uintptr_t*>(row_addr + 0x18u);
        if (!is_canon_ptr(str_node)) return false;
        const auto cstr_addr = *reinterpret_cast<const std::uintptr_t*>(str_node);
        if (!is_canon_ptr(cstr_addr)) return false;
        const char* src = reinterpret_cast<const char*>(cstr_addr);
        std::size_t i = 0u;
        while (i + 1u < cap && src[i] != '\0') {
            out_buf[i] = src[i];
            ++i;
        }
        out_buf[i] = '\0';
        return i > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        return false;
    }
}

bool is_mode1_excluded_prefab_path(const char* path) noexcept {
    if (!path || !path[0]) return true;
    static constexpr const char* kExcludedTokens[] = {
        // Doors, gates, locks, jails
        "/door/", "door_", "_door", "/gate/", "gate_", "_gate", "_lock", "lock_", "/jail/", "jail_",
        // Quest, boss, puzzle, dungeon, scripted events
        "quest", "boss", "puzzle", "abyss", "dungeon", "event", "story", "main_",
        "tutorial", "sequencer", "cutscene", "cinema", "trigger",
        // Switches, levers, lifts, system actors
        "/switch/", "switch_", "_switch", "lever", "elevator", "lift_", "/func/", "pivotactor",
        // Shops, traders, loot, camps, crafting, fast-travel, shrines
        "shop", "merchant", "item_trade", "collect", "chest", "treasure", "npc", "camp_",
        "/craft/", "fasttravel", "waypoint", "portal", "teleport", "shrine", "altar", "seal"
    };
    for (const char* tok : kExcludedTokens) {
        if (contains_ci(path, tok)) return true;
    }
    return false;
}

void clear_fracture_cache() noexcept {
    std::lock_guard<std::mutex> lk(g_bp.fracture_cache_mutex);
    std::memset(g_bp.verified_guid_fractures, 0, sizeof(g_bp.verified_guid_fractures));
    g_bp.verified_guid_cursor = 0;
    std::memset(g_bp.verified_gimmick_fractures, 0, sizeof(g_bp.verified_gimmick_fractures));
    g_bp.verified_gimmick_cursor = 0;
}

void clear_synthetic_chip_cache() noexcept {
    std::lock_guard<std::mutex> lk(g_bp.synthetic_chip_mutex);
    std::memset(g_bp.synthetic_chip_entries, 0, sizeof(g_bp.synthetic_chip_entries));
    g_bp.synthetic_chip_cursor = 0;
}

bool is_progressive_heavy_chip_active() noexcept {
    const float dmg_scale = g_bp.destruction_damage_scale.load(std::memory_order_acquire);
    return g_bp.destruction_persistent_flag.load(std::memory_order_acquire) ||
           g_bp.destruction_full_physics_flag.load(std::memory_order_acquire) ||
           g_bp.destruction_fragility.load(std::memory_order_acquire) > 0 ||
           dmg_scale > 1.001f ||
           g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire) > 0;
}

uint8_t seh_call_is_unbreakable_or_blocked(IsUnbreakableOrBlockedFn fn, std::uintptr_t obj,
                                           uint8_t ignore_block_bit0) noexcept {
    if (!fn || !is_canon_ptr(obj)) return 1u;
    __try {
        return fn(obj, ignore_block_bit0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 1u;
    }
}

bool apply_synthetic_heavy_chip(std::uintptr_t obj, uint64_t guid_lo, uint64_t guid_hi,
                                float hit_dmg, float target_hp, uint64_t now_ms,
                                bool& out_broke) noexcept {
    out_broke = false;
    if (!is_canon_ptr(obj) || hit_dmg <= 0.0f || target_hp <= 0.0f) return false;
    std::lock_guard<std::mutex> lk(g_bp.synthetic_chip_mutex);
    const bool has_guid = (guid_lo != 0ULL || guid_hi != 0ULL);
    SyntheticChipEntry* slot = nullptr;
    for (auto& e : g_bp.synthetic_chip_entries) {
        if (!e.valid) continue;
        if (has_guid) {
            if (e.guid_lo == guid_lo && e.guid_hi == guid_hi) {
                slot = &e;
                break;
            }
        } else if (e.obj_ptr == obj) {
            slot = &e;
            break;
        }
    }
    if (slot != nullptr) {
        if (now_ms >= slot->last_chip_ms && (now_ms - slot->last_chip_ms) < 150ULL) {
            return false;
        }
    } else {
        slot = &g_bp.synthetic_chip_entries[g_bp.synthetic_chip_cursor % 256u];
        g_bp.synthetic_chip_cursor = (g_bp.synthetic_chip_cursor + 1u) % 256u;
        slot->accum_hp = 0.0f;
    }
    slot->obj_ptr = obj;
    slot->guid_lo = guid_lo;
    slot->guid_hi = guid_hi;
    slot->last_chip_ms = now_ms;
    slot->valid = true;
    slot->accum_hp += hit_dmg;
    if (slot->accum_hp >= target_hp) {
        slot->valid = false;
        slot->accum_hp = 0.0f;
        out_broke = true;
    }
    return true;
}

void cache_fracture_geometry(uint64_t guid_lo, uint64_t guid_hi, uint16_t gimmick_idx,
                             bool has_fracture) noexcept {
    std::lock_guard<std::mutex> lk(g_bp.fracture_cache_mutex);
    if (guid_lo != 0ULL || guid_hi != 0ULL) {
        VerifiedFractureGuidEntry* slot = nullptr;
        for (auto& e : g_bp.verified_guid_fractures) {
            if (e.valid && e.guid_lo == guid_lo && e.guid_hi == guid_hi) {
                slot = &e;
                break;
            }
        }
        if (!slot) {
            slot = &g_bp.verified_guid_fractures[g_bp.verified_guid_cursor % 512u];
            g_bp.verified_guid_cursor = (g_bp.verified_guid_cursor + 1u) % 512u;
        }
        slot->guid_lo = guid_lo;
        slot->guid_hi = guid_hi;
        slot->valid = true;
        slot->has_fracture = has_fracture;
    }
    if (gimmick_idx != 0xFFFFu) {
        VerifiedFractureGimmickEntry* gslot = nullptr;
        for (auto& e : g_bp.verified_gimmick_fractures) {
            if (e.valid && e.gimmick_idx == gimmick_idx) {
                gslot = &e;
                break;
            }
        }
        if (!gslot) {
            gslot = &g_bp.verified_gimmick_fractures[g_bp.verified_gimmick_cursor % 256u];
            g_bp.verified_gimmick_cursor = (g_bp.verified_gimmick_cursor + 1u) % 256u;
        }
        gslot->gimmick_idx = gimmick_idx;
        gslot->valid = true;
        gslot->has_fracture = has_fracture;
    }
}

bool lookup_cached_fracture_geometry(uint64_t guid_lo, uint64_t guid_hi,
                                     uint16_t gimmick_idx) noexcept {
    std::lock_guard<std::mutex> lk(g_bp.fracture_cache_mutex);
    if (guid_lo != 0ULL || guid_hi != 0ULL) {
        for (const auto& e : g_bp.verified_guid_fractures) {
            if (e.valid && e.guid_lo == guid_lo && e.guid_hi == guid_hi) {
                return e.has_fracture;
            }
        }
    }
    if (gimmick_idx != 0xFFFFu) {
        for (const auto& e : g_bp.verified_gimmick_fractures) {
            if (e.valid && e.gimmick_idx == gimmick_idx) {
                return e.has_fracture;
            }
        }
    }
    return false;
}

bool can_unlock_disabled_destructible(std::uintptr_t obj, int32_t unlock_mode) noexcept {
    if (unlock_mode <= 0 || !is_canon_ptr(obj)) return false;
    if (!g_bp.fn_scene_node_get_mesh_comp || !g_bp.fn_mesh_comp_get_active_mesh_data) return false;
    // Always honor cutscene kill-switch and forceUnbreak.
    if (seh_is_cutscene_break_blocked(obj)) return false;

    uint16_t gimmick_idx = 0xFFFFu;
    uint8_t force_unbreak = 1u;
    uint8_t is_broken = 1u;
    uint64_t guid_lo = 0ULL;
    uint64_t guid_hi = 0ULL;
    if (!seh_read_bso_unlock_meta(obj, gimmick_idx, force_unbreak, is_broken, guid_lo, guid_hi)) {
        return false;
    }
    if (force_unbreak != 0u) return false;
    if (is_broken != 0u) return false;

    bool has_node_ref = false;
    bool has_fracture = false;
    if (!seh_probe_bso_fracture_geometry(obj, g_bp.fn_scene_node_get_mesh_comp,
                                         g_bp.fn_mesh_comp_get_active_mesh_data,
                                         has_node_ref, has_fracture)) {
        return false;
    }
    if (has_node_ref) {
        cache_fracture_geometry(guid_lo, guid_hi, gimmick_idx, has_fracture);
    } else {
        // Local server thread calls have null [bso+0x58]; stay synced via client-verified cache.
        has_fracture = lookup_cached_fracture_geometry(guid_lo, guid_hi, gimmick_idx);
    }
    if (!has_fracture) return false;

    if (unlock_mode == 1) {
        // Mode 1 (safe_world_props): static world objects (gimmickIdx == 0xFFFF) with verified
        // fracture geometry are allowed; gimmicks must pass the prefab-path exclusion list.
        if (gimmick_idx != 0xFFFFu) {
            char prefab_path[256]{};
            if (!seh_copy_gimmick_prefab_path(gimmick_idx, g_bp.addr_gimmick_info_mgr,
                                              g_bp.fn_gimmick_info_get_by_row,
                                              g_bp.addr_gimmick_empty_row,
                                              prefab_path, sizeof(prefab_path))) {
                return false;
            }
            if (is_mode1_excluded_prefab_path(prefab_path)) {
                return false;
            }
        }
    }
    return true;
}

bool seh_trigger_break_has_valid_mesh(std::uintptr_t comp,
                                      MeshCompGetActiveMeshDataFn fn_get_md) noexcept {
    if (!is_canon_ptr(comp)) return false;
    __try {
        const auto ref = *reinterpret_cast<const std::uintptr_t*>(comp + 0x28u);
        if (!is_canon_ptr(ref)) return false;
        const auto inner = *reinterpret_cast<const std::uintptr_t*>(ref + 0x08u);
        if (!is_canon_ptr(inner)) return false;
        const std::uintptr_t mesh_comp = inner - 0x28u;
        if (!is_canon_ptr(mesh_comp)) return false;
        if (fn_get_md) {
            const std::uintptr_t md = fn_get_md(mesh_comp);
            if (!is_canon_ptr(md)) return false;
            const auto brk_mesh = *reinterpret_cast<const std::uintptr_t*>(md + 0x3F8u);
            if (!is_canon_ptr(brk_mesh)) return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct BsoDiagSnapshot {
    uint16_t gimmick_idx = 0xFFFFu;
    uint8_t bso_180 = 0xFFu;
    uint8_t bso_183 = 0xFFu;
    uint8_t bso_1d1 = 0xFFu;
    uint8_t bso_1db = 0xFFu;
    uint32_t bso_280 = 0u;
    bool ok = false;
};

BsoDiagSnapshot seh_read_bso_diag_bytes(std::uintptr_t obj) noexcept {
    BsoDiagSnapshot s{};
    if (!is_canon_ptr(obj)) return s;
    __try {
        s.gimmick_idx = *reinterpret_cast<const uint16_t*>(obj + 0xB0u);
        s.bso_180 = *reinterpret_cast<const uint8_t*>(obj + 0x180u);
        s.bso_183 = *reinterpret_cast<const uint8_t*>(obj + 0x183u);
        s.bso_1d1 = *reinterpret_cast<const uint8_t*>(obj + 0x1D1u);
        s.bso_1db = *reinterpret_cast<const uint8_t*>(obj + 0x1DBu);
        s.bso_280 = *reinterpret_cast<const uint32_t*>(obj + 0x280u);
        s.ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        s = BsoDiagSnapshot{};
    }
    return s;
}

uint8_t __fastcall detour_is_unbreakable_or_blocked(std::uintptr_t obj, uint8_t ignore_block_bit0) {
    const auto orig = g_bp.hook_is_unbreakable_or_blocked.original();
    const uint8_t blocked = orig ? orig(obj, ignore_block_bit0) : 1u;
    const int32_t unlock_mode = g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire);
    uint8_t ret = blocked;
    if (blocked != 0u && unlock_mode > 0 && can_unlock_disabled_destructible(obj, unlock_mode)) {
        g_bp.disabled_destructibles_unlocked.fetch_add(1u, std::memory_order_relaxed);
        ret = 0u;
    }
    if (blocked != 0u && g_bp.diag_unbrk_logs.load(std::memory_order_relaxed) < 12u) {
        if (g_bp.diag_unbrk_logs.fetch_add(1u, std::memory_order_relaxed) < 12u) {
            const auto d = seh_read_bso_diag_bytes(obj);
            bool has_node_ref = false;
            bool has_fracture = false;
            if (g_bp.fn_scene_node_get_mesh_comp && g_bp.fn_mesh_comp_get_active_mesh_data) {
                (void)seh_probe_bso_fracture_geometry(obj, g_bp.fn_scene_node_get_mesh_comp,
                                                     g_bp.fn_mesh_comp_get_active_mesh_data,
                                                     has_node_ref, has_fracture);
            }
            char msg[288]{};
            std::snprintf(msg, sizeof(msg),
                          "[DestDiag:Unbrk] obj=%p origBlk=%u unlkMode=%d gIdx=%u node=%u frac=%u b180=%u b1D1=%u b1DB=%u b280=0x%X ign=%u ret=%u",
                          reinterpret_cast<void*>(obj),
                          static_cast<unsigned>(blocked),
                          static_cast<int>(unlock_mode),
                          static_cast<unsigned>(d.gimmick_idx),
                          has_node_ref ? 1u : 0u,
                          has_fracture ? 1u : 0u,
                          static_cast<unsigned>(d.bso_180),
                          static_cast<unsigned>(d.bso_1d1),
                          static_cast<unsigned>(d.bso_1db),
                          static_cast<unsigned>(d.bso_280),
                          static_cast<unsigned>(ignore_block_bit0),
                          static_cast<unsigned>(ret));
            emit_diag_log(msg);
        }
    }
    return ret;
}

uint8_t __fastcall detour_trigger_radial_break(
    std::uintptr_t breakable_mgr, std::uintptr_t instigator_actor, uint64_t owner_key,
    const float* center_xyz, float radius, const void* impulse_desc_90,
    uint8_t attack_level, uint8_t use_dist_falloff) {
    const auto orig = g_bp.hook_trigger_radial_break.original();
    if (!orig) return 0u;
    const int32_t unlock_mode = g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire);
    uint8_t eff_level = attack_level;
    uint8_t eff_falloff = use_dist_falloff;
    if (unlock_mode > 0 && attack_level >= 1u && attack_level <= 10u) {
        // Passing 0xB with use_dist_falloff == 0 wakes BreakNone props past the [bso+0x140]
        // filter without hitting the empty falloff table abort at 0x883B44; per-object Mode 1/2
        // filtering, fracture-mesh verification, forceUnbreak, and TriggerBreak null-guard enforce
        // safety downstream.
        eff_level = 0xBu;
        eff_falloff = 0u;
    }
    return orig(breakable_mgr, instigator_actor, owner_key, center_xyz, radius,
                impulse_desc_90, eff_level, eff_falloff);
}

bool seh_lookup_breakable_info(std::uintptr_t obj, std::uintptr_t addr_mgr,
                               BreakableInfoLookupFn fn_lookup, std::uintptr_t addr_empty,
                               uint8_t& out_break_lv, uint8_t& out_min_lv, uint8_t& out_hp,
                               uint8_t& out_force_unbreak, uint32_t& out_block_flags) noexcept {
    out_break_lv = 0xBu;
    out_min_lv = 0xBu;
    out_hp = 0u;
    out_force_unbreak = 1u;
    out_block_flags = 1u;
    if (!is_canon_ptr(obj) || !is_canon_ptr(addr_mgr) || !fn_lookup) return false;
    __try {
        const uint16_t key = *reinterpret_cast<const uint16_t*>(obj + 0x118u);
        out_force_unbreak = *reinterpret_cast<const uint8_t*>(obj + 0x1DBu);
        out_block_flags = *reinterpret_cast<const uint32_t*>(obj + 0x280u);
        const std::uintptr_t mgr = *reinterpret_cast<const std::uintptr_t*>(addr_mgr);
        if (!is_canon_ptr(mgr)) return false;
        const void* row = fn_lookup(mgr, key);
        if (!row && is_canon_ptr(addr_empty)) {
            row = *reinterpret_cast<const void* const*>(addr_empty);
        }
        const auto row_addr = reinterpret_cast<std::uintptr_t>(row);
        if (!is_canon_ptr(row_addr)) return false;
        out_break_lv = *reinterpret_cast<const uint8_t*>(row_addr + 0x09u);
        out_min_lv = *reinterpret_cast<const uint8_t*>(row_addr + 0x0Au);
        out_hp = *reinterpret_cast<const uint8_t*>(row_addr + 0x0Bu);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_break_lv = 0xBu;
        out_min_lv = 0xBu;
        out_hp = 0u;
        out_force_unbreak = 1u;
        out_block_flags = 1u;
        return false;
    }
}

bool seh_read_gimmick_attack_impulse_table(
    uint16_t gimmick_idx, std::uintptr_t addr_mgr, GimmickInfoGetByRowFn fn_get_row,
    std::uintptr_t addr_empty, std::uintptr_t& out_data, uint32_t& out_count) noexcept {
    out_data = 0;
    out_count = 0u;
    if (gimmick_idx == 0xFFFFu || !is_canon_ptr(addr_mgr) || !fn_get_row) return false;
    __try {
        const std::uintptr_t mgr = *reinterpret_cast<const std::uintptr_t*>(addr_mgr);
        if (!is_canon_ptr(mgr)) return false;
        const void* row = fn_get_row(mgr, static_cast<uint32_t>(gimmick_idx));
        if (!row && is_canon_ptr(addr_empty)) {
            row = *reinterpret_cast<const void* const*>(addr_empty);
        }
        const auto row_addr = reinterpret_cast<std::uintptr_t>(row);
        if (!is_canon_ptr(row_addr)) return false;
        const std::uintptr_t data = *reinterpret_cast<const std::uintptr_t*>(row_addr + 0xD0u);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(row_addr + 0xD8u);
        if (!is_canon_ptr(data) || count == 0u || count > 256u) return false;
        out_data = data;
        out_count = count;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_data = 0;
        out_count = 0u;
        return false;
    }
}

bool seh_gimmick_has_attack_impulse_complete_data(
    uint16_t gimmick_idx, std::uintptr_t addr_mgr,
    GimmickInfoGetByRowFn fn_get_row, std::uintptr_t addr_empty) noexcept {
    std::uintptr_t data = 0;
    uint32_t count = 0u;
    if (!seh_read_gimmick_attack_impulse_table(
            gimmick_idx, addr_mgr, fn_get_row, addr_empty, data, count)) {
        return false;
    }
    __try {
        for (uint32_t i = 0u; i < count; ++i) {
            const std::uintptr_t entry = data + static_cast<std::uintptr_t>(i) * 8u;
            if (*reinterpret_cast<const uint32_t*>(entry + 4u) > 0u) {
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool is_progressive_heavy_chip_candidate(std::uintptr_t obj, uint8_t attack_level,
                                         uint8_t ignore_block_bit0,
                                         uint8_t& out_brk, int32_t& out_eff_req_lv,
                                         uint64_t& out_guid_lo, uint64_t& out_guid_hi) noexcept {
    out_brk = 0xBu;
    out_eff_req_lv = 0xB;
    out_guid_lo = 0ULL;
    out_guid_hi = 0ULL;
    if (!is_progressive_heavy_chip_active() || attack_level < 1u || attack_level >= 0xBu) {
        return false;
    }
    uint8_t brk = 0xBu, min_lv = 0xBu, hp = 0u, force_unbrk = 1u;
    uint32_t block_flags = 1u;
    if (!seh_lookup_breakable_info(
            obj, g_bp.addr_breakable_info_mgr, g_bp.fn_breakable_info_lookup,
            g_bp.addr_breakable_empty_row, brk, min_lv, hp, force_unbrk, block_flags)) {
        return false;
    }
    if (brk < 4u || brk > 10u || min_lv < 0xBu || hp != 0u || force_unbrk != 0u) {
        return false;
    }
    const int32_t frag = std::clamp(g_bp.destruction_fragility.load(std::memory_order_acquire), 0, 10);
    const int32_t eff_req_lv = (std::max)(0, static_cast<int32_t>(brk) - frag);
    if (eff_req_lv <= static_cast<int32_t>(attack_level)) {
        return false;
    }
    uint16_t gimmick_idx = 0xFFFFu;
    uint8_t meta_force_unbrk = 1u, is_broken = 1u;
    uint64_t guid_lo = 0ULL, guid_hi = 0ULL;
    if (!seh_read_bso_unlock_meta(obj, gimmick_idx, meta_force_unbrk, is_broken, guid_lo, guid_hi) ||
        is_broken != 0u || meta_force_unbrk != 0u) {
        return false;
    }
    // PF-116: tool-gated gathering gimmicks (collectable trees, mineral/ore nodes) with
    // _attackImpulseCompleteData (GimmickInfo + 0xD0) must complete through AddAttackImpulseCount
    // (ID 6232) rather than synthetic TryApplyAttackImpulse chipping.
    if (gimmick_idx != 0xFFFFu &&
        seh_gimmick_has_attack_impulse_complete_data(
            gimmick_idx, g_bp.addr_gimmick_info_mgr,
            g_bp.fn_gimmick_info_get_by_row, g_bp.addr_gimmick_empty_row)) {
        return false;
    }
    if (seh_is_cutscene_break_blocked(obj)) {
        return false;
    }
    if (g_bp.fn_is_unbreakable_or_blocked &&
        seh_call_is_unbreakable_or_blocked(
            g_bp.fn_is_unbreakable_or_blocked, obj, ignore_block_bit0) != 0u) {
        return false;
    }
    out_brk = brk;
    out_eff_req_lv = eff_req_lv;
    out_guid_lo = guid_lo;
    out_guid_hi = guid_hi;
    return true;
}

bool seh_lookup_gimmick_required_impulse_count(
    std::uintptr_t obj, uint32_t tag_hash, std::uintptr_t addr_mgr,
    GimmickInfoGetByRowFn fn_get_row, std::uintptr_t addr_empty,
    uint32_t& out_required) noexcept {
    out_required = 0u;
    if (!is_canon_ptr(obj)) return false;
    uint16_t gimmick_idx = 0xFFFFu;
    __try {
        gimmick_idx = *reinterpret_cast<const uint16_t*>(obj + 0xB0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    std::uintptr_t data = 0;
    uint32_t count = 0u;
    if (!seh_read_gimmick_attack_impulse_table(
            gimmick_idx, addr_mgr, fn_get_row, addr_empty, data, count)) {
        return false;
    }
    __try {
        bool found = false;
        uint32_t req = 0u;
        for (uint32_t i = 0u; i < count; ++i) {
            const std::uintptr_t entry = data + static_cast<std::uintptr_t>(i) * 8u;
            if (*reinterpret_cast<const uint32_t*>(entry) == tag_hash) {
                found = true;
                req = *reinterpret_cast<const uint32_t*>(entry + 4u);
            }
        }
        if (found && req > 0u) {
            out_required = req;
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_required = 0u;
        return false;
    }
}

bool seh_boost_gimmick_impulse_count(std::uintptr_t obj, uint32_t tag_hash,
                                     uint32_t bonus, uint32_t max_count,
                                     uint32_t& out_updated) noexcept {
    if (!is_canon_ptr(obj) || bonus == 0u || max_count == 0u) return false;
    __try {
        const std::uintptr_t data = *reinterpret_cast<const std::uintptr_t*>(obj + 0x130u);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(obj + 0x138u);
        if (!is_canon_ptr(data) || count == 0u || count > 256u) return false;
        for (uint32_t i = 0u; i < count; ++i) {
            const std::uintptr_t entry = data + static_cast<std::uintptr_t>(i) * 8u;
            if (*reinterpret_cast<const uint32_t*>(entry) == tag_hash) {
                const uint32_t cur = *reinterpret_cast<const uint32_t*>(entry + 4u);
                if (cur >= max_count) return false;
                const uint32_t room = max_count - cur;
                const uint32_t add = (bonus < room) ? bonus : room;
                if (add == 0u) return false;
                const uint32_t next = cur + add;
                *reinterpret_cast<uint32_t*>(entry + 4u) = next;
                out_updated = next;
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint8_t __fastcall detour_get_required_break_level(std::uintptr_t obj) {
    const auto orig = g_bp.hook_breakable.original();
    const uint8_t orig_lv = orig ? orig(obj) : 0xBu;
    const bool easy = g_bp.destruction_easy_shatter.load(std::memory_order_acquire) ||
                      g_bp.destruction_one_hit_destroy.load(std::memory_order_acquire);
    const int32_t frag = g_bp.destruction_fragility.load(std::memory_order_acquire);
    const int32_t boost = easy ? 10 : std::clamp(frag, 0, 10);
    if (orig_lv >= 0xBu) {
        const int32_t unlock_mode = g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire);
        if (unlock_mode > 0 && can_unlock_disabled_destructible(obj, unlock_mode)) {
            return (boost > 0) ? 0u : 1u;
        }
        return orig_lv;
    }
    if (orig_lv == 0u) return orig_lv;
    if (boost <= 0) return orig_lv;
    g_bp.breakable_checks_boosted.fetch_add(1u, std::memory_order_relaxed);
    const int32_t reduced = static_cast<int32_t>(orig_lv) - boost;
    return static_cast<uint8_t>(reduced < 0 ? 0 : reduced);
}

uint8_t __fastcall detour_is_level_breakable(std::uintptr_t obj, uint8_t attack_level) {
    const auto orig = g_bp.hook_is_breakable.original();
    if (!orig) return 0u;
    const bool easy = g_bp.destruction_easy_shatter.load(std::memory_order_acquire);
    const bool one_hit = g_bp.destruction_one_hit_destroy.load(std::memory_order_acquire);
    const int32_t frag = std::clamp(g_bp.destruction_fragility.load(std::memory_order_acquire), 0, 10);
    const int32_t unlock_mode = g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire);
    uint8_t ret = 0u;
    if (easy || (one_hit && attack_level > 0u && attack_level < 0xBu)) {
        g_bp.breakable_checks_boosted.fetch_add(1u, std::memory_order_relaxed);
        // Static unbreakable geometry (required level 0xB) still returns 0 unless unlocked.
        ret = orig(obj, 10u);
    } else if (frag > 0 && attack_level < 0xBu) {
        uint8_t eff_level = attack_level;
        if (g_bp.hook_breakable.original()) {
            // GetRequiredBreakLevel already subtracts `frag`; only lift attack_level == 0
            // when fragility lowered the prop's required level to 0.
            if (eff_level == 0u && detour_get_required_break_level(obj) == 0u) {
                eff_level = 1u;
            }
        } else {
            eff_level = static_cast<uint8_t>(std::clamp(static_cast<int32_t>(attack_level) + frag, 1, 10));
        }
        if (eff_level != attack_level) {
            g_bp.breakable_checks_boosted.fetch_add(1u, std::memory_order_relaxed);
        }
        ret = orig(obj, eff_level);
    } else {
        ret = orig(obj, attack_level);
    }
    if (ret == 0u && !one_hit && !easy) {
        uint8_t chip_brk = 0xBu;
        int32_t chip_req_lv = 0xB;
        uint64_t guid_lo = 0ULL, guid_hi = 0ULL;
        if (is_progressive_heavy_chip_candidate(
                obj, attack_level, 0u, chip_brk, chip_req_lv, guid_lo, guid_hi)) {
            g_bp.breakable_checks_boosted.fetch_add(1u, std::memory_order_relaxed);
            return 1u;
        }
    }
    if (ret == 0u && unlock_mode > 0 && attack_level > 0u && attack_level < 0xBu &&
        can_unlock_disabled_destructible(obj, unlock_mode)) {
        return 1u;
    }
    return ret;
}

uint8_t __fastcall detour_check_breakable_gimmick(std::uintptr_t obj, uint8_t attack_level) {
    const auto orig = g_bp.hook_check_breakable_gimmick.original();
    if (!orig) return 0u;
    const bool one_hit = g_bp.destruction_one_hit_destroy.load(std::memory_order_acquire);
    const bool easy = g_bp.destruction_easy_shatter.load(std::memory_order_acquire);
    const int32_t frag = std::clamp(g_bp.destruction_fragility.load(std::memory_order_acquire), 0, 10);
    const int32_t unlock_mode = g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire);
    uint8_t eff_level = attack_level;
    if (one_hit || easy) {
        if (attack_level == 0u || attack_level >= 0xBu) {
            uint8_t brk = 0xBu, min_lv = 0xBu, hp = 0u, force_unbrk = 1u;
            uint32_t block_flags = 1u;
            if (easy &&
                seh_lookup_breakable_info(obj, g_bp.addr_breakable_info_mgr,
                                          g_bp.fn_breakable_info_lookup,
                                          g_bp.addr_breakable_empty_row,
                                          brk, min_lv, hp, force_unbrk, block_flags) &&
                force_unbrk == 0u && (brk < 0xBu || min_lv < 0xBu)) {
                eff_level = 10u;
            }
        } else {
            eff_level = 10u;
        }
    } else if (frag > 0 && attack_level > 0u && attack_level < 0xBu) {
        eff_level = static_cast<uint8_t>(std::clamp(static_cast<int32_t>(attack_level) + frag, 1, 10));
    }
    if (eff_level != attack_level) {
        g_bp.breakable_checks_boosted.fetch_add(1u, std::memory_order_relaxed);
    }
    const uint8_t ret = orig(obj, eff_level);
    if (ret == 0u && !one_hit && !easy) {
        uint8_t chip_brk = 0xBu;
        int32_t chip_req_lv = 0xB;
        uint64_t guid_lo = 0ULL, guid_hi = 0ULL;
        if (is_progressive_heavy_chip_candidate(
                obj, attack_level, 0u, chip_brk, chip_req_lv, guid_lo, guid_hi)) {
            g_bp.breakable_checks_boosted.fetch_add(1u, std::memory_order_relaxed);
            return 1u;
        }
    }
    if (ret == 0u && unlock_mode > 0 && attack_level > 0u && attack_level < 0xBu) {
        uint8_t is_broken = 1u;
        if (seh_read_u8(obj + 0x183u, is_broken) && is_broken == 0u &&
            can_unlock_disabled_destructible(obj, unlock_mode)) {
            return 1u;
        }
    }
    return ret;
}

uint8_t __fastcall detour_try_apply_attack_impulse(
    std::uintptr_t obj, uint32_t arg1, uint32_t arg2, uint8_t attack_level,
    uint8_t break_mode, const uint32_t* attacker_id_ptr, uint64_t ctx_key,
    uint8_t allow_accum, uint8_t sub_flag, uint8_t* out_did_accum,
    const uint32_t* extra_id_ptr, uint8_t ignore_block_bit0) {
    const auto orig = g_bp.hook_try_attack_impulse.original();
    if (!orig) return 0u;

    const bool one_hit = g_bp.destruction_one_hit_destroy.load(std::memory_order_acquire);
    const bool easy = g_bp.destruction_easy_shatter.load(std::memory_order_acquire);
    const float dmg_scale = std::clamp(
        g_bp.destruction_damage_scale.load(std::memory_order_acquire), 0.1f, 100.0f);

    auto emit_try_diag = [&](const char* path_tag, uint8_t ret_val) {
        const uint32_t cur = g_bp.diag_try_atk_logs.load(std::memory_order_relaxed);
        const bool is_break = (ret_val != 0u);
        if (cur >= (is_break ? 20u : 15u)) return;
        if (g_bp.diag_try_atk_logs.fetch_add(1u, std::memory_order_relaxed) >= (is_break ? 20u : 15u)) {
            return;
        }
        uint8_t brk = 0xFFu, min_lv = 0xFFu, hp = 0u, fu = 0u;
        uint32_t bflags = 0u;
        (void)seh_lookup_breakable_info(
            obj, g_bp.addr_breakable_info_mgr, g_bp.fn_breakable_info_lookup,
            g_bp.addr_breakable_empty_row, brk, min_lv, hp, fu, bflags);
        const auto d = seh_read_bso_diag_bytes(obj);
        const int32_t frag = std::clamp(g_bp.destruction_fragility.load(std::memory_order_acquire), 0, 10);
        char msg[360]{};
        std::snprintf(msg, sizeof(msg),
                      "[DestDiag:TryAtk] tag=%s obj=%p gIdx=%u brk=%u min=%u hp=%u atk=%u mode=%u acc=%u ign0=%u b180=%u b183=%u b1D1=%u b1DB=%u b280=0x%X 1hit=%u easy=%u dmg=%.2f frag=%d ret=%u",
                      path_tag ? path_tag : "unk",
                      reinterpret_cast<void*>(obj),
                      static_cast<unsigned>(d.gimmick_idx),
                      static_cast<unsigned>(brk),
                      static_cast<unsigned>(min_lv),
                      static_cast<unsigned>(hp),
                      static_cast<unsigned>(attack_level),
                      static_cast<unsigned>(break_mode),
                      static_cast<unsigned>(allow_accum),
                      static_cast<unsigned>(ignore_block_bit0),
                      static_cast<unsigned>(d.bso_180),
                      static_cast<unsigned>(d.bso_183),
                      static_cast<unsigned>(d.bso_1d1),
                      static_cast<unsigned>(d.bso_1db),
                      static_cast<unsigned>(d.bso_280),
                      one_hit ? 1u : 0u,
                      easy ? 1u : 0u,
                      static_cast<double>(dmg_scale),
                      static_cast<int>(frag),
                      static_cast<unsigned>(ret_val));
        emit_diag_log(msg);
    };

    if (one_hit) {
        if ((attack_level > 0u && attack_level < 0xBu) ||
            (easy && (attack_level == 0u || attack_level == 0xBu))) {
            g_bp.attack_impulses_boosted.fetch_add(1u, std::memory_order_relaxed);
            // Passes attack_level = 10 to take the game's native instant-break path inside its
            // own write lock; IsUnbreakableOrBlocked (0xBCBA500) still rejects static 0xB geometry.
            const uint8_t ret = orig(obj, arg1, arg2, 10u, break_mode, attacker_id_ptr, ctx_key,
                                     allow_accum, sub_flag, out_did_accum, extra_id_ptr, ignore_block_bit0);
            emit_try_diag("1hit", ret);
            return ret;
        }
        const uint8_t ret = orig(obj, arg1, arg2, attack_level, break_mode, attacker_id_ptr, ctx_key,
                                 allow_accum, sub_flag, out_did_accum, extra_id_ptr, ignore_block_bit0);
        emit_try_diag("1hit_pass", ret);
        return ret;
    }

    // PF-108: heavy no-HP structures (BreakRotationBash / BreakBomb / BreakCannon: req 4..10,
    // minLv = 0xB, hp = 0) never chip under normal attacks (attack_level = 3) in vanilla. When
    // destruction features are active without 1-hit/Easy Shatter, track multi-hit chip damage so
    // towers, barricades, and siege gear break over several weapon hits without forcing 1-hit mode.
    if (!easy && break_mode <= 1u) {
        uint8_t brk = 0xBu;
        int32_t eff_req_lv = 0xB;
        uint64_t guid_lo = 0ULL, guid_hi = 0ULL;
        if (is_progressive_heavy_chip_candidate(
                obj, attack_level, ignore_block_bit0, brk, eff_req_lv, guid_lo, guid_hi)) {
            const float target_hp = static_cast<float>(std::clamp(eff_req_lv * 2 - 3, 6, 20));
            const float raw_hit_dmg = (std::max)(0.5f, static_cast<float>(attack_level) * dmg_scale);
            // Cap single-hit chip damage while One-Hit Destroy and Easy Shatter are off so
            // heavy structures (eff_req_lv > atk) always take at least 2 hits even at high dmg_scale.
            const float hit_dmg = (std::min)(raw_hit_dmg, target_hp * 0.5f);
            bool broke = false;
            if (apply_synthetic_heavy_chip(obj, guid_lo, guid_hi, hit_dmg, target_hp, GetTickCount64(), broke)) {
                g_bp.attack_impulses_boosted.fetch_add(1u, std::memory_order_relaxed);
            }
            if (broke) {
                const uint8_t ret = orig(obj, arg1, arg2, 10u, break_mode, attacker_id_ptr, ctx_key,
                                         allow_accum, sub_flag, out_did_accum, extra_id_ptr, ignore_block_bit0);
                emit_try_diag("chip_brk", ret);
                return ret;
            }
            if (out_did_accum != nullptr) {
                (void)seh_write_u8(reinterpret_cast<std::uintptr_t>(out_did_accum), 1u);
            }
            emit_try_diag("chip", 0u);
            return 0u;
        }
    }

    if (dmg_scale < 0.999f && attack_level > 0u && attack_level < 0xBu) {
        const uint8_t scaled_lv = static_cast<uint8_t>(
            std::clamp(static_cast<int32_t>(std::lround(static_cast<float>(attack_level) * dmg_scale)), 1, 10));
        const uint8_t ret = orig(obj, arg1, arg2, scaled_lv, break_mode, attacker_id_ptr, ctx_key,
                                 allow_accum, sub_flag, out_did_accum, extra_id_ptr, ignore_block_bit0);
        emit_try_diag("scaled_down", ret);
        return ret;
    }

    uint8_t broken = orig(obj, arg1, arg2, attack_level, break_mode, attacker_id_ptr, ctx_key,
                          allow_accum, sub_flag, out_did_accum, extra_id_ptr, ignore_block_bit0);
    if (broken != 0u || dmg_scale <= 1.001f || allow_accum == 0u || out_did_accum == nullptr ||
        attack_level == 0u || attack_level >= 0xBu) {
        emit_try_diag("orig", broken);
        return broken;
    }

    uint8_t did_accum = 0u;
    if (!seh_read_u8(reinterpret_cast<std::uintptr_t>(out_did_accum), did_accum) || did_accum == 0u) {
        emit_try_diag("no_accum", broken);
        return broken;
    }

    const int32_t extra_hits = std::clamp(static_cast<int32_t>(std::lround(dmg_scale)) - 1, 0, 255);
    if (extra_hits <= 0) {
        emit_try_diag("no_extra", broken);
        return broken;
    }

    g_bp.attack_impulses_boosted.fetch_add(1u, std::memory_order_relaxed);
    uint8_t brk = 0xBu, min_lv = 0xBu, hp = 0u, force_unbrk = 1u;
    uint32_t block_flags = 1u;
    const bool have_info = seh_lookup_breakable_info(
        obj, g_bp.addr_breakable_info_mgr, g_bp.fn_breakable_info_lookup,
        g_bp.addr_breakable_empty_row, brk, min_lv, hp, force_unbrk, block_flags);

    for (int32_t i = 0; i < extra_hits && broken == 0u; ++i) {
        uint8_t cur_accum = 0u;
        const bool have_cur = seh_read_u8(obj + 0x181u, cur_accum);
        const int32_t next_sum = static_cast<int32_t>(cur_accum) + static_cast<int32_t>(attack_level);
        if (have_cur && ((have_info && hp > 0u && next_sum >= static_cast<int32_t>(hp)) || next_sum >= 256)) {
            // Prevents uint8 wraparound in `add byte ptr [rbx+0x181], sil` by taking native instant-break.
            broken = orig(obj, arg1, arg2, 10u, break_mode, attacker_id_ptr, ctx_key,
                          allow_accum, sub_flag, out_did_accum, extra_id_ptr, ignore_block_bit0);
            break;
        }
        broken = orig(obj, arg1, arg2, attack_level, break_mode, attacker_id_ptr, ctx_key,
                      allow_accum, sub_flag, out_did_accum, extra_id_ptr, ignore_block_bit0);
        uint8_t step_accum = 0u;
        if (broken != 0u ||
            !seh_read_u8(reinterpret_cast<std::uintptr_t>(out_did_accum), step_accum) ||
            step_accum == 0u) {
            break;
        }
    }
    emit_try_diag("scaled_up", broken);
    return broken;
}

uint32_t __fastcall detour_add_attack_impulse_count(std::uintptr_t obj, uint32_t tag_hash) {
    const auto orig = g_bp.hook_add_impulse_count.original();
    const uint32_t count = orig ? orig(obj, tag_hash) : 0u;
    if (count == 0u || !is_canon_ptr(obj)) return count;

    const bool one_hit = g_bp.destruction_one_hit_destroy.load(std::memory_order_acquire);
    const float dmg_scale = std::clamp(
        g_bp.destruction_damage_scale.load(std::memory_order_acquire), 0.1f, 100.0f);
    uint32_t bonus = 0u;
    if (one_hit) {
        bonus = 999u;
    } else if (dmg_scale > 1.001f) {
        const int32_t extra = std::clamp(static_cast<int32_t>(std::lround(dmg_scale)) - 1, 0, 255);
        bonus = static_cast<uint32_t>(extra);
    }
    if (bonus > 0u) {
        uint32_t required_count = 0u;
        if (seh_lookup_gimmick_required_impulse_count(
                obj, tag_hash, g_bp.addr_gimmick_info_mgr, g_bp.fn_gimmick_info_get_by_row,
                g_bp.addr_gimmick_empty_row, required_count) &&
            required_count > 0u && count < required_count) {
            uint32_t updated = count;
            if (seh_boost_gimmick_impulse_count(obj, tag_hash, bonus, required_count, updated)) {
                g_bp.attack_impulses_boosted.fetch_add(1u, std::memory_order_relaxed);
                return updated;
            }
        }
    }
    return count;
}

uint8_t __fastcall detour_try_apply_physics_break(
    std::uintptr_t obj, float divisor, float threshold, float impulse,
    float mult, const uint32_t* attacker_id_ptr, uint8_t flag) {
    const auto orig = g_bp.hook_try_physics_break.original();
    if (!orig) return 0u;
    const bool one_hit = g_bp.destruction_one_hit_destroy.load(std::memory_order_acquire);
    const float scale = std::clamp(
        g_bp.destruction_chain_reaction_scale.load(std::memory_order_acquire), 0.1f, 20.0f);
    float eff_threshold = threshold;
    if (std::isfinite(threshold) && threshold > 0.0f) {
        if (one_hit) {
            // IsUnbreakableOrBlocked (0xBCBA500) still runs before the threshold check,
            // preserving static 0xB world geometry.
            eff_threshold = (std::min)(threshold * 0.001f, 0.001f);
            g_bp.attack_impulses_boosted.fetch_add(1u, std::memory_order_relaxed);
        } else if (std::fabs(scale - 1.0f) > 1e-3f) {
            eff_threshold = threshold / scale;
        }
    }
    return orig(obj, divisor, eff_threshold, impulse, mult, attacker_id_ptr, flag);
}

uint8_t __fastcall detour_try_apply_physics_break_preset(
    std::uintptr_t obj, float threshold, float delta_vel, uint32_t unused_r9, uint8_t flag) {
    const auto orig = g_bp.hook_try_physics_break_preset.original();
    if (!orig) return 0u;
    const bool one_hit = g_bp.destruction_one_hit_destroy.load(std::memory_order_acquire);
    const float scale = std::clamp(
        g_bp.destruction_chain_reaction_scale.load(std::memory_order_acquire), 0.1f, 20.0f);
    float eff_threshold = threshold;
    if (std::isfinite(threshold) && threshold > 0.0f) {
        if (one_hit) {
            eff_threshold = (std::min)(threshold * 0.001f, 0.001f);
            g_bp.attack_impulses_boosted.fetch_add(1u, std::memory_order_relaxed);
        } else if (std::fabs(scale - 1.0f) > 1e-3f) {
            eff_threshold = threshold / scale;
        }
    }
    return orig(obj, eff_threshold, delta_vel, unused_r9, flag);
}

void __fastcall detour_trigger_break(std::uintptr_t comp, std::uintptr_t break_req,
                                     uint8_t flag, std::uintptr_t filter_body);

bool ensure_breakable_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_breakable_info_addrs_locked();
    if (g_bp.breakable_ready) return true;
    if (g_bp.breakable_attempted) {
        error = g_bp.breakable_err;
        return false;
    }
    g_bp.breakable_attempted = true;
    bool any_ok = false;
    std::string last_err;
    if (cdal_build_supports(cdal::ids::AttackImpulse::GetRequiredBreakLevel, 0)) {
        std::string h_err;
        if (g_bp.hook_breakable.install(cdal::ids::AttackImpulse::GetRequiredBreakLevel,
                                        &detour_get_required_break_level,
                                        {"BSX.Lua.Physics.Breakable", 0}, &h_err)) {
            any_ok = true;
        } else if (!h_err.empty()) {
            last_err = h_err;
        }
    } else {
        last_err = "AttackImpulse::GetRequiredBreakLevel unavailable on this build";
    }
    if (cdal_build_supports(cdal::ids::AttackImpulse::IsLevelBreakable, 0)) {
        std::string h_err;
        if (g_bp.hook_is_breakable.install(cdal::ids::AttackImpulse::IsLevelBreakable,
                                           &detour_is_level_breakable,
                                           {"BSX.Lua.Physics.IsLevelBreakable", 0}, &h_err)) {
            any_ok = true;
        } else if (last_err.empty() && !h_err.empty()) {
            last_err = h_err;
        }
    }
    if (cdal_build_supports(cdal::ids::BreakableSceneObject::CheckBreakableGimmick, 0)) {
        std::string h_err;
        if (g_bp.hook_check_breakable_gimmick.install(
                cdal::ids::BreakableSceneObject::CheckBreakableGimmick,
                &detour_check_breakable_gimmick,
                {"BSX.Lua.Physics.CheckBreakableGimmick", 0}, &h_err)) {
            any_ok = true;
        } else if (last_err.empty() && !h_err.empty()) {
            last_err = h_err;
        }
    }
    // Install TriggerBreak (6226) here as well so PF-097 mesh crash protection, overlay
    // brk= telemetry, and [DestDiag:TrigBrk] stay active on default settings without requiring
    // Unlock Disabled Destructibles.
    if (!g_bp.hook_trigger_break && cdal_build_supports(cdal::ids::Destruction::TriggerBreak, 0)) {
        std::string h_err;
        if (g_bp.hook_trigger_break.install(cdal::ids::Destruction::TriggerBreak,
                                            &detour_trigger_break,
                                            {"BSX.Lua.Physics.TriggerBreak", 0}, &h_err)) {
            any_ok = true;
        } else if (last_err.empty() && !h_err.empty()) {
            last_err = h_err;
        }
    }
    if (!any_ok) {
        g_bp.breakable_err = last_err.empty() ? "failed hooking breakable attack-level checks" : last_err;
        error = g_bp.breakable_err;
        return false;
    }
    g_bp.breakable_ready = true;
    return true;
}

bool ensure_prop_hp_hooks(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_breakable_info_addrs_locked();
    if (g_bp.prop_hp_ready) return true;
    if (g_bp.prop_hp_attempted) {
        error = g_bp.prop_hp_err;
        return false;
    }
    g_bp.prop_hp_attempted = true;
    bool any_ok = false;
    std::string last_err;
    if (cdal_build_supports(cdal::ids::BreakableSceneObject::TryApplyAttackImpulse, 0)) {
        std::string h_err;
        if (g_bp.hook_try_attack_impulse.install(
                cdal::ids::BreakableSceneObject::TryApplyAttackImpulse,
                &detour_try_apply_attack_impulse,
                {"BSX.Lua.Physics.TryApplyAttackImpulse", 0}, &h_err)) {
            any_ok = true;
        } else if (!h_err.empty()) {
            last_err = h_err;
        }
    } else {
        last_err = "BreakableSceneObject::TryApplyAttackImpulse unavailable on this build";
    }
    if (cdal_build_supports(cdal::ids::BreakableSceneObject::AddAttackImpulseCount, 0)) {
        std::string h_err;
        if (g_bp.hook_add_impulse_count.install(
                cdal::ids::BreakableSceneObject::AddAttackImpulseCount,
                &detour_add_attack_impulse_count,
                {"BSX.Lua.Physics.AddAttackImpulseCount", 0}, &h_err)) {
            any_ok = true;
        } else if (last_err.empty() && !h_err.empty()) {
            last_err = h_err;
        }
    }
    if (!any_ok) {
        g_bp.prop_hp_err = last_err.empty() ? "failed hooking prop-HP destruction functions" : last_err;
        error = g_bp.prop_hp_err;
        return false;
    }
    g_bp.prop_hp_ready = true;
    return true;
}

bool ensure_destruction_fx_hooks(std::string& error);

bool ensure_unlock_disabled_hooks(std::string& error) {
    {
        std::string e1, e2, e3;
        (void)ensure_breakable_hook(e1);
        (void)ensure_prop_hp_hooks(e2);
        (void)ensure_destruction_fx_hooks(e3);
    }
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_breakable_info_addrs_locked();
    if (g_bp.unlock_disabled_ready) return true;
    if (g_bp.unlock_disabled_attempted) {
        error = g_bp.unlock_disabled_err;
        return false;
    }
    g_bp.unlock_disabled_attempted = true;
    if (!g_bp.fn_scene_node_get_mesh_comp || !g_bp.fn_mesh_comp_get_active_mesh_data) {
        g_bp.unlock_disabled_err = "SceneNode::GetMeshComponent or MeshComponent::GetActiveMeshData unavailable on this build";
        error = g_bp.unlock_disabled_err;
        return false;
    }
    if (!cdal_build_supports(cdal::ids::BreakableSceneObject::IsUnbreakableOrBlocked, 0)) {
        g_bp.unlock_disabled_err = "BreakableSceneObject::IsUnbreakableOrBlocked unavailable on this build";
        error = g_bp.unlock_disabled_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_is_unbreakable_or_blocked.install(
            cdal::ids::BreakableSceneObject::IsUnbreakableOrBlocked,
            &detour_is_unbreakable_or_blocked,
            {"BSX.Lua.Physics.IsUnbreakableOrBlocked", 0}, &h_err)) {
        g_bp.unlock_disabled_err = h_err.empty()
            ? "failed hooking BreakableSceneObject::IsUnbreakableOrBlocked" : h_err;
        error = g_bp.unlock_disabled_err;
        return false;
    }
    if (cdal_build_supports(cdal::ids::BreakableSceneObjectManager::TriggerRadialBreak, 0)) {
        std::string r_err;
        (void)g_bp.hook_trigger_radial_break.install(
            cdal::ids::BreakableSceneObjectManager::TriggerRadialBreak,
            &detour_trigger_radial_break,
            {"BSX.Lua.Physics.TriggerRadialBreak", 0}, &r_err);
    }
    g_bp.unlock_disabled_ready = true;
    return true;
}

bool ensure_chain_reaction_hooks(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    if (g_bp.chain_reaction_ready) return true;
    if (g_bp.chain_reaction_attempted) {
        error = g_bp.chain_reaction_err;
        return false;
    }
    g_bp.chain_reaction_attempted = true;
    bool any_ok = false;
    std::string last_err;
    if (cdal_build_supports(cdal::ids::BreakableSceneObject::TryApplyPhysicsBreak, 0)) {
        std::string h_err;
        if (g_bp.hook_try_physics_break.install(
                cdal::ids::BreakableSceneObject::TryApplyPhysicsBreak,
                &detour_try_apply_physics_break,
                {"BSX.Lua.Physics.TryApplyPhysicsBreak", 0}, &h_err)) {
            any_ok = true;
        } else if (!h_err.empty()) {
            last_err = h_err;
        }
    } else {
        last_err = "BreakableSceneObject::TryApplyPhysicsBreak unavailable on this build";
    }
    if (cdal_build_supports(cdal::ids::BreakableSceneObject::TryApplyPhysicsBreakByPreset, 0)) {
        std::string h_err;
        if (g_bp.hook_try_physics_break_preset.install(
                cdal::ids::BreakableSceneObject::TryApplyPhysicsBreakByPreset,
                &detour_try_apply_physics_break_preset,
                {"BSX.Lua.Physics.TryApplyPhysicsBreakPreset", 0}, &h_err)) {
            any_ok = true;
        } else if (last_err.empty() && !h_err.empty()) {
            last_err = h_err;
        }
    }
    if (!any_ok) {
        g_bp.chain_reaction_err = last_err.empty()
            ? "failed hooking chain-reaction physics break functions" : last_err;
        error = g_bp.chain_reaction_err;
        return false;
    }
    g_bp.chain_reaction_ready = true;
    return true;
}

void resolve_chain_reaction_globals_locked() noexcept {
    if (g_bp.chain_globals_resolved) return;
    g_bp.chain_globals_resolved = true;
    if (cdal_build_supports(cdal::ids::Destruction::PhysicsBreakDeltaVelThreshold, 0)) {
        g_bp.addr_phys_break_delta_vel = cdal_address(cdal::ids::Destruction::PhysicsBreakDeltaVelThreshold);
    }
    if (cdal_build_supports(cdal::ids::Destruction::CompoundFractureSpreadEnabled, 0)) {
        g_bp.addr_compound_spread_enabled = cdal_address(cdal::ids::Destruction::CompoundFractureSpreadEnabled);
    }
    if (cdal_build_supports(cdal::ids::Destruction::CompoundFractureSpreadDivisor, 0)) {
        g_bp.addr_compound_spread_divisor = cdal_address(cdal::ids::Destruction::CompoundFractureSpreadDivisor);
    }
}

void apply_chain_reaction_globals_locked(float scale) noexcept {
    resolve_chain_reaction_globals_locked();
    const float s = std::clamp(scale, 0.1f, 20.0f);
    const bool is_default = std::fabs(s - 1.0f) <= 1e-3f;
    if (g_bp.addr_phys_break_delta_vel) {
        if (!g_bp.orig_phys_break_delta_vel_saved) {
            float v = 7.668116f;
            if (seh_read_f32(g_bp.addr_phys_break_delta_vel, v) && v > 0.0f) {
                g_bp.orig_phys_break_delta_vel = v;
                g_bp.orig_phys_break_delta_vel_saved = true;
            }
        }
        if (g_bp.orig_phys_break_delta_vel_saved) {
            const float desired = is_default ? g_bp.orig_phys_break_delta_vel
                                             : (g_bp.orig_phys_break_delta_vel / s);
            if (seh_write_f32(g_bp.addr_phys_break_delta_vel, desired)) {
                g_bp.dirty_phys_break_delta_vel = !is_default;
            }
        }
    }
    if (g_bp.addr_compound_spread_enabled) {
        if (!g_bp.orig_compound_spread_enabled_saved) {
            uint8_t v = 1u;
            if (seh_read_u8(g_bp.addr_compound_spread_enabled, v)) {
                g_bp.orig_compound_spread_enabled = v;
                g_bp.orig_compound_spread_enabled_saved = true;
            }
        }
        if (g_bp.orig_compound_spread_enabled_saved) {
            const uint8_t desired = (s > 1.001f) ? 1u : g_bp.orig_compound_spread_enabled;
            if (seh_write_u8(g_bp.addr_compound_spread_enabled, desired)) {
                g_bp.dirty_compound_spread_enabled = (desired != g_bp.orig_compound_spread_enabled);
            }
        }
    }
    if (g_bp.addr_compound_spread_divisor) {
        if (!g_bp.orig_compound_spread_divisor_saved) {
            float v = 100.0f;
            if (seh_read_f32(g_bp.addr_compound_spread_divisor, v) && v > 0.0f) {
                g_bp.orig_compound_spread_divisor = v;
                g_bp.orig_compound_spread_divisor_saved = true;
            }
        }
        if (g_bp.orig_compound_spread_divisor_saved) {
            const float desired = is_default ? g_bp.orig_compound_spread_divisor
                                             : (g_bp.orig_compound_spread_divisor / s);
            if (seh_write_f32(g_bp.addr_compound_spread_divisor, desired)) {
                g_bp.dirty_compound_spread_divisor = !is_default;
            }
        }
    }
}

void restore_chain_reaction_globals_locked() noexcept {
    if (g_bp.addr_phys_break_delta_vel && g_bp.orig_phys_break_delta_vel_saved &&
        g_bp.dirty_phys_break_delta_vel) {
        (void)seh_write_f32(g_bp.addr_phys_break_delta_vel, g_bp.orig_phys_break_delta_vel);
        g_bp.dirty_phys_break_delta_vel = false;
    }
    if (g_bp.addr_compound_spread_enabled && g_bp.orig_compound_spread_enabled_saved &&
        g_bp.dirty_compound_spread_enabled) {
        (void)seh_write_u8(g_bp.addr_compound_spread_enabled, g_bp.orig_compound_spread_enabled);
        g_bp.dirty_compound_spread_enabled = false;
    }
    if (g_bp.addr_compound_spread_divisor && g_bp.orig_compound_spread_divisor_saved &&
        g_bp.dirty_compound_spread_divisor) {
        (void)seh_write_f32(g_bp.addr_compound_spread_divisor, g_bp.orig_compound_spread_divisor);
        g_bp.dirty_compound_spread_divisor = false;
    }
}

void resolve_physics_world_addrs_locked() noexcept;
bool seh_read_physics_floating_origin(std::uintptr_t origin_addr,
                                      float& ox, float& oy, float& oz) noexcept;

bool ensure_radial_break_ready(std::string& error) {
    {
        SrwExclusiveGuard data_lk(g_bp.data_lock);
        resolve_physics_world_addrs_locked();
    }
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    if (!g_bp.radial_break_resolved) {
        g_bp.radial_break_resolved = true;
        if (cdal_build_supports(cdal::ids::ClientPhysicsActorComponent::EnqueueImpulse, 0)) {
            g_bp.fn_enqueue_impulse = reinterpret_cast<EnqueueImpulseFn>(
                cdal_address(cdal::ids::ClientPhysicsActorComponent::EnqueueImpulse));
        }
        if (cdal_build_supports(cdal::ids::BreakableSceneObjectManager::TriggerRadialBreak, 0)) {
            g_bp.fn_trigger_radial_break = reinterpret_cast<TriggerRadialBreakFn>(
                cdal_address(cdal::ids::BreakableSceneObjectManager::TriggerRadialBreak));
        }
        if (cdal_build_supports(cdal::ids::ClientWorldManager::sInstance, 0)) {
            g_bp.addr_client_world_mgr = cdal_address(cdal::ids::ClientWorldManager::sInstance);
        }
    }
    const bool have_enqueue =
        (g_bp.fn_enqueue_impulse != nullptr) &&
        (g_bp.addr_physics_floating_origin.load(std::memory_order_acquire) != 0u);
    const bool have_legacy =
        (g_bp.fn_trigger_radial_break != nullptr) && (g_bp.addr_client_world_mgr != 0u);
    if (!have_enqueue && !have_legacy) {
        error = "EnqueueImpulse / floating origin CDAL IDs unavailable on this build";
        return false;
    }
    return true;
}

bool seh_read_player_impulse_filter(std::uintptr_t pcomps,
                                    uint16_t& out_group_46,
                                    uint64_t& out_handle_48) noexcept {
    out_group_46 = 0u;
    out_handle_48 = 0ULL;
    if (!is_canon_ptr(pcomps)) return false;
    __try {
        const auto comp40 = *reinterpret_cast<const std::uintptr_t*>(pcomps + 0x40u);
        if (!is_canon_ptr(comp40)) return false;
        const auto sub130 = *reinterpret_cast<const std::uintptr_t*>(comp40 + 0x130u);
        if (!is_canon_ptr(sub130)) return false;
        const auto p8 = *reinterpret_cast<const std::uintptr_t*>(sub130 + 0x08u);
        if (!is_canon_ptr(p8)) return false;
        const auto inner = *reinterpret_cast<const std::uintptr_t*>(p8 + 0x08u);
        if (!is_canon_ptr(inner)) return false;
        const std::uintptr_t obj = inner - 0x28u;
        if (!is_canon_ptr(obj)) return false;
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(obj);
        if (!is_canon_ptr(vt)) return false;

        using GetGroupFn = uint16_t(__fastcall*)(std::uintptr_t);
        using GetHandleFn = uint64_t(__fastcall*)(std::uintptr_t);
        const auto fn_350 = reinterpret_cast<GetGroupFn>(*reinterpret_cast<const std::uintptr_t*>(vt + 0x350u));
        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_350))) {
            out_group_46 = fn_350(obj);
        }
        const auto fn_368 = reinterpret_cast<GetHandleFn>(*reinterpret_cast<const std::uintptr_t*>(vt + 0x368u));
        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_368))) {
            out_handle_48 = fn_368(obj);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_group_46 = 0u;
        out_handle_48 = 0ULL;
        return false;
    }
}

bool seh_call_radial_break_enqueue(EnqueueImpulseFn fn_enqueue, std::uintptr_t origin_addr,
                                   std::uintptr_t pactor, std::uintptr_t pcomps,
                                   float cx, float cy, float cz, float radius,
                                   uint8_t attack_level, uint64_t ctx_key,
                                   uint8_t ignore_bit0,
                                   float& out_ox, float& out_oy, float& out_oz,
                                   uint16_t& out_group46, int& out_stage) noexcept {
    out_ox = 0.0f;
    out_oy = 0.0f;
    out_oz = 0.0f;
    out_group46 = 0u;
    if (!fn_enqueue || !is_canon_ptr(origin_addr) || !is_canon_ptr(pactor) || !is_canon_ptr(pcomps)) {
        out_stage = 1;
        return false;
    }
    if (!seh_read_physics_floating_origin(origin_addr, out_ox, out_oy, out_oz)) {
        out_stage = 2;
        return false;
    }
    uint16_t group_46 = 0u;
    uint64_t handle_48 = 0ULL;
    (void)seh_read_player_impulse_filter(pcomps, group_46, handle_48);
    out_group46 = group_46;
    __try {
        const std::uintptr_t phys_comp = *reinterpret_cast<const std::uintptr_t*>(pcomps + 0x68u);
        if (!is_canon_ptr(phys_comp)) {
            out_stage = 3;
            return false;
        }
        const std::uintptr_t owner = *reinterpret_cast<const std::uintptr_t*>(phys_comp + 0x08u);
        if (owner != pactor) {
            out_stage = 4;
            return false;
        }

        // Exact 0x110-byte sphere (kind=0) AttackBreakDesc matching CrimsonDesert.exe
        // 0x00888660..0x00889726 & 0x00A8FDA4..0x00A9017A: +0x04..+0x0C is Havok local
        // (world - FloatingOrigin), +0x46/+0x48 hold player filter group/handle, +0x88=1,
        // +0x9C..+0xA4 global world center, +0xD4=0 routes through TryApplyAttackImpulse,
        // and +0xD8 holds a non-zero context key so accumulation can increment if needed.
        alignas(16) uint8_t desc[0x110]{};
        const uint32_t kind_sphere = 0u;
        const float hx = cx - out_ox;
        const float hy = cy - out_oy;
        const float hz = cz - out_oz;
        const uint32_t flags_44 = 0x100u;
        const uint64_t invalid_u64 = 0xFFFFFFFFFFFFFFFFULL;
        const float vel_factor = 1.0f;
        const float break_imp = 18.0f * (0.5f + 0.1f * static_cast<float>(attack_level));
        const uint32_t count_88 = 1u;
        const uint32_t invalid_u32 = 0xFFFFFFFFu;
        const float dir_y = 1.0f;
        const float phys_imp = 5000.0f * static_cast<float>(attack_level);
        const float preset_vel = 50.0f * static_cast<float>(attack_level);
        std::memcpy(desc + 0x00u, &kind_sphere, sizeof(kind_sphere));
        std::memcpy(desc + 0x04u, &hx, sizeof(hx));
        std::memcpy(desc + 0x08u, &hy, sizeof(hy));
        std::memcpy(desc + 0x0Cu, &hz, sizeof(hz));
        std::memcpy(desc + 0x10u, &radius, sizeof(radius));
        std::memcpy(desc + 0x44u, &flags_44, sizeof(flags_44));
        std::memcpy(desc + 0x46u, &group_46, sizeof(group_46));
        std::memcpy(desc + 0x48u, &handle_48, sizeof(handle_48));
        std::memcpy(desc + 0x5Cu, &invalid_u64, sizeof(invalid_u64));
        std::memcpy(desc + 0x80u, &vel_factor, sizeof(vel_factor));
        std::memcpy(desc + 0x84u, &break_imp, sizeof(break_imp));
        std::memcpy(desc + 0x88u, &count_88, sizeof(count_88));
        std::memcpy(desc + 0x94u, &dir_y, sizeof(dir_y));
        std::memcpy(desc + 0x9Cu, &cx, sizeof(cx));
        std::memcpy(desc + 0xA0u, &cy, sizeof(cy));
        std::memcpy(desc + 0xA4u, &cz, sizeof(cz));
        std::memcpy(desc + 0xA8u, &radius, sizeof(radius));
        std::memcpy(desc + 0xACu, &phys_imp, sizeof(phys_imp));
        std::memcpy(desc + 0xB0u, &preset_vel, sizeof(preset_vel));
        desc[0xB4u] = attack_level;
        desc[0xD4u] = 0u;
        std::memcpy(desc + 0xD8u, &ctx_key, sizeof(ctx_key));
        desc[0xE0u] = 1u;
        desc[0xE2u] = ignore_bit0;
        std::memcpy(desc + 0xF8u, &invalid_u32, sizeof(invalid_u32));

        (void)fn_enqueue(phys_comp, reinterpret_cast<std::uintptr_t>(desc));
        out_stage = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_stage = 5;
        return false;
    }
}

bool seh_call_trigger_radial_break(TriggerRadialBreakFn fn_radial, std::uintptr_t addr_world_mgr,
                                   std::uintptr_t instigator_actor, uint64_t owner_key,
                                   float cx, float cy, float cz, float radius,
                                   uint8_t attack_level, uint8_t& out_ok) noexcept {
    out_ok = 0u;
    if (!fn_radial || !is_canon_ptr(addr_world_mgr)) return false;
    __try {
        const std::uintptr_t world_mgr = *reinterpret_cast<const std::uintptr_t*>(addr_world_mgr);
        if (!is_canon_ptr(world_mgr)) return false;
        const std::uintptr_t sub18 = *reinterpret_cast<const std::uintptr_t*>(world_mgr + 0x18u);
        if (!is_canon_ptr(sub18)) return false;
        const std::uintptr_t inner = *reinterpret_cast<const std::uintptr_t*>(sub18);
        if (!is_canon_ptr(inner)) return false;
        const std::uintptr_t breakable_mgr = *reinterpret_cast<const std::uintptr_t*>(inner + 0x88u);
        if (!is_canon_ptr(breakable_mgr)) return false;

        alignas(16) uint8_t desc[0x90]{};
        const uint32_t kind_radial = 6u;
        const uint32_t flags_44 = 0x100u;
        const uint64_t invalid_u64 = 0xFFFFFFFFFFFFFFFFULL;
        const float vel_factor = 1.0f;
        const float impulse_strength = 100.0f * static_cast<float>(attack_level);
        const uint32_t invalid_u32 = 0xFFFFFFFFu;
        std::memcpy(desc + 0x00u, &kind_radial, sizeof(kind_radial));
        std::memcpy(desc + 0x44u, &flags_44, sizeof(flags_44));
        std::memcpy(desc + 0x5Cu, &invalid_u64, sizeof(invalid_u64));
        std::memcpy(desc + 0x80u, &vel_factor, sizeof(vel_factor));
        std::memcpy(desc + 0x84u, &impulse_strength, sizeof(impulse_strength));
        std::memcpy(desc + 0x88u, &invalid_u32, sizeof(invalid_u32));

        const float center_xyz[3] = {cx, cy, cz};
        const uint8_t eff_level =
            (g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire) > 0 &&
             attack_level >= 1u && attack_level <= 10u) ? 0xBu : attack_level;
        out_ok = fn_radial(breakable_mgr, instigator_actor, owner_key,
                           center_xyz, radius, desc, eff_level, 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ok = 0u;
        return false;
    }
}

struct TriggerBreakDiag {
    uint32_t hits = 0u;
    uint32_t q248 = 0u;
    uint32_t q268 = 0u;
    uint32_t q28c = 0u;
    uint32_t f64 = 0u;
    uint8_t d1DE = 0xFFu;
    uint32_t map1EC = 0u;
    float g6014 = -1.0f;
};

void seh_read_trigger_break_diag(std::uintptr_t comp, std::uintptr_t break_req,
                                 std::uintptr_t id6014_base,
                                 TriggerBreakDiag& out) noexcept {
    out = TriggerBreakDiag{};
    __try {
        if (is_canon_ptr(break_req)) {
            out.hits = *reinterpret_cast<const uint32_t*>(break_req + 0x10u);
        }
        if (is_canon_ptr(comp)) {
            out.q248 = *reinterpret_cast<const uint32_t*>(comp + 0x248u);
            out.q268 = *reinterpret_cast<const uint32_t*>(comp + 0x268u);
            out.q28c = *reinterpret_cast<const uint32_t*>(comp + 0x28Cu);
            out.f64 = *reinterpret_cast<const uint32_t*>(comp + 0x64u);
            out.d1DE = *reinterpret_cast<const uint8_t*>(comp + 0x1DEu);
            out.map1EC = *reinterpret_cast<const uint32_t*>(comp + 0x1ECu);
        }
        if (is_canon_ptr(id6014_base)) {
            out.g6014 = *reinterpret_cast<const float*>(id6014_base + kGlobalValueOffset);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void __fastcall detour_trigger_break(std::uintptr_t comp, std::uintptr_t break_req,
                                     uint8_t flag, std::uintptr_t filter_body) {
    const auto orig = g_bp.hook_trigger_break.original();
    if (!orig) return;
    // Crash-proof guard: TriggerBreak dereferences mesh_comp and MeshData+0x3F8 without null checks.
    const bool valid_mesh = seh_trigger_break_has_valid_mesh(comp, g_bp.fn_mesh_comp_get_active_mesh_data);
    const uint32_t new_cnt = valid_mesh
        ? (g_bp.breaks_triggered.fetch_add(1u, std::memory_order_relaxed) + 1u)
        : g_bp.breaks_triggered.load(std::memory_order_relaxed);
    if (valid_mesh) {
        // Scatter velocity scaling is applied once in detour_register_debris_body so async
        // debris registration never double-scales (scatter^2) relative to desc+0x84.
        orig(comp, break_req, flag, filter_body);
    }
    const uint32_t cap = valid_mesh ? 12u : 20u;
    if (g_bp.diag_trig_brk_logs.load(std::memory_order_relaxed) < cap) {
        if (g_bp.diag_trig_brk_logs.fetch_add(1u, std::memory_order_relaxed) < cap) {
            TriggerBreakDiag td{};
            seh_read_trigger_break_diag(
                comp, break_req, g_bp.addr_id_6014.load(std::memory_order_acquire), td);
            char msg[320]{};
            std::snprintf(msg, sizeof(msg),
                          "[DestDiag:TrigBrk] comp=%p validMesh=%u flag=%u breaks=%u hits=%u q248=%u q268=%u q28c=%u f64=0x%X d1DE=%u map1EC=%u g6014=%.3f",
                          reinterpret_cast<void*>(comp),
                          valid_mesh ? 1u : 0u,
                          static_cast<unsigned>(flag),
                          static_cast<unsigned>(new_cnt),
                          static_cast<unsigned>(td.hits),
                          static_cast<unsigned>(td.q248),
                          static_cast<unsigned>(td.q268),
                          static_cast<unsigned>(td.q28c),
                          static_cast<unsigned>(td.f64),
                          static_cast<unsigned>(td.d1DE),
                          static_cast<unsigned>(td.map1EC),
                          static_cast<double>(td.g6014));
            emit_diag_log(msg);
        }
    }
}

void mid_contact_impulse_breaking(cdal_context& ctx) {
    const float scale = std::clamp(
        g_bp.destruction_contact_break_scale.load(std::memory_order_acquire), 0.05f, 20.0f);
    if (std::fabs(scale - 1.0f) <= 1e-3f) return;
    const float raw_imp = ctx.xmm0.f32[0];
    if (!std::isfinite(raw_imp)) return;
    const float scaled = std::clamp(raw_imp * scale, 0.0f, 1.0e9f);
    ctx.xmm0.f32[0] = scaled;
    float thresh = 0.0f;
    if (ctx.r14 && seh_read_f32(ctx.r14 + 0x3D8u, thresh) && scaled >= thresh) {
        g_bp.contact_breaks_triggered.fetch_add(1u, std::memory_order_relaxed);
    }
}

void resolve_physics_world_addrs_locked() noexcept;
bool seh_physics_world_ready(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                             std::uintptr_t& out_vt) noexcept;

uint16_t f32_to_hk_half16(float v) noexcept {
    uint32_t bits = 0u;
    std::memcpy(&bits, &v, sizeof(bits));
    return static_cast<uint16_t>(bits >> 16);
}

float hk_half16_to_f32(uint16_t h) noexcept {
    const uint32_t bits = static_cast<uint32_t>(h) << 16;
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

alignas(4) constexpr char kCustomDebrisMatName[] = "BSX_CustomDebris";

bool seh_physics_world_ready_hw(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                                std::uintptr_t& out_vt, std::uintptr_t& out_hw) noexcept {
    out_vt = 0;
    out_hw = 0;
    if (!is_canon_ptr(world_inst) || !is_canon_ptr(mgr_addr)) return false;
    __try {
        const auto mgr = *reinterpret_cast<const std::uintptr_t*>(mgr_addr);
        if (!is_canon_ptr(mgr)) return false;
        const auto hw = *reinterpret_cast<const std::uintptr_t*>(mgr + 0x60u);
        if (!is_canon_ptr(hw)) return false;
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(world_inst);
        if (!is_canon_ptr(vt)) return false;
        out_vt = vt;
        out_hw = hw;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_vt = 0;
        out_hw = 0;
        return false;
    }
}

bool seh_allocate_custom_debris_material(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                                         HknpMaterialDefaultCtorFn fn_ctor,
                                         float restitution, float friction,
                                         uint16_t& out_mat_id) noexcept {
    out_mat_id = 0xFFFFu;
    std::uintptr_t vt = 0, hw = 0;
    if (!fn_ctor || !seh_physics_world_ready_hw(world_inst, mgr_addr, vt, hw)) return false;
    __try {
        const auto fn_alloc = reinterpret_cast<PhysicsAllocateMaterialFn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x040u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_alloc))) return false;

        alignas(16) uint8_t mat[0x50]{};
        fn_ctor(mat);
        // Bit 0 of hkStringPtr is 0 (static string literal, 4-byte aligned, never freed).
        const char* name_ptr = kCustomDebrisMatName;
        std::uintptr_t null_user = 0u;
        const uint32_t is_exclusive = 1u;
        const float eff_fric = (friction >= 0.0f) ? std::clamp(friction, 0.0f, 4.0f) : 0.5f;
        const float eff_rest = (restitution >= 0.0f) ? std::clamp(restitution, 0.0f, 0.98f) : 0.0f;
        const uint16_t fric_h = f32_to_hk_half16(eff_fric);
        const uint16_t rest_h = f32_to_hk_half16(eff_rest);
        const uint8_t fric_policy = (eff_fric > 0.5f) ? 2u : 1u;  // 2 = MAX, 1 = MIN
        const uint8_t rest_policy = 2u;                           // 2 = MAX
        std::memcpy(mat + 0x00u, &name_ptr, sizeof(name_ptr));
        std::memcpy(mat + 0x08u, &null_user, sizeof(null_user));
        std::memcpy(mat + 0x10u, &is_exclusive, sizeof(is_exclusive));
        uint32_t mat_flags = 0u;
        std::memcpy(&mat_flags, mat + 0x14u, sizeof(mat_flags));
        if ((rest_h & 0x7FFFu) != 0u) {
            mat_flags |= 0x10000u;   // HAS_RESTITUTION
        } else {
            mat_flags &= ~0x10000u;
        }
        std::memcpy(mat + 0x14u, &mat_flags, sizeof(mat_flags));
        std::memcpy(mat + 0x1Au, &fric_h, sizeof(fric_h));
        std::memcpy(mat + 0x1Cu, &fric_h, sizeof(fric_h));
        std::memcpy(mat + 0x1Eu, &rest_h, sizeof(rest_h));
        mat[0x20u] = fric_policy;
        mat[0x21u] = rest_policy;

        uint16_t allocated_id = 0xFFFFu;
        fn_alloc(world_inst, &allocated_id, mat);
        if (allocated_id == 0xFFFFu) return false;
        out_mat_id = allocated_id;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_mat_id = 0xFFFFu;
        return false;
    }
}

bool seh_update_custom_debris_material_locked_inner(CRITICAL_SECTION* cs, std::uintptr_t mat_lib,
                                                    uint16_t mat_id, float restitution,
                                                    float friction) noexcept {
    bool ok = false;
    EnterCriticalSection(cs);
    __try {
        const std::uintptr_t entries = *reinterpret_cast<const std::uintptr_t*>(mat_lib + 0x48u);
        const int32_t count = *reinterpret_cast<const int32_t*>(mat_lib + 0x50u);
        if (is_canon_ptr(entries) && count > 0 && static_cast<uint32_t>(mat_id) < static_cast<uint32_t>(count)) {
            const std::uintptr_t entry = entries + static_cast<std::uintptr_t>(mat_id) * 0x50u;
            const float eff_fric = (friction >= 0.0f) ? std::clamp(friction, 0.0f, 4.0f) : 0.5f;
            const float eff_rest = (restitution >= 0.0f) ? std::clamp(restitution, 0.0f, 0.98f) : 0.0f;
            const uint16_t fric_h = f32_to_hk_half16(eff_fric);
            const uint16_t rest_h = f32_to_hk_half16(eff_rest);
            *reinterpret_cast<uint16_t*>(entry + 0x1Au) = fric_h;
            *reinterpret_cast<uint16_t*>(entry + 0x1Cu) = fric_h;
            *reinterpret_cast<uint16_t*>(entry + 0x1Eu) = rest_h;
            *reinterpret_cast<uint8_t*>(entry + 0x20u) = (eff_fric > 0.5f) ? 2u : 1u;
            *reinterpret_cast<uint8_t*>(entry + 0x21u) = 2u;
            uint32_t flags = *reinterpret_cast<uint32_t*>(entry + 0x14u);
            if ((rest_h & 0x7FFFu) != 0u) {
                flags |= 0x10000u;   // HAS_RESTITUTION
            } else {
                flags &= ~0x10000u;
            }
            *reinterpret_cast<uint32_t*>(entry + 0x14u) = flags;
            ok = true;
        }
    } __finally {
        LeaveCriticalSection(cs);
    }
    return ok;
}

bool seh_update_custom_debris_material(std::uintptr_t reader_inst, std::uintptr_t world_inst,
                                       std::uintptr_t mgr_addr, uint16_t mat_id,
                                       float restitution, float friction) noexcept {
    std::uintptr_t vt = 0, hw = 0;
    if (!is_canon_ptr(reader_inst) || mat_id == 0xFFFFu ||
        !seh_physics_world_ready_hw(world_inst, mgr_addr, vt, hw)) {
        return false;
    }
    __try {
        const std::uintptr_t rvt = *reinterpret_cast<const std::uintptr_t*>(reader_inst);
        if (!is_canon_ptr(rvt)) return false;
        const auto fn_get_mat_lib = reinterpret_cast<PhysicsReaderGetMaterialLibFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x030u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_mat_lib))) return false;
        const std::uintptr_t mat_lib = fn_get_mat_lib(reader_inst);
        if (!is_canon_ptr(mat_lib)) return false;
        auto* cs = *reinterpret_cast<CRITICAL_SECTION* const*>(mat_lib + 0x40u);
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(cs))) return false;
        return seh_update_custom_debris_material_locked_inner(cs, mat_lib, mat_id, restitution, friction);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ensure_or_update_debris_material_id(float restitution, float friction, uint16_t& out_mat_id) noexcept {
    out_mat_id = 0xFFFFu;
    if (!g_bp.addr_physics_world || !g_bp.addr_physics_world_mgr || !g_bp.fn_hknp_material_default_ctor) {
        return false;
    }
    std::uintptr_t vt = 0, hw = 0;
    if (!seh_physics_world_ready_hw(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr, vt, hw)) {
        return false;
    }
    const uint32_t cur_gen = g_bp.debris_mat_gen.load(std::memory_order_acquire);
    std::lock_guard<std::mutex> mlk(g_bp.debris_mat_mutex);
    if (g_bp.debris_mat_world_hw != hw || g_bp.debris_mat_id == 0xFFFFu) {
        g_bp.debris_mat_world_hw = hw;
        g_bp.debris_mat_id = 0xFFFFu;
        uint16_t new_id = 0xFFFFu;
        if (!seh_allocate_custom_debris_material(
                g_bp.addr_physics_world, g_bp.addr_physics_world_mgr,
                g_bp.fn_hknp_material_default_ctor, restitution, friction, new_id)) {
            return false;
        }
        g_bp.debris_mat_id = new_id;
        g_bp.debris_mat_applied_gen = cur_gen;
    } else if (g_bp.debris_mat_applied_gen != cur_gen) {
        if (seh_update_custom_debris_material(
                g_bp.addr_physics_world_reader, g_bp.addr_physics_world,
                g_bp.addr_physics_world_mgr, g_bp.debris_mat_id, restitution, friction)) {
            g_bp.debris_mat_applied_gen = cur_gen;
        }
    }
    out_mat_id = g_bp.debris_mat_id;
    return out_mat_id != 0xFFFFu;
}

void sync_live_debris_material_if_allocated() noexcept {
    const uint32_t cur_gen = g_bp.debris_mat_gen.load(std::memory_order_acquire);
    const float rest = g_bp.debris_restitution.load(std::memory_order_acquire);
    const float fric = g_bp.debris_friction.load(std::memory_order_acquire);
    std::uintptr_t vt = 0, hw = 0;
    if (!g_bp.addr_physics_world || !g_bp.addr_physics_world_mgr || !g_bp.addr_physics_world_reader) {
        return;
    }
    if (!seh_physics_world_ready_hw(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr, vt, hw)) {
        return;
    }
    std::lock_guard<std::mutex> mlk(g_bp.debris_mat_mutex);
    if (g_bp.debris_mat_id != 0xFFFFu && g_bp.debris_mat_world_hw == hw &&
        g_bp.debris_mat_applied_gen != cur_gen) {
        if (seh_update_custom_debris_material(
                g_bp.addr_physics_world_reader, g_bp.addr_physics_world,
                g_bp.addr_physics_world_mgr, g_bp.debris_mat_id, rest, fric)) {
            g_bp.debris_mat_applied_gen = cur_gen;
        }
    }
}

struct DebrisBodyProps {
    bool apply_gf = false;
    float grav_factor = 1.0f;
    bool apply_ld = false;
    float lin_damp = -1.0f;
    bool apply_ad = false;
    float ang_damp = -1.0f;
    bool apply_mass = false;
    float mass_kg = -1.0f;
    bool apply_max_lin = false;
    float max_lin_speed = -1.0f;
    bool apply_max_ang = false;
    float max_ang_speed = -1.0f;
    bool apply_density = false;
    float density = -1.0f;
    bool apply_mat = false;
    uint16_t mat_id = 0xFFFFu;
    bool apply_vel_scale = false;
    float vel_scale = 1.0f;
};

bool seh_apply_single_body_props(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                                 std::uintptr_t reader_inst, const uint64_t* handle_ptr,
                                 const DebrisBodyProps& p) noexcept {
    std::uintptr_t vt = 0;
    if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(handle_ptr)) ||
        !seh_physics_world_ready(world_inst, mgr_addr, vt)) {
        return false;
    }
    __try {
        const uint64_t handle = *handle_ptr;
        if (handle == 0ULL || handle == ~0ULL) return false;
        if (p.apply_gf) {
            const auto fn_grav = reinterpret_cast<PhysicsSetBodyFloatFn>(
                *reinterpret_cast<const std::uintptr_t*>(vt + 0x110u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_grav))) {
                fn_grav(world_inst, handle, p.grav_factor, 1u);
            }
        }
        if (p.apply_ld && p.lin_damp >= 0.0f) {
            const auto fn_lin = reinterpret_cast<PhysicsSetBodyFloatFn>(
                *reinterpret_cast<const std::uintptr_t*>(vt + 0x100u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_lin))) {
                fn_lin(world_inst, handle, p.lin_damp, 1u);
            }
        }
        if (p.apply_ad && p.ang_damp >= 0.0f) {
            const auto fn_ang = reinterpret_cast<PhysicsSetBodyFloatFn>(
                *reinterpret_cast<const std::uintptr_t*>(vt + 0x108u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_ang))) {
                fn_ang(world_inst, handle, p.ang_damp, 1u);
            }
        }
        if (p.apply_density && !p.apply_mass && p.density > 0.0f) {
            const auto fn_density = reinterpret_cast<PhysicsSetBodyFloatFn>(
                *reinterpret_cast<const std::uintptr_t*>(vt + 0x138u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_density))) {
                fn_density(world_inst, handle, p.density, 1u);
            }
        }
        if (p.apply_mass && p.mass_kg > 0.0f) {
            const auto fn_mass = reinterpret_cast<PhysicsSetBodyFloatFn>(
                *reinterpret_cast<const std::uintptr_t*>(vt + 0x130u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_mass))) {
                fn_mass(world_inst, handle, p.mass_kg, 1u);
            }
        }
        if (p.apply_max_lin && p.max_lin_speed > 0.0f) {
            const auto fn_max_lin = reinterpret_cast<PhysicsSetBodyFloatFn>(
                *reinterpret_cast<const std::uintptr_t*>(vt + 0x0F0u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_max_lin))) {
                fn_max_lin(world_inst, handle, p.max_lin_speed, 1u);
            }
        }
        if (p.apply_max_ang && p.max_ang_speed > 0.0f) {
            const auto fn_max_ang = reinterpret_cast<PhysicsSetBodyFloatFn>(
                *reinterpret_cast<const std::uintptr_t*>(vt + 0x0F8u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_max_ang))) {
                fn_max_ang(world_inst, handle, p.max_ang_speed, 1u);
            }
        }
        if (p.apply_mat && p.mat_id != 0xFFFFu) {
            const auto fn_mat = reinterpret_cast<PhysicsSetBodyMaterialFn>(
                *reinterpret_cast<const std::uintptr_t*>(vt + 0x158u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_mat))) {
                // arg4 = activationMode (1 = DO_NOT_ACTIVATE), arg5 = updateCachesMode (0 = UPDATE_CACHES)
                fn_mat(world_inst, handle, p.mat_id, 1u, 0u);
            }
        }
        if (p.apply_vel_scale && is_canon_ptr(reader_inst)) {
            const std::uintptr_t rvt = *reinterpret_cast<const std::uintptr_t*>(reader_inst);
            if (is_canon_ptr(rvt)) {
                const auto fn_get_vel = reinterpret_cast<PhysicsReaderGetBodyVelFn>(
                    *reinterpret_cast<const std::uintptr_t*>(rvt + 0x098u));
                if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_vel))) {
                    alignas(16) float lin4[4]{};
                    alignas(16) float ang4[4]{};
                    fn_get_vel(reader_inst, handle, lin4, ang4);
                    const float lin_sq = lin4[0] * lin4[0] + lin4[1] * lin4[1] + lin4[2] * lin4[2];
                    if (std::isfinite(lin_sq) && lin_sq > 1e-4f) {
                        lin4[0] = std::clamp(lin4[0] * p.vel_scale, -500.0f, 500.0f);
                        lin4[1] = std::clamp(lin4[1] * p.vel_scale, -500.0f, 500.0f);
                        lin4[2] = std::clamp(lin4[2] * p.vel_scale, -500.0f, 500.0f);
                        lin4[3] = 0.0f;
                        const auto fn_set_lin = reinterpret_cast<PhysicsSetBodyVec4Fn>(
                            *reinterpret_cast<const std::uintptr_t*>(vt + 0x2C8u));
                        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_set_lin))) {
                            fn_set_lin(world_inst, handle, lin4, 1u);
                        }
                    }
                    const float ang_sq = ang4[0] * ang4[0] + ang4[1] * ang4[1] + ang4[2] * ang4[2];
                    if (std::isfinite(ang_sq) && ang_sq > 1e-4f) {
                        ang4[0] = std::clamp(ang4[0] * p.vel_scale, -500.0f, 500.0f);
                        ang4[1] = std::clamp(ang4[1] * p.vel_scale, -500.0f, 500.0f);
                        ang4[2] = std::clamp(ang4[2] * p.vel_scale, -500.0f, 500.0f);
                        ang4[3] = 0.0f;
                        const auto fn_set_ang = reinterpret_cast<PhysicsSetBodyVec4Fn>(
                            *reinterpret_cast<const std::uintptr_t*>(vt + 0x2D0u));
                        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_set_ang))) {
                            fn_set_ang(world_inst, handle, ang4, 1u);
                        }
                    }
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall detour_register_debris_body(std::uintptr_t unused_rcx, const uint64_t* handle_ptr) {
    const auto orig = g_bp.hook_register_debris_body.original();
    if (orig) orig(unused_rcx, handle_ptr);
    const uint32_t seen_cnt = g_bp.debris_bodies_seen.fetch_add(1u, std::memory_order_relaxed) + 1u;

    DebrisBodyProps props{};
    props.grav_factor = std::clamp(g_bp.debris_gravity_factor.load(std::memory_order_acquire), -5.0f, 10.0f);
    props.lin_damp = g_bp.debris_linear_damping.load(std::memory_order_acquire);
    props.ang_damp = g_bp.debris_angular_damping.load(std::memory_order_acquire);
    props.mass_kg = g_bp.debris_mass.load(std::memory_order_acquire);
    props.max_lin_speed = g_bp.debris_max_linear_speed.load(std::memory_order_acquire);
    props.max_ang_speed = g_bp.debris_max_angular_speed.load(std::memory_order_acquire);
    props.density = g_bp.debris_density.load(std::memory_order_acquire);
    const float rest = g_bp.debris_restitution.load(std::memory_order_acquire);
    const float fric = g_bp.debris_friction.load(std::memory_order_acquire);
    const float scatter = std::clamp(
        g_bp.destruction_debris_scatter_scale.load(std::memory_order_acquire), 0.0f, 10.0f);

    props.apply_gf = std::fabs(props.grav_factor - 1.0f) > 1e-4f;
    props.apply_ld = props.lin_damp >= 0.0f;
    props.apply_ad = props.ang_damp >= 0.0f;
    props.apply_mass = props.mass_kg > 0.0f;
    props.apply_max_lin = props.max_lin_speed > 0.0f;
    props.apply_max_ang = props.max_ang_speed > 0.0f;
    props.apply_density = props.density > 0.0f;
    const bool want_mat = (rest >= 0.0f || fric >= 0.0f);
    props.apply_vel_scale = (std::fabs(scatter - 1.0f) > 1e-3f);
    props.vel_scale = scatter;

    bool tuned_now = false;
    const bool want_tune = props.apply_gf || props.apply_ld || props.apply_ad || props.apply_mass ||
                           props.apply_max_lin || props.apply_max_ang || props.apply_density ||
                           want_mat || props.apply_vel_scale;
    if (want_tune && g_bp.addr_physics_world && g_bp.addr_physics_world_mgr) {
        if (want_mat) {
            uint16_t mat_id = 0xFFFFu;
            if (ensure_or_update_debris_material_id(rest, fric, mat_id)) {
                props.apply_mat = true;
                props.mat_id = mat_id;
            }
        }
        if (seh_apply_single_body_props(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr,
                                        g_bp.addr_physics_world_reader, handle_ptr, props)) {
            g_bp.debris_bodies_tuned.fetch_add(1u, std::memory_order_relaxed);
            tuned_now = true;
        }
    }

    if (g_bp.diag_debris_logs.load(std::memory_order_relaxed) < 12u) {
        if (g_bp.diag_debris_logs.fetch_add(1u, std::memory_order_relaxed) < 12u) {
            std::uintptr_t raw_handle = 0u;
            if (handle_ptr) {
                (void)seh_read_ptr(reinterpret_cast<std::uintptr_t>(handle_ptr), raw_handle);
            }
            char msg[192]{};
            std::snprintf(msg, sizeof(msg),
                          "[DestDiag:Debris] handle=0x%llX seen=%u tuned=%u want=%u scatter=%.2f",
                          static_cast<unsigned long long>(raw_handle),
                          static_cast<unsigned>(seen_cnt),
                          tuned_now ? 1u : 0u,
                          want_tune ? 1u : 0u,
                          static_cast<double>(scatter));
            emit_diag_log(msg);
        }
    }
}

bool ensure_destruction_fx_hooks(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_breakable_info_addrs_locked();
    {
        SrwExclusiveGuard dlk(g_bp.data_lock);
        resolve_physics_world_addrs_locked();
    }
    if (g_bp.destruction_fx_ready) return true;
    if (g_bp.destruction_fx_attempted) {
        error = g_bp.destruction_fx_err;
        return false;
    }
    g_bp.destruction_fx_attempted = true;
    bool any_ok = false;
    std::string last_err;
    if (g_bp.hook_trigger_break) {
        any_ok = true;
    } else if (cdal_build_supports(cdal::ids::Destruction::TriggerBreak, 0)) {
        std::string h_err;
        if (g_bp.hook_trigger_break.install(cdal::ids::Destruction::TriggerBreak,
                                            &detour_trigger_break,
                                            {"BSX.Lua.Physics.TriggerBreak", 0}, &h_err)) {
            any_ok = true;
        } else if (!h_err.empty()) {
            last_err = h_err;
        }
    }
    if (cdal_build_supports(cdal::ids::Destruction::ContactImpulseBreaking_ThresholdCheck, 0)) {
        std::string h_err;
        g_bp.hook_contact_break = cdal::hooks::MidHook::create(
            cdal::ids::Destruction::ContactImpulseBreaking_ThresholdCheck,
            &mid_contact_impulse_breaking,
            {"BSX.Lua.Physics.ContactBreak", 0}, &h_err);
        if (g_bp.hook_contact_break) {
            any_ok = true;
        } else if (last_err.empty() && !h_err.empty()) {
            last_err = h_err;
        }
    }
    if (cdal_build_supports(cdal::ids::Destruction::RegisterDebrisBody, 0)) {
        std::string h_err;
        if (g_bp.hook_register_debris_body.install(cdal::ids::Destruction::RegisterDebrisBody,
                                                   &detour_register_debris_body,
                                                   {"BSX.Lua.Physics.DebrisBody", 0}, &h_err)) {
            any_ok = true;
        } else if (last_err.empty() && !h_err.empty()) {
            last_err = h_err;
        }
    }
    if (!any_ok) {
        g_bp.destruction_fx_err = last_err.empty()
            ? "Destruction trigger/contact hooks unavailable on this build" : last_err;
        error = g_bp.destruction_fx_err;
        return false;
    }
    g_bp.destruction_fx_ready = true;
    return true;
}

std::uintptr_t resolve_physics_floating_origin_from_raycast() noexcept {
    if (!cdal_build_supports(cdal::ids::PhysicsQuery::CollectHitsByMode, 0)) return 0;
    const auto collect_addr = cdal_address(cdal::ids::PhysicsQuery::CollectHitsByMode);
    if (!is_canon_ptr(collect_addr)) return 0;
    const auto outer = cdal::hooks::read_original(collect_addr, 0x180);
    if (outer.size() < 0x120) return 0;

    std::uintptr_t helper_addr = 0;
    static constexpr uint8_t kCallPat[18] = {
        0x4C, 0x8D, 0x4D, 0x20, 0x4C, 0x8D, 0x85, 0xC0, 0x00, 0x00, 0x00,
        0x48, 0x8B, 0xD6, 0x49, 0x8B, 0xCE, 0xE8
    };
    for (std::size_t i = 0; i + sizeof(kCallPat) + 4 <= outer.size(); ++i) {
        if (std::memcmp(outer.data() + i, kCallPat, sizeof(kCallPat)) == 0) {
            int32_t rel = 0;
            std::memcpy(&rel, outer.data() + i + sizeof(kCallPat), 4);
            helper_addr = collect_addr + i + sizeof(kCallPat) + 4 + static_cast<std::intptr_t>(rel);
            break;
        }
    }
    if (!is_canon_ptr(helper_addr)) {
        static constexpr uint8_t kHdrPat[7] = {0xC7, 0x45, 0x40, 0x01, 0x00, 0xFB, 0x00};
        for (std::size_t i = 0; i + sizeof(kHdrPat) + 40 <= outer.size(); ++i) {
            if (std::memcmp(outer.data() + i, kHdrPat, sizeof(kHdrPat)) == 0) {
                for (std::size_t j = i + sizeof(kHdrPat); j + 5 <= i + sizeof(kHdrPat) + 40; ++j) {
                    if (outer[j] == 0xE8u) {
                        int32_t rel = 0;
                        std::memcpy(&rel, outer.data() + j + 1, 4);
                        helper_addr = collect_addr + j + 5 + static_cast<std::intptr_t>(rel);
                        break;
                    }
                }
                break;
            }
        }
    }
    if (!is_canon_ptr(helper_addr)) return 0;

    const auto inner = cdal::hooks::read_original(helper_addr, 0x100);
    if (inner.size() < 0xC0) return 0;
    std::uintptr_t first_target = 0;
    for (std::size_t i = 0; i + 8 <= inner.size(); ++i) {
        // Match 2-byte VEX `vsubps xmm*, xmm*, xmmword ptr [rip + disp32]`
        if (inner[i] == 0xC5u && (inner[i + 1] & 0x07u) == 0x00u &&
            inner[i + 2] == 0x5Cu && (inner[i + 3] & 0xC7u) == 0x05u) {
            int32_t disp = 0;
            std::memcpy(&disp, inner.data() + i + 4, 4);
            const std::uintptr_t target = helper_addr + i + 8 + static_cast<std::intptr_t>(disp);
            if (!is_canon_ptr(target) || (target & 0xFu) != 0u) continue;
            if (first_target == 0u) {
                first_target = target;
            } else if (target == first_target) {
                return target;
            }
        }
    }
    return 0;
}

bool seh_read_physics_floating_origin(std::uintptr_t origin_addr,
                                      float& ox, float& oy, float& oz) noexcept {
    ox = 0.0f;
    oy = 0.0f;
    oz = 0.0f;
    if (!is_canon_ptr(origin_addr)) return false;
    __try {
        const auto* p = reinterpret_cast<const float*>(origin_addr);
        const float x = p[0];
        const float y = p[1];
        const float z = p[2];
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
        ox = x;
        oy = y;
        oz = z;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ox = 0.0f;
        oy = 0.0f;
        oz = 0.0f;
        return false;
    }
}

void resolve_physics_world_addrs_locked() noexcept {
    if (g_bp.physics_world_resolved) return;
    g_bp.physics_world_resolved = true;
    if (cdal_build_supports(cdal::ids::PhysicsWorld::Instance, 0)) {
        g_bp.addr_physics_world = cdal_address(cdal::ids::PhysicsWorld::Instance);
    }
    if (cdal_build_supports(cdal::ids::PhysicsWorld::Manager, 0)) {
        g_bp.addr_physics_world_mgr = cdal_address(cdal::ids::PhysicsWorld::Manager);
    }
    if (cdal_build_supports(cdal::ids::PhysicsWorld::ReaderInstance, 0)) {
        g_bp.addr_physics_world_reader = cdal_address(cdal::ids::PhysicsWorld::ReaderInstance);
    }
    const std::uintptr_t origin_addr = resolve_physics_floating_origin_from_raycast();
    if (origin_addr != 0u) {
        g_bp.addr_physics_floating_origin.store(origin_addr, std::memory_order_release);
    }
    if (cdal_build_supports(cdal::ids::hknpMaterial::DefaultCtor, 0)) {
        g_bp.fn_hknp_material_default_ctor = reinterpret_cast<HknpMaterialDefaultCtorFn>(
            cdal_address(cdal::ids::hknpMaterial::DefaultCtor));
    }
}

bool seh_physics_world_ready(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                             std::uintptr_t& out_vt) noexcept {
    out_vt = 0;
    if (!is_canon_ptr(world_inst) || !is_canon_ptr(mgr_addr)) return false;
    __try {
        const auto mgr = *reinterpret_cast<const std::uintptr_t*>(mgr_addr);
        if (!is_canon_ptr(mgr)) return false;
        const auto hw = *reinterpret_cast<const std::uintptr_t*>(mgr + 0x60u);
        if (!is_canon_ptr(hw)) return false;
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(world_inst);
        if (!is_canon_ptr(vt)) return false;
        out_vt = vt;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_vt = 0;
        return false;
    }
}

bool seh_physics_set_gravity(std::uintptr_t world_inst, std::uintptr_t mgr_addr, float scale) noexcept {
    std::uintptr_t vt = 0;
    if (!seh_physics_world_ready(world_inst, mgr_addr, vt)) return false;
    __try {
        const auto fn = reinterpret_cast<PhysicsSetGravityFn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x008u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn))) return false;
        alignas(16) float gvec[4] = {0.0f, -9.81f * scale, 0.0f, 0.0f};
        fn(world_inst, gvec);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_physics_activate_aabb(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                               std::uintptr_t origin_addr,
                               float cx, float cy, float cz, float radius) noexcept {
    std::uintptr_t vt = 0;
    if (!seh_physics_world_ready(world_inst, mgr_addr, vt)) return false;
    float ox = 0.0f, oy = 0.0f, oz = 0.0f;
    if (origin_addr != 0u && !seh_read_physics_floating_origin(origin_addr, ox, oy, oz)) {
        return false;
    }
    __try {
        const auto fn = reinterpret_cast<PhysicsActivateAabbFn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x2B8u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn))) return false;
        const float lx = cx - ox;
        const float ly = cy - oy;
        const float lz = cz - oz;
        alignas(16) float aabb[8] = {
            lx - radius, ly - radius, lz - radius, 0.0f,
            lx + radius, ly + radius, lz + radius, 0.0f,
        };
        fn(world_inst, aabb, ~0ULL);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_ragdoll_body_dampings(std::uintptr_t reader_inst, std::uintptr_t mgr_addr,
                                    std::uintptr_t ctrl, float& out_lin, float& out_ang) noexcept {
    out_lin = 0.05f;
    out_ang = 0.05f;
    std::uintptr_t rvt = 0;
    if (!seh_physics_world_ready(reader_inst, mgr_addr, rvt) || !is_canon_ptr(ctrl)) return false;
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(sub)) return false;
        const auto rd = *reinterpret_cast<const std::uintptr_t*>(sub + 0x80u);
        if (!is_canon_ptr(rd)) return false;
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t count = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(bodies) || count <= 0 || count > 128) return false;

        const auto fn_get_body = reinterpret_cast<PhysicsReaderGetBodyFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x080u));
        const auto fn_get_motion = reinterpret_cast<PhysicsReaderGetMotionFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x100u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_body)) ||
            !is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_motion))) {
            return false;
        }

        for (int32_t i = 0; i < count; ++i) {
            const uint64_t handle = *reinterpret_cast<const uint64_t*>(
                bodies + static_cast<std::uintptr_t>(i) * 8u);
            if (handle == 0ULL || handle == ~0ULL) continue;
            const std::uintptr_t body = fn_get_body(reader_inst, handle);
            if (!is_canon_ptr(body)) continue;
            const uint32_t bflags = *reinterpret_cast<const uint32_t*>(body + 0x54u);
            if ((bflags & 1u) != 0u) continue;
            const uint32_t motion_id = *reinterpret_cast<const uint32_t*>(body + 0x80u);
            if (motion_id >= 0x100000u) continue;
            const std::uintptr_t motion = fn_get_motion(reader_inst, motion_id);
            if (!is_canon_ptr(motion)) continue;
            // hknpMotion stores hkHalf16 linearDamping at +0x74 and angularDamping at +0x76.
            const float lin = hk_half16_to_f32(*reinterpret_cast<const uint16_t*>(motion + 0x74u));
            const float ang = hk_half16_to_f32(*reinterpret_cast<const uint16_t*>(motion + 0x76u));
            if (std::isfinite(lin) && lin >= 0.0f && lin <= 50.0f &&
                std::isfinite(ang) && ang >= 0.0f && ang <= 50.0f) {
                out_lin = lin;
                out_ang = ang;
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_lin = 0.05f;
        out_ang = 0.05f;
        return false;
    }
}

bool seh_apply_ragdoll_body_props(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                                  std::uintptr_t ctrl, bool apply_gf, float grav_factor,
                                  bool apply_ld, float lin_damp,
                                  bool apply_ad, float ang_damp) noexcept {
    std::uintptr_t vt = 0;
    if (!seh_physics_world_ready(world_inst, mgr_addr, vt) || !is_canon_ptr(ctrl)) return false;
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(sub)) return false;
        const auto rd = *reinterpret_cast<const std::uintptr_t*>(sub + 0x80u);
        if (!is_canon_ptr(rd)) return false;
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t count = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(bodies) || count <= 0 || count > 128) return false;

        const auto fn_lin = reinterpret_cast<PhysicsSetBodyFloatFn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x100u));
        const auto fn_ang = reinterpret_cast<PhysicsSetBodyFloatFn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x108u));
        const auto fn_grav = reinterpret_cast<PhysicsSetBodyFloatFn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x110u));

        uint32_t applied = 0;
        for (int32_t i = 0; i < count; ++i) {
            const uint64_t handle = *reinterpret_cast<const uint64_t*>(
                bodies + static_cast<std::uintptr_t>(i) * 8u);
            if (handle == 0ULL || handle == ~0ULL) continue;
            if (apply_gf && is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_grav))) {
                fn_grav(world_inst, handle, grav_factor, 1u);
            }
            if (apply_ld && lin_damp >= 0.0f && is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_lin))) {
                fn_lin(world_inst, handle, lin_damp, 1u);
            }
            if (apply_ad && ang_damp >= 0.0f && is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_ang))) {
                fn_ang(world_inst, handle, ang_damp, 1u);
            }
            ++applied;
        }
        return applied > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_apply_ragdoll_body_delta_vel(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                                      std::uintptr_t reader_inst, std::uintptr_t ctrl,
                                      float dvx, float dvy, float dvz,
                                      uint32_t& out_bodies) noexcept {
    out_bodies = 0;
    if (!is_canon_ptr(ctrl) || !std::isfinite(dvx) || !std::isfinite(dvy) || !std::isfinite(dvz)) {
        return false;
    }
    uint64_t handles[128]{};
    float masses[128]{};
    int32_t valid_count = 0;

    // Phase 1: read ragdoll body handles and per-body masses via Reader before Writer mutations.
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(sub)) return false;
        const auto rd = *reinterpret_cast<const std::uintptr_t*>(sub + 0x80u);
        if (!is_canon_ptr(rd)) return false;
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t count = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(bodies) || count <= 0 || count > 128) return false;

        std::uintptr_t rvt = 0;
        PhysicsReaderGetBodyMassFn fn_mass = nullptr;
        if (is_canon_ptr(reader_inst) && seh_physics_world_ready(reader_inst, mgr_addr, rvt)) {
            const auto cand = reinterpret_cast<PhysicsReaderGetBodyMassFn>(
                *reinterpret_cast<const std::uintptr_t*>(rvt + 0x0C8u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(cand))) {
                fn_mass = cand;
            }
        }
        for (int32_t i = 0; i < count; ++i) {
            const uint64_t h = *reinterpret_cast<const uint64_t*>(
                bodies + static_cast<std::uintptr_t>(i) * 8u);
            if (h == 0ULL || h == ~0ULL) continue;
            float m = 2.5f;
            if (fn_mass) {
                const float raw_m = fn_mass(reader_inst, h);
                if (std::isfinite(raw_m) && raw_m > 0.05f && raw_m < 10000.0f) {
                    m = std::clamp(raw_m, 0.3f, 60.0f);
                }
            }
            handles[valid_count] = h;
            masses[valid_count] = m;
            ++valid_count;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (valid_count <= 0) return false;

    // Phase 2: apply mass-proportional linear impulses (imp = dv * mass) via PhysicsWorldWriter.
    std::uintptr_t vt = 0;
    if (!seh_physics_world_ready(world_inst, mgr_addr, vt)) return false;
    __try {
        const auto fn_imp = reinterpret_cast<PhysicsApplyImpulseFn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x0C0u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_imp))) return false;
        for (int32_t i = 0; i < valid_count; ++i) {
            const float m = masses[i];
            alignas(16) float ivec[4] = {dvx * m, dvy * m, dvz * m, 0.0f};
            fn_imp(world_inst, handles[i], ivec, 0u);
            ++out_bodies;
        }
        return out_bodies > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_bodies = 0;
        return false;
    }
}

bool seh_apply_ragdoll_body_impulse(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                                    std::uintptr_t ctrl, float ix, float iy, float iz,
                                    uint32_t& out_bodies) noexcept {
    out_bodies = 0;
    std::uintptr_t vt = 0;
    if (!seh_physics_world_ready(world_inst, mgr_addr, vt) || !is_canon_ptr(ctrl)) return false;
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(sub)) return false;
        const auto rd = *reinterpret_cast<const std::uintptr_t*>(sub + 0x80u);
        if (!is_canon_ptr(rd)) return false;
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t count = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(bodies) || count <= 0 || count > 128) return false;

        const auto fn_imp = reinterpret_cast<PhysicsApplyImpulseFn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x0C0u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_imp))) return false;

        alignas(16) float ivec[4] = {ix, iy, iz, 0.0f};
        for (int32_t i = 0; i < count; ++i) {
            const uint64_t handle = *reinterpret_cast<const uint64_t*>(
                bodies + static_cast<std::uintptr_t>(i) * 8u);
            if (handle == 0ULL || handle == ~0ULL) continue;
            // hknpActivationMode::ACTIVATE = 0 wakes sleeping ragdoll bodies on impulse.
            fn_imp(world_inst, handle, ivec, 0u);
            ++out_bodies;
        }
        return out_bodies > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_bodies = 0;
        return false;
    }
}

bool seh_zero_ragdoll_angular_velocity(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                                       std::uintptr_t ctrl) noexcept {
    std::uintptr_t vt = 0;
    if (!seh_physics_world_ready(world_inst, mgr_addr, vt) || !is_canon_ptr(ctrl)) return false;
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(sub)) return false;
        const auto rd = *reinterpret_cast<const std::uintptr_t*>(sub + 0x80u);
        if (!is_canon_ptr(rd)) return false;
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t count = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(bodies) || count <= 0 || count > 128) return false;

        const auto fn_ang_vel = reinterpret_cast<PhysicsSetBodyVec4Fn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x0B0u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_ang_vel))) return false;

        alignas(16) const float zero_vec[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        uint32_t cleared = 0;
        for (int32_t i = 0; i < count; ++i) {
            const uint64_t handle = *reinterpret_cast<const uint64_t*>(
                bodies + static_cast<std::uintptr_t>(i) * 8u);
            if (handle == 0ULL || handle == ~0ULL) continue;
            fn_ang_vel(world_inst, handle, zero_vec, 1u);
            ++cleared;
        }
        return cleared > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_clamp_ragdoll_linear_velocity(std::uintptr_t world_inst, std::uintptr_t mgr_addr,
                                       std::uintptr_t reader_inst, std::uintptr_t ctrl,
                                       float max_speed) noexcept {
    if (!is_canon_ptr(ctrl) || !is_canon_ptr(reader_inst) ||
        !std::isfinite(max_speed) || max_speed < 0.0f) {
        return false;
    }
    uint64_t clamped_handles[128]{};
    alignas(16) float clamped_vels[128][4]{};
    int32_t clamped_count = 0;

    // Phase 1: read bone linear velocities via PhysicsWorldReader::vt+0x098 (0x36D1EE0)
    // before acquiring PhysicsWorldWriter.
    std::uintptr_t rvt = 0;
    if (!seh_physics_world_ready(reader_inst, mgr_addr, rvt)) return false;
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(sub)) return false;
        const auto rd = *reinterpret_cast<const std::uintptr_t*>(sub + 0x80u);
        if (!is_canon_ptr(rd)) return false;
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t count = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(bodies) || count <= 0 || count > 128) return false;

        const auto fn_get_vel = reinterpret_cast<PhysicsReaderGetBodyVelFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x098u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_vel))) return false;

        const float max_sq = max_speed * max_speed;
        for (int32_t i = 0; i < count; ++i) {
            const uint64_t handle = *reinterpret_cast<const uint64_t*>(
                bodies + static_cast<std::uintptr_t>(i) * 8u);
            if (handle == 0ULL || handle == ~0ULL) continue;
            alignas(16) float lin4[4]{};
            alignas(16) float ang4[4]{};
            fn_get_vel(reader_inst, handle, lin4, ang4);
            const float spd_sq = lin4[0] * lin4[0] + lin4[1] * lin4[1] + lin4[2] * lin4[2];
            if (std::isfinite(spd_sq) && spd_sq > max_sq) {
                const float spd = std::sqrt(spd_sq);
                if (spd > 1e-4f) {
                    const float k = max_speed / spd;
                    clamped_handles[clamped_count] = handle;
                    clamped_vels[clamped_count][0] = lin4[0] * k;
                    clamped_vels[clamped_count][1] = lin4[1] * k;
                    clamped_vels[clamped_count][2] = lin4[2] * k;
                    clamped_vels[clamped_count][3] = 0.0f;
                    ++clamped_count;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (clamped_count <= 0) return false;

    // Phase 2: write clamped raw linear velocities via PhysicsWorldWriter::vt+0x2C8 (0x36BB910).
    std::uintptr_t wvt = 0;
    if (!seh_physics_world_ready(world_inst, mgr_addr, wvt)) return false;
    __try {
        const auto fn_set_lin = reinterpret_cast<PhysicsSetBodyVec4Fn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2C8u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_set_lin))) return false;
        for (int32_t i = 0; i < clamped_count; ++i) {
            fn_set_lin(world_inst, clamped_handles[i], clamped_vels[i], 1u);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// --- Destruction globals ---
void resolve_destruction_globals_locked() {
    if (g_bp.destruction_resolved) return;
    g_bp.destruction_resolved = true;
    for (auto& g : g_bp.globals) {
        if (cdal_build_supports(g.id, 0)) {
            g.base_addr = cdal_address(g.id);
            if (g.id == cdal::ids::pa::GlobalVariableFloat::Instance_DA6737F6) {
                g_bp.addr_id_6014.store(g.base_addr, std::memory_order_release);
            }
        }
    }
}

void capture_destruction_max_pieces_baseline_locked() {
    resolve_destruction_globals_locked();
    for (auto& g : g_bp.globals) {
        if (g.kind == GlobalKind::IntMaxPieces && g.base_addr && !g.orig_saved) {
            int32_t v = 100000;
            if (seh_read_i32(g.base_addr + kGlobalValueOffset, v) && v > 0) {
                g.orig_i32 = v;
                g.orig_saved = true;
                if (!g_bp.max_pieces_user_set && g.id == cdal::ids::pa::GlobalVariableInt::Instance_AE5BFBA3) {
                    g_bp.max_pieces = v;
                }
            }
        }
    }
}

bool apply_destruction_locked(std::string& error) {
    resolve_destruction_globals_locked();
    const float eff_life = std::clamp(g_bp.destruction_lifetime_scale * g_bp.destruction_hook_scale, 0.05f, 100.0f);
    const float eff_fade = std::clamp(g_bp.debris_fade_scale, 0.05f, 100.0f);
    const float eff_dist = std::clamp(g_bp.distance_scale, 0.1f, 20.0f);
    const bool persist = g_bp.persistent;
    const bool full_phys = g_bp.full_physics_debris;
    std::size_t applied = 0;
    for (auto& g : g_bp.globals) {
        if (!g.base_addr) continue;
        const std::uintptr_t val_addr = g.base_addr + kGlobalValueOffset;
        switch (g.kind) {
        case GlobalKind::IntMaxPieces: {
            if (!g.orig_saved) {
                int32_t v = 100000;
                if (!seh_read_i32(val_addr, v)) continue;
                g.orig_i32 = v;
                g.orig_saved = true;
                if (!g_bp.max_pieces_user_set) g_bp.max_pieces = v;
            }
            const int32_t desired = std::clamp(g_bp.max_pieces, 100, 10000000);
            if (seh_write_i32(val_addr, desired)) {
                g.dirty = (desired != g.orig_i32);
                ++applied;
            }
            break;
        }
        case GlobalKind::BoolEarlyCull:
        case GlobalKind::BoolStandinOpt:
        case GlobalKind::BoolDebrisNoCull: {
            if (!g.orig_saved) {
                uint8_t v = 1;
                if (!seh_read_u8(val_addr, v)) continue;
                g.orig_u8 = v;
                g.orig_saved = true;
            }
            uint8_t desired = g.orig_u8;
            if (g.kind == GlobalKind::BoolEarlyCull) {
                desired = (persist || g_bp.debris_no_cull) ? 0u : g.orig_u8;
            } else if (g.kind == GlobalKind::BoolDebrisNoCull) {
                // ID 6021 (0x73CB2C8, default 0) forces non-physics stand-in mode when
                // ID 6020 != 0 and ID 6021 != 0 (0x03BFE72B, 0x03C01ED4). Never write 1.
                desired = g_bp.debris_no_cull ? 0u : g.orig_u8;
            } else {
                desired = (full_phys || g_bp.debris_no_cull) ? 0u : g.orig_u8;
            }
            if (seh_write_u8(val_addr, desired)) {
                g.dirty = (desired != g.orig_u8);
                ++applied;
            }
            break;
        }
        case GlobalKind::FloatLifetime:
        case GlobalKind::FloatFadeGate:
        case GlobalKind::FloatFadeDuration:
        case GlobalKind::FloatFadeDistance:
        case GlobalKind::FloatLargeSizeThreshold:
        case GlobalKind::FloatStandinFadeStart:
        case GlobalKind::FloatStandinBodyThreshold:
        case GlobalKind::FloatStandinMaxSize: {
            if (!g.orig_saved) {
                float v = 1.0f;
                if (!seh_read_f32(val_addr, v) || v < 0.0f) continue;
                g.orig_f32 = v;
                g.orig_saved = true;
            }
            float desired = g.orig_f32;
            switch (g.kind) {
            case GlobalKind::FloatLifetime:
                desired = g.orig_f32 * eff_life;
                if (persist) desired = (std::max)(desired, 86400.0f);
                break;
            case GlobalKind::FloatFadeGate:
                // ID 6014 (0x073CAFF8, vanilla 1.0f): normal destructible props initialize
                // piece->+0x28 = 1.0f in 0x03BFCC50, and 0x03BFDBE0 (0x03BFDC98) plus
                // 0x03C01660 (0x03C0175F) execute `vcomiss [0x073CAFF8], [piece+0x28]; ja abort`.
                // Never inflate above g.orig_f32 (1.0f), or fracture execution aborts silently
                // before debris bodies are created.
                desired = (std::min)(g.orig_f32, g.orig_f32 * eff_fade);
                break;
            case GlobalKind::FloatFadeDuration:
                // ID 6013 (0x073CAFA8, vanilla 9.0f): fade-out duration added at 0x03BF5C19.
                desired = g.orig_f32 * eff_fade;
                break;
            case GlobalKind::FloatFadeDistance:
                desired = g.orig_f32 * eff_dist;
                if (persist) desired = (std::max)(desired, 2000.0f);
                break;
            case GlobalKind::FloatLargeSizeThreshold:
                desired = persist ? 0.0f : (g.orig_f32 / (std::max)(1.0f, std::sqrt(eff_life)));
                break;
            case GlobalKind::FloatStandinFadeStart:
                // ID 6025 (200.0): keep strictly < ID 6026 (2000.0) so (val_6026 - val_6025) never reaches 0.
                desired = full_phys ? (std::max)(g.orig_f32, 100000.0f)
                                    : (g.orig_f32 * (std::max)(1.0f, eff_dist));
                break;
            case GlobalKind::FloatStandinBodyThreshold:
                desired = full_phys ? (std::max)(g.orig_f32, 200000.0f)
                                    : (g.orig_f32 * (std::max)(1.0f, eff_dist));
                break;
            case GlobalKind::FloatStandinMaxSize:
                desired = full_phys ? 0.0f : g.orig_f32;
                break;
            default:
                break;
            }
            if (seh_write_f32(val_addr, desired)) {
                g.dirty = (std::fabs(desired - g.orig_f32) > 1e-5f);
                ++applied;
            }
            break;
        }
        }
    }
    if (applied == 0u) {
        error = "Destruction GlobalVariable CDAL IDs unavailable on this build";
        return false;
    }
    return true;
}

// --- NPC Collision ---
std::uintptr_t find_can_actors_collide_addr() noexcept {
    if (!cdal_build_supports(cdal::ids::Unclassified::ClearTheRoadFunctionA, 0) ||
        !cdal_build_supports(cdal::ids::Unclassified::ClearTheRoadSiteA, 0)) {
        return 0;
    }
    const auto fn_5563 = cdal_address(cdal::ids::Unclassified::ClearTheRoadFunctionA);
    const auto site_5561 = cdal_address(cdal::ids::Unclassified::ClearTheRoadSiteA);
    if (!fn_5563 || !site_5561) return 0;
    const auto bytes = cdal::hooks::read_original(fn_5563, 0x1000);
    if (bytes.size() < 64) return 0;
    for (std::size_t i = 0; i + 5 <= bytes.size(); ++i) {
        if (bytes[i] != 0xE8) continue;
        int32_t rel = 0;
        std::memcpy(&rel, &bytes[i + 1], 4);
        const std::uintptr_t target = fn_5563 + i + 5 + static_cast<std::intptr_t>(rel);
        if (target < site_5561 && (site_5561 - target) < 0x180u) {
            return target;
        }
    }
    return 0;
}

uint8_t __fastcall detour_can_actors_collide(std::uintptr_t ctx, std::uintptr_t other_actor) {
    const auto orig = g_bp.hook_collision.original();
    const bool allow_collision = g_bp.npc_collision.load(std::memory_order_acquire);
    const uint32_t pkey = current_player_key();

    std::uintptr_t owner_actor = 0;
    const bool have_owner_actor = seh_read_collision_owner_actor(ctx, owner_actor);
    uint32_t owner_key = 0;
    const bool have_owner_key = have_owner_actor && seh_read_actor_key(owner_actor, g_bp.actor_offs.off_ak, owner_key);
    uint32_t other_key = 0;
    const bool have_other_key = seh_read_actor_key(other_actor, g_bp.actor_offs.off_ak, other_key);

    if (!allow_collision && have_other_key && other_key != 0u &&
        (!have_owner_key || owner_key != other_key) &&
        (pkey == 0u || other_key != pkey || (have_owner_key && owner_key != pkey))) {
        return 0u;
    }

    const uint8_t orig_res = orig ? orig(ctx, other_actor) : 1u;

    const bool player_is_owner = (pkey != 0u && have_owner_key && owner_key == pkey);
    const bool player_is_other = (pkey != 0u && have_other_key && other_key == pkey);
    if (orig_res != 0u &&
        g_bp.sprint_bump_trips.load(std::memory_order_acquire) &&
        (player_is_owner != player_is_other)) {
        const std::uintptr_t player_actor = player_is_owner ? owner_actor : other_actor;
        const std::uintptr_t npc_actor = player_is_owner ? other_actor : owner_actor;
        const uint32_t npc_key = player_is_owner ? other_key : owner_key;
        if (npc_key != 0u && is_canon_ptr(npc_actor) && is_canon_ptr(player_actor) &&
            !combat_anim_runtime::is_actor_in_attack_action(player_actor)) {
            const float min_spd = std::clamp(g_bp.sprint_bump_min_speed.load(std::memory_order_acquire), 1.0f, 30.0f);
            const float cur_spd = g_bp.player_horiz_speed.load(std::memory_order_acquire);
            if (cur_spd >= min_spd) {
                // PF-105: CanActorsCollide's caller falls through even when capsules do not overlap.
                // Require tight 3D separation (horiz <= 1.25m, |dy| <= 1.20m) and forward velocity
                // alignment (dot > 0.55) so NPCs behind or beside Kliff are never tripped.
                const float raw_vx = g_bp.player_vx.load(std::memory_order_acquire);
                const float raw_vz = g_bp.player_vz.load(std::memory_order_acquire);
                const float vlen = std::sqrt(raw_vx * raw_vx + raw_vz * raw_vz);
                double ppos[3]{}, npos[3]{};
                bool pyok = false, nyok = false;
                double pyaw = 0.0, nyaw = 0.0;
                float vx = 0.0f, vz = 0.0f;
                bool geom_ok = false;
                if (vlen > 1e-4f &&
                    seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, player_actor, ppos, pyok, pyaw) &&
                    seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, npc_actor, npos, nyok, nyaw)) {
                    const float dx = static_cast<float>(npos[0] - ppos[0]);
                    const float dy = static_cast<float>(npos[1] - ppos[1]);
                    const float dz = static_cast<float>(npos[2] - ppos[2]);
                    const float horiz_dist = std::sqrt(dx * dx + dz * dz);
                    if (horiz_dist > 1e-4f && horiz_dist <= 1.25f && std::fabs(dy) <= 1.20f) {
                        vx = raw_vx / vlen;
                        vz = raw_vz / vlen;
                        const float dot = vx * (dx / horiz_dist) + vz * (dz / horiz_dist);
                        geom_ok = (dot > 0.55f);
                    }
                }
                std::uintptr_t comps = 0;
                bool dead = false, fatal = false;
                std::uintptr_t status_comp = 0;
                if (geom_ok &&
                    seh_read_any_actor_comps(npc_actor, g_bp.actor_offs.off_comp, comps) &&
                    seh_is_actor_dead_or_fatal(comps, g_bp.actor_offs.off_dead_flag, dead, fatal) &&
                    !dead && !fatal &&
                    !seh_is_actor_in_catch(comps) &&
                    !seh_is_actor_falling(comps) &&
                    !seh_actor_mounted(npc_actor, g_bp.actor_offs.off_comp) &&
                    seh_read_ptr(comps + 0x20u, status_comp) &&
                    !seh_is_actor_boss(status_comp, g_bp.addr_char_static_table, g_bp.fn_char_static_lookup)) {
                    // The aggro reader acquires an actor scope. Defer it to FRAME and
                    // coalesce repeated collision tests for the same pair until then.
                    const float imp = std::clamp(g_bp.sprint_bump_impulse.load(std::memory_order_acquire), 0.0f, 30.0f);
                    PendingFallJob job{};
                    job.bump_player_key = pkey;
                    job.req.actor_key = npc_key;
                    job.req.client_actor = npc_actor;
                    job.req.ix = vx * imp;
                    job.req.iy = 0.35f * imp;
                    job.req.iz = vz * imp;
                    job.req.cliff_fall = true;
                    job.created_at = std::chrono::steady_clock::now();
                    std::lock_guard<std::mutex> flk(g_bp.fall_queue_mutex);
                    if (g_bp.pending_falls.size() < 16u &&
                        std::none_of(g_bp.pending_falls.begin(), g_bp.pending_falls.end(),
                                     [pkey, npc_key](const PendingFallJob& queued) {
                                         return queued.bump_player_key == pkey && queued.req.actor_key == npc_key;
                                     })) {
                        g_bp.pending_falls.push_back(job);
                        g_bp.pending_fall_count.store(static_cast<uint32_t>(g_bp.pending_falls.size()),
                                                      std::memory_order_release);
                    }
                }
            }
        }
    }

    return orig_res;
}

bool ensure_collision_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    resolve_extra_addrs_locked();
    if (g_bp.collision_ready) return true;
    if (g_bp.collision_attempted) {
        error = g_bp.collision_err;
        return false;
    }
    g_bp.collision_attempted = true;
    const auto target = find_can_actors_collide_addr();
    if (!target) {
        g_bp.collision_err = "ClearTheRoad collision helper unresolved on this build";
        error = g_bp.collision_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_collision.install_at(target, &detour_can_actors_collide,
                                        {"BSX.Lua.Physics.Collision", 0}, &h_err)) {
        g_bp.collision_err = h_err.empty() ? "failed hooking actor collision helper" : h_err;
        error = g_bp.collision_err;
        return false;
    }
    g_bp.collision_ready = true;
    return true;
}

// --- Ragdoll helpers & globals ---
void resolve_ragdoll_globals_locked() noexcept {
    if (g_bp.ragdoll_globals_resolved) return;
    g_bp.ragdoll_globals_resolved = true;
    if (cdal_build_supports(cdal::ids::ActorGarbageCollection::DeadBodyMinAgeMs, 0)) {
        g_bp.addr_dead_age_ms = cdal_address(cdal::ids::ActorGarbageCollection::DeadBodyMinAgeMs);
    }
    if (cdal_build_supports(cdal::ids::ActorGarbageCollection::MaxDeadBodyCount, 0)) {
        g_bp.addr_max_dead_bodies = cdal_address(cdal::ids::ActorGarbageCollection::MaxDeadBodyCount);
    }
    if (cdal_build_supports(cdal::ids::ActorGarbageCollection::MarkedDeadBodyGraceMs, 0)) {
        g_bp.addr_marked_grace_ms = cdal_address(cdal::ids::ActorGarbageCollection::MarkedDeadBodyGraceMs);
    }
    if (cdal_build_supports(cdal::ids::ClientActorManager::MaxDeadActorCount, 0)) {
        g_bp.addr_client_max_dead = cdal_address(cdal::ids::ClientActorManager::MaxDeadActorCount);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::UseBakedDiePose, 0)) {
        g_bp.addr_use_baked_die_pose = cdal_address(cdal::ids::Ragdoll::UseBakedDiePose);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::EnablePenetrationCheck, 0)) {
        g_bp.addr_enable_penetration_check = cdal_address(cdal::ids::Ragdoll::EnablePenetrationCheck);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::DieImpulseMinSpeed, 0)) {
        g_bp.addr_die_impulse_min = cdal_address(cdal::ids::Ragdoll::DieImpulseMinSpeed);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::DieImpulseMaxSpeed, 0)) {
        g_bp.addr_die_impulse_max = cdal_address(cdal::ids::Ragdoll::DieImpulseMaxSpeed);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::EnableVelocityStabilizer, 0)) {
        g_bp.addr_enable_vel_stabilizer = cdal_address(cdal::ids::Ragdoll::EnableVelocityStabilizer);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::EnableEarlyFreeze, 0)) {
        g_bp.addr_enable_early_freeze = cdal_address(cdal::ids::Ragdoll::EnableEarlyFreeze);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::MaxActiveSimSeconds, 0)) {
        g_bp.addr_max_active_sim_sec = cdal_address(cdal::ids::Ragdoll::MaxActiveSimSeconds);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::SettledFreezeDelaySeconds, 0)) {
        g_bp.addr_settled_freeze_delay_sec = cdal_address(cdal::ids::Ragdoll::SettledFreezeDelaySeconds);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::StaticFreezeTimeoutSeconds, 0)) {
        g_bp.addr_static_freeze_timeout_sec = cdal_address(cdal::ids::Ragdoll::StaticFreezeTimeoutSeconds);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::MaxLinearSpeedClamp, 0)) {
        g_bp.addr_max_lin_speed_clamp = cdal_address(cdal::ids::Ragdoll::MaxLinearSpeedClamp);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::MaxAngularSpeedClamp, 0)) {
        g_bp.addr_max_ang_speed_clamp = cdal_address(cdal::ids::Ragdoll::MaxAngularSpeedClamp);
    }
}

void capture_ragdoll_baselines_locked() noexcept {
    resolve_ragdoll_globals_locked();
    resolve_physics_world_addrs_locked();
    if (g_bp.addr_dead_age_ms && !g_bp.orig_dead_age_saved) {
        int32_t v = 10000;
        if (seh_read_i32(g_bp.addr_dead_age_ms, v) && v >= 0) {
            g_bp.orig_dead_age_ms = v;
            g_bp.orig_dead_age_saved = true;
            if (!g_bp.corpse_lifetime_user_set) {
                g_bp.corpse_lifetime_sec = static_cast<float>(v) / 1000.0f;
            }
        }
    }
    if (g_bp.addr_max_dead_bodies && !g_bp.orig_max_dead_saved) {
        int32_t v = 30;
        if (seh_read_i32(g_bp.addr_max_dead_bodies, v) && v >= 0) {
            g_bp.orig_max_dead_bodies = v;
            g_bp.orig_max_dead_saved = true;
            if (!g_bp.max_dead_bodies_user_set) {
                g_bp.max_dead_bodies = v;
            }
        }
    }
    if (g_bp.addr_marked_grace_ms && !g_bp.orig_marked_grace_saved) {
        int32_t v = 10000;
        if (seh_read_i32(g_bp.addr_marked_grace_ms, v) && v >= 0) {
            g_bp.orig_marked_grace_ms = v;
            g_bp.orig_marked_grace_saved = true;
        }
    }
    if (g_bp.addr_client_max_dead && !g_bp.orig_client_max_dead_saved) {
        int32_t v = 20;
        if (seh_read_i32(g_bp.addr_client_max_dead, v) && v >= 0) {
            g_bp.orig_client_max_dead = v;
            g_bp.orig_client_max_dead_saved = true;
        }
    }
    if (g_bp.addr_use_baked_die_pose && !g_bp.orig_use_baked_saved) {
        uint8_t v = 1;
        if (seh_read_u8(g_bp.addr_use_baked_die_pose, v)) {
            g_bp.orig_use_baked_die_pose = v;
            g_bp.orig_use_baked_saved = true;
        }
    }
    if (g_bp.addr_enable_penetration_check && !g_bp.orig_penetration_saved) {
        uint8_t v = 1;
        if (seh_read_u8(g_bp.addr_enable_penetration_check, v)) {
            g_bp.orig_enable_penetration_check = v;
            g_bp.orig_penetration_saved = true;
        }
    }
    if (g_bp.addr_die_impulse_min && !g_bp.orig_die_impulse_min_saved) {
        float v = 2.0f;
        if (seh_read_f32(g_bp.addr_die_impulse_min, v) && v >= 0.0f) {
            g_bp.orig_die_impulse_min = v;
            g_bp.orig_die_impulse_min_saved = true;
        }
    }
    if (g_bp.addr_die_impulse_max && !g_bp.orig_die_impulse_max_saved) {
        float v = 8.0f;
        if (seh_read_f32(g_bp.addr_die_impulse_max, v) && v >= 0.0f) {
            g_bp.orig_die_impulse_max = v;
            g_bp.orig_die_impulse_max_saved = true;
        }
    }
    if (g_bp.addr_enable_vel_stabilizer && !g_bp.orig_vel_stabilizer_saved) {
        uint8_t v = 1;
        if (seh_read_u8(g_bp.addr_enable_vel_stabilizer, v)) {
            g_bp.orig_vel_stabilizer = v;
            g_bp.orig_vel_stabilizer_saved = true;
        }
    }
    if (g_bp.addr_enable_early_freeze && !g_bp.orig_early_freeze_saved) {
        uint8_t v = 1;
        if (seh_read_u8(g_bp.addr_enable_early_freeze, v)) {
            g_bp.orig_early_freeze = v;
            g_bp.orig_early_freeze_saved = true;
        }
    }
    if (g_bp.addr_max_active_sim_sec && !g_bp.orig_max_active_sim_saved) {
        float v = 10.0f;
        if (seh_read_f32(g_bp.addr_max_active_sim_sec, v) && v > 0.0f) {
            g_bp.orig_max_active_sim_sec = v;
            g_bp.orig_max_active_sim_saved = true;
        }
    }
    if (g_bp.addr_settled_freeze_delay_sec && !g_bp.orig_settled_freeze_saved) {
        float v = 5.0f;
        if (seh_read_f32(g_bp.addr_settled_freeze_delay_sec, v) && v > 0.0f) {
            g_bp.orig_settled_freeze_delay_sec = v;
            g_bp.orig_settled_freeze_saved = true;
        }
    }
    if (g_bp.addr_static_freeze_timeout_sec && !g_bp.orig_static_freeze_saved) {
        float v = 10.0f;
        if (seh_read_f32(g_bp.addr_static_freeze_timeout_sec, v) && v > 0.0f) {
            g_bp.orig_static_freeze_timeout_sec = v;
            g_bp.orig_static_freeze_saved = true;
        }
    }
    if (g_bp.addr_max_lin_speed_clamp && !g_bp.orig_max_lin_speed_saved) {
        float v = 60.0f;
        if (seh_read_f32(g_bp.addr_max_lin_speed_clamp, v) && v > 0.0f) {
            g_bp.orig_max_lin_speed_clamp = v;
            g_bp.orig_max_lin_speed_saved = true;
        }
    }
    if (g_bp.addr_max_ang_speed_clamp && !g_bp.orig_max_ang_speed_saved) {
        float v = 720.0f;
        if (seh_read_f32(g_bp.addr_max_ang_speed_clamp, v) && v > 0.0f) {
            g_bp.orig_max_ang_speed_clamp = v;
            g_bp.orig_max_ang_speed_saved = true;
        }
    }
}

void apply_use_baked_die_pose_locked(bool disable_baked) noexcept {
    capture_ragdoll_baselines_locked();
    if (g_bp.addr_use_baked_die_pose && g_bp.orig_use_baked_saved) {
        const bool want_disable = disable_baked ||
            g_bp.ragdoll_instant_free_fall.load(std::memory_order_acquire) ||
            g_bp.frame0_death_ragdoll.load(std::memory_order_acquire);
        const uint8_t desired = want_disable ? 0u : g_bp.orig_use_baked_die_pose;
        if (seh_write_u8(g_bp.addr_use_baked_die_pose, desired)) {
            g_bp.dirty_use_baked = (desired != g_bp.orig_use_baked_die_pose);
        }
    }
}

void apply_ragdoll_stability_globals_locked(bool never_freeze, bool unclamp_speed) noexcept {
    capture_ragdoll_baselines_locked();
    if (g_bp.addr_enable_vel_stabilizer && g_bp.orig_vel_stabilizer_saved) {
        // EnableVelocityStabilizer (ID 6190) is Pearl Abyss's anti-flyaway spike clamp, NOT a corpse
        // freeze timer. Keep it active under never_freeze and disable only when unclamp_speed is on.
        const uint8_t desired = unclamp_speed ? 0u : g_bp.orig_vel_stabilizer;
        if (seh_write_u8(g_bp.addr_enable_vel_stabilizer, desired)) {
            g_bp.dirty_vel_stabilizer = (desired != g_bp.orig_vel_stabilizer);
        }
    }
    if (g_bp.addr_enable_early_freeze && g_bp.orig_early_freeze_saved) {
        // Ragdoll::EnableEarlyFreeze (0x73A8DE8) has inverted polarity:
        // 1 = honor float timeouts (MaxActiveSim/SettledFreezeDelay/StaticFreezeTimeout),
        // 0 = freeze early immediately. Keep 1 while never_freeze is active.
        const uint8_t desired = never_freeze ? 1u : g_bp.orig_early_freeze;
        if (seh_write_u8(g_bp.addr_enable_early_freeze, desired)) {
            g_bp.dirty_early_freeze = (desired != g_bp.orig_early_freeze);
        }
    }
    if (g_bp.addr_max_active_sim_sec && g_bp.orig_max_active_sim_saved) {
        const float desired = never_freeze ? 3600.0f : g_bp.orig_max_active_sim_sec;
        if (seh_write_f32(g_bp.addr_max_active_sim_sec, desired)) {
            g_bp.dirty_max_active_sim = (std::fabs(desired - g_bp.orig_max_active_sim_sec) > 1e-4f);
        }
    }
    if (g_bp.addr_settled_freeze_delay_sec && g_bp.orig_settled_freeze_saved) {
        const float desired = never_freeze ? 3600.0f : g_bp.orig_settled_freeze_delay_sec;
        if (seh_write_f32(g_bp.addr_settled_freeze_delay_sec, desired)) {
            g_bp.dirty_settled_freeze = (std::fabs(desired - g_bp.orig_settled_freeze_delay_sec) > 1e-4f);
        }
    }
    if (g_bp.addr_static_freeze_timeout_sec && g_bp.orig_static_freeze_saved) {
        const float desired = never_freeze ? 3600.0f : g_bp.orig_static_freeze_timeout_sec;
        if (seh_write_f32(g_bp.addr_static_freeze_timeout_sec, desired)) {
            g_bp.dirty_static_freeze = (std::fabs(desired - g_bp.orig_static_freeze_timeout_sec) > 1e-4f);
        }
    }
    if (g_bp.addr_max_lin_speed_clamp && g_bp.orig_max_lin_speed_saved) {
        const float desired = unclamp_speed ? 10000.0f : g_bp.orig_max_lin_speed_clamp;
        if (seh_write_f32(g_bp.addr_max_lin_speed_clamp, desired)) {
            g_bp.dirty_max_lin_speed = (std::fabs(desired - g_bp.orig_max_lin_speed_clamp) > 1e-4f);
        }
    }
    if (g_bp.addr_max_ang_speed_clamp && g_bp.orig_max_ang_speed_saved) {
        const float desired = unclamp_speed ? 100000.0f : g_bp.orig_max_ang_speed_clamp;
        if (seh_write_f32(g_bp.addr_max_ang_speed_clamp, desired)) {
            g_bp.dirty_max_ang_speed = (std::fabs(desired - g_bp.orig_max_ang_speed_clamp) > 1e-4f);
        }
    }
}

bool seh_read_actor_comps(const ActorOffsets& offs, std::uintptr_t actor, std::uintptr_t& out_comps) noexcept {
    out_comps = 0;
    if (!offs.valid || !is_canon_ptr(actor)) return false;
    __try {
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(actor);
        if (vt != offs.vt_cn && vt != offs.vt_cc) return false;
        const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + offs.off_comp);
        if (!is_canon_ptr(comps)) return false;
        out_comps = comps;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_comps = 0;
        return false;
    }
}

bool seh_resolve_ragdoll_comp(std::uintptr_t comps, std::uintptr_t sub1_off, std::uintptr_t sub2_off,
                              std::uintptr_t& out_comp) noexcept {
    out_comp = 0;
    if (!is_canon_ptr(comps)) return false;
    __try {
        const auto s1 = *reinterpret_cast<const std::uintptr_t*>(comps + sub1_off);
        if (!is_canon_ptr(s1)) return false;
        const auto s2 = *reinterpret_cast<const std::uintptr_t*>(s1 + sub2_off);
        if (!is_canon_ptr(s2)) return false;
        const auto inner = *reinterpret_cast<const std::uintptr_t*>(s2 + 0x18u);
        if (!is_canon_ptr(inner)) return false;
        out_comp = s2;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_comp = 0;
        return false;
    }
}

bool seh_resolve_ragdoll_controller(std::uintptr_t ragdoll_subcomp, std::uintptr_t type_id_addr,
                                    FindCompEntryFn find_fn, CastPhysicsOwnerFn cast_fn,
                                    std::uintptr_t& out_ctrl) noexcept {
    out_ctrl = 0;
    if (!is_canon_ptr(ragdoll_subcomp)) return false;
    __try {
        const auto inner = *reinterpret_cast<const std::uintptr_t*>(ragdoll_subcomp + 0x18u);
        if (!is_canon_ptr(inner)) return false;
        const auto node = *reinterpret_cast<const std::uintptr_t*>(inner + 0x130u);
        if (!is_canon_ptr(node)) return false;
        const auto a0 = *reinterpret_cast<const std::uintptr_t*>(node);
        if (!is_canon_ptr(a0)) return false;
        const auto rdx = *reinterpret_cast<const std::uintptr_t*>(a0 + 0x08u);
        if (!is_canon_ptr(rdx)) return false;

        uint32_t type_id = 0;
        if (is_canon_ptr(type_id_addr)) {
            type_id = *reinterpret_cast<const uint32_t*>(type_id_addr);
        }

        std::uintptr_t ctrl = 0;
        if (type_id == 0u) {
            const auto p1 = *reinterpret_cast<const std::uintptr_t*>(rdx + 0x50u);
            if (!is_canon_ptr(p1)) return false;
            const auto p2 = *reinterpret_cast<const std::uintptr_t*>(p1 + 0x08u);
            if (!is_canon_ptr(p2)) return false;
            if (*reinterpret_cast<const uint8_t*>(p2 + 0x15u) != 0u) return false;
            const auto owner = p2 - 0x28u;
            ctrl = *reinterpret_cast<const std::uintptr_t*>(owner + 0x1E8u);
        } else if (find_fn != nullptr && cast_fn != nullptr) {
            const auto table = *reinterpret_cast<const std::uintptr_t*>(rdx + 0xB0u);
            if (!is_canon_ptr(table)) return false;
            const auto entry = find_fn(table, reinterpret_cast<const uint32_t*>(type_id_addr));
            if (!is_canon_ptr(entry)) return false;
            const auto p1 = *reinterpret_cast<const std::uintptr_t*>(entry + 0x28u);
            if (!is_canon_ptr(p1)) return false;
            const auto p2 = *reinterpret_cast<const std::uintptr_t*>(p1 + 0x08u);
            if (!is_canon_ptr(p2)) return false;
            if (*reinterpret_cast<const uint8_t*>(p2 + 0x15u) != 0u) return false;
            const auto owner = cast_fn(p2 - 0x28u);
            if (!is_canon_ptr(owner)) return false;
            ctrl = *reinterpret_cast<const std::uintptr_t*>(owner + 0x1E8u);
        }
        if (!is_canon_ptr(ctrl)) return false;
        out_ctrl = ctrl;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ctrl = 0;
        return false;
    }
}

bool seh_get_default_preset_name_str(GetDefaultRagdollPresetNameFn fn, uint32_t preset_idx,
                                     std::uintptr_t& out_pa_str) noexcept {
    out_pa_str = 0;
    if (!fn) return false;
    __try {
        const auto* slot = fn(preset_idx);
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(slot))) return false;
        const auto pa_str = *slot;
        if (!is_canon_ptr(pa_str)) return false;
        out_pa_str = pa_str;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_pa_str = 0;
        return false;
    }
}

bool seh_call_request_preset_2346(RequestRagdollPresetFn fn, std::uintptr_t ctrl,
                                  const void* req_38, uint8_t& out_ok) noexcept {
    out_ok = 0;
    if (!fn || !is_canon_ptr(ctrl) || !req_38) return false;
    __try {
        out_ok = fn(ctrl, req_38);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ok = 0;
        return false;
    }
}

bool seh_read_u32(std::uintptr_t addr, uint32_t& out) noexcept {
    out = 0;
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const volatile uint32_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

bool seh_read_ctrl_tick_count(std::uintptr_t ctrl, uint32_t& out_ticks) noexcept {
    return is_canon_ptr(ctrl) && seh_read_u32(ctrl + 0x4E4u, out_ticks);
}

bool seh_read_req_preset_name(const void* req_38, std::uintptr_t& out_pa_str) noexcept {
    out_pa_str = 0;
    const auto p = reinterpret_cast<std::uintptr_t>(req_38);
    if (!is_canon_ptr(p)) return false;
    __try {
        const auto s = *reinterpret_cast<const std::uintptr_t*>(p);
        if (!is_canon_ptr(s)) return false;
        out_pa_str = s;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_pa_str = 0;
        return false;
    }
}

bool seh_pa_str_equals_ci(std::uintptr_t pa_str, const char* expected) noexcept {
    if (!is_canon_ptr(pa_str) || !expected) return false;
    char buf[64]{};
    __try {
        const auto cstr = *reinterpret_cast<const char* const*>(pa_str);
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(cstr))) return false;
        std::size_t i = 0;
        while (i + 1u < sizeof(buf)) {
            const char ch = cstr[i];
            buf[i] = ch;
            if (ch == '\0') break;
            ++i;
        }
        buf[sizeof(buf) - 1u] = '\0';
        return equals_ci_cstr(buf, expected);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool is_pa_str_preset_ci(std::uintptr_t pa_str, uint32_t default_idx, const char* name) noexcept {
    if (!is_canon_ptr(pa_str)) return false;
    std::uintptr_t def_str = 0;
    if (g_bp.fn_get_default_preset_name &&
        seh_get_default_preset_name_str(g_bp.fn_get_default_preset_name, default_idx, def_str) &&
        def_str == pa_str) {
        return true;
    }
    return seh_pa_str_equals_ci(pa_str, name);
}

constexpr uint64_t kDeadRagdollLockTtlMs = 12000ULL;

void refresh_dead_lock_active_locked(uint64_t now) noexcept {
    uint32_t active = 0u;
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl == 0u) continue;
        if (now < e.locked_ms || (now - e.locked_ms) > kDeadRagdollLockTtlMs) {
            e = DeadRagdollLockEntry{};
            continue;
        }
        ++active;
    }
    g_bp.dead_ragdoll_lock_active.store(active, std::memory_order_release);
}

void clear_dead_ragdoll_locks() noexcept {
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    std::memset(g_bp.dead_ragdoll_locks, 0, sizeof(g_bp.dead_ragdoll_locks));
    g_bp.dead_ragdoll_lock_cursor = 0;
    g_bp.dead_ragdoll_lock_active.store(0u, std::memory_order_release);
}

void clear_dead_ragdoll_pure_flags() noexcept {
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl != 0u) {
            e.pure_dynamic = false;
            e.zero_spin_ticks = 0u;
        }
    }
    refresh_dead_lock_active_locked(now);
}

void lock_dead_ragdoll(std::uintptr_t ctrl, std::uintptr_t ragdoll_comp, std::uintptr_t state_mgr,
                       uint32_t actor_key, bool pure_dynamic, bool arm_frame0_clamp = false) noexcept {
    if (!is_canon_ptr(ctrl)) return;
    uint32_t ticks = 0;
    (void)seh_read_ctrl_tick_count(ctrl, ticks);
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    DeadRagdollLockEntry* target = nullptr;
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl == ctrl) {
            target = &e;
            break;
        }
    }
    if (!target) {
        for (auto& e : g_bp.dead_ragdoll_locks) {
            if (e.ctrl == 0u) {
                target = &e;
                break;
            }
        }
    }
    if (!target) {
        target = &g_bp.dead_ragdoll_locks[g_bp.dead_ragdoll_lock_cursor % 64u];
        g_bp.dead_ragdoll_lock_cursor = (g_bp.dead_ragdoll_lock_cursor + 1u) % 64u;
    }
    const bool reused_same = (target->ctrl == ctrl);
    target->ctrl = ctrl;
    target->ragdoll_comp = ragdoll_comp;
    target->state_mgr = state_mgr;
    target->actor_key = actor_key;
    target->locked_ms = now;
    target->min_tick_count = ticks;
    target->zero_spin_ticks = pure_dynamic ? 2u : 0u;
    target->frame0_clamp_ticks = arm_frame0_clamp ? 3u : (reused_same ? target->frame0_clamp_ticks : 0u);
    target->pure_dynamic = pure_dynamic;
    refresh_dead_lock_active_locked(now);
}

bool consume_dead_zero_spin_tick(std::uintptr_t ctrl) noexcept {
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) == 0u || !is_canon_ptr(ctrl)) {
        return false;
    }
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    bool consumed = false;
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl == ctrl) {
            if (now >= e.locked_ms && (now - e.locked_ms) <= kDeadRagdollLockTtlMs &&
                e.pure_dynamic && e.zero_spin_ticks > 0u) {
                --e.zero_spin_ticks;
                consumed = true;
            }
            break;
        }
    }
    return consumed;
}

bool consume_frame0_speed_clamp_tick(std::uintptr_t ctrl) noexcept {
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) == 0u || !is_canon_ptr(ctrl)) {
        return false;
    }
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    bool consumed = false;
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl == ctrl) {
            if (now >= e.locked_ms && (now - e.locked_ms) <= kDeadRagdollLockTtlMs &&
                e.frame0_clamp_ticks > 0u) {
                --e.frame0_clamp_ticks;
                consumed = true;
            }
            break;
        }
    }
    return consumed;
}

void record_recent_death_launch(std::uintptr_t ctrl, std::uintptr_t rd) noexcept {
    if (!is_canon_ptr(ctrl) && !is_canon_ptr(rd)) return;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    auto& slot = g_bp.recent_death_launches[g_bp.recent_death_launch_cursor % 16u];
    g_bp.recent_death_launch_cursor = (g_bp.recent_death_launch_cursor + 1u) % 16u;
    slot.ctrl = ctrl;
    slot.rd = rd;
    slot.timestamp_ms = now;
    uint32_t active = 0u;
    for (auto& e : g_bp.recent_death_launches) {
        if (e.timestamp_ms != 0ULL && now >= e.timestamp_ms && (now - e.timestamp_ms) <= 500ULL) {
            ++active;
        } else if (e.timestamp_ms != 0ULL) {
            e = RecentDeathLaunchEntry{};
        }
    }
    g_bp.recent_death_launch_active.store(active, std::memory_order_release);
}

void bind_recent_death_launch_rd(std::uintptr_t ctrl, std::uintptr_t rd) noexcept {
    if (!is_canon_ptr(ctrl) || !is_canon_ptr(rd)) return;
    if (g_bp.recent_death_launch_active.load(std::memory_order_relaxed) == 0u) return;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.recent_death_launches) {
        if (e.ctrl == ctrl && e.timestamp_ms != 0ULL &&
            now >= e.timestamp_ms && (now - e.timestamp_ms) <= 500ULL) {
            e.rd = rd;
        }
    }
}

bool is_dead_ragdoll_locked_actor_key(uint32_t actor_key) noexcept {
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) == 0u || actor_key == 0u) {
        return false;
    }
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    for (const auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl != 0u && e.actor_key == actor_key &&
            now >= e.locked_ms && (now - e.locked_ms) <= kDeadRagdollLockTtlMs) {
            return true;
        }
    }
    return false;
}

void unlock_dead_ragdoll(uint32_t actor_key, std::uintptr_t ctrl, std::uintptr_t ragdoll_comp) noexcept {
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) == 0u) return;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl == 0u) continue;
        if ((actor_key != 0u && e.actor_key == actor_key) ||
            (ctrl != 0u && e.ctrl == ctrl) ||
            (ragdoll_comp != 0u && e.ragdoll_comp == ragdoll_comp)) {
            e = DeadRagdollLockEntry{};
        }
    }
    refresh_dead_lock_active_locked(now);
}

void bind_dead_ragdoll_state_mgr(std::uintptr_t ctrl, std::uintptr_t state_mgr) noexcept {
    if (!is_canon_ptr(ctrl) || !is_canon_ptr(state_mgr)) return;
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) == 0u) return;
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl == ctrl) {
            e.state_mgr = state_mgr;
            break;
        }
    }
    refresh_dead_lock_active_locked(now);
}

bool validate_lock_entry_ctrl_locked(DeadRagdollLockEntry& e, uint64_t now) noexcept {
    if (e.ctrl == 0u) return false;
    if (now < e.locked_ms || (now - e.locked_ms) > kDeadRagdollLockTtlMs) {
        e = DeadRagdollLockEntry{};
        return false;
    }
    uint32_t cur_tick = 0;
    if (seh_read_ctrl_tick_count(e.ctrl, cur_tick)) {
        if (cur_tick < e.min_tick_count) {
            e = DeadRagdollLockEntry{};
            return false;
        }
        e.min_tick_count = cur_tick;
    }
    if (e.state_mgr == 0u) {
        std::uintptr_t mgr = 0;
        if (seh_read_state_mgr(e.ctrl, mgr)) e.state_mgr = mgr;
    }
    return true;
}

bool is_dead_ragdoll_locked_ctrl(std::uintptr_t ctrl, bool& out_pure_dynamic) noexcept {
    out_pure_dynamic = false;
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) == 0u || !is_canon_ptr(ctrl)) {
        return false;
    }
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    bool matched = false;
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl == ctrl) {
            if (validate_lock_entry_ctrl_locked(e, now)) {
                out_pure_dynamic = e.pure_dynamic;
                matched = true;
            }
            break;
        }
    }
    refresh_dead_lock_active_locked(now);
    return matched;
}

bool is_dead_ragdoll_locked_comp(std::uintptr_t comp, bool& out_pure_dynamic) noexcept {
    out_pure_dynamic = false;
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) == 0u || !is_canon_ptr(comp)) {
        return false;
    }
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    bool matched = false;
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl != 0u && e.ragdoll_comp == comp) {
            if (validate_lock_entry_ctrl_locked(e, now)) {
                out_pure_dynamic = e.pure_dynamic;
                matched = true;
            }
            break;
        }
    }
    refresh_dead_lock_active_locked(now);
    return matched;
}

bool is_dead_ragdoll_pure_state_mgr(std::uintptr_t state_mgr) noexcept {
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) == 0u || !is_canon_ptr(state_mgr)) {
        return false;
    }
    const uint64_t now = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.dead_lock_mutex);
    bool matched = false;
    for (auto& e : g_bp.dead_ragdoll_locks) {
        if (e.ctrl != 0u && e.state_mgr == state_mgr) {
            if (validate_lock_entry_ctrl_locked(e, now) && e.pure_dynamic) {
                matched = true;
            }
            break;
        }
    }
    refresh_dead_lock_active_locked(now);
    return matched;
}

struct SavedRagdollRec {
    bool wrote_trans = false;
    bool wrote_vel = false;
    float t1c = 0.0f;
    uint8_t orig_has_vel = 0;
    float vel[3]{};
};

bool seh_prepare_ragdoll_rec(const void* r9_rec, float vel_scale, float horiz_scale, float up_lift,
                             float trans_scale, bool instant_free_fall, SavedRagdollRec& saved) noexcept {
    saved = SavedRagdollRec{};
    const auto p = reinterpret_cast<std::uintptr_t>(r9_rec);
    if (!is_canon_ptr(p)) return false;
    const bool need_trans = instant_free_fall || (std::fabs(trans_scale - 1.0f) > 1e-4f);
    const bool need_vel = std::fabs(vel_scale - 1.0f) > 1e-4f ||
                          std::fabs(horiz_scale - 1.0f) > 1e-4f ||
                          std::fabs(up_lift) > 1e-4f;
    if (!need_trans && !need_vel) return false;
    __try {
        if (need_trans) {
            const float f1c = *reinterpret_cast<const float*>(p + 0x1Cu);
            if (std::isfinite(f1c) && f1c >= 0.0f && f1c <= 30.0f) {
                saved.t1c = f1c;
                *reinterpret_cast<float*>(p + 0x1Cu) = instant_free_fall
                    ? 0.0f
                    : std::clamp(f1c * trans_scale, 0.0f, 30.0f);
                saved.wrote_trans = true;
            }
        }
        if (need_vel) {
            const uint8_t has_vel = *reinterpret_cast<const uint8_t*>(p + 0x22u);
            const auto* v = reinterpret_cast<const float*>(p + 0x24u);
            if (std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) &&
                std::fabs(v[0]) < 1e4f && std::fabs(v[1]) < 1e4f && std::fabs(v[2]) < 1e4f) {
                const bool non_zero_vel = (std::fabs(v[0]) > 1e-5f ||
                                           std::fabs(v[1]) > 1e-5f ||
                                           std::fabs(v[2]) > 1e-5f);
                if (has_vel != 0u || std::fabs(up_lift) > 1e-4f || non_zero_vel) {
                    saved.orig_has_vel = has_vel;
                    saved.vel[0] = v[0];
                    saved.vel[1] = v[1];
                    saved.vel[2] = v[2];
                    *reinterpret_cast<uint8_t*>(p + 0x22u) = 1u;
                    auto* w = reinterpret_cast<float*>(p + 0x24u);
                    w[0] = v[0] * vel_scale * horiz_scale;
                    w[1] = v[1] * vel_scale + up_lift * 0.25f;
                    w[2] = v[2] * vel_scale * horiz_scale;
                    saved.wrote_vel = true;
                }
            }
        }
        return saved.wrote_trans || saved.wrote_vel;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        saved = SavedRagdollRec{};
        return false;
    }
}

void seh_restore_ragdoll_rec(const void* r9_rec, const SavedRagdollRec& saved) noexcept {
    const auto p = reinterpret_cast<std::uintptr_t>(r9_rec);
    if (!is_canon_ptr(p) || (!saved.wrote_trans && !saved.wrote_vel)) return;
    __try {
        if (saved.wrote_trans) {
            *reinterpret_cast<float*>(p + 0x1Cu) = saved.t1c;
        }
        if (saved.wrote_vel) {
            *reinterpret_cast<uint8_t*>(p + 0x22u) = saved.orig_has_vel;
            auto* w = reinterpret_cast<float*>(p + 0x24u);
            w[0] = saved.vel[0];
            w[1] = saved.vel[1];
            w[2] = saved.vel[2];
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// ClientPhysicsActorComponent::EnqueueImpulse (ID 6146, 0x08F08C00) queues a 0x110-byte
// AttackBreakDesc for Havok breakable-layer shape queries and TriggerRadialBreak.
// Offsets +0x04..+0x0C hold the physics-world hitbox origin (pos - worldOrigin) for all
// shape kinds 0..5, and +0xA8 holds the radial radius / >0 dispatch gate (0x0949767C).
// Never mutate +0x04..+0x0C or +0xA8 from ragdoll impulse tuning.

void parse_ragdoll_chain_offsets(std::uintptr_t body_5884) noexcept {
    if (cdal_build_supports(cdal::ids::pa::ClientFrameEventSetRagdollPreset::Slot1, 0) &&
        cdal_build_supports(cdal::ids::ClientFrameEventSetRagdollPreset::Slot1_ApplyCallStub, 0)) {
        const auto slot1 = cdal_address(cdal::ids::pa::ClientFrameEventSetRagdollPreset::Slot1);
        const auto stub = cdal_address(cdal::ids::ClientFrameEventSetRagdollPreset::Slot1_ApplyCallStub);
        if (slot1 && stub) {
            const auto bytes = cdal::hooks::read_original(slot1, 0x620);
            if (bytes.size() >= 0x580) {
                for (std::size_t i = 0x480; i + 5 <= bytes.size(); ++i) {
                    if (bytes[i] != 0xE8) continue;
                    int32_t rel = 0;
                    std::memcpy(&rel, &bytes[i + 1], 4);
                    if (slot1 + i + 5 + static_cast<std::intptr_t>(rel) == stub) {
                        // Look backwards up to 48 bytes for `mov rcx, [reg + disp32]` (0xE0)
                        const std::size_t ws = (i > 48) ? (i - 48) : 0;
                        for (std::size_t j = ws; j + 7 <= i; ++j) {
                            if ((bytes[j] == 0x48 || bytes[j] == 0x49) &&
                                bytes[j + 1] == 0x8B &&
                                (bytes[j + 2] & 0xC0u) == 0x80u &&
                                (bytes[j + 2] & 0x38u) == 0x08u) {
                                uint32_t d = 0;
                                std::memcpy(&d, &bytes[j + 3], 4);
                                if (d >= 0x80u && d < 0x400u) g_bp.ragdoll_sub2_off = d;
                            }
                        }
                        break;
                    }
                }
            }
        }
    }

    // Parse helper called by ID 5884 body (0x9D2C2C0 -> 0xF0EB110) to resolve
    // component type-ID address and lookup/cast helpers without hardcoded RVAs.
    if (!body_5884 || g_bp.ragdoll_type_id_addr != 0u) return;
    const auto b5884 = cdal::hooks::read_original(body_5884, 0x80);
    std::vector<std::uintptr_t> helper_cands;
    for (std::size_t i = 3; i + 5 <= b5884.size(); ++i) {
        if (b5884[i - 3] == 0x4Du && b5884[i - 2] == 0x89u && b5884[i - 1] == 0xC8u && b5884[i] == 0xE8u) {
            int32_t rel = 0;
            std::memcpy(&rel, &b5884[i + 1], 4);
            helper_cands.push_back(body_5884 + i + 5 + static_cast<std::intptr_t>(rel));
        }
    }
    for (std::size_t i = 0; i + 5 <= b5884.size(); ++i) {
        if (b5884[i] == 0xE8u) {
            int32_t rel = 0;
            std::memcpy(&rel, &b5884[i + 1], 4);
            const std::uintptr_t cand = body_5884 + i + 5 + static_cast<std::intptr_t>(rel);
            if (std::find(helper_cands.begin(), helper_cands.end(), cand) == helper_cands.end()) {
                helper_cands.push_back(cand);
            }
        }
    }
    for (const std::uintptr_t helper : helper_cands) {
        if (!is_canon_ptr(helper)) continue;
        const auto bh = cdal::hooks::read_original(helper, 0xD0);
        std::uintptr_t found_type_id = 0u;
        std::vector<std::uintptr_t> helper_calls;
        for (std::size_t i = 0; i + 7 <= bh.size(); ++i) {
            if (found_type_id == 0u &&
                bh[i] == 0x83u && bh[i + 1] == 0x3Du && bh[i + 6] == 0x00u) {
                int32_t disp = 0;
                std::memcpy(&disp, &bh[i + 2], 4);
                found_type_id = helper + i + 7 + static_cast<std::intptr_t>(disp);
            }
            if (bh[i] == 0xE8u && i + 8 <= bh.size() &&
                bh[i + 5] == 0x48u && bh[i + 6] == 0x85u && bh[i + 7] == 0xC0u) {
                int32_t rel = 0;
                std::memcpy(&rel, &bh[i + 1], 4);
                helper_calls.push_back(helper + i + 5 + static_cast<std::intptr_t>(rel));
            }
        }
        if (found_type_id != 0u && helper_calls.size() >= 2u) {
            g_bp.ragdoll_type_id_addr = found_type_id;
            g_bp.fn_find_comp_entry = reinterpret_cast<FindCompEntryFn>(helper_calls[0]);
            g_bp.fn_cast_phys_owner = reinterpret_cast<CastPhysicsOwnerFn>(helper_calls[1]);
            break;
        }
    }
}

uint8_t __fastcall detour_set_ragdoll(std::uintptr_t comp, uint32_t source_tag,
                                      std::uintptr_t r8_arg, const void* r9_rec) {
    if (g_bp.ragdoll_never_freeze.load(std::memory_order_acquire)) {
        std::uintptr_t pa_str = 0;
        if (seh_read_req_preset_name(r9_rec, pa_str) &&
            is_pa_str_preset_ci(pa_str, 5u, "freezing")) {
            return 0u;
        }
    }
    bool pure_dyn = false;
    if (is_dead_ragdoll_locked_comp(comp, pure_dyn)) {
        std::uintptr_t pa_str = 0;
        const bool allow_freeze = !g_bp.ragdoll_never_freeze.load(std::memory_order_acquire) &&
            seh_read_req_preset_name(r9_rec, pa_str) &&
            is_pa_str_preset_ci(pa_str, 5u, "freezing");
        if (!allow_freeze) {
            g_bp.kill_anims_blocked.fetch_add(1u, std::memory_order_relaxed);
            return 0u;
        }
    }
    g_bp.observed_ragdolls.fetch_add(1u, std::memory_order_relaxed);
    const auto orig = g_bp.hook_ragdoll.original();
    SavedRagdollRec saved{};
    const float vs = std::clamp(g_bp.ragdoll_velocity_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
    const float hs = std::clamp(g_bp.ragdoll_horizontal_scale.load(std::memory_order_acquire), 0.0f, 10.0f);
    float ul = std::clamp(g_bp.ragdoll_upward_lift.load(std::memory_order_acquire), -20.0f, 25.0f);
    if (std::fabs(ul) > 1e-4f) {
        std::uintptr_t ctrl = 0;
        if (seh_resolve_ragdoll_controller(comp, g_bp.ragdoll_type_id_addr,
                                           g_bp.fn_find_comp_entry, g_bp.fn_cast_phys_owner, ctrl) &&
            !try_claim_death_upward_lift(ctrl, 500ULL)) {
            ul = 0.0f;
        }
    }
    const float ts = std::clamp(g_bp.ragdoll_transition_scale.load(std::memory_order_acquire), 0.1f, 5.0f);
    const bool free_fall = g_bp.ragdoll_instant_free_fall.load(std::memory_order_acquire);
    (void)seh_prepare_ragdoll_rec(r9_rec, vs, hs, ul, ts, free_fall, saved);
    const uint8_t ok = orig ? orig(comp, source_tag, r8_arg, r9_rec) : 0u;
    seh_restore_ragdoll_rec(r9_rec, saved);
    return ok;
}

void __fastcall detour_apply_ragdoll_preset(std::uintptr_t dataset, std::uintptr_t preset_name_ptr,
                                            std::uintptr_t state_mgr, float transition_time,
                                            uint8_t arg4, uint8_t arg5) {
    if (is_canon_ptr(dataset)) {
        g_bp.cached_preset_dataset.store(dataset, std::memory_order_release);
    }
    if (t_tick_dead_locked_ctrl != 0u && is_canon_ptr(state_mgr)) {
        bind_dead_ragdoll_state_mgr(t_tick_dead_locked_ctrl, state_mgr);
    }

    // ApplyPreset (ID 6183) takes RDX = const pa::String* (const StringStorage**),
    // not StringStorage*. Keep any replacement pa::String storage slot in outer scope
    // so the pointer stays valid for the full orig() call.
    std::uintptr_t swapped_pa_str = 0;
    std::uintptr_t cur_pa_str = 0;
    const bool have_cur_str = seh_read_ptr(preset_name_ptr, cur_pa_str) && is_canon_ptr(cur_pa_str);

    if (g_bp.ragdoll_never_freeze.load(std::memory_order_acquire) &&
        have_cur_str && is_pa_str_preset_ci(cur_pa_str, 5u, "freezing")) {
        return;
    }

    const bool pure_dead = (t_tick_pure_dead_ctrl != 0u) || is_dead_ragdoll_pure_state_mgr(state_mgr);
    if (pure_dead) {
        const bool is_off = have_cur_str && is_pa_str_preset_ci(cur_pa_str, 6u, "off");
        const bool is_freeze = have_cur_str &&
                               !g_bp.ragdoll_never_freeze.load(std::memory_order_acquire) &&
                               is_pa_str_preset_ci(cur_pa_str, 5u, "freezing");
        if (!is_off && !is_freeze) {
            std::uintptr_t cand_pa_str = 0;
            if (seh_get_default_preset_name_str(g_bp.fn_get_default_preset_name, 1u, cand_pa_str) &&
                seh_dataset_lookup_pa_str(dataset, cand_pa_str) == DatasetLookupResult::Found) {
                swapped_pa_str = cand_pa_str;
            } else if (seh_find_preset_in_dataset(dataset, "dynamic", -1, cand_pa_str) &&
                       seh_dataset_lookup_pa_str(dataset, cand_pa_str) == DatasetLookupResult::Found) {
                swapped_pa_str = cand_pa_str;
            } else if (seh_find_preset_in_dataset(dataset, nullptr, 4, cand_pa_str) &&
                       seh_dataset_lookup_pa_str(dataset, cand_pa_str) == DatasetLookupResult::Found) {
                swapped_pa_str = cand_pa_str;
            }
            if (swapped_pa_str != 0u) {
                preset_name_ptr = reinterpret_cast<std::uintptr_t>(&swapped_pa_str);
                cur_pa_str = swapped_pa_str;
            }
        }
    }
    if (g_bp.ragdoll_instant_free_fall.load(std::memory_order_acquire)) {
        transition_time = 0.0f;
    }

    // ApplyPreset does not check the preset map lookup result for NULL before
    // invoking BuildStateSpecs and dereferencing the returned PresetData*.
    if (!is_canon_ptr(dataset) || !is_canon_ptr(preset_name_ptr)) {
        return;
    }
    std::uintptr_t final_pa_str = cur_pa_str;
    if (!is_canon_ptr(final_pa_str)) {
        if (!seh_read_ptr(preset_name_ptr, final_pa_str) || !is_canon_ptr(final_pa_str)) {
            return;
        }
    }
    if (seh_dataset_lookup_pa_str(dataset, final_pa_str) == DatasetLookupResult::Missing) {
        return;
    }

    const auto orig = g_bp.hook_apply_ragdoll_preset.original();
    if (orig) orig(dataset, preset_name_ptr, state_mgr, transition_time, arg4, arg5);
}

void __fastcall detour_hier_set_strength(std::uintptr_t state, std::uintptr_t state_mgr, float strength) {
    if ((t_tick_pure_dead_ctrl != 0u || is_dead_ragdoll_pure_state_mgr(state_mgr)) && std::isfinite(strength)) {
        strength = 0.0f;
    } else {
        const float raw_stiff = (t_tick_flinch_ctrl != 0u || is_active_flinch_mgr(state_mgr))
            ? g_bp.hit_flinch_stiffness.load(std::memory_order_acquire)
            : g_bp.ragdoll_motor_stiffness.load(std::memory_order_acquire);
        const float stiff = std::clamp(raw_stiff, 0.0f, 1.0f);
        if (stiff < 0.9999f && std::isfinite(strength)) {
            strength *= stiff;
        }
    }
    const auto orig = g_bp.hook_hier_set_strength.original();
    if (orig) orig(state, state_mgr, strength);
}

void __fastcall detour_pow_set_strength(std::uintptr_t state, std::uintptr_t state_mgr, float strength) {
    if ((t_tick_pure_dead_ctrl != 0u || is_dead_ragdoll_pure_state_mgr(state_mgr)) && std::isfinite(strength)) {
        strength = 0.0f;
    } else {
        const float raw_stiff = (t_tick_flinch_ctrl != 0u || is_active_flinch_mgr(state_mgr))
            ? g_bp.hit_flinch_stiffness.load(std::memory_order_acquire)
            : g_bp.ragdoll_motor_stiffness.load(std::memory_order_acquire);
        const float stiff = std::clamp(raw_stiff, 0.0f, 1.0f);
        if (stiff < 0.9999f && std::isfinite(strength)) {
            strength *= stiff;
        }
    }
    const auto orig = g_bp.hook_pow_set_strength.original();
    if (orig) orig(state, state_mgr, strength);
}

void __fastcall detour_death_launch(std::uintptr_t comp, float min_speed, float max_speed) {
    if (!t_in_frame0_death_launch && is_recent_frame0_death_comp(comp)) {
        return;
    }
    const float launch_sc = std::clamp(g_bp.ragdoll_death_launch_scale.load(std::memory_order_acquire), 0.0f, 50.0f);
    if (std::fabs(launch_sc - 1.0f) > 1e-4f) {
        if (std::isfinite(min_speed)) min_speed = std::clamp(min_speed * launch_sc, 0.0f, 500.0f);
        if (std::isfinite(max_speed)) max_speed = std::clamp(max_speed * launch_sc, min_speed, 500.0f);
    }
    std::uintptr_t ctrl = 0;
    const bool have_ctrl = seh_resolve_ragdoll_controller(
        comp, g_bp.ragdoll_type_id_addr, g_bp.fn_find_comp_entry, g_bp.fn_cast_phys_owner, ctrl);
    if (have_ctrl) {
        std::uintptr_t cur_rd = 0, cur_bodies = 0;
        (void)seh_read_ragdoll_instance_ptrs(ctrl, cur_rd, cur_bodies);
        record_recent_death_launch(ctrl, cur_rd);
    }
    const auto orig = g_bp.hook_death_launch.original();
    {
        ScopedBoolGuard dl_guard(t_in_death_launch_impulse, true);
        if (orig) orig(comp, min_speed, max_speed);
    }

    const float up = std::clamp(g_bp.ragdoll_upward_lift.load(std::memory_order_acquire), -20.0f, 25.0f);
    if (std::fabs(up) > 1e-4f) {
        if (have_ctrl && try_claim_death_upward_lift(ctrl, 500ULL)) {
            std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
            PendingRagdollImpulse imp{};
            imp.job_id = g_bp.next_impulse_job_id++;
            imp.ctrl = ctrl;
            imp.iy = std::clamp(up * 0.25f, -6.0f, 12.0f);
            imp.is_delta_vel = true;
            imp.living_only = false;
            imp.created_at = std::chrono::steady_clock::now();
            g_bp.pending_impulses.push_back(imp);
            g_bp.pending_impulse_count.store(static_cast<uint32_t>(g_bp.pending_impulses.size()),
                                             std::memory_order_release);
        }
    }
}

void restore_and_clear_body_props(bool restore_live) noexcept {
    std::vector<RagdollBodyPropEntry> snap;
    {
        std::lock_guard<std::mutex> lk(g_bp.body_props_mutex);
        if (restore_live) {
            snap.reserve(kMaxRagdollBodyPropEntries);
            for (const auto& e : g_bp.body_prop_entries) {
                if (e.ctrl != 0u && (e.dirty_gf || e.dirty_ld || e.dirty_ad)) {
                    snap.push_back(e);
                }
            }
        }
        std::memset(g_bp.body_prop_entries, 0, sizeof(g_bp.body_prop_entries));
        g_bp.body_prop_cursor = 0;
    }
    if (restore_live && !snap.empty() && g_bp.addr_physics_world && g_bp.addr_physics_world_mgr) {
        for (const auto& e : snap) {
            std::uintptr_t cur_rd = 0, cur_bodies = 0;
            if (!seh_read_ragdoll_instance_ptrs(e.ctrl, cur_rd, cur_bodies)) continue;
            if (cur_rd != e.rd || cur_bodies != e.bodies) continue;
            const float ld = e.orig_damps_saved ? e.orig_lin_damp : 0.05f;
            const float ad = e.orig_damps_saved ? e.orig_ang_damp : 0.05f;
            (void)seh_apply_ragdoll_body_props(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr,
                                               e.ctrl, e.dirty_gf, 1.0f, e.dirty_ld, ld, e.dirty_ad, ad);
        }
    }
}

void process_ragdoll_havok_on_tick(std::uintptr_t ctrl) noexcept {
    const std::uintptr_t w_inst = g_bp.addr_physics_world;
    const std::uintptr_t w_mgr = g_bp.addr_physics_world_mgr;
    if (!w_inst || !w_mgr) return;

    if (g_bp.world_gravity_dirty.load(std::memory_order_acquire)) {
        const float gscale = std::clamp(g_bp.world_gravity_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
        if (seh_physics_set_gravity(w_inst, w_mgr, gscale)) {
            g_bp.world_gravity_dirty.store(false, std::memory_order_release);
        }
    }

    const float gf = std::clamp(g_bp.ragdoll_gravity_factor.load(std::memory_order_acquire), -5.0f, 10.0f);
    const float ld = g_bp.ragdoll_linear_damping.load(std::memory_order_acquire);
    const float ad = g_bp.ragdoll_angular_damping.load(std::memory_order_acquire);
    const bool want_gf = std::fabs(gf - 1.0f) > 1e-4f;
    const bool want_ld = ld >= 0.0f;
    const bool want_ad = ad >= 0.0f;
    const uint32_t gen = g_bp.ragdoll_body_props_gen.load(std::memory_order_acquire);
    std::uintptr_t cur_rd = 0, cur_bodies = 0;
    const bool have_ptrs = seh_read_ragdoll_instance_ptrs(ctrl, cur_rd, cur_bodies);

    bool should_apply = false;
    bool prev_dirty_gf = false;
    bool prev_dirty_ld = false;
    bool prev_dirty_ad = false;
    bool need_capture_orig_damps = false;
    float orig_ld = 0.05f;
    float orig_ad = 0.05f;
    bool have_orig_damps = false;
    if (have_ptrs) {
        std::lock_guard<std::mutex> lk(g_bp.body_props_mutex);
        RagdollBodyPropEntry* found = nullptr;
        for (auto& e : g_bp.body_prop_entries) {
            if (e.ctrl == ctrl) {
                found = &e;
                break;
            }
        }
        if (found) {
            prev_dirty_gf = found->dirty_gf;
            prev_dirty_ld = found->dirty_ld;
            prev_dirty_ad = found->dirty_ad;
            const bool instance_rebuilt = (found->rd != cur_rd) || (found->bodies != cur_bodies);
            if (!instance_rebuilt && found->orig_damps_saved) {
                orig_ld = found->orig_lin_damp;
                orig_ad = found->orig_ang_damp;
                have_orig_damps = true;
            }
            if ((found->gen != gen || instance_rebuilt) &&
                (want_gf || want_ld || want_ad || prev_dirty_gf || prev_dirty_ld || prev_dirty_ad)) {
                should_apply = true;
                need_capture_orig_damps = (!have_orig_damps && (want_ld || want_ad));
            }
        } else if (want_gf || want_ld || want_ad) {
            should_apply = true;
            need_capture_orig_damps = (want_ld || want_ad);
        }
    }
    if (should_apply) {
        if (need_capture_orig_damps && g_bp.addr_physics_world_reader != 0u) {
            float cap_ld = 0.05f, cap_ad = 0.05f;
            if (seh_read_ragdoll_body_dampings(g_bp.addr_physics_world_reader, w_mgr, ctrl, cap_ld, cap_ad)) {
                orig_ld = cap_ld;
                orig_ad = cap_ad;
                have_orig_damps = true;
            }
        }
        const bool apply_gf = want_gf || prev_dirty_gf;
        const bool apply_ld = want_ld || prev_dirty_ld;
        const bool apply_ad = want_ad || prev_dirty_ad;
        const float eff_gf = want_gf ? gf : 1.0f;
        const float eff_ld = want_ld ? ld : orig_ld;
        const float eff_ad = want_ad ? ad : orig_ad;
        if (seh_apply_ragdoll_body_props(w_inst, w_mgr, ctrl,
                                         apply_gf, eff_gf,
                                         apply_ld, eff_ld,
                                         apply_ad, eff_ad)) {
            std::lock_guard<std::mutex> lk(g_bp.body_props_mutex);
            RagdollBodyPropEntry* slot = nullptr;
            for (auto& e : g_bp.body_prop_entries) {
                if (e.ctrl == ctrl) {
                    slot = &e;
                    break;
                }
            }
            if (!slot) {
                slot = &g_bp.body_prop_entries[g_bp.body_prop_cursor % kMaxRagdollBodyPropEntries];
                g_bp.body_prop_cursor = (g_bp.body_prop_cursor + 1u) % kMaxRagdollBodyPropEntries;
            }
            slot->ctrl = ctrl;
            slot->rd = cur_rd;
            slot->bodies = cur_bodies;
            slot->gen = gen;
            if (have_orig_damps) {
                slot->orig_lin_damp = orig_ld;
                slot->orig_ang_damp = orig_ad;
                slot->orig_damps_saved = true;
            }
            slot->dirty_gf = want_gf;
            slot->dirty_ld = want_ld;
            slot->dirty_ad = want_ad;
        }
    }

    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) != 0u &&
        seh_ragdoll_has_instance(ctrl) &&
        consume_dead_zero_spin_tick(ctrl)) {
        (void)seh_zero_ragdoll_angular_velocity(w_inst, w_mgr, ctrl);
    }

    if (g_bp.pending_impulse_count.load(std::memory_order_relaxed) != 0u) {
        std::vector<PendingRagdollImpulse> matched;
        const auto now = std::chrono::steady_clock::now();
        const bool has_inst = seh_ragdoll_has_instance(ctrl);
        uint8_t pending_done = 1u;
        const bool preset_settled = !seh_read_u8(ctrl + 0x2F0u, pending_done) || (pending_done != 0u);
        bool dead_locked_ctrl = false;
        {
            bool pure_unused = false;
            dead_locked_ctrl = is_dead_ragdoll_locked_ctrl(ctrl, pure_unused);
        }
        {
            std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
            auto it = g_bp.pending_impulses.begin();
            while (it != g_bp.pending_impulses.end()) {
                if ((now - it->created_at) > std::chrono::seconds(5)) {
                    it = g_bp.pending_impulses.erase(it);
                } else if (it->ctrl == ctrl || it->ctrl == 0u) {
                    if (it->living_only &&
                        (dead_locked_ctrl ||
                         (it->actor_key != 0u &&
                          (is_dead_ragdoll_locked_actor_key(it->actor_key) ||
                           is_recent_server_death(it->actor_key))))) {
                        it = g_bp.pending_impulses.erase(it);
                        continue;
                    }
                    const bool settled_or_aged = preset_settled ||
                                                 ((now - it->created_at) > std::chrono::milliseconds(250));
                    if (!has_inst || !settled_or_aged) {
                        ++it;
                    } else if (it->wait_ticks > 0u) {
                        --it->wait_ticks;
                        ++it;
                    } else {
                        matched.push_back(*it);
                        it = g_bp.pending_impulses.erase(it);
                    }
                } else {
                    ++it;
                }
            }
            g_bp.pending_impulse_count.store(static_cast<uint32_t>(g_bp.pending_impulses.size()),
                                             std::memory_order_release);
        }
        const bool unclamp_spd = g_bp.ragdoll_unclamp_speed.load(std::memory_order_acquire);
        for (const auto& m : matched) {
            if (m.pre_clamp_max_speed > 0.0f && !unclamp_spd) {
                (void)seh_clamp_ragdoll_linear_velocity(
                    w_inst, w_mgr, g_bp.addr_physics_world_reader, ctrl, m.pre_clamp_max_speed);
            }
            const float imp_sq = m.ix * m.ix + m.iy * m.iy + m.iz * m.iz;
            if (imp_sq <= 1e-8f) {
                continue;
            }
            uint32_t nb = 0;
            const bool ok = m.is_delta_vel
                ? seh_apply_ragdoll_body_delta_vel(w_inst, w_mgr, g_bp.addr_physics_world_reader,
                                                   ctrl, m.ix, m.iy, m.iz, nb)
                : seh_apply_ragdoll_body_impulse(w_inst, w_mgr, ctrl, m.ix, m.iy, m.iz, nb);
            if (ok) {
                g_bp.impulses_applied.fetch_add(1u, std::memory_order_relaxed);
            }
        }
    }

    // PF-106: Clamp per-bone linear velocity for 3 ticks after Frame-0 ragdoll spawn (when
    // !unclamp_speed) so Havok depenetration against adjacent NPC capsules, corpses, or terrain
    // cannot catapult a freshly killed ragdoll.
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) != 0u &&
        !g_bp.ragdoll_unclamp_speed.load(std::memory_order_acquire) &&
        seh_ragdoll_has_instance(ctrl) &&
        consume_frame0_speed_clamp_tick(ctrl)) {
        const float launch_sc = std::clamp(g_bp.ragdoll_death_launch_scale.load(std::memory_order_acquire), 0.0f, 50.0f);
        const float max_f0_spd = (std::max)(5.0f, 5.5f * launch_sc);
        (void)seh_clamp_ragdoll_linear_velocity(
            w_inst, w_mgr, g_bp.addr_physics_world_reader, ctrl, max_f0_spd);
    }
}

void __fastcall detour_ragdoll_tick(std::uintptr_t ctrl, std::uintptr_t tick_ctx) {
    bool bypass = false;
    if (g_bp.pending_bypass_count.load(std::memory_order_relaxed) != 0u) {
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(g_bp.trigger_queue_mutex);
        auto it = g_bp.pending_bypasses.begin();
        while (it != g_bp.pending_bypasses.end()) {
            if ((now - it->created_at) > std::chrono::seconds(3)) {
                it = g_bp.pending_bypasses.erase(it);
            } else if (it->ctrl == ctrl) {
                bypass = true;
                if (it->ticks_left > 1u) {
                    --it->ticks_left;
                    ++it;
                } else {
                    it = g_bp.pending_bypasses.erase(it);
                }
            } else {
                ++it;
            }
        }
        g_bp.pending_bypass_count.store(static_cast<uint32_t>(g_bp.pending_bypasses.size()),
                                        std::memory_order_release);
    }

    const auto orig = g_bp.hook_ragdoll_tick.original();
    ScopedPenetrationBypass pen_bypass_guard(bypass);

    int32_t pending_pa_state = -1;
    if (g_bp.pending_state_override_count.load(std::memory_order_relaxed) != 0u) {
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(g_bp.state_override_mutex);
        auto it = g_bp.pending_state_overrides.begin();
        while (it != g_bp.pending_state_overrides.end()) {
            if ((now - it->created_at) > std::chrono::seconds(3)) {
                it = g_bp.pending_state_overrides.erase(it);
            } else if (it->ctrl == ctrl) {
                pending_pa_state = it->target_pa_state;
                ++it;
            } else {
                ++it;
            }
        }
        g_bp.pending_state_override_count.store(static_cast<uint32_t>(g_bp.pending_state_overrides.size()),
                                                std::memory_order_release);
    }

    {
        bool pure_dyn = false;
        const bool dead_locked = is_dead_ragdoll_locked_ctrl(ctrl, pure_dyn);
        const bool flinch_active = !dead_locked && is_active_flinch_ctrl(ctrl, 0u);
        ScopedPtrGuard tick_ctrl_guard(t_current_ragdoll_tick_ctrl, ctrl);
        ScopedPtrGuard locked_guard(t_tick_dead_locked_ctrl, dead_locked ? ctrl : 0u);
        ScopedPtrGuard pure_guard(t_tick_pure_dead_ctrl, (dead_locked && pure_dyn) ? ctrl : 0u);
        ScopedPtrGuard flinch_guard(t_tick_flinch_ctrl, flinch_active ? ctrl : 0u);
        ScopedIntGuard pa_override_guard(t_override_pa_state,
                                         (pending_pa_state >= 0) ? pending_pa_state : t_override_pa_state);
        ScopedPtrGuard ctrl_override_guard(t_override_ctrl,
                                           (pending_pa_state >= 0) ? ctrl : t_override_ctrl);
        if (g_bp.recent_death_launch_active.load(std::memory_order_relaxed) != 0u) {
            std::uintptr_t cur_rd = 0, cur_bodies = 0;
            if (seh_read_ragdoll_instance_ptrs(ctrl, cur_rd, cur_bodies)) {
                bind_recent_death_launch_rd(ctrl, cur_rd);
            }
        }
        if (orig) orig(ctrl, tick_ctx);
        std::uintptr_t mgr = 0;
        const bool have_mgr = seh_read_state_mgr(ctrl, mgr);
        if (dead_locked && have_mgr) {
            bind_dead_ragdoll_state_mgr(ctrl, mgr);
        } else if (flinch_active && have_mgr) {
            (void)is_active_flinch_ctrl(ctrl, mgr);
        }
        // Keep pending_state_overrides until detour_build_specs consumes it (or 3s timeout expires),
        // because PendingEvent::Execute (0x1083FA40) can defer ApplyPreset across multiple ticks
        // while [ctrl + 0x4F4] & 0x10 is still false even after state_mgr is allocated.
    }

    process_ragdoll_havok_on_tick(ctrl);
}

void* __fastcall detour_enqueue_impulse(std::uintptr_t phys_comp, std::uintptr_t req) {
    g_bp.observed_impulses.fetch_add(1u, std::memory_order_relaxed);
    const auto orig = g_bp.hook_impulse.original();
    return orig ? orig(phys_comp, req) : nullptr;
}

bool ensure_impulse_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    if (g_bp.impulse_ready) return true;
    if (g_bp.impulse_attempted) {
        error = g_bp.impulse_err;
        return false;
    }
    g_bp.impulse_attempted = true;
    if (!cdal_build_supports(cdal::ids::ClientPhysicsActorComponent::EnqueueImpulse, 0)) {
        g_bp.impulse_err = "ClientPhysicsActorComponent::EnqueueImpulse unavailable on this build";
        error = g_bp.impulse_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_impulse.install(cdal::ids::ClientPhysicsActorComponent::EnqueueImpulse,
                                   &detour_enqueue_impulse,
                                   {"BSX.Lua.Physics.Impulse", 0}, &h_err)) {
        g_bp.impulse_err = h_err.empty() ? "failed hooking EnqueueImpulse" : h_err;
        error = g_bp.impulse_err;
        return false;
    }
    g_bp.impulse_ready = true;
    return true;
}

bool seh_is_server_actor_dead(std::uintptr_t actor, const ActorOffsets& offs, uint32_t& out_key) noexcept {
    out_key = 0;
    if (!is_canon_ptr(actor) || !offs.off_ak || !offs.off_comp) return false;
    __try {
        out_key = *reinterpret_cast<const uint32_t*>(actor + offs.off_ak);
        if (out_key == 0u) return false;
        const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + offs.off_comp);
        if (!is_canon_ptr(comps)) return false;
        const auto status = *reinterpret_cast<const std::uintptr_t*>(comps + 0x20u);
        if (!is_canon_ptr(status)) return false;
        const uint8_t dead = *reinterpret_cast<const uint8_t*>(status + offs.off_dead_flag);
        return dead != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_key = 0;
        return false;
    }
}

bool is_corpse_logout_reason(uint8_t reason) noexcept {
    switch (reason) {
    case 0x0Du:
    case 0x15u:
    case 0x19u:
    case 0x24u:
    case 0x25u:
    case 0x29u:
    case 0x2Au:
    case 0x36u:
    case 0x3Bu:
    case 0x42u:
    case 0x55u:
    case 0x57u:
    case 0x59u:
    case 0x5Cu:
    case 0x62u:  // TrocTrLogoutReservedActorLogoutReq (ClientActorManager dead queue eviction)
    case 0x64u:
        return true;
    default:
        return false;
    }
}

bool seh_write_i32_ptr(int32_t* dst, int32_t val) noexcept {
    if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(dst))) return false;
    __try {
        *dst = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_logout_reason(std::uintptr_t actor, uint8_t& out_reason) noexcept {
    out_reason = 0u;
    if (!is_canon_ptr(actor)) return false;
    __try {
        out_reason = *reinterpret_cast<const uint8_t*>(actor + 0x9Cu);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_reason = 0u;
        return false;
    }
}

bool seh_undo_set_logging_out(std::uintptr_t actor) noexcept {
    if (!is_canon_ptr(actor)) return false;
    __try {
        uint16_t prev = *reinterpret_cast<const uint16_t*>(actor + 0x5Cu);
        if (prev == 0u || prev == 0x20u) {
            prev = *reinterpret_cast<const uint16_t*>(actor + 0xC8u);
        }
        if (prev != 0u && prev != 0x20u) {
            *reinterpret_cast<uint16_t*>(actor + 0x5Eu) = prev;
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_client_dead_actor_count(const ActorOffsets& offs, uint32_t& out_count) noexcept {
    out_count = 0u;
    if (!is_canon_ptr(offs.world_g) || offs.off_am == 0u) return false;
    __try {
        const auto ws = *reinterpret_cast<const std::uintptr_t*>(offs.world_g);
        if (!is_canon_ptr(ws)) return false;
        const auto cam = *reinterpret_cast<const std::uintptr_t*>(ws + offs.off_am);
        if (!is_canon_ptr(cam)) return false;
        const uint32_t sz = *reinterpret_cast<const uint32_t*>(cam + 0x408u);
        const uint32_t cap = *reinterpret_cast<const uint32_t*>(cam + 0x40Cu);
        if (sz > 4096u || cap < sz) return false;
        out_count = sz;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0u;
        return false;
    }
}

bool should_block_corpse_logout(std::uintptr_t server_actor, uint8_t reason) noexcept {
    if (!g_bp.corpse_gc_protect_active.load(std::memory_order_acquire) ||
        t_allow_explicit_logout || !is_corpse_logout_reason(reason)) {
        return false;
    }
    uint32_t key = 0;
    if (!seh_is_server_actor_dead(server_actor, g_bp.actor_offs, key)) {
        return false;
    }
    const uint64_t now_ms = GetTickCount64();
    const int32_t max_bodies = std::clamp(
        g_bp.target_max_dead_bodies.load(std::memory_order_acquire), 5, 500);
    const uint64_t life_ms = static_cast<uint64_t>(std::llround(
        std::clamp(g_bp.target_corpse_lifetime_sec.load(std::memory_order_acquire), 1.0f, 3600.0f) * 1000.0f));
    bool block_logout = false;
    uint32_t tracked_active = 0u;
    {
        std::lock_guard<std::mutex> lk(g_bp.corpse_track_mutex);
        g_bp.corpse_tracks.erase(
            std::remove_if(g_bp.corpse_tracks.begin(), g_bp.corpse_tracks.end(),
                           [&](const RuntimeState::CorpseTrackEntry& e) {
                               return (now_ms > e.first_seen_ms) && ((now_ms - e.first_seen_ms) >= life_ms);
                           }),
            g_bp.corpse_tracks.end());

        RuntimeState::CorpseTrackEntry* found = nullptr;
        for (auto& e : g_bp.corpse_tracks) {
            if (e.key == key) {
                found = &e;
                break;
            }
        }
        if (!found) {
            if (static_cast<int32_t>(g_bp.corpse_tracks.size()) < max_bodies &&
                g_bp.corpse_tracks.size() < 2048u) {
                g_bp.corpse_tracks.push_back({key, now_ms, g_bp.gc_pass_id, now_ms, false});
                found = &g_bp.corpse_tracks.back();
            }
        } else {
            found->last_seen_pass = g_bp.gc_pass_id;
            found->last_seen_ms = now_ms;
        }
        const bool within_life = found && ((now_ms <= found->first_seen_ms) ||
                                           ((now_ms - found->first_seen_ms) < life_ms));
        const bool under_cap = found && !found->over_cap;
        if (within_life && under_cap) {
            block_logout = true;
        } else if (found) {
            g_bp.corpse_tracks.erase(
                std::remove_if(g_bp.corpse_tracks.begin(), g_bp.corpse_tracks.end(),
                               [key](const RuntimeState::CorpseTrackEntry& e) { return e.key == key; }),
                g_bp.corpse_tracks.end());
        }
        for (const auto& e : g_bp.corpse_tracks) {
            if (!e.over_cap) ++tracked_active;
        }
    }
    g_bp.corpses_protected.store(tracked_active, std::memory_order_relaxed);
    return block_logout;
}

int32_t* __fastcall detour_server_actor_logout(std::uintptr_t server_actor, int32_t* out_err,
                                               uint8_t reason, uint32_t err_no) {
    const auto orig = g_bp.hook_server_actor_logout.original();
    if (should_block_corpse_logout(server_actor, reason)) {
        (void)seh_write_i32_ptr(out_err, 0);
        return out_err;
    }
    return orig ? orig(server_actor, out_err, reason, err_no) : out_err;
}

int32_t* __fastcall detour_server_actor_do_logout(std::uintptr_t server_actor, int32_t* out_err) {
    const auto orig = g_bp.hook_server_actor_do_logout.original();
    uint8_t reason = 0u;
    if (seh_read_logout_reason(server_actor, reason) &&
        should_block_corpse_logout(server_actor, reason)) {
        (void)seh_undo_set_logging_out(server_actor);
        (void)seh_write_i32_ptr(out_err, 0);
        return out_err;
    }
    return orig ? orig(server_actor, out_err) : out_err;
}

void __fastcall detour_actor_gc_run(std::uintptr_t a1, std::uintptr_t a2,
                                    std::uintptr_t a3, std::uintptr_t a4) {
    const auto orig = g_bp.hook_actor_gc_run.original();
    const bool active = g_bp.corpse_gc_protect_active.load(std::memory_order_acquire);
    if (active) {
        const uint64_t now_ms = GetTickCount64();
        const int32_t max_bodies = std::clamp(
            g_bp.target_max_dead_bodies.load(std::memory_order_acquire), 5, 500);
        const uint64_t life_ms = static_cast<uint64_t>(std::llround(
            std::clamp(g_bp.target_corpse_lifetime_sec.load(std::memory_order_acquire), 1.0f, 3600.0f) * 1000.0f));
        std::lock_guard<std::mutex> lk(g_bp.corpse_track_mutex);
        const uint64_t cur_pass = ++g_bp.gc_pass_id;
        g_bp.corpse_tracks.erase(
            std::remove_if(g_bp.corpse_tracks.begin(), g_bp.corpse_tracks.end(),
                           [&](const RuntimeState::CorpseTrackEntry& e) {
                               const bool recently_seen_logout =
                                   (now_ms >= e.last_seen_ms) && ((now_ms - e.last_seen_ms) <= 30000ULL);
                               const bool stale = (cur_pass > e.last_seen_pass + 2ULL) && !recently_seen_logout;
                               const bool expired = (now_ms > e.first_seen_ms) && ((now_ms - e.first_seen_ms) >= life_ms);
                               return stale || expired;
                           }),
            g_bp.corpse_tracks.end());
        if (static_cast<int32_t>(g_bp.corpse_tracks.size()) > max_bodies) {
            std::sort(g_bp.corpse_tracks.begin(), g_bp.corpse_tracks.end(),
                      [](const RuntimeState::CorpseTrackEntry& x, const RuntimeState::CorpseTrackEntry& y) {
                          return x.first_seen_ms > y.first_seen_ms;
                      });
            for (std::size_t i = 0; i < g_bp.corpse_tracks.size(); ++i) {
                g_bp.corpse_tracks[i].over_cap = (static_cast<int32_t>(i) >= max_bodies);
            }
        } else {
            for (auto& e : g_bp.corpse_tracks) e.over_cap = false;
        }
        g_bp.gc_pass_protected = 0u;
    }
    if (orig) orig(a1, a2, a3, a4);
    if (active) {
        std::lock_guard<std::mutex> lk(g_bp.corpse_track_mutex);
        uint32_t tracked_active = 0u;
        for (const auto& e : g_bp.corpse_tracks) {
            if (!e.over_cap) ++tracked_active;
        }
        g_bp.corpses_protected.store((std::max)(g_bp.gc_pass_protected, tracked_active),
                                     std::memory_order_relaxed);
    } else {
        g_bp.corpses_protected.store(0u, std::memory_order_relaxed);
    }
}

void mid_actor_gc_excl(cdal_context& ctx) {
    if ((ctx.rax & 0xFFu) != 0u) return;
    if (!g_bp.corpse_gc_protect_active.load(std::memory_order_acquire)) return;
    uint32_t key = 0;
    if (!seh_is_server_actor_dead(static_cast<std::uintptr_t>(ctx.rsi), g_bp.actor_offs, key)) return;
    const uint64_t now_ms = GetTickCount64();
    const int32_t max_bodies = std::clamp(
        g_bp.target_max_dead_bodies.load(std::memory_order_acquire), 5, 500);
    const uint64_t life_ms = static_cast<uint64_t>(std::llround(
        std::clamp(g_bp.target_corpse_lifetime_sec.load(std::memory_order_acquire), 1.0f, 3600.0f) * 1000.0f));
    std::lock_guard<std::mutex> lk(g_bp.corpse_track_mutex);
    RuntimeState::CorpseTrackEntry* found = nullptr;
    for (auto& e : g_bp.corpse_tracks) {
        if (e.key == key) {
            found = &e;
            break;
        }
    }
    if (!found) {
        if (g_bp.corpse_tracks.size() < 2048u) {
            g_bp.corpse_tracks.push_back({key, now_ms, g_bp.gc_pass_id, now_ms, false});
            found = &g_bp.corpse_tracks.back();
        }
    } else {
        found->last_seen_pass = g_bp.gc_pass_id;
        found->last_seen_ms = now_ms;
    }
    const bool within_life = found && ((now_ms <= found->first_seen_ms) || ((now_ms - found->first_seen_ms) < life_ms));
    const bool under_cap = found && !found->over_cap &&
                           (g_bp.gc_pass_protected < static_cast<uint32_t>(max_bodies));
    if (within_life && under_cap) {
        ++g_bp.gc_pass_protected;
        ctx.rax = 1ULL;
    }
}

void ensure_corpse_gc_hooks() noexcept {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    if ((g_bp.corpse_gc_ready && g_bp.corpse_logout_ready && g_bp.corpse_do_logout_ready) ||
        g_bp.corpse_gc_attempted) {
        return;
    }
    g_bp.corpse_gc_attempted = true;
    if (!g_bp.actor_offs.off_ak || !g_bp.actor_offs.off_comp) {
        g_bp.corpse_gc_err = "actor offsets unavailable for corpse GC protection";
        return;
    }
    if (cdal_build_supports(cdal::ids::ActorGarbageCollection::Run, 0) &&
        cdal_build_supports(cdal::ids::ActorGarbageCollection::Run_ActorExclusionTest, 0)) {
        std::string h_err;
        if (g_bp.hook_actor_gc_run.install(cdal::ids::ActorGarbageCollection::Run,
                                           &detour_actor_gc_run,
                                           {"BSX.Lua.Physics.CorpseGCRun", 0}, &h_err)) {
            g_bp.hook_actor_gc_excl = cdal::hooks::MidHook::create(
                cdal::ids::ActorGarbageCollection::Run_ActorExclusionTest,
                &mid_actor_gc_excl,
                {"BSX.Lua.Physics.CorpseGCExcl", 0}, &h_err);
            if (g_bp.hook_actor_gc_excl) {
                g_bp.corpse_gc_ready = true;
            } else {
                g_bp.corpse_gc_err = h_err.empty() ? "failed hooking ActorGarbageCollection::Run_ActorExclusionTest" : h_err;
            }
        } else {
            g_bp.corpse_gc_err = h_err.empty() ? "failed hooking ActorGarbageCollection::Run" : h_err;
        }
    }
    if (cdal_build_supports(cdal::ids::ServerActor::Logout, 0)) {
        const auto stub_addr = cdal_address(cdal::ids::ServerActor::Logout);
        if (stub_addr != 0u) {
            std::uintptr_t target = stub_addr;
            const auto stub_bytes = cdal::hooks::read_original(stub_addr, 8);
            if (stub_bytes.size() >= 5 && stub_bytes[0] == 0xE9u) {
                int32_t rel = 0;
                std::memcpy(&rel, &stub_bytes[1], 4);
                target = stub_addr + 5 + static_cast<std::intptr_t>(rel);
            }
            std::string l_err;
            if (g_bp.hook_server_actor_logout.install_at(
                    target, &detour_server_actor_logout,
                    {"BSX.Lua.Physics.CorpseLogout", 0}, &l_err)) {
                g_bp.corpse_logout_ready = true;
            } else if (g_bp.corpse_gc_err.empty()) {
                g_bp.corpse_gc_err = l_err.empty() ? "failed hooking ServerActor::Logout" : l_err;
            }
        }
    }
    if (cdal_build_supports(cdal::ids::ServerActor::DoLogout, 0)) {
        std::string d_err;
        if (g_bp.hook_server_actor_do_logout.install(
                cdal::ids::ServerActor::DoLogout, &detour_server_actor_do_logout,
                {"BSX.Lua.Physics.CorpseDoLogout", 0}, &d_err)) {
            g_bp.corpse_do_logout_ready = true;
        } else if (g_bp.corpse_gc_err.empty()) {
            g_bp.corpse_gc_err = d_err.empty() ? "failed hooking ServerActor::DoLogout" : d_err;
        }
    }
}

bool apply_corpse_globals_locked(std::string& error) {
    capture_ragdoll_baselines_locked();
    std::size_t applied = 0;
    const float sec = std::clamp(g_bp.corpse_lifetime_sec, 1.0f, 3600.0f);
    const int32_t max_bodies = std::clamp(g_bp.max_dead_bodies, 5, 500);
    if (g_bp.addr_dead_age_ms && g_bp.orig_dead_age_saved) {
        const int32_t desired = static_cast<int32_t>(std::llround(sec * 1000.0f));
        if (seh_write_i32(g_bp.addr_dead_age_ms, desired)) {
            g_bp.dirty_dead_age = (desired != g_bp.orig_dead_age_ms);
            ++applied;
        }
    }
    if (g_bp.addr_marked_grace_ms && g_bp.orig_marked_grace_saved) {
        const int32_t desired = g_bp.corpse_lifetime_user_set
            ? (std::max)(g_bp.orig_marked_grace_ms, static_cast<int32_t>(std::llround(sec * 1000.0f)))
            : g_bp.orig_marked_grace_ms;
        if (seh_write_i32(g_bp.addr_marked_grace_ms, desired)) {
            g_bp.dirty_marked_grace = (desired != g_bp.orig_marked_grace_ms);
            ++applied;
        }
    }
    if (g_bp.addr_max_dead_bodies && g_bp.orig_max_dead_saved) {
        if (seh_write_i32(g_bp.addr_max_dead_bodies, max_bodies)) {
            g_bp.dirty_max_dead = (max_bodies != g_bp.orig_max_dead_bodies);
            ++applied;
        }
    }
    if (g_bp.addr_client_max_dead && g_bp.orig_client_max_dead_saved) {
        const int32_t desired = (g_bp.corpse_lifetime_user_set || g_bp.max_dead_bodies_user_set)
            ? max_bodies
            : g_bp.orig_client_max_dead;
        if (seh_write_i32(g_bp.addr_client_max_dead, desired)) {
            g_bp.dirty_client_max_dead = (desired != g_bp.orig_client_max_dead);
            ++applied;
        }
    }
    g_bp.target_corpse_lifetime_sec.store(sec, std::memory_order_release);
    g_bp.target_max_dead_bodies.store(max_bodies, std::memory_order_release);
    const bool protect_on = g_bp.corpse_lifetime_user_set || g_bp.max_dead_bodies_user_set;
    g_bp.corpse_gc_protect_active.store(protect_on, std::memory_order_release);
    if (!protect_on) {
        std::lock_guard<std::mutex> clk(g_bp.corpse_track_mutex);
        g_bp.corpse_tracks.clear();
        g_bp.gc_pass_protected = 0u;
        g_bp.corpses_protected.store(0u, std::memory_order_release);
    }
    if (applied == 0u) {
        if (!protect_on) return true;
        error = "ActorGarbageCollection dead-body CDAL IDs unavailable on this build";
        return false;
    }
    return true;
}

bool ensure_ragdoll_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    if (g_bp.ragdoll_ready) return true;
    if (g_bp.ragdoll_attempted) {
        error = g_bp.ragdoll_err;
        return false;
    }
    g_bp.ragdoll_attempted = true;
    if (!cdal_build_supports(cdal::ids::ClientFrameEventSetRagdollPreset::Slot1_ApplyCallStub, 0)) {
        g_bp.ragdoll_err = "ClientFrameEventSetRagdollPreset::Slot1_ApplyCallStub unavailable on this build";
        error = g_bp.ragdoll_err;
        return false;
    }
    const auto stub_addr = cdal_address(cdal::ids::ClientFrameEventSetRagdollPreset::Slot1_ApplyCallStub);
    if (!stub_addr) {
        g_bp.ragdoll_err = "ClientFrameEventSetRagdollPreset::Slot1_ApplyCallStub address zero";
        error = g_bp.ragdoll_err;
        return false;
    }
    std::uintptr_t target = stub_addr;
    const auto stub_bytes = cdal::hooks::read_original(stub_addr, 8);
    if (stub_bytes.size() >= 5 && stub_bytes[0] == 0xE9) {
        int32_t rel = 0;
        std::memcpy(&rel, &stub_bytes[1], 4);
        target = stub_addr + 5 + static_cast<std::intptr_t>(rel);
    }
    g_bp.ragdoll_stub_body = target;
    parse_ragdoll_chain_offsets(target);
    std::string h_err;
    if (!g_bp.hook_ragdoll.install_at(target, &detour_set_ragdoll,
                                      {"BSX.Lua.Physics.Ragdoll", 0}, &h_err)) {
        g_bp.ragdoll_err = h_err.empty() ? "failed hooking ragdoll apply stub" : h_err;
        error = g_bp.ragdoll_err;
        return false;
    }
    g_bp.ragdoll_ready = true;
    return true;
}

bool ensure_ragdoll_apply_preset_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    if (g_bp.ragdoll_apply_ready) return true;
    if (g_bp.ragdoll_apply_attempted) return false;
    g_bp.ragdoll_apply_attempted = true;
    if (!cdal_build_supports(cdal::ids::RagdollPresetDataSet::ApplyPreset, 0)) {
        error = "RagdollPresetDataSet::ApplyPreset unavailable on this build";
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_apply_ragdoll_preset.install(cdal::ids::RagdollPresetDataSet::ApplyPreset,
                                                &detour_apply_ragdoll_preset,
                                                {"BSX.Lua.Physics.RagdollApply", 0}, &h_err)) {
        error = h_err.empty() ? "failed hooking RagdollPresetDataSet::ApplyPreset" : h_err;
        return false;
    }
    g_bp.ragdoll_apply_ready = true;
    return true;
}

bool ensure_ragdoll_stiffness_hooks(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    if (g_bp.ragdoll_stiffness_ready) return true;
    if (g_bp.ragdoll_stiffness_attempted) {
        error = "ragdoll motor stiffness hooks unavailable on this build";
        return false;
    }
    g_bp.ragdoll_stiffness_attempted = true;
    bool any_ok = false;
    std::string e1, e2;
    if (cdal_build_supports(cdal::ids::hkpa::RagdollStateHierarchicalDynamicAnimation::SetStrength, 0) &&
        g_bp.hook_hier_set_strength.install(
            cdal::ids::hkpa::RagdollStateHierarchicalDynamicAnimation::SetStrength,
            &detour_hier_set_strength, {"BSX.Lua.Physics.RagdollHierStrength", 0}, &e1)) {
        any_ok = true;
    }
    if (cdal_build_supports(cdal::ids::hkpa::RagdollStatePoweredDynamicAnimation::SetStrength, 0) &&
        g_bp.hook_pow_set_strength.install(
            cdal::ids::hkpa::RagdollStatePoweredDynamicAnimation::SetStrength,
            &detour_pow_set_strength, {"BSX.Lua.Physics.RagdollPowStrength", 0}, &e2)) {
        any_ok = true;
    }
    if (!any_ok) {
        error = !e1.empty() ? e1 : (!e2.empty() ? e2 : "ragdoll motor stiffness CDAL IDs unavailable on this build");
        return false;
    }
    g_bp.ragdoll_stiffness_ready = true;
    return true;
}

bool ensure_physics_world_ready(std::string& error) {
    {
        SrwExclusiveGuard lk(g_bp.data_lock);
        resolve_physics_world_addrs_locked();
    }
    if (!g_bp.addr_physics_world || !g_bp.addr_physics_world_mgr) {
        error = "PhysicsWorld CDAL IDs unavailable on this build";
        return false;
    }
    return true;
}

bool ensure_death_launch_hook(std::string& error) {
    // Ensure ragdoll chain offsets from ID 5884 and PhysicsWorld handles are ready for upward_lift.
    {
        std::string ignored;
        (void)ensure_ragdoll_hook(ignored);
        (void)ensure_physics_world_ready(ignored);
    }
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    if (g_bp.death_launch_ready) return true;
    if (g_bp.death_launch_attempted) {
        error = g_bp.death_launch_err;
        return false;
    }
    g_bp.death_launch_attempted = true;
    if (!cdal_build_supports(cdal::ids::ClientRagdollSubComp::ApplyHitDirectionImpulse, 0)) {
        g_bp.death_launch_err = "ClientRagdollSubComp::ApplyHitDirectionImpulse unavailable on this build";
        error = g_bp.death_launch_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_death_launch.install(cdal::ids::ClientRagdollSubComp::ApplyHitDirectionImpulse,
                                        &detour_death_launch,
                                        {"BSX.Lua.Physics.DeathLaunch", 0}, &h_err)) {
        g_bp.death_launch_err = h_err.empty() ? "failed hooking ApplyHitDirectionImpulse" : h_err;
        error = g_bp.death_launch_err;
        return false;
    }
    g_bp.death_launch_ready = true;
    return true;
}

bool ensure_ragdoll_trigger_ready(std::string& error) {
    // Ensure ragdoll chain offsets from ID 5884 are parsed first.
    {
        std::string r_err;
        (void)ensure_ragdoll_hook(r_err);
    }
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    if (g_bp.ragdoll_trigger_ready) return true;
    if (g_bp.ragdoll_trigger_attempted) {
        error = g_bp.ragdoll_trigger_err;
        return false;
    }
    g_bp.ragdoll_trigger_attempted = true;
    if (!cdal_build_supports(cdal::ids::Ragdoll::GetDefaultPresetName, 0) ||
        !cdal_build_supports(cdal::ids::Unclassified::Function2346, 0) ||
        !cdal_build_supports(cdal::ids::Unclassified::Update_Slot503, 0)) {
        g_bp.ragdoll_trigger_err = "ragdoll trigger CDAL IDs unavailable on this build";
        error = g_bp.ragdoll_trigger_err;
        return false;
    }
    const auto addr_6182 = cdal_address(cdal::ids::Ragdoll::GetDefaultPresetName);
    const auto addr_2346 = cdal_address(cdal::ids::Unclassified::Function2346);
    if (!addr_6182 || !addr_2346) {
        g_bp.ragdoll_trigger_err = "ragdoll trigger CDAL IDs resolved to zero";
        error = g_bp.ragdoll_trigger_err;
        return false;
    }
    g_bp.fn_get_default_preset_name = reinterpret_cast<GetDefaultRagdollPresetNameFn>(addr_6182);
    g_bp.fn_request_ragdoll_preset = reinterpret_cast<RequestRagdollPresetFn>(addr_2346);

    {
        SrwExclusiveGuard dlk(g_bp.data_lock);
        capture_ragdoll_baselines_locked();
    }

    std::string h_err;
    if (!g_bp.hook_ragdoll_tick.install(cdal::ids::Unclassified::Update_Slot503,
                                        &detour_ragdoll_tick,
                                        {"BSX.Lua.Physics.RagdollTick", 0}, &h_err)) {
        g_bp.ragdoll_trigger_err = h_err.empty() ? "failed hooking RagdollController::Tick" : h_err;
        error = g_bp.ragdoll_trigger_err;
        return false;
    }
    g_bp.ragdoll_trigger_ready = true;
    return true;
}

bool ensure_ragdoll_apply_preset_hook(std::string& error);
bool ensure_ragdoll_stiffness_hooks(std::string& error);
bool ensure_death_launch_hook(std::string& error);
void __fastcall detour_client_notify_dead(std::uintptr_t status_comp, std::uintptr_t source_actor,
                                         uint64_t native_time, uint8_t reason, uint8_t flag_a);

uint8_t __fastcall detour_request_ragdoll_preset(std::uintptr_t ctrl, const void* req_38) {
    if (!t_in_mod_request_preset) {
        if (g_bp.ragdoll_never_freeze.load(std::memory_order_acquire)) {
            std::uintptr_t pa_str = 0;
            if (seh_read_req_preset_name(req_38, pa_str) &&
                is_pa_str_preset_ci(pa_str, 5u, "freezing")) {
                return 0u;
            }
        }
        bool pure_dyn = false;
        if (is_dead_ragdoll_locked_ctrl(ctrl, pure_dyn)) {
            std::uintptr_t pa_str = 0;
            (void)seh_read_req_preset_name(req_38, pa_str);
            const bool is_off = is_pa_str_preset_ci(pa_str, 6u, "off");
            const bool is_freeze = !g_bp.ragdoll_never_freeze.load(std::memory_order_acquire) &&
                                   is_pa_str_preset_ci(pa_str, 5u, "freezing");
            if (!is_off && !is_freeze) {
                g_bp.kill_anims_blocked.fetch_add(1u, std::memory_order_relaxed);
                return 0u;
            }
        }
    }
    const auto orig = g_bp.hook_request_preset.original();
    return orig ? orig(ctrl, req_38) : 0u;
}

bool ensure_request_preset_hook(std::string& error) {
    {
        std::string ignored;
        (void)ensure_ragdoll_trigger_ready(ignored);
    }
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    if (g_bp.request_preset_ready) return true;
    if (g_bp.request_preset_attempted) {
        error = g_bp.request_preset_err;
        return false;
    }
    g_bp.request_preset_attempted = true;
    if (!cdal_build_supports(cdal::ids::Unclassified::Function2346, 0)) {
        g_bp.request_preset_err = "RagdollController::RequestPreset (ID 2346) unavailable on this build";
        error = g_bp.request_preset_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_request_preset.install(cdal::ids::Unclassified::Function2346,
                                           &detour_request_ragdoll_preset,
                                           {"BSX.Lua.Physics.RequestPreset", 0}, &h_err)) {
        g_bp.request_preset_err = h_err.empty() ? "failed hooking RagdollController::RequestPreset" : h_err;
        error = g_bp.request_preset_err;
        return false;
    }
    g_bp.request_preset_ready = true;
    return true;
}

int32_t* __fastcall detour_client_revive(std::uintptr_t status_comp, int32_t* out_result, uint64_t native_time) {
    const auto orig = g_bp.hook_revive.original();
    int32_t* ret = orig ? orig(status_comp, out_result, native_time) : out_result;
    if (g_bp.dead_ragdoll_lock_active.load(std::memory_order_acquire) != 0u) {
        std::uintptr_t actor = 0;
        uint32_t actor_key = 0;
        std::uintptr_t comps = 0, ragdoll_comp = 0, ctrl = 0;
        if (seh_read_actor_from_comp(status_comp, actor)) {
            (void)seh_read_actor_key(actor, g_bp.actor_offs.off_ak, actor_key);
            if (seh_read_any_actor_comps(actor, g_bp.actor_offs.off_comp, comps) &&
                seh_resolve_ragdoll_comp(comps, g_bp.ragdoll_sub1_off, g_bp.ragdoll_sub2_off, ragdoll_comp)) {
                (void)seh_resolve_ragdoll_controller(ragdoll_comp, g_bp.ragdoll_type_id_addr,
                                                     g_bp.fn_find_comp_entry, g_bp.fn_cast_phys_owner, ctrl);
            }
        }
        if (actor_key != 0u || ctrl != 0u || ragdoll_comp != 0u) {
            unlock_dead_ragdoll(actor_key, ctrl, ragdoll_comp);
        }
    }
    return ret;
}

bool ensure_revive_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    if (g_bp.revive_ready) return true;
    if (g_bp.revive_attempted) {
        error = g_bp.revive_err;
        return false;
    }
    g_bp.revive_attempted = true;
    if (!cdal_build_supports(cdal::ids::ClientStatusActorComponent::Revive, 0)) {
        g_bp.revive_err = "ClientStatusActorComponent::Revive unavailable on this build";
        error = g_bp.revive_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_revive.install(cdal::ids::ClientStatusActorComponent::Revive,
                                    &detour_client_revive,
                                    {"BSX.Lua.Physics.Revive", 0}, &h_err)) {
        g_bp.revive_err = h_err.empty() ? "failed hooking ClientStatusActorComponent::Revive" : h_err;
        error = g_bp.revive_err;
        return false;
    }
    g_bp.revive_ready = true;
    return true;
}

bool ensure_notify_dead_hook(std::string& error) {
    {
        std::string ignored;
        (void)ensure_ragdoll_hook(ignored);
        (void)ensure_ragdoll_apply_preset_hook(ignored);
        (void)ensure_death_launch_hook(ignored);
        (void)ensure_physics_world_ready(ignored);
        (void)ensure_ragdoll_trigger_ready(ignored);
        (void)ensure_request_preset_hook(ignored);
        (void)ensure_revive_hook(ignored);
    }
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    resolve_extra_addrs_locked();
    if (g_bp.notify_dead_ready) return true;
    if (g_bp.notify_dead_attempted) {
        error = g_bp.notify_dead_err;
        return false;
    }
    g_bp.notify_dead_attempted = true;
    if (!cdal_build_supports(cdal::ids::ClientStatusActorComponent::NotifyDead, 0)) {
        g_bp.notify_dead_err = "ClientStatusActorComponent::NotifyDead unavailable on this build";
        error = g_bp.notify_dead_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_notify_dead.install(cdal::ids::ClientStatusActorComponent::NotifyDead,
                                        &detour_client_notify_dead,
                                        {"BSX.Lua.Physics.NotifyDead", 0}, &h_err)) {
        g_bp.notify_dead_err = h_err.empty() ? "failed hooking ClientStatusActorComponent::NotifyDead" : h_err;
        error = g_bp.notify_dead_err;
        return false;
    }
    g_bp.notify_dead_ready = true;
    return true;
}

void enqueue_combat_blood_events(std::uintptr_t target_actor, uint32_t target_key,
                                 bool is_kill, bool is_heavy) noexcept;
void enqueue_corpse_bleed_tracker(std::uintptr_t actor, uint32_t actor_key,
                                  std::uintptr_t comps) noexcept;

void purge_living_impulses_for_dead_actor(uint32_t actor_key, std::uintptr_t actor,
                                          std::uintptr_t ctrl) noexcept {
    if (g_bp.pending_flinch_count.load(std::memory_order_relaxed) != 0u) {
        std::lock_guard<std::mutex> flk(g_bp.flinch_queue_mutex);
        g_bp.pending_flinches.erase(
            std::remove_if(g_bp.pending_flinches.begin(), g_bp.pending_flinches.end(),
                           [actor_key, actor](const PendingFlinchJob& j) {
                               return (actor_key != 0u && j.actor_key == actor_key) ||
                                      (actor != 0u && j.target_actor == actor);
                           }),
            g_bp.pending_flinches.end());
        g_bp.pending_flinch_count.store(static_cast<uint32_t>(g_bp.pending_flinches.size()),
                                        std::memory_order_release);
    }
    if (g_bp.pending_fall_count.load(std::memory_order_relaxed) != 0u) {
        std::lock_guard<std::mutex> flk(g_bp.fall_queue_mutex);
        g_bp.pending_falls.erase(
            std::remove_if(g_bp.pending_falls.begin(), g_bp.pending_falls.end(),
                           [actor_key, actor](const PendingFallJob& j) {
                               return (actor_key != 0u && j.req.actor_key == actor_key) ||
                                      (actor != 0u && j.req.client_actor == actor);
                           }),
            g_bp.pending_falls.end());
        g_bp.pending_fall_count.store(static_cast<uint32_t>(g_bp.pending_falls.size()),
                                      std::memory_order_release);
    }
    if (g_bp.pending_impulse_count.load(std::memory_order_relaxed) != 0u) {
        std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
        g_bp.pending_impulses.erase(
            std::remove_if(g_bp.pending_impulses.begin(), g_bp.pending_impulses.end(),
                           [actor_key, ctrl](const PendingRagdollImpulse& p) {
                               if (!p.living_only) return false;
                               return (ctrl != 0u && p.ctrl == ctrl) ||
                                      (actor_key != 0u && p.actor_key == actor_key);
                           }),
            g_bp.pending_impulses.end());
        g_bp.pending_impulse_count.store(static_cast<uint32_t>(g_bp.pending_impulses.size()),
                                         std::memory_order_release);
    }
    havok_powers_runtime::cancel_pending_bone_impulses(actor_key, actor);
}

void __fastcall detour_client_notify_dead(std::uintptr_t status_comp, std::uintptr_t source_actor,
                                         uint64_t native_time, uint8_t reason, uint8_t flag_a) {
    const auto orig = g_bp.hook_notify_dead.original();

    std::uintptr_t actor = 0;
    uint32_t actor_key = 0;
    const bool have_actor = seh_read_actor_from_comp(status_comp, actor) &&
                            seh_read_actor_key(actor, g_bp.actor_offs.off_ak, actor_key);
    const uint32_t pkey = have_actor ? current_player_key() : 0u;
    const bool is_npc = have_actor && pkey != 0u && actor_key != 0u && actor_key != pkey;

    const bool want_pure = g_bp.no_kill_animations.load(std::memory_order_acquire);
    const bool want_f0 = g_bp.frame0_death_ragdoll.load(std::memory_order_acquire);

    std::uintptr_t pre_comps = 0, pre_ragdoll_comp = 0, pre_ctrl = 0;
    bool pre_locked = false;
    if (is_npc && want_f0 &&
        !seh_is_actor_boss(status_comp, g_bp.addr_char_static_table, g_bp.fn_char_static_lookup) &&
        !seh_actor_mounted(actor, g_bp.actor_offs.off_comp) &&
        seh_read_any_actor_comps(actor, g_bp.actor_offs.off_comp, pre_comps) &&
        !seh_is_actor_in_catch(pre_comps) &&
        seh_resolve_ragdoll_comp(pre_comps, g_bp.ragdoll_sub1_off, g_bp.ragdoll_sub2_off, pre_ragdoll_comp) &&
        seh_resolve_ragdoll_controller(pre_ragdoll_comp, g_bp.ragdoll_type_id_addr,
                                       g_bp.fn_find_comp_entry, g_bp.fn_cast_phys_owner, pre_ctrl)) {
        std::uintptr_t pre_mgr = 0;
        (void)seh_read_state_mgr(pre_ctrl, pre_mgr);
        lock_dead_ragdoll(pre_ctrl, pre_ragdoll_comp, pre_mgr, actor_key, want_pure);
        pre_locked = true;
    }

    if (orig) orig(status_comp, source_actor, native_time, reason, flag_a);

    if (!is_npc) return;

    g_bp.last_npc_death_ms.store(steady_ms_now(), std::memory_order_release);
    combat_anim_runtime::record_combat_activity(true);

    std::uintptr_t comps = 0;
    const bool have_comps = seh_read_any_actor_comps(actor, g_bp.actor_offs.off_comp, comps);
    std::uintptr_t ragdoll_comp = 0, ctrl = 0;
    const bool have_ragdoll = have_comps &&
        seh_resolve_ragdoll_comp(comps, g_bp.ragdoll_sub1_off, g_bp.ragdoll_sub2_off, ragdoll_comp) &&
        seh_resolve_ragdoll_controller(ragdoll_comp, g_bp.ragdoll_type_id_addr,
                                       g_bp.fn_find_comp_entry, g_bp.fn_cast_phys_owner, ctrl);

    // Purge any queued living flinch, living fall, or deferred living bone impulses immediately on death
    // so penultimate-hit impulses never slam into a freshly killed zero-stiffness corpse.
    purge_living_impulses_for_dead_actor(actor_key, actor, ctrl);

    if (g_bp.spawn_hit_blood_pools.load(std::memory_order_acquire) ||
        g_bp.arterial_spray_bursts.load(std::memory_order_acquire) ||
        g_bp.player_attacker_spatter.load(std::memory_order_acquire) ||
        g_bp.bloody_footprints.load(std::memory_order_acquire)) {
        enqueue_combat_blood_events(actor, actor_key, true, true);
    }
    if (have_comps && g_bp.corpse_bleed_pools.load(std::memory_order_acquire)) {
        enqueue_corpse_bleed_tracker(actor, actor_key, comps);
    }

    if (!want_f0) {
        if (pre_locked) unlock_dead_ragdoll(actor_key, pre_ctrl, pre_ragdoll_comp);
        return;
    }
    if (seh_is_actor_boss(status_comp, g_bp.addr_char_static_table, g_bp.fn_char_static_lookup) ||
        seh_actor_mounted(actor, g_bp.actor_offs.off_comp) ||
        !have_comps || seh_is_actor_in_catch(comps) || !have_ragdoll) {
        if (pre_locked) unlock_dead_ragdoll(actor_key, pre_ctrl, pre_ragdoll_comp);
        return;
    }

    const uint32_t preset_idx = want_pure ? 1u : 4u;
    std::uintptr_t pa_str = 0;
    if (!seh_get_default_preset_name_str(g_bp.fn_get_default_preset_name, preset_idx, pa_str)) {
        if (pre_locked) unlock_dead_ragdoll(actor_key, pre_ctrl, pre_ragdoll_comp);
        return;
    }

    const bool had_live_rd = seh_ragdoll_has_instance(ctrl);
    const bool inst_ff = g_bp.ragdoll_instant_free_fall.load(std::memory_order_acquire);
    const float trans_sc = std::clamp(g_bp.ragdoll_transition_scale.load(std::memory_order_acquire), 0.1f, 5.0f);
    alignas(16) uint8_t req_38[0x38]{};
    *reinterpret_cast<std::uintptr_t*>(req_38 + 0x00u) = pa_str;
    *reinterpret_cast<float*>(req_38 + 0x0Cu) = (!inst_ff && std::fabs(trans_sc - 1.0f) > 1e-4f)
        ? std::clamp(0.15f * trans_sc, 0.0f, 2.0f)
        : -1.0f;
    req_38[0x22u] = 0u;
    req_38[0x30u] = 1u;

    {
        PendingPenetrationBypass bp{};
        bp.ctrl = ctrl;
        bp.ticks_left = 4u;
        bp.created_at = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(g_bp.trigger_queue_mutex);
        g_bp.pending_bypasses.erase(
            std::remove_if(g_bp.pending_bypasses.begin(), g_bp.pending_bypasses.end(),
                           [ctrl](const PendingPenetrationBypass& p) { return p.ctrl == ctrl; }),
            g_bp.pending_bypasses.end());
        g_bp.pending_bypasses.push_back(bp);
        g_bp.pending_bypass_count.store(static_cast<uint32_t>(g_bp.pending_bypasses.size()),
                                        std::memory_order_release);
    }

    uint8_t accepted = 0;
    {
        ScopedBoolGuard mod_req(t_in_mod_request_preset, true);
        // EnablePenetrationCheck is read synchronously inside RequestPreset (0x038E0BEE).
        ScopedPenetrationBypass sync_pen_bypass(true);
        if (!seh_call_request_preset_2346(g_bp.fn_request_ragdoll_preset, ctrl, req_38, accepted)) {
            accepted = 0u;
        }
    }
    const bool already_ragdoll = seh_ragdoll_has_instance(ctrl);
    if (accepted == 0u && !already_ragdoll) {
        std::lock_guard<std::mutex> lk(g_bp.trigger_queue_mutex);
        g_bp.pending_bypasses.erase(
            std::remove_if(g_bp.pending_bypasses.begin(), g_bp.pending_bypasses.end(),
                           [ctrl](const PendingPenetrationBypass& p) { return p.ctrl == ctrl; }),
            g_bp.pending_bypasses.end());
        g_bp.pending_bypass_count.store(static_cast<uint32_t>(g_bp.pending_bypasses.size()),
                                        std::memory_order_release);
        if (pre_locked) unlock_dead_ragdoll(actor_key, pre_ctrl, pre_ragdoll_comp);
        return;
    }

    (void)seh_write_u32(ragdoll_comp + 0x50u, 0xFFFFFFFFu);
    std::uintptr_t cur_mgr = 0;
    (void)seh_read_state_mgr(ctrl, cur_mgr);
    lock_dead_ragdoll(ctrl, ragdoll_comp, cur_mgr, actor_key, want_pure, true);
    record_frame0_death_comp(ragdoll_comp);
    g_bp.frame0_deaths_triggered.fetch_add(1u, std::memory_order_relaxed);
    g_bp.observed_ragdolls.fetch_add(1u, std::memory_order_relaxed);

    // PF-106: Unified Frame-0 death launch path for both standing kills and active-flinch/trip
    // kills. Uses a single clean death_launch_scale * horizontal_scale delta-V (0.65 m/s base,
    // no triple-stacking with ragdoll_impulse_scale), and clamps residual flinch/fall bone speed
    // when the target already had a live ragdoll instance.
    float dir_x = 0.0f, dir_z = 1.0f;
    std::uintptr_t src_actor = 0, src_comps = 0;
    if (is_canon_ptr(source_actor) && seh_read_actor_comps(g_bp.actor_offs, source_actor, src_comps)) {
        src_actor = source_actor;
    } else {
        uint32_t pk = 0;
        std::uintptr_t pcomps = 0;
        (void)seh_read_controlled_actor(g_bp.actor_offs, src_actor, pk, pcomps);
    }
    double spos[3]{}, tpos[3]{};
    bool syok = false, tyok = false;
    double syaw = 0.0, tyaw = 0.0;
    if (is_canon_ptr(src_actor) &&
        seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, src_actor, spos, syok, syaw) &&
        seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, actor, tpos, tyok, tyaw)) {
        const double dx = tpos[0] - spos[0];
        const double dz = tpos[2] - spos[2];
        const double len = std::sqrt(dx * dx + dz * dz);
        if (len > 1e-4) {
            dir_x = static_cast<float>(dx / len);
            dir_z = static_cast<float>(dz / len);
        }
    }
    const float launch_sc = std::clamp(g_bp.ragdoll_death_launch_scale.load(std::memory_order_acquire), 0.0f, 50.0f);
    const float h_sc = std::clamp(g_bp.ragdoll_horizontal_scale.load(std::memory_order_acquire), 0.0f, 10.0f);
    const float up_lift = std::clamp(g_bp.ragdoll_upward_lift.load(std::memory_order_acquire), -20.0f, 25.0f);
    const bool add_lift = (std::fabs(up_lift) > 1e-4f) && try_claim_death_upward_lift(ctrl, 500ULL);
    const float dv_h = std::clamp(0.65f * launch_sc * h_sc, 0.0f, 18.0f);
    const float dv_y = add_lift ? std::clamp(up_lift * 0.25f, -6.0f, 12.0f) : 0.0f;
    const float pre_clamp = (had_live_rd || already_ragdoll) ? (std::max)(2.2f, 2.8f * launch_sc) : 0.0f;

    if (dv_h > 1e-4f || std::fabs(dv_y) > 1e-4f || pre_clamp > 0.0f) {
        PendingRagdollImpulse imp{};
        imp.ctrl = ctrl;
        imp.actor_key = actor_key;
        imp.ix = dir_x * dv_h;
        imp.iy = dv_y;
        imp.iz = dir_z * dv_h;
        imp.pre_clamp_max_speed = pre_clamp;
        imp.is_delta_vel = true;
        imp.living_only = false;
        imp.wait_ticks = 0u;
        imp.created_at = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
        imp.job_id = g_bp.next_impulse_job_id++;
        g_bp.pending_impulses.push_back(imp);
        g_bp.pending_impulse_count.store(static_cast<uint32_t>(g_bp.pending_impulses.size()),
                                         std::memory_order_release);
    }
}

uint8_t __fastcall detour_apply_hp_delta(std::uintptr_t stat_container, uint64_t native_time,
                                         int64_t requested_delta, std::uintptr_t source_actor,
                                         uint8_t f0, uint8_t f1, uint8_t f2, uint8_t f3,
                                         uint8_t f4, uint8_t f5, int64_t* out_hp) {
    const auto orig = g_bp.hook_hp_delta.original();
    if (!orig) return 0u;

    std::uintptr_t status_comp = 0, vt = 0;
    const bool have_sc = seh_read_stat_comp_owner(stat_container, status_comp, vt);
    const bool is_server = have_sc && (g_bp.addr_server_status_vt != 0u) && (vt == g_bp.addr_server_status_vt);

    std::uintptr_t actor = 0;
    uint32_t actor_key = 0;
    bool is_npc = false;
    bool is_eligible_npc = false;
    bool was_dead = false;
    if (is_server && (requested_delta < 0 || f4 != 0u)) {
        if (seh_read_actor_from_comp(status_comp, actor) &&
            seh_read_actor_key(actor, g_bp.actor_offs.off_ak, actor_key)) {
            const uint32_t pkey = current_player_key();
            is_npc = actor_key != 0u && pkey != 0u && actor_key != pkey;
            is_eligible_npc = is_npc &&
                !seh_is_actor_boss(status_comp, g_bp.addr_char_static_table, g_bp.fn_char_static_lookup);
        }
        uint8_t dead_b = 0;
        if (seh_read_u8(status_comp + g_bp.actor_offs.off_dead_flag, dead_b)) {
            was_dead = (dead_b != 0u);
        }
    }

    const bool want_bypass = is_eligible_npc && !was_dead &&
        g_bp.bypass_fatal_bleedout.load(std::memory_order_acquire);

    std::uintptr_t dmg_ctx = 0;
    if (want_bypass || (t_fatal_bypass_depth > 0 && is_server)) {
        (void)seh_call_damage_ctx_1a8(status_comp, dmg_ctx);
    }

    uint8_t ret = 0u;
    if (want_bypass) {
        auto call = [&] {
            ret = orig(stat_container, native_time, requested_delta, source_actor,
                       f0, f1, f2, f3, f4, f5, out_hp);
        };
        with_fatal_bypass(dmg_ctx, call);
    } else if (t_fatal_bypass_depth > 0 && is_server && is_canon_ptr(dmg_ctx)) {
        bool nested_cleared = false;
        {
            std::lock_guard<std::mutex> lk(g_bp.dmg_ctx_mutex);
            for (const auto& s : g_bp.dmg_ctx_slots) {
                if (s.ctx == dmg_ctx && s.refs == static_cast<uint32_t>(t_fatal_bypass_depth) && s.orig_val == 0u) {
                    nested_cleared = seh_write_u8(dmg_ctx + 0x4Fu, 0u);
                    break;
                }
            }
        }
        ret = orig(stat_container, native_time, requested_delta, source_actor,
                   f0, f1, f2, f3, f4, f5, out_hp);
        if (nested_cleared) {
            std::lock_guard<std::mutex> lk(g_bp.dmg_ctx_mutex);
            (void)seh_write_u8(dmg_ctx + 0x4Fu, 1u);
        }
    } else {
        ret = orig(stat_container, native_time, requested_delta, source_actor,
                   f0, f1, f2, f3, f4, f5, out_hp);
    }

    // Bosses bleed too, so this comes before the boss filter below.
    if (is_npc && requested_delta < 0) record_health_loss(actor_key);

    if (is_eligible_npc) {
        uint8_t now_dead_b = 0;
        const bool now_dead = seh_read_u8(status_comp + g_bp.actor_offs.off_dead_flag, now_dead_b) &&
                              (now_dead_b != 0u);
        uint8_t now_fatal_b = 0;
        const bool now_fatal = (g_bp.actor_offs.off_dead_flag >= 1u) &&
                               seh_read_u8(status_comp + g_bp.actor_offs.off_dead_flag - 1u, now_fatal_b) &&
                               (now_fatal_b != 0u);
        if (requested_delta < 0 || (!was_dead && (now_dead || now_fatal))) {
            combat_anim_runtime::record_combat_activity(!was_dead && (now_dead || now_fatal));
        }
        if (!was_dead && (now_dead || now_fatal)) {
            record_recent_server_death(actor_key, 2500ULL);
        }
        if (want_bypass && !was_dead && now_dead) {
            g_bp.fatal_bypasses.fetch_add(1u, std::memory_order_relaxed);
        } else if (!now_dead && !now_fatal && requested_delta < 0) {
            // ApplyHpDelta (ID 385) passes fixed-point milli-HP (1000 raw = 1 displayed HP).
            const int64_t raw_dmg = (requested_delta == (std::numeric_limits<int64_t>::min)())
                ? (std::numeric_limits<int64_t>::max)()
                : -requested_delta;
            const int64_t disp_dmg = (raw_dmg > 0) ? (std::max<int64_t>)(1LL, (raw_dmg + 500LL) / 1000LL) : 0LL;
            RecentHitTargetEntry recent_hit{};
            bool queued_from_recent_hit = false;
            if (g_bp.heavy_hit_trips.load(std::memory_order_acquire) &&
                consume_recent_hit_target(actor_key, 250ULL, recent_hit)) {
                const float min_dmg = std::clamp(
                    g_bp.heavy_hit_min_damage.load(std::memory_order_acquire), 1.0f, 100000.0f);
                if (static_cast<float>(disp_dmg) >= min_dmg &&
                    random_chance_hit(g_bp.heavy_hit_chance.load(std::memory_order_acquire)) &&
                    check_and_arm_cooldown(g_bp.heavy_trip_cooldowns, g_bp.heavy_trip_cooldown_cursor,
                                           actor_key, g_bp.heavy_hit_cooldown.load(std::memory_order_acquire))) {
                    const float imp = std::clamp(
                        g_bp.heavy_hit_impulse.load(std::memory_order_acquire), 0.0f, 30.0f);
                    PendingFallJob job{};
                    job.req.actor_key = actor_key;
                    job.req.client_actor = recent_hit.client_actor;
                    job.req.ix = recent_hit.dir_x * imp;
                    job.req.iy = 0.30f * imp;
                    job.req.iz = recent_hit.dir_z * imp;
                    job.req.cliff_fall = true;
                    job.created_at = std::chrono::steady_clock::now();
                    std::lock_guard<std::mutex> flk(g_bp.fall_queue_mutex);
                    if (g_bp.pending_falls.size() < 16u) {
                        g_bp.pending_falls.push_back(job);
                        g_bp.pending_fall_count.store(static_cast<uint32_t>(g_bp.pending_falls.size()),
                                                      std::memory_order_release);
                    }
                    queued_from_recent_hit = true;
                    drop_deferred_flinches(actor_key);  // the target trips instead
                }
            }
            if (!queued_from_recent_hit) {
                record_recent_damage(actor_key, disp_dmg);
            }
        }
    }

    return ret;
}

void __fastcall detour_apply_stat_value(std::uintptr_t stat_container, uint8_t flag,
                                        uint16_t stat_id, std::uintptr_t src_ctx,
                                        int64_t val_or_delta, std::uintptr_t out_ptr,
                                        uint8_t a7, uint8_t a8, uint16_t a9,
                                        std::uintptr_t a10) {
    const auto orig = g_bp.hook_apply_stat_value.original();
    if (!orig) return;

    const bool bypass_on = g_bp.bypass_fatal_bleedout.load(std::memory_order_acquire);
    std::uintptr_t status_comp = 0, vt = 0;
    const bool have_sc = (bypass_on || t_fatal_bypass_depth > 0) &&
                         seh_read_stat_comp_owner(stat_container, status_comp, vt);
    const bool is_server = have_sc && (g_bp.addr_server_status_vt != 0u) && (vt == g_bp.addr_server_status_vt);

    std::uintptr_t actor = 0;
    uint32_t actor_key = 0;
    bool is_eligible_npc = false;
    bool was_dead = false;
    if (is_server && bypass_on) {
        if (seh_read_actor_from_comp(status_comp, actor) &&
            seh_read_actor_key(actor, g_bp.actor_offs.off_ak, actor_key)) {
            const uint32_t pkey = current_player_key();
            if (actor_key != 0u && pkey != 0u && actor_key != pkey &&
                !seh_is_actor_boss(status_comp, g_bp.addr_char_static_table, g_bp.fn_char_static_lookup)) {
                is_eligible_npc = true;
            }
        }
        uint8_t dead_b = 0;
        if (seh_read_u8(status_comp + g_bp.actor_offs.off_dead_flag, dead_b)) {
            was_dead = (dead_b != 0u);
        }
    }

    const bool want_bypass = is_eligible_npc && !was_dead && bypass_on;
    std::uintptr_t dmg_ctx = 0;
    if (want_bypass || (t_fatal_bypass_depth > 0 && is_server)) {
        (void)seh_call_damage_ctx_1a8(status_comp, dmg_ctx);
    }

    if (want_bypass) {
        auto call = [&] {
            orig(stat_container, flag, stat_id, src_ctx, val_or_delta, out_ptr, a7, a8, a9, a10);
        };
        with_fatal_bypass(dmg_ctx, call);
    } else if (t_fatal_bypass_depth > 0 && is_server && is_canon_ptr(dmg_ctx)) {
        bool nested_cleared = false;
        {
            std::lock_guard<std::mutex> lk(g_bp.dmg_ctx_mutex);
            for (const auto& s : g_bp.dmg_ctx_slots) {
                if (s.ctx == dmg_ctx && s.refs == static_cast<uint32_t>(t_fatal_bypass_depth) && s.orig_val == 0u) {
                    nested_cleared = seh_write_u8(dmg_ctx + 0x4Fu, 0u);
                    break;
                }
            }
        }
        orig(stat_container, flag, stat_id, src_ctx, val_or_delta, out_ptr, a7, a8, a9, a10);
        if (nested_cleared) {
            std::lock_guard<std::mutex> lk(g_bp.dmg_ctx_mutex);
            (void)seh_write_u8(dmg_ctx + 0x4Fu, 1u);
        }
    } else {
        orig(stat_container, flag, stat_id, src_ctx, val_or_delta, out_ptr, a7, a8, a9, a10);
    }

    if (is_eligible_npc && !was_dead) {
        uint8_t now_dead_b = 0;
        const bool now_dead = seh_read_u8(status_comp + g_bp.actor_offs.off_dead_flag, now_dead_b) &&
                              (now_dead_b != 0u);
        uint8_t now_fatal_b = 0;
        const bool now_fatal = (g_bp.actor_offs.off_dead_flag >= 1u) &&
                               seh_read_u8(status_comp + g_bp.actor_offs.off_dead_flag - 1u, now_fatal_b) &&
                               (now_fatal_b != 0u);
        if (now_dead || now_fatal) {
            record_recent_server_death(actor_key, 2500ULL);
            combat_anim_runtime::record_combat_activity(true);
            if (want_bypass && now_dead) {
                g_bp.fatal_bypasses.fetch_add(1u, std::memory_order_relaxed);
            }
        }
    }
}

bool ensure_hp_delta_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    resolve_extra_addrs_locked();
    if (g_bp.hp_delta_ready) return true;
    if (g_bp.hp_delta_attempted) {
        error = g_bp.hp_delta_err;
        return false;
    }
    g_bp.hp_delta_attempted = true;
    if (!cdal_build_supports(cdal::ids::StatusComponent::ApplyHpDelta, 0)) {
        g_bp.hp_delta_err = "StatusComponent::ApplyHpDelta unavailable on this build";
        error = g_bp.hp_delta_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_hp_delta.install(cdal::ids::StatusComponent::ApplyHpDelta,
                                     &detour_apply_hp_delta,
                                     {"BSX.Lua.Physics.ApplyHpDelta", 0}, &h_err)) {
        g_bp.hp_delta_err = h_err.empty() ? "failed hooking StatusComponent::ApplyHpDelta" : h_err;
        error = g_bp.hp_delta_err;
        return false;
    }
    if (cdal_build_supports(cdal::ids::StatusComponent::ApplyStatValue, 0)) {
        std::string sv_err;
        if (g_bp.hook_apply_stat_value.install(cdal::ids::StatusComponent::ApplyStatValue,
                                               &detour_apply_stat_value,
                                               {"BSX.Lua.Physics.ApplyStatValue", 0}, &sv_err)) {
            g_bp.apply_stat_value_ready = true;
        }
    }
    g_bp.hp_delta_ready = true;
    g_bp.health_loss_observed.store(g_bp.addr_server_status_vt != 0u, std::memory_order_release);
    return true;
}

void queue_hit_flinch(std::uintptr_t target_actor, uint32_t target_key, float dir_x, float dir_z) noexcept {
    if (!check_and_arm_cooldown(g_bp.flinch_cooldowns, g_bp.flinch_cooldown_cursor,
                                target_key, g_bp.hit_flinch_cooldown.load(std::memory_order_acquire))) {
        return;
    }
    const float imp = std::clamp(g_bp.hit_flinch_impulse.load(std::memory_order_acquire), 0.0f, 25.0f);
    PendingFlinchJob fjob{};
    fjob.target_actor = target_actor;
    fjob.actor_key = target_key;
    fjob.ix = dir_x * imp;
    fjob.iy = 0.15f * imp;
    fjob.iz = dir_z * imp;
    fjob.created_at = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> flk(g_bp.flinch_queue_mutex);
    if (g_bp.pending_flinches.size() < 24u) {
        g_bp.pending_flinches.push_back(fjob);
        g_bp.pending_flinch_count.store(static_cast<uint32_t>(g_bp.pending_flinches.size()),
                                        std::memory_order_release);
    }
}

// Hits that arrived before their damage: bleed or flinch once the target has lost health,
// forget them when it hasn't.
void drain_deferred_hits_on_frame() noexcept {
    if (g_bp.deferred_hit_count.load(std::memory_order_relaxed) == 0u) return;
    const uint64_t now_ms = steady_ms_now();
    std::vector<DeferredHit> wounds;
    {
        std::lock_guard<std::mutex> lk(g_bp.deferred_hit_mutex);
        std::vector<DeferredHit> waiting;
        for (const auto& h : g_bp.deferred_hits) {
            const auto verdict = detail::judge_hit(last_health_loss_ms(h.target_key), h.hit_ms, now_ms);
            if (verdict == detail::HitVerdict::wound) wounds.push_back(h);
            else if (verdict == detail::HitVerdict::wait) waiting.push_back(h);
        }
        g_bp.deferred_hits.swap(waiting);
        g_bp.deferred_hit_count.store(static_cast<uint32_t>(g_bp.deferred_hits.size()),
                                      std::memory_order_release);
    }
    for (const auto& h : wounds) {
        uint32_t cur_key = 0;
        if (!seh_read_actor_key(h.target_actor, g_bp.actor_offs.off_ak, cur_key) ||
            cur_key != h.target_key) {
            continue;
        }
        if (!h.flinch) {
            enqueue_combat_blood_events(h.target_actor, h.target_key, false, h.is_heavy);
        } else if (g_bp.hit_flinch_enabled.load(std::memory_order_acquire)) {
            queue_hit_flinch(h.target_actor, h.target_key, h.dir_x, h.dir_z);
        }
    }
}

bool should_suppress_combat_fx(int32_t mode, std::uintptr_t* actor_ctx) noexcept {
    if (mode <= 0 || !actor_ctx) return false;
    std::uintptr_t actor = 0;
    if (!seh_read_ptr(reinterpret_cast<std::uintptr_t>(actor_ctx), actor) || !is_canon_ptr(actor)) {
        return false;
    }
    if (seh_actor_in_cutscene(g_bp.cutscene, actor)) return false;
    const uint64_t now = steady_ms_now();
    const uint64_t last_death = g_bp.last_npc_death_ms.load(std::memory_order_acquire);
    const bool recent_kill = (last_death != 0ULL && now >= last_death && (now - last_death) <= 800ULL) ||
                             combat_anim_runtime::is_recent_lethal_activity(1000ULL);
    if (mode == 1) {
        return recent_kill;
    }
    const bool in_battle = seh_actor_in_battle(g_bp.fn_is_in_battle, actor);
    const bool near_kill = (last_death != 0ULL && now >= last_death && (now - last_death) <= 1000ULL) ||
                           combat_anim_runtime::is_recent_lethal_activity(1500ULL);
    if (in_battle || near_kill) return true;
    if (combat_anim_runtime::is_recent_combat_activity(3500ULL)) return true;
    return combat_anim_runtime::is_actor_in_attack_action(actor);
}

uint32_t* __fastcall detour_fe_timescale(std::uintptr_t self, uint32_t* out_err,
                                         std::uintptr_t event_wrap, std::uintptr_t ctx,
                                         std::uintptr_t* actor_ctx) {
    const int32_t mode = g_bp.suppress_kill_slowmo.load(std::memory_order_acquire);
    if (should_suppress_combat_fx(mode, actor_ctx)) {
        (void)seh_write_u32(reinterpret_cast<std::uintptr_t>(out_err), 0u);
        g_bp.slowmo_suppressed.fetch_add(1u, std::memory_order_relaxed);
        return out_err;
    }
    const auto orig = g_bp.hook_fe_timescale.original();
    return orig ? orig(self, out_err, event_wrap, ctx, actor_ctx) : out_err;
}

uint32_t* __fastcall detour_fe_cam_anim(std::uintptr_t self, uint32_t* out_err,
                                        std::uintptr_t event_wrap, std::uintptr_t ctx,
                                        std::uintptr_t* actor_ctx) {
    const int32_t mode = g_bp.suppress_finisher_camera.load(std::memory_order_acquire);
    if (should_suppress_combat_fx(mode, actor_ctx)) {
        (void)seh_write_u32(reinterpret_cast<std::uintptr_t>(out_err), 0u);
        g_bp.camera_cuts_suppressed.fetch_add(1u, std::memory_order_relaxed);
        return out_err;
    }
    const auto orig = g_bp.hook_fe_cam_anim.original();
    return orig ? orig(self, out_err, event_wrap, ctx, actor_ctx) : out_err;
}

uint32_t* __fastcall detour_fe_cam_gameplay(std::uintptr_t self, uint32_t* out_err,
                                            std::uintptr_t event_wrap, std::uintptr_t ctx,
                                            std::uintptr_t* actor_ctx) {
    const int32_t mode = g_bp.suppress_finisher_camera.load(std::memory_order_acquire);
    if (should_suppress_combat_fx(mode, actor_ctx)) {
        (void)seh_write_u32(reinterpret_cast<std::uintptr_t>(out_err), 0u);
        g_bp.camera_cuts_suppressed.fetch_add(1u, std::memory_order_relaxed);
        return out_err;
    }
    const auto orig = g_bp.hook_fe_cam_gameplay.original();
    return orig ? orig(self, out_err, event_wrap, ctx, actor_ctx) : out_err;
}

bool ensure_target_result_hook(std::string& error);

bool ensure_fx_suppress_hooks(std::string& error) {
    {
        std::string ignored;
        (void)ensure_notify_dead_hook(ignored);
        (void)ensure_hp_delta_hook(ignored);
        (void)ensure_target_result_hook(ignored);
    }
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    resolve_extra_addrs_locked();
    if (g_bp.fx_suppress_ready) return true;
    if (g_bp.fx_suppress_attempted) {
        error = g_bp.fx_suppress_err;
        return false;
    }
    g_bp.fx_suppress_attempted = true;
    bool any_ok = false;
    std::string e1, e2, e3;
    if (cdal_build_supports(cdal::ids::ClientFrameEventTimeScale::Slot1, 0)) {
        const auto target = resolve_jmp_stub(cdal_address(cdal::ids::ClientFrameEventTimeScale::Slot1));
        if (target && g_bp.hook_fe_timescale.install_at(target, &detour_fe_timescale,
                                                        {"BSX.Lua.Physics.TimeScale", 0}, &e1)) {
            any_ok = true;
        }
    }
    if (cdal_build_supports(cdal::ids::ClientFrameEventCameraAnimationEffect::Slot1, 0)) {
        if (g_bp.hook_fe_cam_anim.install(cdal::ids::ClientFrameEventCameraAnimationEffect::Slot1,
                                          &detour_fe_cam_anim,
                                          {"BSX.Lua.Physics.CamAnim", 0}, &e2)) {
            any_ok = true;
        }
    }
    if (cdal_build_supports(cdal::ids::ClientFrameEventGamePlayCameraEffect::Slot1, 0)) {
        const auto target = resolve_jmp_stub(cdal_address(cdal::ids::ClientFrameEventGamePlayCameraEffect::Slot1));
        if (target && g_bp.hook_fe_cam_gameplay.install_at(target, &detour_fe_cam_gameplay,
                                                           {"BSX.Lua.Physics.CamGameplay", 0}, &e3)) {
            any_ok = true;
        }
    }
    if (!any_ok) {
        g_bp.fx_suppress_err = !e1.empty() ? e1 : (!e2.empty() ? e2 : (!e3.empty() ? e3 :
            "combat FX suppression CDAL IDs unavailable on this build"));
        error = g_bp.fx_suppress_err;
        return false;
    }
    g_bp.fx_suppress_ready = true;
    return true;
}

void __fastcall detour_build_specs(std::uintptr_t dataset, std::uintptr_t preset_data,
                                   std::uintptr_t state_mgr, uint8_t arg3, uint8_t arg4,
                                   std::uintptr_t out_spec) {
    if (is_canon_ptr(dataset)) {
        g_bp.cached_preset_dataset.store(dataset, std::memory_order_release);
    }
    if (!is_canon_ptr(preset_data)) {
        return;
    }
    int32_t target_hknp_slot = t_override_pa_state;
    if (g_bp.pending_state_override_count.load(std::memory_order_relaxed) != 0u) {
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(g_bp.state_override_mutex);
        auto it = g_bp.pending_state_overrides.begin();
        while (it != g_bp.pending_state_overrides.end()) {
            if ((now - it->created_at) > std::chrono::seconds(5)) {
                it = g_bp.pending_state_overrides.erase(it);
            } else if ((it->state_mgr != 0u && it->state_mgr == state_mgr) ||
                       (t_override_ctrl != 0u && it->ctrl == t_override_ctrl)) {
                if (target_hknp_slot < 0) target_hknp_slot = it->target_pa_state;
                it = g_bp.pending_state_overrides.erase(it);
                break;
            } else {
                ++it;
            }
        }
        g_bp.pending_state_override_count.store(static_cast<uint32_t>(g_bp.pending_state_overrides.size()),
                                                std::memory_order_release);
    }

    const auto orig = g_bp.hook_build_specs.original();
    if (!orig) return;

    if (is_populated_hknp_slot(target_hknp_slot)) {
        std::lock_guard<std::mutex> slk(g_bp.build_specs_swap_mutex);
        if (seh_build_specs_swap_and_call(orig, dataset, preset_data, state_mgr, arg3, arg4,
                                          out_spec, target_hknp_slot)) {
            return;
        }
    }
    orig(dataset, preset_data, state_mgr, arg3, arg4, out_spec);
}

bool ensure_build_specs_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_extra_addrs_locked();
    if (g_bp.build_specs_ready) return true;
    if (g_bp.build_specs_attempted) {
        error = g_bp.build_specs_err;
        return false;
    }
    g_bp.build_specs_attempted = true;
    if (!cdal_build_supports(cdal::ids::RagdollPresetDataSet::BuildStateSpecs, 0)) {
        g_bp.build_specs_err = "RagdollPresetDataSet::BuildStateSpecs unavailable on this build";
        error = g_bp.build_specs_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_build_specs.install(cdal::ids::RagdollPresetDataSet::BuildStateSpecs,
                                       &detour_build_specs,
                                       {"BSX.Lua.Physics.BuildStateSpecs", 0}, &h_err)) {
        g_bp.build_specs_err = h_err.empty() ? "failed hooking BuildStateSpecs" : h_err;
        error = g_bp.build_specs_err;
        return false;
    }
    g_bp.build_specs_ready = true;
    return true;
}

void __fastcall detour_handle_target_result(std::uintptr_t attack_comp, std::uintptr_t decoded_result) {
    const auto orig = g_bp.hook_target_result.original();
    const bool no_kill = g_bp.no_kill_animations.load(std::memory_order_acquire);
    const int32_t red_mode = g_bp.reduce_hit_reactions.load(std::memory_order_acquire);

    std::uintptr_t target_actor = 0;
    uint32_t target_key = 0;
    uint32_t pkey = 0;
    bool have_target = false;
    std::uintptr_t comps = 0, status_comp = 0;
    bool dead = false, fatal = false;
    bool in_catch = false, falling = false, mounted = false, is_boss = false;

    if (seh_read_actor_from_comp(attack_comp, target_actor) &&
        seh_read_actor_key(target_actor, g_bp.actor_offs.off_ak, target_key)) {
        pkey = current_player_key();
        if (pkey != 0u && target_key != 0u && target_key != pkey &&
            seh_read_any_actor_comps(target_actor, g_bp.actor_offs.off_comp, comps) &&
            seh_is_actor_dead_or_fatal(comps, g_bp.actor_offs.off_dead_flag, dead, fatal)) {
            have_target = true;
            in_catch = seh_is_actor_in_catch(comps);
            falling = seh_is_actor_falling(comps);
            mounted = seh_actor_mounted(target_actor, g_bp.actor_offs.off_comp);
            is_boss = seh_read_ptr(comps + 0x20u, status_comp) &&
                      seh_is_actor_boss(status_comp, g_bp.addr_char_static_table, g_bp.fn_char_static_lookup);
        }
    }

    uint32_t attacker_key = 0;
    uint32_t raw_flags = 0;
    uint32_t hit_enum = 0;
    uint8_t hit_bits = 0;
    const bool have_decoded = have_target && is_canon_ptr(decoded_result) &&
        seh_read_decoded_hit_info(decoded_result, attacker_key, raw_flags, hit_enum, hit_bits);
    // PF-105: SendAttackTargetAck (0x02CA67A0) transmits TargetResult packets even for rejected
    // overlaps (hit_enum 0..4, +0x1C bit 0 == 0, 0 HP lost). Only mask reactions, record combat
    // activity, spawn blood, or queue flinches/trips on confirmed hits.
    const bool hit_confirmed = have_decoded &&
                               ((hit_bits & 1u) != 0u) &&
                               (hit_enum >= 5u) &&
                               ((raw_flags & 0x01u) != 0u) &&
                               (attacker_key != 0u) &&
                               (attacker_key != target_key);

    uint32_t saved_flags = 0;
    uint8_t saved_push = 0;
    bool masked_result = false;
    bool counted_kill_mask = false;
    bool hp_zero = false;
    if (hit_confirmed && !dead && !fatal && is_canon_ptr(status_comp)) {
        int64_t cur_hp = 1;
        if (seh_read_actor_cur_hp(status_comp, g_bp.actor_offs, g_bp.fn_get_stat_entry, cur_hp) &&
            cur_hp <= 0) {
            hp_zero = true;
        }
    }
    const bool lethal = dead || fatal || hp_zero || is_dead_ragdoll_locked_actor_key(target_key) ||
                        is_recent_server_death(target_key);
    if (hit_confirmed) {
        combat_anim_runtime::record_combat_activity(lethal);
    }
    const bool want_heavy = g_bp.heavy_hit_trips.load(std::memory_order_acquire);
    const bool want_flinch = g_bp.hit_flinch_enabled.load(std::memory_order_acquire);
    if (hit_confirmed) {
        if (no_kill && lethal) {
            (void)seh_mask_decoded_result(decoded_result, 0x10u | 0x02u | 0x04u | 0x20u,
                                          saved_flags, saved_push, masked_result);
            counted_kill_mask = masked_result;
            raw_flags = saved_flags;
        } else if (red_mode > 0 && !lethal && !in_catch && !falling && !mounted && !is_boss) {
            const uint32_t bits = (red_mode >= 2)
                ? (0x10u | 0x02u | 0x04u | 0x20u)
                : (0x02u | 0x04u);
            (void)seh_mask_decoded_result(decoded_result, bits, saved_flags, saved_push, masked_result);
            raw_flags = saved_flags;
        }
    }

    if (orig) orig(attack_comp, decoded_result);

    if (masked_result) {
        seh_restore_decoded_result(decoded_result, saved_flags, saved_push);
        if (counted_kill_mask) {
            g_bp.kill_anims_blocked.fetch_add(1u, std::memory_order_relaxed);
        } else {
            g_bp.hit_reactions_reduced.fetch_add(1u, std::memory_order_relaxed);
        }
    }

    // Petting a dog is a confirmed hit too: the game's petting animations fire the same AttackCatch
    // event as a grab. Blood and flinches need lost health. Without the health hook on this build,
    // every confirmed hit still counts.
    const uint64_t hit_ms = steady_ms_now();
    const bool wounded = lethal || !g_bp.health_loss_observed.load(std::memory_order_acquire) ||
        (hit_confirmed && detail::judge_hit(last_health_loss_ms(target_key), hit_ms, hit_ms) ==
                              detail::HitVerdict::wound);
    if (hit_confirmed &&
        (g_bp.spawn_hit_blood_pools.load(std::memory_order_acquire) ||
         g_bp.arterial_spray_bursts.load(std::memory_order_acquire) ||
         g_bp.player_attacker_spatter.load(std::memory_order_acquire) ||
         g_bp.bloody_footprints.load(std::memory_order_acquire))) {
        const bool is_heavy_hit = lethal || ((raw_flags & (0x04u | 0x10u)) != 0u);
        if (wounded) {
            enqueue_combat_blood_events(target_actor, target_key, lethal, is_heavy_hit);
        } else {
            DeferredHit hit{};
            hit.target_actor = target_actor;
            hit.target_key = target_key;
            hit.is_heavy = is_heavy_hit;
            hit.hit_ms = hit_ms;
            defer_hit(hit);
        }
    }

    if (!want_heavy && !want_flinch) return;

    // PF-105: Only queue player-driven heavy trips and hit flinches for confirmed hits landed by
    // Kliff (attacker_key == pkey) onto this exact target_key so knock direction (tpos - ppos) is
    // exact and unhit/ambient bystanders never flinch.
    if (!hit_confirmed || attacker_key != pkey || lethal || in_catch || falling || mounted ||
        !status_comp || is_boss) {
        return;
    }

    // Compute horizontal push vector away from player (or attacker) if transforms resolve.
    float dir_x = 0.0f, dir_z = 1.0f;
    std::uintptr_t pactor = 0, pcomps = 0;
    uint32_t pk = 0;
    double ppos[3]{}, tpos[3]{};
    bool pyok = false, tyok = false;
    double pyaw = 0.0, tyaw = 0.0;
    if (seh_read_controlled_actor(g_bp.actor_offs, pactor, pk, pcomps) &&
        seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, pactor, ppos, pyok, pyaw) &&
        seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, target_actor, tpos, tyok, tyaw)) {
        const double dx = tpos[0] - ppos[0];
        const double dz = tpos[2] - ppos[2];
        const double len = std::sqrt(dx * dx + dz * dz);
        if (len > 1e-4) {
            dir_x = static_cast<float>(dx / len);
            dir_z = static_cast<float>(dz / len);
        }
    }

    if (want_heavy) {
        const int64_t dmg = consume_recent_damage(target_key, 1000ULL);
        const float min_dmg = std::clamp(g_bp.heavy_hit_min_damage.load(std::memory_order_acquire), 1.0f, 100000.0f);
        if (static_cast<float>(dmg) >= min_dmg &&
            random_chance_hit(g_bp.heavy_hit_chance.load(std::memory_order_acquire)) &&
            check_and_arm_cooldown(g_bp.heavy_trip_cooldowns, g_bp.heavy_trip_cooldown_cursor,
                                   target_key, g_bp.heavy_hit_cooldown.load(std::memory_order_acquire))) {
            const float imp = std::clamp(g_bp.heavy_hit_impulse.load(std::memory_order_acquire), 0.0f, 30.0f);
            PendingFallJob job{};
            job.req.actor_key = target_key;
            job.req.client_actor = target_actor;
            job.req.ix = dir_x * imp;
            job.req.iy = 0.15f * imp;
            job.req.iz = dir_z * imp;
            job.req.cliff_fall = true;
            job.created_at = std::chrono::steady_clock::now();
            std::lock_guard<std::mutex> flk(g_bp.fall_queue_mutex);
            if (g_bp.pending_falls.size() < 16u) {
                g_bp.pending_falls.push_back(job);
                g_bp.pending_fall_count.store(static_cast<uint32_t>(g_bp.pending_falls.size()),
                                              std::memory_order_release);
            }
            return;
        }
        if (dmg == 0) {
            record_recent_hit_target(target_key, target_actor, dir_x, dir_z);
        }
    }

    if (want_flinch) {
        if (wounded) {
            queue_hit_flinch(target_actor, target_key, dir_x, dir_z);
        } else {
            DeferredHit hit{};
            hit.target_actor = target_actor;
            hit.target_key = target_key;
            hit.flinch = true;
            hit.dir_x = dir_x;
            hit.dir_z = dir_z;
            hit.hit_ms = hit_ms;
            defer_hit(hit);
        }
    }
}

bool ensure_target_result_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    resolve_extra_addrs_locked();
    if (g_bp.hit_flinch_ready) return true;
    if (g_bp.hit_flinch_attempted) {
        error = g_bp.hit_flinch_err;
        return false;
    }
    g_bp.hit_flinch_attempted = true;
    if (!cdal_build_supports(cdal::ids::ClientAttackActorComponent::HandleTargetResult, 0)) {
        g_bp.hit_flinch_err = "ClientAttackActorComponent::HandleTargetResult unavailable on this build";
        error = g_bp.hit_flinch_err;
        return false;
    }
    std::string h_err;
    if (!g_bp.hook_target_result.install(cdal::ids::ClientAttackActorComponent::HandleTargetResult,
                                          &detour_handle_target_result,
                                          {"BSX.Lua.Physics.TargetResult", 0}, &h_err)) {
        g_bp.hit_flinch_err = h_err.empty() ? "failed hooking HandleTargetResult" : h_err;
        error = g_bp.hit_flinch_err;
        return false;
    }
    g_bp.hit_flinch_ready = true;
    return true;
}

bool ensure_living_fall_ready(std::string& error) {
    {
        std::string ignored;
        (void)ensure_ragdoll_trigger_ready(ignored);
        (void)ensure_physics_world_ready(ignored);
    }
    SrwExclusiveGuard init_lk(g_bp.init_lock);
    resolve_actor_offsets();
    resolve_extra_addrs_locked();
    if (!g_bp.actor_offs.valid) {
        error = "actor offsets unavailable for living fall on this build";
        return false;
    }
    if (!g_bp.fn_server_process_fall && !g_bp.fn_server_request_fall && !g_bp.fn_client_request_fall) {
        error = "TransformSync RequestFall/ProcessFall CDAL IDs unavailable on this build";
        return false;
    }
    return true;
}

// --- Native BloodVfxPool, 3D Surface Raycast, Player Spatter & Corpse Bleed ---
uint32_t blood_rng_u32() noexcept {
    uint32_t x = g_bp.blood_rng_state;
    if (x == 0u) x = 0x5A17B00Du;
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    g_bp.blood_rng_state = x;
    return x;
}

float blood_rng_range(float lo, float hi) noexcept {
    const float u = static_cast<float>(blood_rng_u32() & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    return lo + (hi - lo) * u;
}

void resolve_blood_vfx_addrs_locked() noexcept {
    if (g_bp.blood_vfx_addrs_resolved) return;
    g_bp.blood_vfx_addrs_resolved = true;
    auto check_addr = [](uint32_t id, std::uintptr_t& out) {
        if (cdal_build_supports(id, 0)) out = cdal_address(id);
    };
    check_addr(cdal::ids::Unclassified::WhiteCrowCompanionFunctionA, g_bp.addr_vfx_spawn);
    check_addr(cdal::ids::Unclassified::ReflectObjectDerivedDefaultConstructorA, g_bp.addr_vfx_init_param);
    check_addr(cdal::ids::pa::StringVectorReflectPropertyBind::Slot65_Callee, g_bp.addr_vfx_assign_path);
    check_addr(cdal::ids::Unclassified::SpouseOverhaulSiteC, g_bp.addr_vfx_destroy_desc);
    check_addr(cdal::ids::Unclassified::EffectDisplayParamsConstruct, g_bp.addr_vfx_construct_desc);
    check_addr(cdal::ids::Unclassified::SceneObject_SetLocalTransform_NativeBody, g_bp.addr_vfx_set_local_xf);
    check_addr(cdal::ids::PhysicsQuery::CollectHitsByMode, g_bp.addr_collect_hits_5916);
    g_bp.layer_static_surface = physics_ray::layer_number(cdal::ids::PhysicsLayer::QueryTerrainIgnoreSmallObject);
    g_bp.layer_landscape = physics_ray::layer_number(cdal::ids::PhysicsLayer::QueryLandscapeCategory);
    (void)vfx_runtime::resolve_effect_spawn_desc_layout(
        g_bp.addr_vfx_destroy_desc, g_bp.addr_vfx_construct_desc, g_bp.vfx_desc_layout);
}

bool ensure_blood_combat_triggers(std::string& error) {
    if (!ensure_blood_hooks(error)) return false;
    {
        SrwExclusiveGuard init_lk(g_bp.init_lock);
        resolve_blood_vfx_addrs_locked();
        resolve_physics_world_addrs_locked();
    }
    vfx_runtime::ensure_hooks_installed();
    std::string ignored;
    (void)ensure_hp_delta_hook(ignored);
    (void)ensure_target_result_hook(ignored);
    (void)ensure_notify_dead_hook(ignored);
    return true;
}

std::uintptr_t seh_resolve_blood_scene_obj(void* ref0) noexcept {
    const auto ref = reinterpret_cast<std::uintptr_t>(ref0);
    if (!is_canon_ptr(ref)) return 0;
    __try {
        const auto ctrl = *reinterpret_cast<const std::uintptr_t*>(ref + 8u);
        if (!is_canon_ptr(ctrl) || ctrl < 0x28u) return 0;
        const uint8_t dead = *reinterpret_cast<const uint8_t*>(ctrl + 0x15u);
        if (dead != 0u) return 0;
        return ctrl - 0x28u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool seh_is_blood_effect_prepared(std::uintptr_t comp) noexcept {
    if (!is_canon_ptr(comp)) return false;
    __try {
        return *reinterpret_cast<const uint8_t*>(comp + 0x5Cu) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_set_blood_effect_inheritance(std::uintptr_t comp, uint8_t mask) noexcept {
    if (!is_canon_ptr(comp)) return false;
    __try {
        const auto inst = *reinterpret_cast<const std::uintptr_t*>(comp + 0x250u);
        if (!is_canon_ptr(inst)) return false;
        if (*reinterpret_cast<const uint32_t*>(inst) == 0xFEFEFEFEu) return false;
        if (*reinterpret_cast<const std::uintptr_t*>(inst + 0x28u) != comp) return false;
        volatile char* flags = reinterpret_cast<volatile char*>(inst + 0x20u);
        _InterlockedOr8(flags, static_cast<char>(mask & 0x03u));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_blood_vfx_init_param(std::uintptr_t fn_addr, void* param_obj) noexcept {
    if (!fn_addr || !param_obj) return false;
    __try {
        using Fn = void (*)(void*);
        reinterpret_cast<Fn>(fn_addr)(param_obj);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_blood_vfx_assign_path(std::uintptr_t fn_addr, void* prop_slot, const char* path) noexcept {
    if (!fn_addr || !prop_slot || !path) return false;
    __try {
        using Fn = void (*)(void*, const char*);
        reinterpret_cast<Fn>(fn_addr)(prop_slot, path);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_blood_vfx_destroy_desc(std::uintptr_t fn_addr, void* desc) noexcept {
    if (!fn_addr || !desc) return false;
    __try {
        using Fn = void (*)(void*);
        reinterpret_cast<Fn>(fn_addr)(desc);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_blood_vfx_spawn(std::uintptr_t fn_addr, void* effect_comp, void* desc,
                         BloodEffectHandle24& out_h, uint8_t& out_ok) noexcept {
    out_ok = 0;
    if (!fn_addr || !effect_comp || !desc) return false;
    __try {
        using Fn = uint8_t (*)(void*, void*, void*);
        out_ok = reinterpret_cast<Fn>(fn_addr)(effect_comp, desc, &out_h);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ok = 0;
        return false;
    }
}

bool seh_blood_vfx_set_local_xf(std::uintptr_t fn_addr, void* scene_obj,
                                const vfx_runtime::detail::Transform44Pod* xf) noexcept {
    if (!fn_addr || !scene_obj || !xf) return false;
    __try {
        using Fn = void (*)(void*, const void*, uint8_t, uint8_t);
        reinterpret_cast<Fn>(fn_addr)(scene_obj, xf, 0, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_blood_vfx_destroy_scene_obj(std::uintptr_t scene, std::uintptr_t scene_obj, float fade_sec) noexcept {
    if (!is_canon_ptr(scene) || !is_canon_ptr(scene_obj)) return false;
    __try {
        const auto inner = *reinterpret_cast<const std::uintptr_t*>(scene + 0x30u);
        if (!is_canon_ptr(inner)) return false;
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(inner);
        if (!is_canon_ptr(vt)) return false;
        const auto fn_addr = *reinterpret_cast<const std::uintptr_t*>(vt + 0xA0u);
        if (!is_canon_ptr(fn_addr)) return false;
        using DestroyFn = void (*)(void*, void*, uint8_t, uint8_t, uint8_t, float);
        reinterpret_cast<DestroyFn>(fn_addr)(
            reinterpret_cast<void*>(inner), reinterpret_cast<void*>(scene_obj), 1, 1, 0, fade_sec);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void release_blood_handle_refs(const BloodEffectHandle24& h) noexcept {
    if (!h.ref0 && !h.ref2) return;
    if (!g_bp.addr_vfx_init_param || !g_bp.addr_vfx_destroy_desc || !g_bp.vfx_desc_layout.valid) return;
    alignas(16) uint8_t desc[vfx_runtime::detail::kEffectSpawnDescBufSize]{};
    if (!seh_blood_vfx_init_param(g_bp.addr_vfx_init_param, desc + 0x88u)) return;
    *reinterpret_cast<void**>(desc + g_bp.vfx_desc_layout.off_target_weak_ref) = h.ref0;
    *reinterpret_cast<void**>(desc + 0x80u) = h.ref2;
    (void)seh_blood_vfx_destroy_desc(g_bp.addr_vfx_destroy_desc, desc);
}

void destroy_blood_vfx_entry(const SpawnedBloodVfxEntry& e, bool destroy_native) noexcept {
    if (e.comp_ptr) {
        unregister_blood_vfx_comp_tag(e.comp_ptr);
    }
    if (destroy_native && e.handle.ref0) {
        const std::uintptr_t scene = vfx_runtime::last_scene_ptr();
        const std::uintptr_t scene_obj = seh_resolve_blood_scene_obj(e.handle.ref0);
        if (scene && scene_obj) {
            (void)seh_blood_vfx_destroy_scene_obj(scene, scene_obj, 0.0f);
        }
    }
    if (destroy_native) {
        release_blood_handle_refs(e.handle);
    }
}

struct BloodRaycastHit {
    bool hit = false;
    bool hit_actor = false;
    float hx = 0.0f, hy = 0.0f, hz = 0.0f;
    float nx = 0.0f, ny = 1.0f, nz = 0.0f;
    float distance = 0.0f;
};

struct BloodHitRecordArray {
    uint8_t* data = nullptr;
    uint32_t count = 0;
    uint32_t capacity = 0;
    uint64_t alloc_ctx = 0;
};

bool seh_blood_raycast_once(const ActorOffsets& offs, std::uintptr_t collect_hits_addr,
                            float x1, float y1, float z1,
                            float x2, float y2, float z2,
                            uint32_t query_layer,
                            BloodRaycastHit& out) noexcept {
    out = BloodRaycastHit{};
    if (!offs.world_g || !collect_hits_addr) return false;
    __try {
        const auto world = *reinterpret_cast<const std::uintptr_t*>(offs.world_g);
        if (!is_canon_ptr(world)) return false;
        const auto phys_mgr = *reinterpret_cast<const std::uintptr_t*>(world + 0xD8u);
        if (!is_canon_ptr(phys_mgr)) return false;
        const auto phys_ctx = *reinterpret_cast<const std::uintptr_t*>(phys_mgr + 0x10u);
        if (!is_canon_ptr(phys_ctx)) return false;

        alignas(16) uint8_t desc[0x44]{};
        desc[0x00u] = 0u;
        desc[0x01u] = 0u;
        desc[0x02u] = 1u;
        *reinterpret_cast<uint32_t*>(desc + 0x08u) = query_layer;
        *reinterpret_cast<float*>(desc + 0x28u) = x1;
        *reinterpret_cast<float*>(desc + 0x2Cu) = y1;
        *reinterpret_cast<float*>(desc + 0x30u) = z1;
        *reinterpret_cast<float*>(desc + 0x34u) = x2;
        *reinterpret_cast<float*>(desc + 0x38u) = y2;
        *reinterpret_cast<float*>(desc + 0x3Cu) = z2;

        alignas(16) uint8_t hit_buf[0x58]{};
        *reinterpret_cast<float*>(hit_buf + 0x00u) = 1.0f;
        BloodHitRecordArray arr{hit_buf, 0u, 1u, 0ull};
        void* handle[2]{&arr, nullptr};

        const auto fn = reinterpret_cast<CollectHitsByModeFn>(collect_hits_addr);
        const uint8_t any_hit = fn(reinterpret_cast<void*>(phys_ctx), desc, 0u, handle);
        if (!any_hit || arr.count == 0u || !arr.data) return true;

        const uint8_t* hp = arr.data;
        const float dist = *reinterpret_cast<const float*>(hp + 0x04u);
        const float hx = *reinterpret_cast<const float*>(hp + 0x08u);
        const float hy = *reinterpret_cast<const float*>(hp + 0x0Cu);
        const float hz = *reinterpret_cast<const float*>(hp + 0x10u);
        const float nx = *reinterpret_cast<const float*>(hp + 0x24u);
        const float ny = *reinterpret_cast<const float*>(hp + 0x28u);
        const float nz = *reinterpret_cast<const float*>(hp + 0x2Cu);
        if (!std::isfinite(dist) || !std::isfinite(hx) || !std::isfinite(hy) || !std::isfinite(hz) ||
            !std::isfinite(nx) || !std::isfinite(ny) || !std::isfinite(nz)) {
            return false;
        }
        out.hit = true;
        out.hx = hx;
        out.hy = hy;
        out.hz = hz;
        out.nx = nx;
        out.ny = ny;
        out.nz = nz;
        out.distance = dist;

        const auto p50 = *reinterpret_cast<const std::uintptr_t*>(hp + 0x50u);
        if (is_canon_ptr(p50)) {
            const auto p20 = *reinterpret_cast<const std::uintptr_t*>(p50 + 0x20u);
            if (is_canon_ptr(p20)) {
                const auto p08 = *reinterpret_cast<const std::uintptr_t*>(p20 + 0x08u);
                if (is_canon_ptr(p08) && p08 >= 0x28u) {
                    const auto cand = p08 - 0x28u;
                    const auto vt = *reinterpret_cast<const std::uintptr_t*>(cand);
                    if (vt != 0u && (vt == offs.vt_cn || vt == offs.vt_cc)) {
                        out.hit_actor = true;
                    }
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = BloodRaycastHit{};
        return false;
    }
}

bool blood_raycast_layer_static(float x1, float y1, float z1,
                                float x2, float y2, float z2,
                                uint32_t query_layer,
                                BloodRaycastHit& out) noexcept {
    out = BloodRaycastHit{};
    if (!query_layer || !g_bp.addr_collect_hits_5916 || !g_bp.actor_offs.world_g) return false;
    const float dx = x2 - x1;
    const float dy = y2 - y1;
    const float dz = z2 - z1;
    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!std::isfinite(len) || len <= 1e-3f) return false;
    const float ux = dx / len;
    const float uy = dy / len;
    const float uz = dz / len;

    float sx = x1, sy = y1, sz = z1;
    for (int step = 0; step < 4; ++step) {
        BloodRaycastHit h{};
        if (!seh_blood_raycast_once(g_bp.actor_offs, g_bp.addr_collect_hits_5916,
                                    sx, sy, sz, x2, y2, z2, query_layer, h) || !h.hit) {
            return false;
        }
        if (!h.hit_actor) {
            out = h;
            return true;
        }
        // Step 8 cm past actor capsule/ragdoll hit to find the real floor/wall behind it.
        sx = h.hx + ux * 0.08f;
        sy = h.hy + uy * 0.08f;
        sz = h.hz + uz * 0.08f;
        const float rem = (x2 - sx) * ux + (y2 - sy) * uy + (z2 - sz) * uz;
        if (rem <= 0.05f) break;
    }
    return false;
}

bool blood_raycast_static_surface(float x1, float y1, float z1,
                                  float x2, float y2, float z2,
                                  BloodRaycastHit& out,
                                  bool or_landscape) noexcept {
    // Query_TerrainIgnoreSmallObject hits HeightFieldLandscape, Landscape, static props and platforms, and leaves out
    // RagdollDynamicDead, characters and small clutter.
    if (blood_raycast_layer_static(x1, y1, z1, x2, y2, z2, g_bp.layer_static_surface, out)) return true;
    return or_landscape && blood_raycast_layer_static(x1, y1, z1, x2, y2, z2, g_bp.layer_landscape, out);
}

// Orient decal box local +Y (0, 1, 0) to surface normal (nx, ny, nz), aligning local +Z
// with projected tangent (or yaw around the normal).
void make_decal_surface_quat(float nx, float ny, float nz,
                             bool has_tangent, float tx, float ty, float tz,
                             float yaw_rad,
                             float& qx, float& qy, float& qz, float& qw) noexcept {
    float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
    float yx = 0.0f, yy = 1.0f, yz = 0.0f;
    if (std::isfinite(nlen) && nlen > 1e-4f) {
        yx = nx / nlen;
        yy = ny / nlen;
        yz = nz / nlen;
    }

    float zx = 0.0f, zy = 0.0f, zz = 1.0f;
    if (has_tangent) {
        const float dot = tx * yx + ty * yy + tz * yz;
        zx = tx - dot * yx;
        zy = ty - dot * yy;
        zz = tz - dot * yz;
    }
    float zlen = std::sqrt(zx * zx + zy * zy + zz * zz);
    if (!std::isfinite(zlen) || zlen < 1e-3f) {
        // Pick reference vector least parallel to Y.
        const float rx = (std::fabs(yy) < 0.9f) ? 0.0f : 1.0f;
        const float ry = (std::fabs(yy) < 0.9f) ? 1.0f : 0.0f;
        const float rz = 0.0f;
        // X = normalize(cross(ref, Y))
        float xx = ry * yz - rz * yy;
        float xy = rz * yx - rx * yz;
        float xz = rx * yy - ry * yx;
        const float xlen = std::sqrt(xx * xx + xy * xy + xz * xz);
        if (xlen > 1e-4f) {
            xx /= xlen; xy /= xlen; xz /= xlen;
        } else {
            xx = 1.0f; xy = 0.0f; xz = 0.0f;
        }
        // Z = cross(X, Y)
        zx = xy * yz - xz * yy;
        zy = xz * yx - xx * yz;
        zz = xx * yy - xy * yx;
        zlen = std::sqrt(zx * zx + zy * zy + zz * zz);
    }
    if (zlen > 1e-4f) {
        zx /= zlen; zy /= zlen; zz /= zlen;
    }
    // X = normalize(cross(Y, Z))
    float xx = yy * zz - yz * zy;
    float xy = yz * zx - yx * zz;
    float xz = yx * zy - yy * zx;
    const float xlen = std::sqrt(xx * xx + xy * xy + xz * xz);
    if (xlen > 1e-4f) {
        xx /= xlen; xy /= xlen; xz /= xlen;
    }
    // Apply yaw around Y in the tangent plane.
    if (std::fabs(yaw_rad) > 1e-4f) {
        const float c = std::cos(yaw_rad);
        const float s = std::sin(yaw_rad);
        const float nxx = xx * c - zx * s;
        const float nxy = xy * c - zy * s;
        const float nxz = xz * c - zz * s;
        const float nzx = xx * s + zx * c;
        const float nzy = xy * s + zy * c;
        const float nzz = xz * s + zz * c;
        xx = nxx; xy = nxy; xz = nxz;
        zx = nzx; zy = nzy; zz = nzz;
    }

    // Matrix columns are X=(m00,m10,m20), Y=(m01,m11,m21), Z=(m02,m12,m22).
    const float m00 = xx, m10 = xy, m20 = xz;
    const float m01 = yx, m11 = yy, m21 = yz;
    const float m02 = zx, m12 = zy, m22 = zz;
    const float tr = m00 + m11 + m22;
    if (tr > 0.0f) {
        const float s = std::sqrt(tr + 1.0f) * 2.0f;
        qw = 0.25f * s;
        qx = (m21 - m12) / s;
        qy = (m02 - m20) / s;
        qz = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        qw = (m21 - m12) / s;
        qx = 0.25f * s;
        qy = (m01 + m10) / s;
        qz = (m02 + m20) / s;
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        qw = (m02 - m20) / s;
        qx = (m01 + m10) / s;
        qy = 0.25f * s;
        qz = (m12 + m21) / s;
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        qw = (m10 - m01) / s;
        qx = (m02 + m20) / s;
        qy = (m12 + m21) / s;
        qz = 0.25f * s;
    }
    vfx_runtime::detail::normalize_quat(qx, qy, qz, qw);
}

// Fit the full slider within the 15..300 s spawned effect budget. Retain the original
// 45 s per step in the middle, compress only the tails, and keep the 60 s corpse minimum.
constexpr uint64_t spawned_blood_lifetime_ms(float scale, bool corpse = false) noexcept {
    const double s = std::clamp(static_cast<double>(scale), 0.1, 30.0);
    const double start = corpse ? 60000.0 : 15000.0;
    const double knee = corpse ? 2.0 : 1.0;
    const double ms = s < knee ? start + (s - 0.1) * (45000.0 * knee - start) / (knee - 0.1)
                    : s > 5.0 ? 225000.0 + (s - 5.0) * 3000.0
                    : s * 45000.0;
    return static_cast<uint64_t>(ms + 0.5);
}

static_assert(spawned_blood_lifetime_ms(0.1f) == 15000 && spawned_blood_lifetime_ms(1.0f) == 45000);
static_assert(spawned_blood_lifetime_ms(0.1f, true) == 60000 && spawned_blood_lifetime_ms(1.0f, true) > 60000);
static_assert(spawned_blood_lifetime_ms(7.0f) < spawned_blood_lifetime_ms(30.0f));
static_assert(spawned_blood_lifetime_ms(30.0f) == 300000);

bool spawn_native_blood_vfx_on_frame(const char* path,
                                     BloodVfxCompTag tag_in,
                                     float x, float y, float z,
                                     float qx, float qy, float qz, float qw,
                                     float sx, float sy, float sz,
                                     float target_sx, float target_sy, float target_sz,
                                     float grow_duration, bool is_pool,
                                     uint64_t lifetime_ms,
                                     std::uintptr_t follow_actor = 0,
                                     uint32_t follow_actor_key = 0,
                                     std::uintptr_t follow_ctrl = 0,
                                     uint64_t follow_ms = 0) noexcept {
    if (!path || !path[0]) return false;
    if (!g_bp.addr_vfx_spawn || !g_bp.addr_vfx_init_param ||
        !g_bp.addr_vfx_assign_path || !g_bp.addr_vfx_destroy_desc || !g_bp.vfx_desc_layout.valid) {
        return false;
    }
    std::uintptr_t pactor = 0, pcomps = 0;
    uint32_t pkey = 0;
    if (!seh_read_controlled_actor(g_bp.actor_offs, pactor, pkey, pcomps)) return false;
    std::uintptr_t effect_comp = 0;
    if (!seh_read_ptr(pcomps + 0x60u, effect_comp) || !is_canon_ptr(effect_comp)) return false;
    std::uintptr_t owner_actor = 0, owner_meta = 0;
    if (!seh_read_ptr(effect_comp + 0x08u, owner_actor) || !is_canon_ptr(owner_actor) ||
        !seh_read_ptr(owner_actor + 0x88u, owner_meta) || !is_canon_ptr(owner_meta)) {
        return false;
    }

    alignas(16) uint8_t desc[vfx_runtime::detail::kEffectSpawnDescBufSize]{};
    if (!seh_blood_vfx_init_param(g_bp.addr_vfx_init_param, desc + 0x88u)) return false;
    if (!seh_blood_vfx_assign_path(g_bp.addr_vfx_assign_path, desc + 0xB0u, path)) {
        (void)seh_blood_vfx_destroy_desc(g_bp.addr_vfx_destroy_desc, desc);
        return false;
    }

    *reinterpret_cast<uint32_t*>(desc + 0x38u) = 0x0000FF00u;
    *reinterpret_cast<uint32_t*>(desc + 0x3Cu) = 1u;
    *reinterpret_cast<uint32_t*>(desc + 0x40u) = 1u;
    *reinterpret_cast<float*>(desc + 0x60u) = 1.0f;
    *reinterpret_cast<float*>(desc + g_bp.vfx_desc_layout.off_tail_scale) = 1.0f;
    *reinterpret_cast<uint32_t*>(desc + g_bp.vfx_desc_layout.off_tail_flags) = 0x0100FF00u;
    *reinterpret_cast<uint32_t*>(desc + 0x24u) = 0u;
    desc[0x3Du] = 0u;
    desc[0x42u] = 1u;
    desc[0x43u] = 1u;
    *reinterpret_cast<float*>(desc + 0x48u) = x;
    *reinterpret_cast<float*>(desc + 0x4Cu) = y;
    *reinterpret_cast<float*>(desc + 0x50u) = z;
    desc[0x44u] = 1u;

    const vfx_runtime::detail::Transform44Pod xf =
        vfx_runtime::detail::make_transform44(x, y, z, qx, qy, qz, qw, sx, sy, sz);
    std::memcpy(desc + 0x54u, xf.quat, sizeof(xf.quat));

    BloodEffectHandle24 h{};
    uint8_t ok = 0;
    tag_in.lifetime_sec = static_cast<float>(lifetime_ms) * 0.001f;
    t_blood_vfx_spawn_tag = tag_in;
    const bool call_ok = seh_blood_vfx_spawn(
        g_bp.addr_vfx_spawn, reinterpret_cast<void*>(effect_comp), desc, h, ok);

    const std::uintptr_t comp = seh_resolve_blood_scene_obj(h.ref2);
    if (call_ok && ok != 0u && comp) {
        BloodVfxCompTag reg_tag = tag_in;
        reg_tag.comp = comp;
        register_blood_vfx_comp_tag(reg_tag);
    }
    // PF-105: Keep t_blood_vfx_spawn_tag live until register_blood_vfx_comp_tag publishes the
    // comp tag so synchronous and async emitter init callbacks never hit an untagged gap.
    t_blood_vfx_spawn_tag = BloodVfxCompTag{};
    (void)seh_blood_vfx_destroy_desc(g_bp.addr_vfx_destroy_desc, desc);

    const std::uintptr_t scene_obj = seh_resolve_blood_scene_obj(h.ref0);
    if (!call_ok || ok == 0u || !scene_obj) {
        if (comp) unregister_blood_vfx_comp_tag(comp);
        release_blood_handle_refs(h);
        return false;
    }
    if (g_bp.addr_vfx_set_local_xf) {
        (void)seh_blood_vfx_set_local_xf(g_bp.addr_vfx_set_local_xf,
                                         reinterpret_cast<void*>(scene_obj), &xf);
    }
    if (comp) {
        (void)seh_set_blood_effect_inheritance(comp, 0x03u);
    }

    const uint64_t now_ms = steady_ms_now();
    SpawnedBloodVfxEntry entry{};
    entry.handle = h;
    entry.comp_ptr = comp;
    entry.x = x;
    entry.y = y;
    entry.z = z;
    entry.qx = xf.quat[0];
    entry.qy = xf.quat[1];
    entry.qz = xf.quat[2];
    entry.qw = xf.quat[3];
    entry.start_sx = sx;
    entry.start_sz = sz;
    entry.cur_sx = sx;
    entry.cur_sy = sy;
    entry.cur_sz = sz;
    entry.target_sx = target_sx;
    entry.target_sy = target_sy;
    entry.target_sz = target_sz;
    entry.grow_elapsed = 0.0f;
    entry.grow_duration = grow_duration;
    entry.last_grow_ms = now_ms;
    entry.reapply_on_prepared = true;
    entry.is_pool = is_pool;
    entry.target_max_diam = tag_in.target_max_diam;
    entry.follow_actor = follow_actor;
    entry.follow_actor_key = follow_actor_key;
    entry.follow_ctrl = follow_ctrl;
    entry.follow_until_ms = (follow_actor_key != 0u && follow_ms > 0ULL) ? (now_ms + follow_ms) : 0ULL;
    entry.created_ms = now_ms;
    entry.expires_ms = now_ms + lifetime_ms;

    const std::size_t cap = static_cast<std::size_t>(
        std::clamp(g_bp.max_spawned_blood_pools.load(std::memory_order_acquire), 32, 256));
    std::vector<SpawnedBloodVfxEntry> evicted;
    {
        std::lock_guard<std::mutex> lk(g_bp.blood_vfx_mutex);
        while (g_bp.spawned_blood_pool.size() >= cap) {
            evicted.push_back(g_bp.spawned_blood_pool.front());
            g_bp.spawned_blood_pool.erase(g_bp.spawned_blood_pool.begin());
        }
        g_bp.spawned_blood_pool.push_back(entry);
        g_bp.spawned_blood_active.store(static_cast<uint32_t>(g_bp.spawned_blood_pool.size()),
                                        std::memory_order_release);
    }
    for (const auto& ev : evicted) {
        destroy_blood_vfx_entry(ev, true);
    }
    g_bp.spawned_blood_total.fetch_add(1u, std::memory_order_relaxed);
    return true;
}

void clear_all_spawned_blood_internal(bool destroy_native) noexcept {
    std::vector<SpawnedBloodVfxEntry> to_destroy;
    {
        std::lock_guard<std::mutex> lk(g_bp.blood_vfx_mutex);
        to_destroy.swap(g_bp.spawned_blood_pool);
        g_bp.pending_blood_spawns.clear();
        g_bp.pending_blood_spawn_count.store(0u, std::memory_order_release);
        g_bp.corpse_bleed_trackers.clear();
        g_bp.corpse_bleed_tracker_count.store(0u, std::memory_order_release);
        g_bp.footprint_steps_remaining = 0u;
        g_bp.footprint_total_steps = 0u;
        g_bp.footprint_next_stride = 0.64f;
        g_bp.footprint_has_last_pos = false;
        std::memset(g_bp.blood_target_cooldowns, 0, sizeof(g_bp.blood_target_cooldowns));
        g_bp.blood_target_cooldown_cursor = 0u;
        std::memset(g_bp.recent_blood_sites, 0, sizeof(g_bp.recent_blood_sites));
        g_bp.recent_blood_site_cursor = 0u;
        g_bp.clear_spawned_blood_requested.store(false, std::memory_order_release);
        g_bp.spawned_blood_active.store(0u, std::memory_order_release);
    }
    {
        std::lock_guard<std::mutex> tlk(g_bp.blood_vfx_tag_mutex);
        std::memset(g_bp.blood_vfx_comp_tags, 0, sizeof(g_bp.blood_vfx_comp_tags));
        g_bp.blood_vfx_comp_tag_cursor = 0u;
    }
    if (destroy_native) {
        for (const auto& e : to_destroy) {
            destroy_blood_vfx_entry(e, true);
        }
    }
}

struct SkinnedDecalTransform40 {
    float scale[3];
    float quat[4];
    float pos[3];
};
static_assert(sizeof(SkinnedDecalTransform40) == 40, "SkinnedDecalTransform40 size mismatch");

bool seh_inject_player_spatter_locked(AddSkinnedDecalFn fn_add,
                                      ActorLockAcquireFn fn_acq,
                                      ActorLockReleaseFn fn_rel,
                                      std::uintptr_t player_actor,
                                      std::uintptr_t effect_comp,
                                      uint32_t uid,
                                      const StaticImmortalPaString::Header* mi_hdr,
                                      const SkinnedDecalTransform40* xf,
                                      uint64_t stain_life_ms,
                                      uint64_t wet_life_ms) noexcept {
    if (!fn_add || !fn_acq || !fn_rel || !is_canon_ptr(player_actor) ||
        !is_canon_ptr(effect_comp) || !mi_hdr || !xf) {
        return false;
    }
    alignas(16) uint8_t lock_scope[0x20]{};
    bool lock_acquired = false;
    __try {
        void* lock_obj = *reinterpret_cast<void* const*>(player_actor + 0x08u);
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(lock_obj))) return false;
        fn_acq(lock_scope, lock_obj, 1u);
        lock_acquired = true;
        const StaticImmortalPaString::Header* hdr_ptr = mi_hdr;
        fn_add(effect_comp, uid, &hdr_ptr, xf, 0ULL, stain_life_ms, wet_life_ms, 0u, 0u);
        fn_rel(lock_scope);
        lock_acquired = false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (lock_acquired) {
            __try {
                fn_rel(lock_scope);
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        return false;
    }
}

bool seh_read_corpse_pelvis_world_pos(std::uintptr_t ctrl, float& out_x, float& out_y, float& out_z) noexcept {
    if (!is_canon_ptr(ctrl) || !g_bp.addr_physics_world_reader || !g_bp.addr_physics_world_mgr) return false;
    const std::uintptr_t origin_addr = g_bp.addr_physics_floating_origin.load(std::memory_order_acquire);
    if (!origin_addr) return false;
    float ox = 0.0f, oy = 0.0f, oz = 0.0f;
    if (!seh_read_physics_floating_origin(origin_addr, ox, oy, oz)) return false;

    std::uintptr_t rd = 0, bodies = 0;
    if (!seh_read_ragdoll_instance_ptrs(ctrl, rd, bodies)) return false;
    std::uintptr_t rvt = 0;
    if (!seh_physics_world_ready(g_bp.addr_physics_world_reader, g_bp.addr_physics_world_mgr, rvt)) return false;

    __try {
        const auto get_body = reinterpret_cast<PhysicsReaderGetBodyFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x080u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(get_body))) return false;
        const uint64_t pelvis_handle = *reinterpret_cast<const uint64_t*>(bodies + 0x00u);
        if (pelvis_handle == 0ULL || pelvis_handle == ~0ULL) return false;
        const auto body = get_body(g_bp.addr_physics_world_reader, pelvis_handle);
        if (!is_canon_ptr(body)) return false;
        const auto* p = reinterpret_cast<const float*>(body + 0x30u);
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return false;
        out_x = p[0] + ox;
        out_y = p[1] + oy;
        out_z = p[2] + oz;
        return std::isfinite(out_x) && std::isfinite(out_y) && std::isfinite(out_z);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void enqueue_combat_blood_events(std::uintptr_t target_actor, uint32_t target_key,
                                 bool is_kill, bool is_heavy) noexcept {
    if (!is_canon_ptr(target_actor)) return;
    const uint64_t now_ms = steady_ms_now();

    std::uintptr_t pactor = 0, pcomps = 0;
    uint32_t pkey = 0;
    double ppos[3]{}, tpos[3]{};
    bool pyok = false, tyok = false;
    double pyaw = 0.0, tyaw = 0.0;
    if (!seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, target_actor, tpos, tyok, tyaw)) {
        return;
    }
    const bool have_player =
        seh_read_controlled_actor(g_bp.actor_offs, pactor, pkey, pcomps) &&
        seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, pactor, ppos, pyok, pyaw);

    float dir_x = 0.0f, dir_z = 1.0f;
    float dist_to_player = 999.0f;
    if (have_player) {
        const double dx = tpos[0] - ppos[0];
        const double dy = tpos[1] - ppos[1];
        const double dz = tpos[2] - ppos[2];
        dist_to_player = static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz));
        const double hlen = std::sqrt(dx * dx + dz * dz);
        if (hlen > 1e-4) {
            dir_x = static_cast<float>(dx / hlen);
            dir_z = static_cast<float>(dz / hlen);
        }
    }

    // 1. Queue Player (Kliff) Attacker Blood Spatter on close-range melee hits/kills (<= 2.8m).
    if (have_player && dist_to_player <= 2.8f &&
        !g_bp.npc_only.load(std::memory_order_acquire) &&
        g_bp.player_attacker_spatter.load(std::memory_order_acquire)) {
        uint64_t prev_sp = g_bp.last_player_spatter_queue_ms.load(std::memory_order_acquire);
        const uint64_t min_gap = is_kill ? 90ULL : 220ULL;
        if (now_ms >= prev_sp + min_gap &&
            g_bp.last_player_spatter_queue_ms.compare_exchange_strong(prev_sp, now_ms, std::memory_order_acq_rel)) {
            std::lock_guard<std::mutex> slk(g_bp.player_spatter_mutex);
            if (g_bp.pending_player_spatters.size() < 12u) {
                g_bp.pending_player_spatters.push_back(PendingPlayerSpatterJob{is_kill, now_ms});
                g_bp.pending_player_spatter_count.store(
                    static_cast<uint32_t>(g_bp.pending_player_spatters.size()), std::memory_order_release);
            }
        }
    }

    // 2. Record combat blood ground coordinates for bloody footprint arming even when
    //    spawn_hit_blood_pools and corpse_bleed_pools are disabled.
    const float hx = static_cast<float>(tpos[0]);
    const float feet_y = static_cast<float>(tpos[1]);
    const float hy = feet_y + 1.05f;
    const float hz = static_cast<float>(tpos[2]);
    if (g_bp.bloody_footprints.load(std::memory_order_acquire) &&
        std::isfinite(hx) && std::isfinite(feet_y) && std::isfinite(hz)) {
        std::lock_guard<std::mutex> flk(g_bp.blood_vfx_mutex);
        auto& site = g_bp.recent_blood_sites[g_bp.recent_blood_site_cursor % kMaxRecentBloodSites];
        g_bp.recent_blood_site_cursor = (g_bp.recent_blood_site_cursor + 1u) % kMaxRecentBloodSites;
        site.x = hx;
        site.y = feet_y;
        site.z = hz;
        site.created_ms = now_ms;
    }

    // 3. Queue native surface-snapped floor pools, wall splatters, and arterial sprays.
    const bool want_pools = g_bp.spawn_hit_blood_pools.load(std::memory_order_acquire);
    const bool want_spray = g_bp.arterial_spray_bursts.load(std::memory_order_acquire) && (is_kill || is_heavy);
    if (!want_pools && !want_spray) return;

    std::uintptr_t spray_tctrl = 0;
    if (want_spray) {
        std::uintptr_t tcomps = 0, rag_comp = 0;
        if (seh_read_any_actor_comps(target_actor, g_bp.actor_offs.off_comp, tcomps) &&
            seh_resolve_ragdoll_comp(tcomps, g_bp.ragdoll_sub1_off, g_bp.ragdoll_sub2_off, rag_comp)) {
            (void)seh_resolve_ragdoll_controller(rag_comp, g_bp.ragdoll_type_id_addr,
                                                 g_bp.fn_find_comp_entry, g_bp.fn_cast_phys_owner, spray_tctrl);
        }
    }

    const uint32_t cd_key = (target_key != 0u) ? target_key : 0xFFFFFFFFu;
    std::lock_guard<std::mutex> blk(g_bp.blood_vfx_mutex);
    BloodTargetCooldownEntry* slot = nullptr;
    for (auto& e : g_bp.blood_target_cooldowns) {
        if (e.target_key == cd_key) {
            slot = &e;
            break;
        }
    }
    if (!slot) {
        slot = &g_bp.blood_target_cooldowns[g_bp.blood_target_cooldown_cursor % kMaxBloodTargetCooldowns];
        g_bp.blood_target_cooldown_cursor = (g_bp.blood_target_cooldown_cursor + 1u) % kMaxBloodTargetCooldowns;
        *slot = BloodTargetCooldownEntry{};
        slot->target_key = cd_key;
    }
    if (is_kill) {
        // Allow lethal NotifyDead / HandleTargetResult to bypass non-kill hit cooldown while
        // deduplicating duplicate kill triggers on the same target within 250 ms.
        if (slot->last_kill_ms != 0ULL && now_ms < slot->last_kill_ms + 250ULL) {
            return;
        }
        slot->last_kill_ms = now_ms;
        slot->last_hit_ms = now_ms;
    } else {
        if (slot->last_hit_ms != 0ULL && now_ms < slot->last_hit_ms + 130ULL) {
            return;
        }
        slot->last_hit_ms = now_ms;
    }

    if (want_pools && g_bp.pending_blood_spawns.size() < 48u) {
        PendingBloodSpawnJob pool_job{};
        pool_job.kind = BloodVfxKind::HitFloorPool;
        pool_job.ox = hx + dir_x * 0.25f;
        pool_job.oy = hy;
        pool_job.oz = hz + dir_z * 0.25f;
        pool_job.dx = dir_x;
        pool_job.dy = -1.0f;
        pool_job.dz = dir_z;
        pool_job.ground_fallback_y = feet_y;
        pool_job.has_ground_fallback = true;
        pool_job.is_heavy_or_kill = (is_kill || is_heavy);
        pool_job.created_ms = now_ms;
        g_bp.pending_blood_spawns.push_back(pool_job);

        PendingBloodSpawnJob wall_job{};
        wall_job.kind = BloodVfxKind::WallSplatter;
        wall_job.ox = hx;
        wall_job.oy = hy;
        wall_job.oz = hz;
        wall_job.dx = dir_x;
        wall_job.dy = -0.18f;
        wall_job.dz = dir_z;
        wall_job.is_heavy_or_kill = (is_kill || is_heavy);
        wall_job.created_ms = now_ms;
        g_bp.pending_blood_spawns.push_back(wall_job);
    }
    if (want_spray && g_bp.pending_blood_spawns.size() < 48u) {
        PendingBloodSpawnJob spray_job{};
        spray_job.kind = BloodVfxKind::ArterialSpray;
        spray_job.ox = hx;
        spray_job.oy = hy;
        spray_job.oz = hz;
        spray_job.dx = dir_x;
        spray_job.dy = 0.08f;
        spray_job.dz = dir_z;
        spray_job.is_heavy_or_kill = (is_kill || is_heavy);
        spray_job.created_ms = now_ms;
        spray_job.target_actor = target_actor;
        spray_job.target_key = target_key;
        spray_job.target_ctrl = spray_tctrl;
        g_bp.pending_blood_spawns.push_back(spray_job);
    }
    g_bp.pending_blood_spawn_count.store(
        static_cast<uint32_t>(g_bp.pending_blood_spawns.size()), std::memory_order_release);
}

void enqueue_corpse_bleed_tracker(std::uintptr_t actor, uint32_t actor_key,
                                  std::uintptr_t comps) noexcept {
    if (!is_canon_ptr(actor) || actor_key == 0u) return;
    std::uintptr_t ragdoll_comp = 0, ctrl = 0;
    if (is_canon_ptr(comps) &&
        seh_resolve_ragdoll_comp(comps, g_bp.ragdoll_sub1_off, g_bp.ragdoll_sub2_off, ragdoll_comp)) {
        (void)seh_resolve_ragdoll_controller(ragdoll_comp, g_bp.ragdoll_type_id_addr,
                                             g_bp.fn_find_comp_entry, g_bp.fn_cast_phys_owner, ctrl);
    }
    const uint64_t now_ms = steady_ms_now();
    std::lock_guard<std::mutex> lk(g_bp.blood_vfx_mutex);
    for (const auto& t : g_bp.corpse_bleed_trackers) {
        if (t.actor_key == actor_key) return;
    }
    if (g_bp.corpse_bleed_trackers.size() >= 32u) {
        g_bp.corpse_bleed_trackers.erase(g_bp.corpse_bleed_trackers.begin());
    }
    CorpseBleedTracker tr{};
    tr.actor = actor;
    tr.actor_key = actor_key;
    tr.ctrl = ctrl;
    tr.created_ms = now_ms;
    tr.last_sample_ms = now_ms;
    double pos[3]{};
    bool yok = false;
    double yaw = 0.0;
    if (seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, actor, pos, yok, yaw)) {
        tr.last_x = static_cast<float>(pos[0]);
        tr.last_y = static_cast<float>(pos[1]);
        tr.last_z = static_cast<float>(pos[2]);
        tr.has_last_pos = true;
    }
    g_bp.corpse_bleed_trackers.push_back(tr);
    g_bp.corpse_bleed_tracker_count.store(
        static_cast<uint32_t>(g_bp.corpse_bleed_trackers.size()), std::memory_order_release);
}

void drain_player_spatters_on_frame(uint64_t now_ms) noexcept {
    if (g_bp.pending_player_spatter_count.load(std::memory_order_relaxed) == 0u) return;
    std::vector<PendingPlayerSpatterJob> jobs;
    {
        std::lock_guard<std::mutex> lk(g_bp.player_spatter_mutex);
        for (const auto& j : g_bp.pending_player_spatters) {
            if (now_ms >= j.created_ms && (now_ms - j.created_ms) <= 1500ULL) {
                jobs.push_back(j);
            }
        }
        g_bp.pending_player_spatters.clear();
        g_bp.pending_player_spatter_count.store(0u, std::memory_order_release);
    }
    if (jobs.empty() || g_bp.npc_only.load(std::memory_order_acquire) ||
        !g_bp.player_attacker_spatter.load(std::memory_order_acquire)) return;
    const uint32_t mi_count = g_bp.captured_blood_mi_count.load(std::memory_order_acquire);
    if (mi_count == 0u || !g_bp.fn_add_skinned_decal_6280 ||
        !g_bp.fn_actor_lock_acquire_1173 || !g_bp.fn_actor_lock_release_2761) {
        return;
    }
    std::uintptr_t pactor = 0, pcomps = 0;
    uint32_t pkey = 0;
    if (!seh_read_controlled_actor(g_bp.actor_offs, pactor, pkey, pcomps)) return;
    std::uintptr_t effect_comp = 0;
    if (!seh_read_ptr(pcomps + 0x60u, effect_comp) || !is_canon_ptr(effect_comp)) return;

    const float intensity = std::clamp(g_bp.player_spatter_intensity.load(std::memory_order_acquire), 0.2f, 3.0f);
    const float dur_sec = std::clamp(g_bp.player_blood_duration_sec.load(std::memory_order_acquire), 15.0f, 300.0f);
    const uint64_t stain_ms = static_cast<uint64_t>(std::llround(dur_sec * 1000.0f));
    // PF-103: arg7 (desc_78 + 0x48) is emissive_fade_duration_ms, NOT wetness. Pass 1 ms
    // (avoiding 0.0f/0.0f NaN in ID 694 at 0x005B587F..0x005B5937), paired with unconditional
    // emissive zeroing in ID 694 and ID 6275 so Kliff spatter never glows neon red.
    constexpr uint64_t kEmissiveMs = 1ULL;
    // Scale decal area with intensity up to 3x. Keep the final 0.14..0.52 m projection bounds.
    const float scale_mult = std::sqrt(intensity);

    uint32_t injected_this_frame = 0u;
    for (const auto& j : jobs) {
        if (injected_this_frame >= 3u) break;
        const int decals_for_job = (j.is_kill || intensity >= 1.5f) ? 2 : 1;
        for (int k = 0; k < decals_for_job && injected_this_frame < 3u; ++k) {
            const uint32_t mi_idx = blood_rng_u32() % mi_count;
            const auto* hdr = &g_bp.captured_blood_mi[mi_idx].hdr;
            // PF-103: BuildDecalMatrix (0x031EAAE0) builds LookAtLH(pos, pos + R*(0,0,1)) *
            // OrthoLH(scale.x, scale.y, 0.0, scale.z). Place origin just outside Kliff's +Z
            // front surface and project strictly inward along -Z with shallow depth [0.16, 0.22m]
            // across front chest, forearms, and thighs (never helmet/head y > 1.40m or back).
            const uint32_t zone = blood_rng_u32() % 4u;
            SkinnedDecalTransform40 xf{};
            float base_s = 0.26f;
            switch (zone) {
            case 0u:  // Front chest / upper tunic
                xf.pos[0] = blood_rng_range(-0.16f, 0.16f);
                xf.pos[1] = blood_rng_range(0.96f, 1.34f);
                xf.pos[2] = blood_rng_range(0.24f, 0.28f);
                base_s = blood_rng_range(0.22f, 0.34f);
                break;
            case 1u:  // Right forearm / front sleeve
                xf.pos[0] = blood_rng_range(0.20f, 0.36f);
                xf.pos[1] = blood_rng_range(0.85f, 1.14f);
                xf.pos[2] = blood_rng_range(0.20f, 0.26f);
                base_s = blood_rng_range(0.18f, 0.28f);
                break;
            case 2u:  // Left forearm / front sleeve
                xf.pos[0] = blood_rng_range(-0.36f, -0.20f);
                xf.pos[1] = blood_rng_range(0.85f, 1.14f);
                xf.pos[2] = blood_rng_range(0.20f, 0.26f);
                base_s = blood_rng_range(0.18f, 0.28f);
                break;
            default:  // Front thighs / lower tunic
                xf.pos[0] = blood_rng_range(-0.16f, 0.16f);
                xf.pos[1] = blood_rng_range(0.56f, 0.88f);
                xf.pos[2] = blood_rng_range(0.22f, 0.26f);
                base_s = blood_rng_range(0.20f, 0.32f);
                break;
            }
            xf.scale[0] = std::clamp(base_s * scale_mult, 0.14f, 0.52f);
            xf.scale[1] = std::clamp(base_s * scale_mult * blood_rng_range(0.85f, 1.18f), 0.14f, 0.52f);
            xf.scale[2] = blood_rng_range(0.16f, 0.22f);

            // Compose q = q_flip_y180 * q_yaw_y * q_pitch_x * q_roll_z so R*(0,0,1) always points
            // front-to-back along -Z (+-0.18 rad jitter) while +-180 deg spin rolls around Z (qz).
            const float roll_h = blood_rng_range(-3.14159265f, 3.14159265f) * 0.5f;
            const float pitch_h = blood_rng_range(-0.18f, 0.18f) * 0.5f;
            const float yaw_h = blood_rng_range(-0.18f, 0.18f) * 0.5f;
            const float cr = std::cos(roll_h), sr = std::sin(roll_h);
            const float cp = std::cos(pitch_h), sp = std::sin(pitch_h);
            const float cy = std::cos(yaw_h), sy = std::sin(yaw_h);
            // q_local = q_yaw_y * q_pitch_x * q_roll_z (Y-X-Z intrinsic)
            const float lx = cy * sp * cr + sy * cp * sr;
            const float ly = sy * cp * cr - cy * sp * sr;
            const float lz = cy * cp * sr - sy * sp * cr;
            const float lw = cy * cp * cr + sy * sp * sr;
            // Left-multiply by q_flip_y180 = (0, 1, 0, 0): (x, y, z, w) -> (lz, lw, -lx, -ly)
            xf.quat[0] = lz;
            xf.quat[1] = lw;
            xf.quat[2] = -lx;
            xf.quat[3] = -ly;
            vfx_runtime::detail::normalize_quat(xf.quat[0], xf.quat[1], xf.quat[2], xf.quat[3]);

            const uint32_t seq = g_bp.next_player_spatter_uid.fetch_add(1u, std::memory_order_relaxed);
            const uint32_t uid = 0x7A000000u | (seq & 0x00FFFFFFu);
            if (seh_inject_player_spatter_locked(
                    g_bp.fn_add_skinned_decal_6280, g_bp.fn_actor_lock_acquire_1173,
                    g_bp.fn_actor_lock_release_2761, pactor, effect_comp, uid,
                    hdr, &xf, stain_ms, kEmissiveMs)) {
                g_bp.player_spatters_applied.fetch_add(1u, std::memory_order_relaxed);
                ++injected_this_frame;
            }
        }
    }
}

void tick_blood_spawner_on_frame(bool has_player_pos, float px, float py, float pz) noexcept {
    g_bp.frame_tid.store(::GetCurrentThreadId(), std::memory_order_release);
    const uint64_t now_ms = steady_ms_now();

    if (g_bp.clear_spawned_blood_requested.load(std::memory_order_acquire)) {
        clear_all_spawned_blood_internal(true);
    }

    drain_player_spatters_on_frame(now_ms);

    // 1. Tick active BloodVfxPool entries: reapply transform on async prepare, animate expanding
    //    corpse bleed pools, and expire/evict entries past lifetime or dead scene ref.
    std::vector<SpawnedBloodVfxEntry> expired;
    {
        std::lock_guard<std::mutex> lk(g_bp.blood_vfx_mutex);
        auto it = g_bp.spawned_blood_pool.begin();
        while (it != g_bp.spawned_blood_pool.end()) {
            const std::uintptr_t scene_obj = seh_resolve_blood_scene_obj(it->handle.ref0);
            if (!scene_obj || now_ms >= it->expires_ms) {
                expired.push_back(*it);
                it = g_bp.spawned_blood_pool.erase(it);
                continue;
            }
            bool need_xf = false;
            if (it->reapply_on_prepared) {
                const std::uintptr_t comp = seh_resolve_blood_scene_obj(it->handle.ref2);
                if (comp && seh_is_blood_effect_prepared(comp)) {
                    it->reapply_on_prepared = false;
                    (void)seh_set_blood_effect_inheritance(comp, 0x03u);
                    need_xf = true;
                }
            }
            if (it->grow_duration > 0.01f && it->grow_elapsed < it->grow_duration &&
                now_ms >= it->last_grow_ms + 50ULL) {
                const float dt = static_cast<float>(now_ms - it->last_grow_ms) * 0.001f;
                it->last_grow_ms = now_ms;
                it->grow_elapsed = (std::min)(it->grow_duration, it->grow_elapsed + dt);
                const float u = std::clamp(it->grow_elapsed / it->grow_duration, 0.0f, 1.0f);
                const float ease = 1.0f - (1.0f - u) * (1.0f - u);
                it->cur_sx = it->start_sx + (it->target_sx - it->start_sx) * ease;
                it->cur_sy = it->target_sy;
                it->cur_sz = it->start_sz + (it->target_sz - it->start_sz) * ease;
                need_xf = true;
            }
            if (it->follow_actor_key != 0u && now_ms <= it->follow_until_ms) {
                float fx = 0.0f, fy = 0.0f, fz = 0.0f;
                bool got_follow = false;
                if (it->follow_ctrl == 0u && is_canon_ptr(it->follow_actor)) {
                    uint32_t ck = 0u;
                    std::uintptr_t tcomps = 0, rag_comp = 0, tctrl = 0;
                    if (seh_read_actor_key(it->follow_actor, g_bp.actor_offs.off_ak, ck) &&
                        ck == it->follow_actor_key &&
                        seh_read_any_actor_comps(it->follow_actor, g_bp.actor_offs.off_comp, tcomps) &&
                        seh_resolve_ragdoll_comp(tcomps, g_bp.ragdoll_sub1_off, g_bp.ragdoll_sub2_off, rag_comp) &&
                        seh_resolve_ragdoll_controller(rag_comp, g_bp.ragdoll_type_id_addr,
                                                       g_bp.fn_find_comp_entry, g_bp.fn_cast_phys_owner, tctrl)) {
                        it->follow_ctrl = tctrl;
                    }
                }
                if (it->follow_ctrl != 0u && seh_read_corpse_pelvis_world_pos(it->follow_ctrl, fx, fy, fz)) {
                    fy += 0.15f;
                    got_follow = true;
                } else if (is_canon_ptr(it->follow_actor)) {
                    uint32_t ck = 0u;
                    double apos[3]{};
                    bool yok = false;
                    double yaw = 0.0;
                    if (seh_read_actor_key(it->follow_actor, g_bp.actor_offs.off_ak, ck) &&
                        ck == it->follow_actor_key &&
                        seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, it->follow_actor, apos, yok, yaw)) {
                        fx = static_cast<float>(apos[0]);
                        fy = static_cast<float>(apos[1]) + 0.90f;
                        fz = static_cast<float>(apos[2]);
                        got_follow = true;
                    }
                }
                if (got_follow && std::isfinite(fx) && std::isfinite(fy) && std::isfinite(fz)) {
                    it->x = fx;
                    it->y = fy;
                    it->z = fz;
                    need_xf = true;
                }
            }
            if (need_xf && g_bp.addr_vfx_set_local_xf) {
                const vfx_runtime::detail::Transform44Pod xf = vfx_runtime::detail::make_transform44(
                    it->x, it->y, it->z, it->qx, it->qy, it->qz, it->qw,
                    it->cur_sx, it->cur_sy, it->cur_sz);
                (void)seh_blood_vfx_set_local_xf(g_bp.addr_vfx_set_local_xf,
                                                 reinterpret_cast<void*>(scene_obj), &xf);
            }
            ++it;
        }
        g_bp.spawned_blood_active.store(static_cast<uint32_t>(g_bp.spawned_blood_pool.size()),
                                        std::memory_order_release);
    }
    for (const auto& ex : expired) {
        destroy_blood_vfx_entry(ex, true);
    }

    // 2. Tick settled CorpseBleedTrackers (10 Hz per corpse): once ragdoll settles or 4s elapse,
    //    enqueue an expanding bleed-out pool directly beneath the resting corpse.
    if (g_bp.corpse_bleed_tracker_count.load(std::memory_order_relaxed) != 0u) {
        std::vector<PendingBloodSpawnJob> ready_corpse_pools;
        {
            std::lock_guard<std::mutex> lk(g_bp.blood_vfx_mutex);
            auto it = g_bp.corpse_bleed_trackers.begin();
            while (it != g_bp.corpse_bleed_trackers.end()) {
                if (now_ms < it->last_sample_ms + 100ULL) {
                    ++it;
                    continue;
                }
                const float dt = static_cast<float>(now_ms - it->last_sample_ms) * 0.001f;
                it->last_sample_ms = now_ms;
                float cx = it->last_x, cy = it->last_y, cz = it->last_z;
                bool got_pos = false;
                if (it->ctrl != 0u && seh_read_corpse_pelvis_world_pos(it->ctrl, cx, cy, cz)) {
                    got_pos = true;
                } else {
                    uint32_t cur_key = 0u;
                    double apos[3]{};
                    bool yok = false;
                    double yaw = 0.0;
                    if (is_canon_ptr(it->actor) &&
                        seh_read_actor_key(it->actor, g_bp.actor_offs.off_ak, cur_key) &&
                        cur_key == it->actor_key &&
                        seh_read_actor_world_pos_and_yaw(g_bp.actor_offs, it->actor, apos, yok, yaw)) {
                        cx = static_cast<float>(apos[0]);
                        cy = static_cast<float>(apos[1]);
                        cz = static_cast<float>(apos[2]);
                        got_pos = true;
                    }
                }
                if (got_pos && it->has_last_pos && dt > 0.01f) {
                    const float ddx = cx - it->last_x;
                    const float ddy = cy - it->last_y;
                    const float ddz = cz - it->last_z;
                    const float spd = std::sqrt(ddx * ddx + ddy * ddy + ddz * ddz) / dt;
                    if (spd < 0.20f) {
                        ++it->settled_samples;
                    } else {
                        it->settled_samples = 0u;
                    }
                }
                if (got_pos) {
                    it->last_x = cx;
                    it->last_y = cy;
                    it->last_z = cz;
                    it->has_last_pos = true;
                }
                const uint64_t age_ms = (now_ms >= it->created_ms) ? (now_ms - it->created_ms) : 0ULL;
                const bool settled = (age_ms >= 1000ULL && it->settled_samples >= 2u);
                const bool timed_out = (age_ms >= 4000ULL);
                if (settled || timed_out) {
                    if (it->has_last_pos && g_bp.corpse_bleed_pools.load(std::memory_order_acquire)) {
                        PendingBloodSpawnJob job{};
                        job.kind = BloodVfxKind::CorpseBleedPool;
                        job.ox = it->last_x;
                        job.oy = it->last_y + 0.80f;
                        job.oz = it->last_z;
                        job.dx = 0.0f;
                        job.dy = -1.0f;
                        job.dz = 0.0f;
                        job.ground_fallback_y = it->last_y - 0.15f;
                        job.has_ground_fallback = true;
                        job.is_heavy_or_kill = true;
                        job.created_ms = now_ms;
                        ready_corpse_pools.push_back(job);
                    }
                    it = g_bp.corpse_bleed_trackers.erase(it);
                } else {
                    ++it;
                }
            }
            if (!ready_corpse_pools.empty()) {
                for (const auto& j : ready_corpse_pools) {
                    if (g_bp.pending_blood_spawns.size() < 48u) {
                        g_bp.pending_blood_spawns.push_back(j);
                    }
                }
                g_bp.pending_blood_spawn_count.store(
                    static_cast<uint32_t>(g_bp.pending_blood_spawns.size()), std::memory_order_release);
            }
            g_bp.corpse_bleed_tracker_count.store(
                static_cast<uint32_t>(g_bp.corpse_bleed_trackers.size()), std::memory_order_release);
        }
    }

    // 3. Bloody Footprints: arm 4..8 organically tapering steps when Kliff steps into a spawned blood
    //    pool (e.is_pool == true) or a recent combat kill/hit ground site (within 1.25m, 90s TTL).
    //    Skips stamping while inside a pool core, varies stride in [0.56m, 0.72m], fixes RH right
    //    vector (rx = -uz, rz = ux) with lateral/fore-aft jitter, and drops occasional late steps.
    if (has_player_pos && std::isfinite(px) && std::isfinite(py) && std::isfinite(pz) &&
        g_bp.bloody_footprints.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lk(g_bp.blood_vfx_mutex);
        bool stepped_in_blood = false;
        bool inside_pool_core = false;
        for (const auto& e : g_bp.spawned_blood_pool) {
            if (!e.is_pool) continue;
            const float dx = px - e.x;
            const float dy = py - e.y;
            const float dz = pz - e.z;
            if (std::fabs(dy) > 1.5f) continue;
            const float dist_sq = dx * dx + dz * dz;
            const float arm_r = std::clamp(e.target_max_diam * 0.55f, 0.90f, 2.20f);
            if (dist_sq <= (arm_r * arm_r)) {
                stepped_in_blood = true;
                const float core_r = std::clamp(e.target_max_diam * 0.45f, 0.35f, 1.50f);
                if (dist_sq <= (core_r * core_r)) {
                    inside_pool_core = true;
                    break;
                }
            }
        }
        if (!stepped_in_blood) {
            for (const auto& site : g_bp.recent_blood_sites) {
                if (site.created_ms == 0ULL || now_ms < site.created_ms || (now_ms - site.created_ms) > 90000ULL) {
                    continue;
                }
                const float dx = px - site.x;
                const float dy = py - site.y;
                const float dz = pz - site.z;
                if ((dx * dx + dz * dz) <= (1.25f * 1.25f) && std::fabs(dy) <= 1.5f) {
                    stepped_in_blood = true;
                    break;
                }
            }
        }
        if (inside_pool_core || (stepped_in_blood && g_bp.footprint_steps_remaining == 0u)) {
            const uint32_t rolled = 4u + (blood_rng_u32() % 5u);  // 4..8 steps
            g_bp.footprint_total_steps = rolled;
            g_bp.footprint_steps_remaining = rolled;
            g_bp.footprint_next_stride = blood_rng_range(0.56f, 0.72f);
            if (!g_bp.footprint_has_last_pos || inside_pool_core) {
                g_bp.footprint_last_x = px;
                g_bp.footprint_last_z = pz;
                g_bp.footprint_has_last_pos = true;
            }
        }
        if (!inside_pool_core && g_bp.footprint_steps_remaining > 0u) {
            if (!g_bp.footprint_has_last_pos) {
                g_bp.footprint_last_x = px;
                g_bp.footprint_last_z = pz;
                g_bp.footprint_has_last_pos = true;
            } else {
                const float mx = px - g_bp.footprint_last_x;
                const float mz = pz - g_bp.footprint_last_z;
                const float dist = std::sqrt(mx * mx + mz * mz);
                const float stride = std::clamp(g_bp.footprint_next_stride, 0.56f, 0.72f);
                if (dist >= 6.0f) {
                    // Teleported or mounted dash jump: reset tracking cleanly.
                    g_bp.footprint_last_x = px;
                    g_bp.footprint_last_z = pz;
                } else if (dist >= stride) {
                    const float ux = mx / dist;
                    const float uz = mz / dist;
                    // True character RIGHT vector in RH Y-up (cross(F, Y) = (-uz, 0, ux)).
                    const float rx = -uz;
                    const float rz = ux;
                    const uint32_t total = (g_bp.footprint_total_steps >= 1u)
                        ? g_bp.footprint_total_steps
                        : 6u;
                    const uint32_t step_idx = (g_bp.footprint_steps_remaining <= total)
                        ? (total - g_bp.footprint_steps_remaining)
                        : 0u;
                    const float u = (total > 1u)
                        ? std::clamp(static_cast<float>(step_idx) / static_cast<float>(total - 1u), 0.0f, 1.0f)
                        : 1.0f;
                    const bool skip_step = (step_idx >= 3u) &&
                        (blood_rng_range(0.0f, 1.0f) < (0.18f + 0.14f * u));
                    if (!skip_step) {
                        const float base_side = blood_rng_range(0.10f, 0.13f);
                        const float side = (g_bp.footprint_next_right ? base_side : -base_side) +
                                           blood_rng_range(-0.02f, 0.02f);
                        const float fore = blood_rng_range(-0.04f, 0.04f);
                        PendingBloodSpawnJob fp{};
                        fp.kind = g_bp.footprint_next_right ? BloodVfxKind::FootprintR : BloodVfxKind::FootprintL;
                        fp.ox = px + rx * side + ux * fore;
                        fp.oy = py + 0.65f;
                        fp.oz = pz + rz * side + uz * fore;
                        fp.dx = ux;
                        fp.dy = 0.0f;
                        fp.dz = uz;
                        fp.ground_fallback_y = py;
                        fp.has_ground_fallback = true;
                        fp.fp_step_index = static_cast<uint8_t>(step_idx);
                        fp.fp_step_frac = u;
                        fp.created_ms = now_ms;
                        if (g_bp.pending_blood_spawns.size() < 48u) {
                            g_bp.pending_blood_spawns.push_back(fp);
                            g_bp.pending_blood_spawn_count.store(
                                static_cast<uint32_t>(g_bp.pending_blood_spawns.size()), std::memory_order_release);
                        }
                    }
                    g_bp.footprint_next_right = !g_bp.footprint_next_right;
                    --g_bp.footprint_steps_remaining;
                    g_bp.footprint_last_x = px;
                    g_bp.footprint_last_z = pz;
                    g_bp.footprint_next_stride = blood_rng_range(0.56f, 0.72f);
                }
            }
        }
    }

    // 4. Drain up to 6 pending native blood spawn jobs per frame on the main FRAME thread.
    if (g_bp.pending_blood_spawn_count.load(std::memory_order_relaxed) == 0u) return;
    std::vector<PendingBloodSpawnJob> batch;
    {
        std::lock_guard<std::mutex> lk(g_bp.blood_vfx_mutex);
        std::size_t drained = 0u;
        while (!g_bp.pending_blood_spawns.empty() && drained < 6u) {
            const auto job = g_bp.pending_blood_spawns.front();
            g_bp.pending_blood_spawns.erase(g_bp.pending_blood_spawns.begin());
            if (now_ms >= job.created_ms && (now_ms - job.created_ms) <= 2500ULL) {
                batch.push_back(job);
                ++drained;
            }
        }
        g_bp.pending_blood_spawn_count.store(
            static_cast<uint32_t>(g_bp.pending_blood_spawns.size()), std::memory_order_release);
    }

    const float pool_lf = std::clamp(g_bp.pool_lifetime_scale.load(std::memory_order_acquire), 0.1f, 30.0f);
    const float pool_sc = std::clamp(g_bp.pool_scale.load(std::memory_order_acquire), 0.05f, 10.0f);
    const float splat_sc = std::clamp(
        g_bp.splatter_scale.load(std::memory_order_acquire) *
        g_bp.splatter_hook_scale.load(std::memory_order_acquire), 0.05f, 10.0f);
    const float spawned_sc = std::clamp(g_bp.spawned_blood_scale.load(std::memory_order_acquire), 0.15f, 2.5f);
    const uint64_t pool_ttl_ms = spawned_blood_lifetime_ms(pool_lf);
    const uint64_t splatter_ttl_ms = spawned_blood_lifetime_ms(
        g_bp.splatter_lifetime_scale.load(std::memory_order_acquire));

    for (const auto& j : batch) {
        switch (j.kind) {
        case BloodVfxKind::HitFloorPool: {
            BloodRaycastHit hit{};
            if (!blood_raycast_static_surface(
                    j.ox, j.oy + 0.35f, j.oz, j.ox, j.oy - 4.0f, j.oz, hit, true)) {
                if (!j.has_ground_fallback) break;
                hit.hit = true;
                hit.hx = j.ox;
                hit.hy = j.ground_fallback_y;
                hit.hz = j.oz;
                hit.nx = 0.0f;
                hit.ny = 1.0f;
                hit.nz = 0.0f;
            }
            float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
            make_decal_surface_quat(hit.nx, hit.ny, hit.nz, false, 0.0f, 0.0f, 0.0f,
                                    blood_rng_range(0.0f, 6.283185f), qx, qy, qz, qw);
            const bool use_decal4 = ((blood_rng_u32() & 3u) == 0u);
            const char* asset = use_decal4
                ? "fx_blood_decal_tpl_a__decal4.action.effect"
                : "fx_blood_side_decal_a__decal1.action.effect";
            // Normalize directly in clone +0x2CC/+0x2D4/+0x2D8/+0x2E0 to 0.65..1.15m at 1.0x
            // (0.49..0.86m at UI 0.75x default, scaled linearly by spawned_blood_scale * pool_scale).
            const float base_diam = j.is_heavy_or_kill
                ? blood_rng_range(0.85f, 1.15f)
                : blood_rng_range(0.65f, 0.90f);
            BloodVfxCompTag tag{};
            tag.kind = 1u;
            tag.is_wall_decal = false;
            tag.target_max_diam = std::clamp(base_diam * spawned_sc * pool_sc, 0.08f, 3.5f);
            tag.asset_native_xz = use_decal4 ? 1.0f : 3.0f;
            tag.scale_mult = 1.0f;
            tag.opacity_mult = 1.0f;
            (void)spawn_native_blood_vfx_on_frame(
                asset, tag, hit.hx + hit.nx * 0.02f, hit.hy + hit.ny * 0.02f, hit.hz + hit.nz * 0.02f,
                qx, qy, qz, qw, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, true, pool_ttl_ms);
            break;
        }
        case BloodVfxKind::WallSplatter: {
            const float reach = j.is_heavy_or_kill ? 4.5f : 3.2f;
            BloodRaycastHit hit{};
            if (!blood_raycast_static_surface(
                    j.ox, j.oy, j.oz,
                    j.ox + j.dx * reach, j.oy + j.dy * reach, j.oz + j.dz * reach,
                    hit, false)) {
                break;
            }
            float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
            const bool is_wall = std::fabs(hit.ny) < 0.65f;
            make_decal_surface_quat(hit.nx, hit.ny, hit.nz, !is_wall, j.dx, 0.0f, j.dz,
                                    is_wall ? blood_rng_range(-0.5f, 0.5f) : 0.0f, qx, qy, qz, qw);
            const char* asset = is_wall
                ? "fx_blood_decal_tpl_a__decal_wall1.action.effect"
                : "fx_blood_sidetug_decal_a__decal2.action.effect";
            // Wall splatter (decal_wall1 native 5.0m -> 0.50..0.90m at 1.0x) and floor splash
            // (0.65..1.15m at 1.0x) normalized directly in clone +0x2CC..+0x2E0 via tag.
            const float base_diam = is_wall
                ? (j.is_heavy_or_kill ? blood_rng_range(0.65f, 0.90f) : blood_rng_range(0.50f, 0.72f))
                : (j.is_heavy_or_kill ? blood_rng_range(0.85f, 1.15f) : blood_rng_range(0.65f, 0.90f));
            BloodVfxCompTag tag{};
            tag.kind = 2u;
            tag.is_wall_decal = is_wall;
            tag.target_max_diam = std::clamp(base_diam * spawned_sc * splat_sc, 0.08f, is_wall ? 2.5f : 3.0f);
            tag.asset_native_xz = is_wall ? 5.0f : 1.0f;
            tag.scale_mult = 1.0f;
            tag.opacity_mult = 1.0f;
            (void)spawn_native_blood_vfx_on_frame(
                asset, tag, hit.hx + hit.nx * 0.02f, hit.hy + hit.ny * 0.02f, hit.hz + hit.nz * 0.02f,
                qx, qy, qz, qw, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, !is_wall, splatter_ttl_ms);
            break;
        }
        case BloodVfxKind::ArterialSpray: {
            // Compact directional burst spurts only (limit=0, smk=0): no 3-4s vertical geysers or floating ribbons.
            static constexpr const char* kSprays[3] = {
                "fx_blood_spurt_a__blood1.action.effect",
                "fx_blood_spurt_a__blood2.action.effect",
                "fx_blood_spurt_a__blood7.action.effect",
            };
            const char* asset = kSprays[blood_rng_u32() % 3u];
            float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
            // Tilt emission axis diagonally along the horizontal strike direction (not straight up).
            make_decal_surface_quat(j.dx * 0.65f, 0.76f, j.dz * 0.65f,
                                    true, j.dx, 0.0f, j.dz, 0.0f, qx, qy, qz, qw);
            const float base_s = j.is_heavy_or_kill ? blood_rng_range(0.72f, 0.85f) : blood_rng_range(0.65f, 0.78f);
            BloodVfxCompTag tag{};
            tag.kind = 3u;
            tag.target_max_diam = 0.0f;
            tag.asset_native_xz = 1.0f;
            tag.scale_mult = std::clamp(base_s * spawned_sc * splat_sc, 0.15f, 2.5f);
            tag.opacity_mult = 1.0f;
            (void)spawn_native_blood_vfx_on_frame(
                asset, tag, j.ox, j.oy, j.oz, qx, qy, qz, qw, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                0.0f, false, 1350ULL, j.target_actor, j.target_key, j.target_ctrl, 450ULL);
            break;
        }
        case BloodVfxKind::CorpseBleedPool: {
            BloodRaycastHit hit{};
            if (!blood_raycast_static_surface(
                    j.ox, j.oy, j.oz, j.ox, j.oy - 4.5f, j.oz, hit, true)) {
                if (!j.has_ground_fallback) break;
                hit.hit = true;
                hit.hx = j.ox;
                hit.hy = j.ground_fallback_y;
                hit.hz = j.oz;
                hit.nx = 0.0f;
                hit.ny = 1.0f;
                hit.nz = 0.0f;
            }
            float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
            make_decal_surface_quat(hit.nx, hit.ny, hit.nz, false, 0.0f, 0.0f, 0.0f,
                                    blood_rng_range(0.0f, 6.283185f), qx, qy, qz, qw);
            // fx_blood_side_decal_a__decal1 (native 3.0m) normalized in clone to 1.10..1.55m at 1.0x
            // (0.83..1.16m at UI 0.75x). Spawn at full (1.0, 1.0, 1.0) because GPU decals capture birth
            // scale at t=0 and do not resize retroactively when ID 3386 scale updates later.
            BloodVfxCompTag tag{};
            tag.kind = 5u;
            tag.is_wall_decal = false;
            tag.target_max_diam = std::clamp(blood_rng_range(1.10f, 1.55f) * spawned_sc * pool_sc, 0.15f, 4.5f);
            tag.asset_native_xz = 3.0f;
            tag.scale_mult = 1.0f;
            tag.opacity_mult = 1.0f;
            const uint64_t corpse_ttl = spawned_blood_lifetime_ms(pool_lf, true);
            (void)spawn_native_blood_vfx_on_frame(
                "fx_blood_side_decal_a__decal1.action.effect", tag,
                hit.hx + hit.nx * 0.02f, hit.hy + hit.ny * 0.02f, hit.hz + hit.nz * 0.02f,
                qx, qy, qz, qw, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                0.0f, true, corpse_ttl);
            break;
        }
        case BloodVfxKind::FootprintL:
        case BloodVfxKind::FootprintR: {
            BloodRaycastHit hit{};
            if (!blood_raycast_static_surface(
                    j.ox, j.oy, j.oz, j.ox, j.oy - 2.5f, j.oz, hit, true)) {
                if (!j.has_ground_fallback) break;
                hit.hit = true;
                hit.hx = j.ox;
                hit.hy = j.ground_fallback_y;
                hit.hz = j.oz;
                hit.nx = 0.0f;
                hit.ny = 1.0f;
                hit.nz = 0.0f;
            }
            float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
            // PF-107: fx_action_footprint_normal_a__human_left/right carry _rotationMin/Max=(0,180,0)
            // so local +Z aligns toe-forward natively. Add subtle anatomical toe-out (+4..8 deg left
            // toward +X, -4..8 deg right toward -X) plus +-6 deg organic jitter.
            const float toe_out_mag = blood_rng_range(0.070f, 0.140f);
            const float toe_out = (j.kind == BloodVfxKind::FootprintL) ? toe_out_mag : -toe_out_mag;
            const float yaw_rad = toe_out + blood_rng_range(-0.105f, 0.105f);
            make_decal_surface_quat(hit.nx, hit.ny, hit.nz, true, j.dx, 0.0f, j.dz, yaw_rad, qx, qy, qz, qw);
            const char* asset = (j.kind == BloodVfxKind::FootprintL)
                ? "fx_action_footprint_normal_a__human_left.action.effect"
                : "fx_action_footprint_normal_a__human_right.action.effect";
            // PF-107: Matte flat bootprints (Emitter 0: _normalIntensity=-0.1, _roughnessScale=1.0,
            // pure-white base tinted dark oxblood, 1 : 2.1 aspect, SpawnByEvent -> SpawnByTime in
            // detour_emitter_init; Emitter 1 dust layer suppressed).
            const float u = std::clamp(j.fp_step_frac, 0.0f, 1.0f);
            const float fp_sc = std::clamp(spawned_sc, 0.55f, 1.45f);
            const float base_diam = blood_rng_range(0.36f, 0.40f) * fp_sc *
                                    (1.0f - 0.12f * u) * blood_rng_range(0.88f, 1.04f);
            const float exp_fade = std::exp(-0.38f * static_cast<float>(j.fp_step_index));
            BloodVfxCompTag tag{};
            tag.kind = 4u;
            tag.is_wall_decal = false;
            tag.target_max_diam = std::clamp(base_diam, 0.14f, 0.85f);
            tag.asset_native_xz = 0.42f;
            tag.scale_mult = 1.0f;
            tag.opacity_mult = std::clamp(0.98f * exp_fade * blood_rng_range(0.55f, 1.05f), 0.12f, 1.10f);
            tag.fp_step_frac = u;
            const uint64_t fp_ttl_ms = static_cast<uint64_t>(
                std::llround(25000.0 * static_cast<double>(std::clamp(pool_lf, 0.5f, 8.0f))));
            if (spawn_native_blood_vfx_on_frame(
                    asset, tag, hit.hx + hit.nx * 0.015f, hit.hy + hit.ny * 0.015f, hit.hz + hit.nz * 0.015f,
                    qx, qy, qz, qw, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, false, fp_ttl_ms)) {
                g_bp.footprints_spawned.fetch_add(1u, std::memory_order_relaxed);
            }
            break;
        }
        }
    }
}

}  // namespace

void reset() noexcept {
    for (auto& owner : g_bp.decal_owners) owner.store(0, std::memory_order_release);
    g_bp.decal_lifetime_scale.store(1.0f, std::memory_order_release);
    g_bp.decal_fade_scale.store(1.0f, std::memory_order_release);
    g_bp.splatter_scale.store(1.0f, std::memory_order_release);
    g_bp.splatter_lifetime_scale.store(1.0f, std::memory_order_release);
    g_bp.pool_scale.store(1.0f, std::memory_order_release);
    g_bp.pool_lifetime_scale.store(1.0f, std::memory_order_release);
    g_bp.max_body_decals.store(g_bp.orig_decal_cap.load(std::memory_order_acquire), std::memory_order_release);
    g_bp.max_body_decals_explicit.store(false, std::memory_order_release);
    g_bp.decal_hook_scale.store(1.0f, std::memory_order_release);
    g_bp.splatter_hook_scale.store(1.0f, std::memory_order_release);
    g_bp.droplet_count_scale.store(1.0f, std::memory_order_release);
    g_bp.spray_velocity_scale.store(1.0f, std::memory_order_release);
    g_bp.gravity_scale.store(1.0f, std::memory_order_release);
    g_bp.sim_speed_scale.store(1.0f, std::memory_order_release);
    g_bp.opacity_scale.store(1.0f, std::memory_order_release);
    g_bp.decal_all_surfaces.store(false, std::memory_order_release);
    g_bp.wetness_duration_scale.store(1.0f, std::memory_order_release);
    g_bp.wetness_user_set.store(false, std::memory_order_release);
    g_bp.crisp_blood_decals.store(false, std::memory_order_release);
    g_bp.blood_tint_r.store(-1.0f, std::memory_order_release);
    g_bp.blood_tint_g.store(-1.0f, std::memory_order_release);
    g_bp.blood_tint_b.store(-1.0f, std::memory_order_release);
    g_bp.body_wet_gloss.store(-1.0f, std::memory_order_release);
    g_bp.body_stain_opacity.store(-1.0f, std::memory_order_release);
    g_bp.body_slope_sharpness.store(-1.0f, std::memory_order_release);
    g_bp.body_blood_scale.store(1.0f, std::memory_order_release);
    g_bp.unlimited_blood_pools.store(false, std::memory_order_release);
    g_bp.multi_hit_blood_count.store(3, std::memory_order_release);
    g_bp.weapon_blood_lifetime_scale.store(1.0f, std::memory_order_release);
    g_bp.weapon_blood_opacity_scale.store(1.0f, std::memory_order_release);
    g_bp.player_attacker_spatter.store(false, std::memory_order_release);
    g_bp.player_spatter_intensity.store(1.0f, std::memory_order_release);
    g_bp.player_blood_duration_sec.store(90.0f, std::memory_order_release);
    g_bp.spawn_hit_blood_pools.store(false, std::memory_order_release);
    g_bp.corpse_bleed_pools.store(false, std::memory_order_release);
    g_bp.arterial_spray_bursts.store(false, std::memory_order_release);
    g_bp.bloody_footprints.store(false, std::memory_order_release);
    g_bp.logged_footprint_emitter_init.store(false, std::memory_order_release);
    g_bp.max_spawned_blood_pools.store(128, std::memory_order_release);
    g_bp.spawned_blood_scale.store(1.0f, std::memory_order_release);
    g_bp.streaming_retry_until_ms.store(0ULL, std::memory_order_release);
    g_bp.clean_player_blood_until_ms.store(0ULL, std::memory_order_release);
    {
        std::lock_guard<std::mutex> dlk(g_bp.decal_list_track_mutex);
        std::memset(g_bp.recent_decal_lists, 0, sizeof(g_bp.recent_decal_lists));
        g_bp.recent_decal_list_cursor = 0u;
    }
    {
        std::lock_guard<std::mutex> slk(g_bp.player_spatter_mutex);
        g_bp.pending_player_spatters.clear();
        g_bp.pending_player_spatter_count.store(0u, std::memory_order_release);
    }
    {
        const DWORD ftid = g_bp.frame_tid.load(std::memory_order_acquire);
        const bool can_destroy_live = (vfx_runtime::last_scene_ptr() != 0u) &&
                                      (ftid != 0u && ::GetCurrentThreadId() == ftid);
        clear_all_spawned_blood_internal(can_destroy_live);
    }
    g_bp.frame_tid.store(0u, std::memory_order_release);
    g_bp.player_only.store(false, std::memory_order_release);
    g_bp.npc_only.store(false, std::memory_order_release);
    g_bp.npc_collision.store(true, std::memory_order_release);
    g_bp.ragdoll_impulse_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_horizontal_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_upward_lift.store(0.0f, std::memory_order_release);
    g_bp.ragdoll_velocity_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_transition_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_instant_free_fall.store(false, std::memory_order_release);
    g_bp.ragdoll_motor_stiffness.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_never_freeze.store(false, std::memory_order_release);
    g_bp.ragdoll_unclamp_speed.store(false, std::memory_order_release);
    g_bp.ragdoll_death_launch_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_gravity_factor.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_linear_damping.store(-1.0f, std::memory_order_release);
    g_bp.ragdoll_angular_damping.store(-1.0f, std::memory_order_release);
    g_bp.ragdoll_body_props_gen.fetch_add(1u, std::memory_order_acq_rel);
    restore_and_clear_body_props(false);
    g_bp.cached_preset_dataset.store(0u, std::memory_order_release);
    g_bp.destruction_fragility.store(0, std::memory_order_release);
    g_bp.destruction_easy_shatter.store(false, std::memory_order_release);
    g_bp.destruction_damage_scale.store(1.0f, std::memory_order_release);
    g_bp.destruction_one_hit_destroy.store(false, std::memory_order_release);
    g_bp.destruction_chain_reaction_scale.store(1.0f, std::memory_order_release);
    g_bp.destruction_contact_break_scale.store(1.0f, std::memory_order_release);
    g_bp.destruction_debris_scatter_scale.store(1.0f, std::memory_order_release);
    g_bp.debris_gravity_factor.store(1.0f, std::memory_order_release);
    g_bp.debris_linear_damping.store(-1.0f, std::memory_order_release);
    g_bp.debris_angular_damping.store(-1.0f, std::memory_order_release);
    g_bp.debris_mass.store(-1.0f, std::memory_order_release);
    g_bp.debris_restitution.store(-1.0f, std::memory_order_release);
    g_bp.debris_friction.store(-1.0f, std::memory_order_release);
    g_bp.debris_max_linear_speed.store(-1.0f, std::memory_order_release);
    g_bp.debris_max_angular_speed.store(-1.0f, std::memory_order_release);
    g_bp.debris_density.store(-1.0f, std::memory_order_release);
    g_bp.unlock_disabled_destructibles.store(0, std::memory_order_release);
    g_bp.destruction_persistent_flag.store(false, std::memory_order_release);
    g_bp.destruction_full_physics_flag.store(false, std::memory_order_release);
    clear_fracture_cache();
    clear_synthetic_chip_cache();
    g_bp.diag_try_atk_logs.store(0u, std::memory_order_release);
    g_bp.diag_unbrk_logs.store(0u, std::memory_order_release);
    g_bp.diag_trig_brk_logs.store(0u, std::memory_order_release);
    g_bp.diag_debris_logs.store(0u, std::memory_order_release);
    g_bp.debris_bodies_seen.store(0u, std::memory_order_release);
    g_bp.debris_mat_gen.fetch_add(1u, std::memory_order_acq_rel);
    g_bp.world_gravity_scale.store(1.0f, std::memory_order_release);

    g_bp.frame0_death_ragdoll.store(false, std::memory_order_release);
    g_bp.no_kill_animations.store(false, std::memory_order_release);
    g_bp.bypass_fatal_bleedout.store(false, std::memory_order_release);
    g_bp.suppress_kill_slowmo.store(0, std::memory_order_release);
    g_bp.suppress_finisher_camera.store(0, std::memory_order_release);
    g_bp.reduce_hit_reactions.store(0, std::memory_order_release);

    g_bp.hit_flinch_enabled.store(false, std::memory_order_release);
    g_bp.hit_flinch_preset.store(7, std::memory_order_release);
    g_bp.hit_flinch_duration.store(0.28f, std::memory_order_release);
    g_bp.hit_flinch_stiffness.store(0.45f, std::memory_order_release);
    g_bp.hit_flinch_impulse.store(2.5f, std::memory_order_release);
    g_bp.hit_flinch_cooldown.store(0.35f, std::memory_order_release);

    g_bp.heavy_hit_trips.store(false, std::memory_order_release);
    g_bp.heavy_hit_min_damage.store(40.0f, std::memory_order_release);
    g_bp.heavy_hit_chance.store(0.35f, std::memory_order_release);
    g_bp.heavy_hit_cooldown.store(3.0f, std::memory_order_release);
    g_bp.heavy_hit_impulse.store(4.5f, std::memory_order_release);
    g_bp.sprint_bump_trips.store(false, std::memory_order_release);
    g_bp.sprint_bump_target.store(0, std::memory_order_release);
    g_bp.sprint_bump_min_speed.store(5.2f, std::memory_order_release);
    g_bp.sprint_bump_cooldown.store(3.0f, std::memory_order_release);
    g_bp.sprint_bump_impulse.store(5.0f, std::memory_order_release);

    g_bp.player_vx.store(0.0f, std::memory_order_release);
    g_bp.player_vz.store(0.0f, std::memory_order_release);
    g_bp.player_horiz_speed.store(0.0f, std::memory_order_release);
    g_bp.last_npc_death_ms.store(0ULL, std::memory_order_release);

    {
        std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
        g_bp.pending_impulses.clear();
        g_bp.pending_impulse_count.store(0u, std::memory_order_release);
    }

    {
        std::lock_guard<std::mutex> tlk(g_bp.trigger_queue_mutex);
        g_bp.pending_bypasses.clear();
        g_bp.pending_bypass_count.store(0u, std::memory_order_release);
    }
    clear_deferred_hits();
    clear_dead_ragdoll_locks();

    {
        std::lock_guard<std::mutex> slk(g_bp.state_override_mutex);
        g_bp.pending_state_overrides.clear();
        g_bp.pending_state_override_count.store(0u, std::memory_order_release);
    }

    {
        std::lock_guard<std::mutex> mlk(g_bp.flinch_mgr_mutex);
        std::memset(g_bp.active_flinch_mgrs, 0, sizeof(g_bp.active_flinch_mgrs));
        g_bp.flinch_mgr_cursor = 0;
    }
    {
        std::lock_guard<std::mutex> clk(g_bp.combat_track_mutex);
        std::memset(g_bp.recent_damages, 0, sizeof(g_bp.recent_damages));
        g_bp.recent_damage_cursor = 0;
        std::memset(g_bp.recent_hit_targets, 0, sizeof(g_bp.recent_hit_targets));
        g_bp.recent_hit_target_cursor = 0;
        g_bp.health_losses.clear();
        std::memset(g_bp.frame0_death_dedup, 0, sizeof(g_bp.frame0_death_dedup));
        g_bp.frame0_death_cursor = 0;
        std::memset(g_bp.recent_server_deaths, 0, sizeof(g_bp.recent_server_deaths));
        g_bp.recent_server_death_cursor = 0;
        std::memset(g_bp.recent_death_lifts, 0, sizeof(g_bp.recent_death_lifts));
        g_bp.recent_death_lift_cursor = 0;
        std::memset(g_bp.recent_death_launches, 0, sizeof(g_bp.recent_death_launches));
        g_bp.recent_death_launch_cursor = 0;
        g_bp.recent_death_launch_active.store(0u, std::memory_order_release);
        std::memset(g_bp.flinch_cooldowns, 0, sizeof(g_bp.flinch_cooldowns));
        g_bp.flinch_cooldown_cursor = 0;
        std::memset(g_bp.heavy_trip_cooldowns, 0, sizeof(g_bp.heavy_trip_cooldowns));
        g_bp.heavy_trip_cooldown_cursor = 0;
        std::memset(g_bp.bump_trip_cooldowns, 0, sizeof(g_bp.bump_trip_cooldowns));
        g_bp.bump_trip_cooldown_cursor = 0;
    }

    {
        std::lock_guard<std::mutex> flk(g_bp.fall_queue_mutex);
        g_bp.pending_falls.clear();
        g_bp.pending_fall_count.store(0u, std::memory_order_release);
        g_bp.server_fall_results.clear();
        g_bp.server_fall_result_count.store(0u, std::memory_order_release);
    }

    {
        std::lock_guard<std::mutex> flk(g_bp.flinch_queue_mutex);
        g_bp.pending_flinches.clear();
        g_bp.pending_flinch_count.store(0u, std::memory_order_release);
    }

    {
        std::lock_guard<std::mutex> rlk(g_bp.radial_break_mutex);
        g_bp.pending_radial_breaks.clear();
        g_bp.pending_radial_break_count.store(0u, std::memory_order_release);
    }

    sync_live_debris_material_if_allocated();

    {
        SrwExclusiveGuard lk(g_bp.data_lock);
        g_bp.has_prev_player_pos = false;
        g_bp.persistent = false;
        g_bp.full_physics_debris = false;
        g_bp.debris_no_cull = false;
        g_bp.destruction_lifetime_scale = 1.0f;
        g_bp.destruction_hook_scale = 1.0f;
        g_bp.max_pieces = g_bp.globals[0].orig_saved ? g_bp.globals[0].orig_i32 : 100000;
        g_bp.max_pieces_user_set = false;
        g_bp.debris_fade_scale = 1.0f;
        g_bp.distance_scale = 1.0f;
        for (auto& g : g_bp.globals) {
            if (!g.base_addr || !g.orig_saved || !g.dirty) continue;
            const std::uintptr_t val_addr = g.base_addr + kGlobalValueOffset;
            switch (g.kind) {
            case GlobalKind::IntMaxPieces: (void)seh_write_i32(val_addr, g.orig_i32); break;
            case GlobalKind::BoolEarlyCull:
            case GlobalKind::BoolStandinOpt:
            case GlobalKind::BoolDebrisNoCull: (void)seh_write_u8(val_addr, g.orig_u8); break;
            case GlobalKind::FloatLifetime:
            case GlobalKind::FloatFadeGate:
            case GlobalKind::FloatFadeDuration:
            case GlobalKind::FloatFadeDistance:
            case GlobalKind::FloatLargeSizeThreshold:
            case GlobalKind::FloatStandinFadeStart:
            case GlobalKind::FloatStandinBodyThreshold:
            case GlobalKind::FloatStandinMaxSize: (void)seh_write_f32(val_addr, g.orig_f32); break;
            }
            g.dirty = false;
        }
        restore_chain_reaction_globals_locked();
        restore_multi_hit_blood_count_locked();
        g_bp.corpse_gc_protect_active.store(false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> clk(g_bp.corpse_track_mutex);
            g_bp.corpse_tracks.clear();
            g_bp.gc_pass_protected = 0u;
        }
        g_bp.corpses_protected.store(0u, std::memory_order_release);
        g_bp.corpse_lifetime_sec = g_bp.orig_dead_age_saved
            ? (static_cast<float>(g_bp.orig_dead_age_ms) / 1000.0f) : 10.0f;
        g_bp.corpse_lifetime_user_set = false;
        g_bp.max_dead_bodies = g_bp.orig_max_dead_saved ? g_bp.orig_max_dead_bodies : 30;
        g_bp.max_dead_bodies_user_set = false;
        g_bp.target_corpse_lifetime_sec.store(g_bp.corpse_lifetime_sec, std::memory_order_release);
        g_bp.target_max_dead_bodies.store(g_bp.max_dead_bodies, std::memory_order_release);
        if (g_bp.addr_dead_age_ms && g_bp.orig_dead_age_saved && g_bp.dirty_dead_age) {
            (void)seh_write_i32(g_bp.addr_dead_age_ms, g_bp.orig_dead_age_ms);
            g_bp.dirty_dead_age = false;
        }
        if (g_bp.addr_marked_grace_ms && g_bp.orig_marked_grace_saved && g_bp.dirty_marked_grace) {
            (void)seh_write_i32(g_bp.addr_marked_grace_ms, g_bp.orig_marked_grace_ms);
            g_bp.dirty_marked_grace = false;
        }
        if (g_bp.addr_max_dead_bodies && g_bp.orig_max_dead_saved && g_bp.dirty_max_dead) {
            (void)seh_write_i32(g_bp.addr_max_dead_bodies, g_bp.orig_max_dead_bodies);
            g_bp.dirty_max_dead = false;
        }
        if (g_bp.addr_client_max_dead && g_bp.orig_client_max_dead_saved && g_bp.dirty_client_max_dead) {
            (void)seh_write_i32(g_bp.addr_client_max_dead, g_bp.orig_client_max_dead);
            g_bp.dirty_client_max_dead = false;
        }
        if (g_bp.addr_use_baked_die_pose && g_bp.orig_use_baked_saved && g_bp.dirty_use_baked) {
            (void)seh_write_u8(g_bp.addr_use_baked_die_pose, g_bp.orig_use_baked_die_pose);
            g_bp.dirty_use_baked = false;
        }
        if (g_bp.addr_die_impulse_min && g_bp.orig_die_impulse_min_saved && g_bp.dirty_die_impulse_min) {
            (void)seh_write_f32(g_bp.addr_die_impulse_min, g_bp.orig_die_impulse_min);
            g_bp.dirty_die_impulse_min = false;
        }
        if (g_bp.addr_die_impulse_max && g_bp.orig_die_impulse_max_saved && g_bp.dirty_die_impulse_max) {
            (void)seh_write_f32(g_bp.addr_die_impulse_max, g_bp.orig_die_impulse_max);
            g_bp.dirty_die_impulse_max = false;
        }
        if (g_bp.addr_enable_vel_stabilizer && g_bp.orig_vel_stabilizer_saved && g_bp.dirty_vel_stabilizer) {
            (void)seh_write_u8(g_bp.addr_enable_vel_stabilizer, g_bp.orig_vel_stabilizer);
            g_bp.dirty_vel_stabilizer = false;
        }
        if (g_bp.addr_enable_early_freeze && g_bp.orig_early_freeze_saved && g_bp.dirty_early_freeze) {
            (void)seh_write_u8(g_bp.addr_enable_early_freeze, g_bp.orig_early_freeze);
            g_bp.dirty_early_freeze = false;
        }
        if (g_bp.addr_max_active_sim_sec && g_bp.orig_max_active_sim_saved && g_bp.dirty_max_active_sim) {
            (void)seh_write_f32(g_bp.addr_max_active_sim_sec, g_bp.orig_max_active_sim_sec);
            g_bp.dirty_max_active_sim = false;
        }
        if (g_bp.addr_settled_freeze_delay_sec && g_bp.orig_settled_freeze_saved && g_bp.dirty_settled_freeze) {
            (void)seh_write_f32(g_bp.addr_settled_freeze_delay_sec, g_bp.orig_settled_freeze_delay_sec);
            g_bp.dirty_settled_freeze = false;
        }
        if (g_bp.addr_static_freeze_timeout_sec && g_bp.orig_static_freeze_saved && g_bp.dirty_static_freeze) {
            (void)seh_write_f32(g_bp.addr_static_freeze_timeout_sec, g_bp.orig_static_freeze_timeout_sec);
            g_bp.dirty_static_freeze = false;
        }
        if (g_bp.addr_max_lin_speed_clamp && g_bp.orig_max_lin_speed_saved && g_bp.dirty_max_lin_speed) {
            (void)seh_write_f32(g_bp.addr_max_lin_speed_clamp, g_bp.orig_max_lin_speed_clamp);
            g_bp.dirty_max_lin_speed = false;
        }
        if (g_bp.addr_max_ang_speed_clamp && g_bp.orig_max_ang_speed_saved && g_bp.dirty_max_ang_speed) {
            (void)seh_write_f32(g_bp.addr_max_ang_speed_clamp, g_bp.orig_max_ang_speed_clamp);
            g_bp.dirty_max_ang_speed = false;
        }
        const bool was_grav_mod = g_bp.world_gravity_modified.exchange(false, std::memory_order_acq_rel);
        const bool was_grav_dirty = g_bp.world_gravity_dirty.load(std::memory_order_acquire);
        if ((was_grav_mod || was_grav_dirty) && g_bp.addr_physics_world && g_bp.addr_physics_world_mgr) {
            if (seh_physics_set_gravity(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr, 1.0f)) {
                g_bp.world_gravity_dirty.store(false, std::memory_order_release);
            } else {
                g_bp.world_gravity_dirty.store(true, std::memory_order_release);
            }
        }
    }

    havok_powers_runtime::reset();
    combat_anim_runtime::reset();
}

bool set_blood_settings(const BloodSettingsSnapshot& in, std::string& error) {
    if (in.wash_off_enabled) {
        error = "swim wash-off actor water state is unavailable on this build";
        return false;
    }
    if (in.player_only && in.npc_only) {
        error = "player_only and npc_only cannot both be true";
        return false;
    }
    auto check_opt = [&](float v, float lo, float hi, const char* msg) -> bool {
        if (!std::isfinite(v) || (std::fabs(v + 1.0f) > 1e-4f && (v < lo || v > hi))) {
            error = msg;
            return false;
        }
        return true;
    };
    if (!check_opt(in.blood_tint_r, 0.05f, 2.0f, "blood_tint_r must be -1.0 (vanilla) or in range [0.05, 2.0]")) return false;
    if (!check_opt(in.blood_tint_g, 0.05f, 2.0f, "blood_tint_g must be -1.0 (vanilla) or in range [0.05, 2.0]")) return false;
    if (!check_opt(in.blood_tint_b, 0.05f, 2.0f, "blood_tint_b must be -1.0 (vanilla) or in range [0.05, 2.0]")) return false;
    if (!check_opt(in.body_wet_gloss, 0.0f, 1.0f, "body_wet_gloss must be -1.0 (vanilla) or in range [0.0, 1.0]")) return false;
    if (!check_opt(in.body_stain_opacity, 0.2f, 2.5f, "body_stain_opacity must be -1.0 (vanilla) or in range [0.2, 2.5]")) return false;
    if (!check_opt(in.body_slope_sharpness, 0.0f, 1.0f, "body_slope_sharpness must be -1.0 (vanilla) or in range [0.0, 1.0]")) return false;
    if (!std::isfinite(in.body_blood_scale) || in.body_blood_scale < 0.25f || in.body_blood_scale > 3.0f) {
        error = "body_blood_scale out of range [0.25, 3.0]";
        return false;
    }
    if (in.multi_hit_blood_count < 1 || in.multi_hit_blood_count > 5) {
        error = "multi_hit_blood_count out of range [1, 5]";
        return false;
    }
    if (!std::isfinite(in.weapon_blood_lifetime_scale) ||
        in.weapon_blood_lifetime_scale < 0.5f || in.weapon_blood_lifetime_scale > 10.0f) {
        error = "weapon_blood_lifetime_scale out of range [0.5, 10.0]";
        return false;
    }
    if (!std::isfinite(in.weapon_blood_opacity_scale) ||
        in.weapon_blood_opacity_scale < 0.5f || in.weapon_blood_opacity_scale > 3.0f) {
        error = "weapon_blood_opacity_scale out of range [0.5, 3.0]";
        return false;
    }
    if (!std::isfinite(in.player_spatter_intensity) ||
        in.player_spatter_intensity < 0.2f || in.player_spatter_intensity > 3.0f) {
        error = "player_spatter_intensity out of range [0.2, 3.0]";
        return false;
    }
    if (!std::isfinite(in.player_blood_duration_sec) ||
        in.player_blood_duration_sec < 15.0f || in.player_blood_duration_sec > 300.0f) {
        error = "player_blood_duration_sec out of range [15.0, 300.0]";
        return false;
    }
    if (in.max_spawned_blood_pools < 32 || in.max_spawned_blood_pools > 256) {
        error = "max_spawned_blood_pools out of range [32, 256]";
        return false;
    }
    if (!std::isfinite(in.spawned_blood_scale) ||
        in.spawned_blood_scale < 0.15f || in.spawned_blood_scale > 2.5f) {
        error = "spawned_blood_scale out of range [0.15, 2.5]";
        return false;
    }
    const bool need_combat = in.player_attacker_spatter || in.spawn_hit_blood_pools ||
                             in.corpse_bleed_pools || in.arterial_spray_bursts || in.bloody_footprints;
    if (need_combat) {
        if (!ensure_blood_combat_triggers(error)) return false;
    } else {
        if (!ensure_blood_hooks(error)) return false;
    }
    auto norm_opt = [](float v) noexcept { return (std::fabs(v + 1.0f) <= 1e-4f) ? -1.0f : v; };
    g_bp.decal_lifetime_scale.store(std::clamp(in.decal_lifetime_scale, 0.05f, 100.0f), std::memory_order_release);
    g_bp.decal_fade_scale.store(std::clamp(in.decal_fade_scale, 0.05f, 20.0f), std::memory_order_release);
    g_bp.splatter_scale.store(std::clamp(in.splatter_scale, 0.05f, 10.0f), std::memory_order_release);
    g_bp.splatter_lifetime_scale.store(std::clamp(in.splatter_lifetime_scale, 0.05f, 100.0f), std::memory_order_release);
    g_bp.pool_scale.store(std::clamp(in.pool_scale, 0.05f, 10.0f), std::memory_order_release);
    g_bp.pool_lifetime_scale.store(std::clamp(in.pool_lifetime_scale, 0.1f, 30.0f), std::memory_order_release);
    g_bp.max_body_decals.store(std::clamp(in.max_body_decals, 6, 32), std::memory_order_release);
    g_bp.max_body_decals_explicit.store(true, std::memory_order_release);
    g_bp.droplet_count_scale.store(std::clamp(in.droplet_count_scale, 0.05f, 20.0f), std::memory_order_release);
    g_bp.spray_velocity_scale.store(std::clamp(in.spray_velocity_scale, 0.0f, 20.0f), std::memory_order_release);
    g_bp.gravity_scale.store(std::clamp(in.gravity_scale, -5.0f, 10.0f), std::memory_order_release);
    g_bp.sim_speed_scale.store(std::clamp(in.sim_speed_scale, 0.05f, 10.0f), std::memory_order_release);
    g_bp.opacity_scale.store(std::clamp(in.opacity_scale, 0.0f, 10.0f), std::memory_order_release);
    g_bp.decal_all_surfaces.store(in.decal_all_surfaces, std::memory_order_release);
    g_bp.wetness_duration_scale.store(std::clamp(in.wetness_duration_scale, 0.05f, 100.0f), std::memory_order_release);
    g_bp.wetness_user_set.store(std::fabs(in.wetness_duration_scale - 1.0f) > 1e-4f, std::memory_order_release);
    g_bp.crisp_blood_decals.store(in.crisp_blood_decals, std::memory_order_release);
    g_bp.blood_tint_r.store(norm_opt(in.blood_tint_r), std::memory_order_release);
    g_bp.blood_tint_g.store(norm_opt(in.blood_tint_g), std::memory_order_release);
    g_bp.blood_tint_b.store(norm_opt(in.blood_tint_b), std::memory_order_release);
    g_bp.body_wet_gloss.store(norm_opt(in.body_wet_gloss), std::memory_order_release);
    g_bp.body_stain_opacity.store(norm_opt(in.body_stain_opacity), std::memory_order_release);
    g_bp.body_slope_sharpness.store(norm_opt(in.body_slope_sharpness), std::memory_order_release);
    g_bp.body_blood_scale.store(std::clamp(in.body_blood_scale, 0.25f, 3.0f), std::memory_order_release);
    g_bp.unlimited_blood_pools.store(in.unlimited_blood_pools, std::memory_order_release);
    g_bp.multi_hit_blood_count.store(in.multi_hit_blood_count, std::memory_order_release);
    {
        SrwExclusiveGuard dlk(g_bp.data_lock);
        g_bp.player_only.store(in.player_only, std::memory_order_release);
        g_bp.npc_only.store(in.npc_only, std::memory_order_release);
        sync_multi_hit_blood_count_locked();
    }
    g_bp.weapon_blood_lifetime_scale.store(in.weapon_blood_lifetime_scale, std::memory_order_release);
    g_bp.weapon_blood_opacity_scale.store(in.weapon_blood_opacity_scale, std::memory_order_release);
    g_bp.player_attacker_spatter.store(in.player_attacker_spatter, std::memory_order_release);
    g_bp.player_spatter_intensity.store(in.player_spatter_intensity, std::memory_order_release);
    g_bp.player_blood_duration_sec.store(in.player_blood_duration_sec, std::memory_order_release);
    g_bp.spawn_hit_blood_pools.store(in.spawn_hit_blood_pools, std::memory_order_release);
    g_bp.corpse_bleed_pools.store(in.corpse_bleed_pools, std::memory_order_release);
    g_bp.arterial_spray_bursts.store(in.arterial_spray_bursts, std::memory_order_release);
    g_bp.bloody_footprints.store(in.bloody_footprints, std::memory_order_release);
    g_bp.max_spawned_blood_pools.store(in.max_spawned_blood_pools, std::memory_order_release);
    g_bp.spawned_blood_scale.store(in.spawned_blood_scale, std::memory_order_release);
    return true;
}

bool set_decal_lifetime_scale(float scale, std::string& error) {
    const float clamped = std::clamp(scale, 0.05f, 100.0f);
    if ((std::fabs(clamped - 1.0f) > 1e-4f ||
         std::fabs(g_bp.decal_lifetime_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.decal_lifetime_scale.store(clamped, std::memory_order_release);
    return true;
}
bool set_decal_fade_scale(float scale, std::string& error) {
    const float clamped = std::clamp(scale, 0.05f, 20.0f);
    if ((std::fabs(clamped - 1.0f) > 1e-4f ||
         std::fabs(g_bp.decal_fade_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.decal_fade_scale.store(clamped, std::memory_order_release);
    return true;
}
bool set_splatter_scale(float scale, std::string& error) {
    const float clamped = std::clamp(scale, 0.05f, 10.0f);
    if ((std::fabs(clamped - 1.0f) > 1e-4f ||
         std::fabs(g_bp.splatter_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.splatter_scale.store(clamped, std::memory_order_release);
    return true;
}
bool set_splatter_lifetime_scale(float scale, std::string& error) {
    const float clamped = std::clamp(scale, 0.05f, 100.0f);
    if ((std::fabs(clamped - 1.0f) > 1e-4f ||
         std::fabs(g_bp.splatter_lifetime_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.splatter_lifetime_scale.store(clamped, std::memory_order_release);
    return true;
}
bool set_pool_scale(float scale, std::string& error) {
    const float clamped = std::clamp(scale, 0.05f, 10.0f);
    if ((std::fabs(clamped - 1.0f) > 1e-4f ||
         std::fabs(g_bp.pool_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.pool_scale.store(clamped, std::memory_order_release);
    return true;
}
bool set_pool_lifetime_scale(float scale, std::string& error) {
    const float clamped = std::clamp(scale, 0.1f, 30.0f);
    if ((std::fabs(clamped - 1.0f) > 1e-4f ||
         std::fabs(g_bp.pool_lifetime_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.pool_lifetime_scale.store(clamped, std::memory_order_release);
    return true;
}
bool set_max_body_decals(int32_t count, std::string& error) {
    if (count < 6 || count > 32) {
        error = "max_body_decals out of range [6, 32]";
        return false;
    }
    const int32_t orig_cap = g_bp.orig_decal_cap.load(std::memory_order_acquire);
    if ((count != orig_cap || g_bp.max_body_decals.load(std::memory_order_acquire) != orig_cap) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.max_body_decals.store(count, std::memory_order_release);
    // Supplying the minimum explicitly must not select automatic expansion to 24.
    g_bp.max_body_decals_explicit.store(true, std::memory_order_release);
    return true;
}
bool set_blood_player_only(bool enabled, std::string& error) {
    if (enabled && g_bp.npc_only.load(std::memory_order_acquire)) {
        error = "player_only and npc_only cannot both be true";
        return false;
    }
    if ((enabled || g_bp.player_only.load(std::memory_order_acquire)) && !ensure_blood_hooks(error)) {
        return false;
    }
    if (g_bp.player_only.exchange(enabled, std::memory_order_acq_rel) != enabled) {
        SrwExclusiveGuard dlk(g_bp.data_lock);
        sync_multi_hit_blood_count_locked();
    }
    return true;
}
bool set_blood_npc_only(bool enabled, std::string& error) {
    if (enabled && g_bp.player_only.load(std::memory_order_acquire)) {
        error = "player_only and npc_only cannot both be true";
        return false;
    }
    if ((enabled || g_bp.npc_only.load(std::memory_order_acquire)) && !ensure_blood_hooks(error)) {
        return false;
    }
    if (g_bp.npc_only.exchange(enabled, std::memory_order_acq_rel) != enabled) {
        SrwExclusiveGuard dlk(g_bp.data_lock);
        sync_multi_hit_blood_count_locked();
    }
    return true;
}
bool set_blood_wash_off(bool enabled, std::string& error) {
    if (enabled) {
        error = "swim wash-off actor water state is unavailable on this build";
        return false;
    }
    return true;
}
bool set_decal_lifetime_hook_scale(float scale, std::string& error) {
    const float clamped = std::clamp(scale, 0.05f, 100.0f);
    if ((std::fabs(clamped - 1.0f) > 1e-4f ||
         std::fabs(g_bp.decal_hook_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.decal_hook_scale.store(clamped, std::memory_order_release);
    return true;
}
bool set_splatter_hook_scale(float scale, std::string& error) {
    const float clamped = std::clamp(scale, 0.05f, 10.0f);
    if ((std::fabs(clamped - 1.0f) > 1e-4f ||
         std::fabs(g_bp.splatter_hook_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.splatter_hook_scale.store(clamped, std::memory_order_release);
    return true;
}
bool set_blood_droplet_count_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.05f || scale > 20.0f) {
        error = "droplet_count_scale out of range [0.05, 20.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.droplet_count_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.droplet_count_scale.store(scale, std::memory_order_release);
    return true;
}
float get_blood_droplet_count_scale() noexcept {
    return g_bp.droplet_count_scale.load(std::memory_order_acquire);
}
bool set_blood_spray_velocity_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.0f || scale > 20.0f) {
        error = "spray_velocity_scale out of range [0.0, 20.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.spray_velocity_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.spray_velocity_scale.store(scale, std::memory_order_release);
    return true;
}
float get_blood_spray_velocity_scale() noexcept {
    return g_bp.spray_velocity_scale.load(std::memory_order_acquire);
}
bool set_blood_gravity_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < -5.0f || scale > 10.0f) {
        error = "blood gravity_scale out of range [-5.0, 10.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.gravity_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.gravity_scale.store(scale, std::memory_order_release);
    return true;
}
float get_blood_gravity_scale() noexcept {
    return g_bp.gravity_scale.load(std::memory_order_acquire);
}
bool set_blood_sim_speed_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.05f || scale > 10.0f) {
        error = "sim_speed_scale out of range [0.05, 10.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.sim_speed_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.sim_speed_scale.store(scale, std::memory_order_release);
    return true;
}
float get_blood_sim_speed_scale() noexcept {
    return g_bp.sim_speed_scale.load(std::memory_order_acquire);
}
bool set_blood_opacity_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.0f || scale > 10.0f) {
        error = "opacity_scale out of range [0.0, 10.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.opacity_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.opacity_scale.store(scale, std::memory_order_release);
    return true;
}
float get_blood_opacity_scale() noexcept {
    return g_bp.opacity_scale.load(std::memory_order_acquire);
}
bool set_blood_decal_all_surfaces(bool enabled, std::string& error) {
    if ((enabled || g_bp.decal_all_surfaces.load(std::memory_order_acquire)) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.decal_all_surfaces.store(enabled, std::memory_order_release);
    return true;
}
bool get_blood_decal_all_surfaces() noexcept {
    return g_bp.decal_all_surfaces.load(std::memory_order_acquire);
}
bool set_blood_wetness_duration_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.05f || scale > 100.0f) {
        error = "wetness_duration_scale out of range [0.05, 100.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.wetness_duration_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.wetness_duration_scale.store(scale, std::memory_order_release);
    g_bp.wetness_user_set.store(std::fabs(scale - 1.0f) > 1e-4f, std::memory_order_release);
    return true;
}
float get_blood_wetness_duration_scale() noexcept {
    return g_bp.wetness_duration_scale.load(std::memory_order_acquire);
}
bool set_blood_crisp_decals(bool enabled, std::string& error) {
    if ((enabled || g_bp.crisp_blood_decals.load(std::memory_order_acquire)) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.crisp_blood_decals.store(enabled, std::memory_order_release);
    return true;
}
bool get_blood_crisp_decals() noexcept {
    return g_bp.crisp_blood_decals.load(std::memory_order_acquire);
}
bool set_blood_tint_r(float value, std::string& error) {
    if (!std::isfinite(value) || (std::fabs(value + 1.0f) > 1e-4f && (value < 0.05f || value > 2.0f))) {
        error = "blood_tint_r must be -1.0 (vanilla) or in range [0.05, 2.0]";
        return false;
    }
    const float norm = (std::fabs(value + 1.0f) <= 1e-4f) ? -1.0f : value;
    if ((norm >= 0.0f || g_bp.blood_tint_r.load(std::memory_order_acquire) >= 0.0f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.blood_tint_r.store(norm, std::memory_order_release);
    return true;
}
float get_blood_tint_r() noexcept {
    return g_bp.blood_tint_r.load(std::memory_order_acquire);
}
bool set_blood_tint_g(float value, std::string& error) {
    if (!std::isfinite(value) || (std::fabs(value + 1.0f) > 1e-4f && (value < 0.05f || value > 2.0f))) {
        error = "blood_tint_g must be -1.0 (vanilla) or in range [0.05, 2.0]";
        return false;
    }
    const float norm = (std::fabs(value + 1.0f) <= 1e-4f) ? -1.0f : value;
    if ((norm >= 0.0f || g_bp.blood_tint_g.load(std::memory_order_acquire) >= 0.0f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.blood_tint_g.store(norm, std::memory_order_release);
    return true;
}
float get_blood_tint_g() noexcept {
    return g_bp.blood_tint_g.load(std::memory_order_acquire);
}
bool set_blood_tint_b(float value, std::string& error) {
    if (!std::isfinite(value) || (std::fabs(value + 1.0f) > 1e-4f && (value < 0.05f || value > 2.0f))) {
        error = "blood_tint_b must be -1.0 (vanilla) or in range [0.05, 2.0]";
        return false;
    }
    const float norm = (std::fabs(value + 1.0f) <= 1e-4f) ? -1.0f : value;
    if ((norm >= 0.0f || g_bp.blood_tint_b.load(std::memory_order_acquire) >= 0.0f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.blood_tint_b.store(norm, std::memory_order_release);
    return true;
}
float get_blood_tint_b() noexcept {
    return g_bp.blood_tint_b.load(std::memory_order_acquire);
}
bool set_blood_body_wet_gloss(float value, std::string& error) {
    if (!std::isfinite(value) || (std::fabs(value + 1.0f) > 1e-4f && (value < 0.0f || value > 1.0f))) {
        error = "body_wet_gloss must be -1.0 (vanilla) or in range [0.0, 1.0]";
        return false;
    }
    const float norm = (std::fabs(value + 1.0f) <= 1e-4f) ? -1.0f : value;
    if ((norm >= 0.0f || g_bp.body_wet_gloss.load(std::memory_order_acquire) >= 0.0f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.body_wet_gloss.store(norm, std::memory_order_release);
    return true;
}
float get_blood_body_wet_gloss() noexcept {
    return g_bp.body_wet_gloss.load(std::memory_order_acquire);
}
bool set_blood_body_stain_opacity(float value, std::string& error) {
    if (!std::isfinite(value) || (std::fabs(value + 1.0f) > 1e-4f && (value < 0.2f || value > 2.5f))) {
        error = "body_stain_opacity must be -1.0 (vanilla) or in range [0.2, 2.5]";
        return false;
    }
    const float norm = (std::fabs(value + 1.0f) <= 1e-4f) ? -1.0f : value;
    if ((norm >= 0.0f || g_bp.body_stain_opacity.load(std::memory_order_acquire) >= 0.0f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.body_stain_opacity.store(norm, std::memory_order_release);
    return true;
}
float get_blood_body_stain_opacity() noexcept {
    return g_bp.body_stain_opacity.load(std::memory_order_acquire);
}
bool set_blood_body_slope_sharpness(float value, std::string& error) {
    if (!std::isfinite(value) || (std::fabs(value + 1.0f) > 1e-4f && (value < 0.0f || value > 1.0f))) {
        error = "body_slope_sharpness must be -1.0 (vanilla) or in range [0.0, 1.0]";
        return false;
    }
    const float norm = (std::fabs(value + 1.0f) <= 1e-4f) ? -1.0f : value;
    if ((norm >= 0.0f || g_bp.body_slope_sharpness.load(std::memory_order_acquire) >= 0.0f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.body_slope_sharpness.store(norm, std::memory_order_release);
    return true;
}
float get_blood_body_slope_sharpness() noexcept {
    return g_bp.body_slope_sharpness.load(std::memory_order_acquire);
}
bool set_blood_body_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.25f || scale > 3.0f) {
        error = "body_blood_scale out of range [0.25, 3.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.body_blood_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.body_blood_scale.store(scale, std::memory_order_release);
    return true;
}
float get_blood_body_scale() noexcept {
    return g_bp.body_blood_scale.load(std::memory_order_acquire);
}
bool set_blood_unlimited_pools(bool enabled, std::string& error) {
    if ((enabled || g_bp.unlimited_blood_pools.load(std::memory_order_acquire)) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.unlimited_blood_pools.store(enabled, std::memory_order_release);
    return true;
}
bool get_blood_unlimited_pools() noexcept {
    return g_bp.unlimited_blood_pools.load(std::memory_order_acquire);
}
bool set_blood_multi_hit_count(int32_t count, std::string& error) {
    if (count < 1 || count > 5) {
        error = "multi_hit_blood_count out of range [1, 5]";
        return false;
    }
    if ((count != 3 || g_bp.multi_hit_blood_count.load(std::memory_order_acquire) != 3) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.multi_hit_blood_count.store(count, std::memory_order_release);
    SrwExclusiveGuard dlk(g_bp.data_lock);
    sync_multi_hit_blood_count_locked();
    return true;
}
int32_t get_blood_multi_hit_count() noexcept {
    return g_bp.multi_hit_blood_count.load(std::memory_order_acquire);
}
bool set_blood_weapon_lifetime_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.5f || scale > 10.0f) {
        error = "weapon_blood_lifetime_scale out of range [0.5, 10.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.weapon_blood_lifetime_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.weapon_blood_lifetime_scale.store(scale, std::memory_order_release);
    return true;
}
float get_blood_weapon_lifetime_scale() noexcept {
    return g_bp.weapon_blood_lifetime_scale.load(std::memory_order_acquire);
}
bool set_blood_weapon_opacity_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.5f || scale > 3.0f) {
        error = "weapon_blood_opacity_scale out of range [0.5, 3.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.weapon_blood_opacity_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.weapon_blood_opacity_scale.store(scale, std::memory_order_release);
    return true;
}
float get_blood_weapon_opacity_scale() noexcept {
    return g_bp.weapon_blood_opacity_scale.load(std::memory_order_acquire);
}
bool set_blood_player_attacker_spatter(bool enabled, std::string& error) {
    if (enabled && !ensure_blood_combat_triggers(error)) return false;
    g_bp.player_attacker_spatter.store(enabled, std::memory_order_release);
    return true;
}
bool get_blood_player_attacker_spatter() noexcept {
    return g_bp.player_attacker_spatter.load(std::memory_order_acquire);
}
bool set_blood_player_spatter_intensity(float intensity, std::string& error) {
    if (!std::isfinite(intensity) || intensity < 0.2f || intensity > 3.0f) {
        error = "player_spatter_intensity out of range [0.2, 3.0]";
        return false;
    }
    if ((std::fabs(intensity - 1.0f) > 1e-4f ||
         std::fabs(g_bp.player_spatter_intensity.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.player_spatter_intensity.store(intensity, std::memory_order_release);
    return true;
}
float get_blood_player_spatter_intensity() noexcept {
    return g_bp.player_spatter_intensity.load(std::memory_order_acquire);
}
bool set_blood_player_duration_sec(float sec, std::string& error) {
    if (!std::isfinite(sec) || sec < 15.0f || sec > 300.0f) {
        error = "player_blood_duration_sec out of range [15.0, 300.0]";
        return false;
    }
    if ((std::fabs(sec - 90.0f) > 1e-3f ||
         std::fabs(g_bp.player_blood_duration_sec.load(std::memory_order_acquire) - 90.0f) > 1e-3f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.player_blood_duration_sec.store(sec, std::memory_order_release);
    return true;
}
float get_blood_player_duration_sec() noexcept {
    return g_bp.player_blood_duration_sec.load(std::memory_order_acquire);
}
bool set_blood_spawn_hit_pools(bool enabled, std::string& error) {
    if (enabled && !ensure_blood_combat_triggers(error)) return false;
    g_bp.spawn_hit_blood_pools.store(enabled, std::memory_order_release);
    return true;
}
bool get_blood_spawn_hit_pools() noexcept {
    return g_bp.spawn_hit_blood_pools.load(std::memory_order_acquire);
}
bool set_blood_corpse_bleed_pools(bool enabled, std::string& error) {
    if (enabled && !ensure_blood_combat_triggers(error)) return false;
    g_bp.corpse_bleed_pools.store(enabled, std::memory_order_release);
    return true;
}
bool get_blood_corpse_bleed_pools() noexcept {
    return g_bp.corpse_bleed_pools.load(std::memory_order_acquire);
}
bool set_blood_arterial_spray_bursts(bool enabled, std::string& error) {
    if (enabled && !ensure_blood_combat_triggers(error)) return false;
    g_bp.arterial_spray_bursts.store(enabled, std::memory_order_release);
    return true;
}
bool get_blood_arterial_spray_bursts() noexcept {
    return g_bp.arterial_spray_bursts.load(std::memory_order_acquire);
}
bool set_blood_footprints(bool enabled, std::string& error) {
    if (enabled && !ensure_blood_combat_triggers(error)) return false;
    g_bp.bloody_footprints.store(enabled, std::memory_order_release);
    if (!enabled) {
        std::lock_guard<std::mutex> lk(g_bp.blood_vfx_mutex);
        g_bp.footprint_steps_remaining = 0u;
        g_bp.footprint_total_steps = 0u;
        g_bp.footprint_next_stride = 0.64f;
        g_bp.footprint_has_last_pos = false;
    }
    return true;
}
bool get_blood_footprints() noexcept {
    return g_bp.bloody_footprints.load(std::memory_order_acquire);
}
bool set_blood_max_spawned_pools(int32_t count, std::string& error) {
    if (count < 32 || count > 256) {
        error = "max_spawned_blood_pools out of range [32, 256]";
        return false;
    }
    if ((count != 128 || g_bp.max_spawned_blood_pools.load(std::memory_order_acquire) != 128) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.max_spawned_blood_pools.store(count, std::memory_order_release);
    return true;
}
int32_t get_blood_max_spawned_pools() noexcept {
    return g_bp.max_spawned_blood_pools.load(std::memory_order_acquire);
}
bool set_blood_spawned_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.15f || scale > 2.5f) {
        error = "spawned_blood_scale out of range [0.15, 2.5]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.spawned_blood_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_blood_hooks(error)) {
        return false;
    }
    g_bp.spawned_blood_scale.store(scale, std::memory_order_release);
    return true;
}
float get_blood_spawned_scale() noexcept {
    return g_bp.spawned_blood_scale.load(std::memory_order_acquire);
}
bool clear_spawned_blood(std::string&) {
    const DWORD ftid = g_bp.frame_tid.load(std::memory_order_acquire);
    if (ftid != 0u && ::GetCurrentThreadId() == ftid && vfx_runtime::last_scene_ptr() != 0u) {
        clear_all_spawned_blood_internal(true);
    } else {
        g_bp.clear_spawned_blood_requested.store(true, std::memory_order_release);
    }
    return true;
}
bool clean_player_blood(std::string&) {
    {
        std::lock_guard<std::mutex> lk(g_bp.player_spatter_mutex);
        g_bp.pending_player_spatters.clear();
        g_bp.pending_player_spatter_count.store(0u, std::memory_order_release);
    }
    g_bp.clean_player_blood_until_ms.store(steady_ms_now() + 1500ULL, std::memory_order_release);
    return true;
}

void get_blood_settings(BloodSettingsSnapshot& out) noexcept {
    out.decal_lifetime_scale = g_bp.decal_lifetime_scale.load(std::memory_order_acquire);
    out.decal_fade_scale = g_bp.decal_fade_scale.load(std::memory_order_acquire);
    out.splatter_scale = g_bp.splatter_scale.load(std::memory_order_acquire);
    out.splatter_lifetime_scale = g_bp.splatter_lifetime_scale.load(std::memory_order_acquire);
    out.pool_scale = g_bp.pool_scale.load(std::memory_order_acquire);
    out.pool_lifetime_scale = g_bp.pool_lifetime_scale.load(std::memory_order_acquire);
    out.max_body_decals = g_bp.max_body_decals.load(std::memory_order_acquire);
    out.droplet_count_scale = g_bp.droplet_count_scale.load(std::memory_order_acquire);
    out.spray_velocity_scale = g_bp.spray_velocity_scale.load(std::memory_order_acquire);
    out.gravity_scale = g_bp.gravity_scale.load(std::memory_order_acquire);
    out.sim_speed_scale = g_bp.sim_speed_scale.load(std::memory_order_acquire);
    out.opacity_scale = g_bp.opacity_scale.load(std::memory_order_acquire);
    out.decal_all_surfaces = g_bp.decal_all_surfaces.load(std::memory_order_acquire);
    out.wetness_duration_scale = g_bp.wetness_duration_scale.load(std::memory_order_acquire);
    out.player_only = g_bp.player_only.load(std::memory_order_acquire);
    out.npc_only = g_bp.npc_only.load(std::memory_order_acquire);
    out.wash_off_enabled = false;
    out.wash_off_available = false;
    out.hooks_ready = g_bp.blood_ready;
    out.active_decals_observed = g_bp.active_decals_observed.load(std::memory_order_relaxed);
    out.body_decals_created = g_bp.body_decals_created.load(std::memory_order_relaxed);
    out.blood_effects_matched = g_bp.blood_effects_matched.load(std::memory_order_relaxed);
    out.ground_decals_matched = g_bp.ground_decals_matched.load(std::memory_order_relaxed);
    out.decal_emitters_extended = g_bp.decal_emitters_extended.load(std::memory_order_relaxed);
    out.crisp_blood_decals = g_bp.crisp_blood_decals.load(std::memory_order_acquire);
    out.blood_tint_r = g_bp.blood_tint_r.load(std::memory_order_acquire);
    out.blood_tint_g = g_bp.blood_tint_g.load(std::memory_order_acquire);
    out.blood_tint_b = g_bp.blood_tint_b.load(std::memory_order_acquire);
    out.body_wet_gloss = g_bp.body_wet_gloss.load(std::memory_order_acquire);
    out.body_stain_opacity = g_bp.body_stain_opacity.load(std::memory_order_acquire);
    out.body_slope_sharpness = g_bp.body_slope_sharpness.load(std::memory_order_acquire);
    out.body_blood_scale = g_bp.body_blood_scale.load(std::memory_order_acquire);
    out.body_blood_instances_tuned = g_bp.body_blood_instances_tuned.load(std::memory_order_relaxed);
    out.unlimited_blood_pools = g_bp.unlimited_blood_pools.load(std::memory_order_acquire);
    out.multi_hit_blood_count = g_bp.multi_hit_blood_count.load(std::memory_order_acquire);
    out.weapon_blood_lifetime_scale = g_bp.weapon_blood_lifetime_scale.load(std::memory_order_acquire);
    out.weapon_blood_opacity_scale = g_bp.weapon_blood_opacity_scale.load(std::memory_order_acquire);
    out.player_attacker_spatter = g_bp.player_attacker_spatter.load(std::memory_order_acquire);
    out.player_spatter_intensity = g_bp.player_spatter_intensity.load(std::memory_order_acquire);
    out.player_blood_duration_sec = g_bp.player_blood_duration_sec.load(std::memory_order_acquire);
    out.spawn_hit_blood_pools = g_bp.spawn_hit_blood_pools.load(std::memory_order_acquire);
    out.corpse_bleed_pools = g_bp.corpse_bleed_pools.load(std::memory_order_acquire);
    out.arterial_spray_bursts = g_bp.arterial_spray_bursts.load(std::memory_order_acquire);
    out.bloody_footprints = g_bp.bloody_footprints.load(std::memory_order_acquire);
    out.max_spawned_blood_pools = g_bp.max_spawned_blood_pools.load(std::memory_order_acquire);
    out.spawned_blood_scale = g_bp.spawned_blood_scale.load(std::memory_order_acquire);
    out.spawned_blood_active = g_bp.spawned_blood_active.load(std::memory_order_relaxed);
    out.spawned_blood_total = g_bp.spawned_blood_total.load(std::memory_order_relaxed);
    out.player_spatters_applied = g_bp.player_spatters_applied.load(std::memory_order_relaxed);
    out.pool_evictions_blocked = g_bp.pool_evictions_blocked.load(std::memory_order_relaxed);
    out.popin_refreshes = g_bp.popin_refreshes.load(std::memory_order_relaxed);
    out.footprints_spawned = g_bp.footprints_spawned.load(std::memory_order_relaxed);
}

bool reset_blood(std::string& error) {
    g_bp.decal_lifetime_scale.store(1.0f, std::memory_order_release);
    g_bp.decal_fade_scale.store(1.0f, std::memory_order_release);
    g_bp.splatter_scale.store(1.0f, std::memory_order_release);
    g_bp.splatter_lifetime_scale.store(1.0f, std::memory_order_release);
    g_bp.pool_scale.store(1.0f, std::memory_order_release);
    g_bp.pool_lifetime_scale.store(1.0f, std::memory_order_release);
    g_bp.max_body_decals.store(g_bp.orig_decal_cap.load(std::memory_order_acquire), std::memory_order_release);
    g_bp.max_body_decals_explicit.store(false, std::memory_order_release);
    g_bp.decal_hook_scale.store(1.0f, std::memory_order_release);
    g_bp.splatter_hook_scale.store(1.0f, std::memory_order_release);
    g_bp.droplet_count_scale.store(1.0f, std::memory_order_release);
    g_bp.spray_velocity_scale.store(1.0f, std::memory_order_release);
    g_bp.gravity_scale.store(1.0f, std::memory_order_release);
    g_bp.sim_speed_scale.store(1.0f, std::memory_order_release);
    g_bp.opacity_scale.store(1.0f, std::memory_order_release);
    g_bp.decal_all_surfaces.store(false, std::memory_order_release);
    g_bp.wetness_duration_scale.store(1.0f, std::memory_order_release);
    g_bp.wetness_user_set.store(false, std::memory_order_release);
    g_bp.crisp_blood_decals.store(false, std::memory_order_release);
    g_bp.blood_tint_r.store(-1.0f, std::memory_order_release);
    g_bp.blood_tint_g.store(-1.0f, std::memory_order_release);
    g_bp.blood_tint_b.store(-1.0f, std::memory_order_release);
    g_bp.body_wet_gloss.store(-1.0f, std::memory_order_release);
    g_bp.body_stain_opacity.store(-1.0f, std::memory_order_release);
    g_bp.body_slope_sharpness.store(-1.0f, std::memory_order_release);
    g_bp.body_blood_scale.store(1.0f, std::memory_order_release);
    g_bp.unlimited_blood_pools.store(false, std::memory_order_release);
    g_bp.multi_hit_blood_count.store(3, std::memory_order_release);
    {
        SrwExclusiveGuard dlk(g_bp.data_lock);
        restore_multi_hit_blood_count_locked();
    }
    g_bp.weapon_blood_lifetime_scale.store(1.0f, std::memory_order_release);
    g_bp.weapon_blood_opacity_scale.store(1.0f, std::memory_order_release);
    g_bp.player_attacker_spatter.store(false, std::memory_order_release);
    g_bp.player_spatter_intensity.store(1.0f, std::memory_order_release);
    g_bp.player_blood_duration_sec.store(90.0f, std::memory_order_release);
    g_bp.spawn_hit_blood_pools.store(false, std::memory_order_release);
    g_bp.corpse_bleed_pools.store(false, std::memory_order_release);
    g_bp.arterial_spray_bursts.store(false, std::memory_order_release);
    g_bp.bloody_footprints.store(false, std::memory_order_release);
    g_bp.logged_footprint_emitter_init.store(false, std::memory_order_release);
    g_bp.max_spawned_blood_pools.store(128, std::memory_order_release);
    g_bp.spawned_blood_scale.store(1.0f, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lk(g_bp.blood_vfx_mutex);
        g_bp.footprint_steps_remaining = 0u;
        g_bp.footprint_total_steps = 0u;
        g_bp.footprint_next_stride = 0.64f;
        g_bp.footprint_has_last_pos = false;
    }
    g_bp.player_only.store(false, std::memory_order_release);
    g_bp.npc_only.store(false, std::memory_order_release);
    (void)clear_spawned_blood(error);
    (void)clean_player_blood(error);
    return true;
}

bool set_destruction(const DestructionSettingsSnapshot& in, std::string& error) {
    if (!std::isfinite(in.debris_gravity_factor) ||
        in.debris_gravity_factor < -5.0f || in.debris_gravity_factor > 10.0f) {
        error = "debris_gravity_factor out of range [-5.0, 10.0]";
        return false;
    }
    if (!std::isfinite(in.debris_linear_damping) ||
        in.debris_linear_damping < -1.0f || in.debris_linear_damping > 50.0f) {
        error = "debris_linear_damping out of range [-1.0, 50.0]";
        return false;
    }
    if (!std::isfinite(in.debris_angular_damping) ||
        in.debris_angular_damping < -1.0f || in.debris_angular_damping > 50.0f) {
        error = "debris_angular_damping out of range [-1.0, 50.0]";
        return false;
    }
    if (!std::isfinite(in.debris_mass) ||
        (in.debris_mass > 0.0f && (in.debris_mass < 0.5f || in.debris_mass > 500.0f)) ||
        (in.debris_mass <= 0.0f && std::fabs(in.debris_mass + 1.0f) > 1e-4f)) {
        error = "debris_mass must be -1.0 (vanilla) or in range [0.5, 500.0]";
        return false;
    }
    if (!std::isfinite(in.destruction_damage_scale) ||
        in.destruction_damage_scale < 0.1f || in.destruction_damage_scale > 100.0f) {
        error = "destruction_damage_scale out of range [0.1, 100.0]";
        return false;
    }
    if (!std::isfinite(in.chain_reaction_scale) ||
        in.chain_reaction_scale < 0.1f || in.chain_reaction_scale > 20.0f) {
        error = "chain_reaction_scale out of range [0.1, 20.0]";
        return false;
    }
    if (!std::isfinite(in.debris_restitution) ||
        (in.debris_restitution >= 0.0f && in.debris_restitution > 0.98f) ||
        (in.debris_restitution < 0.0f && std::fabs(in.debris_restitution + 1.0f) > 1e-4f)) {
        error = "debris_restitution must be -1.0 (vanilla) or in range [0.0, 0.98]";
        return false;
    }
    if (!std::isfinite(in.debris_friction) ||
        (in.debris_friction >= 0.0f && in.debris_friction > 4.0f) ||
        (in.debris_friction < 0.0f && std::fabs(in.debris_friction + 1.0f) > 1e-4f)) {
        error = "debris_friction must be -1.0 (vanilla) or in range [0.0, 4.0]";
        return false;
    }
    if (!std::isfinite(in.debris_max_linear_speed) ||
        (in.debris_max_linear_speed > 0.0f &&
         (in.debris_max_linear_speed < 1.0f || in.debris_max_linear_speed > 500.0f)) ||
        (in.debris_max_linear_speed <= 0.0f && std::fabs(in.debris_max_linear_speed + 1.0f) > 1e-4f)) {
        error = "debris_max_linear_speed must be -1.0 (vanilla) or in range [1.0, 500.0]";
        return false;
    }
    if (!std::isfinite(in.debris_max_angular_speed) ||
        (in.debris_max_angular_speed > 0.0f &&
         (in.debris_max_angular_speed < 1.0f || in.debris_max_angular_speed > 500.0f)) ||
        (in.debris_max_angular_speed <= 0.0f && std::fabs(in.debris_max_angular_speed + 1.0f) > 1e-4f)) {
        error = "debris_max_angular_speed must be -1.0 (vanilla) or in range [1.0, 500.0]";
        return false;
    }
    if (!std::isfinite(in.debris_density) ||
        (in.debris_density > 0.0f && (in.debris_density < 0.01f || in.debris_density > 100.0f)) ||
        (in.debris_density <= 0.0f && std::fabs(in.debris_density + 1.0f) > 1e-4f)) {
        error = "debris_density must be -1.0 (vanilla) or in range [0.01, 100.0]";
        return false;
    }
    if (in.unlock_disabled_destructibles < 0 || in.unlock_disabled_destructibles > 2) {
        error = "unlock_disabled_destructibles out of range [0, 2]";
        return false;
    }
    if (in.air_density >= 0.0f || havok_powers_runtime::get_air_density() >= 0.0f) {
        if (!havok_powers_runtime::set_air_density(in.air_density, error)) return false;
    }

    const bool need_debris_phys =
        std::fabs(in.debris_gravity_factor - 1.0f) > 1e-4f ||
        in.debris_linear_damping >= 0.0f || in.debris_angular_damping >= 0.0f ||
        in.debris_mass > 0.0f || in.debris_restitution >= 0.0f ||
        in.debris_friction >= 0.0f || in.debris_max_linear_speed > 0.0f ||
        in.debris_max_angular_speed > 0.0f || in.debris_density > 0.0f;
    {
        std::string ignored;
        if (need_debris_phys || std::fabs(in.contact_break_scale - 1.0f) > 1e-3f ||
            std::fabs(in.debris_scatter_scale - 1.0f) > 1e-3f) {
            (void)ensure_destruction_fx_hooks(ignored);
        }
        if (need_debris_phys || std::fabs(in.debris_scatter_scale - 1.0f) > 1e-3f) {
            (void)ensure_physics_world_ready(ignored);
        }
        if (in.one_hit_destroy || in.easy_shatter || in.fragility > 0 ||
            in.persistent || in.full_physics_debris ||
            std::fabs(in.destruction_damage_scale - 1.0f) > 1e-3f) {
            (void)ensure_breakable_hook(ignored);
        }
        if (in.one_hit_destroy || in.persistent || in.full_physics_debris ||
            in.fragility > 0 || std::fabs(in.destruction_damage_scale - 1.0f) > 1e-3f) {
            (void)ensure_prop_hp_hooks(ignored);
        }
        if (in.one_hit_destroy || std::fabs(in.chain_reaction_scale - 1.0f) > 1e-3f) {
            (void)ensure_chain_reaction_hooks(ignored);
        }
        if (in.unlock_disabled_destructibles > 0) {
            if (!ensure_unlock_disabled_hooks(error)) return false;
        }
    }

    g_bp.destruction_fragility.store(std::clamp(in.fragility, 0, 10), std::memory_order_release);
    g_bp.destruction_easy_shatter.store(in.easy_shatter, std::memory_order_release);
    g_bp.destruction_contact_break_scale.store(
        std::clamp(in.contact_break_scale, 0.05f, 20.0f), std::memory_order_release);
    g_bp.destruction_debris_scatter_scale.store(
        std::clamp(in.debris_scatter_scale, 0.0f, 10.0f), std::memory_order_release);
    g_bp.destruction_damage_scale.store(in.destruction_damage_scale, std::memory_order_release);
    g_bp.destruction_one_hit_destroy.store(in.one_hit_destroy, std::memory_order_release);
    g_bp.destruction_chain_reaction_scale.store(in.chain_reaction_scale, std::memory_order_release);
    g_bp.debris_gravity_factor.store(in.debris_gravity_factor, std::memory_order_release);
    g_bp.debris_linear_damping.store(in.debris_linear_damping, std::memory_order_release);
    g_bp.debris_angular_damping.store(in.debris_angular_damping, std::memory_order_release);
    g_bp.debris_mass.store(in.debris_mass > 0.0f ? in.debris_mass : -1.0f, std::memory_order_release);
    const float norm_rest = in.debris_restitution >= 0.0f ? in.debris_restitution : -1.0f;
    const float norm_fric = in.debris_friction >= 0.0f ? in.debris_friction : -1.0f;
    const float prev_rest = g_bp.debris_restitution.exchange(norm_rest, std::memory_order_acq_rel);
    const float prev_fric = g_bp.debris_friction.exchange(norm_fric, std::memory_order_acq_rel);
    if (std::fabs(prev_rest - norm_rest) > 1e-4f || std::fabs(prev_fric - norm_fric) > 1e-4f) {
        g_bp.debris_mat_gen.fetch_add(1u, std::memory_order_acq_rel);
        sync_live_debris_material_if_allocated();
    }
    g_bp.debris_max_linear_speed.store(
        in.debris_max_linear_speed > 0.0f ? in.debris_max_linear_speed : -1.0f, std::memory_order_release);
    g_bp.debris_max_angular_speed.store(
        in.debris_max_angular_speed > 0.0f ? in.debris_max_angular_speed : -1.0f, std::memory_order_release);
    g_bp.debris_density.store(in.debris_density > 0.0f ? in.debris_density : -1.0f, std::memory_order_release);
    g_bp.unlock_disabled_destructibles.store(std::clamp(in.unlock_disabled_destructibles, 0, 2),
                                             std::memory_order_release);
    g_bp.destruction_persistent_flag.store(in.persistent, std::memory_order_release);
    g_bp.destruction_full_physics_flag.store(in.full_physics_debris, std::memory_order_release);
    if (in.unlock_disabled_destructibles == 0) clear_fracture_cache();

    SrwExclusiveGuard lk(g_bp.data_lock);
    capture_destruction_max_pieces_baseline_locked();
    apply_chain_reaction_globals_locked(in.chain_reaction_scale);
    g_bp.persistent = in.persistent;
    g_bp.full_physics_debris = in.full_physics_debris;
    g_bp.debris_no_cull = in.debris_no_cull;
    g_bp.destruction_lifetime_scale = in.lifetime_scale;
    g_bp.max_pieces = in.max_pieces;
    g_bp.max_pieces_user_set = !g_bp.globals[0].orig_saved || (in.max_pieces != g_bp.globals[0].orig_i32);
    g_bp.debris_fade_scale = in.debris_fade_scale;
    g_bp.distance_scale = in.distance_scale;
    return apply_destruction_locked(error);
}
bool set_destruction_persistent(bool enabled, std::string& error) {
    if (enabled) {
        std::string ignored;
        (void)ensure_breakable_hook(ignored);
        (void)ensure_prop_hp_hooks(ignored);
    }
    g_bp.destruction_persistent_flag.store(enabled, std::memory_order_release);
    SrwExclusiveGuard lk(g_bp.data_lock);
    g_bp.persistent = enabled;
    return apply_destruction_locked(error);
}
bool set_destruction_full_physics_debris(bool enabled, std::string& error) {
    if (enabled) {
        std::string ignored;
        (void)ensure_breakable_hook(ignored);
        (void)ensure_prop_hp_hooks(ignored);
    }
    g_bp.destruction_full_physics_flag.store(enabled, std::memory_order_release);
    SrwExclusiveGuard lk(g_bp.data_lock);
    g_bp.full_physics_debris = enabled;
    return apply_destruction_locked(error);
}
bool set_destruction_lifetime_scale(float scale, std::string& error) {
    SrwExclusiveGuard lk(g_bp.data_lock);
    g_bp.destruction_lifetime_scale = scale;
    return apply_destruction_locked(error);
}
bool set_destruction_max_pieces(int32_t max_pieces, std::string& error) {
    SrwExclusiveGuard lk(g_bp.data_lock);
    capture_destruction_max_pieces_baseline_locked();
    g_bp.max_pieces = max_pieces;
    g_bp.max_pieces_user_set = !g_bp.globals[0].orig_saved || (max_pieces != g_bp.globals[0].orig_i32);
    return apply_destruction_locked(error);
}
bool set_destruction_debris_fade_scale(float scale, std::string& error) {
    SrwExclusiveGuard lk(g_bp.data_lock);
    g_bp.debris_fade_scale = scale;
    return apply_destruction_locked(error);
}
bool set_destruction_distance_scale(float scale, std::string& error) {
    SrwExclusiveGuard lk(g_bp.data_lock);
    g_bp.distance_scale = scale;
    return apply_destruction_locked(error);
}
bool set_destruction_lifetime_hook_scale(float scale, std::string& error) {
    SrwExclusiveGuard lk(g_bp.data_lock);
    g_bp.destruction_hook_scale = scale;
    return apply_destruction_locked(error);
}
bool set_destruction_fragility(int32_t fragility, std::string& error) {
    if (fragility < 0 || fragility > 10) {
        error = "destruction_fragility out of range [0, 10]";
        return false;
    }
    if (fragility > 0) {
        if (!ensure_breakable_hook(error)) return false;
        std::string ignored;
        (void)ensure_prop_hp_hooks(ignored);
    }
    g_bp.destruction_fragility.store(fragility, std::memory_order_release);
    return true;
}
int32_t get_destruction_fragility() noexcept {
    return g_bp.destruction_fragility.load(std::memory_order_acquire);
}
bool set_destruction_easy_shatter(bool enabled, std::string& error) {
    if (enabled && !ensure_breakable_hook(error)) return false;
    g_bp.destruction_easy_shatter.store(enabled, std::memory_order_release);
    return true;
}
bool get_destruction_easy_shatter() noexcept {
    return g_bp.destruction_easy_shatter.load(std::memory_order_acquire);
}
bool set_destruction_contact_break_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.05f || scale > 20.0f) {
        error = "contact_break_scale out of range [0.05, 20.0]";
        return false;
    }
    if (std::fabs(scale - 1.0f) > 1e-3f && !ensure_destruction_fx_hooks(error)) return false;
    g_bp.destruction_contact_break_scale.store(scale, std::memory_order_release);
    return true;
}
float get_destruction_contact_break_scale() noexcept {
    return g_bp.destruction_contact_break_scale.load(std::memory_order_acquire);
}
bool set_destruction_debris_scatter_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.0f || scale > 10.0f) {
        error = "debris_scatter_scale out of range [0.0, 10.0]";
        return false;
    }
    if (std::fabs(scale - 1.0f) > 1e-3f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        std::string ignored;
        (void)ensure_physics_world_ready(ignored);
    }
    g_bp.destruction_debris_scatter_scale.store(scale, std::memory_order_release);
    return true;
}
float get_destruction_debris_scatter_scale() noexcept {
    return g_bp.destruction_debris_scatter_scale.load(std::memory_order_acquire);
}
bool set_destruction_debris_gravity_factor(float factor, std::string& error) {
    if (!std::isfinite(factor) || factor < -5.0f || factor > 10.0f) {
        error = "debris_gravity_factor out of range [-5.0, 10.0]";
        return false;
    }
    if (std::fabs(factor - 1.0f) > 1e-4f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        if (!ensure_physics_world_ready(error)) return false;
    }
    g_bp.debris_gravity_factor.store(factor, std::memory_order_release);
    return true;
}
float get_destruction_debris_gravity_factor() noexcept {
    return g_bp.debris_gravity_factor.load(std::memory_order_acquire);
}
bool set_destruction_debris_linear_damping(float damping, std::string& error) {
    if (!std::isfinite(damping) || damping < -1.0f || damping > 50.0f) {
        error = "debris_linear_damping out of range [-1.0, 50.0]";
        return false;
    }
    if (damping >= 0.0f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        if (!ensure_physics_world_ready(error)) return false;
    }
    g_bp.debris_linear_damping.store(damping, std::memory_order_release);
    return true;
}
float get_destruction_debris_linear_damping() noexcept {
    return g_bp.debris_linear_damping.load(std::memory_order_acquire);
}
bool set_destruction_debris_angular_damping(float damping, std::string& error) {
    if (!std::isfinite(damping) || damping < -1.0f || damping > 50.0f) {
        error = "debris_angular_damping out of range [-1.0, 50.0]";
        return false;
    }
    if (damping >= 0.0f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        if (!ensure_physics_world_ready(error)) return false;
    }
    g_bp.debris_angular_damping.store(damping, std::memory_order_release);
    return true;
}
float get_destruction_debris_angular_damping() noexcept {
    return g_bp.debris_angular_damping.load(std::memory_order_acquire);
}
bool set_destruction_debris_mass(float mass, std::string& error) {
    if (!std::isfinite(mass) ||
        (mass > 0.0f && (mass < 0.5f || mass > 500.0f)) ||
        (mass <= 0.0f && std::fabs(mass + 1.0f) > 1e-4f)) {
        error = "debris_mass must be -1.0 (vanilla) or in range [0.5, 500.0]";
        return false;
    }
    if (mass > 0.0f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        if (!ensure_physics_world_ready(error)) return false;
    }
    g_bp.debris_mass.store(mass > 0.0f ? mass : -1.0f, std::memory_order_release);
    return true;
}
float get_destruction_debris_mass() noexcept {
    return g_bp.debris_mass.load(std::memory_order_acquire);
}
bool set_destruction_damage_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.1f || scale > 100.0f) {
        error = "destruction_damage_scale out of range [0.1, 100.0]";
        return false;
    }
    if (std::fabs(scale - 1.0f) > 1e-3f) {
        std::string ignored;
        (void)ensure_breakable_hook(ignored);
        if (!ensure_prop_hp_hooks(error)) return false;
    }
    g_bp.destruction_damage_scale.store(scale, std::memory_order_release);
    return true;
}
float get_destruction_damage_scale() noexcept {
    return g_bp.destruction_damage_scale.load(std::memory_order_acquire);
}
bool set_destruction_one_hit_destroy(bool enabled, std::string& error) {
    if (enabled) {
        std::string e1, e2, e3;
        const bool hp_ok = ensure_prop_hp_hooks(e1);
        const bool brk_ok = ensure_breakable_hook(e2);
        (void)ensure_chain_reaction_hooks(e3);
        if (!hp_ok && !brk_ok) {
            error = !e1.empty() ? e1 : (!e2.empty() ? e2 : "one_hit_destroy CDAL IDs unavailable on this build");
            return false;
        }
    }
    g_bp.destruction_one_hit_destroy.store(enabled, std::memory_order_release);
    return true;
}
bool get_destruction_one_hit_destroy() noexcept {
    return g_bp.destruction_one_hit_destroy.load(std::memory_order_acquire);
}
bool set_destruction_chain_reaction_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.1f || scale > 20.0f) {
        error = "chain_reaction_scale out of range [0.1, 20.0]";
        return false;
    }
    bool hook_ok = true;
    std::string hook_err;
    if (std::fabs(scale - 1.0f) > 1e-3f) {
        hook_ok = ensure_chain_reaction_hooks(hook_err);
    }
    g_bp.destruction_chain_reaction_scale.store(scale, std::memory_order_release);
    SrwExclusiveGuard lk(g_bp.data_lock);
    apply_chain_reaction_globals_locked(scale);
    const bool any_cvar = (g_bp.addr_phys_break_delta_vel != 0u) ||
                          (g_bp.addr_compound_spread_enabled != 0u) ||
                          (g_bp.addr_compound_spread_divisor != 0u);
    if (!hook_ok && !any_cvar) {
        error = hook_err.empty() ? "chain_reaction_scale CDAL IDs unavailable on this build" : hook_err;
        return false;
    }
    return true;
}
float get_destruction_chain_reaction_scale() noexcept {
    return g_bp.destruction_chain_reaction_scale.load(std::memory_order_acquire);
}
bool set_destruction_debris_no_cull(bool enabled, std::string& error) {
    SrwExclusiveGuard lk(g_bp.data_lock);
    g_bp.debris_no_cull = enabled;
    return apply_destruction_locked(error);
}
bool get_destruction_debris_no_cull() noexcept {
    SrwExclusiveGuard lk(g_bp.data_lock);
    return g_bp.debris_no_cull;
}
bool set_destruction_debris_restitution(float restitution, std::string& error) {
    if (!std::isfinite(restitution) ||
        (restitution >= 0.0f && restitution > 0.98f) ||
        (restitution < 0.0f && std::fabs(restitution + 1.0f) > 1e-4f)) {
        error = "debris_restitution must be -1.0 (vanilla) or in range [0.0, 0.98]";
        return false;
    }
    if (restitution >= 0.0f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        if (!ensure_physics_world_ready(error)) return false;
        if (!g_bp.fn_hknp_material_default_ctor) {
            error = "hknpMaterial::DefaultCtor unavailable on this build";
            return false;
        }
    }
    const float norm = restitution >= 0.0f ? restitution : -1.0f;
    g_bp.debris_restitution.store(norm, std::memory_order_release);
    g_bp.debris_mat_gen.fetch_add(1u, std::memory_order_acq_rel);
    sync_live_debris_material_if_allocated();
    return true;
}
float get_destruction_debris_restitution() noexcept {
    return g_bp.debris_restitution.load(std::memory_order_acquire);
}
bool set_destruction_debris_friction(float friction, std::string& error) {
    if (!std::isfinite(friction) ||
        (friction >= 0.0f && friction > 4.0f) ||
        (friction < 0.0f && std::fabs(friction + 1.0f) > 1e-4f)) {
        error = "debris_friction must be -1.0 (vanilla) or in range [0.0, 4.0]";
        return false;
    }
    if (friction >= 0.0f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        if (!ensure_physics_world_ready(error)) return false;
        if (!g_bp.fn_hknp_material_default_ctor) {
            error = "hknpMaterial::DefaultCtor unavailable on this build";
            return false;
        }
    }
    const float norm = friction >= 0.0f ? friction : -1.0f;
    g_bp.debris_friction.store(norm, std::memory_order_release);
    g_bp.debris_mat_gen.fetch_add(1u, std::memory_order_acq_rel);
    sync_live_debris_material_if_allocated();
    return true;
}
float get_destruction_debris_friction() noexcept {
    return g_bp.debris_friction.load(std::memory_order_acquire);
}
bool set_destruction_debris_max_linear_speed(float speed, std::string& error) {
    if (!std::isfinite(speed) ||
        (speed > 0.0f && (speed < 1.0f || speed > 500.0f)) ||
        (speed <= 0.0f && std::fabs(speed + 1.0f) > 1e-4f)) {
        error = "debris_max_linear_speed must be -1.0 (vanilla) or in range [1.0, 500.0]";
        return false;
    }
    if (speed > 0.0f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        if (!ensure_physics_world_ready(error)) return false;
    }
    g_bp.debris_max_linear_speed.store(speed > 0.0f ? speed : -1.0f, std::memory_order_release);
    return true;
}
float get_destruction_debris_max_linear_speed() noexcept {
    return g_bp.debris_max_linear_speed.load(std::memory_order_acquire);
}
bool set_destruction_debris_max_angular_speed(float speed, std::string& error) {
    if (!std::isfinite(speed) ||
        (speed > 0.0f && (speed < 1.0f || speed > 500.0f)) ||
        (speed <= 0.0f && std::fabs(speed + 1.0f) > 1e-4f)) {
        error = "debris_max_angular_speed must be -1.0 (vanilla) or in range [1.0, 500.0]";
        return false;
    }
    if (speed > 0.0f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        if (!ensure_physics_world_ready(error)) return false;
    }
    g_bp.debris_max_angular_speed.store(speed > 0.0f ? speed : -1.0f, std::memory_order_release);
    return true;
}
float get_destruction_debris_max_angular_speed() noexcept {
    return g_bp.debris_max_angular_speed.load(std::memory_order_acquire);
}
bool set_destruction_debris_density(float density, std::string& error) {
    if (!std::isfinite(density) ||
        (density > 0.0f && (density < 0.01f || density > 100.0f)) ||
        (density <= 0.0f && std::fabs(density + 1.0f) > 1e-4f)) {
        error = "debris_density must be -1.0 (vanilla) or in range [0.01, 100.0]";
        return false;
    }
    if (density > 0.0f) {
        if (!ensure_destruction_fx_hooks(error)) return false;
        if (!ensure_physics_world_ready(error)) return false;
    }
    g_bp.debris_density.store(density > 0.0f ? density : -1.0f, std::memory_order_release);
    return true;
}
float get_destruction_debris_density() noexcept {
    return g_bp.debris_density.load(std::memory_order_acquire);
}
bool set_destruction_unlock_disabled(int32_t mode, std::string& error) {
    if (mode < 0 || mode > 2) {
        error = "unlock_disabled_destructibles out of range [0, 2]";
        return false;
    }
    if (mode > 0 && !ensure_unlock_disabled_hooks(error)) {
        return false;
    }
    g_bp.unlock_disabled_destructibles.store(mode, std::memory_order_release);
    if (mode == 0) {
        clear_fracture_cache();
    }
    return true;
}
int32_t get_destruction_unlock_disabled() noexcept {
    return g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire);
}
bool set_air_density(float density, std::string& error) {
    return havok_powers_runtime::set_air_density(density, error);
}
float get_air_density() noexcept {
    return havok_powers_runtime::get_air_density();
}
bool break_radius(float cx, float cy, float cz, float radius, int32_t attack_level, std::string& error) {
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cz) || !std::isfinite(radius)) {
        error = "break_radius center and radius must be finite";
        return false;
    }
    if (radius <= 0.0f) {
        error = "break_radius radius must be > 0.0";
        return false;
    }
    if (!ensure_radial_break_ready(error)) return false;
    PendingRadialBreakJob job{};
    job.cx = cx;
    job.cy = cy;
    job.cz = cz;
    job.radius = std::clamp(radius, 0.5f, 50.0f);
    job.attack_level = static_cast<uint8_t>(std::clamp(attack_level, 1, 10));
    job.created_at = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> rlk(g_bp.radial_break_mutex);
    if (g_bp.pending_radial_breaks.size() >= 16u) {
        g_bp.pending_radial_breaks.erase(g_bp.pending_radial_breaks.begin());
    }
    g_bp.pending_radial_breaks.push_back(job);
    g_bp.pending_radial_break_count.store(
        static_cast<uint32_t>(g_bp.pending_radial_breaks.size()), std::memory_order_release);
    return true;
}
bool wake_physics_area(float cx, float cy, float cz, float radius, std::string& error) {
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cz) || !std::isfinite(radius)) {
        error = "wake area center and radius must be finite";
        return false;
    }
    if (!ensure_physics_world_ready(error)) return false;
    const float r = std::clamp(radius, 0.5f, 200.0f);
    const std::uintptr_t origin_addr = g_bp.addr_physics_floating_origin.load(std::memory_order_acquire);
    if (!seh_physics_activate_aabb(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr,
                                   origin_addr, cx, cy, cz, r)) {
        error = "PhysicsWorld not yet initialized (enter world first)";
        return false;
    }
    return true;
}
bool set_world_gravity_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.0f || scale > 5.0f) {
        error = "world_gravity_scale out of range [0.0, 5.0]";
        return false;
    }
    if (std::fabs(scale - 1.0f) <= 1e-4f &&
        !g_bp.world_gravity_modified.load(std::memory_order_acquire) &&
        !g_bp.world_gravity_dirty.load(std::memory_order_acquire)) {
        g_bp.world_gravity_scale.store(1.0f, std::memory_order_release);
        return true;
    }
    if (!ensure_physics_world_ready(error)) return false;
    {
        std::string ignored;
        (void)ensure_ragdoll_trigger_ready(ignored);
    }
    g_bp.world_gravity_scale.store(scale, std::memory_order_release);
    if (std::fabs(scale - 1.0f) > 1e-4f) {
        g_bp.world_gravity_modified.store(true, std::memory_order_release);
    }
    if (seh_physics_set_gravity(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr, scale)) {
        g_bp.world_gravity_dirty.store(false, std::memory_order_release);
        if (std::fabs(scale - 1.0f) <= 1e-4f) {
            g_bp.world_gravity_modified.store(false, std::memory_order_release);
        }
    } else {
        g_bp.world_gravity_dirty.store(true, std::memory_order_release);
    }
    return true;
}
float get_world_gravity_scale() noexcept {
    return g_bp.world_gravity_scale.load(std::memory_order_acquire);
}

void get_destruction(DestructionSettingsSnapshot& out) noexcept {
    SrwExclusiveGuard lk(g_bp.data_lock);
    capture_destruction_max_pieces_baseline_locked();
    resolve_physics_world_addrs_locked();
    out.persistent = g_bp.persistent;
    out.full_physics_debris = g_bp.full_physics_debris;
    out.lifetime_scale = g_bp.destruction_lifetime_scale;
    out.max_pieces = g_bp.max_pieces;
    out.debris_fade_scale = g_bp.debris_fade_scale;
    out.distance_scale = g_bp.distance_scale;
    out.fragility = g_bp.destruction_fragility.load(std::memory_order_acquire);
    out.easy_shatter = g_bp.destruction_easy_shatter.load(std::memory_order_acquire);
    out.world_gravity_scale = g_bp.world_gravity_scale.load(std::memory_order_acquire);
    out.breakable_checks_boosted = g_bp.breakable_checks_boosted.load(std::memory_order_relaxed);
    out.contact_break_scale = g_bp.destruction_contact_break_scale.load(std::memory_order_acquire);
    out.debris_scatter_scale = g_bp.destruction_debris_scatter_scale.load(std::memory_order_acquire);
    out.breaks_triggered = g_bp.breaks_triggered.load(std::memory_order_relaxed);
    out.contact_breaks_triggered = g_bp.contact_breaks_triggered.load(std::memory_order_relaxed);
    out.debris_gravity_factor = g_bp.debris_gravity_factor.load(std::memory_order_acquire);
    out.debris_linear_damping = g_bp.debris_linear_damping.load(std::memory_order_acquire);
    out.debris_angular_damping = g_bp.debris_angular_damping.load(std::memory_order_acquire);
    out.debris_bodies_tuned = g_bp.debris_bodies_tuned.load(std::memory_order_relaxed);
    out.debris_mass = g_bp.debris_mass.load(std::memory_order_acquire);
    out.destruction_damage_scale = g_bp.destruction_damage_scale.load(std::memory_order_acquire);
    out.one_hit_destroy = g_bp.destruction_one_hit_destroy.load(std::memory_order_acquire);
    out.chain_reaction_scale = g_bp.destruction_chain_reaction_scale.load(std::memory_order_acquire);
    out.debris_no_cull = g_bp.debris_no_cull;
    out.debris_restitution = g_bp.debris_restitution.load(std::memory_order_acquire);
    out.debris_friction = g_bp.debris_friction.load(std::memory_order_acquire);
    out.debris_max_linear_speed = g_bp.debris_max_linear_speed.load(std::memory_order_acquire);
    out.debris_max_angular_speed = g_bp.debris_max_angular_speed.load(std::memory_order_acquire);
    out.debris_density = g_bp.debris_density.load(std::memory_order_acquire);
    out.air_density = havok_powers_runtime::get_air_density();
    out.attack_impulses_boosted = g_bp.attack_impulses_boosted.load(std::memory_order_relaxed);
    out.radial_breaks_triggered = g_bp.radial_breaks_triggered.load(std::memory_order_relaxed);
    out.unlock_disabled_destructibles = g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire);
    out.disabled_destructibles_unlocked = g_bp.disabled_destructibles_unlocked.load(std::memory_order_relaxed);
}

bool reset_destruction(std::string& error) {
    g_bp.destruction_fragility.store(0, std::memory_order_release);
    g_bp.destruction_easy_shatter.store(false, std::memory_order_release);
    g_bp.destruction_damage_scale.store(1.0f, std::memory_order_release);
    g_bp.destruction_one_hit_destroy.store(false, std::memory_order_release);
    g_bp.destruction_chain_reaction_scale.store(1.0f, std::memory_order_release);
    g_bp.destruction_contact_break_scale.store(1.0f, std::memory_order_release);
    g_bp.destruction_debris_scatter_scale.store(1.0f, std::memory_order_release);
    g_bp.debris_gravity_factor.store(1.0f, std::memory_order_release);
    g_bp.debris_linear_damping.store(-1.0f, std::memory_order_release);
    g_bp.debris_angular_damping.store(-1.0f, std::memory_order_release);
    g_bp.debris_mass.store(-1.0f, std::memory_order_release);
    g_bp.debris_restitution.store(-1.0f, std::memory_order_release);
    g_bp.debris_friction.store(-1.0f, std::memory_order_release);
    g_bp.debris_max_linear_speed.store(-1.0f, std::memory_order_release);
    g_bp.debris_max_angular_speed.store(-1.0f, std::memory_order_release);
    g_bp.debris_density.store(-1.0f, std::memory_order_release);
    g_bp.unlock_disabled_destructibles.store(0, std::memory_order_release);
    g_bp.destruction_persistent_flag.store(false, std::memory_order_release);
    g_bp.destruction_full_physics_flag.store(false, std::memory_order_release);
    clear_fracture_cache();
    clear_synthetic_chip_cache();
    g_bp.diag_try_atk_logs.store(0u, std::memory_order_release);
    g_bp.diag_unbrk_logs.store(0u, std::memory_order_release);
    g_bp.diag_trig_brk_logs.store(0u, std::memory_order_release);
    g_bp.diag_debris_logs.store(0u, std::memory_order_release);
    g_bp.debris_bodies_seen.store(0u, std::memory_order_release);
    g_bp.debris_mat_gen.fetch_add(1u, std::memory_order_acq_rel);
    g_bp.world_gravity_scale.store(1.0f, std::memory_order_release);
    {
        std::lock_guard<std::mutex> rlk(g_bp.radial_break_mutex);
        g_bp.pending_radial_breaks.clear();
        g_bp.pending_radial_break_count.store(0u, std::memory_order_release);
    }
    sync_live_debris_material_if_allocated();
    {
        std::string ignored;
        (void)havok_powers_runtime::set_air_density(-1.0f, ignored);
    }
    SrwExclusiveGuard lk(g_bp.data_lock);
    capture_destruction_max_pieces_baseline_locked();
    resolve_physics_world_addrs_locked();
    restore_chain_reaction_globals_locked();
    const bool was_grav_mod = g_bp.world_gravity_modified.exchange(false, std::memory_order_acq_rel);
    const bool was_grav_dirty = g_bp.world_gravity_dirty.load(std::memory_order_acquire);
    if ((was_grav_mod || was_grav_dirty) && g_bp.addr_physics_world && g_bp.addr_physics_world_mgr) {
        if (seh_physics_set_gravity(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr, 1.0f)) {
            g_bp.world_gravity_dirty.store(false, std::memory_order_release);
        } else {
            g_bp.world_gravity_dirty.store(true, std::memory_order_release);
        }
    }
    g_bp.persistent = false;
    g_bp.full_physics_debris = false;
    g_bp.debris_no_cull = false;
    g_bp.destruction_lifetime_scale = 1.0f;
    g_bp.destruction_hook_scale = 1.0f;
    g_bp.max_pieces = g_bp.globals[0].orig_saved ? g_bp.globals[0].orig_i32 : 100000;
    g_bp.max_pieces_user_set = false;
    g_bp.debris_fade_scale = 1.0f;
    g_bp.distance_scale = 1.0f;
    return apply_destruction_locked(error);
}

bool set_npc_collision(bool enabled, std::string& error) {
    if (!enabled && !ensure_collision_hook(error)) return false;
    g_bp.npc_collision.store(enabled, std::memory_order_release);
    return true;
}

bool get_npc_collision() noexcept {
    return g_bp.npc_collision.load(std::memory_order_acquire);
}

void get_ragdoll_state(RagdollStateSnapshot& out, std::string& error) {
    out = RagdollStateSnapshot{};
    std::string trig_err;
    const bool ready = ensure_ragdoll_trigger_ready(trig_err);
    error.clear();
    SrwExclusiveGuard lk(g_bp.data_lock);
    out.available = ready;
    out.last_preset = g_bp.last_ragdoll_preset;
    if (ready) {
        out.observed_presets = {0, 1, 2, 3, 4, 5, 6};
    }
}

bool resolve_actor_ragdoll_handles(std::uintptr_t target_actor_addr, std::uintptr_t& out_ragdoll_comp,
                                 std::uintptr_t& out_ctrl, std::string& error) {
    out_ragdoll_comp = 0;
    out_ctrl = 0;
    std::uintptr_t comps = 0;
    if (target_actor_addr != 0u) {
        if ((!seh_read_actor_comps(g_bp.actor_offs, target_actor_addr, comps) &&
             !seh_read_any_actor_comps(target_actor_addr, g_bp.actor_offs.off_comp, comps)) ||
            !seh_resolve_ragdoll_comp(comps, g_bp.ragdoll_sub1_off, g_bp.ragdoll_sub2_off, out_ragdoll_comp)) {
            error = "target actor ragdoll component unavailable";
            return false;
        }
    } else {
        std::uintptr_t actor = 0;
        uint32_t pkey = 0;
        if (!seh_read_controlled_actor(g_bp.actor_offs, actor, pkey, comps) ||
            !seh_resolve_ragdoll_comp(comps, g_bp.ragdoll_sub1_off, g_bp.ragdoll_sub2_off, out_ragdoll_comp)) {
            error = "controlled player ragdoll component unavailable";
            return false;
        }
    }
    if (!seh_resolve_ragdoll_controller(out_ragdoll_comp, g_bp.ragdoll_type_id_addr,
                                        g_bp.fn_find_comp_entry, g_bp.fn_cast_phys_owner, out_ctrl)) {
        out_ragdoll_comp = 0;
        error = "actor RagdollController unavailable";
        return false;
    }
    return true;
}

bool request_preset_for_handles_ex(std::uintptr_t ragdoll_comp, std::uintptr_t ctrl,
                                 std::uintptr_t pa_str, float duration_sec,
                                 int32_t override_pa_state, bool bypass_penetration,
                                 bool allow_refreshed, std::string& error) {
    alignas(16) uint8_t req_38[0x38]{};
    // Verified 0x38-byte RagdollPresetRequest layout:
    // +0x00 pa::String* presetName, +0x08 checkPenetration=0 (queue PendingEvent),
    // +0x0C duration (-1.0f indefinite or positive seconds), +0x10 blendIn=0.0f,
    // +0x14=0.25f, +0x18 offExitBlend=0.25f, +0x1C transitionTime=0.0f,
    // +0x22 allowVelocity=1, +0x30 arg4=1.
    *reinterpret_cast<std::uintptr_t*>(req_38 + 0x00u) = pa_str;
    const float dur = (std::isfinite(duration_sec) && duration_sec > 0.0f)
        ? std::clamp(duration_sec, 0.1f, 600.0f)
        : -1.0f;
    *reinterpret_cast<float*>(req_38 + 0x0Cu) = dur;
    *reinterpret_cast<float*>(req_38 + 0x10u) = 0.0f;
    *reinterpret_cast<float*>(req_38 + 0x14u) = 0.25f;
    *reinterpret_cast<float*>(req_38 + 0x18u) = 0.25f;
    *reinterpret_cast<float*>(req_38 + 0x1Cu) = 0.0f;
    req_38[0x22u] = 1u;
    req_38[0x30u] = 1u;

    auto erase_bypass = [ctrl]() {
        std::lock_guard<std::mutex> lk(g_bp.trigger_queue_mutex);
        g_bp.pending_bypasses.erase(
            std::remove_if(g_bp.pending_bypasses.begin(), g_bp.pending_bypasses.end(),
                           [ctrl](const PendingPenetrationBypass& p) { return p.ctrl == ctrl; }),
            g_bp.pending_bypasses.end());
        g_bp.pending_bypass_count.store(static_cast<uint32_t>(g_bp.pending_bypasses.size()),
                                        std::memory_order_release);
    };

    std::uintptr_t state_mgr = 0;
    (void)seh_read_state_mgr(ctrl, state_mgr);
    auto erase_override = [ctrl]() {
        std::lock_guard<std::mutex> lk(g_bp.state_override_mutex);
        g_bp.pending_state_overrides.erase(
            std::remove_if(g_bp.pending_state_overrides.begin(), g_bp.pending_state_overrides.end(),
                           [ctrl](const PendingStateOverride& o) { return o.ctrl == ctrl; }),
            g_bp.pending_state_overrides.end());
        g_bp.pending_state_override_count.store(static_cast<uint32_t>(g_bp.pending_state_overrides.size()),
                                                std::memory_order_release);
    };

    if (bypass_penetration) {
        PendingPenetrationBypass bp{};
        bp.ctrl = ctrl;
        bp.ticks_left = 4u;
        bp.created_at = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(g_bp.trigger_queue_mutex);
        g_bp.pending_bypasses.erase(
            std::remove_if(g_bp.pending_bypasses.begin(), g_bp.pending_bypasses.end(),
                           [ctrl](const PendingPenetrationBypass& p) { return p.ctrl == ctrl; }),
            g_bp.pending_bypasses.end());
        g_bp.pending_bypasses.push_back(bp);
        g_bp.pending_bypass_count.store(static_cast<uint32_t>(g_bp.pending_bypasses.size()),
                                        std::memory_order_release);
    }

    if (override_pa_state >= 0) {
        PendingStateOverride ov{};
        ov.ctrl = ctrl;
        ov.state_mgr = state_mgr;
        ov.target_pa_state = override_pa_state;
        ov.created_at = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(g_bp.state_override_mutex);
        g_bp.pending_state_overrides.erase(
            std::remove_if(g_bp.pending_state_overrides.begin(), g_bp.pending_state_overrides.end(),
                           [ctrl](const PendingStateOverride& o) { return o.ctrl == ctrl; }),
            g_bp.pending_state_overrides.end());
        g_bp.pending_state_overrides.push_back(ov);
        g_bp.pending_state_override_count.store(static_cast<uint32_t>(g_bp.pending_state_overrides.size()),
                                                std::memory_order_release);
    }

    t_override_pa_state = override_pa_state;
    uint8_t accepted = 0;
    bool called = false;
    {
        ScopedBoolGuard mod_req(t_in_mod_request_preset, true);
        called = seh_call_request_preset_2346(g_bp.fn_request_ragdoll_preset, ctrl,
                                              req_38, accepted);
    }
    t_override_pa_state = -1;

    if (!called) {
        if (bypass_penetration) erase_bypass();
        if (override_pa_state >= 0) erase_override();
        error = "exception calling RagdollController::RequestPreset";
        return false;
    }
    if (accepted == 0u) {
        const bool has_inst = seh_ragdoll_has_instance(ctrl);
        if (allow_refreshed && has_inst) {
            return true;
        }
        if (bypass_penetration) erase_bypass();
        if (override_pa_state >= 0) erase_override();
        if (!bypass_penetration && !has_inst) {
            return true;
        }
        error = "ragdoll trigger rejected by RagdollController::RequestPreset (already in preset or blocked)";
        return false;
    }

    (void)seh_write_u32(ragdoll_comp + 0x50u, bypass_penetration ? 2u : 0xFFFFFFFFu);
    g_bp.observed_ragdolls.fetch_add(1u, std::memory_order_relaxed);
    return true;
}

bool request_preset_for_handles(std::uintptr_t ragdoll_comp, std::uintptr_t ctrl,
                              std::uintptr_t pa_str, float duration_sec,
                              int32_t override_pa_state, bool bypass_penetration,
                              std::string& error) {
    return request_preset_for_handles_ex(ragdoll_comp, ctrl, pa_str, duration_sec,
                                         override_pa_state, bypass_penetration, false, error);
}

bool trigger_ragdoll_actor_ex(int32_t preset_id, std::uintptr_t target_actor_addr,
                              float duration_sec, std::string& error) {
    if (!ensure_ragdoll_trigger_ready(error)) return false;
    const int32_t chosen_id = (preset_id < 0) ? 1 : preset_id;
    if (chosen_id < 0 || chosen_id > 6) {
        error = "ragdoll preset must be 0..6 (keyframed, dynamic, pulse, spring, die, freezing, off)";
        return false;
    }

    std::uintptr_t ragdoll_comp = 0, ctrl = 0;
    if (!resolve_actor_ragdoll_handles(target_actor_addr, ragdoll_comp, ctrl, error)) return false;

    std::uintptr_t pa_str = 0;
    if (!seh_get_default_preset_name_str(g_bp.fn_get_default_preset_name,
                                         static_cast<uint32_t>(chosen_id), pa_str)) {
        error = "failed resolving engine default ragdoll preset name";
        return false;
    }

    if (!request_preset_for_handles(ragdoll_comp, ctrl, pa_str, duration_sec, -1, chosen_id != 6, error)) {
        return false;
    }
    {
        SrwExclusiveGuard lk(g_bp.data_lock);
        g_bp.last_ragdoll_preset = chosen_id;
    }
    return true;
}

bool trigger_ragdoll_state_actor_ex(int32_t pa_state, std::uintptr_t target_actor_addr,
                                    float duration_sec, bool allow_refreshed, std::string& error) {
    if (pa_state < 0 || pa_state > 16) {
        error = "ragdoll state must be 0..16";
        return false;
    }
    if (!ensure_ragdoll_trigger_ready(error)) return false;
    {
        SrwExclusiveGuard init_lk(g_bp.init_lock);
        resolve_extra_addrs_locked();
    }

    std::uintptr_t ragdoll_comp = 0, ctrl = 0;
    if (!resolve_actor_ragdoll_handles(target_actor_addr, ragdoll_comp, ctrl, error)) return false;

    std::uintptr_t state_mgr = 0;
    (void)seh_read_state_mgr(ctrl, state_mgr);

    uint32_t fallback_builtin = 2u;  // pulse
    if (pa_state == 0 || pa_state == 1) {
        fallback_builtin = 0u;       // keyframed
    } else if (pa_state == 2 || pa_state == 7) {
        fallback_builtin = 2u;       // pulse
    } else if (pa_state == 3 || (pa_state >= 8 && pa_state <= 15)) {
        fallback_builtin = 3u;       // spring
    } else if (pa_state == 4 || pa_state == 16) {
        fallback_builtin = 1u;       // dynamic
    } else if (pa_state == 5) {
        fallback_builtin = 4u;       // die
    } else if (pa_state == 6) {
        fallback_builtin = 5u;       // freezing
    }

    const std::uintptr_t ds = resolve_live_preset_dataset();
    if (ds) {
        log_dataset_presets_once(ds);
    }

    std::uintptr_t pa_str = 0;
    int32_t override_state = -1;
    char matched_name[96]{};
    const bool matched_ds = ds && seh_find_preset_in_dataset(ds, nullptr, pa_state, pa_str,
                                                             matched_name, sizeof(matched_name));
    if (!matched_ds) {
        if (!seh_get_default_preset_name_str(g_bp.fn_get_default_preset_name, fallback_builtin, pa_str)) {
            error = "failed resolving fallback ragdoll preset name";
            return false;
        }
        // Only single-state PARagdollState values (0..6) map to populated hknpRagdollState::StateId
        // singletons in state_mgr + 0x2C0. Partial states (7..16) use MIXED_STATE XML presets;
        // never swap slots 7..13 (always NULL in state_mgr + 0x2C0).
        const int32_t single_slot = pa_state_to_single_hknp_state_id(pa_state);
        if (is_populated_hknp_slot(single_slot)) {
            std::string ignored;
            if (ensure_build_specs_hook(ignored)) {
                override_state = single_slot;
            }
        }
    }
    if (pa_state >= 7 && pa_state <= 16) {
        const uint32_t bit = 1u << static_cast<uint32_t>(pa_state);
        if ((g_bp.logged_partial_state_mask.fetch_or(bit, std::memory_order_acq_rel) & bit) == 0u) {
            char msg[256]{};
            const char* cname = canonical_pa_state_preset_name(pa_state);
            if (matched_ds && matched_name[0] != '\0') {
                std::snprintf(msg, sizeof(msg),
                              "BSX.Lua.Physics: partial state %d (%s) resolved XML preset '%s'",
                              pa_state, cname ? cname : "?", matched_name);
            } else {
                std::snprintf(msg, sizeof(msg),
                              "BSX.Lua.Physics: partial state %d (%s) not found in RagdollPresetDataSet+0x50; using builtin fallback index %u",
                              pa_state, cname ? cname : "?", fallback_builtin);
            }
            emit_diag_log(msg);
        }
    }

    if ((pa_state == 2 || pa_state == 3 || pa_state >= 7) &&
        std::fabs(g_bp.hit_flinch_stiffness.load(std::memory_order_acquire) - 1.0f) > 1e-4f) {
        std::string ignored;
        (void)ensure_ragdoll_stiffness_hooks(ignored);
    }

    const bool bypass_pen = (pa_state != 0 && pa_state != 1);
    if (!request_preset_for_handles_ex(ragdoll_comp, ctrl, pa_str, duration_sec, override_state,
                                       bypass_pen, allow_refreshed, error)) {
        return false;
    }
    if (pa_state == 2 || pa_state == 3 || pa_state >= 7) {
        const float eff_dur = (std::isfinite(duration_sec) && duration_sec > 0.0f)
            ? std::clamp(duration_sec, 0.05f, 30.0f)
            : 1.0f;
        const uint64_t ms = static_cast<uint64_t>(std::llround(eff_dur * 1000.0f)) + 500ULL;
        register_flinch_mgr(ctrl, state_mgr, ms);
    }
    {
        SrwExclusiveGuard lk(g_bp.data_lock);
        g_bp.last_ragdoll_preset = pa_state;
    }
    return true;
}

bool trigger_ragdoll_state_actor(int32_t pa_state, std::uintptr_t target_actor_addr,
                                 float duration_sec, std::string& error) {
    return trigger_ragdoll_state_actor_ex(pa_state, target_actor_addr, duration_sec, false, error);
}

bool trigger_ragdoll_named_actor(const std::string& preset_name, std::uintptr_t target_actor_addr,
                                 float duration_sec, std::string& error) {
    if (preset_name.empty()) {
        error = "ragdoll preset name must not be empty";
        return false;
    }
    if (!ensure_ragdoll_trigger_ready(error)) return false;
    {
        SrwExclusiveGuard init_lk(g_bp.init_lock);
        resolve_extra_addrs_locked();
    }

    static constexpr const char* kBuiltins[7] = {
        "keyframed", "dynamic", "pulse", "spring", "die", "freezing", "off"
    };
    for (int32_t i = 0; i < 7; ++i) {
        if (equals_ci_cstr(preset_name.c_str(), kBuiltins[i])) {
            return trigger_ragdoll_actor_ex(i, target_actor_addr, duration_sec, error);
        }
    }

    const std::uintptr_t ds = resolve_live_preset_dataset();
    if (!ds) {
        error = "ragdoll preset dataset not yet loaded (enter world first)";
        return false;
    }
    log_dataset_presets_once(ds);
    std::uintptr_t pa_str = 0;
    if (!seh_find_preset_in_dataset(ds, preset_name.c_str(), -1, pa_str)) {
        error = "unknown ragdoll preset name: " + preset_name;
        return false;
    }

    std::uintptr_t ragdoll_comp = 0, ctrl = 0;
    if (!resolve_actor_ragdoll_handles(target_actor_addr, ragdoll_comp, ctrl, error)) return false;
    return request_preset_for_handles(ragdoll_comp, ctrl, pa_str, duration_sec, -1, true, error);
}

namespace {
// The game's server took the fall. Count it and push the ragdoll once the tumble has started.
void finish_accepted_fall(const LivingFallRequest& req) noexcept {
    g_bp.living_falls_triggered.fetch_add(1u, std::memory_order_relaxed);
    havok_powers_runtime::note_accepted_fall(req.actor_key, req.bowling);

    const float mag2 = req.ix * req.ix + req.iy * req.iy + req.iz * req.iz;
    if (!(mag2 > 1e-6f) || !is_canon_ptr(req.client_actor)) return;
    std::uintptr_t ragdoll_comp = 0, ctrl = 0;
    std::string ignored;
    if (!resolve_actor_ragdoll_handles(req.client_actor, ragdoll_comp, ctrl, ignored)) return;
    const float horiz = std::sqrt(req.ix * req.ix + req.iz * req.iz);
    const float capped_iy = (horiz > 1e-4f)
        ? std::clamp(req.iy, -0.15f * horiz, 0.15f * horiz)
        : std::clamp(req.iy, -1.0f, 1.0f);
    PendingRagdollImpulse imp{};
    imp.ctrl = ctrl;
    imp.actor_key = req.actor_key;
    imp.ix = std::clamp(req.ix * 0.35f, -12.0f, 12.0f);
    imp.iy = std::clamp(capped_iy * 0.35f, -4.0f, 4.0f);
    imp.iz = std::clamp(req.iz * 0.35f, -12.0f, 12.0f);
    imp.is_delta_vel = true;
    imp.living_only = true;
    imp.wait_ticks = 2u;
    imp.created_at = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
    imp.job_id = g_bp.next_impulse_job_id++;
    g_bp.pending_impulses.push_back(imp);
    g_bp.pending_impulse_count.store(static_cast<uint32_t>(g_bp.pending_impulses.size()),
                                     std::memory_order_release);
}

}  // namespace

// Server thread. The FRAME thread picks the result up in drain_server_fall_results.
void run_server_fall(const LivingFallRequest& req) noexcept {
    if (g_bp.server_fall_fault.load(std::memory_order_acquire)) return;
    const RequestFallFn fall_fn = g_bp.fn_server_process_fall ? g_bp.fn_server_process_fall
                                                              : g_bp.fn_server_request_fall;
    uint8_t param[0x38]{};
    build_fall_param(req.cliff_fall, req.ix, req.iy, req.iz, param);
    ServerFallResult result{};
    result.req = req;
    result.outcome = seh_call_server_fall_for_key(
        g_bp.addr_server_actor_mgr, g_bp.fn_find_char_scope, g_bp.fn_actor_scope_release,
        fall_fn, g_bp.actor_offs, req.actor_key, param);
    if (result.outcome == detail::FallOutcome::fault)
        g_bp.server_fall_fault.store(true, std::memory_order_release);
    result.created_at = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lk(g_bp.fall_queue_mutex);
    if (g_bp.server_fall_results.size() >= 64u) return;
    g_bp.server_fall_results.push_back(result);
    g_bp.server_fall_result_count.store(static_cast<uint32_t>(g_bp.server_fall_results.size()),
                                        std::memory_order_release);
}

namespace {
void log_fall_outcome(const ServerFallResult& r) noexcept {
    // A few lines are enough to see in bsx.log whether knockdowns work.
    if (r.outcome != detail::FallOutcome::fault && g_bp.fall_outcomes_logged >= 8u) return;
    ++g_bp.fall_outcomes_logged;
    const char* text = "could not be tried";
    switch (r.outcome) {
    case detail::FallOutcome::accepted: text = "accepted by the game"; break;
    case detail::FallOutcome::refused: text = "refused"; break;
    case detail::FallOutcome::fault: text = "stopped by an error in the game, knockdowns are off until a restart"; break;
    case detail::FallOutcome::unavailable: break;
    }
    char msg[200]{};
    std::snprintf(msg, sizeof(msg), "BSX.Lua.Physics: knockdown of actor 0x%08X %s (%s)",
                  static_cast<unsigned>(r.req.actor_key), text, r.req.bowling ? "bowling" : "trip");
    emit_diag_log(msg);
}

void drain_server_fall_results() noexcept {
    if (g_bp.server_fall_result_count.load(std::memory_order_acquire) == 0u) return;
    std::vector<ServerFallResult> results;
    {
        std::lock_guard<std::mutex> lk(g_bp.fall_queue_mutex);
        results.swap(g_bp.server_fall_results);
        g_bp.server_fall_result_count.store(0u, std::memory_order_release);
    }
    const auto now = std::chrono::steady_clock::now();
    for (auto& r : results) {
        log_fall_outcome(r);
        if ((now - r.created_at) > std::chrono::seconds(2)) continue;
        uint32_t cur_key = 0;
        if (!seh_read_actor_key(r.req.client_actor, g_bp.actor_offs.off_ak, cur_key) ||
            cur_key != r.req.actor_key) {
            r.req.client_actor = 0;  // The client's actor is gone or another one now.
        }
        if (r.outcome == detail::FallOutcome::accepted) {
            finish_accepted_fall(r.req);
        } else if (r.req.client_actor != 0u &&
                   detail::retry_as_cliff_fall(r.outcome, r.req.cliff_fall)) {
            r.req.cliff_fall = true;
            std::string ignored;
            (void)trigger_living_fall(r.req, ignored);
        }
    }
}
}  // namespace

bool trigger_living_fall(const LivingFallRequest& req, std::string& error) {
    if (!std::isfinite(req.ix) || !std::isfinite(req.iy) || !std::isfinite(req.iz)) {
        error = "fall impulse components must be finite";
        return false;
    }
    if (!ensure_living_fall_ready(error)) return false;

    std::uintptr_t pactor = 0, pcomps = 0;
    uint32_t pkey = 0;
    (void)seh_read_controlled_actor(g_bp.actor_offs, pactor, pkey, pcomps);
    const uint32_t target_key = (req.actor_key != 0u) ? req.actor_key : pkey;
    if (target_key == 0u) {
        error = "controlled player actor unavailable";
        return false;
    }
    const bool is_player = (pkey != 0u && target_key == pkey);
    const std::uintptr_t client_actor = is_player ? pactor : req.client_actor;

    if (is_canon_ptr(client_actor)) {
        if (seh_actor_mounted(client_actor, g_bp.actor_offs.off_comp)) {
            error = "cannot trigger fall while mounted";
            return false;
        }
        if (seh_actor_in_cutscene(g_bp.cutscene, client_actor)) {
            error = "cannot trigger fall during cutscene";
            return false;
        }
        std::uintptr_t comps = 0;
        if (seh_read_any_actor_comps(client_actor, g_bp.actor_offs.off_comp, comps)) {
            bool dead = false, fatal = false;
            if (seh_is_actor_dead_or_fatal(comps, g_bp.actor_offs.off_dead_flag, dead, fatal) &&
                (dead || fatal)) {
                error = "cannot trigger living fall on dead or fatal actor";
                return false;
            }
            if (seh_is_actor_in_catch(comps)) {
                error = "cannot trigger fall during active grab/catch";
                return false;
            }
            if (seh_is_actor_falling(comps)) {
                error = "actor is already falling";
                return false;
            }
        }
    }

    LivingFallRequest fall = req;
    fall.actor_key = target_key;
    fall.client_actor = client_actor;

    const bool client_ready = g_bp.fn_client_request_fall && is_canon_ptr(client_actor);
    if (detail::fall_route(is_player, fall.cliff_fall, client_ready) == detail::FallRoute::client_request) {
        // Client RequestFall with cliff_fall=true (CommonCliffFall) preserves client-side
        // is_falling (+0x4CE) sync and bypasses ProcessFall's 0x94061 restriction mask.
        uint8_t param[0x38]{};
        build_fall_param(true, fall.ix, fall.iy, fall.iz, param);
        uint8_t ok = 0;
        if (seh_call_client_request_fall(g_bp.fn_client_request_fall, g_bp.actor_offs,
                                         client_actor, param, ok) && ok != 0u) {
            finish_accepted_fall(fall);
            return true;
        }
    }

    if (!g_bp.fn_server_process_fall && !g_bp.fn_server_request_fall) {
        error = "server fall handler unavailable on this build";
        return false;
    }
    if (g_bp.server_fall_fault.load(std::memory_order_acquire)) {
        error = "the game stopped an earlier knockdown with an error; restart the game to try again";
        return false;
    }
    const auto queue = g_server_fall_queue.load(std::memory_order_acquire);
    if (!queue) {
        error = "server command queue not installed";
        return false;
    }
    return queue(fall, error);
}

bool trigger_ragdoll_actor(int32_t preset_id, std::uintptr_t target_actor_addr, std::string& error) {
    return trigger_ragdoll_actor_ex(preset_id, target_actor_addr, -1.0f, error);
}

bool trigger_ragdoll(int32_t preset_id, std::string& error) {
    return trigger_ragdoll_actor_ex(preset_id, 0u, -1.0f, error);
}

bool set_ragdoll_impulse_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.0f || scale > 10.0f) {
        error = "ragdoll_impulse_scale out of range [0.0, 10.0]";
        return false;
    }
    if (!havok_powers_runtime::set_ragdoll_impulse_scale(scale, error)) {
        return false;
    }
    if (std::fabs(scale - 1.0f) > 1e-4f) {
        std::string ignored;
        (void)ensure_death_launch_hook(ignored);
        (void)ensure_ragdoll_trigger_ready(ignored);
    }
    g_bp.ragdoll_impulse_scale.store(scale, std::memory_order_release);
    return true;
}

bool set_ragdoll_horizontal_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.0f || scale > 10.0f) {
        error = "ragdoll_horizontal_scale out of range [0.0, 10.0]";
        return false;
    }
    if (std::fabs(scale - 1.0f) > 1e-4f) {
        if (!ensure_ragdoll_hook(error)) return false;
        std::string ignored;
        (void)havok_powers_runtime::ensure_ragdoll_impulse_hook(ignored);
    }
    g_bp.ragdoll_horizontal_scale.store(scale, std::memory_order_release);
    return true;
}

bool set_ragdoll_upward_lift(float lift, std::string& error) {
    if (!std::isfinite(lift) || lift < -20.0f || lift > 25.0f) {
        error = "ragdoll_upward_lift out of range [-20.0, 25.0]";
        return false;
    }
    if (std::fabs(lift) > 1e-4f) {
        std::string ignored;
        (void)ensure_ragdoll_hook(ignored);
        (void)ensure_death_launch_hook(ignored);
        (void)ensure_ragdoll_trigger_ready(ignored);
        (void)ensure_physics_world_ready(ignored);
    }
    g_bp.ragdoll_upward_lift.store(lift, std::memory_order_release);
    return true;
}

bool set_ragdoll_velocity_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.0f || scale > 5.0f) {
        error = "ragdoll_velocity_scale out of range [0.0, 5.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.ragdoll_velocity_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_ragdoll_hook(error)) {
        return false;
    }
    g_bp.ragdoll_velocity_scale.store(scale, std::memory_order_release);
    return true;
}

bool set_ragdoll_transition_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.1f || scale > 5.0f) {
        error = "ragdoll_transition_scale out of range [0.1, 5.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.ragdoll_transition_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_ragdoll_hook(error)) {
        return false;
    }
    g_bp.ragdoll_transition_scale.store(scale, std::memory_order_release);
    return true;
}

bool set_corpse_lifetime_sec(float sec, std::string& error) {
    if (!std::isfinite(sec) || sec < 1.0f || sec > 3600.0f) {
        error = "corpse_lifetime_sec out of range [1.0, 3600.0]";
        return false;
    }
    ensure_corpse_gc_hooks();
    SrwExclusiveGuard lk(g_bp.data_lock);
    capture_ragdoll_baselines_locked();
    const float orig_sec = g_bp.orig_dead_age_saved
        ? (static_cast<float>(g_bp.orig_dead_age_ms) / 1000.0f) : 10.0f;
    g_bp.corpse_lifetime_sec = sec;
    g_bp.corpse_lifetime_user_set = std::fabs(sec - orig_sec) > 0.05f;
    return apply_corpse_globals_locked(error);
}

bool set_max_dead_bodies(int32_t count, std::string& error) {
    if (count < 5 || count > 500) {
        error = "max_dead_bodies out of range [5, 500]";
        return false;
    }
    ensure_corpse_gc_hooks();
    SrwExclusiveGuard lk(g_bp.data_lock);
    capture_ragdoll_baselines_locked();
    const int32_t orig_max = g_bp.orig_max_dead_saved ? g_bp.orig_max_dead_bodies : 30;
    g_bp.max_dead_bodies = count;
    g_bp.max_dead_bodies_user_set = (count != orig_max);
    return apply_corpse_globals_locked(error);
}

bool set_ragdoll_instant_free_fall(bool enabled, std::string& error) {
    const bool prev = g_bp.ragdoll_instant_free_fall.load(std::memory_order_acquire);
    if (!enabled && !prev) {
        SrwExclusiveGuard lk(g_bp.data_lock);
        if (g_bp.dirty_use_baked) apply_use_baked_die_pose_locked(false);
        return true;
    }
    std::string e1, e2;
    const bool r_ok = ensure_ragdoll_hook(e1);
    const bool a_ok = ensure_ragdoll_apply_preset_hook(e2);
    g_bp.ragdoll_instant_free_fall.store(enabled, std::memory_order_release);
    SrwExclusiveGuard lk(g_bp.data_lock);
    apply_use_baked_die_pose_locked(enabled);
    if (!r_ok && !a_ok && g_bp.addr_use_baked_die_pose == 0u) {
        error = !e2.empty() ? e2 : (!e1.empty() ? e1 : "ragdoll free-fall CDAL IDs unavailable on this build");
        return false;
    }
    return true;
}

bool set_ragdoll_motor_stiffness(float stiffness, std::string& error) {
    if (!std::isfinite(stiffness) || stiffness < 0.0f || stiffness > 1.0f) {
        error = "motor_stiffness out of range [0.0, 1.0]";
        return false;
    }
    if ((std::fabs(stiffness - 1.0f) > 1e-4f ||
         std::fabs(g_bp.ragdoll_motor_stiffness.load(std::memory_order_acquire) - 1.0f) > 1e-4f) &&
        !ensure_ragdoll_stiffness_hooks(error)) {
        return false;
    }
    g_bp.ragdoll_motor_stiffness.store(stiffness, std::memory_order_release);
    return true;
}

bool set_ragdoll_never_freeze(bool enabled, std::string& error) {
    if (enabled) {
        std::string ignored;
        (void)ensure_ragdoll_hook(ignored);
        (void)ensure_ragdoll_apply_preset_hook(ignored);
        (void)ensure_request_preset_hook(ignored);
    }
    SrwExclusiveGuard lk(g_bp.data_lock);
    capture_ragdoll_baselines_locked();
    if (!g_bp.addr_enable_vel_stabilizer && !g_bp.addr_enable_early_freeze &&
        !g_bp.addr_max_active_sim_sec && !g_bp.addr_settled_freeze_delay_sec &&
        !g_bp.addr_static_freeze_timeout_sec) {
        if (!enabled && !g_bp.ragdoll_never_freeze.load(std::memory_order_acquire)) return true;
        error = "ragdoll freeze-control CDAL IDs unavailable on this build";
        return false;
    }
    g_bp.ragdoll_never_freeze.store(enabled, std::memory_order_release);
    apply_ragdoll_stability_globals_locked(enabled, g_bp.ragdoll_unclamp_speed.load(std::memory_order_acquire));
    return true;
}

bool set_ragdoll_unclamp_speed(bool enabled, std::string& error) {
    SrwExclusiveGuard lk(g_bp.data_lock);
    capture_ragdoll_baselines_locked();
    if (!g_bp.addr_enable_vel_stabilizer && !g_bp.addr_max_lin_speed_clamp &&
        !g_bp.addr_max_ang_speed_clamp) {
        if (!enabled && !g_bp.ragdoll_unclamp_speed.load(std::memory_order_acquire)) return true;
        error = "ragdoll speed-clamp CDAL IDs unavailable on this build";
        return false;
    }
    g_bp.ragdoll_unclamp_speed.store(enabled, std::memory_order_release);
    apply_ragdoll_stability_globals_locked(g_bp.ragdoll_never_freeze.load(std::memory_order_acquire), enabled);
    return true;
}

bool set_ragdoll_death_launch_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.0f || scale > 50.0f) {
        error = "death_launch_scale out of range [0.0, 50.0]";
        return false;
    }
    if ((std::fabs(scale - 1.0f) > 1e-4f ||
         std::fabs(g_bp.ragdoll_death_launch_scale.load(std::memory_order_acquire) - 1.0f) > 1e-4f)) {
        if (!ensure_death_launch_hook(error)) return false;
        std::string ignored;
        (void)ensure_ragdoll_trigger_ready(ignored);
    }
    g_bp.ragdoll_death_launch_scale.store(scale, std::memory_order_release);
    return true;
}

bool set_ragdoll_gravity_factor(float factor, std::string& error) {
    if (!std::isfinite(factor) || factor < -5.0f || factor > 10.0f) {
        error = "ragdoll gravity_factor out of range [-5.0, 10.0]";
        return false;
    }
    if (std::fabs(factor - 1.0f) > 1e-4f ||
        std::fabs(g_bp.ragdoll_gravity_factor.load(std::memory_order_acquire) - 1.0f) > 1e-4f) {
        if (!ensure_physics_world_ready(error)) return false;
        if (!ensure_ragdoll_trigger_ready(error)) return false;
    }
    g_bp.ragdoll_gravity_factor.store(factor, std::memory_order_release);
    g_bp.ragdoll_body_props_gen.fetch_add(1u, std::memory_order_acq_rel);
    return true;
}

bool set_ragdoll_linear_damping(float damping, std::string& error) {
    if (!std::isfinite(damping) || damping < -1.0f || damping > 50.0f) {
        error = "ragdoll linear_damping out of range [-1.0, 50.0]";
        return false;
    }
    if (damping >= 0.0f || g_bp.ragdoll_linear_damping.load(std::memory_order_acquire) >= 0.0f) {
        if (!ensure_physics_world_ready(error)) return false;
        if (!ensure_ragdoll_trigger_ready(error)) return false;
    }
    g_bp.ragdoll_linear_damping.store(damping, std::memory_order_release);
    g_bp.ragdoll_body_props_gen.fetch_add(1u, std::memory_order_acq_rel);
    return true;
}

bool set_ragdoll_angular_damping(float damping, std::string& error) {
    if (!std::isfinite(damping) || damping < -1.0f || damping > 50.0f) {
        error = "ragdoll angular_damping out of range [-1.0, 50.0]";
        return false;
    }
    if (damping >= 0.0f || g_bp.ragdoll_angular_damping.load(std::memory_order_acquire) >= 0.0f) {
        if (!ensure_physics_world_ready(error)) return false;
        if (!ensure_ragdoll_trigger_ready(error)) return false;
    }
    g_bp.ragdoll_angular_damping.store(damping, std::memory_order_release);
    g_bp.ragdoll_body_props_gen.fetch_add(1u, std::memory_order_acq_rel);
    return true;
}

bool resolve_actor_ragdoll_ctrl(std::uintptr_t target_actor_addr, std::uintptr_t& out_ctrl,
                              std::string& error) {
    out_ctrl = 0;
    std::uintptr_t ragdoll_comp = 0;
    return resolve_actor_ragdoll_handles(target_actor_addr, ragdoll_comp, out_ctrl, error);
}

bool apply_ragdoll_impulse(std::uintptr_t target_actor_addr, float ix, float iy, float iz,
                           std::string& error) {
    if (!std::isfinite(ix) || !std::isfinite(iy) || !std::isfinite(iz)) {
        error = "ragdoll impulse components must be finite";
        return false;
    }
    if (!ensure_physics_world_ready(error)) return false;
    if (!ensure_ragdoll_trigger_ready(error)) return false;
    std::uintptr_t ctrl = 0;
    if (!resolve_actor_ragdoll_ctrl(target_actor_addr, ctrl, error)) return false;

    PendingRagdollImpulse imp{};
    imp.ctrl = ctrl;
    imp.ix = std::clamp(ix, -5000.0f, 5000.0f);
    imp.iy = std::clamp(iy, -5000.0f, 5000.0f);
    imp.iz = std::clamp(iz, -5000.0f, 5000.0f);
    imp.wait_ticks = 0u;
    imp.created_at = std::chrono::steady_clock::now();

    std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
    imp.job_id = g_bp.next_impulse_job_id++;
    g_bp.pending_impulses.push_back(imp);
    g_bp.pending_impulse_count.store(static_cast<uint32_t>(g_bp.pending_impulses.size()),
                                     std::memory_order_release);
    return true;
}

bool blast_ragdolls(const std::vector<RagdollBlastTarget>& targets, uint32_t& out_applied,
                    std::string& error) {
    out_applied = 0;
    if (!ensure_physics_world_ready(error)) return false;
    if (!ensure_ragdoll_trigger_ready(error)) return false;
    if (targets.empty()) return true;

    std::vector<PendingRagdollImpulse> batch;
    batch.reserve(targets.size());
    const auto now = std::chrono::steady_clock::now();
    for (const auto& t : targets) {
        if (!t.actor_addr || !std::isfinite(t.ix) || !std::isfinite(t.iy) || !std::isfinite(t.iz)) {
            continue;
        }
        std::uintptr_t ctrl = 0;
        std::string ignored;
        if (!resolve_actor_ragdoll_ctrl(t.actor_addr, ctrl, ignored)) continue;
        PendingRagdollImpulse imp{};
        imp.ctrl = ctrl;
        imp.ix = std::clamp(t.ix, -5000.0f, 5000.0f);
        imp.iy = std::clamp(t.iy, -5000.0f, 5000.0f);
        imp.iz = std::clamp(t.iz, -5000.0f, 5000.0f);
        imp.wait_ticks = seh_ragdoll_has_instance(ctrl) ? 0u : 2u;
        imp.created_at = now;
        batch.push_back(imp);
    }
    if (batch.empty()) return true;

    std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
    for (auto& imp : batch) {
        imp.job_id = g_bp.next_impulse_job_id++;
        g_bp.pending_impulses.push_back(imp);
    }
    g_bp.pending_impulse_count.store(static_cast<uint32_t>(g_bp.pending_impulses.size()),
                                     std::memory_order_release);
    out_applied = static_cast<uint32_t>(batch.size());
    return true;
}

void on_game_frame(bool has_player_pos, float px, float py, float pz, HasAggroFn has_aggro) noexcept {
    (void)py;
    if (g_bp.world_gravity_dirty.load(std::memory_order_acquire)) {
        if (!g_bp.addr_physics_world || !g_bp.addr_physics_world_mgr) {
            SrwExclusiveGuard lk(g_bp.data_lock);
            resolve_physics_world_addrs_locked();
        }
        if (g_bp.addr_physics_world && g_bp.addr_physics_world_mgr) {
            const float gscale = std::clamp(g_bp.world_gravity_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
            if (seh_physics_set_gravity(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr, gscale)) {
                g_bp.world_gravity_dirty.store(false, std::memory_order_release);
                if (std::fabs(gscale - 1.0f) <= 1e-4f) {
                    g_bp.world_gravity_modified.store(false, std::memory_order_release);
                }
            }
        }
    }
    if (has_player_pos && std::isfinite(px) && std::isfinite(pz)) {
        const auto now = std::chrono::steady_clock::now();
        SrwExclusiveGuard lk(g_bp.data_lock);
        if (g_bp.has_prev_player_pos) {
            const float dt = std::chrono::duration<float>(now - g_bp.prev_pos_time).count();
            if (dt > 1e-4f && dt < 0.5f) {
                const float vx = (px - g_bp.prev_px) / dt;
                const float vz = (pz - g_bp.prev_pz) / dt;
                const float inst_spd = std::sqrt(vx * vx + vz * vz);
                if (inst_spd < 40.0f) {
                    const float prev_vx = g_bp.player_vx.load(std::memory_order_relaxed);
                    const float prev_vz = g_bp.player_vz.load(std::memory_order_relaxed);
                    const float svx = prev_vx * 0.5f + vx * 0.5f;
                    const float svz = prev_vz * 0.5f + vz * 0.5f;
                    g_bp.player_vx.store(svx, std::memory_order_release);
                    g_bp.player_vz.store(svz, std::memory_order_release);
                    g_bp.player_horiz_speed.store(std::sqrt(svx * svx + svz * svz), std::memory_order_release);
                } else {
                    g_bp.player_vx.store(0.0f, std::memory_order_release);
                    g_bp.player_vz.store(0.0f, std::memory_order_release);
                    g_bp.player_horiz_speed.store(0.0f, std::memory_order_release);
                }
            } else {
                g_bp.player_horiz_speed.store(0.0f, std::memory_order_release);
            }
        }
        g_bp.prev_px = px;
        g_bp.prev_pz = pz;
        g_bp.prev_pos_time = now;
        g_bp.has_prev_player_pos = true;
    }

    drain_server_fall_results();

    if (g_bp.pending_fall_count.load(std::memory_order_relaxed) != 0u) {
        std::vector<PendingFallJob> jobs;
        const auto now = std::chrono::steady_clock::now();
        {
            std::lock_guard<std::mutex> lk(g_bp.fall_queue_mutex);
            for (const auto& j : g_bp.pending_falls) {
                if ((now - j.created_at) <= std::chrono::seconds(2)) {
                    jobs.push_back(j);
                }
            }
            g_bp.pending_falls.clear();
            g_bp.pending_fall_count.store(0u, std::memory_order_release);
        }
        for (const auto& j : jobs) {
            if (j.req.actor_key != 0u &&
                (is_dead_ragdoll_locked_actor_key(j.req.actor_key) ||
                 is_recent_server_death(j.req.actor_key))) {
                continue;
            }
            if (j.bump_player_key != 0u) {
                uint32_t cur_key = 0;
                if (!g_bp.sprint_bump_trips.load(std::memory_order_acquire) ||
                    !g_bp.npc_collision.load(std::memory_order_acquire) ||
                    j.bump_player_key != current_player_key() ||
                    !seh_read_actor_key(j.req.client_actor, g_bp.actor_offs.off_ak, cur_key) ||
                    cur_key != j.req.actor_key) continue;
                const int32_t mode = g_bp.sprint_bump_target.load(std::memory_order_acquire);
                if (!detail::sprint_target_allowed(mode, cur_key, j.bump_player_key, has_aggro)) continue;
                // Only an eligible target spends the cooldown. A busy aggro lock can retry.
                const float cd = g_bp.sprint_bump_cooldown.load(std::memory_order_acquire);
                if (!check_and_arm_cooldown(g_bp.bump_trip_cooldowns, g_bp.bump_trip_cooldown_cursor,
                                            cur_key, cd)) continue;
            } else if (!g_bp.heavy_hit_trips.load(std::memory_order_acquire)) {
                continue;
            }
            std::string ignored;
            (void)trigger_living_fall(j.req, ignored);
        }
    }

    drain_deferred_hits_on_frame();

    if (g_bp.pending_flinch_count.load(std::memory_order_relaxed) != 0u) {
        std::vector<PendingFlinchJob> jobs;
        const auto now = std::chrono::steady_clock::now();
        {
            std::lock_guard<std::mutex> lk(g_bp.flinch_queue_mutex);
            for (const auto& j : g_bp.pending_flinches) {
                if ((now - j.created_at) <= std::chrono::seconds(2)) {
                    jobs.push_back(j);
                }
            }
            g_bp.pending_flinches.clear();
            g_bp.pending_flinch_count.store(0u, std::memory_order_release);
        }
        const int32_t preset = std::clamp(g_bp.hit_flinch_preset.load(std::memory_order_acquire), 0, 16);
        const float dur = std::clamp(g_bp.hit_flinch_duration.load(std::memory_order_acquire), 0.05f, 3.0f);
        for (const auto& j : jobs) {
            if (!is_canon_ptr(j.target_actor)) continue;
            if (j.actor_key != 0u &&
                (is_dead_ragdoll_locked_actor_key(j.actor_key) ||
                 is_recent_server_death(j.actor_key))) {
                continue;
            }
            uint32_t cur_key = 0;
            if (!seh_read_actor_key(j.target_actor, g_bp.actor_offs.off_ak, cur_key) ||
                cur_key != j.actor_key) {
                continue;
            }
            std::uintptr_t comps = 0;
            bool dead = false, fatal = false;
            if (!seh_read_any_actor_comps(j.target_actor, g_bp.actor_offs.off_comp, comps) ||
                !seh_is_actor_dead_or_fatal(comps, g_bp.actor_offs.off_dead_flag, dead, fatal) ||
                dead || fatal || seh_is_actor_in_catch(comps) || seh_is_actor_falling(comps)) {
                continue;
            }
            std::string err;
            if (trigger_ragdoll_state_actor_ex(preset, j.target_actor, dur, true, err)) {
                g_bp.hit_flinches_triggered.fetch_add(1u, std::memory_order_relaxed);
                const float mag = std::sqrt(j.ix * j.ix + j.iy * j.iy + j.iz * j.iz);
                if (mag > 1e-4f) {
                    const float chest_mag = detail::flinch_bone_impulse(mag * 3.0f, 35.0f);
                    const float head_mag = detail::flinch_bone_impulse(mag * 1.5f, 18.0f);
                    std::string bone_err;
                    const bool chest_ok = (chest_mag > 0.01f) && havok_powers_runtime::apply_bone_impulse(
                        j.actor_key, j.target_actor, "chest", false, 0.0f, 0.0f, 0.0f,
                        j.ix, j.iy + 0.05f * mag, j.iz, chest_mag, false, bone_err, true);
                    const bool head_ok = (head_mag > 0.01f) && havok_powers_runtime::apply_bone_impulse(
                        j.actor_key, j.target_actor, "head", false, 0.0f, 0.0f, 0.0f,
                        j.ix, j.iy + 0.05f * mag, j.iz, head_mag, false, bone_err, true);
                    if (!chest_ok && !head_ok && (chest_mag > 0.01f || head_mag > 0.01f)) {
                        std::uintptr_t flinch_comp = 0, flinch_ctrl = 0;
                        if (resolve_actor_ragdoll_handles(j.target_actor, flinch_comp, flinch_ctrl, err)) {
                            PendingRagdollImpulse imp{};
                            imp.ctrl = flinch_ctrl;
                            imp.actor_key = j.actor_key;
                            imp.ix = std::clamp(j.ix * 0.30f, -12.0f, 12.0f);
                            imp.iy = std::clamp(j.iy * 0.15f, -4.0f, 4.0f);
                            imp.iz = std::clamp(j.iz * 0.30f, -12.0f, 12.0f);
                            imp.is_delta_vel = true;
                            imp.living_only = true;
                            imp.wait_ticks = 1u;
                            imp.created_at = std::chrono::steady_clock::now();
                            std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
                            imp.job_id = g_bp.next_impulse_job_id++;
                            g_bp.pending_impulses.push_back(imp);
                            g_bp.pending_impulse_count.store(static_cast<uint32_t>(g_bp.pending_impulses.size()),
                                                             std::memory_order_release);
                        }
                    }
                }
            }
        }
    }

    if (g_bp.pending_radial_break_count.load(std::memory_order_relaxed) != 0u) {
        std::vector<PendingRadialBreakJob> jobs;
        const auto now = std::chrono::steady_clock::now();
        {
            std::lock_guard<std::mutex> rlk(g_bp.radial_break_mutex);
            for (const auto& j : g_bp.pending_radial_breaks) {
                if ((now - j.created_at) <= std::chrono::seconds(2)) {
                    jobs.push_back(j);
                }
            }
            g_bp.pending_radial_breaks.clear();
            g_bp.pending_radial_break_count.store(0u, std::memory_order_release);
        }
        std::uintptr_t pactor = 0, pcomps = 0;
        uint32_t pkey = 0;
        (void)seh_read_controlled_actor(g_bp.actor_offs, pactor, pkey, pcomps);
        const EnqueueImpulseFn fn_enq = g_bp.hook_impulse.original()
            ? g_bp.hook_impulse.original()
            : g_bp.fn_enqueue_impulse;
        const std::uintptr_t origin_addr =
            g_bp.addr_physics_floating_origin.load(std::memory_order_acquire);
        for (const auto& j : jobs) {
            bool dispatched = false;
            float ox = 0.0f, oy = 0.0f, oz = 0.0f;
            uint16_t grp46 = 0u;
            int stage = -1;
            const uint8_t ignore_bit0 =
                (g_bp.unlock_disabled_destructibles.load(std::memory_order_acquire) > 0 ||
                 j.attack_level >= 10u) ? 1u : 0u;
            if (fn_enq && origin_addr != 0u && is_canon_ptr(pactor) && is_canon_ptr(pcomps)) {
                const uint64_t ctx_key =
                    0x5241440000000000ULL |
                    g_bp.radial_break_ctx_seq.fetch_add(1u, std::memory_order_relaxed);
                dispatched = seh_call_radial_break_enqueue(
                    fn_enq, origin_addr, pactor, pcomps,
                    j.cx, j.cy, j.cz, j.radius, j.attack_level, ctx_key, ignore_bit0,
                    ox, oy, oz, grp46, stage);
                if (dispatched && g_bp.addr_physics_world && g_bp.addr_physics_world_mgr) {
                    (void)seh_physics_activate_aabb(
                        g_bp.addr_physics_world, g_bp.addr_physics_world_mgr,
                        origin_addr, j.cx, j.cy, j.cz, j.radius);
                }
            } else if (g_bp.fn_trigger_radial_break && g_bp.addr_client_world_mgr) {
                stage = 10;
                uint8_t ok = 0u;
                if (seh_call_trigger_radial_break(g_bp.fn_trigger_radial_break, g_bp.addr_client_world_mgr,
                                                  pactor, static_cast<uint64_t>(pkey),
                                                  j.cx, j.cy, j.cz, j.radius, j.attack_level, ok) &&
                    ok != 0u) {
                    dispatched = true;
                }
            }
            {
                char msg[256]{};
                std::snprintf(msg, sizeof(msg),
                              "[DestDiag:Radial] c=(%.1f,%.1f,%.1f) o=(%.1f,%.1f,%.1f) r=%.1f lv=%u grp46=0x%X ign0=%u disp=%u stg=%d",
                              j.cx, j.cy, j.cz, ox, oy, oz, j.radius,
                              static_cast<unsigned>(j.attack_level),
                              static_cast<unsigned>(grp46),
                              static_cast<unsigned>(ignore_bit0),
                              dispatched ? 1u : 0u, stage);
                emit_diag_log(msg);
            }
            if (dispatched) {
                g_bp.radial_breaks_triggered.fetch_add(1u, std::memory_order_relaxed);
            }
        }
    }

    tick_blood_spawner_on_frame(has_player_pos, px, py, pz);
    havok_powers_runtime::on_game_frame();
}

bool set_ragdoll_frame0_death(bool enabled, std::string& error) {
    if (enabled) {
        if (!ensure_notify_dead_hook(error)) return false;
        std::string ignored;
        (void)ensure_hp_delta_hook(ignored);
        (void)ensure_target_result_hook(ignored);
        (void)ensure_physics_world_ready(ignored);
    }
    g_bp.frame0_death_ragdoll.store(enabled, std::memory_order_release);
    if (!enabled) {
        clear_dead_ragdoll_locks();
    }
    SrwExclusiveGuard lk(g_bp.data_lock);
    apply_use_baked_die_pose_locked(enabled);
    return true;
}
bool get_ragdoll_frame0_death() noexcept {
    return g_bp.frame0_death_ragdoll.load(std::memory_order_acquire);
}

bool set_ragdoll_no_kill_animations(bool enabled, std::string& error) {
    if (enabled) {
        if (!ensure_notify_dead_hook(error)) return false;
        if (!ensure_request_preset_hook(error)) return false;
        std::string ignored;
        (void)ensure_revive_hook(ignored);
        (void)ensure_hp_delta_hook(ignored);
        (void)ensure_ragdoll_stiffness_hooks(ignored);
        (void)ensure_ragdoll_apply_preset_hook(ignored);
        (void)ensure_ragdoll_hook(ignored);
        (void)ensure_physics_world_ready(ignored);
        (void)ensure_target_result_hook(ignored);
    }
    std::string ca_err;
    if (!combat_anim_runtime::set_no_kill_animations(enabled, ca_err) && enabled) {
        error = ca_err.empty() ? "no_kill_animations combat hooks unavailable on this build" : ca_err;
        return false;
    }
    g_bp.no_kill_animations.store(enabled, std::memory_order_release);
    if (!enabled) {
        clear_dead_ragdoll_pure_flags();
    }
    return true;
}
bool get_ragdoll_no_kill_animations() noexcept {
    return g_bp.no_kill_animations.load(std::memory_order_acquire);
}

bool set_ragdoll_reduce_hit_reactions(int32_t mode, std::string& error) {
    if (mode < 0 || mode > 3) {
        error = "reduce_hit_reactions must be 0 (off), 1 (reduce_pushback), 2 (suppress_all), or 3 (full_no_stagger)";
        return false;
    }
    if (mode > 0 && !ensure_target_result_hook(error)) return false;
    std::string c_err;
    if (!combat_anim_runtime::set_reduce_hit_reactions_mode(mode, c_err) && mode >= 3) {
        error = c_err.empty() ? "full_no_stagger server reaction hooks unavailable on this build" : c_err;
        return false;
    }
    g_bp.reduce_hit_reactions.store(mode, std::memory_order_release);
    return true;
}
int32_t get_ragdoll_reduce_hit_reactions() noexcept {
    return g_bp.reduce_hit_reactions.load(std::memory_order_acquire);
}

bool set_ragdoll_bypass_fatal(bool enabled, std::string& error) {
    if (enabled && !ensure_hp_delta_hook(error)) return false;
    g_bp.bypass_fatal_bleedout.store(enabled, std::memory_order_release);
    return true;
}
bool get_ragdoll_bypass_fatal() noexcept {
    return g_bp.bypass_fatal_bleedout.load(std::memory_order_acquire);
}

bool set_ragdoll_suppress_kill_slowmo(int32_t mode, std::string& error) {
    if (mode < 0 || mode > 2) {
        error = "suppress_kill_slowmo must be 0 (off), 1 (kills_only), or 2 (all_combat)";
        return false;
    }
    if (mode > 0 && !ensure_fx_suppress_hooks(error)) return false;
    if (!combat_anim_runtime::set_suppress_all_combat_hitstop(mode == 2, error)) return false;
    g_bp.suppress_kill_slowmo.store(mode, std::memory_order_release);
    return true;
}
int32_t get_ragdoll_suppress_kill_slowmo() noexcept {
    return g_bp.suppress_kill_slowmo.load(std::memory_order_acquire);
}

bool set_ragdoll_suppress_finisher_camera(int32_t mode, std::string& error) {
    if (mode < 0 || mode > 2) {
        error = "suppress_finisher_camera must be 0 (off), 1 (kills_only), or 2 (all_combat)";
        return false;
    }
    if (mode > 0 && !ensure_fx_suppress_hooks(error)) return false;
    std::string ca_err;
    (void)combat_anim_runtime::set_suppress_all_combat_camera_cuts(mode == 2, ca_err);
    g_bp.suppress_finisher_camera.store(mode, std::memory_order_release);
    return true;
}
int32_t get_ragdoll_suppress_finisher_camera() noexcept {
    return g_bp.suppress_finisher_camera.load(std::memory_order_acquire);
}

bool set_ragdoll_hit_flinch_enabled(bool enabled, std::string& error) {
    if (enabled) {
        if (!ensure_target_result_hook(error)) return false;
        if (!ensure_ragdoll_trigger_ready(error)) return false;
        std::string ignored;
        (void)ensure_hp_delta_hook(ignored);
        (void)ensure_build_specs_hook(ignored);
        (void)ensure_ragdoll_stiffness_hooks(ignored);
        (void)ensure_physics_world_ready(ignored);
    }
    g_bp.hit_flinch_enabled.store(enabled, std::memory_order_release);
    if (!enabled) {
        {
            std::lock_guard<std::mutex> flk(g_bp.flinch_queue_mutex);
            g_bp.pending_flinches.clear();
            g_bp.pending_flinch_count.store(0u, std::memory_order_release);
        }
        {
            std::lock_guard<std::mutex> slk(g_bp.state_override_mutex);
            g_bp.pending_state_overrides.clear();
            g_bp.pending_state_override_count.store(0u, std::memory_order_release);
        }
        {
            std::lock_guard<std::mutex> mlk(g_bp.flinch_mgr_mutex);
            std::memset(g_bp.active_flinch_mgrs, 0, sizeof(g_bp.active_flinch_mgrs));
            g_bp.flinch_mgr_cursor = 0;
        }
    }
    return true;
}
bool get_ragdoll_hit_flinch_enabled() noexcept {
    return g_bp.hit_flinch_enabled.load(std::memory_order_acquire);
}

bool set_ragdoll_hit_flinch_preset(int32_t pa_state, std::string& error) {
    if (pa_state < 0 || pa_state > 16) {
        error = "hit_flinch_preset out of range [0, 16]";
        return false;
    }
    g_bp.hit_flinch_preset.store(pa_state, std::memory_order_release);
    return true;
}
int32_t get_ragdoll_hit_flinch_preset() noexcept {
    return g_bp.hit_flinch_preset.load(std::memory_order_acquire);
}

bool set_ragdoll_hit_flinch_duration(float sec, std::string& error) {
    if (!std::isfinite(sec) || sec < 0.05f || sec > 3.0f) {
        error = "hit_flinch_duration out of range [0.05, 3.0]";
        return false;
    }
    g_bp.hit_flinch_duration.store(sec, std::memory_order_release);
    return true;
}
float get_ragdoll_hit_flinch_duration() noexcept {
    return g_bp.hit_flinch_duration.load(std::memory_order_acquire);
}

bool set_ragdoll_hit_flinch_stiffness(float stiffness, std::string& error) {
    if (!std::isfinite(stiffness) || stiffness < 0.0f || stiffness > 1.0f) {
        error = "hit_flinch_stiffness out of range [0.0, 1.0]";
        return false;
    }
    if (std::fabs(stiffness - 1.0f) > 1e-4f || g_bp.hit_flinch_enabled.load(std::memory_order_acquire)) {
        std::string ignored;
        (void)ensure_ragdoll_stiffness_hooks(ignored);
    }
    g_bp.hit_flinch_stiffness.store(stiffness, std::memory_order_release);
    return true;
}
float get_ragdoll_hit_flinch_stiffness() noexcept {
    return g_bp.hit_flinch_stiffness.load(std::memory_order_acquire);
}

bool set_ragdoll_hit_flinch_impulse(float impulse, std::string& error) {
    if (!std::isfinite(impulse) || impulse < 0.0f || impulse > 25.0f) {
        error = "hit_flinch_impulse out of range [0.0, 25.0]";
        return false;
    }
    g_bp.hit_flinch_impulse.store(impulse, std::memory_order_release);
    return true;
}
float get_ragdoll_hit_flinch_impulse() noexcept {
    return g_bp.hit_flinch_impulse.load(std::memory_order_acquire);
}

bool set_ragdoll_hit_flinch_cooldown(float sec, std::string& error) {
    if (!std::isfinite(sec) || sec < 0.05f || sec > 10.0f) {
        error = "hit_flinch_cooldown out of range [0.05, 10.0]";
        return false;
    }
    g_bp.hit_flinch_cooldown.store(sec, std::memory_order_release);
    return true;
}
float get_ragdoll_hit_flinch_cooldown() noexcept {
    return g_bp.hit_flinch_cooldown.load(std::memory_order_acquire);
}

bool set_ragdoll_heavy_hit_trips(bool enabled, std::string& error) {
    if (enabled) {
        if (!ensure_living_fall_ready(error)) return false;
        if (!ensure_target_result_hook(error)) return false;
        std::string ignored;
        (void)ensure_hp_delta_hook(ignored);
    }
    g_bp.heavy_hit_trips.store(enabled, std::memory_order_release);
    if (!enabled && !g_bp.sprint_bump_trips.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> flk(g_bp.fall_queue_mutex);
        g_bp.pending_falls.clear();
        g_bp.pending_fall_count.store(0u, std::memory_order_release);
    }
    return true;
}
bool get_ragdoll_heavy_hit_trips() noexcept {
    return g_bp.heavy_hit_trips.load(std::memory_order_acquire);
}

bool set_ragdoll_heavy_hit_min_damage(float dmg, std::string& error) {
    if (!std::isfinite(dmg) || dmg < 1.0f || dmg > 100000.0f) {
        error = "heavy_hit_min_damage out of range [1.0, 100000.0]";
        return false;
    }
    g_bp.heavy_hit_min_damage.store(dmg, std::memory_order_release);
    return true;
}
float get_ragdoll_heavy_hit_min_damage() noexcept {
    return g_bp.heavy_hit_min_damage.load(std::memory_order_acquire);
}

bool set_ragdoll_heavy_hit_chance(float chance, std::string& error) {
    if (!std::isfinite(chance) || chance < 0.0f || chance > 1.0f) {
        error = "heavy_hit_chance out of range [0.0, 1.0]";
        return false;
    }
    g_bp.heavy_hit_chance.store(chance, std::memory_order_release);
    return true;
}
float get_ragdoll_heavy_hit_chance() noexcept {
    return g_bp.heavy_hit_chance.load(std::memory_order_acquire);
}

bool set_ragdoll_heavy_hit_cooldown(float sec, std::string& error) {
    if (!std::isfinite(sec) || sec < 0.2f || sec > 30.0f) {
        error = "heavy_hit_cooldown out of range [0.2, 30.0]";
        return false;
    }
    g_bp.heavy_hit_cooldown.store(sec, std::memory_order_release);
    return true;
}
float get_ragdoll_heavy_hit_cooldown() noexcept {
    return g_bp.heavy_hit_cooldown.load(std::memory_order_acquire);
}

bool set_ragdoll_heavy_hit_impulse(float impulse, std::string& error) {
    if (!std::isfinite(impulse) || impulse < 0.0f || impulse > 30.0f) {
        error = "heavy_hit_impulse out of range [0.0, 30.0]";
        return false;
    }
    g_bp.heavy_hit_impulse.store(impulse, std::memory_order_release);
    return true;
}
float get_ragdoll_heavy_hit_impulse() noexcept {
    return g_bp.heavy_hit_impulse.load(std::memory_order_acquire);
}

bool set_ragdoll_sprint_bump_trips(bool enabled, std::string& error) {
    if (enabled) {
        if (!ensure_living_fall_ready(error)) return false;
        if (!ensure_collision_hook(error)) return false;
    }
    g_bp.sprint_bump_trips.store(enabled, std::memory_order_release);
    if (!enabled && !g_bp.heavy_hit_trips.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> flk(g_bp.fall_queue_mutex);
        g_bp.pending_falls.clear();
        g_bp.pending_fall_count.store(0u, std::memory_order_release);
    }
    return true;
}
bool get_ragdoll_sprint_bump_trips() noexcept {
    return g_bp.sprint_bump_trips.load(std::memory_order_acquire);
}

bool set_ragdoll_sprint_bump_target(int32_t target_mode, std::string& error) {
    if (target_mode < 0 || target_mode > 1) {
        error = "sprint_bump_target must be 0 (enemies_only) or 1 (all_npcs)";
        return false;
    }
    g_bp.sprint_bump_target.store(target_mode, std::memory_order_release);
    return true;
}
int32_t get_ragdoll_sprint_bump_target() noexcept {
    return g_bp.sprint_bump_target.load(std::memory_order_acquire);
}

bool set_ragdoll_sprint_bump_min_speed(float speed_mps, std::string& error) {
    if (!std::isfinite(speed_mps) || speed_mps < 1.0f || speed_mps > 30.0f) {
        error = "sprint_bump_min_speed out of range [1.0, 30.0]";
        return false;
    }
    g_bp.sprint_bump_min_speed.store(speed_mps, std::memory_order_release);
    return true;
}
float get_ragdoll_sprint_bump_min_speed() noexcept {
    return g_bp.sprint_bump_min_speed.load(std::memory_order_acquire);
}

bool set_ragdoll_sprint_bump_cooldown(float sec, std::string& error) {
    if (!std::isfinite(sec) || sec < 0.2f || sec > 30.0f) {
        error = "sprint_bump_cooldown out of range [0.2, 30.0]";
        return false;
    }
    g_bp.sprint_bump_cooldown.store(sec, std::memory_order_release);
    return true;
}
float get_ragdoll_sprint_bump_cooldown() noexcept {
    return g_bp.sprint_bump_cooldown.load(std::memory_order_acquire);
}

bool set_ragdoll_sprint_bump_impulse(float impulse, std::string& error) {
    if (!std::isfinite(impulse) || impulse < 0.0f || impulse > 30.0f) {
        error = "sprint_bump_impulse out of range [0.0, 30.0]";
        return false;
    }
    g_bp.sprint_bump_impulse.store(impulse, std::memory_order_release);
    return true;
}
float get_ragdoll_sprint_bump_impulse() noexcept {
    return g_bp.sprint_bump_impulse.load(std::memory_order_acquire);
}

bool set_ragdoll_tuning(const RagdollTuningSnapshot& in, std::string& error) {
    if (!set_ragdoll_impulse_scale(in.impulse_scale, error)) return false;
    if (!set_ragdoll_horizontal_scale(in.horizontal_scale, error)) return false;
    if (!set_ragdoll_upward_lift(in.upward_lift, error)) return false;
    if (!set_ragdoll_velocity_scale(in.velocity_scale, error)) return false;
    if (!set_ragdoll_transition_scale(in.transition_scale, error)) return false;
    if (!set_corpse_lifetime_sec(in.corpse_lifetime_sec, error)) return false;
    if (!set_max_dead_bodies(in.max_dead_bodies, error)) return false;
    if (!set_ragdoll_instant_free_fall(in.instant_free_fall, error)) return false;
    if (std::fabs(in.motor_stiffness - 1.0f) > 1e-4f || g_bp.ragdoll_stiffness_ready) {
        if (!set_ragdoll_motor_stiffness(in.motor_stiffness, error)) return false;
    }
    if (in.never_freeze || g_bp.ragdoll_never_freeze.load(std::memory_order_acquire)) {
        if (!set_ragdoll_never_freeze(in.never_freeze, error)) return false;
    }
    if (in.unclamp_speed || g_bp.ragdoll_unclamp_speed.load(std::memory_order_acquire)) {
        if (!set_ragdoll_unclamp_speed(in.unclamp_speed, error)) return false;
    }
    if (std::fabs(in.death_launch_scale - 1.0f) > 1e-4f || g_bp.death_launch_ready) {
        if (!set_ragdoll_death_launch_scale(in.death_launch_scale, error)) return false;
    }
    if (std::fabs(in.gravity_factor - 1.0f) > 1e-4f ||
        std::fabs(g_bp.ragdoll_gravity_factor.load(std::memory_order_acquire) - 1.0f) > 1e-4f) {
        if (!set_ragdoll_gravity_factor(in.gravity_factor, error)) return false;
    }
    if (in.linear_damping >= 0.0f || g_bp.ragdoll_linear_damping.load(std::memory_order_acquire) >= 0.0f) {
        if (!set_ragdoll_linear_damping(in.linear_damping, error)) return false;
    }
    if (in.angular_damping >= 0.0f || g_bp.ragdoll_angular_damping.load(std::memory_order_acquire) >= 0.0f) {
        if (!set_ragdoll_angular_damping(in.angular_damping, error)) return false;
    }
    if (in.frame0_death_ragdoll || g_bp.frame0_death_ragdoll.load(std::memory_order_acquire)) {
        if (!set_ragdoll_frame0_death(in.frame0_death_ragdoll, error)) return false;
    }
    if (in.no_kill_animations || g_bp.no_kill_animations.load(std::memory_order_acquire)) {
        if (!set_ragdoll_no_kill_animations(in.no_kill_animations, error)) return false;
    }
    if (in.reduce_hit_reactions != 0 || g_bp.reduce_hit_reactions.load(std::memory_order_acquire) != 0) {
        if (!set_ragdoll_reduce_hit_reactions(in.reduce_hit_reactions, error)) return false;
    }
    if (in.bypass_fatal_bleedout || g_bp.bypass_fatal_bleedout.load(std::memory_order_acquire)) {
        if (!set_ragdoll_bypass_fatal(in.bypass_fatal_bleedout, error)) return false;
    }
    if (in.suppress_kill_slowmo != 0 || g_bp.suppress_kill_slowmo.load(std::memory_order_acquire) != 0) {
        if (!set_ragdoll_suppress_kill_slowmo(in.suppress_kill_slowmo, error)) return false;
    }
    if (in.suppress_finisher_camera != 0 || g_bp.suppress_finisher_camera.load(std::memory_order_acquire) != 0) {
        if (!set_ragdoll_suppress_finisher_camera(in.suppress_finisher_camera, error)) return false;
    }
    if (!set_ragdoll_hit_flinch_preset(in.hit_flinch_preset, error)) return false;
    if (!set_ragdoll_hit_flinch_duration(in.hit_flinch_duration, error)) return false;
    if (!set_ragdoll_hit_flinch_stiffness(in.hit_flinch_stiffness, error)) return false;
    if (!set_ragdoll_hit_flinch_impulse(in.hit_flinch_impulse, error)) return false;
    if (!set_ragdoll_hit_flinch_cooldown(in.hit_flinch_cooldown, error)) return false;
    if (in.hit_flinch_enabled || g_bp.hit_flinch_enabled.load(std::memory_order_acquire)) {
        if (!set_ragdoll_hit_flinch_enabled(in.hit_flinch_enabled, error)) return false;
    }
    if (!set_ragdoll_heavy_hit_min_damage(in.heavy_hit_min_damage, error)) return false;
    if (!set_ragdoll_heavy_hit_chance(in.heavy_hit_chance, error)) return false;
    if (!set_ragdoll_heavy_hit_cooldown(in.heavy_hit_cooldown, error)) return false;
    if (!set_ragdoll_heavy_hit_impulse(in.heavy_hit_impulse, error)) return false;
    if (in.heavy_hit_trips || g_bp.heavy_hit_trips.load(std::memory_order_acquire)) {
        if (!set_ragdoll_heavy_hit_trips(in.heavy_hit_trips, error)) return false;
    }
    if (!set_ragdoll_sprint_bump_target(in.sprint_bump_target, error)) return false;
    if (!set_ragdoll_sprint_bump_min_speed(in.sprint_bump_min_speed, error)) return false;
    if (!set_ragdoll_sprint_bump_cooldown(in.sprint_bump_cooldown, error)) return false;
    if (!set_ragdoll_sprint_bump_impulse(in.sprint_bump_impulse, error)) return false;
    if (in.sprint_bump_trips || g_bp.sprint_bump_trips.load(std::memory_order_acquire)) {
        if (!set_ragdoll_sprint_bump_trips(in.sprint_bump_trips, error)) return false;
    }
    return true;
}

void get_ragdoll_tuning(RagdollTuningSnapshot& out) noexcept {
    SrwExclusiveGuard lk(g_bp.data_lock);
    resolve_actor_offsets();
    capture_ragdoll_baselines_locked();
    out.available = g_bp.impulse_ready || g_bp.ragdoll_ready || g_bp.ragdoll_apply_ready ||
                    g_bp.ragdoll_stiffness_ready || g_bp.death_launch_ready ||
                    g_bp.notify_dead_ready || g_bp.request_preset_ready || g_bp.hp_delta_ready ||
                    g_bp.fx_suppress_ready || g_bp.build_specs_ready || g_bp.hit_flinch_ready ||
                    g_bp.corpse_gc_ready || g_bp.corpse_logout_ready || g_bp.corpse_do_logout_ready ||
                    (g_bp.addr_dead_age_ms != 0u) || (g_bp.addr_max_dead_bodies != 0u) ||
                    (g_bp.addr_marked_grace_ms != 0u) || (g_bp.addr_client_max_dead != 0u) ||
                    (g_bp.addr_use_baked_die_pose != 0u) || (g_bp.addr_enable_vel_stabilizer != 0u);
    out.impulse_scale = g_bp.ragdoll_impulse_scale.load(std::memory_order_acquire);
    out.horizontal_scale = g_bp.ragdoll_horizontal_scale.load(std::memory_order_acquire);
    out.upward_lift = g_bp.ragdoll_upward_lift.load(std::memory_order_acquire);
    out.velocity_scale = g_bp.ragdoll_velocity_scale.load(std::memory_order_acquire);
    out.transition_scale = g_bp.ragdoll_transition_scale.load(std::memory_order_acquire);
    out.corpse_lifetime_sec = g_bp.corpse_lifetime_sec;
    out.max_dead_bodies = g_bp.max_dead_bodies;
    out.instant_free_fall = g_bp.ragdoll_instant_free_fall.load(std::memory_order_acquire);
    out.motor_stiffness = g_bp.ragdoll_motor_stiffness.load(std::memory_order_acquire);
    out.never_freeze = g_bp.ragdoll_never_freeze.load(std::memory_order_acquire);
    out.unclamp_speed = g_bp.ragdoll_unclamp_speed.load(std::memory_order_acquire);
    out.death_launch_scale = g_bp.ragdoll_death_launch_scale.load(std::memory_order_acquire);
    out.gravity_factor = g_bp.ragdoll_gravity_factor.load(std::memory_order_acquire);
    out.linear_damping = g_bp.ragdoll_linear_damping.load(std::memory_order_acquire);
    out.angular_damping = g_bp.ragdoll_angular_damping.load(std::memory_order_acquire);
    out.frame0_death_ragdoll = g_bp.frame0_death_ragdoll.load(std::memory_order_acquire);
    out.no_kill_animations = g_bp.no_kill_animations.load(std::memory_order_acquire);
    out.bypass_fatal_bleedout = g_bp.bypass_fatal_bleedout.load(std::memory_order_acquire);
    out.suppress_kill_slowmo = g_bp.suppress_kill_slowmo.load(std::memory_order_acquire);
    out.suppress_finisher_camera = g_bp.suppress_finisher_camera.load(std::memory_order_acquire);
    out.hit_flinch_enabled = g_bp.hit_flinch_enabled.load(std::memory_order_acquire);
    out.hit_flinch_preset = g_bp.hit_flinch_preset.load(std::memory_order_acquire);
    out.hit_flinch_duration = g_bp.hit_flinch_duration.load(std::memory_order_acquire);
    out.hit_flinch_stiffness = g_bp.hit_flinch_stiffness.load(std::memory_order_acquire);
    out.hit_flinch_impulse = g_bp.hit_flinch_impulse.load(std::memory_order_acquire);
    out.hit_flinch_cooldown = g_bp.hit_flinch_cooldown.load(std::memory_order_acquire);
    out.heavy_hit_trips = g_bp.heavy_hit_trips.load(std::memory_order_acquire);
    out.heavy_hit_min_damage = g_bp.heavy_hit_min_damage.load(std::memory_order_acquire);
    out.heavy_hit_chance = g_bp.heavy_hit_chance.load(std::memory_order_acquire);
    out.heavy_hit_cooldown = g_bp.heavy_hit_cooldown.load(std::memory_order_acquire);
    out.heavy_hit_impulse = g_bp.heavy_hit_impulse.load(std::memory_order_acquire);
    out.sprint_bump_trips = g_bp.sprint_bump_trips.load(std::memory_order_acquire);
    out.sprint_bump_target = g_bp.sprint_bump_target.load(std::memory_order_acquire);
    out.sprint_bump_min_speed = g_bp.sprint_bump_min_speed.load(std::memory_order_acquire);
    out.sprint_bump_cooldown = g_bp.sprint_bump_cooldown.load(std::memory_order_acquire);
    out.sprint_bump_impulse = g_bp.sprint_bump_impulse.load(std::memory_order_acquire);
    std::uintptr_t dummy_vt = 0;
    out.physics_world_ready = seh_physics_world_ready(g_bp.addr_physics_world, g_bp.addr_physics_world_mgr, dummy_vt);
    out.impulses_applied = g_bp.impulses_applied.load(std::memory_order_relaxed);
    out.observed_impulses = g_bp.observed_impulses.load(std::memory_order_relaxed);
    out.observed_ragdolls = g_bp.observed_ragdolls.load(std::memory_order_relaxed);
    out.frame0_deaths_triggered = g_bp.frame0_deaths_triggered.load(std::memory_order_relaxed);
    out.fatal_bypasses = g_bp.fatal_bypasses.load(std::memory_order_relaxed);
    out.slowmo_suppressed = g_bp.slowmo_suppressed.load(std::memory_order_relaxed);
    out.camera_cuts_suppressed = g_bp.camera_cuts_suppressed.load(std::memory_order_relaxed);
    out.hit_flinches_triggered = g_bp.hit_flinches_triggered.load(std::memory_order_relaxed);
    out.living_falls_triggered = g_bp.living_falls_triggered.load(std::memory_order_relaxed);
    uint32_t live_corpses = 0u;
    if (seh_read_client_dead_actor_count(g_bp.actor_offs, live_corpses)) {
        out.corpses_protected = live_corpses;
    } else {
        out.corpses_protected = g_bp.corpses_protected.load(std::memory_order_relaxed);
    }
    out.kill_anims_blocked = g_bp.kill_anims_blocked.load(std::memory_order_relaxed);
    out.reduce_hit_reactions = g_bp.reduce_hit_reactions.load(std::memory_order_acquire);
    out.hit_reactions_reduced = g_bp.hit_reactions_reduced.load(std::memory_order_relaxed);
}

bool reset_ragdoll_tuning(std::string& error) {
    g_bp.ragdoll_impulse_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_horizontal_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_upward_lift.store(0.0f, std::memory_order_release);
    g_bp.ragdoll_velocity_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_transition_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_instant_free_fall.store(false, std::memory_order_release);
    g_bp.ragdoll_motor_stiffness.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_never_freeze.store(false, std::memory_order_release);
    g_bp.ragdoll_unclamp_speed.store(false, std::memory_order_release);
    g_bp.ragdoll_death_launch_scale.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_gravity_factor.store(1.0f, std::memory_order_release);
    g_bp.ragdoll_linear_damping.store(-1.0f, std::memory_order_release);
    g_bp.ragdoll_angular_damping.store(-1.0f, std::memory_order_release);
    g_bp.ragdoll_body_props_gen.fetch_add(1u, std::memory_order_acq_rel);
    restore_and_clear_body_props(true);
    g_bp.cached_preset_dataset.store(0u, std::memory_order_release);

    g_bp.frame0_death_ragdoll.store(false, std::memory_order_release);
    g_bp.no_kill_animations.store(false, std::memory_order_release);
    g_bp.bypass_fatal_bleedout.store(false, std::memory_order_release);
    g_bp.suppress_kill_slowmo.store(0, std::memory_order_release);
    g_bp.suppress_finisher_camera.store(0, std::memory_order_release);
    g_bp.reduce_hit_reactions.store(0, std::memory_order_release);
    g_bp.last_npc_death_ms.store(0ULL, std::memory_order_release);

    g_bp.hit_flinch_enabled.store(false, std::memory_order_release);
    g_bp.hit_flinch_preset.store(7, std::memory_order_release);
    g_bp.hit_flinch_duration.store(0.28f, std::memory_order_release);
    g_bp.hit_flinch_stiffness.store(0.45f, std::memory_order_release);
    g_bp.hit_flinch_impulse.store(2.5f, std::memory_order_release);
    g_bp.hit_flinch_cooldown.store(0.35f, std::memory_order_release);

    g_bp.heavy_hit_trips.store(false, std::memory_order_release);
    g_bp.heavy_hit_min_damage.store(40.0f, std::memory_order_release);
    g_bp.heavy_hit_chance.store(0.35f, std::memory_order_release);
    g_bp.heavy_hit_cooldown.store(3.0f, std::memory_order_release);
    g_bp.heavy_hit_impulse.store(4.5f, std::memory_order_release);
    g_bp.sprint_bump_trips.store(false, std::memory_order_release);
    g_bp.sprint_bump_target.store(0, std::memory_order_release);
    g_bp.sprint_bump_min_speed.store(5.2f, std::memory_order_release);
    g_bp.sprint_bump_cooldown.store(3.0f, std::memory_order_release);
    g_bp.sprint_bump_impulse.store(5.0f, std::memory_order_release);

    {
        std::lock_guard<std::mutex> ilk(g_bp.impulse_queue_mutex);
        g_bp.pending_impulses.clear();
        g_bp.pending_impulse_count.store(0u, std::memory_order_release);
    }
    {
        std::lock_guard<std::mutex> slk(g_bp.state_override_mutex);
        g_bp.pending_state_overrides.clear();
        g_bp.pending_state_override_count.store(0u, std::memory_order_release);
    }
    {
        std::lock_guard<std::mutex> flk(g_bp.fall_queue_mutex);
        g_bp.pending_falls.clear();
        g_bp.pending_fall_count.store(0u, std::memory_order_release);
        g_bp.server_fall_results.clear();
        g_bp.server_fall_result_count.store(0u, std::memory_order_release);
    }
    {
        std::lock_guard<std::mutex> flk(g_bp.flinch_queue_mutex);
        g_bp.pending_flinches.clear();
        g_bp.pending_flinch_count.store(0u, std::memory_order_release);
    }
    {
        std::lock_guard<std::mutex> mlk(g_bp.flinch_mgr_mutex);
        std::memset(g_bp.active_flinch_mgrs, 0, sizeof(g_bp.active_flinch_mgrs));
        g_bp.flinch_mgr_cursor = 0;
    }
    {
        std::lock_guard<std::mutex> clk(g_bp.combat_track_mutex);
        std::memset(g_bp.recent_damages, 0, sizeof(g_bp.recent_damages));
        g_bp.recent_damage_cursor = 0;
        std::memset(g_bp.recent_hit_targets, 0, sizeof(g_bp.recent_hit_targets));
        g_bp.recent_hit_target_cursor = 0;
        std::memset(g_bp.frame0_death_dedup, 0, sizeof(g_bp.frame0_death_dedup));
        g_bp.frame0_death_cursor = 0;
        std::memset(g_bp.recent_server_deaths, 0, sizeof(g_bp.recent_server_deaths));
        g_bp.recent_server_death_cursor = 0;
        std::memset(g_bp.recent_death_lifts, 0, sizeof(g_bp.recent_death_lifts));
        g_bp.recent_death_lift_cursor = 0;
        std::memset(g_bp.recent_death_launches, 0, sizeof(g_bp.recent_death_launches));
        g_bp.recent_death_launch_cursor = 0;
        g_bp.recent_death_launch_active.store(0u, std::memory_order_release);
        std::memset(g_bp.flinch_cooldowns, 0, sizeof(g_bp.flinch_cooldowns));
        g_bp.flinch_cooldown_cursor = 0;
        std::memset(g_bp.heavy_trip_cooldowns, 0, sizeof(g_bp.heavy_trip_cooldowns));
        g_bp.heavy_trip_cooldown_cursor = 0;
        std::memset(g_bp.bump_trip_cooldowns, 0, sizeof(g_bp.bump_trip_cooldowns));
        g_bp.bump_trip_cooldown_cursor = 0;
    }
    {
        std::lock_guard<std::mutex> tlk(g_bp.trigger_queue_mutex);
        g_bp.pending_bypasses.clear();
        g_bp.pending_bypass_count.store(0u, std::memory_order_release);
    }
    clear_dead_ragdoll_locks();
    bool ok = true;
    {
        SrwExclusiveGuard lk(g_bp.data_lock);
        apply_use_baked_die_pose_locked(false);
        apply_ragdoll_stability_globals_locked(false, false);
        if (g_bp.addr_die_impulse_min && g_bp.orig_die_impulse_min_saved && g_bp.dirty_die_impulse_min) {
            (void)seh_write_f32(g_bp.addr_die_impulse_min, g_bp.orig_die_impulse_min);
            g_bp.dirty_die_impulse_min = false;
        }
        if (g_bp.addr_die_impulse_max && g_bp.orig_die_impulse_max_saved && g_bp.dirty_die_impulse_max) {
            (void)seh_write_f32(g_bp.addr_die_impulse_max, g_bp.orig_die_impulse_max);
            g_bp.dirty_die_impulse_max = false;
        }
        g_bp.corpse_gc_protect_active.store(false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> clk(g_bp.corpse_track_mutex);
            g_bp.corpse_tracks.clear();
            g_bp.gc_pass_protected = 0u;
        }
        g_bp.corpses_protected.store(0u, std::memory_order_release);
        g_bp.corpse_lifetime_sec = g_bp.orig_dead_age_saved
            ? (static_cast<float>(g_bp.orig_dead_age_ms) / 1000.0f) : 10.0f;
        g_bp.corpse_lifetime_user_set = false;
        g_bp.max_dead_bodies = g_bp.orig_max_dead_saved ? g_bp.orig_max_dead_bodies : 30;
        g_bp.max_dead_bodies_user_set = false;
        g_bp.target_corpse_lifetime_sec.store(g_bp.corpse_lifetime_sec, std::memory_order_release);
        g_bp.target_max_dead_bodies.store(g_bp.max_dead_bodies, std::memory_order_release);
        if (g_bp.dirty_dead_age || g_bp.dirty_max_dead || g_bp.dirty_marked_grace || g_bp.dirty_client_max_dead) {
            ok = apply_corpse_globals_locked(error);
        }
    }
    havok_powers_runtime::reset_ragdoll();
    combat_anim_runtime::reset();
    return ok;
}

void reset_physics_runtime() noexcept {
    std::string ignored;
    g_bp.npc_collision.store(true, std::memory_order_release);
    (void)reset_destruction(ignored);
    (void)reset_ragdoll_tuning(ignored);
    havok_powers_runtime::reset();
}

bool set_allow_explicit_logout(bool allow) noexcept {
    const bool prev = t_allow_explicit_logout;
    t_allow_explicit_logout = allow;
    return prev;
}

bool is_in_death_launch_impulse() noexcept {
    return t_in_death_launch_impulse;
}

bool consume_death_launch_impulse_guard(std::uintptr_t ragdoll_inst) noexcept {
    if (t_in_death_launch_impulse) return true;
    if (g_bp.recent_death_launch_active.load(std::memory_order_acquire) == 0u) return false;
    const std::uintptr_t tick_ctrl = t_current_ragdoll_tick_ctrl;
    if (!is_canon_ptr(tick_ctrl) && !is_canon_ptr(ragdoll_inst)) return false;
    const uint64_t now = steady_ms_now();
    bool matched = false;
    uint32_t active = 0u;
    std::lock_guard<std::mutex> lk(g_bp.combat_track_mutex);
    for (auto& e : g_bp.recent_death_launches) {
        if (e.timestamp_ms == 0ULL) continue;
        if (now < e.timestamp_ms || (now - e.timestamp_ms) > 500ULL) {
            e = RecentDeathLaunchEntry{};
            continue;
        }
        if (!matched &&
            ((is_canon_ptr(tick_ctrl) && e.ctrl == tick_ctrl) ||
             (is_canon_ptr(ragdoll_inst) && e.rd == ragdoll_inst))) {
            matched = true;
            e = RecentDeathLaunchEntry{};
            continue;
        }
        ++active;
    }
    g_bp.recent_death_launch_active.store(active, std::memory_order_release);
    return matched;
}

float get_ragdoll_horizontal_scale() noexcept {
    return g_bp.ragdoll_horizontal_scale.load(std::memory_order_acquire);
}

float get_ragdoll_death_launch_scale() noexcept {
    return g_bp.ragdoll_death_launch_scale.load(std::memory_order_acquire);
}

bool get_ragdoll_unclamp_speed() noexcept {
    return g_bp.ragdoll_unclamp_speed.load(std::memory_order_acquire);
}

#else

void reset() noexcept {
    havok_powers_runtime::reset();
    combat_anim_runtime::reset();
}
bool set_blood_settings(const BloodSettingsSnapshot&, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_decal_lifetime_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_decal_fade_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_splatter_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_splatter_lifetime_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_pool_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_pool_lifetime_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_max_body_decals(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_blood_player_only(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_blood_npc_only(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_blood_wash_off(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_decal_lifetime_hook_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_splatter_hook_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_blood_droplet_count_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_droplet_count_scale() noexcept { return 1.0f; }
bool set_blood_spray_velocity_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_spray_velocity_scale() noexcept { return 1.0f; }
bool set_blood_gravity_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_gravity_scale() noexcept { return 1.0f; }
bool set_blood_sim_speed_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_sim_speed_scale() noexcept { return 1.0f; }
bool set_blood_opacity_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_opacity_scale() noexcept { return 1.0f; }
bool set_blood_decal_all_surfaces(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_blood_decal_all_surfaces() noexcept { return false; }
bool set_blood_wetness_duration_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_wetness_duration_scale() noexcept { return 1.0f; }
bool set_blood_crisp_decals(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_blood_crisp_decals() noexcept { return false; }
bool set_blood_tint_r(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_tint_r() noexcept { return -1.0f; }
bool set_blood_tint_g(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_tint_g() noexcept { return -1.0f; }
bool set_blood_tint_b(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_tint_b() noexcept { return -1.0f; }
bool set_blood_body_wet_gloss(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_body_wet_gloss() noexcept { return -1.0f; }
bool set_blood_body_stain_opacity(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_body_stain_opacity() noexcept { return -1.0f; }
bool set_blood_body_slope_sharpness(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_body_slope_sharpness() noexcept { return -1.0f; }
bool set_blood_body_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_body_scale() noexcept { return 1.0f; }
bool set_blood_unlimited_pools(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_blood_unlimited_pools() noexcept { return false; }
bool set_blood_multi_hit_count(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
int32_t get_blood_multi_hit_count() noexcept { return 3; }
bool set_blood_weapon_lifetime_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_weapon_lifetime_scale() noexcept { return 1.0f; }
bool set_blood_weapon_opacity_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_weapon_opacity_scale() noexcept { return 1.0f; }
bool set_blood_player_attacker_spatter(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_blood_player_attacker_spatter() noexcept { return false; }
bool set_blood_player_spatter_intensity(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_player_spatter_intensity() noexcept { return 1.0f; }
bool set_blood_player_duration_sec(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_player_duration_sec() noexcept { return 90.0f; }
bool set_blood_spawn_hit_pools(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_blood_spawn_hit_pools() noexcept { return false; }
bool set_blood_corpse_bleed_pools(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_blood_corpse_bleed_pools() noexcept { return false; }
bool set_blood_arterial_spray_bursts(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_blood_arterial_spray_bursts() noexcept { return false; }
bool set_blood_footprints(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_blood_footprints() noexcept { return false; }
bool set_blood_max_spawned_pools(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
int32_t get_blood_max_spawned_pools() noexcept { return 128; }
bool set_blood_spawned_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_blood_spawned_scale() noexcept { return 1.0f; }
bool clear_spawned_blood(std::string& e) { e = "CDAL hooks disabled"; return false; }
bool clean_player_blood(std::string& e) { e = "CDAL hooks disabled"; return false; }
void get_blood_settings(BloodSettingsSnapshot& out) noexcept { out = BloodSettingsSnapshot{}; }
bool reset_blood(std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_destruction(const DestructionSettingsSnapshot&, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_destruction_persistent(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_destruction_full_physics_debris(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_destruction_lifetime_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_destruction_max_pieces(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_destruction_debris_fade_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_destruction_distance_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_destruction_lifetime_hook_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_destruction_fragility(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
int32_t get_destruction_fragility() noexcept { return 0; }
bool set_destruction_easy_shatter(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_destruction_easy_shatter() noexcept { return false; }
bool set_destruction_contact_break_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_contact_break_scale() noexcept { return 1.0f; }
bool set_destruction_debris_scatter_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_scatter_scale() noexcept { return 1.0f; }
bool set_destruction_debris_gravity_factor(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_gravity_factor() noexcept { return 1.0f; }
bool set_destruction_debris_linear_damping(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_linear_damping() noexcept { return -1.0f; }
bool set_destruction_debris_angular_damping(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_angular_damping() noexcept { return -1.0f; }
bool set_destruction_debris_mass(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_mass() noexcept { return -1.0f; }
bool set_destruction_damage_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_damage_scale() noexcept { return 1.0f; }
bool set_destruction_one_hit_destroy(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_destruction_one_hit_destroy() noexcept { return false; }
bool set_destruction_chain_reaction_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_chain_reaction_scale() noexcept { return 1.0f; }
bool set_destruction_debris_no_cull(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_destruction_debris_no_cull() noexcept { return false; }
bool set_destruction_debris_restitution(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_restitution() noexcept { return -1.0f; }
bool set_destruction_debris_friction(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_friction() noexcept { return -1.0f; }
bool set_destruction_debris_max_linear_speed(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_max_linear_speed() noexcept { return -1.0f; }
bool set_destruction_debris_max_angular_speed(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_max_angular_speed() noexcept { return -1.0f; }
bool set_destruction_debris_density(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_destruction_debris_density() noexcept { return -1.0f; }
bool set_destruction_unlock_disabled(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
int32_t get_destruction_unlock_disabled() noexcept { return 0; }
bool set_air_density(float density, std::string& e) { return havok_powers_runtime::set_air_density(density, e); }
float get_air_density() noexcept { return havok_powers_runtime::get_air_density(); }
bool break_radius(float, float, float, float, int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool wake_physics_area(float, float, float, float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_world_gravity_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_world_gravity_scale() noexcept { return 1.0f; }
void get_destruction(DestructionSettingsSnapshot& out) noexcept { out = DestructionSettingsSnapshot{}; }
bool reset_destruction(std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_npc_collision(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_npc_collision() noexcept { return true; }
void get_ragdoll_state(RagdollStateSnapshot& out, std::string& e) { out = RagdollStateSnapshot{}; e = "CDAL hooks disabled"; }
bool trigger_ragdoll(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool trigger_ragdoll_actor(int32_t, std::uintptr_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool trigger_ragdoll_actor_ex(int32_t, std::uintptr_t, float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool trigger_ragdoll_state_actor(int32_t, std::uintptr_t, float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool trigger_ragdoll_named_actor(const std::string&, std::uintptr_t, float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool trigger_living_fall(const LivingFallRequest&, std::string& e) { e = "CDAL hooks disabled"; return false; }
void run_server_fall(const LivingFallRequest&) noexcept {}
void on_game_frame(bool, float, float, float, HasAggroFn) noexcept {
    havok_powers_runtime::on_game_frame();
}
bool set_ragdoll_tuning(const RagdollTuningSnapshot&, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_impulse_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_horizontal_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_upward_lift(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_velocity_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_transition_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_corpse_lifetime_sec(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_max_dead_bodies(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_instant_free_fall(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_motor_stiffness(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_never_freeze(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_unclamp_speed(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_death_launch_scale(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_gravity_factor(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_linear_damping(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_angular_damping(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool set_ragdoll_frame0_death(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_ragdoll_frame0_death() noexcept { return false; }
bool set_ragdoll_no_kill_animations(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_ragdoll_no_kill_animations() noexcept { return false; }
bool set_ragdoll_reduce_hit_reactions(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
int32_t get_ragdoll_reduce_hit_reactions() noexcept { return 0; }
bool set_ragdoll_bypass_fatal(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_ragdoll_bypass_fatal() noexcept { return false; }
bool set_ragdoll_suppress_kill_slowmo(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
int32_t get_ragdoll_suppress_kill_slowmo() noexcept { return 0; }
bool set_ragdoll_suppress_finisher_camera(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
int32_t get_ragdoll_suppress_finisher_camera() noexcept { return 0; }
bool set_ragdoll_hit_flinch_enabled(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_ragdoll_hit_flinch_enabled() noexcept { return false; }
bool set_ragdoll_hit_flinch_preset(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
int32_t get_ragdoll_hit_flinch_preset() noexcept { return 7; }
bool set_ragdoll_hit_flinch_duration(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_hit_flinch_duration() noexcept { return 0.28f; }
bool set_ragdoll_hit_flinch_stiffness(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_hit_flinch_stiffness() noexcept { return 0.45f; }
bool set_ragdoll_hit_flinch_impulse(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_hit_flinch_impulse() noexcept { return 2.5f; }
bool set_ragdoll_hit_flinch_cooldown(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_hit_flinch_cooldown() noexcept { return 0.35f; }
bool set_ragdoll_heavy_hit_trips(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_ragdoll_heavy_hit_trips() noexcept { return false; }
bool set_ragdoll_heavy_hit_min_damage(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_heavy_hit_min_damage() noexcept { return 40.0f; }
bool set_ragdoll_heavy_hit_chance(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_heavy_hit_chance() noexcept { return 0.35f; }
bool set_ragdoll_heavy_hit_cooldown(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_heavy_hit_cooldown() noexcept { return 3.0f; }
bool set_ragdoll_heavy_hit_impulse(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_heavy_hit_impulse() noexcept { return 4.5f; }
bool set_ragdoll_sprint_bump_trips(bool, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool get_ragdoll_sprint_bump_trips() noexcept { return false; }
bool set_ragdoll_sprint_bump_target(int32_t, std::string& e) { e = "CDAL hooks disabled"; return false; }
int32_t get_ragdoll_sprint_bump_target() noexcept { return 0; }
bool set_ragdoll_sprint_bump_min_speed(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_sprint_bump_min_speed() noexcept { return 5.2f; }
bool set_ragdoll_sprint_bump_cooldown(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_sprint_bump_cooldown() noexcept { return 3.0f; }
bool set_ragdoll_sprint_bump_impulse(float, std::string& e) { e = "CDAL hooks disabled"; return false; }
float get_ragdoll_sprint_bump_impulse() noexcept { return 5.0f; }
bool apply_ragdoll_impulse(std::uintptr_t, float, float, float, std::string& e) { e = "CDAL hooks disabled"; return false; }
bool blast_ragdolls(const std::vector<RagdollBlastTarget>&, uint32_t&, std::string& e) { e = "CDAL hooks disabled"; return false; }
void get_ragdoll_tuning(RagdollTuningSnapshot& out) noexcept { out = RagdollTuningSnapshot{}; }
bool reset_ragdoll_tuning(std::string& e) {
    havok_powers_runtime::reset_ragdoll();
    combat_anim_runtime::reset();
    e = "CDAL hooks disabled";
    return false;
}
void reset_physics_runtime() noexcept {
    havok_powers_runtime::reset();
    combat_anim_runtime::reset();
}

bool set_allow_explicit_logout(bool) noexcept { return false; }
bool is_in_death_launch_impulse() noexcept { return false; }
bool consume_death_launch_impulse_guard(std::uintptr_t) noexcept { return false; }
float get_ragdoll_horizontal_scale() noexcept { return 1.0f; }
float get_ragdoll_death_launch_scale() noexcept { return 1.0f; }
bool get_ragdoll_unclamp_speed() noexcept { return false; }

#endif
}  // namespace bsx::lua::blood_physics_runtime
