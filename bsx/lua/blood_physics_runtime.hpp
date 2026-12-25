// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace bsx::lua::blood_physics_runtime {

struct BloodSettingsSnapshot {
    float decal_lifetime_scale = 1.0f;
    float decal_fade_scale = 1.0f;
    float splatter_scale = 1.0f;
    float splatter_lifetime_scale = 1.0f;
    float pool_scale = 1.0f;
    float pool_lifetime_scale = 1.0f;
    int32_t max_body_decals = 6;
    float droplet_count_scale = 1.0f;
    float spray_velocity_scale = 1.0f;
    float gravity_scale = 1.0f;
    float sim_speed_scale = 1.0f;
    float opacity_scale = 1.0f;
    bool decal_all_surfaces = false;
    float wetness_duration_scale = 1.0f;
    bool player_only = false;
    bool npc_only = false;
    bool wash_off_enabled = false;
    bool wash_off_available = false;
    bool hooks_ready = false;
    uint32_t active_decals_observed = 0;
    uint32_t body_decals_created = 0;
    uint32_t blood_effects_matched = 0;
    uint32_t ground_decals_matched = 0;
    uint32_t decal_emitters_extended = 0;
    // Runtime blood visuals & crispness (zero .paz patching)
    bool crisp_blood_decals = false;
    float blood_tint_r = -1.0f;
    float blood_tint_g = -1.0f;
    float blood_tint_b = -1.0f;
    float body_wet_gloss = -1.0f;
    float body_stain_opacity = -1.0f;
    float body_slope_sharpness = -1.0f;
    float body_blood_scale = 1.0f;
    uint32_t body_blood_instances_tuned = 0;
    // Full Creative Control Blood & Gore (IDs 6279..6281 + native BloodVfxPool)
    bool unlimited_blood_pools = false;
    int32_t multi_hit_blood_count = 3;
    float weapon_blood_lifetime_scale = 1.0f;
    float weapon_blood_opacity_scale = 1.0f;
    bool player_attacker_spatter = false;
    float player_spatter_intensity = 1.0f;
    float player_blood_duration_sec = 90.0f;
    bool spawn_hit_blood_pools = false;
    bool corpse_bleed_pools = false;
    bool arterial_spray_bursts = false;
    bool bloody_footprints = false;
    int32_t max_spawned_blood_pools = 128;
    float spawned_blood_scale = 1.0f;
    uint32_t spawned_blood_active = 0;
    uint32_t spawned_blood_total = 0;
    uint32_t player_spatters_applied = 0;
    uint32_t pool_evictions_blocked = 0;
    uint32_t popin_refreshes = 0;
    uint32_t footprints_spawned = 0;
};

struct DestructionSettingsSnapshot {
    bool persistent = false;
    bool full_physics_debris = false;
    float lifetime_scale = 1.0f;
    int32_t max_pieces = 100000;
    float debris_fade_scale = 1.0f;
    float distance_scale = 1.0f;
    int32_t fragility = 0;
    bool easy_shatter = false;
    float world_gravity_scale = 1.0f;
    uint32_t breakable_checks_boosted = 0;
    float contact_break_scale = 1.0f;
    float debris_scatter_scale = 1.0f;
    uint32_t breaks_triggered = 0;
    uint32_t contact_breaks_triggered = 0;
    float debris_gravity_factor = 1.0f;
    float debris_linear_damping = -1.0f;
    float debris_angular_damping = -1.0f;
    uint32_t debris_bodies_tuned = 0;
    float debris_mass = -1.0f;
    float destruction_damage_scale = 1.0f;
    bool one_hit_destroy = false;
    float chain_reaction_scale = 1.0f;
    bool debris_no_cull = false;
    float debris_restitution = -1.0f;
    float debris_friction = -1.0f;
    float debris_max_linear_speed = -1.0f;
    float debris_max_angular_speed = -1.0f;
    float debris_density = -1.0f;
    float air_density = -1.0f;
    uint32_t attack_impulses_boosted = 0;
    uint32_t radial_breaks_triggered = 0;
    int32_t unlock_disabled_destructibles = 0;  // 0 = off, 1 = safe_world_props, 2 = all_fractured_sandbox
    uint32_t disabled_destructibles_unlocked = 0;
};

