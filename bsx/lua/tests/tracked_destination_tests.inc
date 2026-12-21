// game.world.tracked_destination(): the reader on fake memory, then the Lua contract.
namespace tracked_tests {
namespace td = bsx::lua::tracked_destination;

struct Memory {
    std::map<std::uintptr_t, std::vector<unsigned char>> cells;
    std::map<std::uintptr_t, unsigned> reads;
    std::function<void(Memory&, std::uintptr_t, unsigned)> before;  // runs before the nth read of an address
    template<class T> void put(std::uintptr_t at, T v) {
        const auto* p = reinterpret_cast<const unsigned char*>(&v);
        cells[at].assign(p, p + sizeof v);
    }
    bool read(std::uintptr_t at, void* out, std::size_t n) {
        if (before) before(*this, at, ++reads[at]);
        const auto it = cells.find(at);
        if (it == cells.end() || it->second.size() != n) return false;
        std::memcpy(out, it->second.data(), n);
        return true;
    }
};
struct Pos { float v[3]; };

constexpr std::uintptr_t actor = 0x100000, table = 0x110000, component = 0x120000, manager = 0x130000,
                         global = 0x140000, block = 0x150000, record = 0x160000;
const td::Layout layout{0x68, 0x138, 0x18, 0x188, 0x900000, 0x900148, global, 0xA8, 8, 0x20};

Memory world(uint16_t row, uint64_t key, uint8_t type, Pos pos) {
    Memory m;
    m.put(actor + 0x68, table); m.put(table + 0x138, component);
    m.put(component, layout.component_vtable); m.put(component + 0x18, manager);
    m.put(manager, layout.manager_vtable); m.put(manager + 0x188, row);
    m.put(global, block); m.put(block + 0xA8, record);
    m.put(record, key); m.put(record + 8, type); m.put(record + 0x20, pos);
    return m;
}
std::string run(Memory& m, td::Sample& s) {
    m.reads.clear();
    const char* why = td::sample(layout, actor, s, [&](std::uintptr_t at, auto& dest) noexcept {
        return m.read(at, &dest, sizeof dest);
    });
    return why ? why : "";
}

void reader() {
    const Pos here{{-10580.0f, 609.0f, -4405.0f}};
    const uint64_t key = td::mission_record_key(4972);
    CHECK(key == 0xFFFFFFFFFFFF136Cull);
    td::Sample s;
    {
        auto m = world(4972, key, 2, here);
        CHECK(run(m, s).empty() && s.tracked && s.has_position && s.row == 4972 &&
              s.x == here.v[0] && s.y == here.v[1] && s.z == here.v[2]);
    }
    {   // Nothing tracked wins over a record that still holds a position.
        auto m = world(td::no_mission, key, 2, here);
        CHECK(run(m, s).empty() && !s.tracked && !s.has_position && s.x == 0.0f);
    }
    // Tracked, but the record does not name this mission: another row, a lower high bit, a manual pin, another type,
    // no key, or a position that cannot be one. Never a position from it.
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    const struct { uint64_t key; uint8_t type; Pos pos; } others[]{
        {td::mission_record_key(4973), 2, here}, {4972, 2, here}, {key & ~(1ull << 40), 2, here},
        {~0ull, 0x16, here}, {key, 0x16, here}, {key, 4, here}, {~0ull, 0x16, {{0, 0, 0}}},
        {key, 2, {{0, 0, 0}}}, {key, 2, {{nan, 1, 2}}}, {key, 2, {{1, inf, 2}}}, {key, 2, {{1, 2, -inf}}}};
    for (const auto& o : others) {
        auto m = world(4972, o.key, o.type, o.pos);
        CHECK(run(m, s).empty() && s.tracked && s.row == 4972 && !s.has_position &&
              s.x == 0.0f && s.y == 0.0f && s.z == 0.0f);
    }
    {   // One zero coordinate is a real place; no block and no record are "no position".
        auto m = world(1, td::mission_record_key(1), 2, {{0, 5, 0}});
        CHECK(run(m, s).empty() && s.has_position && s.y == 5.0f);
        m.put(block + 0xA8, std::uintptr_t{0});
        CHECK(run(m, s).empty() && s.tracked && !s.has_position);
        m.put(global, std::uintptr_t{0});
        CHECK(run(m, s).empty() && s.tracked && !s.has_position);
    }
    // Broken chains: each has a reason of its own kind, and none reads as "nothing is tracked".
    const auto broken = [&](std::uintptr_t at, std::uintptr_t value, const char* want) {
        auto m = world(4972, key, 2, here);
        m.put(at, value);
        CHECK(run(m, s) == want && !s.tracked && !s.has_position);
        m.cells.erase(at);
        CHECK(run(m, s) == want && !s.tracked);
        CHECK(std::string(want) != td::reason_nothing);
    };
    broken(actor + 0x68, 0, td::reason_component);
    broken(table + 0x138, 3, td::reason_component);
    broken(component, 0x900148, td::reason_component);
    broken(component + 0x18, 0, td::reason_manager);
    broken(manager, 0x900000, td::reason_manager);
    broken(global, 7, td::reason_unreadable);
    broken(block + 0xA8, 0x160001, td::reason_unreadable);
    for (const auto at : {manager + 0x188, record, record + 8, record + 0x20}) {
        auto m = world(4972, key, 2, here);
        m.cells.erase(at);
        CHECK(run(m, s) == td::reason_unreadable && !s.tracked);
    }
    {   // Changed once between the two copies: read again, and the settled state is returned whole.
        auto m = world(4972, key, 2, here);
        m.before = [](Memory& w, std::uintptr_t at, unsigned n) {
            if (at == record + 0x20 && n == 2) w.put(record + 0x20, Pos{{7, 8, 9}});
        };
        CHECK(run(m, s).empty() && s.has_position && s.x == 7.0f && s.y == 8.0f && s.z == 9.0f);
    }
    {   // The tracked row switches after the record was copied: never the old row with the new position.
        auto m = world(4972, key, 2, here);
        m.before = [](Memory& w, std::uintptr_t at, unsigned n) {
            if (at == manager + 0x188 && n == 2) w.put(manager + 0x188, uint16_t{5432});
        };
        CHECK(run(m, s).empty() && s.tracked && s.row == 5432 && !s.has_position);
    }
    // Changes on every copy: key, type, position, record pointer or row. Refused after a bounded number of tries.
    const auto restless = [&](auto change) {
        auto m = world(4972, key, 2, here);
        m.before = change;
        CHECK(run(m, s) == td::reason_changed && !s.tracked && !s.has_position);
        CHECK(m.reads[manager + 0x188] == 2u * td::max_attempts);
    };
    restless([](Memory& w, std::uintptr_t at, unsigned n) { if (at == record) w.put(record, uint64_t{n}); });
    restless([](Memory& w, std::uintptr_t at, unsigned n) { if (at == record + 8) w.put(record + 8, uint8_t(n)); });
    restless([](Memory& w, std::uintptr_t at, unsigned n) {
        if (at == record + 0x20) w.put(record + 0x20, Pos{{float(n), 0, 0}});
    });
    restless([](Memory& w, std::uintptr_t at, unsigned n) {
        if (at == manager + 0x188) w.put(manager + 0x188, uint16_t(n));
    });
    restless([](Memory& w, std::uintptr_t at, unsigned n) {
        if (at != block + 0xA8) return;
        const std::uintptr_t next = record + 0x1000 * (n % 2);
        w.put(block + 0xA8, next);
        w.put(next, td::mission_record_key(4972)); w.put(next + 8, uint8_t{2}); w.put(next + 0x20, Pos{{1, 2, 3}});
    });

    // sequence: up on a change of mission, position or tracked state, steady otherwise, never reused after a reset.
    td::Sequence seq;
    td::Sample a{true, true, 10, 1, 2, 3}, none;
    const auto first = seq.observe(a);
    CHECK(first == 1 && seq.observe(a) == first);
    auto moved = a; moved.z = 4;
    CHECK(seq.observe(moved) == 2 && seq.observe(moved) == 2);
    auto other = moved; other.row = 11;
    CHECK(seq.observe(other) == 3);
    td::Sample no_pos{true, false, 11, 0, 0, 0};
    CHECK(seq.observe(no_pos) == 4 && seq.observe(none) == 5 && seq.observe(none) == 5 && seq.observe(a) == 6);
    seq.reset();
    CHECK(seq.observe(a) == 7 && seq.observe(a) == 7);
}

void lua(const fs::path& root) {
    HostSnapshotFixture f;
    const auto dir = root / "tracked_destination";
    script(dir, "snap", R"lua(
        local function get() return game.world.tracked_destination() end
        bsx.on('frame', function(e)
            local v, r = get()
            if e.frame == 1 then
                assert(v == nil and r == 'world is not ready')
            elseif e.frame == 2 then
                assert(v == nil and r == 'nothing is tracked')
                v, r = game.world.tracked_destination(1)
                assert(v == nil and r == 'tracked_destination takes no arguments')
            elseif e.frame == 3 then
                assert(v.type == 'mission' and v.mission_key == 4294965351 and v.name == 'Mission_Test')
                assert(v.has_position == true and v.x == -10580 and v.y == 609 and v.z == -4405 and v.sequence == 9)
            elseif e.frame == 4 then
                assert(v.type == 'mission' and v.mission_key == 4294965351 and v.name == nil)
                assert(v.has_position == false and v.x == nil and v.y == nil and v.z == nil and v.sequence == 10)
            elseif e.frame == 5 then
                assert(v == nil and r == 'tracked destination unavailable on this build: test')
            elseif e.frame == 7 then
                assert(v.name == 'Mission_Kept'); kept = v.sequence
                assert(get().sequence == kept)
            elseif e.frame == 8 or e.frame == 10 then
                assert(v == nil and r == 'world is not ready')
            elseif e.frame == 9 then
                assert(v.name == 'Mission_Kept' and v.sequence > kept)
            end
            bsx.log('tracked frame ' .. e.frame .. ' ok')
        end)
    )lua", f.manifest());
    Fake fake; fake.settings["SnapshotProvider"] = 1;
    fake.settings["ServerCommands"] = 0;
    auto r = f.requirements();
    static TrackedDestinationSnapshot dest;
    static std::string refusal;
    static int resets;
    static td::Sequence seq;
    dest = {}; refusal.clear(); resets = 0; seq.reset();
    r.read_tracked_destination = [](void*, TrackedDestinationSnapshot& out, std::string& err) {
        out = dest;
        err = refusal;
        if (dest.sequence == 0) out.sequence = seq.observe({dest.tracked, dest.has_position, 1, dest.x, dest.y, dest.z});
        return refusal.empty();
    };
    r.reset_tracked_destination = [](void*) { ++resets; seq.reset(); };  // like the real one: the game state stays, the last observation goes
    Host host(fake.api, dir, r, configured_limits(fake.api));
    CHECK(host.start());
    const auto step = [&](uint64_t n) {
        fake.frame(n); on(host);
        CHECK(fake.logged("tracked frame " + std::to_string(n) + " ok"));
    };
    step(1);
    bsx_world_ready_event ready{sizeof ready, 0};
    fake.send(BSX_EVENT_WORLD_READY, &ready);
    step(2);
    dest = {true, true, 4294965351u, "Mission_Test", -10580.0f, 609.0f, -4405.0f, 9};
    step(3);
    dest = {true, false, 4294965351u, "", 1.0f, 2.0f, 3.0f, 10};  // coordinates without has_position stay hidden
    step(4);
    refusal = "tracked destination unavailable on this build: test";
    step(5);
    refusal.clear();
    // Still tracked after a load: hidden until the world is ready again, then a new sequence number.
    dest = {true, true, 5u, "Mission_Kept", 1.0f, 2.0f, 3.0f, 0};
    step(7);
    int before = resets;
    bsx_save_load_event load{sizeof load, 1, 108, 0};
    fake.send(BSX_EVENT_SAVE_LOAD, &load);
    CHECK(resets > before);
    step(8);
    fake.send(BSX_EVENT_WORLD_READY, &ready);
    step(9);
    before = resets;
    bsx_title_screen_event title{};
    title.struct_size = sizeof title;
    fake.send(BSX_EVENT_TITLE_SCREEN, &title);
    CHECK(resets > before);
    step(10);
}

void off(const fs::path& root) {
    HostSnapshotFixture f;
    const auto dir = root / "tracked_destination_off";
    script(dir, "snap", R"lua(
        local v, r = game.world.tracked_destination()
        assert(v == nil and r ~= 'nothing is tracked')
        bsx.log('tracked off ok')
    )lua", f.manifest());
    Fake fake; fake.settings["SnapshotProvider"] = 0;
    Host host(fake.api, dir, f.requirements(), configured_limits(fake.api));
    CHECK(host.start()); fake.frame(); on(host);
    CHECK(fake.logged("tracked off ok") && f.install_calls == 0);
}
}  // namespace tracked_tests

void tracked_destination_test(const fs::path& root) {
    tracked_tests::reader();
    tracked_tests::lua(root);
    tracked_tests::off(root);
}
