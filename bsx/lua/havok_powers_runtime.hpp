// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstdint>
#include <string>

namespace bsx::lua::havok_powers_runtime {

struct HavokRagdollExtSnapshot {
    float air_density = -1.0f;           // -1.0 = native; 0.0..20.0
    float motor_tau_scale = 1.0f;        // 0.0..5.0
    float motor_damping_scale = 1.0f;    // 0.0..5.0
    float motor_max_force_scale = 1.0f;  // 0.0..5.0
    float hierarchy_gain_scale = 1.0f;   // 0.0..5.0
    int32_t impulse_mode = 0;            // 0 = directional, 1 = limb_whip, 2 = spinless
    float directional_falloff = -1.0f;   // -1.0 = native; 0.0..1.0
    float point_falloff = -1.0f;         // -1.0 = native; 0.0..1.0
    bool corpse_piling = false;
    bool debris_hits_ragdolls = false;
    bool debris_hits_npcs = false;
    bool corpses_hit_npcs = false;
    float bowling_trip_threshold = 0.0f; // 0.0..30.0 m/s, 0 = off
    uint32_t bodies_blasted = 0;
    uint32_t bowling_trips_triggered = 0;
    uint32_t bone_impulses_applied = 0;
};

namespace detail {
// A fast body near an NPC, for bowling.
struct FlyingBody {
    std::uintptr_t owner = 0;    // the actor whose ragdoll it belongs to, 0 if no actor owns it
    bool ragdoll = false;        // it lies on a ragdoll collision layer
    bool owner_dead = false;
    float owner_speed = 0.0f;    // how fast the owner's hips move, m/s
};

// Debris, corpses and NPCs that are thrown knock a target over. Arms and legs swing faster than
// the body they belong to, so the target's own never count (PF-846), and somebody else's only when
// the hips fly too. Where owners can't be looked up, only debris is sure not to be the target's own.
constexpr bool knocks_over(const FlyingBody& b, std::uintptr_t target, std::uintptr_t player,
                           bool owners_known, float threshold) noexcept {
    if (b.owner == 0u) return !b.ragdoll || owners_known;
    if (b.owner == target || b.owner == player) return false;
    return b.owner_dead || b.owner_speed >= threshold;
}
}  // namespace detail

// World-space dynamic Havok body powers (two-phase queryAabb -> PhysicsWorldWriter)
bool blast_bodies(float cx, float cy, float cz, float radius, float strength,
                  float upward, float max_vel, bool affect_debris, bool affect_ragdolls,
                  uint32_t& out_count, std::string& error);
bool vortex_step(float cx, float cy, float cz, float radius, float pull, float swirl,
                 float lift, float max_vel, uint32_t& out_count, std::string& error);
bool antigrav_pulse(float cx, float cy, float cz, float radius, float lift_vel,
                    float duration_sec, float spin_vel, uint32_t& out_count, std::string& error);
bool set_air_density(float density, std::string& error);
float get_air_density() noexcept;

// Active ragdoll joint motor and hierarchy tuning
bool set_motor_tau_scale(float scale, std::string& error);
float get_motor_tau_scale() noexcept;
bool set_motor_damping_scale(float scale, std::string& error);
float get_motor_damping_scale() noexcept;
bool set_motor_max_force_scale(float scale, std::string& error);
float get_motor_max_force_scale() noexcept;
bool set_hierarchy_gain_scale(float scale, std::string& error);
float get_hierarchy_gain_scale() noexcept;

// Ragdoll impulse modes, bone-tree falloff, and targeted bone impulses
bool ensure_ragdoll_impulse_hook(std::string& error);
bool set_ragdoll_impulse_scale(float scale, std::string& error);
float get_ragdoll_impulse_scale() noexcept;
bool set_impulse_mode(int32_t mode, std::string& error);
int32_t get_impulse_mode() noexcept;
bool set_directional_falloff(float falloff, std::string& error);
float get_directional_falloff() noexcept;
bool set_point_falloff(float falloff, std::string& error);
float get_point_falloff() noexcept;
bool apply_bone_impulse(uint32_t actor_key, std::uintptr_t actor_addr,
                        const std::string& bone_name, bool has_world_point,
                        float px, float py, float pz,
                        float dx, float dy, float dz, float mag,
                        bool spinless, std::string& error,
                        bool living_only = false);
void cancel_pending_bone_impulses(uint32_t actor_key, std::uintptr_t actor_addr) noexcept;

// Live collision layer rules (TtCollisionFilter) and human bowling
bool set_corpse_piling(bool enabled, std::string& error);
bool get_corpse_piling() noexcept;
bool set_debris_hits_ragdolls(bool enabled, std::string& error);
bool get_debris_hits_ragdolls() noexcept;
bool set_debris_hits_npcs(bool enabled, std::string& error);
bool get_debris_hits_npcs() noexcept;
bool set_corpses_hit_npcs(bool enabled, std::string& error);
bool get_corpses_hit_npcs() noexcept;
bool set_bowling_trip_threshold(float speed_mps, std::string& error);
float get_bowling_trip_threshold() noexcept;
// The game took a fall. Bowling leaves the actor alone for its usual pause, whatever tripped it.
void note_accepted_fall(uint32_t actor_key, bool bowling) noexcept;

// Lifecycle
void on_game_frame() noexcept;
void get_snapshot(HavokRagdollExtSnapshot& out) noexcept;
void reset_ragdoll() noexcept;
void reset() noexcept;

}  // namespace bsx::lua::havok_powers_runtime
