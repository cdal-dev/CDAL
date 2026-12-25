// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "havok_powers_runtime.hpp"
#include "cutscene_handle.hpp"

#if defined(CDAL_HAS_HOOKS) && defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cdal/cdal.h>
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>

#include "blood_physics_runtime.hpp"
#include "transform_math.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace bsx::lua::havok_powers_runtime {
namespace {

constexpr uint32_t kMaxQueryBodies = 512u;
constexpr uint32_t kMaxAntigravEntries = 1024u;
constexpr uint32_t kMaxMotorCache = 256u;
constexpr uint32_t kMaxBowlingProjectiles = 64u;
constexpr uint32_t kMaxBowlingCandidates = 256u;
constexpr uint32_t kMaxBowlingCooldowns = 64u;
constexpr uint32_t kNumFilterLayers = 62u;

constexpr uint32_t kLayerNonBlockDebris = 0x10u;
constexpr uint32_t kLayerNonBlockDebrisCache = 0x11u;
constexpr uint32_t kLayerNonPlayerCharacter = 0x1Du;
constexpr uint32_t kLayerRagdollDynamic = 0x24u;
constexpr uint32_t kLayerRagdollDynamicDead = 0x25u;
constexpr uint32_t kLayerNonBlockRagdollDynamicDead = 0x26u;

constexpr uint32_t kOwnedFilterLayerCount = 6u;
constexpr uint32_t kOwnedFilterLayers[kOwnedFilterLayerCount] = {
    kLayerNonBlockDebris,
    kLayerNonBlockDebrisCache,
    kLayerNonPlayerCharacter,
    kLayerRagdollDynamic,
    kLayerRagdollDynamicDead,
    kLayerNonBlockRagdollDynamicDead,
};

inline bool is_canon_ptr(std::uintptr_t p) noexcept {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL;
}

inline bool is_canon_aligned8(std::uintptr_t p) noexcept {
    return is_canon_ptr(p) && ((p & 7ULL) == 0ULL);
}

inline uint64_t steady_ms_now() noexcept {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

struct SrwExclusiveGuard {
    SRWLOCK& lock;
    explicit SrwExclusiveGuard(SRWLOCK& l) noexcept : lock(l) { AcquireSRWLockExclusive(&lock); }
    ~SrwExclusiveGuard() noexcept { ReleaseSRWLockExclusive(&lock); }
    SrwExclusiveGuard(const SrwExclusiveGuard&) = delete;
    SrwExclusiveGuard& operator=(const SrwExclusiveGuard&) = delete;
};

// --- Native Havok & Game Function Prototypes ---
// PhysicsWorldReader vtable slots (ID 6243):
using ReaderGetAirDensityFn = float(__fastcall*)(std::uintptr_t reader);
using ReaderGetCollisionFilterFn = std::uintptr_t(__fastcall*)(std::uintptr_t reader);
using ReaderIsBodyValidFn = uint8_t(__fastcall*)(std::uintptr_t reader, uint64_t handle);
using ReaderGetBodyFn = std::uintptr_t(__fastcall*)(std::uintptr_t reader, uint64_t handle);
// Note: +0x0A0 takes (reader, outVel4_rdx, handle_r8), while +0x0A8 takes (reader, handle_rdx, outAng4_r8).
using ReaderGetBodyLinVelFn = void(__fastcall*)(std::uintptr_t reader, float* out_vel4, uint64_t handle);
using ReaderGetBodyAngVelFn = void(__fastcall*)(std::uintptr_t reader, uint64_t handle, float* out_ang4);
using ReaderGetBodyMassFn = float(__fastcall*)(std::uintptr_t reader, uint64_t handle);
using ReaderGetMotionFn = std::uintptr_t(__fastcall*)(std::uintptr_t reader, uint32_t motion_id);
using ReaderQueryAabbFn = void(__fastcall*)(std::uintptr_t reader, const void* query, void* collector);

inline float hk_half16_to_f32(uint16_t h) noexcept {
    const uint32_t bits = static_cast<uint32_t>(h) << 16;
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

// PhysicsWorldWriter vtable slots (ID 6198):
using WriterSetAirDensityFn = void(__fastcall*)(std::uintptr_t writer, float density);
using WriterApplyLinImpulseFn = void(__fastcall*)(std::uintptr_t writer, uint64_t handle,
                                                  const float* imp4, uint32_t act_mode);
using WriterApplyAngImpulseFn = void(__fastcall*)(std::uintptr_t writer, uint64_t handle,
                                                  const float* imp4, uint32_t act_mode);
using WriterApplyPointImpulseFn = void(__fastcall*)(std::uintptr_t writer, uint64_t handle,
                                                    const float* imp4, const float* world_pos4,
                                                    uint32_t act_mode);
using WriterSetBodyFloatFn = void(__fastcall*)(std::uintptr_t writer, uint64_t handle,
                                               float value, uint32_t act_mode);
using WriterActivateAabbFn = void(__fastcall*)(std::uintptr_t writer, const float* aabb8,
                                               uint64_t activating_handle);
using WriterSetBodyVecRawFn = void(__fastcall*)(std::uintptr_t writer, uint64_t handle,
                                                const float* vec4, uint32_t act_mode);

// Active ragdoll and impulse hooks:
using RagdollStateEnterFn = void(__fastcall*)(std::uintptr_t state, std::uintptr_t ragdoll_sub);
using RagdollStateUpdateMotorsFn = void(__fastcall*)(std::uintptr_t state, std::uintptr_t ragdoll_sub);
using RagdollOnContactSetupFn = void(__fastcall*)(std::uintptr_t ctrl);
using RagdollImpulseExecuteFn = void(__fastcall*)(std::uintptr_t rd, std::uintptr_t skel,
                                                  std::uintptr_t xform, std::uintptr_t pose,
                                                  const void* desc, int32_t* out_hit_bone);
using RagdollCtrlApplyImpulseFn = void(__fastcall*)(std::uintptr_t ctrl, const void* desc, uint8_t flag);

// Actor and ragdoll controller chain helpers:
using FindCompEntryFn = std::uintptr_t(__fastcall*)(std::uintptr_t table, const uint32_t* type_id);
using CastPhysicsOwnerFn = std::uintptr_t(__fastcall*)(std::uintptr_t obj);
using FindActorScopeFn = void* (__fastcall*)(void* actor_mgr, uint64_t* scope, uint32_t key);
using ReleaseActorScopeFn = void(__fastcall*)(uint64_t* scope);
using CharStaticLookupFn = void* (__fastcall*)(std::uintptr_t table, uint16_t char_id);

struct alignas(16) HknpAabbQuery {
    uint64_t m_filterData = 0;          // +0x00
    void* m_filter = nullptr;           // +0x08
    uint32_t m_collisionFilterInfo = 0; // +0x10
    uint32_t m_pad14 = 0;               // +0x14
    uint64_t m_levelOfDetail = 0;       // +0x18
    uint8_t m_broadPhaseFlag = 0;       // +0x20
    uint8_t m_excludeFlags = 0x00;      // +0x21
    uint8_t m_includeFlags = 0x02;      // +0x22 (DYNAMIC only)
    uint8_t m_pad23[13]{};              // +0x23..+0x2F
    alignas(16) float m_min[4]{};       // +0x30
    alignas(16) float m_max[4]{};       // +0x40
};
static_assert(sizeof(HknpAabbQuery) == 0x50);
static_assert(offsetof(HknpAabbQuery, m_filter) == 0x08);
static_assert(offsetof(HknpAabbQuery, m_excludeFlags) == 0x21);
static_assert(offsetof(HknpAabbQuery, m_includeFlags) == 0x22);
static_assert(offsetof(HknpAabbQuery, m_min) == 0x30);
static_assert(offsetof(HknpAabbQuery, m_max) == 0x40);

struct RagdollImpulseDesc {
    float hit_pos[3]{};       // +0x00
    float hit_dir[3]{};       // +0x0C
    float mag = 0.0f;         // +0x18
    uint8_t is_directional = 1; // +0x1C
    uint8_t pad[3]{};         // +0x1D..+0x1F
};
static_assert(sizeof(RagdollImpulseDesc) == 0x20);

struct QueriedBody {
    uint64_t handle = 0;
    std::uintptr_t body = 0;  // the game has two kinds of handle, so only the address names a body
    float pos[3]{};
    float vel[3]{};
    float ang[3]{};
    float mass = 1.0f;
    float gravity_factor = 1.0f;
    uint32_t layer = 0;
    bool has_vel = false;
    bool has_ang = false;
    bool has_grav = false;
};

struct ActorOffsets {
    bool resolved = false;
    bool valid = false;
    std::uintptr_t world_g = 0;
    std::uintptr_t vt_cn = 0;
    std::uintptr_t vt_cc = 0;
    std::uintptr_t off_am = 0;
    std::uintptr_t off_ctrl = 0;
    std::uintptr_t off_reg = 0;
    std::uintptr_t off_reg_actors = 0;
    std::uintptr_t off_reg_count = 0;
    std::uintptr_t off_ak = 0;
    std::uintptr_t off_comp = 0;
    std::uintptr_t off_tsync_comp = 0x1A0u;
    std::uintptr_t off_tsync_snap = 0;
    std::uintptr_t off_tsync_rel = 0;
    std::uintptr_t off_dead_flag = 0;
    FindActorScopeFn fn_find_scope = nullptr;
    ReleaseActorScopeFn fn_release_scope = nullptr;
    std::uintptr_t addr_char_static_table = 0;
    CharStaticLookupFn fn_char_static_lookup = nullptr;
    bsx::cutscene::Reader cutscene;  // 334, or 6324 + owner read scope from 1.0.0.3999
};

struct AntigravEntry {
    uint64_t handle = 0;
    uint64_t expire_ms = 0;
    float orig_gravity = 1.0f;
};

struct PowOrigEntry {
    std::uintptr_t state = 0;
    float orig[6]{};     // +0x34..+0x48
    float written[6]{};  // last written scaled values for heap-reuse detection
    uint32_t refreshed_gen = 0;
};

struct HierOrigEntry {
    std::uintptr_t state = 0;
    float orig_ctrl[6]{};    // +0x30, +0x34, +0x38, +0x3C, +0x40, +0x4C
    float orig_lin[4]{};     // +0x68..+0x74
    float written_ctrl[6]{};
    float written_lin[4]{};
};

struct CooldownEntry {
    uint32_t actor_key = 0;
    uint64_t last_ms = 0;
};

struct FastProjectile {
    float pos[3]{};
    float vel[3]{};
    float speed = 0.0f;
    std::uintptr_t body = 0;
    detail::FlyingBody flying{};
};

struct PendingBoneImpulse {
    uint32_t actor_key = 0;
    std::uintptr_t actor_addr = 0;
    std::string bone_name;
    bool has_world_point = false;
    float px = 0.0f;
    float py = 0.0f;
    float pz = 0.0f;
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 0.0f;
    float eff_mag = 0.0f;
    bool spinless = false;
    bool living_only = false;
    uint8_t wait_frames = 0;
    uint64_t created_ms = 0;
};

struct RuntimeState {
    SRWLOCK init_lock = SRWLOCK_INIT;

    bool physics_resolved = false;
    std::uintptr_t addr_physics_world = 0;
    std::uintptr_t addr_physics_mgr = 0;
    std::uintptr_t addr_physics_reader = 0;
    std::uintptr_t addr_floating_origin = 0;

    bool falloff_resolved = false;
    std::uintptr_t addr_dir_falloff = 0;
    std::uintptr_t addr_point_falloff = 0;
    bool orig_dir_falloff_saved = false;
    float orig_dir_falloff = 0.8f;
    bool orig_point_falloff_saved = false;
    float orig_point_falloff = 0.8f;
    std::mutex falloff_mutex;

    bool ragdoll_chain_resolved = false;
    std::uintptr_t ragdoll_sub1_off = 0x40u;
    std::uintptr_t ragdoll_sub2_off = 0xE0u;
    std::uintptr_t ragdoll_type_id_addr = 0;
    FindCompEntryFn fn_find_comp_entry = nullptr;
    CastPhysicsOwnerFn fn_cast_phys_owner = nullptr;
    RagdollCtrlApplyImpulseFn fn_ctrl_apply_impulse = nullptr;

    ActorOffsets actor_offs{};

    // Air density baseline
    std::mutex air_mutex;
    bool orig_air_density_saved = false;
    float orig_air_density = 0.0f;
    std::atomic<float> air_density{-1.0f};

    // Timed antigrav restoration tracking
    std::mutex antigrav_mutex;
    std::vector<AntigravEntry> antigrav_entries;
    std::atomic<uint32_t> antigrav_active_count{0};

    // Vortex frame dt tracking
    std::atomic<uint64_t> last_vortex_ms{0};

    // Active ragdoll motor hooks & scaling
    bool motor_hooks_attempted = false;
    bool motor_hooks_ready = false;
    bool contact_setup_ready = false;
    std::string motor_hooks_err;
    cdal::hooks::FunctionHook<RagdollStateEnterFn> hook_pow_enter;
    cdal::hooks::FunctionHook<RagdollOnContactSetupFn> hook_contact_setup;
    std::uintptr_t addr_pow_enter = 0;

    bool hier_hook_attempted = false;
    bool hier_hook_ready = false;
    std::string hier_hook_err;
    cdal::hooks::FunctionHook<RagdollStateEnterFn> hook_hier_enter;
    std::uintptr_t addr_hier_enter = 0;

    std::atomic<float> motor_tau_scale{1.0f};
    std::atomic<float> motor_damping_scale{1.0f};
    std::atomic<float> motor_max_force_scale{1.0f};
    std::atomic<float> hierarchy_gain_scale{1.0f};
    std::atomic<uint32_t> motor_params_gen{1u};

    std::mutex motor_cache_mutex;
    PowOrigEntry pow_cache[kMaxMotorCache]{};
    uint32_t pow_cache_cursor = 0;
    HierOrigEntry hier_cache[kMaxMotorCache]{};
    uint32_t hier_cache_cursor = 0;

    // Ragdoll impulse hook & mode
    bool impulse_hook_attempted = false;
    bool impulse_hook_ready = false;
    std::string impulse_hook_err;
    cdal::hooks::FunctionHook<RagdollImpulseExecuteFn> hook_impulse_execute;

    std::atomic<int32_t> impulse_mode{0};
    std::atomic<float> ragdoll_impulse_scale{1.0f};
    std::atomic<float> directional_falloff{-1.0f};
    std::atomic<float> point_falloff{-1.0f};

    // Live TtCollisionFilter layer matrix (tracks only the 6 owned layers)
    std::mutex filter_mutex;
    std::uintptr_t saved_filter_ptr = 0;
    bool orig_filter_saved = false;
    uint64_t orig_owned_masks[kOwnedFilterLayerCount]{};
    std::atomic<bool> corpse_piling{false};
    std::atomic<bool> debris_hits_ragdolls{false};
    std::atomic<bool> debris_hits_npcs{false};
    std::atomic<bool> corpses_hit_npcs{false};

    // Human bowling
    std::atomic<float> bowling_trip_threshold{0.0f};
    std::atomic<uint64_t> last_bowling_ms{0};
    std::mutex bowling_cooldown_mutex;
    CooldownEntry bowling_cooldowns[kMaxBowlingCooldowns]{};
    uint32_t bowling_cooldown_cursor = 0;

    // Deferred bone impulses waiting for a newly triggered ragdoll to leave KEYFRAMED
    std::mutex pending_bone_mutex;
    std::vector<PendingBoneImpulse> pending_bone_impulses;
    std::atomic<uint32_t> pending_bone_impulse_count{0};

    // Counters
    std::atomic<uint32_t> bodies_blasted{0};
    std::atomic<uint32_t> bowling_trips_triggered{0};
    std::atomic<uint32_t> bone_impulses_applied{0};
};

RuntimeState g_hp;

// --- POD-only SEH Memory & Game Helpers ---

bool seh_read_f32(std::uintptr_t addr, float& out) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const volatile float*>(addr);
        return std::isfinite(out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_f32(std::uintptr_t addr, float val) noexcept {
    if (!is_canon_ptr(addr) || !std::isfinite(val)) return false;
    __try {
        *reinterpret_cast<volatile float*>(addr) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_ptr(std::uintptr_t addr, std::uintptr_t& out) noexcept {
    out = 0;
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const volatile std::uintptr_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = 0;
        return false;
    }
}

bool seh_read_bytes(std::uintptr_t addr, void* dst, std::size_t n) noexcept {
    if (!is_canon_ptr(addr) || !dst || n == 0u) return false;
    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(addr), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_f32_array(std::uintptr_t addr, float* out, uint32_t n) noexcept {
    if (!is_canon_ptr(addr) || !out || n == 0u) return false;
    __try {
        const auto* src = reinterpret_cast<const float*>(addr);
        for (uint32_t i = 0; i < n; ++i) {
            const float v = src[i];
            if (!std::isfinite(v)) return false;
            out[i] = v;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_f32_array(std::uintptr_t addr, const float* vals, uint32_t n) noexcept {
    if (!is_canon_ptr(addr) || !vals || n == 0u) return false;
    __try {
        auto* dst = reinterpret_cast<float*>(addr);
        for (uint32_t i = 0; i < n; ++i) {
            if (!std::isfinite(vals[i])) return false;
            dst[i] = vals[i];
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_physics_inst_ready(std::uintptr_t inst_addr, std::uintptr_t mgr_addr,
                            std::uintptr_t& out_vt) noexcept {
    out_vt = 0;
    if (!is_canon_ptr(inst_addr) || !is_canon_ptr(mgr_addr)) return false;
    __try {
        const auto mgr = *reinterpret_cast<const std::uintptr_t*>(mgr_addr);
        if (!is_canon_ptr(mgr)) return false;
        const auto hw = *reinterpret_cast<const std::uintptr_t*>(mgr + 0x60u);
        if (!is_canon_ptr(hw)) return false;
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(inst_addr);
        if (!is_canon_ptr(vt)) return false;
        out_vt = vt;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_vt = 0;
        return false;
    }
}

// --- Two-Phase Havok AABB Collector (Read-Only in addHit) ---

inline bool is_ragdoll_layer(uint32_t layer) noexcept {
    return layer == 0x24u || layer == 0x25u || layer == 0x26u ||
           layer == 0x27u;
}

inline bool is_bowling_layer(uint32_t layer) noexcept {
    return layer == 0x09u || layer == 0x0Au || layer == 0x0Fu ||
           layer == 0x10u || layer == 0x11u ||
           layer == 0x24u || layer == 0x25u || layer == 0x26u ||
           layer == 0x27u;
}

struct CustomAabbCollector {
    const void* const* vtable = nullptr;  // +0x00
    uint8_t m_hints = 0;                  // +0x08
    uint8_t m_earlyOut = 0;               // +0x09
    uint8_t m_pad[6]{};                   // +0x0A..+0x0F

    std::uintptr_t reader_inst = 0;
    ReaderGetBodyFn fn_get_body = nullptr;
    float cx = 0.0f;
    float cy = 0.0f;
    float cz = 0.0f;
    float radius_sq = 0.0f;
    bool allow_debris = true;
    bool allow_ragdolls = true;
    bool bowling_only = false;
    QueriedBody* out_buf = nullptr;
    uint32_t cap = 0;
    uint32_t count = 0;
};
static_assert(offsetof(CustomAabbCollector, vtable) == 0x00);
static_assert(offsetof(CustomAabbCollector, m_hints) == 0x08);
static_assert(offsetof(CustomAabbCollector, m_earlyOut) == 0x09);

void __fastcall collector_reset(CustomAabbCollector* self) noexcept {
    if (self) {
        self->count = 0;
        self->m_earlyOut = 0;
    }
}

void* __fastcall collector_dtor(CustomAabbCollector* self, uint32_t) noexcept {
    return self;
}

int32_t __fastcall collector_get_num_hits(const CustomAabbCollector* self) noexcept {
    return self ? static_cast<int32_t>(self->count) : 0;
}

void __fastcall collector_add_hit(CustomAabbCollector* self, uint64_t handle, float) noexcept {
    if (!self || !self->out_buf || !self->fn_get_body) return;
    if (self->count >= self->cap) {
        self->m_earlyOut = 1u;
        return;
    }
    if (handle == 0ULL || handle == ~0ULL) return;
    const std::uintptr_t body = self->fn_get_body(self->reader_inst, handle);
    if (!is_canon_ptr(body)) return;

    const uint32_t flags = *reinterpret_cast<const uint32_t*>(body + 0x54u);
    const uint32_t flags2 = *reinterpret_cast<const uint32_t*>(body + 0x8Cu);
    if ((flags & 0x17u) != 0x2u || (flags2 & 0x1u) == 0u) return;

    const auto* pos = reinterpret_cast<const float*>(body + 0x30u);
    if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) return;
    const float dx = pos[0] - self->cx;
    const float dy = pos[1] - self->cy;
    const float dz = pos[2] - self->cz;
    if ((dx * dx + dy * dy + dz * dz) > self->radius_sq) return;

    const uint32_t cfi = *reinterpret_cast<const uint32_t*>(body + 0x90u);
    if ((cfi & 0x40000000u) != 0u) return;
    const uint32_t layer = cfi & 0x3Fu;

    if (self->bowling_only) {
        if (!is_bowling_layer(layer)) return;
    } else {
        if (layer >= 0x1Bu && layer <= 0x23u) return;
        const bool ragdoll = is_ragdoll_layer(layer);
        if (ragdoll && !self->allow_ragdolls) return;
        if (!ragdoll && !self->allow_debris) return;
    }

    QueriedBody& dst = self->out_buf[self->count++];
    dst.handle = handle;
    dst.body = body;
    dst.pos[0] = pos[0];
    dst.pos[1] = pos[1];
    dst.pos[2] = pos[2];
    dst.layer = layer;
    dst.has_vel = false;
    dst.has_ang = false;
    dst.has_grav = false;
    dst.mass = 1.0f;
    dst.gravity_factor = 1.0f;

    if (self->count >= self->cap) {
        self->m_earlyOut = 1u;
    }
}

uint8_t __fastcall collector_noop_u8(CustomAabbCollector*) noexcept { return 0u; }
void __fastcall collector_noop_void(CustomAabbCollector*) noexcept {}

const void* const kCustomAabbCollectorVtable[8] = {
    reinterpret_cast<const void*>(&collector_reset),
    reinterpret_cast<const void*>(&collector_dtor),
    reinterpret_cast<const void*>(&collector_get_num_hits),
    reinterpret_cast<const void*>(&collector_add_hit),
    reinterpret_cast<const void*>(&collector_noop_u8),
    reinterpret_cast<const void*>(&collector_noop_void),
    reinterpret_cast<const void*>(&collector_noop_void),
    reinterpret_cast<const void*>(&collector_noop_void),
};

bool seh_query_dynamic_bodies(std::uintptr_t reader_inst, std::uintptr_t mgr_addr,
                              float cx, float cy, float cz, float radius,
                              bool allow_debris, bool allow_ragdolls, bool bowling_only,
                              QueriedBody* out_buf, uint32_t cap,
                              uint32_t& out_count) noexcept {
    out_count = 0;
    std::uintptr_t rvt = 0;
    if (!out_buf || cap == 0u || !seh_physics_inst_ready(reader_inst, mgr_addr, rvt)) return false;
    __try {
        const auto fn_query = reinterpret_cast<ReaderQueryAabbFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x1B8u));
        const auto fn_get_body = reinterpret_cast<ReaderGetBodyFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x080u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_query)) ||
            !is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_body))) {
            return false;
        }

        HknpAabbQuery query{};
        query.m_filter = nullptr;
        query.m_excludeFlags = 0x00u;
        query.m_includeFlags = 0x02u;
        query.m_min[0] = cx - radius;
        query.m_min[1] = cy - radius;
        query.m_min[2] = cz - radius;
        query.m_min[3] = 0.0f;
        query.m_max[0] = cx + radius;
        query.m_max[1] = cy + radius;
        query.m_max[2] = cz + radius;
        query.m_max[3] = 0.0f;

        CustomAabbCollector collector{};
        collector.vtable = kCustomAabbCollectorVtable;
        collector.m_hints = 0u;
        collector.m_earlyOut = 0u;
        collector.reader_inst = reader_inst;
        collector.fn_get_body = fn_get_body;
        collector.cx = cx;
        collector.cy = cy;
        collector.cz = cz;
        collector.radius_sq = radius * radius;
        collector.allow_debris = allow_debris;
        collector.allow_ragdolls = allow_ragdolls;
        collector.bowling_only = bowling_only;
        collector.out_buf = out_buf;
        collector.cap = cap;
        collector.count = 0u;

        fn_query(reader_inst, &query, &collector);
        out_count = collector.count;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0;
        return false;
    }
}

void seh_read_body_kinematics(std::uintptr_t reader_inst, std::uintptr_t mgr_addr,
                              QueriedBody* bodies, uint32_t count,
                              bool want_vel, bool want_ang, bool want_mass,
                              bool want_grav = false) noexcept {
    std::uintptr_t rvt = 0;
    if (!bodies || count == 0u || !seh_physics_inst_ready(reader_inst, mgr_addr, rvt)) return;
    __try {
        const auto fn_vel = want_vel
            ? reinterpret_cast<ReaderGetBodyLinVelFn>(*reinterpret_cast<const std::uintptr_t*>(rvt + 0x0A0u))
            : nullptr;
        const auto fn_ang = want_ang
            ? reinterpret_cast<ReaderGetBodyAngVelFn>(*reinterpret_cast<const std::uintptr_t*>(rvt + 0x0A8u))
            : nullptr;
        const auto fn_mass = want_mass
            ? reinterpret_cast<ReaderGetBodyMassFn>(*reinterpret_cast<const std::uintptr_t*>(rvt + 0x0C8u))
            : nullptr;
        const auto fn_get_body = want_grav
            ? reinterpret_cast<ReaderGetBodyFn>(*reinterpret_cast<const std::uintptr_t*>(rvt + 0x080u))
            : nullptr;
        const auto fn_get_motion = want_grav
            ? reinterpret_cast<ReaderGetMotionFn>(*reinterpret_cast<const std::uintptr_t*>(rvt + 0x100u))
            : nullptr;

        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t h = bodies[i].handle;
            if (h == 0ULL || h == ~0ULL) continue;
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_vel))) {
                alignas(16) float v4[4]{};
                fn_vel(reader_inst, v4, h);
                if (std::isfinite(v4[0]) && std::isfinite(v4[1]) && std::isfinite(v4[2])) {
                    bodies[i].vel[0] = v4[0];
                    bodies[i].vel[1] = v4[1];
                    bodies[i].vel[2] = v4[2];
                    bodies[i].has_vel = true;
                }
            }
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_ang))) {
                alignas(16) float a4[4]{};
                fn_ang(reader_inst, h, a4);
                if (std::isfinite(a4[0]) && std::isfinite(a4[1]) && std::isfinite(a4[2])) {
                    bodies[i].ang[0] = a4[0];
                    bodies[i].ang[1] = a4[1];
                    bodies[i].ang[2] = a4[2];
                    bodies[i].has_ang = true;
                }
            }
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_mass))) {
                const float m = fn_mass(reader_inst, h);
                if (std::isfinite(m) && m > 0.0f && m < 100000.0f) {
                    bodies[i].mass = m;
                }
            }
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_body)) &&
                is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_motion))) {
                const std::uintptr_t body = fn_get_body(reader_inst, h);
                if (is_canon_ptr(body)) {
                    const uint32_t bflags = *reinterpret_cast<const uint32_t*>(body + 0x54u);
                    if ((bflags & 1u) == 0u) {
                        const uint32_t motion_id = *reinterpret_cast<const uint32_t*>(body + 0x80u);
                        if (motion_id < 0x100000u) {
                            const std::uintptr_t motion = fn_get_motion(reader_inst, motion_id);
                            if (is_canon_ptr(motion)) {
                                const uint16_t gf_h = *reinterpret_cast<const uint16_t*>(motion + 0x78u);
                                const float gf = hk_half16_to_f32(gf_h);
                                if (std::isfinite(gf) && gf >= -10.0f && gf <= 20.0f) {
                                    bodies[i].gravity_factor = gf;
                                    bodies[i].has_grav = true;
                                }
                            }
                        }
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool seh_apply_blast_write_phase(std::uintptr_t writer_inst, std::uintptr_t mgr_addr,
                                 const QueriedBody* bodies, uint32_t count,
                                 float cx, float cy, float cz, float radius,
                                 float strength, float upward, float max_vel,
                                 uint32_t& out_applied) noexcept {
    out_applied = 0;
    std::uintptr_t wvt = 0;
    if (!bodies || count == 0u || !seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) return false;
    __try {
        const auto fn_act = reinterpret_cast<WriterActivateAabbFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2B8u));
        const auto fn_imp = reinterpret_cast<WriterApplyLinImpulseFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x0C0u));
        const auto fn_vel = reinterpret_cast<WriterSetBodyVecRawFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2C8u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_imp)) &&
            !is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_vel))) {
            return false;
        }

        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_act))) {
            alignas(16) float aabb[8] = {
                cx - radius, cy - radius, cz - radius, 0.0f,
                cx + radius, cy + radius, cz + radius, 0.0f,
            };
            fn_act(writer_inst, aabb, ~0ULL);
        }

        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t h = bodies[i].handle;
            if (h == 0ULL || h == ~0ULL) continue;

            float dx = bodies[i].pos[0] - cx;
            float dy = bodies[i].pos[1] - cy;
            float dz = bodies[i].pos[2] - cz;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            float nx = 0.0f, ny = 1.0f, nz = 0.0f;
            if (dist > 0.05f) {
                const float inv_d = 1.0f / dist;
                nx = dx * inv_d;
                ny = dy * inv_d;
                nz = dz * inv_d;
            }
            const float t = std::clamp(dist / radius, 0.0f, 1.0f);
            const float falloff = 1.0f - 0.65f * t;

            const float dvx = nx * strength * falloff;
            const float dvy = ny * strength * falloff + upward * falloff;
            const float dvz = nz * strength * falloff;

            const float cvx = bodies[i].has_vel ? bodies[i].vel[0] : 0.0f;
            const float cvy = bodies[i].has_vel ? bodies[i].vel[1] : 0.0f;
            const float cvz = bodies[i].has_vel ? bodies[i].vel[2] : 0.0f;

            float nvx = cvx + dvx;
            float nvy = cvy + dvy;
            float nvz = cvz + dvz;
            const float spd = std::sqrt(nvx * nvx + nvy * nvy + nvz * nvz);
            if (!std::isfinite(spd)) continue;
            if (spd > max_vel && spd > 1e-4f) {
                const float s = max_vel / spd;
                nvx *= s;
                nvy *= s;
                nvz *= s;
            }

            // max_vel limits this blast. Keep the body's own speed limit intact.
            if (bodies[i].mass > 0.05f && is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_imp))) {
                const float eff_mass = std::clamp(bodies[i].mass, 0.2f, 500.0f);
                alignas(16) float imp4[4] = {
                    (nvx - cvx) * eff_mass,
                    (nvy - cvy) * eff_mass,
                    (nvz - cvz) * eff_mass,
                    0.0f,
                };
                if (std::isfinite(imp4[0]) && std::isfinite(imp4[1]) && std::isfinite(imp4[2])) {
                    fn_imp(writer_inst, h, imp4, 0u);
                    ++out_applied;
                }
            } else if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_vel))) {
                alignas(16) float vel4[4] = {nvx, nvy, nvz, 0.0f};
                fn_vel(writer_inst, h, vel4, 0u);
                ++out_applied;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_apply_vortex_write_phase(std::uintptr_t writer_inst, std::uintptr_t mgr_addr,
                                  const QueriedBody* bodies, uint32_t count,
                                  float cx, float cy, float cz, float radius,
                                  float pull, float swirl, float lift, float max_vel,
                                  float dt, uint32_t& out_applied) noexcept {
    out_applied = 0;
    std::uintptr_t wvt = 0;
    if (!bodies || count == 0u || !seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) return false;
    __try {
        const auto fn_act = reinterpret_cast<WriterActivateAabbFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2B8u));
        const auto fn_vel = reinterpret_cast<WriterSetBodyVecRawFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2C8u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_vel))) return false;

        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_act))) {
            alignas(16) float aabb[8] = {
                cx - radius, cy - radius, cz - radius, 0.0f,
                cx + radius, cy + radius, cz + radius, 0.0f,
            };
            fn_act(writer_inst, aabb, ~0ULL);
        }

        const float blend = std::clamp(dt * 4.5f, 0.05f, 0.45f);
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t h = bodies[i].handle;
            if (h == 0ULL || h == ~0ULL) continue;

            const float tx = cx - bodies[i].pos[0];
            const float ty = cy - bodies[i].pos[1];
            const float tz = cz - bodies[i].pos[2];
            const float dist = std::sqrt(tx * tx + ty * ty + tz * tz);
            const float hd = std::sqrt(tx * tx + tz * tz);
            float rx = 0.0f, rz = 0.0f;
            if (hd > 0.1f) {
                rx = tx / hd;
                rz = tz / hd;
            }
            const float sx = -rz;
            const float sz = rx;
            const float f = 1.0f - 0.5f * std::clamp(dist / radius, 0.0f, 1.0f);

            const float target_vx = (rx * pull + sx * swirl) * f;
            const float target_vy = (lift + std::clamp(ty, -2.0f, 2.0f) * 0.35f * std::fabs(pull)) * f;
            const float target_vz = (rz * pull + sz * swirl) * f;

            const float cvx = bodies[i].has_vel ? bodies[i].vel[0] : 0.0f;
            const float cvy = bodies[i].has_vel ? bodies[i].vel[1] : 0.0f;
            const float cvz = bodies[i].has_vel ? bodies[i].vel[2] : 0.0f;

            float nvx = cvx + (target_vx - cvx) * blend;
            float nvy = cvy + (target_vy - cvy) * blend;
            float nvz = cvz + (target_vz - cvz) * blend;
            const float spd = std::sqrt(nvx * nvx + nvy * nvy + nvz * nvz);
            if (!std::isfinite(spd)) continue;
            if (spd > max_vel && spd > 1e-4f) {
                const float s = max_vel / spd;
                nvx *= s;
                nvy *= s;
                nvz *= s;
            }

            alignas(16) float vel4[4] = {nvx, nvy, nvz, 0.0f};
            fn_vel(writer_inst, h, vel4, 0u);
            ++out_applied;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_apply_antigrav_write_phase(std::uintptr_t writer_inst, std::uintptr_t mgr_addr,
                                    const QueriedBody* bodies, uint32_t count,
                                    float cx, float cy, float cz, float radius,
                                    float lift_vel, float spin_vel,
                                    uint32_t& out_applied) noexcept {
    out_applied = 0;
    std::uintptr_t wvt = 0;
    if (!bodies || count == 0u || !seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) return false;
    __try {
        const auto fn_act = reinterpret_cast<WriterActivateAabbFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2B8u));
        const auto fn_grav = reinterpret_cast<WriterSetBodyFloatFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x110u));
        const auto fn_vel = reinterpret_cast<WriterSetBodyVecRawFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2C8u));
        const auto fn_ang = reinterpret_cast<WriterSetBodyVecRawFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2D0u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_grav))) return false;

        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_act))) {
            alignas(16) float aabb[8] = {
                cx - radius, cy - radius, cz - radius, 0.0f,
                cx + radius, cy + radius, cz + radius, 0.0f,
            };
            fn_act(writer_inst, aabb, ~0ULL);
        }

        const bool apply_spin = (std::fabs(spin_vel) > 1e-4f) &&
                                is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_ang));
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t h = bodies[i].handle;
            if (h == 0ULL || h == ~0ULL) continue;

            fn_grav(writer_inst, h, 0.0f, 0u);

            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_vel))) {
                const float cvx = bodies[i].has_vel ? bodies[i].vel[0] : 0.0f;
                const float cvy = bodies[i].has_vel ? bodies[i].vel[1] : 0.0f;
                const float cvz = bodies[i].has_vel ? bodies[i].vel[2] : 0.0f;
                float nvx = cvx * 0.85f;
                float nvy = (std::max)(cvy, 0.0f) + lift_vel;
                float nvz = cvz * 0.85f;
                const float spd = std::sqrt(nvx * nvx + nvy * nvy + nvz * nvz);
                if (std::isfinite(spd)) {
                    if (spd > 120.0f && spd > 1e-4f) {
                        const float s = 120.0f / spd;
                        nvx *= s;
                        nvy *= s;
                        nvz *= s;
                    }
                    alignas(16) float vel4[4] = {nvx, nvy, nvz, 0.0f};
                    fn_vel(writer_inst, h, vel4, 0u);
                }
            }

            if (apply_spin) {
                // Deterministic gentle tumble axis derived from handle bits.
                const uint32_t seed = static_cast<uint32_t>(h ^ (h >> 24));
                const float a = static_cast<float>(seed & 0xFFu) * (6.2831853f / 256.0f);
                const float ax = std::cos(a) * 0.8f;
                const float ay = 0.6f;
                const float az = std::sin(a) * 0.8f;
                const float alen = std::sqrt(ax * ax + ay * ay + az * az);
                const float cax = bodies[i].has_ang ? bodies[i].ang[0] : 0.0f;
                const float cay = bodies[i].has_ang ? bodies[i].ang[1] : 0.0f;
                const float caz = bodies[i].has_ang ? bodies[i].ang[2] : 0.0f;
                float nax = cax + (ax / alen) * spin_vel;
                float nay = cay + (ay / alen) * spin_vel;
                float naz = caz + (az / alen) * spin_vel;
                const float aspd = std::sqrt(nax * nax + nay * nay + naz * naz);
                if (std::isfinite(aspd)) {
                    if (aspd > 30.0f && aspd > 1e-4f) {
                        const float s = 30.0f / aspd;
                        nax *= s;
                        nay *= s;
                        naz *= s;
                    }
                    alignas(16) float ang4[4] = {nax, nay, naz, 0.0f};
                    fn_ang(writer_inst, h, ang4, 0u);
                }
            }
            ++out_applied;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seh_restore_antigrav_handles(std::uintptr_t reader_inst, std::uintptr_t writer_inst,
                                  std::uintptr_t mgr_addr,
                                  const AntigravEntry* entries, uint32_t count) noexcept {
    if (!entries || count == 0u) return;
    std::uintptr_t rvt = 0, wvt = 0;
    if (!seh_physics_inst_ready(reader_inst, mgr_addr, rvt) ||
        !seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) {
        return;
    }
    __try {
        const auto fn_valid = reinterpret_cast<ReaderIsBodyValidFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x070u));
        const auto fn_grav = reinterpret_cast<WriterSetBodyFloatFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x110u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_valid)) ||
            !is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_grav))) {
            return;
        }

        // Phase 1: check validity on Reader before invoking Writer.
        AntigravEntry valid_entries[64]{};
        uint32_t valid_n = 0;
        uint32_t offset = 0;
        while (offset < count) {
            valid_n = 0;
            const uint32_t batch = (std::min)(count - offset, 64u);
            for (uint32_t i = 0; i < batch; ++i) {
                const uint64_t h = entries[offset + i].handle;
                if (h != 0ULL && h != ~0ULL && fn_valid(reader_inst, h) != 0u) {
                    valid_entries[valid_n++] = entries[offset + i];
                }
            }
            // Phase 2: restore captured per-body gravity factor on Writer.
            for (uint32_t i = 0; i < valid_n; ++i) {
                const float g = std::isfinite(valid_entries[i].orig_gravity)
                    ? std::clamp(valid_entries[i].orig_gravity, -5.0f, 10.0f) : 1.0f;
                fn_grav(writer_inst, valid_entries[i].handle, g, 0u);
            }
            offset += batch;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool seh_get_air_density(std::uintptr_t reader_inst, std::uintptr_t mgr_addr,
                         float& out_density) noexcept {
    out_density = 0.0f;
    std::uintptr_t rvt = 0;
    if (!seh_physics_inst_ready(reader_inst, mgr_addr, rvt)) return false;
    __try {
        const auto fn = reinterpret_cast<ReaderGetAirDensityFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x010u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn))) return false;
        const float d = fn(reader_inst);
        if (!std::isfinite(d)) return false;
        out_density = d;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_set_air_density(std::uintptr_t writer_inst, std::uintptr_t mgr_addr,
                         float density) noexcept {
    if (!std::isfinite(density)) return false;
    std::uintptr_t wvt = 0;
    if (!seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) return false;
    __try {
        const auto fn = reinterpret_cast<WriterSetAirDensityFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x010u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn))) return false;
        fn(writer_inst, density);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_get_collision_filter(std::uintptr_t reader_inst, std::uintptr_t mgr_addr,
                              std::uintptr_t& out_filter) noexcept {
    out_filter = 0;
    std::uintptr_t rvt = 0;
    if (!seh_physics_inst_ready(reader_inst, mgr_addr, rvt)) return false;
    __try {
        const auto fn = reinterpret_cast<ReaderGetCollisionFilterFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x018u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn))) return false;
        const auto filter = fn(reader_inst);
        if (!is_canon_ptr(filter)) return false;
        out_filter = filter;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_filter = 0;
        return false;
    }
}