struct RagdollStateSnapshot {
    bool available = false;
    std::vector<int32_t> observed_presets;
    int32_t last_preset = -1;
};

struct RagdollTuningSnapshot {
    bool available = false;
    float impulse_scale = 1.0f;
    float horizontal_scale = 1.0f;
    float upward_lift = 0.0f;
    float velocity_scale = 1.0f;
    float transition_scale = 1.0f;
    float corpse_lifetime_sec = 10.0f;
    int32_t max_dead_bodies = 30;
    bool instant_free_fall = false;
    float motor_stiffness = 1.0f;
    bool never_freeze = false;
    bool unclamp_speed = false;
    float death_launch_scale = 1.0f;
    float gravity_factor = 1.0f;
    float linear_damping = -1.0f;
    float angular_damping = -1.0f;
    // Stage 1: Frame-0 death ragdoll, Fatal bypass, and finisher FX suppression
    bool frame0_death_ragdoll = false;
    bool no_kill_animations = false;
    bool bypass_fatal_bleedout = false;
    int32_t suppress_kill_slowmo = 0;       // 0 = off, 1 = kills_only, 2 = all_combat
    int32_t suppress_finisher_camera = 0;  // 0 = off, 1 = kills_only, 2 = all_combat
    // Stage 2: Active-ragdoll hit flinches
    bool hit_flinch_enabled = false;
    int32_t hit_flinch_preset = 7;         // PARagdollState 0..16 (7 = UPPER_ADDITIVE_PULSE)
    float hit_flinch_duration = 0.28f;
    float hit_flinch_stiffness = 0.45f;
    float hit_flinch_impulse = 2.5f;
    float hit_flinch_cooldown = 0.35f;
    // Stage 3: Living ProcessFall trips & knockdowns
    bool heavy_hit_trips = false;
    float heavy_hit_min_damage = 40.0f;
    float heavy_hit_chance = 0.35f;
    float heavy_hit_cooldown = 3.0f;
    float heavy_hit_impulse = 4.5f;
    bool sprint_bump_trips = false;
    int32_t sprint_bump_target = 0;        // 0 = enemies_only, 1 = all_npcs
    float sprint_bump_min_speed = 5.2f;
    float sprint_bump_cooldown = 3.0f;
    float sprint_bump_impulse = 5.0f;
    bool physics_world_ready = false;
    uint32_t impulses_applied = 0;
    uint32_t observed_impulses = 0;
    uint32_t observed_ragdolls = 0;
    uint32_t frame0_deaths_triggered = 0;
    uint32_t fatal_bypasses = 0;
    uint32_t slowmo_suppressed = 0;
    uint32_t camera_cuts_suppressed = 0;
    uint32_t hit_flinches_triggered = 0;
    uint32_t living_falls_triggered = 0;
    uint32_t corpses_protected = 0;
    uint32_t kill_anims_blocked = 0;
    int32_t reduce_hit_reactions = 0;      // 0 = off, 1 = reduce_pushback, 2 = suppress_all, 3 = full_no_stagger
    uint32_t hit_reactions_reduced = 0;
};

struct LivingFallRequest {
    uint32_t actor_key = 0;          // 0 = controlled player
    std::uintptr_t client_actor = 0; // optional resolved ClientActor*
    float ix = 0.0f;
    float iy = 0.0f;
    float iz = 0.0f;
    bool cliff_fall = true;          // false = CommonFalling, true = CommonCliffFall
    bool bowling = false;            // a flying body hit the target (Human Bowling)
};

// ProcessFall (6211) uses memory that the game gives only to its server threads, so a fall for an
// NPC goes through the server command queue (PF-846). The queue calls run_server_fall.
using QueueServerFallFn = bool (*)(const LivingFallRequest& req, std::string& error);
void set_server_fall_queue(QueueServerFallFn queue) noexcept;
void run_server_fall(const LivingFallRequest& req) noexcept;

