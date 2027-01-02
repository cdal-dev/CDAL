// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// No snapshot provider is enabled. A fake successful scope implementation would
// not prove the game's lock phase or a native wait bound. The counters cover
// substituted native canary calls and guarded-read region queries.
namespace scope_read_test {
unsigned calls = 0;
std::uintptr_t native_canary() { ++calls; return 0; }
void canaries(ReadFixture& data) {
    calls = 0;
    for (const char* name : {"ClientActorManager::FindActorScope", "ClientActorScope::Release",
                            "ReadLockScope::Acquire", "ClientActor::GetCutsceneHandle"})
        data.addresses[name] = {reinterpret_cast<std::uintptr_t>(&native_canary), "resolved"};
}
const char* four = R"lua(
    local function refused(fn, needle)
        local value, reason = fn()
        assert(value == nil and type(reason) == 'string' and reason:find(needle, 1, true), tostring(reason))
    end
    local function reads(needle)
        refused(function() return game.actors(256) end, needle)
        refused(function() return game.position(1) end, needle)
        refused(function() return game.stats.read(1,65534) end, needle)
        refused(game.in_cutscene, needle)
    end
)lua";

struct Hotkey {
    static Hotkey* current;
    bsx_event_fn fn = nullptr;
    void* user = nullptr;
    unsigned removed = 0;
    bsx_hotkeys_service_v1 service{sizeof(service), 1,
        [](bsx_plugin*, uint32_t vk, uint32_t modifiers, bsx_event_fn callback, void* user,
           const char*, uint64_t* token) -> bsx_result {
            CHECK(vk == VK_F9 && modifiers == BSX_KEY_MOD_CTRL);
            current->fn = callback; current->user = user; *token = 1; return BSX_OK;
        }, [](bsx_plugin*, uint64_t token) -> bsx_result {
            CHECK(token == 1); current->fn = nullptr; ++current->removed; return BSX_OK;
        }};
    Hotkey() { CHECK(!current); current = this; }
    ~Hotkey() { current = nullptr; }
    void fire() {
        CHECK(fn);
        bsx_key_event event{}; event.struct_size = sizeof(event); event.virtual_key = VK_F9;
        event.modifiers = BSX_KEY_MOD_CTRL; event.down = 1; event.repeat_count = 1;
        fn(BSX_EVENT_KEY, &event, user);
    }
};
Hotkey* Hotkey::current = nullptr;
}

void scope_reads(const fs::path& root) {
    using namespace scope_read_test;
    for (uint32_t build : {2976, 3392, 3424, 3446, 3460, 3462, 9999}) {
        ReadFixture data(build); canaries(data);
        ReadQueries queries; // no regions: guarded-read queries fail
        const auto dir = root / std::to_string(build);
        script(dir, "scope", std::string(four) + R"lua(
            bsx.on('frame', function(e)
                if e.frame == 2 then for i=1,64 do reads('SnapshotProvider=1') end end
            end)
        )lua", data.manifest());
        Fake fake; Host host(fake.api, dir, data.requirements()); HostTestAccess::read_query(host, ReadQueries::query);
        CHECK(host.start()); fake.frame(); fake.frame(2); on(host);
        CHECK(calls == 0 && queries.calls == 0);
        std::cout << "build=" << build << " refusals_256_ms=" << host.status().front().last_callback_ms
                  << " native_calls=" << calls << " game_queries=" << queries.calls << '\n';
    }
    for (uint32_t build : {0}) {
        ReadFixture data(build); canaries(data);
        const auto dir = root / ("unknown-" + std::to_string(build));
        script(dir, "scope", std::string(four) + "reads('exact checked game build')", data.manifest());
        Fake fake; Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
        CHECK(calls == 0);
    }
    // Missing declarations must still be reported before layout/refusal details.
    {
        ReadFixture data; canaries(data);
        const auto dir = root / "undeclared";
        script(dir, "scope", std::string(four) + "reads('not listed')",
               R"({"name":"Scope","version":"1","lua_api":3})");
        Fake fake; Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
        CHECK(calls == 0);
    }
    // Refusals remain interruptible Lua work. No acquired scope can survive an
    // error, timeout or shutdown because no scope is constructed at all.
    for (const char* mode : {"error", "budget"}) {
        ReadFixture data; canaries(data); ReadQueries queries;
        const auto dir = root / mode;
        const std::string body = std::string(mode) == "error"
            ? "reads('SnapshotProvider=1'); error('after refusal')" : "while true do reads('SnapshotProvider=1') end";
        script(dir, "scope", std::string(four) + "bsx.on('frame', function(e) if e.frame==2 then " + body + " end end)", data.manifest());
        Limits limits; limits.callback_time = std::chrono::milliseconds(50);
        Fake fake; Host host(fake.api, dir, data.requirements(), limits); HostTestAccess::read_query(host, ReadQueries::query);
        CHECK(host.start()); fake.frame(); on(host);
        const auto before = Clock::now(); fake.frame(2);
        const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - before).count();
        off(host, std::string(mode) == "error" ? "after refusal" : "time limit");
        CHECK(calls == 0 && queries.calls == 0 && elapsed < 1000);
        std::cout << mode << " elapsed_ms=" << elapsed << " native_calls=0 game_queries=0\n";
    }
}