bool seh_read_owned_filter_masks(std::uintptr_t filter_ptr,
                                 uint64_t (&out_masks)[kOwnedFilterLayerCount]) noexcept {
    if (!is_canon_ptr(filter_ptr)) return false;
    __try {
        // hknpGroupCollisionFilterBase<6,5,5,16> stores the 64-layer bitmask table at +0x28.
        const auto* base = reinterpret_cast<const volatile uint64_t*>(filter_ptr + 0x28u);
        for (uint32_t i = 0; i < kOwnedFilterLayerCount; ++i) {
            out_masks[i] = base[kOwnedFilterLayers[i]];
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_patch_owned_filter_bits(std::uintptr_t filter_ptr,
                                 const uint64_t (&or_bits)[kOwnedFilterLayerCount],
                                 const uint64_t (&clear_bits)[kOwnedFilterLayerCount]) noexcept {
    if (!is_canon_ptr(filter_ptr)) return false;
    __try {
        // hknpGroupCollisionFilterBase<6,5,5,16> stores the 64-layer bitmask table at +0x28.
        auto* base = reinterpret_cast<volatile LONG64*>(filter_ptr + 0x28u);
        for (uint32_t i = 0; i < kOwnedFilterLayerCount; ++i) {
            const uint32_t layer = kOwnedFilterLayers[i];
            if (or_bits[i] != 0ULL) {
                InterlockedOr64(&base[layer], static_cast<LONG64>(or_bits[i]));
            }
            if (clear_bits[i] != 0ULL) {
                InterlockedAnd64(&base[layer], static_cast<LONG64>(~clear_bits[i]));
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seh_activate_aabb_around(std::uintptr_t writer_inst, std::uintptr_t mgr_addr,
                              float cx, float cy, float cz, float radius) noexcept {
    std::uintptr_t wvt = 0;
    if (!seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) return;
    __try {
        const auto fn_act = reinterpret_cast<WriterActivateAabbFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2B8u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_act))) return;
        alignas(16) float aabb[8] = {
            cx - radius, cy - radius, cz - radius, 0.0f,
            cx + radius, cy + radius, cz + radius, 0.0f,
        };
        fn_act(writer_inst, aabb, ~0ULL);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool seh_read_floating_origin(std::uintptr_t origin_addr,
                              float& ox, float& oy, float& oz) noexcept {
    ox = oy = oz = 0.0f;
    if (!is_canon_ptr(origin_addr) || (origin_addr & 0xFULL) != 0ULL) return false;
    __try {
        const auto* f = reinterpret_cast<const volatile float*>(origin_addr);
        const float x = f[0];
        const float y = f[1];
        const float z = f[2];
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
            std::fabs(x) > 1.0e7f || std::fabs(y) > 1.0e7f || std::fabs(z) > 1.0e7f) {
            return false;
        }
        ox = x;
        oy = y;
        oz = z;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ox = oy = oz = 0.0f;
        return false;
    }
}

std::uintptr_t derive_floating_origin_from_run_query(std::uintptr_t fn_addr) noexcept {
    if (!is_canon_ptr(fn_addr)) return 0;
    constexpr std::size_t kScanBytes = 0x180u;
    uint8_t buf[kScanBytes]{};
    const auto orig = cdal::hooks::read_original(fn_addr, kScanBytes, nullptr, nullptr);
    if (orig.size() >= kScanBytes) {
        std::memcpy(buf, orig.data(), kScanBytes);
    } else if (!seh_read_bytes(fn_addr, buf, kScanBytes)) {
        return 0;
    }

    // PhysicsQuery::RunQueryFromDescriptor subtracts the 16-byte aligned float4 PhysicsWorld
    // floating origin twice in succession via AVX vsubps xmm*, xmm*, [rip + disp32]
    // (C5 <vex2> 5C <modrm> <disp32> where (modrm & 0xC7) == 0x05).
    std::uintptr_t seen[8]{};
    std::size_t seen_count = 0;
    for (std::size_t i = 0; i + 8u <= kScanBytes; ++i) {
        if (buf[i] == 0xC5u && buf[i + 2u] == 0x5Cu && (buf[i + 3u] & 0xC7u) == 0x05u) {
            int32_t disp = 0;
            std::memcpy(&disp, buf + i + 4u, sizeof(disp));
            const auto target = static_cast<std::uintptr_t>(
                static_cast<intptr_t>(fn_addr + i + 8u) + static_cast<intptr_t>(disp));
            if (!is_canon_ptr(target) || (target & 0xFULL) != 0ULL) continue;
            for (std::size_t j = 0; j < seen_count; ++j) {
                if (seen[j] == target) return target;
            }
            if (seen_count < 8u) seen[seen_count++] = target;
        }
    }
    return 0;
}

std::uintptr_t follow_rel32_call(std::uintptr_t site_addr) noexcept {
    if (!is_canon_ptr(site_addr)) return 0;
    uint8_t ins[5]{};
    const auto orig = cdal::hooks::read_original(site_addr, sizeof(ins), nullptr, nullptr);
    if (orig.size() >= sizeof(ins)) {
        std::memcpy(ins, orig.data(), sizeof(ins));
    } else if (!seh_read_bytes(site_addr, ins, sizeof(ins))) {
        return 0;
    }
    if (ins[0] != 0xE8u) return 0;
    int32_t rel = 0;
    std::memcpy(&rel, ins + 1u, sizeof(rel));
    const auto target = static_cast<std::uintptr_t>(
        static_cast<intptr_t>(site_addr + 5u) + static_cast<intptr_t>(rel));
    return is_canon_ptr(target) ? target : 0;
}

// --- Address Resolution Helpers ---

void resolve_physics_addrs_locked() noexcept {
    if (g_hp.physics_resolved) return;
    g_hp.physics_resolved = true;
    if (cdal_build_supports(cdal::ids::PhysicsWorld::Instance, 0)) {
        g_hp.addr_physics_world = cdal_address(cdal::ids::PhysicsWorld::Instance);
    }
    if (cdal_build_supports(cdal::ids::PhysicsWorld::Manager, 0)) {
        g_hp.addr_physics_mgr = cdal_address(cdal::ids::PhysicsWorld::Manager);
    }
    if (cdal_build_supports(cdal::ids::PhysicsWorld::ReaderInstance, 0)) {
        g_hp.addr_physics_reader = cdal_address(cdal::ids::PhysicsWorld::ReaderInstance);
    }
    std::uintptr_t run_query_fn = 0;
    if (cdal_build_supports(cdal::ids::PhysicsQuery::RunQueryFromDescriptor, 0)) {
        run_query_fn = cdal_address(cdal::ids::PhysicsQuery::RunQueryFromDescriptor);
    } else if (cdal_build_supports(cdal::ids::PhysicsQuery::CollectHitsByMode_RunQueryCall, 0)) {
        run_query_fn = follow_rel32_call(
            cdal_address(cdal::ids::PhysicsQuery::CollectHitsByMode_RunQueryCall));
    }
    if (run_query_fn) {
        g_hp.addr_floating_origin = derive_floating_origin_from_run_query(run_query_fn);
    }
}

bool world_to_havok(float wx, float wy, float wz,
                    float& hx, float& hy, float& hz,
                    std::string& error) noexcept {
    if (!g_hp.addr_floating_origin) {
        error = "PhysicsWorld floating origin unavailable on this build";
        return false;
    }
    float ox = 0.0f, oy = 0.0f, oz = 0.0f;
    if (!seh_read_floating_origin(g_hp.addr_floating_origin, ox, oy, oz)) {
        error = "failed reading PhysicsWorld floating origin";
        return false;
    }
    hx = wx - ox;
    hy = wy - oy;
    hz = wz - oz;
    if (!std::isfinite(hx) || !std::isfinite(hy) || !std::isfinite(hz)) {
        error = "non-finite Havok local coordinates";
        return false;
    }
    return true;
}

bool ensure_physics_ready(std::string& error) {
    {
        SrwExclusiveGuard lk(g_hp.init_lock);
        resolve_physics_addrs_locked();
    }
    if (!g_hp.addr_physics_world || !g_hp.addr_physics_mgr || !g_hp.addr_physics_reader) {
        error = "PhysicsWorld Writer/Reader CDAL IDs unavailable on this build";
        return false;
    }
    std::uintptr_t vt = 0;
    if (!seh_physics_inst_ready(g_hp.addr_physics_reader, g_hp.addr_physics_mgr, vt) ||
        !seh_physics_inst_ready(g_hp.addr_physics_world, g_hp.addr_physics_mgr, vt)) {
        error = "Havok physics world is not active yet";
        return false;
    }
    return true;
}

void resolve_falloff_addrs_locked() noexcept {
    if (g_hp.falloff_resolved) return;
    g_hp.falloff_resolved = true;
    if (cdal_build_supports(cdal::ids::Ragdoll::DirectionalImpulseFalloff, 0)) {
        g_hp.addr_dir_falloff = cdal_address(cdal::ids::Ragdoll::DirectionalImpulseFalloff);
    }
    if (cdal_build_supports(cdal::ids::Ragdoll::PointImpulseFalloff, 0)) {
        g_hp.addr_point_falloff = cdal_address(cdal::ids::Ragdoll::PointImpulseFalloff);
    }
}

void resolve_actor_offsets_locked() noexcept {
    if (g_hp.actor_offs.resolved) return;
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

        uint64_t reg = 0, ra = 0, rc = 0, tc = 0, ts = 0, tr = 0, df = 0;
        if (cdal_build_supports(cdal::ids::ClientActorManager::ActorRegistry, 0) &&
            cdal_value(cdal::ids::ClientActorManager::ActorRegistry, &reg) == CDAL_OK) {
            o.off_reg = static_cast<std::uintptr_t>(reg);
        }
        if (cdal_build_supports(cdal::ids::ClientActorRegistry::Actors, 0) &&
            cdal_value(cdal::ids::ClientActorRegistry::Actors, &ra) == CDAL_OK) {
            o.off_reg_actors = static_cast<std::uintptr_t>(ra);
        }
        if (cdal_build_supports(cdal::ids::ClientActorRegistry::ActorCount, 0) &&
            cdal_value(cdal::ids::ClientActorRegistry::ActorCount, &rc) == CDAL_OK) {
            o.off_reg_count = static_cast<std::uintptr_t>(rc);
        }
        if (cdal_build_supports(cdal::ids::ActorComponents::TransformSync, 0) &&
            cdal_value(cdal::ids::ActorComponents::TransformSync, &tc) == CDAL_OK) {
            o.off_tsync_comp = static_cast<std::uintptr_t>(tc);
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
        if (cdal_build_supports(cdal::ids::ClientActorManager::FindActorScope, 0)) {
            o.fn_find_scope = reinterpret_cast<FindActorScopeFn>(
                cdal_address(cdal::ids::ClientActorManager::FindActorScope));
        }
        if (cdal_build_supports(cdal::ids::ClientActorScope::Release, 0)) {
            o.fn_release_scope = reinterpret_cast<ReleaseActorScopeFn>(
                cdal_address(cdal::ids::ClientActorScope::Release));
        }
        if (cdal_build_supports(cdal::ids::CharacterStaticStatus::Table, 0)) {
            o.addr_char_static_table = cdal_address(cdal::ids::CharacterStaticStatus::Table);
        }
        if (cdal_build_supports(cdal::ids::CharacterStaticStatus::Lookup, 0)) {
            o.fn_char_static_lookup = reinterpret_cast<CharStaticLookupFn>(
                cdal_address(cdal::ids::CharacterStaticStatus::Lookup));
        }
        o.cutscene = bsx::cutscene::resolve();
        o.valid = (o.world_g && o.vt_cn && o.vt_cc && o.off_am && o.off_ctrl && o.off_ak && o.off_comp);
    }
    g_hp.actor_offs = o;
}

bool is_readable_code_range(std::uintptr_t addr, std::size_t len) noexcept {
    if (!is_canon_ptr(addr) || len == 0u) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<const void*>(addr), &mbi, sizeof(mbi)) == 0u) return false;
    if (mbi.State != MEM_COMMIT) return false;
    const DWORD prot = mbi.Protect & 0xFFu;
    if (prot == PAGE_NOACCESS || (mbi.Protect & PAGE_GUARD) != 0u) return false;
    const auto base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
    const auto end = base + mbi.RegionSize;
    return addr >= base && (addr + len) <= end;
}

void resolve_ragdoll_chain_locked() noexcept {
    if (g_hp.ragdoll_chain_resolved) return;
    g_hp.ragdoll_chain_resolved = true;

    if (cdal_build_supports(cdal::ids::RagdollController::ApplyImpulse, 0)) {
        g_hp.fn_ctrl_apply_impulse = reinterpret_cast<RagdollCtrlApplyImpulseFn>(
            cdal_address(cdal::ids::RagdollController::ApplyImpulse));
    }

    if (!cdal_build_supports(cdal::ids::ClientFrameEventSetRagdollPreset::Slot1_ApplyCallStub, 0)) {
        return;
    }
    const auto stub_addr = cdal_address(cdal::ids::ClientFrameEventSetRagdollPreset::Slot1_ApplyCallStub);
    if (!stub_addr) return;

    std::uintptr_t body_addr = stub_addr;
    const auto stub_bytes = cdal::hooks::read_original(stub_addr, 8);
    if (stub_bytes.size() >= 5 && stub_bytes[0] == 0xE9) {
        int32_t rel = 0;
        std::memcpy(&rel, &stub_bytes[1], 4);
        const auto target = stub_addr + 5 + static_cast<std::intptr_t>(rel);
        if (is_canon_ptr(target)) body_addr = target;
    }

    if (cdal_build_supports(cdal::ids::pa::ClientFrameEventSetRagdollPreset::Slot1, 0)) {
        const auto slot1 = cdal_address(cdal::ids::pa::ClientFrameEventSetRagdollPreset::Slot1);
        if (slot1) {
            const auto bytes = cdal::hooks::read_original(slot1, 0x620);
            if (bytes.size() >= 0x580) {
                for (std::size_t i = 0x480; i + 5 <= bytes.size(); ++i) {
                    if (bytes[i] != 0xE8) continue;
                    int32_t rel = 0;
                    std::memcpy(&rel, &bytes[i + 1], 4);
                    if (slot1 + i + 5 + static_cast<std::intptr_t>(rel) == stub_addr) {
                        const std::size_t ws = (i > 48) ? (i - 48) : 0;
                        for (std::size_t j = ws; j + 7 <= i; ++j) {
                            if ((bytes[j] == 0x48 || bytes[j] == 0x49) &&
                                bytes[j + 1] == 0x8B &&
                                (bytes[j + 2] & 0xC0u) == 0x80u &&
                                (bytes[j + 2] & 0x38u) == 0x08u) {
                                uint32_t d = 0;
                                std::memcpy(&d, &bytes[j + 3], 4);
                                if (d >= 0x80u && d < 0x400u) g_hp.ragdoll_sub2_off = d;
                            }
                        }
                        break;
                    }
                }
            }
        }
    }

    // Match the call inside body_addr to the ragdoll component-lookup helper, skipping false
    // 0xE8 displacement bytes (such as `mov qword ptr [r11 - 0x18], 0x105` and `[rcx + 0x1E8]`).
    const auto b_stub = cdal::hooks::read_original(body_addr, 0x80);
    auto try_parse_helper = [&](std::uintptr_t cand) -> bool {
        if (!is_readable_code_range(cand, 0xD0)) return false;
        const auto bh = cdal::hooks::read_original(cand, 0xD0);
        if (bh.size() < 0x40) return false;
        std::uintptr_t tid = 0;
        std::vector<std::uintptr_t> helper_calls;
        for (std::size_t j = 0; j + 7 <= bh.size(); ++j) {
            if (tid == 0u && bh[j] == 0x83 && bh[j + 1] == 0x3D && bh[j + 6] == 0x00) {
                int32_t disp = 0;
                std::memcpy(&disp, &bh[j + 2], 4);
                const auto addr = cand + j + 7 + static_cast<std::intptr_t>(disp);
                if (is_canon_ptr(addr)) tid = addr;
            }
            // Require `call rel32; test rax, rax` (E8 ?? ?? ?? ?? 48 85 C0) to skip 0x1E8 disp bytes.
            if (bh[j] == 0xE8 && j + 8 <= bh.size() &&
                bh[j + 5] == 0x48 && bh[j + 6] == 0x85 && bh[j + 7] == 0xC0) {
                int32_t rel = 0;
                std::memcpy(&rel, &bh[j + 1], 4);
                const auto target = cand + j + 5 + static_cast<std::intptr_t>(rel);
                if (is_canon_ptr(target)) helper_calls.push_back(target);
            }
        }
        if (tid != 0u && helper_calls.size() >= 2u) {
            g_hp.ragdoll_type_id_addr = tid;
            g_hp.fn_find_comp_entry = reinterpret_cast<FindCompEntryFn>(helper_calls[0]);
            g_hp.fn_cast_phys_owner = reinterpret_cast<CastPhysicsOwnerFn>(helper_calls[1]);
            return true;
        }
        return false;
    };

    // Pass 1: exact `mov r8, r9; call rel32` (4D 89 C8 E8).
    for (std::size_t i = 3; i + 5 <= b_stub.size(); ++i) {
        if (b_stub[i - 3] == 0x4D && b_stub[i - 2] == 0x89 &&
            b_stub[i - 1] == 0xC8 && b_stub[i] == 0xE8) {
            int32_t rel = 0;
            std::memcpy(&rel, &b_stub[i + 1], 4);
            const auto cand = body_addr + i + 5 + static_cast<std::intptr_t>(rel);
            if (try_parse_helper(cand)) return;
        }
    }
    // Pass 2: fallback over all 0xE8 candidates within module range whose target validates.
    for (std::size_t i = 0; i + 5 <= b_stub.size(); ++i) {
        if (b_stub[i] != 0xE8) continue;
        int32_t rel = 0;
        std::memcpy(&rel, &b_stub[i + 1], 4);
        if (rel < -0x18000000 || rel > 0x18000000) continue;
        const auto cand = body_addr + i + 5 + static_cast<std::intptr_t>(rel);
        if (try_parse_helper(cand)) return;
    }
}

// --- Active Ragdoll Motor & Hierarchy Hooks (IDs 6250, 6251, 6252) ---

bool floats_match(const float* a, const float* b, uint32_t n) noexcept {
    for (uint32_t i = 0; i < n; ++i) {
        if (std::fabs(a[i] - b[i]) > 1e-3f) return false;
    }
    return true;
}

bool seh_verify_state_vtable_enter(std::uintptr_t state, std::uintptr_t expected_enter) noexcept {
    if (!is_canon_aligned8(state) || !is_canon_ptr(expected_enter)) return false;
    __try {
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(state);
        if (!is_canon_aligned8(vt)) return false;
        const auto enter_slot = *reinterpret_cast<const std::uintptr_t*>(vt + 0x20u);
        return enter_slot == expected_enter;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void compute_pow_scaled(const float (&orig)[6], float tau_scale, float damp_scale,
                        float force_scale, bool is_default, float (&out_scaled)[6]) noexcept {
    if (is_default) {
        std::memcpy(out_scaled, orig, sizeof(orig));
    } else {
        // +0x34 MaxForceLower, +0x38 MaxForceUpper, +0x3C TauUpper,
        // +0x40 TauLower, +0x44 DampingUpper, +0x48 DampingLower
        out_scaled[0] = std::clamp(orig[0] * force_scale, 0.0f, 1e6f);
        out_scaled[1] = std::clamp(orig[1] * force_scale, 0.0f, 1e6f);
        out_scaled[2] = std::clamp(orig[2] * tau_scale, 0.0f, 1.0f);
        out_scaled[3] = std::clamp(orig[3] * tau_scale, 0.0f, 1.0f);
        out_scaled[4] = std::clamp(orig[4] * damp_scale, 0.0f, 2.0f);
        out_scaled[5] = std::clamp(orig[5] * damp_scale, 0.0f, 2.0f);
    }
}

bool apply_pow_motor_scales(std::uintptr_t state, float tau_scale, float damp_scale,
                            float force_scale, float (&out_scaled)[6],
                            bool* out_needs_motor_refresh = nullptr) noexcept {
    if (out_needs_motor_refresh) *out_needs_motor_refresh = false;
    float live[6]{};
    if (!seh_read_f32_array(state + 0x34u, live, 6u)) return false;
    for (float v : live) {
        if (v < 0.0f || v > 1e7f) return false;
    }

    const bool is_default = (std::fabs(tau_scale - 1.0f) <= 1e-4f) &&
                            (std::fabs(damp_scale - 1.0f) <= 1e-4f) &&
                            (std::fabs(force_scale - 1.0f) <= 1e-4f);
    const uint32_t cur_gen = g_hp.motor_params_gen.load(std::memory_order_acquire);

    float orig[6]{};
    bool should_write = false;
    {
        std::lock_guard<std::mutex> lk(g_hp.motor_cache_mutex);
        PowOrigEntry* slot = nullptr;
        for (auto& e : g_hp.pow_cache) {
            if (e.state == state) {
                slot = &e;
                break;
            }
        }
        const bool was_modified = (slot != nullptr) && floats_match(live, slot->written, 6u);
        if (is_default && !was_modified) {
            std::memcpy(out_scaled, live, sizeof(live));
            if (slot && slot->refreshed_gen != cur_gen) {
                slot->refreshed_gen = cur_gen;
                if (out_needs_motor_refresh) *out_needs_motor_refresh = true;
            }
            return false;
        }
        if (was_modified) {
            std::memcpy(orig, slot->orig, sizeof(orig));
        } else {
            if (!slot) {
                for (auto& e : g_hp.pow_cache) {
                    if (e.state == 0u) {
                        slot = &e;
                        break;
                    }
                }
            }
            if (!slot && g_hp.addr_pow_enter != 0u) {
                for (auto& e : g_hp.pow_cache) {
                    if (e.state != 0u && !seh_verify_state_vtable_enter(e.state, g_hp.addr_pow_enter)) {
                        slot = &e;
                        break;
                    }
                }
            }
            if (!slot) {
                slot = &g_hp.pow_cache[g_hp.pow_cache_cursor % kMaxMotorCache];
                g_hp.pow_cache_cursor = (g_hp.pow_cache_cursor + 1u) % kMaxMotorCache;
            }
            slot->state = state;
            std::memcpy(slot->orig, live, sizeof(live));
            std::memcpy(orig, live, sizeof(live));
        }

        compute_pow_scaled(orig, tau_scale, damp_scale, force_scale, is_default, out_scaled);
        should_write = !floats_match(live, out_scaled, 6u);
        const bool gen_changed = (slot->refreshed_gen != cur_gen);
        std::memcpy(slot->written, out_scaled, sizeof(out_scaled));
        slot->refreshed_gen = cur_gen;
        if (out_needs_motor_refresh && (should_write || gen_changed)) {
            *out_needs_motor_refresh = true;
        }
    }

    if (should_write) {
        return seh_write_f32_array(state + 0x34u, out_scaled, 6u);
    }
    return false;
}

void __fastcall detour_pow_enter(std::uintptr_t state, std::uintptr_t ragdoll_sub) {
    const float tau_s = std::clamp(g_hp.motor_tau_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
    const float damp_s = std::clamp(g_hp.motor_damping_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
    const float force_s = std::clamp(g_hp.motor_max_force_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
    if (is_canon_ptr(state)) {
        float scaled[6]{};
        (void)apply_pow_motor_scales(state, tau_s, damp_s, force_s, scaled);
    }
    const auto orig = g_hp.hook_pow_enter.original();
    if (orig) orig(state, ragdoll_sub);
}

bool seh_read_hier_fields(std::uintptr_t state, float (&ctrl)[6], float (&lin)[4]) noexcept {
    if (!is_canon_ptr(state)) return false;
    __try {
        ctrl[0] = *reinterpret_cast<const float*>(state + 0x30u); // hierarchyGain
        ctrl[1] = *reinterpret_cast<const float*>(state + 0x34u); // velocityDamping
        ctrl[2] = *reinterpret_cast<const float*>(state + 0x38u); // accelerationGain
        ctrl[3] = *reinterpret_cast<const float*>(state + 0x3Cu); // velocityGain
        ctrl[4] = *reinterpret_cast<const float*>(state + 0x40u); // positionGain
        ctrl[5] = *reinterpret_cast<const float*>(state + 0x4Cu); // snapGain
        for (int i = 0; i < 6; ++i) {
            if (!std::isfinite(ctrl[i]) || ctrl[i] < 0.0f || ctrl[i] > 100.0f) return false;
        }
        const auto* lg = reinterpret_cast<const float*>(state + 0x68u);
        for (int i = 0; i < 4; ++i) {
            if (!std::isfinite(lg[i]) || lg[i] < 0.0f || lg[i] > 100.0f) return false;
            lin[i] = lg[i];
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_hier_fields(std::uintptr_t state, const float (&ctrl)[6], const float (&lin)[4]) noexcept {
    if (!is_canon_ptr(state)) return false;
    __try {
        *reinterpret_cast<float*>(state + 0x30u) = ctrl[0];
        *reinterpret_cast<float*>(state + 0x34u) = ctrl[1];
        *reinterpret_cast<float*>(state + 0x38u) = ctrl[2];
        *reinterpret_cast<float*>(state + 0x3Cu) = ctrl[3];
        *reinterpret_cast<float*>(state + 0x40u) = ctrl[4];
        *reinterpret_cast<float*>(state + 0x4Cu) = ctrl[5];
        auto* lg = reinterpret_cast<float*>(state + 0x68u);
        for (int i = 0; i < 4; ++i) lg[i] = lin[i];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void compute_hier_scaled(const float (&orig_ctrl)[6], const float (&orig_lin)[4],
                         float h_scale, bool is_default,
                         float (&scaled_ctrl)[6], float (&scaled_lin)[4]) noexcept {
    if (is_default) {
        std::memcpy(scaled_ctrl, orig_ctrl, sizeof(orig_ctrl));
        std::memcpy(scaled_lin, orig_lin, sizeof(orig_lin));
    } else {
        scaled_ctrl[0] = std::clamp(orig_ctrl[0] * h_scale, 0.0f, 1.0f); // hierarchyGain
        scaled_ctrl[1] = std::clamp(orig_ctrl[1], 0.0f, 1.0f);           // velocityDamping
        scaled_ctrl[2] = std::clamp(orig_ctrl[2] * h_scale, 0.0f, 2.0f); // accelerationGain
        scaled_ctrl[3] = std::clamp(orig_ctrl[3] * h_scale, 0.0f, 2.0f); // velocityGain
        scaled_ctrl[4] = std::clamp(orig_ctrl[4] * h_scale, 0.0f, 2.0f); // positionGain
        scaled_ctrl[5] = std::clamp(orig_ctrl[5] * h_scale, 0.0f, 2.0f); // snapGain
        for (int i = 0; i < 4; ++i) {
            scaled_lin[i] = std::clamp(orig_lin[i] * h_scale, 0.0f, 5.0f);
        }
    }
}

bool apply_hier_scales(std::uintptr_t state, float h_scale) noexcept {
    const bool is_default = (std::fabs(h_scale - 1.0f) <= 1e-4f);
    float live_ctrl[6]{}, live_lin[4]{};
    if (!is_canon_ptr(state) || !seh_read_hier_fields(state, live_ctrl, live_lin)) {
        return false;
    }
    float orig_ctrl[6]{}, orig_lin[4]{};
    float scaled_ctrl[6]{}, scaled_lin[4]{};
    bool should_write = false;
    {
        std::lock_guard<std::mutex> lk(g_hp.motor_cache_mutex);
        HierOrigEntry* slot = nullptr;
        for (auto& e : g_hp.hier_cache) {
            if (e.state == state) {
                slot = &e;
                break;
            }
        }
        const bool was_modified = (slot != nullptr) &&
            floats_match(live_ctrl, slot->written_ctrl, 6u) &&
            floats_match(live_lin, slot->written_lin, 4u);
        if (!is_default || was_modified) {
            if (was_modified) {
                std::memcpy(orig_ctrl, slot->orig_ctrl, sizeof(orig_ctrl));
                std::memcpy(orig_lin, slot->orig_lin, sizeof(orig_lin));
            } else {
                if (!slot) {
                    for (auto& e : g_hp.hier_cache) {
                        if (e.state == 0u) {
                            slot = &e;
                            break;
                        }
                    }
                }
                if (!slot && g_hp.addr_hier_enter != 0u) {
                    for (auto& e : g_hp.hier_cache) {
                        if (e.state != 0u && !seh_verify_state_vtable_enter(e.state, g_hp.addr_hier_enter)) {
                            slot = &e;
                            break;
                        }
                    }
                }
                if (!slot) {
                    slot = &g_hp.hier_cache[g_hp.hier_cache_cursor % kMaxMotorCache];
                    g_hp.hier_cache_cursor = (g_hp.hier_cache_cursor + 1u) % kMaxMotorCache;
                }
                slot->state = state;
                std::memcpy(slot->orig_ctrl, live_ctrl, sizeof(live_ctrl));
                std::memcpy(slot->orig_lin, live_lin, sizeof(live_lin));
                std::memcpy(orig_ctrl, live_ctrl, sizeof(live_ctrl));
                std::memcpy(orig_lin, live_lin, sizeof(live_lin));
            }

            compute_hier_scaled(orig_ctrl, orig_lin, h_scale, is_default, scaled_ctrl, scaled_lin);
            should_write = !floats_match(live_ctrl, scaled_ctrl, 6u) ||
                           !floats_match(live_lin, scaled_lin, 4u);
            std::memcpy(slot->written_ctrl, scaled_ctrl, sizeof(scaled_ctrl));
            std::memcpy(slot->written_lin, scaled_lin, sizeof(scaled_lin));
        }
    }
    if (should_write) {
        return seh_write_hier_fields(state, scaled_ctrl, scaled_lin);
    }
    return false;
}

void refresh_cached_pow_states(float tau_scale, float damp_scale, float force_scale) noexcept {
    const std::uintptr_t expected_enter = g_hp.addr_pow_enter;
    if (!expected_enter) return;
    const bool is_default = (std::fabs(tau_scale - 1.0f) <= 1e-4f) &&
                            (std::fabs(damp_scale - 1.0f) <= 1e-4f) &&
                            (std::fabs(force_scale - 1.0f) <= 1e-4f);
    std::vector<PowOrigEntry> snap;
    {
        std::lock_guard<std::mutex> lk(g_hp.motor_cache_mutex);
        snap.reserve(kMaxMotorCache);
        for (const auto& e : g_hp.pow_cache) {
            if (e.state != 0u) snap.push_back(e);
        }
    }
    for (const auto& e : snap) {
        if (!seh_verify_state_vtable_enter(e.state, expected_enter)) {
            std::lock_guard<std::mutex> lk(g_hp.motor_cache_mutex);
            for (auto& slot : g_hp.pow_cache) {
                if (slot.state == e.state) {
                    slot = PowOrigEntry{};
                    break;
                }
            }
            continue;
        }
        float live[6]{};
        if (!seh_read_f32_array(e.state + 0x34u, live, 6u)) continue;
        if (!floats_match(live, e.written, 6u)) continue;
        float scaled[6]{};
        compute_pow_scaled(e.orig, tau_scale, damp_scale, force_scale, is_default, scaled);
        if (!floats_match(live, scaled, 6u) && seh_write_f32_array(e.state + 0x34u, scaled, 6u)) {
            std::lock_guard<std::mutex> lk(g_hp.motor_cache_mutex);
            for (auto& slot : g_hp.pow_cache) {
                if (slot.state == e.state) {
                    std::memcpy(slot.written, scaled, sizeof(scaled));
                    slot.refreshed_gen = 0u;
                    break;
                }
            }
        }
    }
}

void refresh_cached_hier_states(float h_scale) noexcept {
    const std::uintptr_t expected_enter = g_hp.addr_hier_enter;
    if (!expected_enter) return;
    const bool is_default = (std::fabs(h_scale - 1.0f) <= 1e-4f);
    std::vector<HierOrigEntry> snap;
    {
        std::lock_guard<std::mutex> lk(g_hp.motor_cache_mutex);
        snap.reserve(kMaxMotorCache);
        for (const auto& e : g_hp.hier_cache) {
            if (e.state != 0u) snap.push_back(e);
        }
    }
    for (const auto& e : snap) {
        if (!seh_verify_state_vtable_enter(e.state, expected_enter)) {
            std::lock_guard<std::mutex> lk(g_hp.motor_cache_mutex);
            for (auto& slot : g_hp.hier_cache) {
                if (slot.state == e.state) {
                    slot = HierOrigEntry{};
                    break;
                }
            }
            continue;
        }
        float live_ctrl[6]{}, live_lin[4]{};
        if (!seh_read_hier_fields(e.state, live_ctrl, live_lin)) continue;
        if (!floats_match(live_ctrl, e.written_ctrl, 6u) ||
            !floats_match(live_lin, e.written_lin, 4u)) {
            continue;
        }
        float scaled_ctrl[6]{}, scaled_lin[4]{};
        compute_hier_scaled(e.orig_ctrl, e.orig_lin, h_scale, is_default, scaled_ctrl, scaled_lin);
        if ((!floats_match(live_ctrl, scaled_ctrl, 6u) ||
             !floats_match(live_lin, scaled_lin, 4u)) &&
            seh_write_hier_fields(e.state, scaled_ctrl, scaled_lin)) {
            std::lock_guard<std::mutex> lk(g_hp.motor_cache_mutex);
            for (auto& slot : g_hp.hier_cache) {
                if (slot.state == e.state) {
                    std::memcpy(slot.written_ctrl, scaled_ctrl, sizeof(scaled_ctrl));
                    std::memcpy(slot.written_lin, scaled_lin, sizeof(scaled_lin));
                    break;
                }
            }
        }
    }
}

void restore_and_clear_motor_caches(bool restore_live) noexcept {
    if (restore_live) {
        refresh_cached_pow_states(1.0f, 1.0f, 1.0f);
        refresh_cached_hier_states(1.0f);
    }
    std::lock_guard<std::mutex> lk(g_hp.motor_cache_mutex);
    std::memset(g_hp.pow_cache, 0, sizeof(g_hp.pow_cache));
    g_hp.pow_cache_cursor = 0;
    std::memset(g_hp.hier_cache, 0, sizeof(g_hp.hier_cache));
    g_hp.hier_cache_cursor = 0;
}

void __fastcall detour_hier_enter(std::uintptr_t state, std::uintptr_t ragdoll_sub) {
    const float h_scale = std::clamp(g_hp.hierarchy_gain_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
    if (is_canon_ptr(state)) {
        (void)apply_hier_scales(state, h_scale);
    }
    const auto orig = g_hp.hook_hier_enter.original();
    if (orig) orig(state, ragdoll_sub);
}

bool seh_read_contact_pow_state(std::uintptr_t ctrl, std::uintptr_t expected_enter,
                                std::uintptr_t& out_sub, std::uintptr_t& out_pow_state) noexcept {
    out_sub = 0;
    out_pow_state = 0;
    if (!is_canon_ptr(ctrl) || !is_canon_ptr(expected_enter)) return false;
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(sub)) return false;
        // OnContactImpulseSetup reads active ragdoll states from both [sub + 0x100] and [sub + 0x108].
        constexpr std::uintptr_t kStateSlots[2] = {0x108u, 0x100u};
        for (std::uintptr_t slot_off : kStateSlots) {
            const auto state = *reinterpret_cast<const std::uintptr_t*>(sub + slot_off);
            if (!is_canon_ptr(state)) continue;
            const auto vt = *reinterpret_cast<const std::uintptr_t*>(state);
            if (!is_canon_ptr(vt)) continue;
            const auto enter_slot = *reinterpret_cast<const std::uintptr_t*>(vt + 0x20u);
            if (enter_slot == expected_enter) {
                out_sub = sub;
                out_pow_state = state;
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_sub = 0;
        out_pow_state = 0;
        return false;
    }
}

void seh_refresh_pow_motors(std::uintptr_t pow_state, std::uintptr_t ragdoll_sub,
                            const float (&scaled)[6]) noexcept {
    if (!is_canon_ptr(pow_state) || !is_canon_ptr(ragdoll_sub)) return;
    __try {
        const auto motor = *reinterpret_cast<const std::uintptr_t*>(pow_state + 0x60u);
        if (!is_canon_ptr(motor)) return;
        const float strength = *reinterpret_cast<const float*>(pow_state + 0x54u);
        if (!std::isfinite(strength)) return;
        const float s = std::sqrt(std::clamp(strength, 0.0f, 1.0f));
        const float inv_s = 1.0f - s;
        // Unified formula: val = s * Upper + (1 - s) * Lower
        const float max_force = s * scaled[1] + inv_s * scaled[0];
        const float tau = s * scaled[2] + inv_s * scaled[3];
        const float damping = s * scaled[4] + inv_s * scaled[5];
        *reinterpret_cast<float*>(motor + 0x24u) = max_force;
        *reinterpret_cast<float*>(motor + 0x28u) = tau;
        *reinterpret_cast<float*>(motor + 0x2Cu) = damping;

        const auto vt = *reinterpret_cast<const std::uintptr_t*>(pow_state);
        if (!is_canon_ptr(vt)) return;
        const auto fn_update = reinterpret_cast<RagdollStateUpdateMotorsFn>(
            *reinterpret_cast<const std::uintptr_t*>(vt + 0x28u));
        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_update))) {
            fn_update(pow_state, ragdoll_sub);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void __fastcall detour_contact_setup(std::uintptr_t ctrl) {
    const auto orig = g_hp.hook_contact_setup.original();
    if (orig) orig(ctrl);

    const float tau_s = std::clamp(g_hp.motor_tau_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
    const float damp_s = std::clamp(g_hp.motor_damping_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
    const float force_s = std::clamp(g_hp.motor_max_force_scale.load(std::memory_order_acquire), 0.0f, 5.0f);
    const float hier_s = std::clamp(g_hp.hierarchy_gain_scale.load(std::memory_order_acquire), 0.0f, 5.0f);

    // Do not early-return when scales are 1.0: both Pow and Hier helpers check
    // whether cached states were previously scaled and restore vanilla values.
    std::uintptr_t sub = 0, pow_state = 0;
    if (g_hp.addr_pow_enter != 0u &&
        seh_read_contact_pow_state(ctrl, g_hp.addr_pow_enter, sub, pow_state)) {
        float scaled[6]{};
        bool needs_refresh = false;
        const bool wrote = apply_pow_motor_scales(pow_state, tau_s, damp_s, force_s, scaled, &needs_refresh);
        if (wrote || needs_refresh) {
            seh_refresh_pow_motors(pow_state, sub, scaled);
        }
    }
    std::uintptr_t hier_sub = 0, hier_state = 0;
    if (g_hp.addr_hier_enter != 0u &&
        seh_read_contact_pow_state(ctrl, g_hp.addr_hier_enter, hier_sub, hier_state)) {
        (void)apply_hier_scales(hier_state, hier_s);
    }
}

void ensure_contact_setup_hook_locked() noexcept {
    if (g_hp.contact_setup_ready) return;
    if (cdal_build_supports(cdal::ids::Ragdoll::OnContactImpulseSetup, 0)) {
        std::string c_err;
        if (g_hp.hook_contact_setup.install(cdal::ids::Ragdoll::OnContactImpulseSetup,
                                            &detour_contact_setup,
                                            {"BSX.Lua.Havok.ContactSetup", 0}, &c_err)) {
            g_hp.contact_setup_ready = true;
        }
    }
}

bool ensure_motor_hooks(std::string& error) {
    SrwExclusiveGuard lk(g_hp.init_lock);
    if (g_hp.motor_hooks_ready) return true;
    if (g_hp.motor_hooks_attempted) {
        error = g_hp.motor_hooks_err;
        return false;
    }
    g_hp.motor_hooks_attempted = true;
    if (!cdal_build_supports(cdal::ids::hkpa::RagdollStatePoweredDynamicAnimation::Enter, 0)) {
        g_hp.motor_hooks_err = "hkpa::RagdollStatePoweredDynamicAnimation::Enter unavailable on this build";
        error = g_hp.motor_hooks_err;
        return false;
    }
    g_hp.addr_pow_enter = cdal_address(cdal::ids::hkpa::RagdollStatePoweredDynamicAnimation::Enter);
    std::string h_err;
    if (!g_hp.hook_pow_enter.install(cdal::ids::hkpa::RagdollStatePoweredDynamicAnimation::Enter,
                                     &detour_pow_enter,
                                     {"BSX.Lua.Havok.PowEnter", 0}, &h_err)) {
        g_hp.motor_hooks_err = h_err.empty() ? "failed hooking PoweredDynamicAnimation::Enter" : h_err;
        error = g_hp.motor_hooks_err;
        return false;
    }
    ensure_contact_setup_hook_locked();
    g_hp.motor_hooks_ready = true;
    return true;
}

bool ensure_hierarchy_hook(std::string& error) {
    SrwExclusiveGuard lk(g_hp.init_lock);
    if (g_hp.hier_hook_ready) return true;
    if (g_hp.hier_hook_attempted) {
        error = g_hp.hier_hook_err;
        return false;
    }
    g_hp.hier_hook_attempted = true;
    if (!cdal_build_supports(cdal::ids::hkpa::RagdollStateHierarchicalDynamicAnimation::Enter, 0)) {
        g_hp.hier_hook_err = "hkpa::RagdollStateHierarchicalDynamicAnimation::Enter unavailable on this build";
        error = g_hp.hier_hook_err;
        return false;
    }
    g_hp.addr_hier_enter = cdal_address(cdal::ids::hkpa::RagdollStateHierarchicalDynamicAnimation::Enter);
    std::string h_err;
    if (!g_hp.hook_hier_enter.install(cdal::ids::hkpa::RagdollStateHierarchicalDynamicAnimation::Enter,
                                      &detour_hier_enter,
                                      {"BSX.Lua.Havok.HierEnter", 0}, &h_err)) {
        g_hp.hier_hook_err = h_err.empty() ? "failed hooking HierarchicalDynamicAnimation::Enter" : h_err;
        error = g_hp.hier_hook_err;
        return false;
    }
    ensure_contact_setup_hook_locked();
    g_hp.hier_hook_ready = true;
    return true;
}

// --- Ragdoll Impulse Modes & Targeted Bone Impulses (IDs 6244, 6245, 6246, 6247) ---

bool seh_read_rd_handles(std::uintptr_t rd, uint64_t (&out_handles)[128], uint32_t& out_count) noexcept {
    out_count = 0;
    if (!is_canon_ptr(rd)) return false;
    __try {
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t count = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(bodies) || count <= 0 || count > 128) return false;
        const auto* src = reinterpret_cast<const uint64_t*>(bodies);
        for (int32_t i = 0; i < count; ++i) {
            out_handles[i] = src[i];
        }
        out_count = static_cast<uint32_t>(count);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0;
        return false;
    }
}

bool seh_map_bone_to_handle(std::uintptr_t rd, int32_t bone_idx, uint64_t& out_handle) noexcept {
    out_handle = 0;
    if (!is_canon_ptr(rd) || bone_idx < 0 || bone_idx >= 512) return false;
    __try {
        const auto map_ptr = *reinterpret_cast<const std::uintptr_t*>(rd + 0x60u);
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t num_bodies = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(map_ptr) || !is_canon_ptr(bodies) || num_bodies <= 0 || num_bodies > 128) {
            return false;
        }
        const int32_t body_idx = *reinterpret_cast<const int32_t*>(
            map_ptr + static_cast<std::uintptr_t>(bone_idx) * 4u);
        if (body_idx < 0 || body_idx >= num_bodies) return false;
        const uint64_t h = *reinterpret_cast<const uint64_t*>(
            bodies + static_cast<std::uintptr_t>(body_idx) * 8u);
        if (h == 0ULL || h == ~0ULL) return false;
        out_handle = h;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_handle = 0;
        return false;
    }
}

bool seh_read_body_pos_and_mass(std::uintptr_t reader_inst, std::uintptr_t mgr_addr,
                                uint64_t handle, float (&out_pos)[3], float& out_mass) noexcept {
    out_mass = 5.0f;
    std::uintptr_t rvt = 0;
    if (handle == 0ULL || handle == ~0ULL || !seh_physics_inst_ready(reader_inst, mgr_addr, rvt)) {
        return false;
    }
    __try {
        const auto fn_get_body = reinterpret_cast<ReaderGetBodyFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x080u));
        const auto fn_mass = reinterpret_cast<ReaderGetBodyMassFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x0C8u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_body))) return false;
        const auto body = fn_get_body(reader_inst, handle);
        if (!is_canon_ptr(body)) return false;
        const auto* p = reinterpret_cast<const float*>(body + 0x30u);
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return false;
        out_pos[0] = p[0];
        out_pos[1] = p[1];
        out_pos[2] = p[2];
        if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_mass))) {
            const float m = fn_mass(reader_inst, handle);
            if (std::isfinite(m) && m > 0.05f && m < 10000.0f) out_mass = m;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_apply_point_impulse_single(std::uintptr_t writer_inst, std::uintptr_t mgr_addr,
                                    uint64_t handle, const float (&imp)[3],
                                    const float (&world_pos)[3]) noexcept {
    std::uintptr_t wvt = 0;
    if (handle == 0ULL || handle == ~0ULL || !seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) {
        return false;
    }
    __try {
        const auto fn_pt = reinterpret_cast<WriterApplyPointImpulseFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x0D0u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_pt))) return false;
        alignas(16) float imp4[4] = {imp[0], imp[1], imp[2], 0.0f};
        alignas(16) float pos4[4] = {world_pos[0], world_pos[1], world_pos[2], 0.0f};
        fn_pt(writer_inst, handle, imp4, pos4, 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_apply_linear_impulse_single(std::uintptr_t writer_inst, std::uintptr_t mgr_addr,
                                     uint64_t handle, const float (&imp)[3]) noexcept {
    std::uintptr_t wvt = 0;
    if (handle == 0ULL || handle == ~0ULL || !seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) {
        return false;
    }
    __try {
        const auto fn_lin = reinterpret_cast<WriterApplyLinImpulseFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x0C0u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_lin))) return false;
        alignas(16) float imp4[4] = {imp[0], imp[1], imp[2], 0.0f};
        fn_lin(writer_inst, handle, imp4, 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seh_zero_angular_vel_handles(std::uintptr_t writer_inst, std::uintptr_t mgr_addr,
                                  const uint64_t* handles, uint32_t count) noexcept {
    std::uintptr_t wvt = 0;
    if (!handles || count == 0u || !seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) return;
    __try {
        const auto fn_ang = reinterpret_cast<WriterSetBodyVecRawFn>(
            *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2D0u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_ang))) return;
        alignas(16) float zero4[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t h = handles[i];
            if (h != 0ULL && h != ~0ULL) {
                fn_ang(writer_inst, h, zero4, 0u);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

float seh_estimate_hit_bone_mass(std::uintptr_t reader_inst, std::uintptr_t mgr_addr,
                                 std::uintptr_t rd, bool has_hit_pos,
                                 const float (&hit_world_pos)[3],
                                 std::uintptr_t floating_origin_addr) noexcept {
    float fallback = 5.0f;
    uint64_t handles[128]{};
    uint32_t hcount = 0;
    if (!seh_read_rd_handles(rd, handles, hcount) || hcount == 0u) return fallback;

    bool have_target_pos = false;
    float tx = 0.0f, ty = 0.0f, tz = 0.0f;
    if (has_hit_pos) {
        float ox = 0.0f, oy = 0.0f, oz = 0.0f;
        if (seh_read_floating_origin(floating_origin_addr, ox, oy, oz)) {
            tx = hit_world_pos[0] - ox;
            ty = hit_world_pos[1] - oy;
            tz = hit_world_pos[2] - oz;
            have_target_pos = std::isfinite(tx) && std::isfinite(ty) && std::isfinite(tz);
        }
    }

    if (!have_target_pos) {
        const uint32_t pick = (hcount > 2u) ? 2u : 0u;
        float bpos[3]{};
        float bm = fallback;
        if (seh_read_body_pos_and_mass(reader_inst, mgr_addr, handles[pick], bpos, bm)) {
            return std::clamp(bm, 1.0f, 20.0f);
        }
        return fallback;
    }

    float best_d2 = 1e30f;
    float best_mass = fallback;
    for (uint32_t i = 0; i < hcount; ++i) {
        float bpos[3]{};
        float bm = fallback;
        if (!seh_read_body_pos_and_mass(reader_inst, mgr_addr, handles[i], bpos, bm)) continue;
        const float dx = bpos[0] - tx;
        const float dy = bpos[1] - ty;
        const float dz = bpos[2] - tz;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (std::isfinite(d2) && d2 < best_d2) {
            best_d2 = d2;
            best_mass = bm;
        }
    }
    return std::clamp(best_mass, 1.0f, 20.0f);
}

void seh_clamp_single_body_speed(std::uintptr_t reader_inst, std::uintptr_t writer_inst,
                                 std::uintptr_t mgr_addr, uint64_t handle,
                                 float max_speed) noexcept {
    if (handle == 0ULL || handle == ~0ULL || !std::isfinite(max_speed) || max_speed < 0.0f) return;
    // Phase 1: read linear velocity via PhysicsWorldReader::vt+0x0A0 before acquiring Writer.
    alignas(16) float v4[4]{};
    bool need_clamp = false;
    std::uintptr_t rvt = 0;
    if (seh_physics_inst_ready(reader_inst, mgr_addr, rvt)) {
        __try {
            const auto fn_vel = reinterpret_cast<ReaderGetBodyLinVelFn>(
                *reinterpret_cast<const std::uintptr_t*>(rvt + 0x0A0u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_vel))) {
                fn_vel(reader_inst, v4, handle);
                const float spd2 = v4[0] * v4[0] + v4[1] * v4[1] + v4[2] * v4[2];
                if (std::isfinite(spd2) && spd2 > max_speed * max_speed) {
                    const float spd = std::sqrt(spd2);
                    if (spd > 1e-4f) {
                        const float k = max_speed / spd;
                        v4[0] *= k;
                        v4[1] *= k;
                        v4[2] *= k;
                        v4[3] = 0.0f;
                        need_clamp = true;
                    }
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            need_clamp = false;
        }
    }
    if (!need_clamp) return;
    // Phase 2: write clamped raw linear velocity via PhysicsWorldWriter::vt+0x2C8.
    std::uintptr_t wvt = 0;
    if (seh_physics_inst_ready(writer_inst, mgr_addr, wvt)) {
        __try {
            const auto fn_set = reinterpret_cast<WriterSetBodyVecRawFn>(
                *reinterpret_cast<const std::uintptr_t*>(wvt + 0x2C8u));
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_set))) {
                fn_set(writer_inst, handle, v4, 1u);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
}

void __fastcall detour_ragdoll_impulse_execute(std::uintptr_t rd, std::uintptr_t skel,
                                               std::uintptr_t xform, std::uintptr_t pose,
                                               const void* desc_ptr, int32_t* out_hit_bone) {
    const auto orig = g_hp.hook_impulse_execute.original();
    if (!orig) return;
    const int32_t mode = g_hp.impulse_mode.load(std::memory_order_acquire);
    const bool in_death_launch = blood_physics_runtime::consume_death_launch_impulse_guard(rd);
    const float imp_scale = std::clamp(g_hp.ragdoll_impulse_scale.load(std::memory_order_acquire), 0.0f, 10.0f);
    const float eff_mag_scale = in_death_launch ? 1.0f : imp_scale;
    const float h_scale = std::clamp(blood_physics_runtime::get_ragdoll_horizontal_scale(), 0.0f, 10.0f);
    const float launch_scale = std::clamp(blood_physics_runtime::get_ragdoll_death_launch_scale(), 0.0f, 50.0f);
    const bool unclamp = blood_physics_runtime::get_ragdoll_unclamp_speed();
    const bool scale_mag = std::fabs(eff_mag_scale - 1.0f) > 1e-4f;
    const bool scale_h = std::fabs(h_scale - 1.0f) > 1e-4f;
    if (mode == 0 && !scale_mag && !scale_h) {
        orig(rd, skel, xform, pose, desc_ptr, out_hit_bone);
        return;
    }

    RagdollImpulseDesc local_desc{};
    const bool have_desc = seh_read_bytes(reinterpret_cast<std::uintptr_t>(desc_ptr),
                                          &local_desc, sizeof(local_desc));
    const void* call_desc = desc_ptr;
    if (have_desc && std::isfinite(local_desc.mag)) {
        if (scale_mag) {
            local_desc.mag = std::clamp(local_desc.mag * eff_mag_scale, -5000.0f, 5000.0f);
            call_desc = &local_desc;
        }
        if (scale_h &&
            std::isfinite(local_desc.hit_dir[0]) &&
            std::isfinite(local_desc.hit_dir[1]) &&
            std::isfinite(local_desc.hit_dir[2])) {
            const float dx = local_desc.hit_dir[0];
            const float dy = local_desc.hit_dir[1];
            const float dz = local_desc.hit_dir[2];
            const float dlen = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (dlen > 1e-4f) {
                const float vx = dx * h_scale;
                const float vy = dy;
                const float vz = dz * h_scale;
                const float vlen = std::sqrt(vx * vx + vy * vy + vz * vz);
                if (vlen <= 1e-4f) {
                    local_desc.mag = 0.0f;
                } else {
                    local_desc.hit_dir[0] = vx / vlen;
                    local_desc.hit_dir[1] = vy / vlen;
                    local_desc.hit_dir[2] = vz / vlen;
                    local_desc.mag = std::clamp(local_desc.mag * (vlen / dlen), -5000.0f, 5000.0f);
                }
                call_desc = &local_desc;
            }
        }
    }

    if (mode == 0) {
        orig(rd, skel, xform, pose, call_desc, out_hit_bone);
        return;
    }

    if (mode == 1) {
        // PF-106 limb_whip: reduce point-mode impulse concentration (0.42x), cap single-bone
        // delta-V using proven-kg mass (<= 4.5 * max(0.5, eff_scale) m/s when !unclamp_speed),
        // and keep extra off-center torque whip bounded (<= 0.10x orig_mag, <= bmass * 1.1f).
        const float orig_mag = (have_desc && std::isfinite(local_desc.mag)) ? local_desc.mag : 0.0f;
        const float eff_scale = in_death_launch ? launch_scale : imp_scale;
        const float max_bone_dv = 4.5f * (std::max)(0.5f, eff_scale);
        bool has_hit_pos = false;
        if (have_desc) {
            if (std::isfinite(local_desc.hit_pos[0]) &&
                std::isfinite(local_desc.hit_pos[1]) &&
                std::isfinite(local_desc.hit_pos[2])) {
                const float hp_sq = local_desc.hit_pos[0] * local_desc.hit_pos[0] +
                                    local_desc.hit_pos[1] * local_desc.hit_pos[1] +
                                    local_desc.hit_pos[2] * local_desc.hit_pos[2];
                has_hit_pos = (hp_sq > 1e-4f);
                if (has_hit_pos) {
                    local_desc.is_directional = 0u;
                    call_desc = &local_desc;
                }
            }
            if (std::isfinite(local_desc.mag)) {
                float point_mag = (eff_scale <= 0.001f) ? 0.0f : (orig_mag * 0.42f);
                if (!unclamp && std::fabs(point_mag) > 1e-4f &&
                    g_hp.addr_physics_reader && g_hp.addr_physics_mgr) {
                    const float est_bmass = seh_estimate_hit_bone_mass(
                        g_hp.addr_physics_reader, g_hp.addr_physics_mgr, rd,
                        has_hit_pos, local_desc.hit_pos, g_hp.addr_floating_origin);
                    // PointImpulseWeights (0x03F024E0) concentrates up to ~0.45 of total impulse
                    // onto the hit bone; cap total point_mag so peak hit-bone delta-V <= max_bone_dv.
                    const float max_point_mag = (est_bmass / 0.45f) * max_bone_dv;
                    if (std::fabs(point_mag) > max_point_mag) {
                        point_mag = (point_mag < 0.0f) ? -max_point_mag : max_point_mag;
                    }
                }
                local_desc.mag = point_mag;
                call_desc = &local_desc;
            }
        }

        int32_t local_bone_idx = -1;
        int32_t* bone_ptr = out_hit_bone ? out_hit_bone : &local_bone_idx;

        const bool temp_falloff = (g_hp.point_falloff.load(std::memory_order_acquire) < 0.0f) &&
                                  (g_hp.addr_point_falloff != 0u);
        if (temp_falloff) {
            std::lock_guard<std::mutex> flk(g_hp.falloff_mutex);
            float prev_val = 0.8f;
            const bool saved = seh_read_f32(g_hp.addr_point_falloff, prev_val);
            if (saved) (void)seh_write_f32(g_hp.addr_point_falloff, 0.65f);
            orig(rd, skel, xform, pose, call_desc, bone_ptr);
            if (saved) (void)seh_write_f32(g_hp.addr_point_falloff, prev_val);
        } else {
            orig(rd, skel, xform, pose, call_desc, bone_ptr);
        }

        if (have_desc && g_hp.addr_physics_reader && g_hp.addr_physics_world && g_hp.addr_physics_mgr) {
            int32_t hit_bone = -1;
            if (bone_ptr) {
                (void)seh_read_bytes(reinterpret_cast<std::uintptr_t>(bone_ptr), &hit_bone, sizeof(hit_bone));
            }
            uint64_t target_handle = 0;
            if (!seh_map_bone_to_handle(rd, hit_bone, target_handle)) {
                uint64_t handles[128]{};
                uint32_t hcount = 0;
                if (seh_read_rd_handles(rd, handles, hcount) && hcount > 0u) {
                    const uint32_t pick = (hcount > 2u) ? 2u : 0u;
                    target_handle = handles[pick];
                }
            }
            float bpos[3]{};
            float bmass = 5.0f;
            if (target_handle != 0ULL && eff_scale > 0.001f &&
                seh_read_body_pos_and_mass(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                                           target_handle, bpos, bmass)) {
                const float dx = local_desc.hit_dir[0];
                const float dy = local_desc.hit_dir[1];
                const float dz = local_desc.hit_dir[2];
                const float dlen = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (std::isfinite(dlen) && dlen > 1e-4f && std::isfinite(orig_mag) && std::fabs(orig_mag) > 1e-4f) {
                    const float nx = dx / dlen;
                    const float ny = dy / dlen;
                    const float nz = dz / dlen;
                    const float clamped_orig = std::clamp(orig_mag, -500.0f, 500.0f);
                    const float max_whip = (std::min)(
                        std::fabs(clamped_orig) * 0.10f,
                        std::clamp(bmass, 1.0f, 20.0f) * 1.1f);
                    const float whip_mag = (clamped_orig < 0.0f) ? -max_whip : max_whip;
                    const float whip_imp[3] = {nx * whip_mag, ny * whip_mag, nz * whip_mag};
                    float app_pos[3] = {bpos[0], bpos[1] + 0.16f, bpos[2]};
                    if (has_hit_pos) {
                        float orig_x = 0.0f, orig_y = 0.0f, orig_z = 0.0f;
                        if (seh_read_floating_origin(g_hp.addr_floating_origin, orig_x, orig_y, orig_z)) {
                            const float ox = std::clamp((local_desc.hit_pos[0] - orig_x) - bpos[0], -0.35f, 0.35f);
                            const float oy = std::clamp((local_desc.hit_pos[1] - orig_y) - bpos[1], -0.35f, 0.35f);
                            const float oz = std::clamp((local_desc.hit_pos[2] - orig_z) - bpos[2], -0.35f, 0.35f);
                            app_pos[0] = bpos[0] + ox;
                            app_pos[1] = bpos[1] + oy;
                            app_pos[2] = bpos[2] + oz;
                        }
                    }
                    (void)seh_apply_point_impulse_single(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                                                         target_handle, whip_imp, app_pos);
                }
            }
            if (target_handle != 0ULL && !unclamp) {
                seh_clamp_single_body_speed(g_hp.addr_physics_reader, g_hp.addr_physics_world,
                                            g_hp.addr_physics_mgr, target_handle, max_bone_dv);
            }
        }
        return;
    }

    // mode == 2 (spinless): run vanilla impulse (with scaled mag), then zero angular velocity across all ragdoll bodies.
    orig(rd, skel, xform, pose, call_desc, out_hit_bone);
    if (g_hp.addr_physics_world && g_hp.addr_physics_mgr) {
        uint64_t handles[128]{};
        uint32_t hcount = 0;
        if (seh_read_rd_handles(rd, handles, hcount) && hcount > 0u) {
            seh_zero_angular_vel_handles(g_hp.addr_physics_world, g_hp.addr_physics_mgr, handles, hcount);
        }
    }
}

bool ensure_impulse_mode_hook(std::string& error) {
    SrwExclusiveGuard lk(g_hp.init_lock);
    resolve_physics_addrs_locked();
    resolve_falloff_addrs_locked();
    if (g_hp.impulse_hook_ready) return true;
    if (g_hp.impulse_hook_attempted) {
        error = g_hp.impulse_hook_err;
        return false;
    }
    g_hp.impulse_hook_attempted = true;
    if (!cdal_build_supports(cdal::ids::RagdollImpulse::Execute, 0)) {
        g_hp.impulse_hook_err = "RagdollImpulse::Execute unavailable on this build";
        error = g_hp.impulse_hook_err;
        return false;
    }
    std::string h_err;
    if (!g_hp.hook_impulse_execute.install(cdal::ids::RagdollImpulse::Execute,
                                           &detour_ragdoll_impulse_execute,
                                           {"BSX.Lua.Havok.RagdollImpulse", 0}, &h_err)) {
        g_hp.impulse_hook_err = h_err.empty() ? "failed hooking RagdollImpulse::Execute" : h_err;
        error = g_hp.impulse_hook_err;
        return false;
    }
    g_hp.impulse_hook_ready = true;
    return true;
}

// --- Actor / Ragdoll Controller / Bone Resolution Helpers ---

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
        const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + offs.off_comp);
        if (!key || !is_canon_ptr(comps)) return false;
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

bool seh_resolve_ragdoll_controller_from_comps(std::uintptr_t comps, std::uintptr_t sub1_off,
                                               std::uintptr_t sub2_off, std::uintptr_t type_id_addr,
                                               FindCompEntryFn find_fn, CastPhysicsOwnerFn cast_fn,
                                               std::uintptr_t& out_ctrl) noexcept {
    out_ctrl = 0;
    if (!is_canon_ptr(comps)) return false;
    __try {
        const auto s1 = *reinterpret_cast<const std::uintptr_t*>(comps + sub1_off);
        if (!is_canon_ptr(s1)) return false;
        const auto s2 = *reinterpret_cast<const std::uintptr_t*>(s1 + sub2_off);
        if (!is_canon_ptr(s2)) return false;
        const auto inner = *reinterpret_cast<const std::uintptr_t*>(s2 + 0x18u);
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

bool seh_comps_dead_or_fatal(const ActorOffsets& offs, std::uintptr_t comps) noexcept {
    if (!is_canon_ptr(comps) || offs.off_dead_flag < 1u) return false;
    __try {
        const auto status_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x20u);
        if (!is_canon_ptr(status_comp)) return false;
        const uint8_t dead = *reinterpret_cast<const uint8_t*>(status_comp + offs.off_dead_flag);
        const uint8_t fatal = *reinterpret_cast<const uint8_t*>(status_comp + offs.off_dead_flag - 1u);
        return (dead != 0u) || (fatal != 0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_resolve_ctrl_by_actor_key(const ActorOffsets& offs, uint32_t actor_key,
                                   std::uintptr_t sub1_off, std::uintptr_t sub2_off,
                                   std::uintptr_t type_id_addr, FindCompEntryFn find_fn,
                                   CastPhysicsOwnerFn cast_fn,
                                   std::uintptr_t& out_ctrl,
                                   bool* out_dead_or_fatal = nullptr) noexcept {
    out_ctrl = 0;
    if (out_dead_or_fatal) *out_dead_or_fatal = false;
    if (!offs.valid || !offs.fn_find_scope || !offs.fn_release_scope || actor_key == 0u) return false;
    uint64_t scope[4]{0, 0, 0, 0};
    bool acquired = false;
    __try {
        const auto world = *reinterpret_cast<const std::uintptr_t*>(offs.world_g);
        if (!is_canon_ptr(world)) return false;
        const auto am = *reinterpret_cast<const std::uintptr_t*>(world + offs.off_am);
        if (!is_canon_ptr(am)) return false;
        offs.fn_find_scope(reinterpret_cast<void*>(am), scope, actor_key);
        acquired = true;
        const uint8_t valid = *reinterpret_cast<const uint8_t*>(
            reinterpret_cast<const uint8_t*>(scope) + 0x10u);
        const auto actor = static_cast<std::uintptr_t>(scope[1]);
        bool ok = false;
        if (valid != 0u && is_canon_ptr(actor)) {
            const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + offs.off_comp);
            if (out_dead_or_fatal) {
                *out_dead_or_fatal = seh_comps_dead_or_fatal(offs, comps);
            }
            ok = seh_resolve_ragdoll_controller_from_comps(
                comps, sub1_off, sub2_off, type_id_addr, find_fn, cast_fn, out_ctrl);
        }
        offs.fn_release_scope(scope);
        acquired = false;
        return ok;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (acquired) {
            __try {
                offs.fn_release_scope(scope);
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        out_ctrl = 0;
        return false;
    }
}

bool seh_read_ctrl_ragdoll_instance(std::uintptr_t ctrl, std::uintptr_t& out_rd) noexcept {
    out_rd = 0;
    if (!is_canon_ptr(ctrl)) return false;
    __try {
        const auto sub = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0x3B0u);
        if (!is_canon_ptr(sub)) return false;
        const auto rd = *reinterpret_cast<const std::uintptr_t*>(sub + 0x80u);
        if (!is_canon_ptr(rd)) return false;
        out_rd = rd;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_rd = 0;
        return false;
    }
}

// The addresses of a ragdoll's bodies, and how fast its hips (body 0) move. The game's getBody
// faults on a handle that is no longer valid, so each one is checked first.
bool seh_read_rd_bodies(std::uintptr_t reader_inst, std::uintptr_t mgr_addr, std::uintptr_t rd,
                        std::uintptr_t (&out_bodies)[128], uint32_t& out_count, float& out_hip_speed) noexcept {
    out_count = 0;
    out_hip_speed = 0.0f;
    uint64_t handles[128]{};
    uint32_t count = 0;
    std::uintptr_t rvt = 0;
    if (!seh_read_rd_handles(rd, handles, count) || !seh_physics_inst_ready(reader_inst, mgr_addr, rvt)) return false;
    __try {
        const auto fn_valid = reinterpret_cast<ReaderIsBodyValidFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x070u));
        const auto fn_get_body = reinterpret_cast<ReaderGetBodyFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x080u));
        const auto fn_vel = reinterpret_cast<ReaderGetBodyLinVelFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x0A0u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_valid)) ||
            !is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_body)) ||
            !is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_vel))) {
            return false;
        }
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t h = handles[i];
            if (h == 0ULL || h == ~0ULL || fn_valid(reader_inst, h) == 0u) continue;
            out_bodies[out_count++] = fn_get_body(reader_inst, h);
            if (i != 0u) continue;
            alignas(16) float v[4]{};
            fn_vel(reader_inst, v, h);
            const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (std::isfinite(speed)) out_hip_speed = speed;
        }
        return out_count > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0;
        return false;
    }
}

bool seh_read_ctrl_state_flags(std::uintptr_t ctrl, bool& out_pending_preset,
                               bool& out_all_keyframed) noexcept {
    out_pending_preset = false;
    out_all_keyframed = false;
    if (!is_canon_ptr(ctrl)) return false;
    __try {
        // [ctrl + 0x2F0] == 0 while a queued PendingEvent preset transition has not applied yet.
        // [ctrl + 0x4F4] bit 0x20 = all bones KEYFRAMED, bit 0x40 = all bones KEYFRAMED_NO_BODIES.
        const uint8_t done_flag = *reinterpret_cast<const uint8_t*>(ctrl + 0x2F0u);
        const uint8_t state_flags = *reinterpret_cast<const uint8_t*>(ctrl + 0x4F4u);
        out_pending_preset = (done_flag == 0u);
        out_all_keyframed = ((state_flags & 0x60u) != 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_pending_preset = false;
        out_all_keyframed = false;
        return false;
    }
}

bool seh_call_ctrl_apply_impulse(RagdollCtrlApplyImpulseFn fn, std::uintptr_t ctrl,
                                 const RagdollImpulseDesc& desc) noexcept {
    if (!fn || !is_canon_ptr(ctrl)) return false;
    __try {
        fn(ctrl, &desc, 1u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct BoneMatchRow {
    char name[64]{};
    uint64_t handle = 0;
};

bool seh_read_skeleton_bones(std::uintptr_t rd, BoneMatchRow* out_rows, uint32_t cap,
                             uint32_t& out_count) noexcept {
    out_count = 0;
    if (!is_canon_ptr(rd) || !out_rows || cap == 0u) return false;
    __try {
        const auto skel = *reinterpret_cast<const std::uintptr_t*>(rd + 0x58u);
        const auto map_ptr = *reinterpret_cast<const std::uintptr_t*>(rd + 0x60u);
        const auto bodies = *reinterpret_cast<const std::uintptr_t*>(rd + 0x30u);
        const int32_t num_bodies = *reinterpret_cast<const int32_t*>(rd + 0x38u);
        if (!is_canon_ptr(skel) || !is_canon_ptr(map_ptr) || !is_canon_ptr(bodies) ||
            num_bodies <= 0 || num_bodies > 128) {
            return false;
        }
        const auto bones_arr = *reinterpret_cast<const std::uintptr_t*>(skel + 0x30u);
        const int32_t num_bones = *reinterpret_cast<const int32_t*>(skel + 0x38u);
        if (!is_canon_ptr(bones_arr) || num_bones <= 0 || num_bones > 512) return false;

        const auto* map = reinterpret_cast<const int32_t*>(map_ptr);
        const auto* body_handles = reinterpret_cast<const uint64_t*>(bodies);
        for (int32_t b = 0; b < num_bones && out_count < cap; ++b) {
            const int32_t body_idx = map[b];
            if (body_idx < 0 || body_idx >= num_bodies) continue;
            const uint64_t h = body_handles[body_idx];
            if (h == 0ULL || h == ~0ULL) continue;
            const auto raw_str = *reinterpret_cast<const std::uintptr_t*>(
                bones_arr + static_cast<std::uintptr_t>(b) * 16u);
            const auto str_ptr = raw_str & ~std::uintptr_t(1u);
            if (!is_canon_ptr(str_ptr)) continue;

            BoneMatchRow& row = out_rows[out_count];
            const auto* src = reinterpret_cast<const char*>(str_ptr);
            uint32_t k = 0;
            for (; k + 1u < sizeof(row.name) && src[k] != '\0'; ++k) {
                row.name[k] = src[k];
            }
            row.name[k] = '\0';
            if (k == 0u) continue;
            row.handle = h;
            ++out_count;
        }
        return out_count > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0;
        return false;
    }
}

std::string to_lower_ascii(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

uint64_t match_bone_handle(const BoneMatchRow* rows, uint32_t count, const std::string& query) {
    if (!rows || count == 0u || query.empty()) return 0ULL;
    const std::string q = to_lower_ascii(query);

    // Pass 1: exact case-insensitive match.
    for (uint32_t i = 0; i < count; ++i) {
        if (to_lower_ascii(rows[i].name) == q) return rows[i].handle;
    }
    // Pass 2: direct substring match.
    for (uint32_t i = 0; i < count; ++i) {
        if (to_lower_ascii(rows[i].name).find(q) != std::string::npos) return rows[i].handle;
    }

    // Pass 3: semantic alias list for common body regions.
    struct AliasGroup {
        const char* key;
        const char* pats[5];
    };
    static constexpr AliasGroup kAliases[] = {
        {"head",      {"head", "neck", nullptr, nullptr, nullptr}},
        {"torso",     {"spine2", "spine1", "chest", "torso", "spine"}},
        {"chest",     {"spine2", "chest", "spine1", "spine", nullptr}},
        {"pelvis",    {"pelvis", "hips", "root", nullptr, nullptr}},
        {"hips",      {"pelvis", "hips", "root", nullptr, nullptr}},
        {"l_arm",     {"l upperarm", "l_upperarm", "l forearm", "leftarm", "l clavicle"}},
        {"left_arm",  {"l upperarm", "l_upperarm", "l forearm", "leftarm", "l clavicle"}},
        {"r_arm",     {"r upperarm", "r_upperarm", "r forearm", "rightarm", "r clavicle"}},
        {"right_arm", {"r upperarm", "r_upperarm", "r forearm", "rightarm", "r clavicle"}},
        {"l_hand",    {"l hand", "l_hand", "lefthand", "l forearm", nullptr}},
        {"left_hand", {"l hand", "l_hand", "lefthand", "l forearm", nullptr}},
        {"r_hand",    {"r hand", "r_hand", "righthand", "r forearm", nullptr}},
        {"right_hand",{"r hand", "r_hand", "righthand", "r forearm", nullptr}},
        {"l_leg",     {"l thigh", "l_thigh", "l calf", "leftleg", nullptr}},
        {"left_leg",  {"l thigh", "l_thigh", "l calf", "leftleg", nullptr}},
        {"r_leg",     {"r thigh", "r_thigh", "r calf", "rightleg", nullptr}},
        {"right_leg", {"r thigh", "r_thigh", "r calf", "rightleg", nullptr}},
        {"l_foot",    {"l foot", "l_foot", "leftfoot", "l calf", nullptr}},
        {"left_foot", {"l foot", "l_foot", "leftfoot", "l calf", nullptr}},
        {"r_foot",    {"r foot", "r_foot", "rightfoot", "r calf", nullptr}},
        {"right_foot",{"r foot", "r_foot", "rightfoot", "r calf", nullptr}},
    };
    for (const auto& group : kAliases) {
        if (q != group.key) continue;
        for (const char* pat : group.pats) {
            if (!pat) break;
            for (uint32_t i = 0; i < count; ++i) {
                if (to_lower_ascii(rows[i].name).find(pat) != std::string::npos) {
                    return rows[i].handle;
                }
            }
        }
    }
    return 0ULL;
}

bool seh_pick_nearest_rd_body(std::uintptr_t reader_inst, std::uintptr_t mgr_addr,
                              const uint64_t* handles, uint32_t count,
                              bool has_point, float px, float py, float pz,
                              uint64_t& out_handle, float (&out_pos)[3], float& out_mass) noexcept {
    out_handle = 0ULL;
    out_mass = 5.0f;
    std::uintptr_t rvt = 0;
    if (!handles || count == 0u || !seh_physics_inst_ready(reader_inst, mgr_addr, rvt)) return false;
    __try {
        const auto fn_get_body = reinterpret_cast<ReaderGetBodyFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x080u));
        const auto fn_mass = reinterpret_cast<ReaderGetBodyMassFn>(
            *reinterpret_cast<const std::uintptr_t*>(rvt + 0x0C8u));
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_get_body))) return false;

        float best_d2 = 1e30f;
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t h = handles[i];
            if (h == 0ULL || h == ~0ULL) continue;
            const auto body = fn_get_body(reader_inst, h);
            if (!is_canon_ptr(body)) continue;
            const auto* p = reinterpret_cast<const float*>(body + 0x30u);
            if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) continue;
            if (!has_point) {
                out_handle = h;
                out_pos[0] = p[0];
                out_pos[1] = p[1];
                out_pos[2] = p[2];
                break;
            }
            const float dx = p[0] - px;
            const float dy = p[1] - py;
            const float dz = p[2] - pz;
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < best_d2) {
                best_d2 = d2;
                out_handle = h;
                out_pos[0] = p[0];
                out_pos[1] = p[1];
                out_pos[2] = p[2];
            }
        }
        if (out_handle != 0ULL && is_canon_ptr(reinterpret_cast<std::uintptr_t>(fn_mass))) {
            const float m = fn_mass(reader_inst, out_handle);
            if (std::isfinite(m) && m > 0.05f && m < 10000.0f) out_mass = m;
        }
        return out_handle != 0ULL;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_handle = 0ULL;
        return false;
    }
}