struct RagdollBlastTarget {
    std::uintptr_t actor_addr = 0;
    float ix = 0.0f;
    float iy = 0.0f;
    float iz = 0.0f;
};

using DiagnosticLogFn = void (*)(const char* msg);
void set_diagnostic_log_fn(DiagnosticLogFn fn) noexcept;

void reset() noexcept;

// Blood & decals
bool set_blood_settings(const BloodSettingsSnapshot& in, std::string& error);
bool set_decal_lifetime_scale(float scale, std::string& error);
bool set_decal_fade_scale(float scale, std::string& error);
bool set_splatter_scale(float scale, std::string& error);
bool set_splatter_lifetime_scale(float scale, std::string& error);
bool set_pool_scale(float scale, std::string& error);
bool set_pool_lifetime_scale(float scale, std::string& error);
bool set_max_body_decals(int32_t count, std::string& error);
bool set_blood_player_only(bool enabled, std::string& error);
bool set_blood_npc_only(bool enabled, std::string& error);
bool set_blood_wash_off(bool enabled, std::string& error);
bool set_decal_lifetime_hook_scale(float scale, std::string& error);
bool set_splatter_hook_scale(float scale, std::string& error);
bool set_blood_droplet_count_scale(float scale, std::string& error);
float get_blood_droplet_count_scale() noexcept;
bool set_blood_spray_velocity_scale(float scale, std::string& error);
float get_blood_spray_velocity_scale() noexcept;
bool set_blood_gravity_scale(float scale, std::string& error);
float get_blood_gravity_scale() noexcept;
bool set_blood_sim_speed_scale(float scale, std::string& error);
float get_blood_sim_speed_scale() noexcept;
bool set_blood_opacity_scale(float scale, std::string& error);
float get_blood_opacity_scale() noexcept;
bool set_blood_decal_all_surfaces(bool enabled, std::string& error);
bool get_blood_decal_all_surfaces() noexcept;
bool set_blood_wetness_duration_scale(float scale, std::string& error);
float get_blood_wetness_duration_scale() noexcept;
bool set_blood_crisp_decals(bool enabled, std::string& error);
bool get_blood_crisp_decals() noexcept;
bool set_blood_tint_r(float value, std::string& error);
float get_blood_tint_r() noexcept;
bool set_blood_tint_g(float value, std::string& error);
float get_blood_tint_g() noexcept;
bool set_blood_tint_b(float value, std::string& error);
float get_blood_tint_b() noexcept;
bool set_blood_body_wet_gloss(float value, std::string& error);
float get_blood_body_wet_gloss() noexcept;
bool set_blood_body_stain_opacity(float value, std::string& error);
float get_blood_body_stain_opacity() noexcept;
bool set_blood_body_slope_sharpness(float value, std::string& error);
float get_blood_body_slope_sharpness() noexcept;
bool set_blood_body_scale(float scale, std::string& error);
float get_blood_body_scale() noexcept;
bool set_blood_unlimited_pools(bool enabled, std::string& error);
bool get_blood_unlimited_pools() noexcept;
bool set_blood_multi_hit_count(int32_t count, std::string& error);
int32_t get_blood_multi_hit_count() noexcept;
bool set_blood_weapon_lifetime_scale(float scale, std::string& error);
float get_blood_weapon_lifetime_scale() noexcept;
bool set_blood_weapon_opacity_scale(float scale, std::string& error);
float get_blood_weapon_opacity_scale() noexcept;
bool set_blood_player_attacker_spatter(bool enabled, std::string& error);
bool get_blood_player_attacker_spatter() noexcept;
bool set_blood_player_spatter_intensity(float intensity, std::string& error);
float get_blood_player_spatter_intensity() noexcept;
bool set_blood_player_duration_sec(float sec, std::string& error);
float get_blood_player_duration_sec() noexcept;
bool set_blood_spawn_hit_pools(bool enabled, std::string& error);
bool get_blood_spawn_hit_pools() noexcept;
bool set_blood_corpse_bleed_pools(bool enabled, std::string& error);
bool get_blood_corpse_bleed_pools() noexcept;
bool set_blood_arterial_spray_bursts(bool enabled, std::string& error);
bool get_blood_arterial_spray_bursts() noexcept;
bool set_blood_footprints(bool enabled, std::string& error);
bool get_blood_footprints() noexcept;
bool set_blood_max_spawned_pools(int32_t count, std::string& error);
int32_t get_blood_max_spawned_pools() noexcept;
bool set_blood_spawned_scale(float scale, std::string& error);
float get_blood_spawned_scale() noexcept;
bool clear_spawned_blood(std::string& error);
bool clean_player_blood(std::string& error);
void get_blood_settings(BloodSettingsSnapshot& out) noexcept;
bool reset_blood(std::string& error);

