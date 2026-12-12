// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "host.hpp"
#include <algorithm>
#include <atomic>

namespace bsx::lua::server_commands {
constexpr uint32_t max_queued_commands = 128;

enum class CmdKind : uint8_t {
    StatAdd = 0,
    InventoryAdd = 1,
    InventoryRemove = 2,
    Teleport = 3,
    ApplyBuff = 4,
    RemoveBuff = 5,
    ClearBuffs = 6,
    AddGroggy = 7,
    SyncFallDamage = 8,
    SyncStatBonuses = 9,
    SpawnActor = 10,
    DespawnActor = 11,
    ServerTeleport = 12,
    SpawnProp = 13,
    DespawnProp = 14,
};

struct Command {
    CmdKind kind = CmdKind::StatAdd;
    uint32_t target_key = 0;
    uint32_t stat_id = 0;
    int64_t delta = 0;
    uint16_t row = 0;
    uint16_t bucket = 0;
    int16_t slot = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    bool has_yaw = false;
    float yaw_deg = 0.0f;
    uint32_t buff_duration_ms = 0;
    uint16_t skill_row = 0xFFFFu;
    uint32_t skill_level = 1;
    uint32_t buff_index = 0;
    uint32_t buff_uid = 0;
    int32_t groggy_amount = 0;
    uint16_t groggy_selector = 0xFFFFu;
    uint32_t character_key = 0;
    uint8_t ally_group = 1;
    uint8_t spawn_count = 1;
    bool pacify = false;
    uint32_t gimmick_key = 0;
    float prop_scale = 1.0f;
    char prefab_path[260]{};
    SpawnTarget spawn{};
};

// Called under the server queue lock. Only the server thread pops commands.
// It finishes each command before popping the next one.
class Queue {
    struct Clear {
        CmdKind kind;
        uint64_t owner;
    };
    Command commands[max_queued_commands]{};
    uint32_t head = 0, count = 0;
    std::vector<Clear> deferred;
    uint64_t actor_in_flight = 0, prop_in_flight = 0;

public:
    uint32_t size() const noexcept { return count + static_cast<uint32_t>(deferred.size()); }

    void reset() noexcept {
        head = count = 0;
        deferred.clear();
        actor_in_flight = prop_in_flight = 0;
    }

    template<class HasSpawns>
    bool push(const Command& cmd, HasSpawns has_spawns) {
        const auto owner = cmd.spawn.owner;
        if (owner && !cmd.spawn.actor_key && !cmd.spawn.summon_id &&
            (cmd.kind == CmdKind::DespawnActor || cmd.kind == CmdKind::DespawnProp)) {
            const bool actors = cmd.kind == CmdKind::DespawnActor;
            const auto create = actors ? CmdKind::SpawnActor : CmdKind::SpawnProp;
            // Cancel this owner's waiting creates, preserving unrelated FIFO order across wrap.
            uint32_t kept = 0;
            for (uint32_t i = 0; i < count; ++i) {
                const auto& pending = commands[(head + i) % max_queued_commands];
                if (pending.kind == create && pending.spawn.owner == owner) continue;
                if (kept != i) commands[(head + kept) % max_queued_commands] = pending;
                ++kept;
            }
            count = kept;
            if (count == max_queued_commands) {
                // A reload cannot retry after the old script load is gone. Keep at most
                // one clear per live owner and kind, plus the single in-flight create.
                if (owner != (actors ? actor_in_flight : prop_in_flight) && !has_spawns(owner, actors))
                    return true;
                for (const auto& clear : deferred)
                    if (clear.owner == owner && clear.kind == cmd.kind) return true;
                deferred.push_back({cmd.kind, owner});
                return true;
            }
        }
        if (count == max_queued_commands) return false;
        commands[(head + count) % max_queued_commands] = cmd;
        ++count;
        return true;
    }

    bool pop(Command& cmd) {
        actor_in_flight = prop_in_flight = 0;
        // Consume a normal drain slot. Never evict another owner's work or let
        // a later create run before a deferred clear.
        if (!deferred.empty()) {
            cmd = {};
            cmd.kind = deferred.front().kind;
            cmd.spawn.owner = deferred.front().owner;
            deferred.erase(deferred.begin());
            return true;
        }
        if (!count) return false;
        cmd = commands[head];
        head = (head + 1) % max_queued_commands;
        --count;
        if (cmd.kind == CmdKind::SpawnActor) actor_in_flight = cmd.spawn.owner;
        if (cmd.kind == CmdKind::SpawnProp) prop_in_flight = cmd.spawn.owner;
        return true;
    }
};

// All record and key access is under spawned_lock. Only active() is lock-free.
// Track standalone set_actor_pacified requests separately from arena records.
template<class Actor, class Prop>
struct Spawns {
    std::vector<Actor> actors;
    std::vector<Prop> props;
    std::vector<uint32_t> explicit_keys, passive_keys;
    std::atomic<bool> any_pacified{false};

    bool active() const noexcept { return any_pacified.load(std::memory_order_acquire); }

    bool has_owner(uint64_t owner, bool is_actor) const {
        const auto owned = [owner](const auto& r) { return r.spawn_owner == owner; };
        return is_actor ? std::any_of(actors.begin(), actors.end(), owned)
                        : std::any_of(props.begin(), props.end(), owned);
    }

    bool pacified(uint32_t key) const {
        return std::find(passive_keys.begin(), passive_keys.end(), key) != passive_keys.end() ||
               std::find(explicit_keys.begin(), explicit_keys.end(), key) != explicit_keys.end();
    }

    void refresh() {
        passive_keys.clear();
        for (const auto& r : actors)
            if (r.pacified) passive_keys.push_back(r.actor_key);
        any_pacified.store(!passive_keys.empty() || !explicit_keys.empty(), std::memory_order_release);
    }

    void set_pacified(uint32_t key, bool enabled) {
        // A later mode change on an arena actor expires with the same record.
        bool tracked = false;
        for (auto& r : actors) {
            if (r.actor_key != key) continue;
            r.pacified = enabled;
            tracked = true;
        }
        const auto it = std::find(explicit_keys.begin(), explicit_keys.end(), key);
        if (enabled) {
            if (!tracked && it == explicit_keys.end()) explicit_keys.push_back(key);
        } else {
            if (it != explicit_keys.end()) explicit_keys.erase(it);
        }
        refresh();
    }

    template<class Record>
    void remember(std::vector<Record>& records, const Record& rec) {
        // Summon IDs can change hands across kinds after gameplay destroys a spawn.
        auto invalidate = [&](auto& entries) {
            entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const auto& r) {
                return r.summon_id == rec.summon_id || r.actor_key == rec.actor_key;
            }), entries.end());
        };
        invalidate(actors);
        invalidate(props);
        records.push_back(rec);
        refresh();
    }

    template<class Record>
    std::vector<SpawnTarget> retire(std::vector<Record>& records, const SpawnTarget& selection) {
        std::vector<SpawnTarget> targets;
        for (const auto& r : records)
            if (selection.matches(r)) targets.push_back({r.spawn_owner, r.actor_key, r.summon_id});
        records.erase(std::remove_if(records.begin(), records.end(),
            [&](const auto& r) { return selection.matches(r); }), records.end());
        // Retire even if logout later reports that the actor is already gone.
        refresh();
        return targets;
    }

    void reset() {
        actors.clear();
        props.clear();
        refresh();
    }
};
}