// --- Live Collision Filter Application ---

int32_t owned_filter_slot(uint32_t layer) noexcept {
    for (uint32_t i = 0; i < kOwnedFilterLayerCount; ++i) {
        if (kOwnedFilterLayers[i] == layer) return static_cast<int32_t>(i);
    }
    return -1;
}

void enable_owned_pair(uint64_t (&bits)[kOwnedFilterLayerCount], uint32_t a, uint32_t b) noexcept {
    const int32_t sa = owned_filter_slot(a);
    const int32_t sb = owned_filter_slot(b);
    if (sa >= 0 && sb >= 0 && a < kNumFilterLayers && b < kNumFilterLayers) {
        bits[sa] |= (1ULL << b);
        bits[sb] |= (1ULL << a);
    }
}

void build_managed_filter_bits(uint64_t (&managed)[kOwnedFilterLayerCount]) noexcept {
    std::memset(managed, 0, sizeof(managed));
    enable_owned_pair(managed, kLayerRagdollDynamicDead, kLayerRagdollDynamicDead);
    enable_owned_pair(managed, kLayerRagdollDynamicDead, kLayerNonBlockRagdollDynamicDead);
    enable_owned_pair(managed, kLayerNonBlockRagdollDynamicDead, kLayerNonBlockRagdollDynamicDead);
    constexpr uint32_t debris[2] = {kLayerNonBlockDebris, kLayerNonBlockDebrisCache};
    constexpr uint32_t ragdolls[3] = {
        kLayerRagdollDynamic, kLayerRagdollDynamicDead, kLayerNonBlockRagdollDynamicDead};
    for (uint32_t a : debris) {
        for (uint32_t b : ragdolls) {
            enable_owned_pair(managed, a, b);
        }
        enable_owned_pair(managed, a, kLayerNonPlayerCharacter);
    }
    enable_owned_pair(managed, kLayerRagdollDynamicDead, kLayerNonPlayerCharacter);
    enable_owned_pair(managed, kLayerNonBlockRagdollDynamicDead, kLayerNonPlayerCharacter);
}