// Physics & persistent destruction
bool set_destruction(const DestructionSettingsSnapshot& in, std::string& error);
bool set_destruction_persistent(bool enabled, std::string& error);
bool set_destruction_full_physics_debris(bool enabled, std::string& error);
bool set_destruction_lifetime_scale(float scale, std::string& error);
bool set_destruction_max_pieces(int32_t max_pieces, std::string& error);
bool set_destruction_debris_fade_scale(float scale, std::string& error);
bool set_destruction_distance_scale(float scale, std::string& error);
bool set_destruction_lifetime_hook_scale(float scale, std::string& error);
bool set_destruction_fragility(int32_t fragility, std::string& error);
int32_t get_destruction_fragility() noexcept;
bool set_destruction_easy_shatter(bool enabled, std::string& error);
bool get_destruction_easy_shatter() noexcept;
bool set_destruction_contact_break_scale(float scale, std::string& error);
float get_destruction_contact_break_scale() noexcept;
bool set_destruction_debris_scatter_scale(float scale, std::string& error);
float get_destruction_debris_scatter_scale() noexcept;
bool set_destruction_debris_gravity_factor(float factor, std::string& error);
float get_destruction_debris_gravity_factor() noexcept;
bool set_destruction_debris_linear_damping(float damping, std::string& error);
float get_destruction_debris_linear_damping() noexcept;
bool set_destruction_debris_angular_damping(float damping, std::string& error);
float get_destruction_debris_angular_damping() noexcept;
bool set_destruction_debris_mass(float mass, std::string& error);
float get_destruction_debris_mass() noexcept;
bool set_destruction_damage_scale(float scale, std::string& error);
float get_destruction_damage_scale() noexcept;
bool set_destruction_one_hit_destroy(bool enabled, std::string& error);
bool get_destruction_one_hit_destroy() noexcept;
bool set_destruction_chain_reaction_scale(float scale, std::string& error);
float get_destruction_chain_reaction_scale() noexcept;
bool set_destruction_debris_no_cull(bool enabled, std::string& error);
bool get_destruction_debris_no_cull() noexcept;
bool set_destruction_debris_restitution(float restitution, std::string& error);
float get_destruction_debris_restitution() noexcept;
bool set_destruction_debris_friction(float friction, std::string& error);
float get_destruction_debris_friction() noexcept;
bool set_destruction_debris_max_linear_speed(float speed, std::string& error);
float get_destruction_debris_max_linear_speed() noexcept;
bool set_destruction_debris_max_angular_speed(float speed, std::string& error);
float get_destruction_debris_max_angular_speed() noexcept;
bool set_destruction_debris_density(float density, std::string& error);
float get_destruction_debris_density() noexcept;
bool set_destruction_unlock_disabled(int32_t mode, std::string& error);
int32_t get_destruction_unlock_disabled() noexcept;
bool set_air_density(float density, std::string& error);
float get_air_density() noexcept;
bool break_radius(float cx, float cy, float cz, float radius, int32_t attack_level, std::string& error);
bool wake_physics_area(float cx, float cy, float cz, float radius, std::string& error);
bool set_world_gravity_scale(float scale, std::string& error);
float get_world_gravity_scale() noexcept;
void get_destruction(DestructionSettingsSnapshot& out) noexcept;
bool reset_destruction(std::string& error);

