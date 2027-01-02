// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Code bytes of 1.0.0.4090: 3801, 3453, 3176 and 3451.
const unsigned char mission_4090[] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x0F, 0xB7, 0xFA, 0x48, 0x8B, 0xD9,
    0x48, 0x8B, 0x0D, 0xE9, 0xB9, 0x35, 0x05, 0x8B, 0xD7, 0xE8, 0xE2, 0xA7, 0x7F, 0xFE, 0x48, 0x8B,
    0x15, 0xBB, 0x6E, 0x2C, 0x05, 0x48, 0x85, 0xC0, 0x48, 0x8B, 0x0D, 0x89, 0xF5, 0x35, 0x05, 0x48,
    0x0F, 0x45, 0xD0, 0x8B, 0x52, 0x24, 0xE8, 0x55, 0x8F, 0x9A, 0xFE, 0x48, 0x8B, 0x0D, 0xF6, 0x68,
    0x2E, 0x05, 0x48, 0x85, 0xC0, 0x8B, 0xD7, 0x48, 0x0F, 0x45, 0xC8, 0x0F, 0xB7, 0x41, 0x20, 0x48,
    0x8B, 0x0D, 0xAA, 0xB9, 0x35, 0x05, 0x3B, 0xC7, 0x75, 0x28, 0xE8, 0xA1, 0xA7, 0x7F, 0xFE, 0x48,
    0x8B, 0x15, 0x7A, 0x6E, 0x2C, 0x05, 0x48, 0x85, 0xC0, 0x48, 0x8B, 0xCB, 0x48, 0x0F, 0x45, 0xD0,
    0x8B, 0x52, 0x24, 0x48, 0x8B, 0x5C, 0x24, 0x30, 0x48, 0x83, 0xC4, 0x20, 0x5F, 0xE9, 0x2E, 0xFD,
    0xFF, 0xFF, 0xE8, 0x79, 0xA7, 0x7F, 0xFE, 0x4C, 0x8B, 0x05, 0x52, 0x6E, 0x2C, 0x05, 0x48, 0x85,
    0xC0, 0x4C, 0x0F, 0x45, 0xC0, 0x83, 0x7B, 0x64, 0x00, 0x74, 0x47, 0x8B, 0x4B, 0x60, 0x85, 0xC9,
    0x74, 0x40, 0x45, 0x8B, 0x00, 0x33, 0xD2, 0x41, 0x8B, 0xC0, 0xF7, 0xF1, 0x33, 0xC0, 0x44, 0x8B,
    0xD2, 0x49, 0xC1, 0xE2, 0x08, 0x4C, 0x03, 0x53, 0x70, 0x45, 0x8B, 0x1A, 0x45, 0x85, 0xDB, 0x74,
    0x21, 0x45, 0x39, 0x44, 0xC2, 0x08, 0x75, 0x13, 0x41, 0x8B, 0x54, 0xC2, 0x0C, 0x48, 0x8B, 0x4B,
    0x78, 0x4C, 0x8B, 0x0C, 0xD1, 0x45, 0x39, 0x41, 0x04, 0x74, 0x14, 0xFF, 0xC0, 0x41, 0x3B, 0xC3,
    0x72, 0xDF, 0x32, 0xC0, 0x48, 0x8B, 0x5C, 0x24, 0x30, 0x48, 0x83, 0xC4, 0x20, 0x5F, 0xC3, 0x49,
    0x83, 0xC1, 0x08, 0x74, 0xED, 0x41, 0x0F, 0xB6, 0x41, 0x2C, 0x3C, 0x02, 0x74, 0x04, 0x3C, 0x05,
    0x75, 0xE0, 0x48, 0x8B, 0x5C, 0x24, 0x30, 0xB0, 0x01, 0x48, 0x83, 0xC4, 0x20, 0x5F, 0xC3, 0xCC,
};
const unsigned char wanted_state_4090[] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x60, 0x48,
    0x8B, 0xF9, 0x33, 0xF6, 0x89, 0x74, 0x24, 0x20, 0x48, 0x8B, 0x9A, 0x28, 0x08, 0x00, 0x00, 0x48,
    0x8B, 0x03, 0x48, 0x8B, 0xCB, 0xFF, 0x90, 0x78, 0x01, 0x00, 0x00, 0x84, 0xC0, 0x75, 0x12, 0xB0,
    0x02, 0x48, 0x8B, 0x5C, 0x24, 0x70, 0x48, 0x8B, 0x74, 0x24, 0x78, 0x48, 0x83, 0xC4, 0x60, 0x5F,
    0xC3, 0x48, 0x8D, 0x54, 0x24, 0x38, 0x48, 0x8B, 0xCB, 0xE8, 0x02, 0x12, 0x4B, 0xFF, 0x90, 0x80,
    0x7C, 0x24, 0x48, 0x00, 0x75, 0x04, 0xB3, 0x02, 0xEB, 0x56, 0x48, 0x8B, 0x5C, 0x24, 0x40, 0x48,
    0x8D, 0x53, 0x08, 0x48, 0x85, 0xDB, 0x48, 0x0F, 0x44, 0xD6, 0x48, 0x8B, 0x12, 0x48, 0x8D, 0x4C,
    0x24, 0x28, 0xE8, 0xA9, 0xF9, 0xE4, 0xFD, 0x90, 0x48, 0x89, 0x5C, 0x24, 0x30, 0xBA, 0x01, 0x00,
    0x00, 0x00, 0x89, 0x54, 0x24, 0x20, 0x48, 0x8B, 0x43, 0x68, 0x48, 0x8B, 0x88, 0x20, 0x01, 0x00,
    0x00, 0x0F, 0xB6, 0x47, 0x18, 0x38, 0x41, 0x18, 0x0F, 0x95, 0xC3, 0x83, 0xE2, 0xFE, 0x89, 0x54,
    0x24, 0x20, 0x48, 0x8B, 0x4C, 0x24, 0x28, 0x48, 0x8B, 0x01, 0xB2, 0x01, 0xFF, 0x50, 0x20, 0x90,
    0x48, 0x8D, 0x05, 0x09, 0x29, 0x77, 0x03, 0x48, 0x89, 0x44, 0x24, 0x38, 0x48, 0x8D, 0x4C, 0x24,
    0x38, 0xE8, 0x4A, 0x9F, 0x16, 0xFF, 0x0F, 0xB6, 0xC3, 0x48, 0x8B, 0x5C, 0x24, 0x70, 0x48, 0x8B,
    0x74, 0x24, 0x78, 0x48, 0x83, 0xC4, 0x60, 0x5F, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
    0x48, 0x8D, 0x05, 0xC9, 0x7C, 0x98, 0x03, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x33, 0xFF, 0x89, 0x7C, 0x24, 0x20,
};
const unsigned char wanted_crime_4090[] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x0F, 0xB7, 0xDA, 0x48, 0x8B, 0xF9,
    0x48, 0x8D, 0x54, 0x24, 0x20, 0xE8, 0x36, 0xB6, 0xFE, 0xFF, 0x90, 0x80, 0x7C, 0x24, 0x30, 0x00,
    0x0F, 0x84, 0xCF, 0x00, 0x00, 0x00, 0x0F, 0xB7, 0xD3, 0x48, 0x8D, 0x4C, 0x24, 0x60, 0xE8, 0x5D,
    0xE6, 0x97, 0xFE, 0x0F, 0xB7, 0x54, 0x24, 0x60, 0x48, 0x8B, 0x0D, 0x61, 0xDD, 0x63, 0x05, 0xE8,
    0x7C, 0xE8, 0xBC, 0xFE, 0x48, 0x8B, 0x0D, 0x4D, 0xF6, 0x5C, 0x05, 0x48, 0x85, 0xC0, 0x48, 0x0F,
    0x45, 0xC8, 0x48, 0x8B, 0xD7, 0xE8, 0xD6, 0xE2, 0xEA, 0x00, 0x48, 0x8B, 0xF8, 0x48, 0x85, 0xC0,
    0x0F, 0x84, 0x8F, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x4C, 0x24, 0x28, 0x48, 0x8D, 0x51, 0x08, 0x33,
    0xC0, 0x48, 0x85, 0xC9, 0x48, 0x0F, 0x44, 0xD0, 0x48, 0x8B, 0x12, 0x48, 0x8D, 0x4C, 0x24, 0x60,
    0xE8, 0x9B, 0x9D, 0x98, 0xFE, 0x90, 0x48, 0x8B, 0x44, 0x24, 0x28, 0x48, 0x8B, 0x48, 0x68, 0x48,
    0x8B, 0x99, 0x20, 0x01, 0x00, 0x00, 0x0F, 0xB7, 0x57, 0x02, 0x48, 0x8B, 0x0D, 0xD7, 0xDC, 0x63,
    0x05, 0xE8, 0x7A, 0xEC, 0xAD, 0xFE, 0x48, 0x8B, 0x0D, 0x4B, 0xB0, 0x5A, 0x05, 0x48, 0x85, 0xC0,
    0x48, 0x0F, 0x45, 0xC8, 0x8B, 0x11, 0x48, 0x8B, 0x43, 0x30, 0x8B, 0x4B, 0x38, 0x48, 0xC1, 0xE1,
    0x06, 0x48, 0x03, 0xC8, 0x48, 0x3B, 0xC1, 0x74, 0x15, 0x0F, 0x1F, 0x80, 0x00, 0x00, 0x00, 0x00,
    0x39, 0x50, 0x28, 0x74, 0x1A, 0x48, 0x83, 0xC0, 0x40, 0x48, 0x3B, 0xC1, 0x75, 0xF2, 0xB3, 0x07,
    0x48, 0x8B, 0x4C, 0x24, 0x60, 0x48, 0x8B, 0x01, 0xB2, 0x01, 0xFF, 0x50, 0x20, 0xEB, 0x08, 0x0F,
    0xB6, 0x58, 0x2C, 0xEB, 0xEB, 0xB3, 0x07, 0x48, 0x8D, 0x05, 0xC2, 0xCC, 0x2A, 0x04, 0x48, 0x89,
};
const unsigned char wanted_price_4090[] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48,
    0x8B, 0xD9, 0x48, 0x8D, 0x4C, 0x24, 0x40, 0xE8, 0x84, 0xE8, 0x97, 0xFE, 0x0F, 0xB7, 0x54, 0x24,
    0x40, 0x48, 0x8B, 0x0D, 0x88, 0xDF, 0x63, 0x05, 0xE8, 0xA3, 0xEA, 0xBC, 0xFE, 0x48, 0x8B, 0x0D,
    0x74, 0xF8, 0x5C, 0x05, 0x48, 0x85, 0xC0, 0x48, 0x0F, 0x45, 0xC8, 0x48, 0x8B, 0xD3, 0xE8, 0xFD,
    0xE4, 0xEA, 0x00, 0x48, 0x8B, 0xF0, 0x48, 0x85, 0xC0, 0x75, 0x10, 0x48, 0x8B, 0x5C, 0x24, 0x30,
    0x48, 0x8B, 0x74, 0x24, 0x38, 0x48, 0x83, 0xC4, 0x20, 0x5F, 0xC3, 0x48, 0x8D, 0x53, 0x08, 0x33,
    0xFF, 0x48, 0x85, 0xDB, 0x48, 0x0F, 0x44, 0xD7, 0x48, 0x8B, 0x12, 0x48, 0x8D, 0x4C, 0x24, 0x40,
    0xE8, 0xBB, 0x9F, 0x98, 0xFE, 0x90, 0x48, 0x8B, 0x43, 0x68, 0x48, 0x8B, 0x98, 0x20, 0x01, 0x00,
    0x00, 0x0F, 0xB7, 0x56, 0x02, 0x48, 0x8B, 0x0D, 0xFC, 0xDE, 0x63, 0x05, 0xE8, 0x9F, 0xEE, 0xAD,
    0xFE, 0x48, 0x8B, 0x0D, 0x70, 0xB2, 0x5A, 0x05, 0x48, 0x85, 0xC0, 0x48, 0x0F, 0x45, 0xC8, 0x8B,
    0x11, 0x48, 0x8B, 0x43, 0x30, 0x8B, 0x4B, 0x38, 0x48, 0xC1, 0xE1, 0x06, 0x48, 0x03, 0xC8, 0x48,
    0x3B, 0xC1, 0x74, 0x14, 0x39, 0x50, 0x28, 0x74, 0x0B, 0x48, 0x83, 0xC0, 0x40, 0x48, 0x3B, 0xC1,
    0x75, 0xF2, 0xEB, 0x04, 0x48, 0x8B, 0x78, 0x30, 0x48, 0x8B, 0x4C, 0x24, 0x40, 0x48, 0x8B, 0x11,
    0x4C, 0x8B, 0x42, 0x20, 0xB2, 0x01, 0x41, 0xFF, 0xD0, 0x48, 0x8B, 0xC7, 0x48, 0x8B, 0x5C, 0x24,
    0x30, 0x48, 0x8B, 0x74, 0x24, 0x38, 0x48, 0x83, 0xC4, 0x20, 0x5F, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC,
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48,
};