void wake_nearby_collision_bodies() noexcept;

bool apply_collision_filter_matrix(std::string& error) {
    {
        const bool any_now = g_hp.corpse_piling.load(std::memory_order_acquire) ||
                             g_hp.debris_hits_ragdolls.load(std::memory_order_acquire) ||
                             g_hp.debris_hits_npcs.load(std::memory_order_acquire) ||
                             g_hp.corpses_hit_npcs.load(std::memory_order_acquire);
        std::lock_guard<std::mutex> lk(g_hp.filter_mutex);
        if (!any_now && !g_hp.orig_filter_saved) {
            return true;
        }
    }

    if (!ensure_physics_ready(error)) return false;

    bool patched = false;
    {
        std::lock_guard<std::mutex> lk(g_hp.filter_mutex);
        const bool cp = g_hp.corpse_piling.load(std::memory_order_acquire);
        const bool dr = g_hp.debris_hits_ragdolls.load(std::memory_order_acquire);
        const bool dn = g_hp.debris_hits_npcs.load(std::memory_order_acquire);
        const bool cn = g_hp.corpses_hit_npcs.load(std::memory_order_acquire);
        const bool any_enabled = cp || dr || dn || cn;
        if (!any_enabled && !g_hp.orig_filter_saved) {
            return true;
        }

        std::uintptr_t filter_ptr = 0;
        if (!seh_get_collision_filter(g_hp.addr_physics_reader, g_hp.addr_physics_mgr, filter_ptr)) {
            if (!any_enabled) {
                g_hp.orig_filter_saved = false;
                g_hp.saved_filter_ptr = 0;
                return true;
            }
            error = "TtCollisionFilter unavailable from PhysicsWorldReader";
            return false;
        }

        uint64_t managed[kOwnedFilterLayerCount]{};
        build_managed_filter_bits(managed);

        if (!any_enabled) {
            if (g_hp.orig_filter_saved && g_hp.saved_filter_ptr == filter_ptr) {
                uint64_t or_bits[kOwnedFilterLayerCount]{};
                uint64_t clear_bits[kOwnedFilterLayerCount]{};
                for (uint32_t i = 0; i < kOwnedFilterLayerCount; ++i) {
                    clear_bits[i] = managed[i] & ~g_hp.orig_owned_masks[i];
                }
                if (!seh_patch_owned_filter_bits(filter_ptr, or_bits, clear_bits)) {
                    error = "failed restoring TtCollisionFilter bits";
                    return false;
                }
                patched = true;
            }
            g_hp.orig_filter_saved = false;
            g_hp.saved_filter_ptr = 0;
        } else {
            if (!g_hp.orig_filter_saved || g_hp.saved_filter_ptr != filter_ptr) {
                if (!seh_read_owned_filter_masks(filter_ptr, g_hp.orig_owned_masks)) {
                    error = "failed reading TtCollisionFilter baseline masks";
                    return false;
                }
                g_hp.saved_filter_ptr = filter_ptr;
                g_hp.orig_filter_saved = true;
            }

            uint64_t desired[kOwnedFilterLayerCount]{};
            if (cp) {
                enable_owned_pair(desired, kLayerRagdollDynamicDead, kLayerRagdollDynamicDead);
                enable_owned_pair(desired, kLayerRagdollDynamicDead, kLayerNonBlockRagdollDynamicDead);
                enable_owned_pair(desired, kLayerNonBlockRagdollDynamicDead, kLayerNonBlockRagdollDynamicDead);
            }
            if (dr) {
                constexpr uint32_t debris[2] = {kLayerNonBlockDebris, kLayerNonBlockDebrisCache};
                constexpr uint32_t ragdolls[3] = {
                    kLayerRagdollDynamic, kLayerRagdollDynamicDead, kLayerNonBlockRagdollDynamicDead};
                for (uint32_t a : debris) {
                    for (uint32_t b : ragdolls) {
                        enable_owned_pair(desired, a, b);
                    }
                }
            }
            if (dn) {
                enable_owned_pair(desired, kLayerNonBlockDebris, kLayerNonPlayerCharacter);
                enable_owned_pair(desired, kLayerNonBlockDebrisCache, kLayerNonPlayerCharacter);
            }
            if (cn) {
                enable_owned_pair(desired, kLayerRagdollDynamicDead, kLayerNonPlayerCharacter);
                enable_owned_pair(desired, kLayerNonBlockRagdollDynamicDead, kLayerNonPlayerCharacter);
            }

            uint64_t or_bits[kOwnedFilterLayerCount]{};
            uint64_t clear_bits[kOwnedFilterLayerCount]{};
            for (uint32_t i = 0; i < kOwnedFilterLayerCount; ++i) {
                or_bits[i] = desired[i] & ~g_hp.orig_owned_masks[i];
                clear_bits[i] = (managed[i] & ~desired[i]) & ~g_hp.orig_owned_masks[i];
            }

            if (!seh_patch_owned_filter_bits(filter_ptr, or_bits, clear_bits)) {
                error = "failed updating TtCollisionFilter bits";
                return false;
            }
            patched = true;
        }
    }
    if (patched) {
        wake_nearby_collision_bodies();
    }
    return true;
}

