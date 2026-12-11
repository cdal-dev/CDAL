// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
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

namespace detail {

inline bool parse_build_pushback_arity(const uint8_t* body, std::size_t len, uint32_t& out_arity) noexcept {
    out_arity = 0;
    if (!body || len < 0x30u) return false;
    uint32_t pushes = 0;
    uint32_t sub_rsp = 0;
    bool have_sub = false;
    const std::size_t pro_lim = len < 0x30u ? len : 0x30u;
    std::size_t i = 0;
    while (i < pro_lim) {
        const uint8_t b = body[i];
        if ((b == 0x48u || b == 0x4Cu) && i + 5u <= pro_lim && body[i + 1] == 0x89u && body[i + 3] == 0x24u) {
            const uint8_t modrm = body[i + 2];
            if ((modrm & 0xC7u) == 0x44u) {
                i += 5u;
                continue;
            }
            if ((modrm & 0xC7u) == 0x84u && i + 8u <= pro_lim) {
                i += 8u;
                continue;
            }
        }
        if (b >= 0x50u && b <= 0x57u) {
            pushes += 8u;
            i += 1u;
            continue;
        }
        if (b == 0x41u && i + 2u <= pro_lim && body[i + 1] >= 0x50u && body[i + 1] <= 0x57u) {
            pushes += 8u;
            i += 2u;
            continue;
        }
        if (b == 0x48u && i + 4u <= pro_lim && body[i + 1] == 0x83u && body[i + 2] == 0xECu) {
            sub_rsp = body[i + 3];
            have_sub = true;
            break;
        }
        if (b == 0x48u && i + 7u <= pro_lim && body[i + 1] == 0x81u && body[i + 2] == 0xECu) {
            uint32_t imm = 0;
            std::memcpy(&imm, body + i + 3, sizeof imm);
            if (imm > 0x2000u) return false;
            sub_rsp = imm;
            have_sub = true;
            break;
        }
        break;
    }
    if (!have_sub) return false;
    const uint32_t frame_bytes = pushes + sub_rsp;
    for (std::size_t j = 0; j + 8u <= len; ++j) {
        uint32_t disp = 0;
        std::size_t after = 0;
        if (body[j] == 0x48u && body[j + 1] == 0x8Bu && body[j + 2] == 0x8Cu && body[j + 3] == 0x24u && j + 8u <= len) {
            std::memcpy(&disp, body + j + 4, sizeof disp);
            after = j + 8u;
        } else if (body[j] == 0x48u && body[j + 1] == 0x8Bu && body[j + 2] == 0x4Cu && body[j + 3] == 0x24u && j + 5u <= len) {
            disp = body[j + 4];
            after = j + 5u;
        } else {
            continue;
        }
        const std::size_t win_end = (after + 12u < len) ? (after + 12u) : len;
        bool saw_store = false;
        for (std::size_t k = after; k + 4u <= win_end; ++k) {
            if ((body[k] == 0xC5u && body[k + 1] == 0xFBu && body[k + 2] == 0x11u && body[k + 3] == 0x01u) ||
                (body[k] == 0xF2u && body[k + 1] == 0x0Fu && body[k + 2] == 0x11u && body[k + 3] == 0x01u)) {
                saw_store = true;
                break;
            }
        }
        if (!saw_store || disp < frame_bytes) continue;
        const uint32_t entry_off = disp - frame_bytes;
        if (entry_off == 0x30u) {
            out_arity = 6u;
            return true;
        }
        if (entry_off == 0x38u) {
            out_arity = 7u;
            return true;
        }
    }
    return false;
}

inline bool parse_post_process_hit_entry_offsets(const uint8_t* body, std::size_t len,
                                                 std::uintptr_t& out_flags_off,
                                                 std::uintptr_t& out_hit_bits_off) noexcept {
    out_flags_off = 0;
    out_hit_bits_off = 0;
    if (!body || len < 0x80u) return false;
    std::uintptr_t flags = 0;
    std::uintptr_t hit_bits = 0;
    for (std::size_t i = 0; i + 8u <= len; ++i) {
        if (body[i] == 0x41u && body[i + 1] == 0xF6u && body[i + 2] == 0x80u) {
            uint32_t disp = 0;
            std::memcpy(&disp, body + i + 3, sizeof disp);
            const uint8_t imm = body[i + 7];
            if (imm == 0x01u && hit_bits == 0u && disp >= 0x80u && disp <= 0x400u) {
                hit_bits = disp;
            } else if (imm == 0x10u && flags == 0u && disp >= 0x80u && disp <= 0x400u) {
                flags = disp;
            }
        } else if (body[i] == 0xF6u && body[i + 1] == 0x86u && i + 7u <= len) {
            uint32_t disp = 0;
            std::memcpy(&disp, body + i + 2, sizeof disp);
            const uint8_t imm = body[i + 6];
            if (imm == 0x10u && flags == 0u && disp >= 0x80u && disp <= 0x400u) {
                flags = disp;
            } else if (imm == 0x01u && hit_bits == 0u && disp >= 0x80u && disp <= 0x400u) {
                hit_bits = disp;
            }
        }
    }
    if (flags == 0u || hit_bits == 0u || hit_bits <= flags || (hit_bits - flags) > 0x40u) {
        return false;
    }
    out_flags_off = flags;
    out_hit_bits_off = hit_bits;
    return true;
}

}  // namespace detail

}  // namespace bsx::lua::combat_anim_runtime