struct StateFixture : HostSnapshotFixture {
    QuestStates states;
    WantedSnapshot seen;
    bool states_ok = true, wanted_ok = true;
    int quest_reads = 0, mission_reads = 0;
    const char* refusal = nullptr;

    Requirements state_requirements() {
        auto r = requirements();
        r.quest_states_refusal = [](void* p) { return static_cast<StateFixture*>(static_cast<HostSnapshotFixture*>(p))->refusal; };
        r.wanted_refusal = r.quest_states_refusal;
        r.read_quest_states = [](void* p, bool quests, bool missions, QuestStates& out, std::string& error) {
            auto& f = *static_cast<StateFixture*>(static_cast<HostSnapshotFixture*>(p));
            out = f.states;
            CHECK(quests != missions); // never both lists in one go
            ++(quests ? f.quest_reads : f.mission_reads);
            if (!quests) out.quests.clear();
            if (!missions) out.missions.clear();
            error = "mock";
            return f.states_ok;
        };
        r.read_wanted = [](void* p, WantedSnapshot& out, std::string& error) {
            auto& f = *static_cast<StateFixture*>(static_cast<HostSnapshotFixture*>(p));
            out = f.seen;
            error = "actor read lock busy";
            return f.wanted_ok;
        };
        r.describe_key = [](void*, DataTableKind kind, uint32_t key, QuestStatusEntry& out) {
            if (key == 99) return false;
            out = {};
            out.key = key;
            out.name = (kind == DataTableKind::Factions ? "Faction_" : kind == DataTableKind::Missions ? "Mission_" : "Quest_") +
                       std::to_string(key);
            if (kind == DataTableKind::Missions) { out.has_quest_key = true; out.quest_key = 7; }
            return true;
        };
        r.read_mission_status = [](void*, uint32_t key, QuestStatusEntry& out, std::string&) {
            out = {};
            out.key = key;
            out.state = 2;
            out.started = true;
            out.has_completion_seconds = false;
            return true;
        };
        r.read_active_missions = [](void*, std::vector<QuestStatusEntry>& out, std::string&) {
            out.assign(2, {});
            out[0].key = 11; out[0].state = 2; out[0].started = true;
            out[1].key = 12; out[1].state = 5; out[1].started = out[1].completed = true;
            return true;
        };
        return r;
    }
};