void restore_collision_filter_matrix() noexcept {
    bool patched = false;
    {
        std::lock_guard<std::mutex> lk(g_hp.filter_mutex);
        if (!g_hp.orig_filter_saved || !g_hp.addr_physics_reader || !g_hp.addr_physics_mgr) {
            g_hp.orig_filter_saved = false;
            g_hp.saved_filter_ptr = 0;
            return;
        }
        std::uintptr_t cur_filter = 0;
        if (seh_get_collision_filter(g_hp.addr_physics_reader, g_hp.addr_physics_mgr, cur_filter) &&
            cur_filter == g_hp.saved_filter_ptr) {
            uint64_t managed[kOwnedFilterLayerCount]{};
            build_managed_filter_bits(managed);
            uint64_t or_bits[kOwnedFilterLayerCount]{};
            uint64_t clear_bits[kOwnedFilterLayerCount]{};
            for (uint32_t i = 0; i < kOwnedFilterLayerCount; ++i) {
                clear_bits[i] = managed[i] & ~g_hp.orig_owned_masks[i];
            }
            patched = seh_patch_owned_filter_bits(cur_filter, or_bits, clear_bits);
        }
        g_hp.orig_filter_saved = false;
        g_hp.saved_filter_ptr = 0;
    }
    if (patched) {
        wake_nearby_collision_bodies();
    }
}