// NPC collision
bool set_npc_collision(bool enabled, std::string& error);
bool get_npc_collision() noexcept;

// Ragdoll tuning, corpse persistence, free-fall / motor stiffness & trigger
void get_ragdoll_state(RagdollStateSnapshot& out, std::string& error);
bool trigger_ragdoll(int32_t preset_id, std::string& error);
bool trigger_ragdoll_actor(int32_t preset_id, std::uintptr_t target_actor_addr, std::string& error);
bool trigger_ragdoll_actor_ex(int32_t preset_id, std::uintptr_t target_actor_addr,
                              float duration_sec, std::string& error);
bool trigger_ragdoll_state_actor(int32_t pa_state, std::uintptr_t target_actor_addr,
                                 float duration_sec, std::string& error);
bool trigger_ragdoll_named_actor(const std::string& preset_name, std::uintptr_t target_actor_addr,
                                 float duration_sec, std::string& error);
bool trigger_living_fall(const LivingFallRequest& req, std::string& error);
using HasAggroFn = bool (*)(uint32_t actor_key, uint32_t target_key);
void on_game_frame(bool has_player_pos, float px, float py, float pz, HasAggroFn has_aggro) noexcept;

namespace detail {
constexpr bool is_canon_ptr(std::uintptr_t p) noexcept {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL;
}

// Preserve the original low-strength response. Above half the limit, approach
// the same cap smoothly so increasing flinch strength still affects both bones.
constexpr float flinch_bone_impulse(float requested, float cap) noexcept {
    const float half = 0.5f * cap;
    return requested <= half ? requested : cap - (half * half) / requested;
}

inline bool sprint_target_allowed(int32_t mode, uint32_t npc_key, uint32_t player_key,
                                  HasAggroFn has_aggro) {
    if (!npc_key || !player_key || npc_key == player_key) return false;
    return mode == 1 || (mode == 0 && has_aggro && has_aggro(npc_key, player_key));
}

enum class FallRoute { client_request, server_queue };

// The FRAME thread may only ask for a fall the way the game's own client does, and that is only
// for the player and only for a cliff fall. Everything else runs on the server thread.
constexpr FallRoute fall_route(bool is_player, bool cliff_fall, bool client_request_ready) noexcept {
    return is_player && cliff_fall && client_request_ready ? FallRoute::client_request
                                                           : FallRoute::server_queue;
}

enum class FallOutcome { unavailable, refused, accepted, fault };

// The game refuses CommonFalling in more situations than CommonCliffFall.
constexpr bool retry_as_cliff_fall(FallOutcome outcome, bool cliff_fall) noexcept {
    return outcome == FallOutcome::refused && !cliff_fall;
}

// Petting, picking up an animal and starting a grab reach the client as confirmed hits, but take
// no health. A hit is a wound only when the target loses health up to a second before the client
// hears of the hit, or while the hit waits. The server usually takes the health first.
constexpr uint64_t kHitDamageLookbackMs = 1000ULL;
constexpr uint64_t kHitDamageWaitMs = 250ULL;

enum class HitVerdict { wait, wound, no_damage };

// health_lost_ms is the target's last health loss, 0 for none.
constexpr HitVerdict judge_hit(uint64_t health_lost_ms, uint64_t hit_ms, uint64_t now_ms) noexcept {
    if (health_lost_ms != 0ULL && health_lost_ms + kHitDamageLookbackMs >= hit_ms) return HitVerdict::wound;
    return now_ms > hit_ms + kHitDamageWaitMs ? HitVerdict::no_damage : HitVerdict::wait;
}

// The last time each actor lost health. A full log forgets the actor whose loss is oldest.
class HealthLossLog {
public:
    static constexpr std::size_t capacity = 64;

