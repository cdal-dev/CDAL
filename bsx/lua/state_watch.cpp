// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// quest_changed, mission_changed and wanted_changed: states the game keeps and doesn't announce, copied a few
// times a second on FRAME and compared. What counts as a change is in quest_state.hpp and wanted_state.hpp.
#include "host_internal.hpp"

namespace bsx::lua {
namespace {

void number(lua_State* L, const char* key, double value) {
    lua_pushnumber(L, value);
    lua_setfield(L, -2, key);
}

template<class SameWorld>
void send(Runtime& r, uint64_t epoch, const Event& ev, SameWorld&& same_world) {
    if (!same_world(epoch)) return;
    r.record_event_spy(ev);
    for (auto& s : r.scripts) {
        if (!same_world(epoch)) return;
        r.emit(*s, ev);
    }
}

} // namespace

void watch_states(Runtime& r, bool want_quests, bool want_missions, bool want_wanted) {
    auto& w = r.state_watch;
    const auto& req = r.requirements;
    if (!want_quests) w.quests.reset();
    if (!want_missions) w.missions.reset();
    if (!want_wanted) w.wanted = {};
    const auto epoch = r.link_epoch.load(std::memory_order_acquire);
    const auto same_world = [&r](uint64_t e) {
        return r.world_ready.load(std::memory_order_acquire) && e == r.link_epoch.load(std::memory_order_acquire);
    };
    if (!(want_quests || want_missions || want_wanted) || !same_world(epoch) || !r.limits.snapshot_provider ||
        (req.install_snapshot && !r.snapshot_hook_ready) || (req.exact_build && !req.exact_build(req.user))) return;
    const auto now = Clock::now();

    // The lists are long, so the two are read in turn, half an interval apart, and not both in one frame.
    const auto check = [&](bool missions, quest_state::Tracker& tracker, Clock::time_point& next, Clock::time_point& other) {
        if (now < next) return;
        next = now + w.quest_interval;
        other = (std::max)(other, now + w.quest_interval / 2);
        QuestStates states;
        std::string error;
        // A read that failed says nothing about the states, so the tracker keeps what it has.
        if (!req.read_quest_states(req.user, !missions, missions, states, error) || !same_world(epoch)) return;
        std::vector<quest_state::Change> changes;
        if (!tracker.observe(epoch, states.manager, missions ? states.missions : states.quests, changes)) {
            r.log(BSX_LOG_INFO, std::string(missions ? "mission" : "quest") +
                " states changed all at once; taken as a new start, no events sent");
            return;
        }
        for (const auto& c : changes) {
            auto change = std::make_shared<StateChange>();
            if (!req.describe_key || !req.describe_key(req.user, missions ? DataTableKind::Missions : DataTableKind::Quests,
                                                       c.key, change->entry)) change->entry = {};
            change->entry.key = c.key;
            change->entry.state = c.state;
            change->entry.started = c.state == 2u || c.state == 5u;
            change->entry.completed = c.state == 5u;
            change->entry.has_completion_seconds = false;
            change->previous = c.previous;
            Event ev{};
            ev.type = missions ? BSX_EVENT_MISSION_CHANGED : BSX_EVENT_QUEST_CHANGED;
            ev.change = std::move(change);
            send(r, epoch, ev, same_world);
        }
    };
    if (req.read_quest_states && !(req.quest_states_refusal && req.quest_states_refusal(req.user))) {
        if (want_quests) check(false, w.quests, w.next_quest, w.next_mission);
        if (want_missions) check(true, w.missions, w.next_mission, w.next_quest);
    }

    if (want_wanted && req.read_wanted && now >= w.next_wanted && !(req.wanted_refusal && req.wanted_refusal(req.user))) {
        w.next_wanted = now + w.wanted_interval;
        WantedSnapshot seen;
        std::string error;
        if (!req.read_wanted(req.user, seen, error) || !same_world(epoch)) return;
        auto& b = w.wanted;
        const bool same = b.equal && b.epoch == epoch && b.seen.actor == seen.actor && b.seen.key == seen.key &&
                          b.seen.character_row == seen.character_row;
        // The server sends the records after the actor exists, so a new actor needs a few equal reads first.
        if (!same || b.equal < quest_state::Tracker::settle) {
            const bool equal = same && b.seen.wanted.state == seen.wanted.state && b.seen.wanted.records == seen.wanted.records;
            b.equal = equal ? b.equal + 1 : 1;
            b.epoch = epoch;
            b.seen = std::move(seen);
            return;
        }
        const auto changes = wanted_state::compare(b.seen.wanted, seen.wanted);
        const auto key = seen.key;
        b.seen = std::move(seen);
        for (const auto& c : changes) {
            auto change = std::make_shared<StateChange>();
            change->wanted = c;
            if (c.has_record && req.describe_key)
                (void)req.describe_key(req.user, DataTableKind::Factions, c.record.faction_key, change->entry);
            Event ev{};
            ev.type = BSX_EVENT_WANTED_CHANGED;
            ev.actor_key = key;
            ev.change = std::move(change);
            send(r, epoch, ev, same_world);
        }
    }
}

// The killed character as the last actor snapshot had it. Null when it isn't in there.
std::shared_ptr<const SnapshotActor> snapshot_actor(Runtime& r, uint32_t key, std::optional<WorldSnapshot>& seen) {
    const auto& req = r.requirements;
    if (!key || key == UINT32_MAX || !r.limits.snapshot_provider || !req.snapshot_world ||
        !r.world_ready.load(std::memory_order_acquire) || (req.install_snapshot && !r.snapshot_hook_ready)) return nullptr;
    if (!seen) {
        std::string error;
        seen.emplace();
        if (!req.snapshot_world(req.user, 256, *seen, error)) seen->actors.clear();
    }
    for (const auto& a : seen->actors)
        if (a.key == key) return std::make_shared<const SnapshotActor>(a);
    return nullptr;
}

const char* quest_state_name(uint8_t state) noexcept {
    constexpr const char* names[]{"none", "branch", "execute", "hold", "close", "complete"};
    return state < std::size(names) ? names[state] : "unknown";
}

const char* wanted_state_name(uint8_t state) noexcept {
    constexpr const char* names[]{"normal", "witness", "arrest"};
    return state < std::size(names) ? names[state] : "unknown";
}

const char* crime_type_name(uint8_t type) noexcept {
    constexpr const char* names[]{"threat", "vandalism", "thief", "steal", "animal_cruelty", "violence", "murder", "none"};
    return type < std::size(names) ? names[type] : "unknown";
}

void quest_entry_fields(lua_State* L, const QuestStatusEntry& e) {
    number(L, "key", static_cast<double>(e.key));
    if (e.has_row) number(L, "row", static_cast<double>(e.row));
    number(L, "state", static_cast<double>(e.state));
    lua_pushboolean(L, e.started ? 1 : 0); lua_setfield(L, -2, "started");
    lua_pushboolean(L, e.completed ? 1 : 0); lua_setfield(L, -2, "completed");
    if (!e.name.empty()) {
        lua_pushlstring(L, e.name.data(), e.name.size()); lua_setfield(L, -2, "name");
    }
    if (!e.display_name.empty()) {
        lua_pushlstring(L, e.display_name.data(), e.display_name.size()); lua_setfield(L, -2, "display_name");
    }
    if (e.has_quest_key) number(L, "quest_key", static_cast<double>(e.quest_key));
}

void push_wanted_record(lua_State* L, const wanted_state::Record& r, const std::string& faction_name) {
    number(L, "faction_key", r.faction_key);
    if (!faction_name.empty()) {
        lua_pushlstring(L, faction_name.data(), faction_name.size()); lua_setfield(L, -2, "faction_name");
    }
    number(L, "price", static_cast<double>(r.price));
    number(L, "crime_type", r.crime_type);
    lua_pushstring(L, crime_type_name(r.crime_type)); lua_setfield(L, -2, "crime_name");
}

void push_actor_identity(lua_State* L, const SnapshotActor& a) {
    if (a.has_character_row) number(L, "character_row", static_cast<double>(a.character_row));
    if (a.has_character_name && !a.character_name.empty()) {
        lua_pushlstring(L, a.character_name.data(), a.character_name.size());
        lua_setfield(L, -2, "character_name");
    }
    if (a.has_display_name && !a.display_name.empty()) {
        lua_pushlstring(L, a.display_name.data(), a.display_name.size());
        lua_setfield(L, -2, "display_name");
    }
    if (a.has_faction) number(L, "faction", static_cast<double>(a.faction));
    if (a.has_battle_order_type) number(L, "battle_order_type", static_cast<double>(a.battle_order_type));
    if (!a.has_tribe) return;
    number(L, "tribe_key", a.tribe_key);
    if (!a.tribe_name.empty()) {
        lua_pushlstring(L, a.tribe_name.data(), a.tribe_name.size());
        lua_setfield(L, -2, "tribe_name");
    }
    if (a.has_tribe_crime_type) number(L, "tribe_crime_type", a.tribe_crime_type);
    if (a.has_tribe_humanoid) { lua_pushboolean(L, a.tribe_humanoid ? 1 : 0); lua_setfield(L, -2, "tribe_humanoid"); }
}

} // namespace bsx::lua