// --- Human Bowling Actor Scan & NPC Safety Guards ---

bool seh_read_actor_world_pos(const ActorOffsets& offs, std::uintptr_t actor,
                              double (&out_pos)[3]) noexcept {
    out_pos[0] = out_pos[1] = out_pos[2] = 0.0;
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
        std::memcpy(raw, reinterpret_cast<const void*>(tsync + offs.off_tsync_snap), sizeof(raw));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    const char* reason = nullptr;
    return compute_world_position(raw, static_cast<std::size_t>(offs.off_tsync_rel), out_pos, reason);
}

void wake_nearby_collision_bodies() noexcept {
    if (!g_hp.addr_physics_world || !g_hp.addr_physics_mgr || !g_hp.addr_floating_origin) return;
    if (!g_hp.actor_offs.resolved) {
        SrwExclusiveGuard lk(g_hp.init_lock);
        resolve_actor_offsets_locked();
    }
    if (!g_hp.actor_offs.valid) return;
    std::uintptr_t player_actor = 0, player_comps = 0;
    uint32_t player_key = 0;
    if (!seh_read_controlled_actor(g_hp.actor_offs, player_actor, player_key, player_comps)) return;
    double world_pos[3]{};
    if (!seh_read_actor_world_pos(g_hp.actor_offs, player_actor, world_pos)) return;
    float ox = 0.0f, oy = 0.0f, oz = 0.0f;
    if (!seh_read_floating_origin(g_hp.addr_floating_origin, ox, oy, oz)) return;
    seh_activate_aabb_around(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                             static_cast<float>(world_pos[0]) - ox,
                             static_cast<float>(world_pos[1]) - oy,
                             static_cast<float>(world_pos[2]) - oz,
                             45.0f);
}

bool seh_collect_client_actors(const ActorOffsets& offs, std::uintptr_t skip_actor,
                               std::uintptr_t (&out_actors)[kMaxBowlingCandidates],
                               uint32_t& out_count) noexcept {
    out_count = 0;
    if (!offs.valid || !offs.off_reg || !offs.off_reg_actors || !offs.off_reg_count) return false;
    __try {
        const auto world = *reinterpret_cast<const std::uintptr_t*>(offs.world_g);
        if (!is_canon_ptr(world)) return false;
        const auto am = *reinterpret_cast<const std::uintptr_t*>(world + offs.off_am);
        if (!is_canon_ptr(am)) return false;
        const auto reg = *reinterpret_cast<const std::uintptr_t*>(am + offs.off_reg);
        if (!is_canon_ptr(reg)) return false;

        auto try_add = [&](std::uintptr_t a) noexcept {
            if (!is_canon_aligned8(a) || a == skip_actor || out_count >= kMaxBowlingCandidates) return;
            for (uint32_t k = 0; k < out_count; ++k) {
                if (out_actors[k] == a) return;
            }
            out_actors[out_count++] = a;
        };

        auto scan_flat = [&](std::uintptr_t arr, uint32_t cnt) noexcept {
            if (!is_canon_aligned8(arr) || cnt == 0u) return;
            const uint32_t n = (std::min)(cnt, kMaxBowlingCandidates);
            for (uint32_t i = 0; i < n && out_count < kMaxBowlingCandidates; ++i) {
                const auto a = *reinterpret_cast<const std::uintptr_t*>(
                    arr + static_cast<std::uintptr_t>(i) * sizeof(std::uintptr_t));
                if (a) try_add(a);
            }
        };

        if (offs.off_reg_actors == 0x48u && offs.off_reg_count == 0x50u) {
            const auto npc_arr = *reinterpret_cast<const std::uintptr_t*>(reg + 0x58u);
            const auto npc_cnt = *reinterpret_cast<const uint32_t*>(reg + 0x60u);
            scan_flat(npc_arr, npc_cnt);

            const auto t0_arr = *reinterpret_cast<const std::uintptr_t*>(reg + 0x28u);
            const auto t0_cnt = *reinterpret_cast<const uint32_t*>(reg + 0x30u);
            scan_flat(t0_arr, t0_cnt);
        }
        const auto main_arr = *reinterpret_cast<const std::uintptr_t*>(reg + offs.off_reg_actors);
        const auto main_cnt = *reinterpret_cast<const uint32_t*>(reg + offs.off_reg_count);
        scan_flat(main_arr, main_cnt);

        // Master hash map fallback at reg+0x88..+0xA0 when flat arrays are empty.
        if (out_count == 0u && offs.off_reg_actors == 0x48u && offs.off_reg_count == 0x50u) {
            const auto bucket_cap = *reinterpret_cast<const uint32_t*>(reg + 0x88u);
            const auto item_cnt = *reinterpret_cast<const uint32_t*>(reg + 0x8Cu);
            const auto buckets = *reinterpret_cast<const std::uintptr_t*>(reg + 0x98u);
            const auto ptr_array = *reinterpret_cast<const std::uintptr_t*>(reg + 0xA0u);
            if (bucket_cap > 0u && bucket_cap <= 8192u && item_cnt > 0u &&
                is_canon_aligned8(buckets) && is_canon_aligned8(ptr_array)) {
                const uint32_t max_b = (std::min)(bucket_cap, 4096u);
                for (uint32_t b = 0; b < max_b && out_count < kMaxBowlingCandidates; ++b) {
                    const std::uintptr_t bp = buckets + static_cast<std::uintptr_t>(b) * 0x100u;
                    const uint32_t bcnt = *reinterpret_cast<const uint32_t*>(bp);
                    if (bcnt == 0u) continue;
                    const uint32_t bn = (std::min)(bcnt, 31u);
                    for (uint32_t e = 0; e < bn && out_count < kMaxBowlingCandidates; ++e) {
                        const uint32_t idx = *reinterpret_cast<const uint32_t*>(
                            bp + static_cast<std::uintptr_t>(e) * 8u + 0x0Cu);
                        if (idx >= 262144u) continue;
                        const auto node = *reinterpret_cast<const std::uintptr_t*>(
                            ptr_array + static_cast<std::uintptr_t>(idx) * sizeof(std::uintptr_t));
                        if (!is_canon_aligned8(node)) continue;
                        const auto a = *reinterpret_cast<const std::uintptr_t*>(node + 0x08u);
                        if (a) try_add(a);
                    }
                }
            }
        }
        return out_count > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0;
        return false;
    }
}

bool seh_is_eligible_bowling_npc(const ActorOffsets& offs, std::uintptr_t actor,
                                 uint32_t player_key, uint32_t& out_key) noexcept {
    out_key = 0;
    if (!offs.valid || !is_canon_aligned8(actor) || offs.off_dead_flag < 1u) return false;
    __try {
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(actor);
        if (vt != offs.vt_cn && vt != offs.vt_cc) return false;
        const uint32_t key = *reinterpret_cast<const uint32_t*>(actor + offs.off_ak);
        if (key == 0u || key == player_key) return false;
        const auto comps = *reinterpret_cast<const std::uintptr_t*>(actor + offs.off_comp);
        if (!is_canon_ptr(comps)) return false;

        // Status: must be living and not in fatal bleedout.
        const auto status_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x20u);
        if (!is_canon_ptr(status_comp)) return false;
        const uint8_t dead = *reinterpret_cast<const uint8_t*>(status_comp + offs.off_dead_flag);
        const uint8_t fatal = *reinterpret_cast<const uint8_t*>(status_comp + offs.off_dead_flag - 1u);
        if (dead != 0u || fatal != 0u) return false;

        // Skip actors in grab/catch (+0x28 catcher, +0x38 target, +0x44 sub-state) or already falling.
        const auto catch_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x70u);
        if (is_canon_ptr(catch_comp) &&
            (*reinterpret_cast<const uint32_t*>(catch_comp + 0x28u) != 0u ||
             *reinterpret_cast<const uint32_t*>(catch_comp + 0x38u) != 0u ||
             *reinterpret_cast<const uint32_t*>(catch_comp + 0x44u) != 0u)) {
            return false;
        }
        const auto act_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x58u);
        if (is_canon_ptr(act_comp) &&
            *reinterpret_cast<const uint8_t*>(act_comp + 0x4CEu) != 0u) {
            return false;
        }

        // Skip Vehicle actors ([[actor + 0x88] + 0x01] == 7) and mounted actors
        // ([comps + 0x48] -> [+0x18] -> *(uint32_t*)(+0x10) != 0).
        const auto actor_info = *reinterpret_cast<const std::uintptr_t*>(actor + 0x88u);
        if (is_canon_ptr(actor_info) &&
            *reinterpret_cast<const uint8_t*>(actor_info + 0x01u) == 7u) {
            return false;
        }
        const auto ride_comp = *reinterpret_cast<const std::uintptr_t*>(comps + 0x48u);
        if (is_canon_ptr(ride_comp)) {
            const auto ride_inner = *reinterpret_cast<const std::uintptr_t*>(ride_comp + 0x18u);
            if (is_canon_ptr(ride_inner) &&
                *reinterpret_cast<const uint32_t*>(ride_inner + 0x10u) != 0u) {
                return false;
            }
        }
        if (offs.cutscene.ready()) {
            uint64_t ch = 0;
            if (bsx::cutscene::seh_cutscene_handle(offs.cutscene, actor, ch) && ch != 0ULL) return false;
        }

        // Skip boss actors.
        if (is_canon_ptr(offs.addr_char_static_table) && offs.fn_char_static_lookup) {
            const auto table = *reinterpret_cast<const std::uintptr_t*>(offs.addr_char_static_table);
            if (is_canon_ptr(table)) {
                const uint16_t char_id = *reinterpret_cast<const uint16_t*>(status_comp + 0x30u);
                const auto info = reinterpret_cast<std::uintptr_t>(
                    offs.fn_char_static_lookup(table, char_id));
                if (is_canon_ptr(info) &&
                    *reinterpret_cast<const uint8_t*>(info + 0x22u) == 1u) {
                    return false;
                }
            }
        }

        out_key = key;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_key = 0;
        return false;
    }
}

bool check_and_arm_bowling_cooldown(uint32_t actor_key, uint64_t now_ms) noexcept {
    constexpr uint64_t kCooldownMs = 2500ULL;
    std::lock_guard<std::mutex> lk(g_hp.bowling_cooldown_mutex);
    for (auto& e : g_hp.bowling_cooldowns) {
        if (e.actor_key == actor_key) {
            if (now_ms >= e.last_ms && (now_ms - e.last_ms) < kCooldownMs) {
                return false;
            }
            e.last_ms = now_ms;
            return true;
        }
    }
    CooldownEntry& slot = g_hp.bowling_cooldowns[g_hp.bowling_cooldown_cursor % kMaxBowlingCooldowns];
    g_hp.bowling_cooldown_cursor = (g_hp.bowling_cooldown_cursor + 1u) % kMaxBowlingCooldowns;
    slot.actor_key = actor_key;
    slot.last_ms = now_ms;
    return true;
}

bool ragdoll_owners_known() noexcept {
    return is_canon_ptr(g_hp.ragdoll_type_id_addr) && g_hp.fn_find_comp_entry && g_hp.fn_cast_phys_owner;
}

// Finds the actor's bodies among the projectiles and says whose they are. Returns how many it found.
uint32_t claim_ragdoll_bodies(std::uintptr_t actor, FastProjectile* projectiles, uint32_t count) noexcept {
    std::uintptr_t comps = 0, ctrl = 0, rd = 0;
    std::uintptr_t bodies[128]{};
    uint32_t body_count = 0;
    float speed = 0.0f;
    if (!seh_read_ptr(actor + g_hp.actor_offs.off_comp, comps) ||
        !seh_resolve_ragdoll_controller_from_comps(
            comps, g_hp.ragdoll_sub1_off, g_hp.ragdoll_sub2_off, g_hp.ragdoll_type_id_addr,
            g_hp.fn_find_comp_entry, g_hp.fn_cast_phys_owner, ctrl) ||
        !seh_read_ctrl_ragdoll_instance(ctrl, rd) ||
        !seh_read_rd_bodies(g_hp.addr_physics_reader, g_hp.addr_physics_mgr, rd, bodies, body_count, speed)) {
        return 0;
    }
    const bool dead = seh_comps_dead_or_fatal(g_hp.actor_offs, comps);
    uint32_t claimed = 0;
    for (uint32_t i = 0; i < count; ++i) {
        FastProjectile& p = projectiles[i];
        if (p.flying.owner != 0u || std::find(bodies, bodies + body_count, p.body) == bodies + body_count) continue;
        p.flying.owner = actor;
        p.flying.owner_dead = dead;
        p.flying.owner_speed = speed;
        ++claimed;
    }
    return claimed;
}

void tick_antigrav_restorations(uint64_t now_ms) noexcept {
    if (g_hp.antigrav_active_count.load(std::memory_order_acquire) == 0u) return;
    std::vector<AntigravEntry> expired;
    {
        std::lock_guard<std::mutex> lk(g_hp.antigrav_mutex);
        auto it = g_hp.antigrav_entries.begin();
        while (it != g_hp.antigrav_entries.end()) {
            if (now_ms >= it->expire_ms) {
                expired.push_back(*it);
                it = g_hp.antigrav_entries.erase(it);
            } else {
                ++it;
            }
        }
        g_hp.antigrav_active_count.store(static_cast<uint32_t>(g_hp.antigrav_entries.size()),
                                         std::memory_order_release);
    }
    if (!expired.empty() && g_hp.addr_physics_reader && g_hp.addr_physics_world && g_hp.addr_physics_mgr) {
        seh_restore_antigrav_handles(g_hp.addr_physics_reader, g_hp.addr_physics_world,
                                     g_hp.addr_physics_mgr, expired.data(),
                                     static_cast<uint32_t>(expired.size()));
    }
}

