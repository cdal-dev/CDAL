// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstdint>
#include <string>

namespace bsx::lua::combat_anim_runtime {

struct CombatAnimSnapshot {
    int32_t reduce_hit_reactions_mode = 0;       // 0..3 (3 = full server + ActionRestriction anim strip)
    bool no_kill_animations = false;             // server yaw/pushback strip + DispatchDeadAction dl=0
    float hit_reaction_duration_scale = 1.0f;    // 0.0..1.0 (scales DamagedActionRestriction duration)
    float hit_pushback_scale = 1.0f;             // 0.0..2.0 (scales CharCtrlSub48 pushback slide)
    int32_t disable_finisher_grabs = 0;          // 0 = off, 1 = fatal_groggy, 2 = lethal_assassination
    float finisher_hp_threshold = 0.25f;         // 0.0..0.5 (HP ratio cutoff for mode 2)
    float player_hitstop_scale = 1.0f;           // 0.0..2.0 (per-actor hitstop scale for player)
    float npc_hitstop_scale = 1.0f;              // 0.0..2.0 (per-actor hitstop scale for NPCs)
    float player_attack_anim_speed = 1.0f;       // 0.5..3.0 (synchronized client + server)
    float player_recovery_speed = 1.0f;          // 1.0..3.0 (recovery/cancel FrameTag tail only)
    float npc_hit_reaction_speed = 1.0f;         // 1.0..4.0 (NPC DamagedActionRestriction speed)
    float attack_cancel_window_scale = 1.0f;     // 0.0..1.0 (1.0 = vanilla, 0.0 = up to 50% earlier cancel)
    bool suppress_combat_camera_lock = false;    // suppresses lock-on / camera-rotate / input-block in battle
    bool suppress_forced_attack_rotation = false;// suppresses ClientFrameEventRotate for player in battle

    uint32_t server_reactions_stripped = 0;
    uint32_t reaction_anims_blocked = 0;
    uint32_t finisher_grabs_blocked = 0;
    uint32_t hitstops_scaled = 0;
    uint32_t camera_locks_suppressed = 0;
    uint32_t forced_rotations_suppressed = 0;
};

bool set_reduce_hit_reactions_mode(int32_t mode, std::string& error);
int32_t get_reduce_hit_reactions_mode() noexcept;

bool set_no_kill_animations(bool enabled, std::string& error);
bool get_no_kill_animations() noexcept;

bool set_hit_reaction_duration_scale(float scale, std::string& error);
float get_hit_reaction_duration_scale() noexcept;

bool set_hit_pushback_scale(float scale, std::string& error);
float get_hit_pushback_scale() noexcept;

bool set_disable_finisher_grabs(int32_t mode, std::string& error);
int32_t get_disable_finisher_grabs() noexcept;

bool set_finisher_hp_threshold(float threshold, std::string& error);
float get_finisher_hp_threshold() noexcept;

bool set_player_hitstop_scale(float scale, std::string& error);
float get_player_hitstop_scale() noexcept;

bool set_npc_hitstop_scale(float scale, std::string& error);
float get_npc_hitstop_scale() noexcept;

bool set_player_attack_anim_speed(float speed, std::string& error);
float get_player_attack_anim_speed() noexcept;

bool set_player_recovery_speed(float speed, std::string& error);
float get_player_recovery_speed() noexcept;

bool set_npc_hit_reaction_speed(float speed, std::string& error);
float get_npc_hit_reaction_speed() noexcept;

bool set_attack_cancel_window_scale(float scale, std::string& error);
float get_attack_cancel_window_scale() noexcept;

bool set_suppress_combat_camera_lock(bool enabled, std::string& error);
bool get_suppress_combat_camera_lock() noexcept;

bool set_suppress_forced_attack_rotation(bool enabled, std::string& error);
bool get_suppress_forced_attack_rotation() noexcept;

bool set_suppress_all_combat_hitstop(bool enabled, std::string& error);
bool get_suppress_all_combat_hitstop() noexcept;

bool set_suppress_all_combat_camera_cuts(bool enabled, std::string& error);
bool get_suppress_all_combat_camera_cuts() noexcept;

void record_combat_activity(bool is_lethal) noexcept;
bool is_recent_combat_activity(uint64_t window_ms) noexcept;
bool is_recent_lethal_activity(uint64_t window_ms) noexcept;
bool is_actor_in_attack_action(std::uintptr_t actor) noexcept;

void get_snapshot(CombatAnimSnapshot& out) noexcept;
void reset() noexcept;

}  // namespace bsx::lua::combat_anim_runtime
