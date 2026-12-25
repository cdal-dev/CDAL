// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
// Reads the player, the actors around the player, their stats and the weather from the running game.
// BSX.World/1 in BSX.asi and BSX.Lua both use it, so there is one copy of the game's actor layout.
// Everything here only reads. Windows only; the pieces that need no game are in ../lua/focus_view.hpp and
// ../lua/transform_math.hpp.
#include "../lua/cutscene_handle.hpp"
#include "../lua/focus_view.hpp"
#include "../lua/transform_math.hpp"

#include <cdal/cdal.h>
#include <cdal/ids.hpp>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

namespace bsx::actor_snapshot {

using lua::PositionPackedTransform;
using lua::compute_world_position;
using lua::compute_world_transform;
using lua::focus_view::CaptureBuffer;
using lua::focus_view::CapturedActor;
using lua::focus_view::CapturedFocusedPlayer;

constexpr std::uint32_t max_captured_actors = 256;
constexpr std::uint32_t max_scan_candidates = 2048;
constexpr std::uint64_t stale_snapshot_ms = 2000;
static_assert(max_captured_actors == std::size(CaptureBuffer{}.actors));

struct ActorCandidate {
    std::uintptr_t address = 0;
    double dist2 = 0.0;
};

// Addresses and offsets for the running game build. resolve_layout() fills it once; read-only after that.
struct Layout {
    std::uintptr_t addr_world_global = 0;
    std::uintptr_t addr_find_scope = 0;
    std::uintptr_t addr_release_scope = 0;
    std::uintptr_t addr_read_lock = 0;
    std::uintptr_t addr_get_stat_entry = 0;
    std::uintptr_t addr_get_value_at = 0;
    std::uintptr_t addr_get_clock_ms = 0;
    bsx::cutscene::Reader cutscene;  // 334, or 6324 + owner read scope from 1.0.0.3999
    std::uintptr_t addr_status_table = 0;
    std::uintptr_t vt_client_normal = 0;
    std::uintptr_t vt_client_child = 0;
    std::uintptr_t vt_client_equip = 0;
    std::uintptr_t vt_client_inv = 0;
    std::uintptr_t addr_is_safe_zone = 0;
    std::uintptr_t addr_is_town = 0;
    std::uintptr_t addr_is_in_battle = 0;
    std::uintptr_t addr_is_weapon_out = 0;
    std::uintptr_t addr_is_in_cc_state = 0;
    std::uintptr_t addr_get_weight_level = 0;
    std::uintptr_t addr_get_weather_mask = 0;
    std::uintptr_t addr_ui_owner_root = 0;
    std::uintptr_t off_world_actor_mgr = 0;
    std::uintptr_t off_mgr_registry = 0;
    std::uintptr_t off_mgr_controlled = 0;
    std::uintptr_t off_reg_actors = 0;
    std::uintptr_t off_reg_count = 0;
    std::uintptr_t off_actor_key = 0;
    std::uintptr_t off_actor_components = 0;
    std::uintptr_t off_comp_status = 0;
    std::uintptr_t off_status_dead = 0;
    std::uintptr_t off_status_fatal = 0; // 0 when this build has no value for it
    std::uintptr_t off_status_container = 0;
    std::uintptr_t off_status_char_row = 0;
    std::uintptr_t off_status_base_faction = 0;
    std::uintptr_t off_status_faction_overrides = 0;
    std::uintptr_t off_status_faction_override_count = 0;
    std::uintptr_t off_comp_equip = 0;
    std::uintptr_t off_comp_inventory = 0;
    std::uintptr_t off_equip_active_key = 0;
    std::uintptr_t off_equip_active_occ = 0;
    std::uintptr_t off_comp_tsync = 0;
    std::uintptr_t off_tsync_snapshot = 0;
    std::uintptr_t off_snapshot_relative = 0;
    std::uintptr_t off_def_capacity = 0;
    std::uintptr_t off_def_dir = 0;
    std::uintptr_t off_def_row = 0;
    std::uintptr_t def_stride = 0;
    std::uintptr_t off_def_row_key = 0;
    std::uintptr_t off_stat_current = 0;
    std::uintptr_t off_stat_max = 0;
    std::uintptr_t off_stat_overcap = 0;
    bool has_char_row_off = false;
    bool has_faction_off = false;
    bool has_equip_slot_off = false;
    bool def_name_in_entry = false;
    std::uintptr_t off_def_name = 0;
};

// The last captured actor list. The game's list hook writes it, readers copy `latest` under `lock`.
struct Capture {
    SRWLOCK lock = SRWLOCK_INIT;
    std::atomic_flag capture_busy = ATOMIC_FLAG_INIT;
    std::atomic<uint64_t> sequence{0};
    CaptureBuffer staging{};
    CaptureBuffer latest{};
    ActorCandidate candidates[max_scan_candidates]{};
    static constexpr uint32_t seen_cap = 8192;
    std::uintptr_t seen_addr[seen_cap]{};
    uint32_t seen_gen[seen_cap]{};
    uint32_t seen_epoch = 1;
};

inline bool seh_copy(void* dst, const void* src, std::size_t size) noexcept {
    __try {
        std::memcpy(dst, src, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline void fill_captured_actor(const Layout& s, std::uintptr_t a, std::uint32_t known_key, bool controlled,
                                CapturedActor& dst) noexcept {
    dst = {};
    dst.address = a;
    dst.key = known_key;
    if (!dst.key) (void)seh_copy(&dst.key, reinterpret_cast<const void*>(a + s.off_actor_key), sizeof dst.key);
    dst.controlled = controlled ? 1 : 0;
    std::uintptr_t vt = 0;
    if (seh_copy(&vt, reinterpret_cast<const void*>(a), sizeof vt) && vt) {
        if (s.vt_client_normal && vt == s.vt_client_normal) dst.kind = 1;
        else if (s.vt_client_child && vt == s.vt_client_child) dst.kind = 2;
    }
    std::uintptr_t comp = 0, status = 0, tsync = 0;
    if (seh_copy(&comp, reinterpret_cast<const void*>(a + s.off_actor_components), sizeof comp) && comp) {
        uint8_t dead_byte = 0;
        if (seh_copy(&status, reinterpret_cast<const void*>(comp + s.off_comp_status), sizeof status) && status) {
            if (seh_copy(&dead_byte, reinterpret_cast<const void*>(status + s.off_status_dead), sizeof dead_byte)) {
                dst.has_dead = 1;
                dst.dead = dead_byte != 0 ? 1 : 0;
            }
            uint8_t fatal_byte = 0;
            if (s.off_status_fatal &&
                seh_copy(&fatal_byte, reinterpret_cast<const void*>(status + s.off_status_fatal), sizeof fatal_byte)) {
                dst.has_dying = 1;
                dst.dying = fatal_byte != 0 ? 1 : 0;
            }
            if (s.has_char_row_off) {
                uint16_t crow = 0;
                if (seh_copy(&crow, reinterpret_cast<const void*>(status + s.off_status_char_row), sizeof crow)) {
                    dst.has_char_row = 1;
                    dst.char_row = crow;
                }
            }
            if (s.has_faction_off) {
                uint16_t base_fac = 0;
                std::uintptr_t ov_ptr = 0;
                uint32_t ov_cnt = 0;
                if (seh_copy(&base_fac, reinterpret_cast<const void*>(status + s.off_status_base_faction), sizeof base_fac)) {
                    dst.has_faction = 1;
                    dst.faction = base_fac;
                    if (seh_copy(&ov_ptr, reinterpret_cast<const void*>(status + s.off_status_faction_overrides), sizeof ov_ptr) &&
                        seh_copy(&ov_cnt, reinterpret_cast<const void*>(status + s.off_status_faction_override_count), sizeof ov_cnt) &&
                        ov_ptr && ov_cnt > 0 && ov_cnt <= 64) {
                        uint16_t ov_fac = 0;
                        if (seh_copy(&ov_fac, reinterpret_cast<const void*>(ov_ptr + static_cast<std::uintptr_t>(ov_cnt - 1) * 8 + 4), sizeof ov_fac))
                            dst.faction = ov_fac;
                    }
                }
            }
        }
        unsigned char xf[0x78]{};
        double pos[3]{};
        bool has_yaw = false;
        double yaw_deg = 0.0;
        const char* pos_err = nullptr;
        if (seh_copy(&tsync, reinterpret_cast<const void*>(comp + s.off_comp_tsync), sizeof tsync) && tsync &&
            seh_copy(xf, reinterpret_cast<const void*>(tsync + s.off_tsync_snapshot), sizeof xf) &&
            compute_world_transform(xf, s.off_snapshot_relative, pos, has_yaw, yaw_deg, pos_err)) {
            dst.has_position = 1;
            dst.position[0] = pos[0];
            dst.position[1] = pos[1];
            dst.position[2] = pos[2];
            if (has_yaw) {
                dst.has_yaw = 1;
                dst.yaw_deg = yaw_deg;
            }
        }
    }
}

inline bool try_read_actor_world_pos(const Layout& s, std::uintptr_t a, double (&pos)[3]) noexcept {
    std::uintptr_t comp = 0, tsync = 0;
    unsigned char xf[0x78]{};
    const char* err = nullptr;
    return seh_copy(&comp, reinterpret_cast<const void*>(a + s.off_actor_components), sizeof comp) && comp &&
           seh_copy(&tsync, reinterpret_cast<const void*>(comp + s.off_comp_tsync), sizeof tsync) && tsync &&
           seh_copy(xf, reinterpret_cast<const void*>(tsync + s.off_tsync_snapshot), sizeof xf) &&
           compute_world_position(xf, s.off_snapshot_relative, pos, err);
}

// Copies the actors around the player from the game's registry into c.latest. Call it only from the
// ClientActorManager::ActorListRead hook, where the game itself is reading the list. `focus` fills the
// focused-character part (BSX.Lua only).
template<class Focus>
inline void capture_actors(const Layout& s, Capture& c, std::uintptr_t mgr, Focus&& focus) noexcept {
    std::uintptr_t reg = 0, arr = 0, controlled = 0;
    uint32_t count = 0, ctrl_key = 0, copied = 0;
    if (!mgr || !seh_copy(&reg, reinterpret_cast<const void*>(mgr + s.off_mgr_registry), sizeof reg) || !reg)
        return;
    if (!seh_copy(&arr, reinterpret_cast<const void*>(reg + s.off_reg_actors), sizeof arr) ||
        !seh_copy(&count, reinterpret_cast<const void*>(reg + s.off_reg_count), sizeof count))
        return;
    (void)seh_copy(&controlled, reinterpret_cast<const void*>(mgr + s.off_mgr_controlled), sizeof controlled);
    bool have_ctrl_pos = false;
    double ctrl_pos[3]{};
    if (controlled) {
        (void)seh_copy(&ctrl_key, reinterpret_cast<const void*>(controlled + s.off_actor_key), sizeof ctrl_key);
        fill_captured_actor(s, controlled, ctrl_key, true, c.staging.actors[copied]);
        if (c.staging.actors[copied].has_position) {
            have_ctrl_pos = true;
            ctrl_pos[0] = c.staging.actors[copied].position[0];
            ctrl_pos[1] = c.staging.actors[copied].position[1];
            ctrl_pos[2] = c.staging.actors[copied].position[2];
        }
        ++copied;
    }

    if (++c.seen_epoch == 0u) {
        std::memset(c.seen_gen, 0, sizeof c.seen_gen);
        c.seen_epoch = 1u;
    }
    const uint32_t epoch = c.seen_epoch;
    uint32_t cand_count = 0;
    auto push_candidate = [&](std::uintptr_t a) noexcept {
        if (!a || a == controlled) return;
        if (a < 0x10000ULL || a >= 0x00007FFFFFFFFFFFULL || (a & 7ULL) != 0ULL) return;
        uint32_t slot = static_cast<uint32_t>(((a >> 4) ^ (a >> 17)) & (Capture::seen_cap - 1u));
        for (uint32_t probe = 0; probe < Capture::seen_cap; ++probe) {
            if (c.seen_gen[slot] != epoch) {
                c.seen_gen[slot] = epoch;
                c.seen_addr[slot] = a;
                break;
            }
            if (c.seen_addr[slot] == a) return;
            slot = (slot + 1u) & (Capture::seen_cap - 1u);
        }
        if (cand_count >= max_scan_candidates) return;
        double d2 = (std::numeric_limits<double>::max)();
        if (have_ctrl_pos) {
            double pos[3]{};
            if (try_read_actor_world_pos(s, a, pos)) {
                const double dx = pos[0] - ctrl_pos[0];
                const double dy = pos[1] - ctrl_pos[1];
                const double dz = pos[2] - ctrl_pos[2];
                d2 = dx * dx + dy * dy + dz * dz;
            }
        }
        c.candidates[cand_count++] = ActorCandidate{a, d2};
    };

    auto scan_flat_array = [&](std::uintptr_t array_ptr, uint32_t array_count) noexcept {
        if (!array_ptr || array_ptr < 0x10000ULL || array_ptr >= 0x00007FFFFFFFFFFFULL || array_count == 0u) return;
        const uint32_t n = (std::min)(array_count, max_scan_candidates);
        for (uint32_t i = 0; i < n; ++i) {
            std::uintptr_t a = 0;
            if (seh_copy(&a, reinterpret_cast<const void*>(array_ptr + static_cast<std::uintptr_t>(i) * sizeof(std::uintptr_t)), sizeof a) && a)
                push_candidate(a);
        }
    };

    // ClientActorRegistry on 1.0.0.3576 / 1.0.0.3732 splits active actors by actor type across
    // reg+0x58/+0x60 (non-zero actor types: NPCs, enemies, monsters), reg+0x28/+0x30 (type 0),
    // and reg+0x48/+0x50 (IDs 301/302). Scan all three and deduplicate with zero heap allocations.
    if (s.off_reg_actors == 0x48 && s.off_reg_count == 0x50) {
        std::uintptr_t aux_arr = 0;
        uint32_t aux_cnt = 0;
        if (seh_copy(&aux_arr, reinterpret_cast<const void*>(reg + 0x58), sizeof aux_arr) &&
            seh_copy(&aux_cnt, reinterpret_cast<const void*>(reg + 0x60), sizeof aux_cnt)) {
            scan_flat_array(aux_arr, aux_cnt);
        }
        aux_arr = 0; aux_cnt = 0;
        if (seh_copy(&aux_arr, reinterpret_cast<const void*>(reg + 0x28), sizeof aux_arr) &&
            seh_copy(&aux_cnt, reinterpret_cast<const void*>(reg + 0x30), sizeof aux_cnt)) {
            scan_flat_array(aux_arr, aux_cnt);
        }
    }
    scan_flat_array(arr, count);

    // Master registry hash map fallback at reg+0x88..+0xA0 (verified in FindActorByKey).
    if (cand_count == 0u && s.off_reg_actors == 0x48 && s.off_reg_count == 0x50) {
        uint32_t bucket_cap = 0, item_cnt = 0;
        std::uintptr_t buckets = 0, ptr_array = 0;
        if (seh_copy(&bucket_cap, reinterpret_cast<const void*>(reg + 0x88), sizeof bucket_cap) &&
            seh_copy(&item_cnt, reinterpret_cast<const void*>(reg + 0x8C), sizeof item_cnt) &&
            seh_copy(&buckets, reinterpret_cast<const void*>(reg + 0x98), sizeof buckets) &&
            seh_copy(&ptr_array, reinterpret_cast<const void*>(reg + 0xA0), sizeof ptr_array) &&
            bucket_cap > 0u && bucket_cap <= 8192u && item_cnt > 0u && buckets >= 0x10000ULL && ptr_array >= 0x10000ULL) {
            const uint32_t max_b = (std::min)(bucket_cap, 4096u);
            for (uint32_t b = 0; b < max_b && cand_count < max_scan_candidates; ++b) {
                const std::uintptr_t bucket_ptr = buckets + static_cast<std::uintptr_t>(b) * 0x100u;
                uint32_t bcount = 0;
                if (!seh_copy(&bcount, reinterpret_cast<const void*>(bucket_ptr), sizeof bcount) || bcount == 0u) continue;
                const uint32_t bn = (std::min)(bcount, 31u);
                for (uint32_t e = 0; e < bn && cand_count < max_scan_candidates; ++e) {
                    uint32_t idx = 0;
                    if (!seh_copy(&idx, reinterpret_cast<const void*>(bucket_ptr + static_cast<std::uintptr_t>(e) * 8u + 0x0Cu), sizeof idx) ||
                        idx >= 262144u)
                        continue;
                    std::uintptr_t node = 0, actor = 0;
                    if (seh_copy(&node, reinterpret_cast<const void*>(ptr_array + static_cast<std::uintptr_t>(idx) * sizeof(std::uintptr_t)), sizeof node) &&
                        node >= 0x10000ULL &&
                        seh_copy(&actor, reinterpret_cast<const void*>(node + 0x08u), sizeof actor) &&
                        actor) {
                        push_candidate(actor);
                    }
                }
            }
        }
    }

    const uint32_t rem_slots = max_captured_actors > copied ? (max_captured_actors - copied) : 0u;
    if (have_ctrl_pos && cand_count > 1u) {
        const uint32_t keep = (std::min)(cand_count, rem_slots);
        if (keep > 0u && keep < cand_count) {
            std::partial_sort(c.candidates, c.candidates + keep, c.candidates + cand_count,
                [](const ActorCandidate& x, const ActorCandidate& y) { return x.dist2 < y.dist2; });
        } else if (keep > 1u) {
            std::sort(c.candidates, c.candidates + cand_count,
                [](const ActorCandidate& x, const ActorCandidate& y) { return x.dist2 < y.dist2; });
        }
    }
    const uint32_t keep = (std::min)(cand_count, rem_slots);
    for (uint32_t k = 0; k < keep && copied < max_captured_actors; ++k) {
        fill_captured_actor(s, c.candidates[k].address, 0, false, c.staging.actors[copied++]);
    }

    focus(mgr, c.staging.focused);
    c.staging.sequence = c.sequence.fetch_add(1, std::memory_order_relaxed) + 1;
    c.staging.tick_ms = GetTickCount64();
    c.staging.manager = mgr;
    c.staging.controlled = controlled;
    c.staging.controlled_key = ctrl_key;
    c.staging.total_count = cand_count + (controlled ? 1u : 0u);
    c.staging.copied_count = copied;
    if (TryAcquireSRWLockExclusive(&c.lock)) {
        c.latest = c.staging;
        ReleaseSRWLockExclusive(&c.lock);
    }
}

inline bool seh_probe_cutscene(const Layout& s, std::uintptr_t mgr, std::uint32_t key, std::uint64_t& out_handle,
                               bool* fault = nullptr) noexcept {
    using find_scope_fn = void* (*)(void* mgr, uint64_t* scope, uint32_t key);
    using release_scope_fn = void (*)(uint64_t* scope);
    uint64_t scope[4]{0, 0, 0, 0};
    bool acquired = false;
    bool ok = false;
    __try {
        reinterpret_cast<find_scope_fn>(s.addr_find_scope)(reinterpret_cast<void*>(mgr), scope, key);
        acquired = true;
        const auto valid = *reinterpret_cast<const uint8_t*>(reinterpret_cast<const unsigned char*>(scope) + 0x10);
        const auto actor = static_cast<std::uintptr_t>(scope[1]);
        // bsx::cutscene checks the owner chain first and reads through 334 or, from 1.0.0.3999, 6324
        // under the owner's read scope.
        if (valid && actor) ok = bsx::cutscene::seh_cutscene_handle(s.cutscene, actor, out_handle);
        reinterpret_cast<release_scope_fn>(s.addr_release_scope)(scope);
        acquired = false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (fault) *fault = true;
        if (acquired) {
            __try { reinterpret_cast<release_scope_fn>(s.addr_release_scope)(scope); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        ok = false;
    }
    return ok;
}

// Out needs the has_* and value fields used here: WorldSnapshot in BSX.Lua, WorldView in BSX.asi.
template<class Out>
inline void seh_probe_controlled_env(const Layout& s, std::uintptr_t mgr, std::uint32_t key,
                                     std::uintptr_t expected_actor, Out& out) noexcept {
    if (!mgr || !key || !s.addr_find_scope || !s.addr_release_scope) return;
    if (!s.addr_is_safe_zone && !s.addr_is_town && !s.addr_get_weather_mask &&
        !s.has_equip_slot_off && !s.addr_is_in_battle && !s.addr_is_in_cc_state &&
        !s.addr_get_weight_level)
        return;
    using find_scope_fn = void* (*)(void* mgr, uint64_t* scope, uint32_t key);
    using release_scope_fn = void (*)(uint64_t* scope);
    using try_lock_fn = uint8_t (*)(void* lock, uint8_t shared);
    using unlock_fn = void (*)(void* lock, uint8_t shared);
    using is_flag_fn = uint8_t (*)(void* actor);
    using cc_state_fn = uint8_t (*)(void* actor, uint32_t cc_hash);
    using weight_lvl_fn = uint8_t (*)(void* holder);
    using weather_mask_fn = void (*)(void* actor, uint32_t* out_mask, uint8_t* out_flag);
    uint64_t scope[4]{0, 0, 0, 0};
    bool acquired = false;
    std::uintptr_t lock = 0, lock_vtable = 0, rel_addr = 0;
    bool lock_ok = true;
    bool lock_held = false;
    __try {
        reinterpret_cast<find_scope_fn>(s.addr_find_scope)(reinterpret_cast<void*>(mgr), scope, key);
        acquired = true;
        const auto valid = *reinterpret_cast<const uint8_t*>(reinterpret_cast<const unsigned char*>(scope) + 0x10);
        const auto actor = static_cast<std::uintptr_t>(scope[1]);
        if (valid && actor && (!expected_actor || actor == expected_actor)) {
            if (seh_copy(&lock, reinterpret_cast<const void*>(actor + 8), sizeof lock) && lock &&
                seh_copy(&lock_vtable, reinterpret_cast<const void*>(lock), sizeof lock_vtable) && lock_vtable &&
                seh_copy(&rel_addr, reinterpret_cast<const void*>(lock_vtable + 0x20), sizeof rel_addr) && rel_addr) {
                uint32_t lock_flags = 0;
                (void)seh_copy(&lock_flags, reinterpret_cast<const void*>(lock + 0x0C), sizeof lock_flags);
                if (!(lock_flags & 0x40000000u)) {
                    std::uintptr_t try_addr = 0;
                    if (seh_copy(&try_addr, reinterpret_cast<const void*>(lock_vtable + 0x28), sizeof try_addr) && try_addr) {
                        if (reinterpret_cast<try_lock_fn>(try_addr)(reinterpret_cast<void*>(lock), 1))
                            lock_held = true;
                        else
                            lock_ok = false;
                    }
                }
            }
            std::uintptr_t comp = 0, tsync = 0;
            if (lock_ok && seh_copy(&comp, reinterpret_cast<const void*>(actor + s.off_actor_components), sizeof comp) && comp) {
                if (s.has_equip_slot_off) {
                    std::uintptr_t equip = 0, equip_vt = 0, equip_owner = 0;
                    uint32_t skey = 0, socc = 0;
                    if (seh_copy(&equip, reinterpret_cast<const void*>(comp + s.off_comp_equip), sizeof equip) && equip &&
                        seh_copy(&equip_vt, reinterpret_cast<const void*>(equip), sizeof equip_vt) && equip_vt == s.vt_client_equip &&
                        seh_copy(&equip_owner, reinterpret_cast<const void*>(equip + 8), sizeof equip_owner) && equip_owner == actor &&
                        seh_copy(&skey, reinterpret_cast<const void*>(equip + s.off_equip_active_key), sizeof skey) &&
                        seh_copy(&socc, reinterpret_cast<const void*>(equip + s.off_equip_active_occ), sizeof socc)) {
                        out.has_active_slot = true;
                        out.active_slot_key = skey;
                        out.active_slot_occurrence = socc;
                        if (s.addr_is_weapon_out) {
                            out.weapon_out = reinterpret_cast<is_flag_fn>(s.addr_is_weapon_out)(
                                reinterpret_cast<void*>(equip)) != 0;
                            out.has_weapon_out = true;
                        }
                    }
                }
                if (s.addr_is_in_battle) {
                    std::uintptr_t type_obj = 0;
                    if (seh_copy(&type_obj, reinterpret_cast<const void*>(actor + 0x88), sizeof type_obj) && type_obj) {
                        out.in_battle = reinterpret_cast<is_flag_fn>(s.addr_is_in_battle)(
                            reinterpret_cast<void*>(actor)) != 0;
                        out.has_in_battle = true;
                    }
                }
                if (s.addr_get_weight_level && s.off_comp_inventory && s.vt_client_inv) {
                    std::uintptr_t inv = 0, inv_vt = 0, inv_owner = 0;
                    if (seh_copy(&inv, reinterpret_cast<const void*>(comp + s.off_comp_inventory), sizeof inv) && inv &&
                        seh_copy(&inv_vt, reinterpret_cast<const void*>(inv), sizeof inv_vt) && inv_vt == s.vt_client_inv &&
                        seh_copy(&inv_owner, reinterpret_cast<const void*>(inv + 8), sizeof inv_owner) && inv_owner == actor) {
                        out.weight_level = static_cast<int32_t>(
                            reinterpret_cast<weight_lvl_fn>(s.addr_get_weight_level)(reinterpret_cast<void*>(inv)));
                        out.has_weight_level = true;
                    }
                }
            }
            if (lock_held) {
                reinterpret_cast<unlock_fn>(rel_addr)(reinterpret_cast<void*>(lock), 1);
                lock_held = false;
            }
            if (lock_ok && comp) {
                if (seh_copy(&tsync, reinterpret_cast<const void*>(comp + s.off_comp_tsync), sizeof tsync) && tsync) {
                    std::uintptr_t regions = 0, p4b0 = 0, pb0 = 0, field_child = 0;
                    if (s.addr_is_town && seh_copy(&regions, reinterpret_cast<const void*>(tsync + 0x38), sizeof regions) && regions) {
                        out.in_town = reinterpret_cast<is_flag_fn>(s.addr_is_town)(reinterpret_cast<void*>(actor)) != 0;
                        out.has_in_town = true;
                    }
                    if (s.addr_is_safe_zone &&
                        seh_copy(&p4b0, reinterpret_cast<const void*>(tsync + 0x4B0), sizeof p4b0) && p4b0 &&
                        seh_copy(&pb0, reinterpret_cast<const void*>(comp + 0xB0), sizeof pb0) && pb0) {
                        out.in_safe_zone = reinterpret_cast<is_flag_fn>(s.addr_is_safe_zone)(reinterpret_cast<void*>(actor)) != 0;
                        out.has_in_safe_zone = true;
                    }
                    if (s.addr_get_weather_mask &&
                        seh_copy(&field_child, reinterpret_cast<const void*>(tsync + 8), sizeof field_child) && field_child) {
                        uint32_t mask = 0;
                        uint8_t ov_byte = 0;
                        reinterpret_cast<weather_mask_fn>(s.addr_get_weather_mask)(reinterpret_cast<void*>(actor), &mask, &ov_byte);
                        out.has_weather_mask = true;
                        out.weather_mask = mask;
                    }
                }
                if (s.addr_is_in_cc_state) {
                    std::uintptr_t c40 = 0, d_ptr = 0, s_ptr = 0;
                    if (seh_copy(&c40, reinterpret_cast<const void*>(comp + 0x40), sizeof c40) && c40 &&
                        seh_copy(&d_ptr, reinterpret_cast<const void*>(c40 + 0xB0), sizeof d_ptr) && d_ptr &&
                        seh_copy(&s_ptr, reinterpret_cast<const void*>(d_ptr), sizeof s_ptr) && s_ptr) {
                        std::uintptr_t lock_holder = 0;
                        if (seh_copy(&lock_holder, reinterpret_cast<const void*>(s_ptr + 8), sizeof lock_holder) && lock_holder) {
                            out.in_cc_state = reinterpret_cast<cc_state_fn>(s.addr_is_in_cc_state)(
                                reinterpret_cast<void*>(actor), 0) != 0;
                            out.has_in_cc_state = true;
                        }
                    }
                }
            }
        }
        reinterpret_cast<release_scope_fn>(s.addr_release_scope)(scope);
        acquired = false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (lock_held && lock && rel_addr) {
            __try { reinterpret_cast<unlock_fn>(rel_addr)(reinterpret_cast<void*>(lock), 1); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        if (acquired) {
            __try { reinterpret_cast<release_scope_fn>(s.addr_release_scope)(scope); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
    }
}

// 0 = loaded, 1 = outside the table, 2 = not loaded, 3 = unreadable.
inline int seh_check_stat_cached(const Layout& s, std::uint32_t stat_id) noexcept {
    std::uintptr_t table = 0, rows = 0, row = 0;
    uint32_t capacity = 0, row_key = 0;
    if (!seh_copy(&table, reinterpret_cast<const void*>(s.addr_status_table), sizeof table) || !table) return 2;
    if (!seh_copy(&capacity, reinterpret_cast<const void*>(table + s.off_def_capacity), sizeof capacity) || capacity > 65535) return 2;
    if (stat_id >= capacity) return 1;
    if (!seh_copy(&rows, reinterpret_cast<const void*>(table + s.off_def_dir), sizeof rows) || !rows) return 2;
    const std::uintptr_t entry_addr = rows + static_cast<std::uintptr_t>(stat_id) * s.def_stride + s.off_def_row;
    if (!seh_copy(&row, reinterpret_cast<const void*>(entry_addr), sizeof row) || !row) return 2;
    if (!seh_copy(&row_key, reinterpret_cast<const void*>(row + s.off_def_row_key), sizeof row_key)) return 3;
    return 0;
}

enum class StatErr : int { Ok = 0, ScopeUnavailable, LockBusy, NoStatus, NoEntry, Fault };

// Only pass private, non-allocating POD readers. Never call Lua inside a native scope.
// The optional continuation runs with a retained actor AFTER unlocking it.
// A game queue fault must propagate, never turn into a retry of the same move.
template<class Read, class After = std::nullptr_t>
inline StatErr seh_with_actor(const Layout& s, std::uintptr_t mgr, std::uint32_t actor_key, std::uintptr_t expected_actor,
                       Read read, bool try_only = false, After after = nullptr) noexcept {
    if (!mgr || !actor_key || !expected_actor || !s.addr_find_scope ||
        !s.addr_release_scope || !s.addr_read_lock) return StatErr::ScopeUnavailable;
    using find_scope_fn = void* (*)(void* mgr, uint64_t* scope, uint32_t key);
    using release_scope_fn = void (*)(uint64_t* scope);
    using read_lock_fn = void (*)(void** lock_scope, void* lock);
    using try_lock_fn = uint8_t (*)(void* lock, uint8_t shared);
    using unlock_fn = void (*)(void* lock, uint8_t shared);
    uint64_t scope[4]{0, 0, 0, 0};
    void* lock_scope = nullptr;
    void* lock = nullptr;
    std::uintptr_t lock_vtable = 0, rel_addr = 0;
    bool scope_acquired = false;
    bool lock_acquired = false;
    bool dispatching = false;
    StatErr err = StatErr::ScopeUnavailable;
    __try {
        reinterpret_cast<find_scope_fn>(s.addr_find_scope)(reinterpret_cast<void*>(mgr), scope, actor_key);
        scope_acquired = true;
        const auto valid = *reinterpret_cast<const uint8_t*>(reinterpret_cast<const unsigned char*>(scope) + 0x10);
        const auto actor = static_cast<std::uintptr_t>(scope[1]);
        if (valid && actor && actor == expected_actor) {
            if (seh_copy(&lock, reinterpret_cast<const void*>(actor + 8), sizeof lock) && lock &&
                seh_copy(&lock_vtable, reinterpret_cast<const void*>(lock), sizeof lock_vtable) && lock_vtable &&
                seh_copy(&rel_addr, reinterpret_cast<const void*>(lock_vtable + 0x20), sizeof rel_addr) && rel_addr) {
                uint32_t lock_flags = 0;
                (void)seh_copy(&lock_flags, static_cast<const unsigned char*>(lock) + 0x0C, sizeof lock_flags);
                bool can_read = false;
                if (!(lock_flags & 0x40000000u)) {
                    std::uintptr_t try_addr = 0;
                    if (seh_copy(&try_addr, reinterpret_cast<const void*>(lock_vtable + 0x28), sizeof try_addr) && try_addr) {
                        if (reinterpret_cast<try_lock_fn>(try_addr)(lock, 1)) {
                            lock_acquired = true;
                            can_read = true;
                        } else {
                            err = StatErr::LockBusy;
                        }
                    } else if (!try_only) {
                        reinterpret_cast<read_lock_fn>(s.addr_read_lock)(&lock_scope, lock);
                        lock_acquired = true;
                        can_read = true;
                    }
                } else {
                    can_read = true;
                }
                if (can_read) {
                    err = read(actor);
                    if (lock_acquired) {
                        lock_acquired = false;
                        reinterpret_cast<unlock_fn>(rel_addr)(lock, 1);
                    }
                    if constexpr (!std::is_same_v<After, std::nullptr_t>) {
                        if (err == StatErr::Ok) {
                            dispatching = true;
                            err = after(actor);
                            dispatching = false;
                        }
                    } else {
                        (void)after;
                    }
                }
            }
        }
        scope_acquired = false;
        reinterpret_cast<release_scope_fn>(s.addr_release_scope)(scope);
        return err;
    } __except (dispatching ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER) {
        if (lock_acquired && lock && rel_addr) {
            __try { reinterpret_cast<unlock_fn>(rel_addr)(lock, 1); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        if (scope_acquired) {
            __try { reinterpret_cast<release_scope_fn>(s.addr_release_scope)(scope); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        return StatErr::Fault;
    }
}

// Out: stat_id, current, stored, base_max, override_max, max, remainder.
template<class Out>
inline StatErr read_stat_locked(const Layout& s, std::uintptr_t actor, std::uint16_t stat_id, Out& out) noexcept {
    StatErr err = StatErr::ScopeUnavailable;
    using get_stat_entry_fn = void* (*)(void* container, uint16_t stat_id);
    using get_clock_ms_fn = uint64_t (*)(void);
    using get_value_at_fn = int64_t* (*)(void* entry, int64_t* out_val, uint64_t now_ms, uint16_t* out_rem);
    std::uintptr_t comp = 0, status = 0, container = 0;
    if (!seh_copy(&comp, reinterpret_cast<const void*>(actor + s.off_actor_components), sizeof comp) || !comp ||
        !seh_copy(&status, reinterpret_cast<const void*>(comp + s.off_comp_status), sizeof status) || !status ||
        !seh_copy(&container, reinterpret_cast<const void*>(status + s.off_status_container), sizeof container) || !container) {
        err = StatErr::NoStatus;
    } else {
        void* entry = reinterpret_cast<get_stat_entry_fn>(s.addr_get_stat_entry)(
            reinterpret_cast<void*>(container), stat_id);
        if (!entry) {
            err = StatErr::NoEntry;
        } else {
            const uint64_t now_ms = reinterpret_cast<get_clock_ms_fn>(s.addr_get_clock_ms)();
            int64_t live = 0, stored = 0, base_max = 0, over = 0;
            uint16_t rem = 0;
            reinterpret_cast<get_value_at_fn>(s.addr_get_value_at)(entry, &live, now_ms, &rem);
            const auto ep = reinterpret_cast<const unsigned char*>(entry);
            (void)seh_copy(&stored, ep + s.off_stat_current, sizeof stored);
            (void)seh_copy(&base_max, ep + s.off_stat_max, sizeof base_max);
            (void)seh_copy(&over, ep + s.off_stat_overcap, sizeof over);
            out.stat_id = stat_id;
            out.current = live;
            out.stored = stored;
            out.base_max = base_max;
            out.override_max = over;
            out.max = (over > 0 && base_max > INT64_MAX - over) ? INT64_MAX
                    : (over < 0 && base_max < INT64_MIN - over) ? INT64_MIN
                    : base_max + over;
            out.remainder = rem;
            err = StatErr::Ok;
        }
    }
    return err;
}

template<class Out>
inline StatErr seh_read_stat(const Layout& s, std::uintptr_t mgr, std::uint32_t actor_key, std::uintptr_t expected_actor,
                             std::uint16_t stat_id, Out& out) noexcept {
    if (!mgr || !actor_key || !expected_actor || !s.addr_find_scope || !s.addr_release_scope ||
        !s.addr_read_lock || !s.addr_get_stat_entry || !s.addr_get_clock_ms || !s.addr_get_value_at) {
        return StatErr::ScopeUnavailable;
    }
    return seh_with_actor(s, mgr, actor_key, expected_actor, [&](std::uintptr_t actor) noexcept {
        return read_stat_locked(s, actor, stat_id, out);
    });
}

inline bool live_manager_matches(const Layout& s, std::uintptr_t snap_mgr) noexcept {
    if (!snap_mgr) return false;
    std::uintptr_t live_world = 0, live_mgr = 0;
    return seh_copy(&live_world, reinterpret_cast<const void*>(s.addr_world_global), sizeof live_world) && live_world &&
           seh_copy(&live_mgr, reinterpret_cast<const void*>(live_world + s.off_world_actor_mgr), sizeof live_mgr) &&
           live_mgr == snap_mgr;
}

template<class Out>
inline void seh_read_weather_ctrl(const Layout& s, Out& out) noexcept {
    if (!s.addr_ui_owner_root) return;
    std::uintptr_t root = 0, ctrl = 0, start_ptr = 0, target_ptr = 0;
    uint32_t override_count = 0;
    float t[5]{}, from[5]{}, to[5]{};
    if (!seh_copy(&root, reinterpret_cast<const void*>(s.addr_ui_owner_root), sizeof root) || !root ||
        !seh_copy(&ctrl, reinterpret_cast<const void*>(root + 0x70), sizeof ctrl) || !ctrl ||
        !seh_copy(&override_count, reinterpret_cast<const void*>(ctrl + 0x88), sizeof override_count) ||
        override_count > 256 ||
        !seh_copy(&start_ptr, reinterpret_cast<const void*>(ctrl + 0x90), sizeof start_ptr) || !start_ptr ||
        !seh_copy(&target_ptr, reinterpret_cast<const void*>(ctrl + 0x98), sizeof target_ptr) || !target_ptr ||
        !seh_copy(t, reinterpret_cast<const void*>(ctrl + 0xA0), sizeof t) ||
        !seh_copy(from, reinterpret_cast<const void*>(start_ptr + 0x10), sizeof from) ||
        !seh_copy(to, reinterpret_cast<const void*>(target_ptr + 0x10), sizeof to)) {
        return;
    }
    float v[5]{};
    for (int i = 0; i < 5; ++i) {
        if (!std::isfinite(t[i]) || !std::isfinite(from[i]) || !std::isfinite(to[i])) return;
        const float w = t[i] < 0.0f ? 0.0f : (t[i] > 1.0f ? 1.0f : t[i]);
        v[i] = from[i] + (to[i] - from[i]) * w;
    }
    out.has_weather_ctrl = 1;
    out.weather_override_count = override_count;
    out.weather_precipitation = v[0];
    out.weather_humidity = v[1];
    out.weather_cloudiness = v[2];
    out.weather_wind_direction = v[3] * 57.295779513f;
    out.weather_wind_speed = v[4];
}

// For parts a feature can do without: false, and out unchanged, when this build has no stored value.
inline bool opt_addr_of(std::uint32_t id, std::uintptr_t& out) {
    cdal_entry_info info{};
    info.struct_size = sizeof info;
    if (!cdal_build_supports(id, 0) || cdal_lookup(id, &info) != CDAL_OK || !info.ok || !info.address)
        return false;
    out = info.address;
    return true;
}

inline bool opt_off_of(std::uint32_t id, std::uintptr_t& out) {
    cdal_entry_info info{};
    info.struct_size = sizeof info;
    if (!cdal_build_supports(id, 0) || cdal_lookup(id, &info) != CDAL_OK ||
        info.kind != CDAL_KIND_OFFSET || !info.ok || info.value > 0x10000)
        return false;
    out = static_cast<std::uintptr_t>(info.value);
    return true;
}

// Resolves every address and offset the readers need. req gets the IDs the snapshot can't do without, for the
// feature report. False with a reason when one of them is missing, so the caller can switch the feature off.
inline bool resolve_layout(Layout& s, std::vector<std::uint32_t>& req, std::string& error) {
    if (!cdal_build_matched()) { error = "snapshot provider requires exact game build match"; return false; }
    req = {
        cdal::ids::WorldSystem::sInstance,
        cdal::ids::WorldSystem::ActorManager,
        cdal::ids::ClientActorManager::ActorListRead,
        cdal::ids::ClientActorManager::ActorRegistry,
        cdal::ids::ClientActorManager::ControlledActor,
        cdal::ids::ClientActorRegistry::Actors,
        cdal::ids::ClientActorRegistry::ActorCount,
        cdal::ids::Actor::Key,
        cdal::ids::Actor::Components,
        cdal::ids::ActorComponents::Status,
        cdal::ids::CommonStatusActorComponent::DeadFlag,
        cdal::ids::CommonStatusActorComponent::StatContainer,
        cdal::ids::ActorComponents::TransformSync,
        cdal::ids::CommonTransformSyncActorComponent::TransformSnapshot,
        cdal::ids::TransformSnapshot::RelativeFrame,
        cdal::ids::ClientActorManager::FindActorScope,
        cdal::ids::ClientActorScope::Release,
        cdal::ids::ReadLockScope::Acquire,
        cdal::ids::StatusComponent::GetStatEntry,
        cdal::ids::StatEntry::GetValueAt,
        cdal::ids::GameClock::GetMilliseconds,
        cdal::ids::StatusInfo::sTable,
        cdal::ids::DefinitionTable::Capacity,
        cdal::ids::DefinitionRow::Key,
        cdal::ids::StatEntry::Current,
        cdal::ids::StatEntry::Max,
        cdal::ids::StatEntry::Overcap
    };
    for (uint32_t id : bsx::cutscene::required_ids())
        if (std::find(req.begin(), req.end(), id) == req.end()) req.push_back(id);
    uint64_t row_entries_val = 0, entry_row_val = 0, entry_name_val = 0;
    const bool has_205_def =
        cdal_build_supports(cdal::ids::DefinitionTable::RowEntries, 0) &&
        cdal_build_supports(cdal::ids::DefinitionEntry::Row, 0) &&
        cdal_value(cdal::ids::DefinitionTable::RowEntries, &row_entries_val) == CDAL_OK &&
        cdal_value(cdal::ids::DefinitionEntry::Row, &entry_row_val) == CDAL_OK;
    const bool has_206_name =
        has_205_def &&
        cdal_build_supports(cdal::ids::DefinitionEntry::InternalName, 0) &&
        cdal_value(cdal::ids::DefinitionEntry::InternalName, &entry_name_val) == CDAL_OK;
    if (has_205_def) {
        req.push_back(cdal::ids::DefinitionTable::RowEntries);
        req.push_back(cdal::ids::DefinitionEntry::Row);
        if (has_206_name) req.push_back(cdal::ids::DefinitionEntry::InternalName);
    } else {
        req.push_back(cdal::ids::DefinitionTable::CachedRows);
    }
    char missing[1024]{};
    if (cdal_require(req.data(), static_cast<uint32_t>(req.size()), missing, sizeof missing) != CDAL_OK) {
        error = missing[0] ? missing : cdal_last_error();
        return false;
    }
    for (uint32_t id : req) {
        if (!cdal_build_supports(id, 0)) {
            cdal_entry_info info{}; info.struct_size = sizeof info;
            cdal_lookup(id, &info);
            error = std::string(info.name ? info.name : "snapshot ID") + ": not supported by build database";
            return false;
        }
    }
    const auto addr_of = [&](uint32_t id, std::uintptr_t& out) -> bool {
        out = cdal_address(id);
        return out != 0;
    };
    const auto off_of = [&](uint32_t id, std::uintptr_t& out) -> bool {
        uint64_t v = 0;
        if (cdal_value(id, &v) != CDAL_OK || v > 0x10000) return false;
        out = static_cast<std::uintptr_t>(v);
        return true;
    };
    if (!(addr_of(cdal::ids::WorldSystem::sInstance, s.addr_world_global) &&
          addr_of(cdal::ids::ClientActorManager::FindActorScope, s.addr_find_scope) &&
          addr_of(cdal::ids::ClientActorScope::Release, s.addr_release_scope) &&
          addr_of(cdal::ids::ReadLockScope::Acquire, s.addr_read_lock) &&
          addr_of(cdal::ids::StatusComponent::GetStatEntry, s.addr_get_stat_entry) &&
          addr_of(cdal::ids::StatEntry::GetValueAt, s.addr_get_value_at) &&
          addr_of(cdal::ids::GameClock::GetMilliseconds, s.addr_get_clock_ms) &&
          addr_of(cdal::ids::StatusInfo::sTable, s.addr_status_table) &&
          off_of(cdal::ids::WorldSystem::ActorManager, s.off_world_actor_mgr) &&
          off_of(cdal::ids::ClientActorManager::ActorRegistry, s.off_mgr_registry) &&
          off_of(cdal::ids::ClientActorManager::ControlledActor, s.off_mgr_controlled) &&
          off_of(cdal::ids::ClientActorRegistry::Actors, s.off_reg_actors) &&
          off_of(cdal::ids::ClientActorRegistry::ActorCount, s.off_reg_count) &&
          off_of(cdal::ids::Actor::Key, s.off_actor_key) &&
          off_of(cdal::ids::Actor::Components, s.off_actor_components) &&
          off_of(cdal::ids::ActorComponents::Status, s.off_comp_status) &&
          off_of(cdal::ids::CommonStatusActorComponent::DeadFlag, s.off_status_dead) &&
          off_of(cdal::ids::CommonStatusActorComponent::StatContainer, s.off_status_container) &&
          off_of(cdal::ids::ActorComponents::TransformSync, s.off_comp_tsync) &&
          off_of(cdal::ids::CommonTransformSyncActorComponent::TransformSnapshot, s.off_tsync_snapshot) &&
          off_of(cdal::ids::TransformSnapshot::RelativeFrame, s.off_snapshot_relative) &&
          off_of(cdal::ids::DefinitionTable::Capacity, s.off_def_capacity) &&
          off_of(cdal::ids::DefinitionRow::Key, s.off_def_row_key) &&
          off_of(cdal::ids::StatEntry::Current, s.off_stat_current) &&
          off_of(cdal::ids::StatEntry::Max, s.off_stat_max) &&
          off_of(cdal::ids::StatEntry::Overcap, s.off_stat_overcap))) {
        error = "invalid snapshot ID address or offset";
        return false;
    }
    s.cutscene = bsx::cutscene::resolve();
    if (!s.cutscene.ready()) {
        error = "no cutscene handle path on this build";
        return false;
    }
    if (s.off_snapshot_relative < sizeof(PositionPackedTransform) ||
        s.off_snapshot_relative > 0x78 - sizeof(PositionPackedTransform) ||
        s.off_snapshot_relative % alignof(float) != 0) {
        error = "invalid relative transform offset";
        return false;
    }
    if (has_205_def) {
        s.off_def_dir = static_cast<std::uintptr_t>(row_entries_val);
        s.off_def_row = static_cast<std::uintptr_t>(entry_row_val);
        s.def_name_in_entry = has_206_name;
        s.def_stride = has_206_name ? 0x30 : 0x18;
        if (s.off_def_row + sizeof(std::uintptr_t) > s.def_stride ||
            (has_206_name && entry_name_val + sizeof(std::uintptr_t) > s.def_stride)) {
            error = "invalid definition entry layout";
            return false;
        }
    } else {
        if (!off_of(cdal::ids::DefinitionTable::CachedRows, s.off_def_dir)) {
            error = "invalid DefinitionTable::CachedRows offset";
            return false;
        }
        s.off_def_row = 0;
        s.def_name_in_entry = false;
        s.def_stride = sizeof(std::uintptr_t);
    }
    (void)opt_addr_of(cdal::ids::pa::ClientNormalInGameActor::vftable, s.vt_client_normal);
    (void)opt_addr_of(cdal::ids::pa::ClientChildOnlyInGameActor::vftable, s.vt_client_child);
    (void)opt_addr_of(cdal::ids::pa::ClientInventoryActorComponent::vftable, s.vt_client_inv);
    (void)opt_off_of(cdal::ids::ActorComponents::Inventory, s.off_comp_inventory);
    (void)opt_addr_of(cdal::ids::Actor::IsInSafeZone, s.addr_is_safe_zone);
    (void)opt_addr_of(cdal::ids::Actor::IsInTown, s.addr_is_town);
    (void)opt_addr_of(cdal::ids::Actor::IsInBattle, s.addr_is_in_battle);
    (void)opt_addr_of(cdal::ids::CommonEquipSlotActorComponent::IsWeaponOut, s.addr_is_weapon_out);
    (void)opt_addr_of(cdal::ids::Actor::IsInCCState, s.addr_is_in_cc_state);
    (void)opt_addr_of(cdal::ids::Inventory::GetWeightLevel, s.addr_get_weight_level);
    (void)opt_addr_of(cdal::ids::ActorWeather::GetStateMask, s.addr_get_weather_mask);
    (void)opt_addr_of(cdal::ids::UiPhaseManager::OwnerRoot, s.addr_ui_owner_root);
    (void)opt_off_of(cdal::ids::CommonStatusActorComponent::FatalFlag, s.off_status_fatal);
    s.has_char_row_off = opt_off_of(cdal::ids::CommonStatusActorComponent::CharacterInfoRow, s.off_status_char_row);
    s.has_faction_off =
        opt_off_of(cdal::ids::CommonStatusActorComponent::BaseFaction, s.off_status_base_faction) &&
        opt_off_of(cdal::ids::CommonStatusActorComponent::FactionOverrides, s.off_status_faction_overrides) &&
        opt_off_of(cdal::ids::CommonStatusActorComponent::FactionOverrideCount, s.off_status_faction_override_count);
    s.has_equip_slot_off =
        opt_addr_of(cdal::ids::pa::ClientEquipSlotActorComponent::vftable, s.vt_client_equip) &&
        opt_off_of(cdal::ids::ActorComponents::Equipment, s.off_comp_equip) &&
        opt_off_of(cdal::ids::CommonEquipSlotActorComponent::ActiveSlotNameKey, s.off_equip_active_key) &&
        opt_off_of(cdal::ids::CommonEquipSlotActorComponent::ActiveSlotOccurrence, s.off_equip_active_occ);
    (void)opt_addr_of(cdal::ids::pa::ClientEquipSlotActorComponent::vftable, s.vt_client_equip);
    (void)opt_off_of(cdal::ids::ActorComponents::Equipment, s.off_comp_equip);
    if (s.def_name_in_entry) {
        s.off_def_name = static_cast<std::uintptr_t>(entry_name_val);
    }
    return true;
}

}  // namespace bsx::actor_snapshot