void tick_human_bowling(uint64_t now_ms) noexcept {
    const float threshold = g_hp.bowling_trip_threshold.load(std::memory_order_acquire);
    if (threshold <= 0.0f) return;

    const uint64_t prev_ms = g_hp.last_bowling_ms.load(std::memory_order_acquire);
    if (prev_ms != 0ULL && now_ms >= prev_ms && (now_ms - prev_ms) < 33ULL) return;
    g_hp.last_bowling_ms.store(now_ms, std::memory_order_release);

    if (!g_hp.addr_physics_reader || !g_hp.addr_physics_mgr || !g_hp.addr_floating_origin || !g_hp.actor_offs.valid) return;

    std::uintptr_t player_actor = 0, player_comps = 0;
    uint32_t player_key = 0;
    if (!seh_read_controlled_actor(g_hp.actor_offs, player_actor, player_key, player_comps)) return;
    double player_pos[3]{};
    if (!seh_read_actor_world_pos(g_hp.actor_offs, player_actor, player_pos)) return;

    float orig_x = 0.0f, orig_y = 0.0f, orig_z = 0.0f;
    if (!seh_read_floating_origin(g_hp.addr_floating_origin, orig_x, orig_y, orig_z)) return;
    const float h_px = static_cast<float>(player_pos[0]) - orig_x;
    const float h_py = static_cast<float>(player_pos[1]) - orig_y;
    const float h_pz = static_cast<float>(player_pos[2]) - orig_z;

    QueriedBody bodies[kMaxQueryBodies]{};
    uint32_t body_count = 0;
    if (!seh_query_dynamic_bodies(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                                  h_px, h_py, h_pz,
                                  25.0f, true, true, true,
                                  bodies, kMaxQueryBodies, body_count) ||
        body_count == 0u) {
        return;
    }

    seh_read_body_kinematics(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                             bodies, body_count, true, false, false);

    const float thresh_sq = threshold * threshold;
    FastProjectile projectiles[kMaxBowlingProjectiles]{};
    uint32_t proj_count = 0;
    for (uint32_t i = 0; i < body_count && proj_count < kMaxBowlingProjectiles; ++i) {
        if (!bodies[i].has_vel) continue;
        const float vx = bodies[i].vel[0];
        const float vy = bodies[i].vel[1];
        const float vz = bodies[i].vel[2];
        const float spd_sq = vx * vx + vy * vy + vz * vz;
        if (!std::isfinite(spd_sq) || spd_sq < thresh_sq || spd_sq > (250.0f * 250.0f)) continue;
        FastProjectile& p = projectiles[proj_count++];
        p.pos[0] = bodies[i].pos[0] + orig_x;
        p.pos[1] = bodies[i].pos[1] + orig_y;
        p.pos[2] = bodies[i].pos[2] + orig_z;
        p.vel[0] = vx;
        p.vel[1] = vy;
        p.vel[2] = vz;
        p.speed = std::sqrt(spd_sq);
        p.body = bodies[i].body;
        p.flying.ragdoll = is_ragdoll_layer(bodies[i].layer);
    }
    if (proj_count == 0u) return;

    std::uintptr_t candidates[kMaxBowlingCandidates]{};
    uint32_t cand_count = 0;
    if (!seh_collect_client_actors(g_hp.actor_offs, player_actor, candidates, cand_count) ||
        cand_count == 0u) {
        return;
    }

    // Bodies are looked for around the player, so an owner may stand a little further away.
    const bool owners_known = ragdoll_owners_known();
    if (owners_known) {
        constexpr double kOwnerRange = 40.0;
        uint32_t unclaimed = proj_count - claim_ragdoll_bodies(player_actor, projectiles, proj_count);
        for (uint32_t i = 0; i < cand_count && unclaimed > 0u; ++i) {
            double opos[3]{};
            if (!seh_read_actor_world_pos(g_hp.actor_offs, candidates[i], opos)) continue;
            const double dx = opos[0] - player_pos[0];
            const double dy = opos[1] - player_pos[1];
            const double dz = opos[2] - player_pos[2];
            if ((dx * dx + dy * dy + dz * dz) > (kOwnerRange * kOwnerRange)) continue;
            unclaimed -= claim_ragdoll_bodies(candidates[i], projectiles, proj_count);
        }
    }

    uint32_t tripped_this_tick = 0;
    constexpr float kHitHorizSq = 1.15f * 1.15f;
    for (uint32_t i = 0; i < cand_count && tripped_this_tick < 4u; ++i) {
        double npos[3]{};
        if (!seh_read_actor_world_pos(g_hp.actor_offs, candidates[i], npos)) continue;

        const double pdx = npos[0] - player_pos[0];
        const double pdy = npos[1] - player_pos[1];
        const double pdz = npos[2] - player_pos[2];
        if ((pdx * pdx + pdy * pdy + pdz * pdz) > (26.0 * 26.0)) continue;

        int32_t hit_proj = -1;
        for (uint32_t j = 0; j < proj_count; ++j) {
            const float dx = projectiles[j].pos[0] - static_cast<float>(npos[0]);
            const float dz = projectiles[j].pos[2] - static_cast<float>(npos[2]);
            if ((dx * dx + dz * dz) > kHitHorizSq) continue;
            const float dy = projectiles[j].pos[1] - static_cast<float>(npos[1]);
            if (dy < -0.35f || dy > 2.15f) continue;
            if (!detail::knocks_over(projectiles[j].flying, candidates[i], player_actor, owners_known, threshold)) continue;
            hit_proj = static_cast<int32_t>(j);
            break;
        }
        if (hit_proj < 0) continue;

        uint32_t npc_key = 0;
        if (!seh_is_eligible_bowling_npc(g_hp.actor_offs, candidates[i], player_key, npc_key)) continue;
        if (!check_and_arm_bowling_cooldown(npc_key, now_ms)) continue;

        const FastProjectile& fp = projectiles[hit_proj];
        float hx = fp.vel[0];
        float hz = fp.vel[2];
        float hlen = std::sqrt(hx * hx + hz * hz);
        if (hlen > 1e-4f) {
            hx /= hlen;
            hz /= hlen;
        } else {
            const float fx = static_cast<float>(npos[0]) - fp.pos[0];
            const float fz = static_cast<float>(npos[2]) - fp.pos[2];
            const float flen = std::sqrt(fx * fx + fz * fz);
            if (flen > 1e-4f) {
                hx = fx / flen;
                hz = fz / flen;
            } else {
                hx = 0.0f;
                hz = 1.0f;
            }
        }
        const float imp = std::clamp(fp.speed * 0.65f, 3.5f, 14.0f);
        blood_physics_runtime::LivingFallRequest req{};
        req.actor_key = npc_key;
        req.client_actor = candidates[i];
        req.ix = hx * imp;
        req.iy = 0.35f * imp;
        req.iz = hz * imp;
        req.cliff_fall = true;
        req.bowling = true;

        std::string ignored_err;
        if (blood_physics_runtime::trigger_living_fall(req, ignored_err)) ++tripped_this_tick;
    }
}

std::uintptr_t resolve_ctrl_for_target(uint32_t actor_key, std::uintptr_t actor_addr,
                                       bool prefer_key,
                                       bool* out_dead_or_fatal = nullptr) noexcept {
    if (out_dead_or_fatal) *out_dead_or_fatal = false;
    std::uintptr_t ctrl = 0;
    if (prefer_key && actor_key != 0u) {
        (void)seh_resolve_ctrl_by_actor_key(
            g_hp.actor_offs, actor_key, g_hp.ragdoll_sub1_off, g_hp.ragdoll_sub2_off,
            g_hp.ragdoll_type_id_addr, g_hp.fn_find_comp_entry,
            g_hp.fn_cast_phys_owner, ctrl, out_dead_or_fatal);
        if (ctrl) return ctrl;
    }
    if (is_canon_ptr(actor_addr)) {
        std::uintptr_t comps = 0;
        if (seh_read_ptr(actor_addr + g_hp.actor_offs.off_comp, comps)) {
            if (out_dead_or_fatal) {
                *out_dead_or_fatal = seh_comps_dead_or_fatal(g_hp.actor_offs, comps);
            }
            (void)seh_resolve_ragdoll_controller_from_comps(
                comps, g_hp.ragdoll_sub1_off, g_hp.ragdoll_sub2_off,
                g_hp.ragdoll_type_id_addr, g_hp.fn_find_comp_entry,
                g_hp.fn_cast_phys_owner, ctrl);
            if (ctrl) return ctrl;
        }
    }
    if (!prefer_key && actor_key != 0u) {
        (void)seh_resolve_ctrl_by_actor_key(
            g_hp.actor_offs, actor_key, g_hp.ragdoll_sub1_off, g_hp.ragdoll_sub2_off,
            g_hp.ragdoll_type_id_addr, g_hp.fn_find_comp_entry,
            g_hp.fn_cast_phys_owner, ctrl, out_dead_or_fatal);
        if (ctrl) return ctrl;
    }
    if (actor_addr == 0u && actor_key == 0u) {
        std::uintptr_t p_actor = 0, p_comps = 0;
        uint32_t p_key = 0;
        if (seh_read_controlled_actor(g_hp.actor_offs, p_actor, p_key, p_comps)) {
            if (out_dead_or_fatal) {
                *out_dead_or_fatal = seh_comps_dead_or_fatal(g_hp.actor_offs, p_comps);
            }
            (void)seh_resolve_ragdoll_controller_from_comps(
                p_comps, g_hp.ragdoll_sub1_off, g_hp.ragdoll_sub2_off,
                g_hp.ragdoll_type_id_addr, g_hp.fn_find_comp_entry,
                g_hp.fn_cast_phys_owner, ctrl);
        }
    }
    return ctrl;
}

bool apply_bone_impulse_to_live_rd(std::uintptr_t rd, const std::string& bone_name,
                                   bool has_world_point, float px, float py, float pz,
                                   float nx, float ny, float nz, float eff_mag,
                                   bool spinless, std::string& error) {
    uint64_t all_handles[128]{};
    uint32_t num_handles = 0;
    if (!seh_read_rd_handles(rd, all_handles, num_handles) || num_handles == 0u) {
        return false;
    }

    // Phase 1: resolve bone/body handle and position via Reader.
    uint64_t target_handle = 0ULL;
    float body_pos[3]{};
    float body_mass = 5.0f;

    if (!bone_name.empty()) {
        BoneMatchRow rows[128]{};
        uint32_t row_count = 0;
        if (seh_read_skeleton_bones(rd, rows, 128u, row_count)) {
            target_handle = match_bone_handle(rows, row_count, bone_name);
        }
        if (target_handle != 0ULL &&
            !seh_read_body_pos_and_mass(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                                        target_handle, body_pos, body_mass)) {
            target_handle = 0ULL;
        }
    }
    float hpx = px, hpy = py, hpz = pz;
    bool have_havok_point = false;
    if (has_world_point) {
        std::string orig_err;
        have_havok_point = world_to_havok(px, py, pz, hpx, hpy, hpz, orig_err);
    }
    if (target_handle == 0ULL) {
        (void)seh_pick_nearest_rd_body(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                                       all_handles, num_handles,
                                       have_havok_point, hpx, hpy, hpz,
                                       target_handle, body_pos, body_mass);
    }
    if (target_handle == 0ULL) {
        return false;
    }

    // Phase 2: apply impulse via Writer after Reader pass completes.
    const float imp[3] = {nx * eff_mag, ny * eff_mag, nz * eff_mag};
    bool ok = false;
    if (spinless) {
        ok = seh_apply_linear_impulse_single(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                                             target_handle, imp);
        if (ok) {
            seh_zero_angular_vel_handles(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                                         all_handles, num_handles);
        }
    } else {
        float app_pos[3] = {body_pos[0], body_pos[1], body_pos[2]};
        if (have_havok_point) {
            app_pos[0] = body_pos[0] + std::clamp(hpx - body_pos[0], -0.5f, 0.5f);
            app_pos[1] = body_pos[1] + std::clamp(hpy - body_pos[1], -0.5f, 0.5f);
            app_pos[2] = body_pos[2] + std::clamp(hpz - body_pos[2], -0.5f, 0.5f);
        } else {
            app_pos[1] += 0.08f;
        }
        ok = seh_apply_point_impulse_single(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                                            target_handle, imp, app_pos);
    }
    if (!ok) {
        error = "PhysicsWorldWriter impulse call failed";
        return false;
    }
    g_hp.bone_impulses_applied.fetch_add(1u, std::memory_order_relaxed);
    return true;
}

void tick_pending_bone_impulses(uint64_t now_ms) noexcept {
    if (g_hp.pending_bone_impulse_count.load(std::memory_order_acquire) == 0u) return;
    if (!g_hp.addr_physics_world || !g_hp.addr_physics_reader || !g_hp.addr_physics_mgr ||
        !g_hp.actor_offs.valid) {
        return;
    }
    std::vector<PendingBoneImpulse> ready;
    {
        std::lock_guard<std::mutex> lk(g_hp.pending_bone_mutex);
        auto it = g_hp.pending_bone_impulses.begin();
        while (it != g_hp.pending_bone_impulses.end()) {
            const uint64_t age_ms = (now_ms >= it->created_ms) ? (now_ms - it->created_ms) : 0ULL;
            if (age_ms > 900ULL) {
                it = g_hp.pending_bone_impulses.erase(it);
                continue;
            }
            bool dead_or_fatal = false;
            const std::uintptr_t ctrl = resolve_ctrl_for_target(
                it->actor_key, it->actor_key != 0u ? 0u : it->actor_addr, true, &dead_or_fatal);
            if (!ctrl || (it->living_only && dead_or_fatal)) {
                it = g_hp.pending_bone_impulses.erase(it);
                continue;
            }
            std::uintptr_t rd = 0;
            bool pending = false;
            bool all_kf = false;
            const bool has_rd = seh_read_ctrl_ragdoll_instance(ctrl, rd);
            (void)seh_read_ctrl_state_flags(ctrl, pending, all_kf);
            if (!has_rd || pending || (all_kf && age_ms < 120ULL)) {
                ++it;
                continue;
            }
            if (it->wait_frames > 0u) {
                --it->wait_frames;
                ++it;
                continue;
            }
            ready.push_back(std::move(*it));
            it = g_hp.pending_bone_impulses.erase(it);
        }
        g_hp.pending_bone_impulse_count.store(
            static_cast<uint32_t>(g_hp.pending_bone_impulses.size()),
            std::memory_order_release);
    }
    for (const auto& job : ready) {
        bool dead_or_fatal = false;
        const std::uintptr_t ctrl = resolve_ctrl_for_target(
            job.actor_key, job.actor_key != 0u ? 0u : job.actor_addr, true, &dead_or_fatal);
        std::uintptr_t rd = 0;
        if (!ctrl || (job.living_only && dead_or_fatal) || !seh_read_ctrl_ragdoll_instance(ctrl, rd)) continue;
        std::string ignored;
        (void)apply_bone_impulse_to_live_rd(
            rd, job.bone_name, job.has_world_point, job.px, job.py, job.pz,
            job.nx, job.ny, job.nz, job.eff_mag, job.spinless, ignored);
    }
}

}  // namespace

// --- Public API Implementation ---

bool blast_bodies(float cx, float cy, float cz, float radius, float strength,
                  float upward, float max_vel, bool affect_debris, bool affect_ragdolls,
                  uint32_t& out_count, std::string& error) {
    out_count = 0;
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cz) ||
        !std::isfinite(radius) || !std::isfinite(strength) ||
        !std::isfinite(upward) || !std::isfinite(max_vel)) {
        error = "blast_bodies arguments must be finite";
        return false;
    }
    if (!affect_debris && !affect_ragdolls) return true;
    if (!ensure_physics_ready(error)) return false;

    const float eff_radius = std::clamp(radius, 0.5f, 150.0f);
    const float eff_strength = std::clamp(strength, -200.0f, 200.0f);
    const float eff_upward = std::clamp(upward, -100.0f, 150.0f);
    const float eff_max_vel = std::clamp(max_vel, 1.0f, 250.0f);

    float hx = 0.0f, hy = 0.0f, hz = 0.0f;
    if (!world_to_havok(cx, cy, cz, hx, hy, hz, error)) return false;

    // Phase 1: read-only AABB query -> sphere & dynamic filter (Havok local space).
    QueriedBody bodies[kMaxQueryBodies]{};
    uint32_t found = 0;
    if (!seh_query_dynamic_bodies(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                                  hx, hy, hz, eff_radius,
                                  affect_debris, affect_ragdolls, false,
                                  bodies, kMaxQueryBodies, found)) {
        error = "PhysicsWorldReader::queryAabb failed";
        return false;
    }
    if (found == 0u) return true;

    seh_read_body_kinematics(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                             bodies, found, true, false, true);

    // Phase 2: PhysicsWorldWriter mutations after Read pass finishes.
    uint32_t applied = 0;
    if (!seh_apply_blast_write_phase(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                                     bodies, found, hx, hy, hz, eff_radius,
                                     eff_strength, eff_upward, eff_max_vel, applied)) {
        error = "PhysicsWorldWriter blast write phase failed";
        return false;
    }
    out_count = applied;
    g_hp.bodies_blasted.fetch_add(applied, std::memory_order_relaxed);
    return true;
}

bool vortex_step(float cx, float cy, float cz, float radius, float pull, float swirl,
                 float lift, float max_vel, uint32_t& out_count, std::string& error) {
    out_count = 0;
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cz) ||
        !std::isfinite(radius) || !std::isfinite(pull) || !std::isfinite(swirl) ||
        !std::isfinite(lift) || !std::isfinite(max_vel)) {
        error = "vortex_step arguments must be finite";
        return false;
    }
    if (!ensure_physics_ready(error)) return false;

    const float eff_radius = std::clamp(radius, 0.5f, 150.0f);
    const float eff_pull = std::clamp(pull, -150.0f, 150.0f);
    const float eff_swirl = std::clamp(swirl, -150.0f, 150.0f);
    const float eff_lift = std::clamp(lift, -100.0f, 100.0f);
    const float eff_max_vel = std::clamp(max_vel, 1.0f, 200.0f);

    float hx = 0.0f, hy = 0.0f, hz = 0.0f;
    if (!world_to_havok(cx, cy, cz, hx, hy, hz, error)) return false;

    const uint64_t now_ms = steady_ms_now();
    const uint64_t prev_ms = g_hp.last_vortex_ms.exchange(now_ms, std::memory_order_acq_rel);
    float dt = 1.0f / 30.0f;
    if (prev_ms != 0ULL && now_ms > prev_ms) {
        dt = std::clamp(static_cast<float>(now_ms - prev_ms) / 1000.0f, 1.0f / 120.0f, 1.0f / 15.0f);
    }

    QueriedBody bodies[kMaxQueryBodies]{};
    uint32_t found = 0;
    if (!seh_query_dynamic_bodies(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                                  hx, hy, hz, eff_radius, true, true, false,
                                  bodies, kMaxQueryBodies, found)) {
        error = "PhysicsWorldReader::queryAabb failed";
        return false;
    }
    if (found == 0u) return true;

    seh_read_body_kinematics(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                             bodies, found, true, false, false);

    uint32_t applied = 0;
    if (!seh_apply_vortex_write_phase(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                                      bodies, found, hx, hy, hz, eff_radius,
                                      eff_pull, eff_swirl, eff_lift, eff_max_vel, dt, applied)) {
        error = "PhysicsWorldWriter vortex write phase failed";
        return false;
    }
    out_count = applied;
    return true;
}

bool antigrav_pulse(float cx, float cy, float cz, float radius, float lift_vel,
                    float duration_sec, float spin_vel, uint32_t& out_count, std::string& error) {
    out_count = 0;
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cz) ||
        !std::isfinite(radius) || !std::isfinite(lift_vel) ||
        !std::isfinite(duration_sec) || !std::isfinite(spin_vel)) {
        error = "antigrav_pulse arguments must be finite";
        return false;
    }
    if (!ensure_physics_ready(error)) return false;

    const float eff_radius = std::clamp(radius, 0.5f, 150.0f);
    const float eff_lift = std::clamp(lift_vel, -100.0f, 150.0f);
    const float eff_dur = std::clamp(duration_sec, 0.1f, 30.0f);
    const float eff_spin = std::clamp(spin_vel, -30.0f, 30.0f);

    float hx = 0.0f, hy = 0.0f, hz = 0.0f;
    if (!world_to_havok(cx, cy, cz, hx, hy, hz, error)) return false;

    QueriedBody bodies[kMaxQueryBodies]{};
    uint32_t found = 0;
    if (!seh_query_dynamic_bodies(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                                  hx, hy, hz, eff_radius, true, true, false,
                                  bodies, kMaxQueryBodies, found)) {
        error = "PhysicsWorldReader::queryAabb failed";
        return false;
    }
    if (found == 0u) return true;

    seh_read_body_kinematics(g_hp.addr_physics_reader, g_hp.addr_physics_mgr,
                             bodies, found, true, std::fabs(eff_spin) > 1e-4f, false, true);

    uint32_t applied = 0;
    if (!seh_apply_antigrav_write_phase(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                                        bodies, found, hx, hy, hz, eff_radius,
                                        eff_lift, eff_spin, applied)) {
        error = "PhysicsWorldWriter antigrav write phase failed";
        return false;
    }

    const float debris_grav_fallback = std::clamp(
        blood_physics_runtime::get_destruction_debris_gravity_factor(), -5.0f, 10.0f);
    const uint64_t expire_ms = steady_ms_now() + static_cast<uint64_t>(std::llround(eff_dur * 1000.0f));
    {
        std::lock_guard<std::mutex> lk(g_hp.antigrav_mutex);
        for (uint32_t i = 0; i < found; ++i) {
            const uint64_t h = bodies[i].handle;
            if (h == 0ULL || h == ~0ULL) continue;
            bool updated = false;
            for (auto& e : g_hp.antigrav_entries) {
                if (e.handle == h) {
                    // Keep originally captured gravity factor when refreshing an active pulse.
                    e.expire_ms = (std::max)(e.expire_ms, expire_ms);
                    updated = true;
                    break;
                }
            }
            if (!updated && g_hp.antigrav_entries.size() < kMaxAntigravEntries) {
                const float fallback = is_ragdoll_layer(bodies[i].layer) ? 1.0f : debris_grav_fallback;
                const float restore_g = bodies[i].has_grav ? bodies[i].gravity_factor : fallback;
                g_hp.antigrav_entries.push_back({h, expire_ms, restore_g});
            }
        }
        g_hp.antigrav_active_count.store(static_cast<uint32_t>(g_hp.antigrav_entries.size()),
                                         std::memory_order_release);
    }

    out_count = applied;
    return true;
}

bool set_air_density(float density, std::string& error) {
    if (!std::isfinite(density)) {
        error = "air density must be finite";
        return false;
    }
    if (density < 0.0f) {
        std::lock_guard<std::mutex> lk(g_hp.air_mutex);
        if (!g_hp.orig_air_density_saved) {
            g_hp.air_density.store(-1.0f, std::memory_order_release);
            return true;
        }
        if (g_hp.addr_physics_world && g_hp.addr_physics_mgr) {
            if (!seh_set_air_density(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                                     g_hp.orig_air_density)) {
                error = "PhysicsWorldWriter::setAirDensity failed";
                return false;
            }
        }
        g_hp.orig_air_density_saved = false;
        g_hp.air_density.store(-1.0f, std::memory_order_release);
        return true;
    }
    if (!ensure_physics_ready(error)) return false;

    std::lock_guard<std::mutex> lk(g_hp.air_mutex);
    if (!g_hp.orig_air_density_saved) {
        float native_d = 0.0f;
        if (seh_get_air_density(g_hp.addr_physics_reader, g_hp.addr_physics_mgr, native_d)) {
            g_hp.orig_air_density = native_d;
            g_hp.orig_air_density_saved = true;
        }
    }

    const float clamped = std::clamp(density, 0.0f, 20.0f);
    if (!seh_set_air_density(g_hp.addr_physics_world, g_hp.addr_physics_mgr, clamped)) {
        error = "PhysicsWorldWriter::setAirDensity failed";
        return false;
    }
    g_hp.air_density.store(clamped, std::memory_order_release);
    return true;
}

float get_air_density() noexcept {
    return g_hp.air_density.load(std::memory_order_acquire);
}

bool set_motor_tau_scale(float scale, std::string& error) {
    if (!std::isfinite(scale)) {
        error = "motor_tau_scale must be finite";
        return false;
    }
    const float clamped = std::clamp(scale, 0.0f, 5.0f);
    if (std::fabs(clamped - 1.0f) > 1e-4f && !ensure_motor_hooks(error)) return false;
    const float prev = g_hp.motor_tau_scale.exchange(clamped, std::memory_order_acq_rel);
    if (std::fabs(prev - clamped) > 1e-4f) {
        g_hp.motor_params_gen.fetch_add(1u, std::memory_order_acq_rel);
        refresh_cached_pow_states(clamped,
                                  g_hp.motor_damping_scale.load(std::memory_order_acquire),
                                  g_hp.motor_max_force_scale.load(std::memory_order_acquire));
    }
    return true;
}

float get_motor_tau_scale() noexcept {
    return g_hp.motor_tau_scale.load(std::memory_order_acquire);
}

bool set_motor_damping_scale(float scale, std::string& error) {
    if (!std::isfinite(scale)) {
        error = "motor_damping_scale must be finite";
        return false;
    }
    const float clamped = std::clamp(scale, 0.0f, 5.0f);
    if (std::fabs(clamped - 1.0f) > 1e-4f && !ensure_motor_hooks(error)) return false;
    const float prev = g_hp.motor_damping_scale.exchange(clamped, std::memory_order_acq_rel);
    if (std::fabs(prev - clamped) > 1e-4f) {
        g_hp.motor_params_gen.fetch_add(1u, std::memory_order_acq_rel);
        refresh_cached_pow_states(g_hp.motor_tau_scale.load(std::memory_order_acquire),
                                  clamped,
                                  g_hp.motor_max_force_scale.load(std::memory_order_acquire));
    }
    return true;
}

float get_motor_damping_scale() noexcept {
    return g_hp.motor_damping_scale.load(std::memory_order_acquire);
}

bool set_motor_max_force_scale(float scale, std::string& error) {
    if (!std::isfinite(scale)) {
        error = "motor_max_force_scale must be finite";
        return false;
    }
    const float clamped = std::clamp(scale, 0.0f, 5.0f);
    if (std::fabs(clamped - 1.0f) > 1e-4f && !ensure_motor_hooks(error)) return false;
    const float prev = g_hp.motor_max_force_scale.exchange(clamped, std::memory_order_acq_rel);
    if (std::fabs(prev - clamped) > 1e-4f) {
        g_hp.motor_params_gen.fetch_add(1u, std::memory_order_acq_rel);
        refresh_cached_pow_states(g_hp.motor_tau_scale.load(std::memory_order_acquire),
                                  g_hp.motor_damping_scale.load(std::memory_order_acquire),
                                  clamped);
    }
    return true;
}