void state_events_test(const fs::path& root) {
    // The layouts, from the game's own code; a damaged body gives none.
    MissionMapLayout mission;
    CHECK(decode_mission_map_layout(mission_4090, sizeof mission_4090, mission));
    CHECK(mission.map.capacity == 0x60 && mission.map.count == 0x64 && mission.map.buckets == 0x70 &&
          mission.map.nodes == 0x78 && mission.node_state == 0x34);
    CHECK(!decode_mission_map_layout(mission_4090, 0x80, mission) && !mission.node_state);
    CHECK(!decode_mission_map_layout(nullptr, 0, mission));

    for (const char* build : {"1.0.0.3999", "1.0.0.4014", "1.0.0.4090"}) CHECK(wanted_state::proven(build));
    CHECK(!wanted_state::proven("1.0.0.3840") && !wanted_state::proven(""));
    const wanted_state::Code state{wanted_state_4090, sizeof wanted_state_4090}, crime{wanted_crime_4090, sizeof wanted_crime_4090},
                             price{wanted_price_4090, sizeof wanted_price_4090};
    wanted_state::Layout l;
    CHECK(wanted_state::decode(state, crime, price, l));
    CHECK(l.component == 0x120 && l.state == 0x18 && l.records == 0x30 && l.count == 0x38 && l.key == 0x28 &&
          l.crime == 0x2C && l.price == 0x30);
    wanted_state::Layout none;
    CHECK(!wanted_state::decode(state, price, crime, none) && !none.component);
    CHECK(!wanted_state::decode({}, crime, price, none));
    auto moved = std::vector<unsigned char>(std::begin(wanted_price_4090), std::end(wanted_price_4090));
    for (std::size_t i = 0; i + 2 < moved.size(); ++i)
        if (moved[i] == 0x39 && moved[i + 1] == 0x50 && moved[i + 2] == 0x28) moved[i + 2] = 0x20;
    CHECK(!wanted_state::decode(state, crime, {moved.data(), moved.size()}, none)); // the two record keys disagree

    // One component with two records; a missing map entry simulates a failed copy.
    std::map<std::uintptr_t, uint64_t> memory{{1000 + 0x120, 2000}, {2000 + 8, 900}, {2000 + 0x18, 1}, {2000 + 0x38, 2},
        {2000 + 0x30, 3000}, {3000 + 0x28, 71}, {3000 + 0x2C, 3}, {3000 + 0x30, 1500},
        {3064 + 0x28, 72}, {3064 + 0x2C, 6}, {3064 + 0x30, 9000}};
    const auto read = [&](std::uintptr_t at, auto& value) {
        const auto it = memory.find(at);
        if (it == memory.end()) return false;
        std::memcpy(&value, &it->second, sizeof value);
        return true;
    };
    wanted_state::Record records[wanted_state::max_records];
    uint32_t count = 0;
    uint8_t byte = 0;
    CHECK(wanted_state::sample(l, 900, 1000, byte, records, count, read));
    CHECK(byte == 1 && count == 2 && records[0].price == 1500 && records[1].crime_type == 6);
    CHECK(!wanted_state::sample(l, 901, 1000, byte, records, count, read) && count == 0); // another actor's component
    memory[2000 + 0x38] = 65;
    CHECK(!wanted_state::sample(l, 900, 1000, byte, records, count, read));
    memory[2000 + 0x38] = 0;
    CHECK(wanted_state::sample(l, 900, 1000, byte, records, count, read) && count == 0);

    // A map with two buckets, one stale slot and one state 0.
    struct Bucket { uint32_t count, pad; struct { uint32_t key, node; } slots[31]; } buckets[2]{};
    unsigned char nodes[4][0x40]{};
    std::uintptr_t table[4]{};
    for (int i = 0; i < 4; ++i) {
        table[i] = reinterpret_cast<std::uintptr_t>(nodes[i]);
        const uint32_t key = 40 - i;
        std::memcpy(nodes[i] + 4, &key, 4);
        nodes[i][0x34] = static_cast<unsigned char>(i == 2 ? 0 : 2 + i);
    }
    buckets[0].count = 3; buckets[0].slots[0] = {40, 0}; buckets[0].slots[1] = {39, 1}; buckets[0].slots[2] = {38, 2};
    buckets[1].count = 1; buckets[1].slots[0] = {36, 3}; // the node has another key
    unsigned char manager[0x80]{};
    const auto put = [&](std::size_t at, auto v) { std::memcpy(manager + at, &v, sizeof v); };
    put(0x60, uint32_t(2)); put(0x64, uint32_t(4));
    put(0x70, reinterpret_cast<std::uintptr_t>(buckets)); put(0x78, reinterpret_cast<std::uintptr_t>(table));
    const auto direct = [](std::uintptr_t at, auto& value) { std::memcpy(&value, reinterpret_cast<const void*>(at), sizeof value); return true; };
    quest_state::States states;
    CHECK(decode_mission_map_layout(mission_4090, sizeof mission_4090, mission));
    CHECK(quest_state::dump(reinterpret_cast<std::uintptr_t>(manager), mission.map, mission.node_state, states, direct));
    CHECK(states.size() == 2 && states[0].key == 40 && states[0].state == 2 && states[1].key == 39 && states[1].state == 3);
    const auto by_key = quest_state::sorted({{40, 2}, {39, 3}, {40, 2}});
    CHECK(by_key == quest_state::States({{39, 3}, {40, 2}}));
    CHECK(quest_state::find(by_key, 40) == 2 && quest_state::find(by_key, 41) == 0);
    buckets[1].count = 32;
    CHECK(!quest_state::dump(reinterpret_cast<std::uintptr_t>(manager), mission.map, mission.node_state, states, direct));

    // The tracker: three equal copies, then a change needs two copies.
    {
        quest_state::Tracker t;
        std::vector<quest_state::Change> c;
        const quest_state::States a{{1, 2}, {2, 2}}, b{{1, 5}, {2, 2}, {3, 2}}, gone{{2, 2}};
        CHECK(t.observe(1, 10, {}, c) && t.observe(1, 10, a, c) && t.observe(1, 10, a, c) && !t.ready() && c.empty());
        CHECK(t.observe(1, 10, a, c) && t.ready() && c.empty());
        CHECK(t.observe(1, 10, b, c) && c.empty());
        CHECK(t.observe(1, 10, a, c) && c.empty()); // a torn copy is never reported
        CHECK(t.observe(1, 10, b, c) && t.observe(1, 10, b, c) && c.size() == 2);
        CHECK(c[0].key == 1 && c[0].previous == 2 && c[0].state == 5 && c[1].key == 3 && c[1].previous == 0 && c[1].state == 2);
        CHECK(t.observe(1, 10, b, c) && c.empty());
        CHECK(t.observe(1, 10, gone, c) && t.observe(1, 10, gone, c) && c.size() == 2 && c[0].state == 0 && c[1].state == 0);
        CHECK(t.observe(2, 10, a, c) && !t.ready() && c.empty());
        quest_state::States many;
        for (uint32_t i = 1; i <= 65; ++i) many.push_back({i + 100, 2});
        for (int i = 0; i < 3; ++i) CHECK(t.observe(2, 11, a, c));
        CHECK(t.ready() && t.observe(2, 11, many, c) && !t.observe(2, 11, many, c) && c.empty());
        CHECK(t.observe(2, 11, many, c) && c.empty());
    }
    {
        // Copies come in the map's own order. A key that goes away can move another one; that is no change of state.
        quest_state::Tracker t;
        std::vector<quest_state::Change> c;
        const quest_state::States a{{9, 2}, {4, 2}, {7, 5}, {1, 3}}, moved{{9, 2}, {1, 3}, {7, 5}}, more{{9, 5}, {1, 3}, {7, 5}, {2, 1}};
        for (int i = 0; i < 3; ++i) CHECK(t.observe(1, 10, a, c) && c.empty());
        CHECK(t.ready());
        CHECK(t.observe(1, 10, moved, c) && c.empty() && t.observe(1, 10, moved, c));
        CHECK(c.size() == 1 && c[0].key == 4 && c[0].previous == 2 && c[0].state == 0);
        CHECK(t.observe(1, 10, more, c) && c.empty() && t.observe(1, 10, more, c));
        CHECK(c.size() == 2 && c[0].key == 2 && c[0].previous == 0 && c[0].state == 1 && c[1].key == 9 && c[1].state == 5);
        CHECK(t.observe(1, 10, more, c) && c.empty());
        // One state settles while another keeps changing: each key needs its own two copies.
        CHECK(t.observe(1, 10, {{9, 3}, {1, 3}, {7, 5}, {2, 1}}, c) && c.empty());
        CHECK(t.observe(1, 10, {{9, 3}, {1, 4}, {7, 5}, {2, 1}}, c) && c.size() == 1 && c[0].key == 9 && c[0].state == 3);
        CHECK(t.observe(1, 10, {{9, 3}, {1, 4}, {7, 5}, {2, 1}}, c) && c.size() == 1 && c[0].key == 1 && c[0].state == 4);
    }

    const std::string api10 = R"({"name":"States","version":"1","lua_api":10,"uses":["snapshots"]})";
    bsx_world_ready_event ready{sizeof ready, 1, nullptr, 3, 0};
    {
        StateFixture f;
        const auto dir = root / "states";
        script(dir, "watch", R"lua(
            local seen = {}
            bsx.on("quest_changed", function(e)
                assert(e.key == 7 and e.name == "Quest_7" and e.state == 5 and e.state_name == "complete")
                assert(e.previous_state == 2 and e.previous_state_name == "execute" and e.completed and e.started)
                assert(e.completion_seconds == nil and e.quest_key == nil)
                seen[#seen + 1] = "quest"
            end)
            bsx.on("mission_changed", function(e)
                if e.key == 99 then
                    assert(e.name == nil and e.quest_key == nil and e.previous_state == 0 and e.state == 2)
                    seen[#seen + 1] = "unnamed"
                else
                    assert(e.key == 21 and e.quest_key == 7 and e.name == "Mission_21" and e.state == 4)
                    seen[#seen + 1] = "mission"
                end
            end)
            bsx.on("wanted_changed", function(e)
                assert(e.actor_key == 101)
                if e.faction_key == 71 and e.price > 0 then
                    assert(e.state == 1 and e.state_name == "witness" and e.previous_state_name == "normal")
                    assert(e.price == 1500 and e.previous_price == 0 and e.crime_name == "steal" and e.faction_name == "Faction_71")
                    seen[#seen + 1] = "crime"
                elseif e.faction_key then
                    assert(e.faction_key == 71 and e.price == 0 and e.previous_price == 1500 and e.state == 0)
                    seen[#seen + 1] = "cleared"
                else
                    assert(e.state_name == "arrest" and e.previous_state == 1 and e.price == nil and e.crime_type == nil)
                    seen[#seen + 1] = "arrest"
                end
            end)
            bsx.on("frame", function(e)
                if e.frame == 5 then
                    local w = assert(game.wanted.read())
                    assert(w.state == 0 and w.state_name == "normal" and #w.records == 0 and w.actor_key == 101)
                    assert(game.missions.status(11).state == 2 and game.missions.status(11).completion_seconds == nil)
                    assert(#game.missions.active() == 2 and #game.missions.active(false) == 1)
                    assert(type(game.missions.find) == "function" and type(game.missions.info) == "function")
                    local ok, why = game.wanted.read(1)
                    assert(ok == nil and why)
                elseif e.frame == 8 then
                    local w = assert(game.wanted.read())
                    assert(#w.records == 1 and w.records[1].price == 1500 and w.records[1].faction_name == "Faction_71")
                elseif e.frame == 30 then
                    bsx.log("seen " .. table.concat(seen, " "))
                end
            end)
        )lua", api10);
        Fake fake;
        Host host(fake.api, dir, f.state_requirements(), configured_limits(fake.api));
        CHECK(host.start());
        auto& rt = HostTestAccess::runtime(host);
        rt.state_watch.quest_interval = rt.state_watch.wanted_interval = std::chrono::milliseconds(0);
        f.states.manager = 10;
        f.states.quests = {{7, 2}};
        f.states.missions = {{21, 2}};
        f.seen.actor = 1;
        f.seen.key = 101;
        uint64_t frame = 0;
        const auto tick = [&](int n = 1) { while (n--) { fake.frame(++frame); on(host); } };
        tick();
        fake.send(BSX_EVENT_WORLD_READY, &ready);
        tick(5);
        f.states.quests = {{7, 5}};
        f.states.missions = {{21, 4}, {99, 2}};
        f.seen.wanted = {1, {{71, 3, 1500}}};
        tick(3);
        f.seen.wanted.state = 2;
        tick();
        f.states_ok = f.wanted_ok = false; // a failed read is not a change
        f.seen.wanted = {};
        tick(2);
        f.states_ok = f.wanted_ok = true;
        tick(2);
        // A load: whatever the new world holds is a new start.
        bsx_load_request_event loading{sizeof loading, nullptr, 8, 6};
        fake.send(BSX_EVENT_LOAD_REQUEST, &loading);
        f.states.quests = {{7, 2}};
        f.states.missions = {{21, 2}};
        f.seen.wanted = {1, {{80, 6, 5}}};
        fake.send(BSX_EVENT_WORLD_READY, &ready);
        tick(6);
        f.seen.key = 102; // another character
        f.seen.wanted = {};
        tick(static_cast<int>(30 - frame));
        CHECK(fake.logged("seen crime quest mission unnamed arrest cleared"));
        CHECK(host.status().front().error_count == 0);
        // With a real interval the lists are read in turn, half an interval apart.
        rt.state_watch.quest_interval = std::chrono::hours(1);
        rt.state_watch.next_quest = rt.state_watch.next_mission = {};
        f.quest_reads = f.mission_reads = 0;
        tick(3);
        CHECK(f.quest_reads == 1 && f.mission_reads == 0);
        rt.state_watch.next_mission = {};
        tick(3);
        CHECK(f.quest_reads == 1 && f.mission_reads == 1);
        CHECK(rt.state_watch.next_quest > Clock::now() + std::chrono::minutes(29) &&
              rt.state_watch.next_mission > rt.state_watch.next_quest);
    }
    {
        // Each event and read says why it is unavailable.
        StateFixture f;
        f.refusal = "layout unverified";
        const auto dir = root / "refused";
        script(dir, "refused", R"lua(
            for _, name in ipairs({"quest_changed", "mission_changed", "wanted_changed"}) do
                local ok, why = pcall(bsx.on, name, function() end)
                assert(not ok and why:find("layout unverified", 1, true), why)
            end
            bsx.log("refused all")
        )lua", api10);
        script(dir, "old", R"lua(
            local ok, why = pcall(bsx.on, "quest_changed", function() end)
            assert(not ok and why:find("Lua API 10", 1, true))
            assert(game.missions == nil and game.wanted == nil)
            bsx.log("old api")
        )lua", R"({"name":"Old","version":"1","lua_api":9,"uses":["snapshots"]})");
        Fake fake;
        Host host(fake.api, dir, f.state_requirements(), configured_limits(fake.api));
        CHECK(host.start());
        fake.frame(1);
        CHECK(fake.logged("refused all") && fake.logged("old api"));
    }
    {
        // A kill says who died when the snapshot has the actor.
        StateFixture f;
        const auto dir = root / "kill";
        script(dir, "kill", R"lua(
            bsx.on("kill", function(e)
                if e.target_key == 555 then
                    assert(e.character_row == nil and e.tribe_key == nil)
                    return bsx.log("kill unknown")
                end
                assert(e.character_name == "Npc_Wolf" and e.character_row == 12 and e.faction == 4)
                assert(e.tribe_key == 2002 and e.tribe_name == "Tribe_Wolf" and e.tribe_crime_type == 4)
                assert(e.tribe_humanoid == false)
                local list = game.actors(16)
                for _, a in ipairs(list) do
                    if a.key == e.target_key then assert(a.tribe_key == 2002 and a.tribe_humanoid == false) bsx.log("kill wolf") end
                end
            end)
        )lua", R"({"name":"Kill","version":"1","lua_api":10,"uses":["snapshots"]})");
        SnapshotActor wolf;
        wolf.address = 0x5000; wolf.key = 444; wolf.kind = 1;
        wolf.has_character_row = true; wolf.character_row = 12;
        wolf.has_character_name = true; wolf.character_name = "Npc_Wolf";
        wolf.has_faction = true; wolf.faction = 4;
        wolf.has_tribe = true; wolf.tribe_key = 2002; wolf.tribe_name = "Tribe_Wolf";
        wolf.has_tribe_crime_type = true; wolf.tribe_crime_type = 4;
        wolf.has_tribe_humanoid = true;
        f.world.actors = {wolf};
        auto req = f.state_requirements();
        static std::vector<uint32_t> kills;
        kills = {444, 555};
        req.enable_wave21_event = [](void*, Wave21EventKind, std::string&) { return true; };
        req.drain_wave21_events = [](void*, Wave21EventRecord* out, std::size_t max, std::size_t& count) {
            count = 0;
            for (; count < max && !kills.empty(); ++count) {
                out[count].kind = Wave21EventKind::Kill;
                out[count].u32_a = kills.front();
                kills.erase(kills.begin());
            }
        };
        Fake fake;
        Host host(fake.api, dir, req, configured_limits(fake.api));
        CHECK(host.start());
        fake.send(BSX_EVENT_WORLD_READY, &ready);
        fake.frame(1);
        fake.frame(2);
        CHECK(fake.logged("kill wolf") && fake.logged("kill unknown"));
        CHECK(host.status().front().error_count == 0);
    }
}
