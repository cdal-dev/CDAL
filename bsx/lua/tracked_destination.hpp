// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

// The mission the player tracks and the position the map guides to for it. Two separate pieces of game state:
// the client quest manager holds the tracked MissionInfo row, and the map destination record holds a key and a
// position. The position counts only while the record's key names the tracked row.
namespace bsx::lua::tracked_destination {

inline constexpr uint16_t no_mission = 0xFFFF;  // ClientQuestManager::TrackedMission without a tracked mission
inline constexpr uint8_t mission_type = 2;      // MapDestination::KeyType of a mission
inline constexpr int max_attempts = 3;

inline constexpr const char* reason_nothing = "nothing is tracked";
inline constexpr const char* reason_component = "the player's quest component was not found";
inline constexpr const char* reason_manager = "the player's quest manager was not found";
inline constexpr const char* reason_unreadable = "tracked destination state could not be read";
inline constexpr const char* reason_changed = "the tracked destination changed during the read; try again";
inline constexpr const char* reason_definition = "the tracked mission's definition could not be read";

// Every field comes from a CDAL ID. The record's key is at +0, pinned by MapDestination::KeyType's signature.
struct Layout {
    std::uintptr_t actor_components = 0, self_quest = 0, quest_manager = 0, tracked_mission = 0;
    std::uintptr_t component_vtable = 0, manager_vtable = 0;
    std::uintptr_t system_block = 0;  // address of the global that points to the block
    std::uintptr_t map_destination = 0, key_type = 0, position = 0;
};

struct Sample {
    bool tracked = false, has_position = false;
    uint16_t row = no_mission;
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

struct Record {
    uint64_t key = 0;
    uint8_t type = 0;
    float pos[3]{};
};

inline bool plausible(std::uintptr_t p) noexcept {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL && (p & 7ULL) == 0;
}

inline uint64_t mission_record_key(uint16_t row) noexcept { return 0xFFFFFFFFFFFF0000ULL | row; }

// The client quest manager of the controlled actor. Returns nullptr and the address, or the reason.
template<class Read>
const char* quest_manager(const Layout& l, std::uintptr_t actor, std::uintptr_t& manager, Read&& read) noexcept {
    std::uintptr_t components = 0, component = 0, vt = 0;
    manager = 0;
    if (!plausible(actor) || !read(actor + l.actor_components, components) || !plausible(components) ||
        !read(components + l.self_quest, component) || !plausible(component) ||
        !read(component, vt) || !vt || vt != l.component_vtable) return reason_component;
    if (!read(component + l.quest_manager, manager) || !plausible(manager) ||
        !read(manager, vt) || !vt || vt != l.manager_vtable) return reason_manager;
    return nullptr;
}

// `read(address, dest)` copies sizeof dest bytes and returns false for unreadable memory. Returns nullptr and a
// sample, or the reason nothing can be said. Never writes and never calls the game.
template<class Read>
const char* sample(const Layout& l, std::uintptr_t actor, Sample& out, Read&& read) noexcept {
    out = {};
    std::uintptr_t manager = 0;
    if (const char* why = quest_manager(l, actor, manager, read)) return why;

    const auto record_at = [&](std::uintptr_t& at) noexcept {
        std::uintptr_t block = 0;
        at = 0;
        if (!read(l.system_block, block)) return false;
        if (!block) return true;  // the interface is not up: no record, so no position
        return plausible(block) && read(block + l.map_destination, at) && (!at || plausible(at));
    };
    const auto copy = [&](std::uintptr_t at, Record& r) noexcept {
        return read(at, r.key) && read(at + l.key_type, r.type) && read(at + l.position, r.pos);
    };
    for (int attempt = 0; attempt < max_attempts; ++attempt) {
        uint16_t row = 0, row_after = 0;
        std::uintptr_t at = 0, at_after = 0;
        Record a, b;
        if (!read(manager + l.tracked_mission, row)) return reason_unreadable;
        if (row == no_mission) return nullptr;
        if (!record_at(at) || (at && (!copy(at, a) || !copy(at, b))) || !record_at(at_after) ||
            !read(manager + l.tracked_mission, row_after)) return reason_unreadable;
        if (row != row_after || at != at_after || a.key != b.key || a.type != b.type ||
            std::memcmp(a.pos, b.pos, sizeof a.pos) != 0) continue;
        out.tracked = true;
        out.row = row;
        const bool finite = std::isfinite(a.pos[0]) && std::isfinite(a.pos[1]) && std::isfinite(a.pos[2]);
        const bool zero = a.pos[0] == 0.0f && a.pos[1] == 0.0f && a.pos[2] == 0.0f;
        if (at && a.type == mission_type && a.key == mission_record_key(row) && finite && !zero) {
            out.has_position = true;
            out.x = a.pos[0];
            out.y = a.pos[1];
            out.z = a.pos[2];
        }
        return nullptr;
    }
    return reason_changed;
}

// Counts the changes between observations: mission, position, or tracked state. A reset forgets the last
// observation and keeps counting, so a number is never used again for another destination.
class Sequence {
public:
    uint64_t observe(const Sample& s) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        const bool same = seen_ && s.tracked == last_.tracked && s.row == last_.row &&
            s.has_position == last_.has_position && s.x == last_.x && s.y == last_.y && s.z == last_.z;
        if (!same) ++value_;
        last_ = s;
        seen_ = true;
        return value_;
    }
    void reset() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        last_ = {};
        seen_ = false;
    }
private:
    std::mutex mutex_;
    Sample last_{};
    bool seen_ = false;
    uint64_t value_ = 0;
};

}  // namespace bsx::lua::tracked_destination