float get_motor_max_force_scale() noexcept {
    return g_hp.motor_max_force_scale.load(std::memory_order_acquire);
}

bool set_hierarchy_gain_scale(float scale, std::string& error) {
    if (!std::isfinite(scale)) {
        error = "hierarchy_gain_scale must be finite";
        return false;
    }
    const float clamped = std::clamp(scale, 0.0f, 5.0f);
    if (std::fabs(clamped - 1.0f) > 1e-4f && !ensure_hierarchy_hook(error)) return false;
    const float prev = g_hp.hierarchy_gain_scale.exchange(clamped, std::memory_order_acq_rel);
    if (std::fabs(prev - clamped) > 1e-4f) {
        g_hp.motor_params_gen.fetch_add(1u, std::memory_order_acq_rel);
        refresh_cached_hier_states(clamped);
    }
    return true;
}

float get_hierarchy_gain_scale() noexcept {
    return g_hp.hierarchy_gain_scale.load(std::memory_order_acquire);
}

bool ensure_ragdoll_impulse_hook(std::string& error) {
    return ensure_impulse_mode_hook(error);
}

bool set_ragdoll_impulse_scale(float scale, std::string& error) {
    if (!std::isfinite(scale) || scale < 0.0f || scale > 10.0f) {
        error = "ragdoll_impulse_scale out of range [0.0, 10.0]";
        return false;
    }
    if (std::fabs(scale - 1.0f) > 1e-4f && !ensure_impulse_mode_hook(error)) {
        return false;
    }
    g_hp.ragdoll_impulse_scale.store(scale, std::memory_order_release);
    return true;
}

float get_ragdoll_impulse_scale() noexcept {
    return g_hp.ragdoll_impulse_scale.load(std::memory_order_acquire);
}

bool set_impulse_mode(int32_t mode, std::string& error) {
    if (mode < 0 || mode > 2) {
        error = "impulse_mode must be 0 (directional), 1 (limb_whip), or 2 (spinless)";
        return false;
    }
    if (mode != 0 && !ensure_impulse_mode_hook(error)) return false;
    g_hp.impulse_mode.store(mode, std::memory_order_release);
    return true;
}

int32_t get_impulse_mode() noexcept {
    return g_hp.impulse_mode.load(std::memory_order_acquire);
}

bool set_directional_falloff(float falloff, std::string& error) {
    if (!std::isfinite(falloff)) {
        error = "directional_falloff must be finite";
        return false;
    }
    if (falloff < 0.0f) {
        std::lock_guard<std::mutex> flk(g_hp.falloff_mutex);
        if (!g_hp.orig_dir_falloff_saved) {
            g_hp.directional_falloff.store(-1.0f, std::memory_order_release);
            return true;
        }
        if (g_hp.addr_dir_falloff) {
            if (!seh_write_f32(g_hp.addr_dir_falloff, g_hp.orig_dir_falloff)) {
                error = "failed restoring DirectionalImpulseFalloff";
                return false;
            }
        }
        g_hp.orig_dir_falloff_saved = false;
        g_hp.directional_falloff.store(-1.0f, std::memory_order_release);
        return true;
    }
    {
        SrwExclusiveGuard lk(g_hp.init_lock);
        resolve_falloff_addrs_locked();
    }
    if (!g_hp.addr_dir_falloff) {
        error = "Ragdoll::DirectionalImpulseFalloff unavailable on this build";
        return false;
    }
    std::lock_guard<std::mutex> flk(g_hp.falloff_mutex);
    if (!g_hp.orig_dir_falloff_saved) {
        float native_v = 0.8f;
        if (!seh_read_f32(g_hp.addr_dir_falloff, native_v)) {
            error = "failed reading DirectionalImpulseFalloff";
            return false;
        }
        g_hp.orig_dir_falloff = native_v;
        g_hp.orig_dir_falloff_saved = true;
    }
    const float clamped = std::clamp(falloff, 0.0f, 1.0f);
    if (!seh_write_f32(g_hp.addr_dir_falloff, clamped)) {
        error = "failed writing DirectionalImpulseFalloff";
        return false;
    }
    g_hp.directional_falloff.store(clamped, std::memory_order_release);
    return true;
}

float get_directional_falloff() noexcept {
    return g_hp.directional_falloff.load(std::memory_order_acquire);
}

bool set_point_falloff(float falloff, std::string& error) {
    if (!std::isfinite(falloff)) {
        error = "point_falloff must be finite";
        return false;
    }
    if (falloff < 0.0f) {
        std::lock_guard<std::mutex> flk(g_hp.falloff_mutex);
        if (!g_hp.orig_point_falloff_saved) {
            g_hp.point_falloff.store(-1.0f, std::memory_order_release);
            return true;
        }
        if (g_hp.addr_point_falloff) {
            if (!seh_write_f32(g_hp.addr_point_falloff, g_hp.orig_point_falloff)) {
                error = "failed restoring PointImpulseFalloff";
                return false;
            }
        }
        g_hp.orig_point_falloff_saved = false;
        g_hp.point_falloff.store(-1.0f, std::memory_order_release);
        return true;
    }
    {
        SrwExclusiveGuard lk(g_hp.init_lock);
        resolve_falloff_addrs_locked();
    }
    if (!g_hp.addr_point_falloff) {
        error = "Ragdoll::PointImpulseFalloff unavailable on this build";
        return false;
    }
    std::lock_guard<std::mutex> flk(g_hp.falloff_mutex);
    if (!g_hp.orig_point_falloff_saved) {
        float native_v = 0.8f;
        if (!seh_read_f32(g_hp.addr_point_falloff, native_v)) {
            error = "failed reading PointImpulseFalloff";
            return false;
        }
        g_hp.orig_point_falloff = native_v;
        g_hp.orig_point_falloff_saved = true;
    }
    const float clamped = std::clamp(falloff, 0.0f, 1.0f);
    if (!seh_write_f32(g_hp.addr_point_falloff, clamped)) {
        error = "failed writing PointImpulseFalloff";
        return false;
    }
    g_hp.point_falloff.store(clamped, std::memory_order_release);
    return true;
}

float get_point_falloff() noexcept {
    return g_hp.point_falloff.load(std::memory_order_acquire);
}

bool apply_bone_impulse(uint32_t actor_key, std::uintptr_t actor_addr,
                        const std::string& bone_name, bool has_world_point,
                        float px, float py, float pz,
                        float dx, float dy, float dz, float mag,
                        bool spinless, std::string& error,
                        bool living_only) {
    if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(dz) || !std::isfinite(mag) ||
        (has_world_point && (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz)))) {
        error = "apply_bone_impulse arguments must be finite";
        return false;
    }
    const float dlen = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (dlen <= 1e-5f) {
        error = "impulse direction must be non-zero";
        return false;
    }
    const float nx = dx / dlen;
    const float ny = dy / dlen;
    const float nz = dz / dlen;
    const float eff_mag = std::clamp(mag, -2000.0f, 2000.0f);

    if (!ensure_physics_ready(error)) return false;
    {
        SrwExclusiveGuard lk(g_hp.init_lock);
        resolve_actor_offsets_locked();
        resolve_ragdoll_chain_locked();
    }
    if (!g_hp.actor_offs.valid) {
        error = "actor offsets unavailable on this build";
        return false;
    }

    bool dead_or_fatal = false;
    const std::uintptr_t ctrl = resolve_ctrl_for_target(actor_key, actor_addr, false, &dead_or_fatal);
    if (!ctrl) {
        error = "target actor has no RagdollController";
        return false;
    }
    if (living_only && dead_or_fatal) {
        error = "target actor is no longer alive";
        return false;
    }

    bool pending_preset = false;
    bool all_keyframed = false;
    (void)seh_read_ctrl_state_flags(ctrl, pending_preset, all_keyframed);

    std::uintptr_t rd = 0;
    const bool has_rd = seh_read_ctrl_ragdoll_instance(ctrl, rd);
    if (has_rd && !pending_preset && !all_keyframed) {
        std::string live_err;
        if (apply_bone_impulse_to_live_rd(rd, bone_name, has_world_point, px, py, pz,
                                          nx, ny, nz, eff_mag, spinless, live_err)) {
            return true;
        }
        if (!live_err.empty()) {
            error = live_err;
            return false;
        }
    }

    // If a ragdoll preset transition is queued (or bodies are still initializing/keyframed right
    // after trigger_ragdoll), defer the exact bone-targeted PhysicsWorldWriter impulse until the
    // Havok ragdoll instance leaves KEYFRAMED on a subsequent game frame.
    if (pending_preset || !bone_name.empty()) {
        PendingBoneImpulse job{};
        job.actor_key = actor_key;
        job.actor_addr = actor_addr;
        job.bone_name = bone_name;
        job.has_world_point = has_world_point;
        job.px = px;
        job.py = py;
        job.pz = pz;
        job.nx = nx;
        job.ny = ny;
        job.nz = nz;
        job.eff_mag = eff_mag;
        job.spinless = spinless;
        job.living_only = living_only;
        job.wait_frames = pending_preset ? 1u : 0u;
        job.created_ms = steady_ms_now();
        {
            std::lock_guard<std::mutex> lk(g_hp.pending_bone_mutex);
            if (g_hp.pending_bone_impulses.size() >= 32u) {
                g_hp.pending_bone_impulses.erase(g_hp.pending_bone_impulses.begin());
            }
            g_hp.pending_bone_impulses.push_back(std::move(job));
            g_hp.pending_bone_impulse_count.store(
                static_cast<uint32_t>(g_hp.pending_bone_impulses.size()),
                std::memory_order_release);
        }
        return true;
    }

    // Fallback: queue through RagdollController::ApplyImpulse (ID 6247) when no bone target was given.
    if (g_hp.fn_ctrl_apply_impulse) {
        RagdollImpulseDesc desc{};
        if (has_world_point) {
            desc.hit_pos[0] = px;
            desc.hit_pos[1] = py;
            desc.hit_pos[2] = pz;
            desc.is_directional = 0u;
        } else {
            desc.is_directional = 1u;
        }
        desc.hit_dir[0] = nx;
        desc.hit_dir[1] = ny;
        desc.hit_dir[2] = nz;
        desc.mag = eff_mag;
        if (seh_call_ctrl_apply_impulse(g_hp.fn_ctrl_apply_impulse, ctrl, desc)) {
            g_hp.bone_impulses_applied.fetch_add(1u, std::memory_order_relaxed);
            return true;
        }
    }

    error = "actor has no active ragdoll instance";
    return false;
}

void cancel_pending_bone_impulses(uint32_t actor_key, std::uintptr_t actor_addr) noexcept {
    if (actor_key == 0u && actor_addr == 0u) return;
    if (g_hp.pending_bone_impulse_count.load(std::memory_order_relaxed) == 0u) return;
    std::lock_guard<std::mutex> lk(g_hp.pending_bone_mutex);
    auto it = g_hp.pending_bone_impulses.begin();
    while (it != g_hp.pending_bone_impulses.end()) {
        const bool key_match = (actor_key != 0u && it->actor_key == actor_key);
        const bool addr_match = (actor_addr != 0u && it->actor_addr == actor_addr);
        if (key_match || addr_match) {
            it = g_hp.pending_bone_impulses.erase(it);
        } else {
            ++it;
        }
    }
    g_hp.pending_bone_impulse_count.store(
        static_cast<uint32_t>(g_hp.pending_bone_impulses.size()),
        std::memory_order_release);
}

bool set_corpse_piling(bool enabled, std::string& error) {
    const bool prev = g_hp.corpse_piling.exchange(enabled, std::memory_order_acq_rel);
    if (!apply_collision_filter_matrix(error)) {
        g_hp.corpse_piling.store(prev, std::memory_order_release);
        return false;
    }
    return true;
}

bool get_corpse_piling() noexcept {
    return g_hp.corpse_piling.load(std::memory_order_acquire);
}

bool set_debris_hits_ragdolls(bool enabled, std::string& error) {
    const bool prev = g_hp.debris_hits_ragdolls.exchange(enabled, std::memory_order_acq_rel);
    if (!apply_collision_filter_matrix(error)) {
        g_hp.debris_hits_ragdolls.store(prev, std::memory_order_release);
        return false;
    }
    return true;
}

bool get_debris_hits_ragdolls() noexcept {
    return g_hp.debris_hits_ragdolls.load(std::memory_order_acquire);
}

bool set_debris_hits_npcs(bool enabled, std::string& error) {
    const bool prev = g_hp.debris_hits_npcs.exchange(enabled, std::memory_order_acq_rel);
    if (!apply_collision_filter_matrix(error)) {
        g_hp.debris_hits_npcs.store(prev, std::memory_order_release);
        return false;
    }
    return true;
}

bool get_debris_hits_npcs() noexcept {
    return g_hp.debris_hits_npcs.load(std::memory_order_acquire);
}

bool set_corpses_hit_npcs(bool enabled, std::string& error) {
    const bool prev = g_hp.corpses_hit_npcs.exchange(enabled, std::memory_order_acq_rel);
    if (!apply_collision_filter_matrix(error)) {
        g_hp.corpses_hit_npcs.store(prev, std::memory_order_release);
        return false;
    }
    return true;
}

bool get_corpses_hit_npcs() noexcept {
    return g_hp.corpses_hit_npcs.load(std::memory_order_acquire);
}

bool set_bowling_trip_threshold(float speed_mps, std::string& error) {
    if (!std::isfinite(speed_mps)) {
        error = "bowling_trip_threshold must be finite";
        return false;
    }
    const float clamped = std::clamp(speed_mps, 0.0f, 30.0f);
    if (clamped > 0.0f) {
        {
            SrwExclusiveGuard lk(g_hp.init_lock);
            resolve_physics_addrs_locked();
            resolve_actor_offsets_locked();
            resolve_ragdoll_chain_locked();
        }
        if (!g_hp.addr_physics_reader || !g_hp.addr_physics_mgr || !g_hp.addr_floating_origin) {
            error = "PhysicsWorldReader or FloatingOrigin CDAL IDs unavailable on this build";
            return false;
        }
        if (!g_hp.actor_offs.valid || !g_hp.actor_offs.off_reg) {
            error = "ClientActorRegistry offsets unavailable on this build";
            return false;
        }
    }
    g_hp.bowling_trip_threshold.store(clamped, std::memory_order_release);
    return true;
}

float get_bowling_trip_threshold() noexcept {
    return g_hp.bowling_trip_threshold.load(std::memory_order_acquire);
}
void note_accepted_fall(uint32_t actor_key, bool bowling) noexcept {
    if (bowling) g_hp.bowling_trips_triggered.fetch_add(1u, std::memory_order_relaxed);
    (void)check_and_arm_bowling_cooldown(actor_key, steady_ms_now());
}

void on_game_frame() noexcept {
    const uint64_t now_ms = steady_ms_now();
    tick_antigrav_restorations(now_ms);
    tick_pending_bone_impulses(now_ms);
    tick_human_bowling(now_ms);
}

void get_snapshot(HavokRagdollExtSnapshot& out) noexcept {
    out.air_density = g_hp.air_density.load(std::memory_order_acquire);
    out.motor_tau_scale = g_hp.motor_tau_scale.load(std::memory_order_acquire);
    out.motor_damping_scale = g_hp.motor_damping_scale.load(std::memory_order_acquire);
    out.motor_max_force_scale = g_hp.motor_max_force_scale.load(std::memory_order_acquire);
    out.hierarchy_gain_scale = g_hp.hierarchy_gain_scale.load(std::memory_order_acquire);
    out.impulse_mode = g_hp.impulse_mode.load(std::memory_order_acquire);
    out.directional_falloff = g_hp.directional_falloff.load(std::memory_order_acquire);
    out.point_falloff = g_hp.point_falloff.load(std::memory_order_acquire);
    out.corpse_piling = g_hp.corpse_piling.load(std::memory_order_acquire);
    out.debris_hits_ragdolls = g_hp.debris_hits_ragdolls.load(std::memory_order_acquire);
    out.debris_hits_npcs = g_hp.debris_hits_npcs.load(std::memory_order_acquire);
    out.corpses_hit_npcs = g_hp.corpses_hit_npcs.load(std::memory_order_acquire);
    out.bowling_trip_threshold = g_hp.bowling_trip_threshold.load(std::memory_order_acquire);
    out.bodies_blasted = g_hp.bodies_blasted.load(std::memory_order_relaxed);
    out.bowling_trips_triggered = g_hp.bowling_trips_triggered.load(std::memory_order_relaxed);
    out.bone_impulses_applied = g_hp.bone_impulses_applied.load(std::memory_order_relaxed);
}

void reset_ragdoll_internal(bool restore_live_motors) noexcept {
    g_hp.motor_tau_scale.store(1.0f, std::memory_order_release);
    g_hp.motor_damping_scale.store(1.0f, std::memory_order_release);
    g_hp.motor_max_force_scale.store(1.0f, std::memory_order_release);
    g_hp.hierarchy_gain_scale.store(1.0f, std::memory_order_release);
    g_hp.motor_params_gen.fetch_add(1u, std::memory_order_acq_rel);
    restore_and_clear_motor_caches(restore_live_motors);
    g_hp.impulse_mode.store(0, std::memory_order_release);
    g_hp.ragdoll_impulse_scale.store(1.0f, std::memory_order_release);

    {
        std::lock_guard<std::mutex> flk(g_hp.falloff_mutex);
        if (g_hp.addr_dir_falloff && g_hp.orig_dir_falloff_saved) {
            (void)seh_write_f32(g_hp.addr_dir_falloff, g_hp.orig_dir_falloff);
        }
        g_hp.orig_dir_falloff_saved = false;
        if (g_hp.addr_point_falloff && g_hp.orig_point_falloff_saved) {
            (void)seh_write_f32(g_hp.addr_point_falloff, g_hp.orig_point_falloff);
        }
        g_hp.orig_point_falloff_saved = false;
    }
    g_hp.directional_falloff.store(-1.0f, std::memory_order_release);
    g_hp.point_falloff.store(-1.0f, std::memory_order_release);

    g_hp.corpse_piling.store(false, std::memory_order_release);
    g_hp.debris_hits_ragdolls.store(false, std::memory_order_release);
    g_hp.debris_hits_npcs.store(false, std::memory_order_release);
    g_hp.corpses_hit_npcs.store(false, std::memory_order_release);
    restore_collision_filter_matrix();

    g_hp.bowling_trip_threshold.store(0.0f, std::memory_order_release);
    g_hp.last_bowling_ms.store(0ULL, std::memory_order_release);
    {
        std::lock_guard<std::mutex> clk(g_hp.bowling_cooldown_mutex);
        std::memset(g_hp.bowling_cooldowns, 0, sizeof(g_hp.bowling_cooldowns));
        g_hp.bowling_cooldown_cursor = 0;
    }
    {
        std::lock_guard<std::mutex> blk(g_hp.pending_bone_mutex);
        g_hp.pending_bone_impulses.clear();
        g_hp.pending_bone_impulse_count.store(0u, std::memory_order_release);
    }
}

void reset_ragdoll() noexcept {
    reset_ragdoll_internal(true);
}

void reset() noexcept {
    reset_ragdoll_internal(false);

    {
        std::lock_guard<std::mutex> lk(g_hp.air_mutex);
        if (g_hp.orig_air_density_saved && g_hp.addr_physics_world && g_hp.addr_physics_mgr) {
            (void)seh_set_air_density(g_hp.addr_physics_world, g_hp.addr_physics_mgr,
                                      g_hp.orig_air_density);
        }
        g_hp.orig_air_density_saved = false;
    }
    g_hp.air_density.store(-1.0f, std::memory_order_release);

    std::vector<AntigravEntry> active_entries;
    {
        std::lock_guard<std::mutex> lk(g_hp.antigrav_mutex);
        active_entries.swap(g_hp.antigrav_entries);
        g_hp.antigrav_active_count.store(0u, std::memory_order_release);
    }
    if (!active_entries.empty() && g_hp.addr_physics_reader &&
        g_hp.addr_physics_world && g_hp.addr_physics_mgr) {
        seh_restore_antigrav_handles(g_hp.addr_physics_reader, g_hp.addr_physics_world,
                                     g_hp.addr_physics_mgr, active_entries.data(),
                                     static_cast<uint32_t>(active_entries.size()));
    }

    g_hp.last_vortex_ms.store(0ULL, std::memory_order_release);
    g_hp.bodies_blasted.store(0u, std::memory_order_relaxed);
    g_hp.bowling_trips_triggered.store(0u, std::memory_order_relaxed);
    g_hp.bone_impulses_applied.store(0u, std::memory_order_relaxed);
}

}  // namespace bsx::lua::havok_powers_runtime

#else

namespace bsx::lua::havok_powers_runtime {

bool blast_bodies(float, float, float, float, float, float, float, bool, bool,
                  uint32_t& out_count, std::string& error) {
    out_count = 0;
    error = "CDAL hooks disabled";
    return false;
}

bool vortex_step(float, float, float, float, float, float, float, float,
                 uint32_t& out_count, std::string& error) {
    out_count = 0;
    error = "CDAL hooks disabled";
    return false;
}

bool antigrav_pulse(float, float, float, float, float, float, float,
                    uint32_t& out_count, std::string& error) {
    out_count = 0;
    error = "CDAL hooks disabled";
    return false;
}

bool set_air_density(float, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

float get_air_density() noexcept { return -1.0f; }

bool set_motor_tau_scale(float, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

float get_motor_tau_scale() noexcept { return 1.0f; }

bool set_motor_damping_scale(float, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

float get_motor_damping_scale() noexcept { return 1.0f; }

bool set_motor_max_force_scale(float, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

float get_motor_max_force_scale() noexcept { return 1.0f; }

bool set_hierarchy_gain_scale(float, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

float get_hierarchy_gain_scale() noexcept { return 1.0f; }

bool ensure_ragdoll_impulse_hook(std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

bool set_ragdoll_impulse_scale(float, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

float get_ragdoll_impulse_scale() noexcept { return 1.0f; }

bool set_impulse_mode(int32_t, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

int32_t get_impulse_mode() noexcept { return 0; }

bool set_directional_falloff(float, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

float get_directional_falloff() noexcept { return -1.0f; }

bool set_point_falloff(float, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

float get_point_falloff() noexcept { return -1.0f; }

bool apply_bone_impulse(uint32_t, std::uintptr_t, const std::string&, bool,
                        float, float, float, float, float, float, float, bool,
                        std::string& error, bool) {
    error = "CDAL hooks disabled";
    return false;
}

void cancel_pending_bone_impulses(uint32_t, std::uintptr_t) noexcept {}

bool set_corpse_piling(bool, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

bool get_corpse_piling() noexcept { return false; }

bool set_debris_hits_ragdolls(bool, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

bool get_debris_hits_ragdolls() noexcept { return false; }

bool set_debris_hits_npcs(bool, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

bool get_debris_hits_npcs() noexcept { return false; }

bool set_corpses_hit_npcs(bool, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

bool get_corpses_hit_npcs() noexcept { return false; }

bool set_bowling_trip_threshold(float, std::string& error) {
    error = "CDAL hooks disabled";
    return false;
}

float get_bowling_trip_threshold() noexcept { return 0.0f; }
void note_accepted_fall(uint32_t, bool) noexcept {}

void on_game_frame() noexcept {}

void get_snapshot(HavokRagdollExtSnapshot& out) noexcept {
    out = HavokRagdollExtSnapshot{};
}

void reset_ragdoll() noexcept {}

void reset() noexcept {}

}  // namespace bsx::lua::havok_powers_runtime

#endif