    void record(uint32_t actor_key, uint64_t now_ms) noexcept {
        if (actor_key == 0u) return;
        Entry* slot = &entries_[0];
        for (Entry& e : entries_) {
            if (e.actor_key == actor_key) {
                slot = &e;
                break;
            }
            if (e.lost_ms < slot->lost_ms) slot = &e;
        }
        slot->actor_key = actor_key;
        slot->lost_ms = now_ms;
    }

    uint64_t last(uint32_t actor_key) const noexcept {
        if (actor_key == 0u) return 0ULL;
        for (const Entry& e : entries_) {
            if (e.actor_key == actor_key) return e.lost_ms;
        }
        return 0ULL;
    }

    void clear() noexcept {
        for (Entry& e : entries_) e = Entry{};
    }

private:
    struct Entry {
        uint32_t actor_key = 0;
        uint64_t lost_ms = 0;
    };
    Entry entries_[capacity]{};
};

// Reads the stored health of a status component. The component holds a pointer to its stat
// container, and GetStatEntry (47) wants that pointer, not the address of the field (PF-844).
// False when there is no health to read, so a target without any never counts as one at zero.
// The caller catches a read that faults.
template <typename GetStatEntry>
bool read_health(std::uintptr_t status_comp, std::uintptr_t off_container, std::uintptr_t off_current,
                 std::uintptr_t off_max, GetStatEntry get_stat_entry, int64_t& out_hp) {
    const auto container = *reinterpret_cast<const std::uintptr_t*>(status_comp + off_container);
    if (!is_canon_ptr(container)) return false;
    const auto entry = reinterpret_cast<std::uintptr_t>(get_stat_entry(container, uint16_t{0}));
    if (!is_canon_ptr(entry)) return false;
    if (*reinterpret_cast<const int64_t*>(entry + off_max) <= 0) return false;
    out_hp = *reinterpret_cast<const int64_t*>(entry + off_current);
    return true;
}
}  // namespace detail