void player_state_test(const fs::path& root) {
    using namespace scope_read_test;
    // Source inspection shows the refusal does not consult game pointers or
    // call the game. The counters below observe only substituted canaries and
    // guarded-read region queries, including without an exact build or player.
    for (uint32_t build : {0, 2976, 3392, 3424, 3446, 3460, 3462, 3479, 9999}) {
        ReadFixture data(build); canaries(data);
        if (build == 0) data.global = 0; // no world/player on an unknown build
        ReadQueries queries;
        const auto dir = root / std::to_string(build);
        script(dir, "state", R"lua(
            local value, reason = game.player_state()
            assert(value == nil and reason == 'the player state requires [Lua] SnapshotProvider=1')
            value, reason = game.player_state(1)
            assert(value == nil and reason == 'player_state takes no arguments')
        )lua", R"({"name":"State","version":"1","lua_api":3})");
        Fake fake; Host host(fake.api, dir, data.requirements());
        HostTestAccess::read_query(host, ReadQueries::query);
        CHECK(host.start()); fake.frame(); on(host);
        CHECK(calls == 0 && queries.calls == 0);
    }
    for (int api : {1, 2}) {
        ReadFixture data; canaries(data);
        const auto dir = root / ("old-" + std::to_string(api));
        const auto manifest_json = std::string("{\"name\":\"State\",\"version\":\"1\",\"lua_api\":") +
                                   std::to_string(api) + "}";
        script(dir, "state", api == 1 ? "assert(game == nil)" : "assert(game.player_state == nil)", manifest_json);
        Fake fake; Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
        CHECK(calls == 0);
    }
}

void where_am_i_test(const fs::path& root) {
    using namespace scope_read_test;
    for (const char* mode : {"refusals", "no-player", "unloaded-hp", "cancel"}) {
        const auto dir = root / mode;
        fs::create_directories(dir);
        fs::copy(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "where_am_i", dir / "where_am_i", fs::copy_options::recursive);
        ReadFixture data; canaries(data);
        if (std::string(mode) == "no-player") data.global = 0;
        if (std::string(mode) == "unloaded-hp") data.stat_rows[0] = 0;
        Fake fake; Hotkey key; fake.services[BSX_HOTKEYS_SERVICE] = &key.service;
        {
            Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
            CHECK(fake.logged("ready ctrl+f9")); key.fire(); key.fire(); fake.frame(2); on(host);
            CHECK(!fake.logged("position elapsed_ms=")); // hotkey only schedules
            if (std::string(mode) == "cancel") {
                bsx_save_load_event load{sizeof load, 1, 108, 0}; fake.send(BSX_EVENT_SAVE_LOAD, &load);
            }
            for (uint64_t frame = 3; frame <= 8; ++frame) { fake.frame(frame); on(host); }
            if (std::string(mode) == "cancel") CHECK(!fake.logged("elapsed_ms="));
            else {
                for (const char* label : {"position", "nearest_five", "hp", "in_cutscene"}) {
                    const std::string prefix = std::string("where_am_i: ") + label + " elapsed_ms=";
                    CHECK(std::count_if(fake.logs.begin(), fake.logs.end(), [&](const auto& line) {
                        return line.find(prefix) != std::string::npos && line.find("unavailable:") != std::string::npos;
                    }) == 1);
                }
                CHECK(!fake.logged("unexpected result"));
                if (std::string(mode) == "no-player") CHECK(fake.logged("no world yet"));
                if (std::string(mode) == "unloaded-hp") CHECK(fake.logged("definition row not loaded"));
            }
            CHECK(calls == 0 && HostTestAccess::timers(host) == 0);
        }
        CHECK(key.removed == 1 && !key.fn);
    }
}