bool set_ragdoll_tuning(const RagdollTuningSnapshot& in, std::string& error);
bool set_ragdoll_impulse_scale(float scale, std::string& error);
bool set_ragdoll_horizontal_scale(float scale, std::string& error);
bool set_ragdoll_upward_lift(float lift, std::string& error);
bool set_ragdoll_velocity_scale(float scale, std::string& error);
bool set_ragdoll_transition_scale(float scale, std::string& error);
bool set_corpse_lifetime_sec(float sec, std::string& error);
bool set_max_dead_bodies(int32_t count, std::string& error);
bool set_ragdoll_instant_free_fall(bool enabled, std::string& error);
bool set_ragdoll_motor_stiffness(float stiffness, std::string& error);
bool set_ragdoll_never_freeze(bool enabled, std::string& error);
bool set_ragdoll_unclamp_speed(bool enabled, std::string& error);
bool set_ragdoll_death_launch_scale(float scale, std::string& error);
bool set_ragdoll_gravity_factor(float factor, std::string& error);
bool set_ragdoll_linear_damping(float damping, std::string& error);
bool set_ragdoll_angular_damping(float damping, std::string& error);
bool set_ragdoll_frame0_death(bool enabled, std::string& error);
bool get_ragdoll_frame0_death() noexcept;
bool set_ragdoll_no_kill_animations(bool enabled, std::string& error);
bool get_ragdoll_no_kill_animations() noexcept;
bool set_ragdoll_reduce_hit_reactions(int32_t mode, std::string& error);
int32_t get_ragdoll_reduce_hit_reactions() noexcept;
bool set_ragdoll_bypass_fatal(bool enabled, std::string& error);
bool get_ragdoll_bypass_fatal() noexcept;
bool set_ragdoll_suppress_kill_slowmo(int32_t mode, std::string& error);
int32_t get_ragdoll_suppress_kill_slowmo() noexcept;
bool set_ragdoll_suppress_finisher_camera(int32_t mode, std::string& error);
int32_t get_ragdoll_suppress_finisher_camera() noexcept;
bool set_ragdoll_hit_flinch_enabled(bool enabled, std::string& error);
bool get_ragdoll_hit_flinch_enabled() noexcept;
bool set_ragdoll_hit_flinch_preset(int32_t pa_state, std::string& error);
int32_t get_ragdoll_hit_flinch_preset() noexcept;
bool set_ragdoll_hit_flinch_duration(float sec, std::string& error);
float get_ragdoll_hit_flinch_duration() noexcept;
bool set_ragdoll_hit_flinch_stiffness(float stiffness, std::string& error);
float get_ragdoll_hit_flinch_stiffness() noexcept;
bool set_ragdoll_hit_flinch_impulse(float impulse, std::string& error);
float get_ragdoll_hit_flinch_impulse() noexcept;
bool set_ragdoll_hit_flinch_cooldown(float sec, std::string& error);
float get_ragdoll_hit_flinch_cooldown() noexcept;
bool set_ragdoll_heavy_hit_trips(bool enabled, std::string& error);
bool get_ragdoll_heavy_hit_trips() noexcept;
bool set_ragdoll_heavy_hit_min_damage(float dmg, std::string& error);
float get_ragdoll_heavy_hit_min_damage() noexcept;
bool set_ragdoll_heavy_hit_chance(float chance, std::string& error);
float get_ragdoll_heavy_hit_chance() noexcept;
bool set_ragdoll_heavy_hit_cooldown(float sec, std::string& error);
float get_ragdoll_heavy_hit_cooldown() noexcept;
bool set_ragdoll_heavy_hit_impulse(float impulse, std::string& error);
float get_ragdoll_heavy_hit_impulse() noexcept;
bool set_ragdoll_sprint_bump_trips(bool enabled, std::string& error);
bool get_ragdoll_sprint_bump_trips() noexcept;
bool set_ragdoll_sprint_bump_target(int32_t target_mode, std::string& error);
int32_t get_ragdoll_sprint_bump_target() noexcept;
bool set_ragdoll_sprint_bump_min_speed(float speed_mps, std::string& error);
float get_ragdoll_sprint_bump_min_speed() noexcept;
bool set_ragdoll_sprint_bump_cooldown(float sec, std::string& error);
float get_ragdoll_sprint_bump_cooldown() noexcept;
bool set_ragdoll_sprint_bump_impulse(float impulse, std::string& error);
float get_ragdoll_sprint_bump_impulse() noexcept;
bool apply_ragdoll_impulse(std::uintptr_t target_actor_addr, float ix, float iy, float iz,
                           std::string& error);
bool blast_ragdolls(const std::vector<RagdollBlastTarget>& targets, uint32_t& out_applied,
                    std::string& error);
void get_ragdoll_tuning(RagdollTuningSnapshot& out) noexcept;
bool reset_ragdoll_tuning(std::string& error);
void reset_physics_runtime() noexcept;

// Cross-runtime queries used by havok_powers_runtime to avoid double-scaling
// death launch impulses and to apply horizontal/unclamp tuning cleanly.
bool is_in_death_launch_impulse() noexcept;
bool consume_death_launch_impulse_guard(std::uintptr_t ragdoll_inst) noexcept;
float get_ragdoll_horizontal_scale() noexcept;
float get_ragdoll_death_launch_scale() noexcept;
bool get_ragdoll_unclamp_speed() noexcept;

// Thread-local explicit ServerActor::Logout guard so mod-triggered despawns
// bypass dead-corpse persistence protection.
bool set_allow_explicit_logout(bool allow) noexcept;
struct ScopedExplicitLogoutGuard {
    bool prev_ = false;
    ScopedExplicitLogoutGuard() noexcept : prev_(set_allow_explicit_logout(true)) {}
    ~ScopedExplicitLogoutGuard() noexcept { (void)set_allow_explicit_logout(prev_); }
    ScopedExplicitLogoutGuard(const ScopedExplicitLogoutGuard&) = delete;
    ScopedExplicitLogoutGuard& operator=(const ScopedExplicitLogoutGuard&) = delete;
};

}  // namespace bsx::lua::blood_physics_runtime
