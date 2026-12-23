#include "../../src/loader.hpp"
#include "../service.h"
#include <bsx/companions.h>
#include <cdal/cdal.h>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(std::string("CHECK failed: ") + #condition); } while (false)
void put(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary); file << text; CHECK(bool(file));
}
// bsx.fs.write finishes on a worker thread, so a script's file can appear shortly after the frame.
std::string read(const fs::path& path);
bool eventually(const fs::path& path, const std::string& text) {
    for (int i = 0; i < 500; ++i) {
        if (fs::exists(path) && read(path) == text) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
std::string read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
void script(const fs::path& root, const std::string& folder, const std::string& code,
            const std::string& requirements = "") {
    put(root / "scripts" / folder / "script.json", "{\"name\":\"Test\",\"version\":\"1\"" + requirements + "}");
    put(root / "scripts" / folder / "main.lua", code);
}
int main(int argc, char** argv) {
    fs::path log_path;
    try {
        CHECK(argc == 4);
        const fs::path dll = fs::u8path(argv[1]), fixture = fs::u8path(argv[2]), root = fs::u8path(argv[3]);
        const auto image = read(fixture / "fixture.exe");
        const auto database = (fixture / "exact").u8string();
        cdal_init_options options{}; options.struct_size = sizeof options;
        options.directory_utf8 = database.c_str(); options.module_base = image.data(); options.module_size = image.size();
        CHECK(cdal_init_ex(&options) == CDAL_OK);
        fs::create_directories(root / "plugins");
        fs::copy_file(dll, root / "plugins/BSX.Lua.dll");
        // The limit is wall time, so on a busy PC a small one turns off a script that does nothing wrong (PF-064).
        // 2000 is the most the plugin takes; the budget script below still runs into it.
        put(root / "plugins/BSX.Lua.dll.ini", "[Lua]\nTimeBudgetMs=2000\nMaxScriptMemoryMB=1\nHotReload=1\n");
        script(root, "good", R"lua(
            assert(mem.read_u8(cdal.address('Test::Direct')) == 64)
            assert(cdal.address('Test::vtable') == nil)
            local pack = assert(cdal.pack('fixture.cdal'))
            assert(mem.read_u8(pack:address('Fixture::DOS')) == 90)
            assert(pack:status('Fixture::DOS') == 'verified')
            assert(pack:address('Fixture::Missing') == nil)
            local offset, why = pack:address('Fixture::Offset')
            assert(offset == nil and why == 'offset ID has no address')
            bsx.after(0, function() bsx.fs.write('timer.txt', 'real defer') end)
            bsx.on('equip', function() error('stale native subscription') end)
            local keys, hits = 0, 0
            bsx.on('key', function(e)
                if e.virtual_key == 116 then
                    -- A stall like a busy PC's: longer than a small time limit (PF-064).
                    local start = os.clock()
                    while keys == 0 and os.clock() - start < 0.1 do end
                    keys = keys + 1; bsx.fs.write('keys.txt', tostring(keys))
                end
            end)
            bsx.hotkey('ctrl+f5', function(e)
                assert(e.virtual_key == 116 and e.scan_code == 63 and e.down and not e['repeat'])
                hits = hits + 1; bsx.fs.write('hotkey.txt', tostring(hits))
            end)
            local combat = {}
            for _, name in ipairs({'hit', 'death', 'revive'}) do
                bsx.on(name, function(e)
                    assert((e.target_key or e.actor_key) == 456 and e.generation == '8')
                    combat[#combat + 1] = name
                    bsx.fs.write('combat.txt', table.concat(combat, ','))
                end)
            end
            function on_unload() bsx.fs.write('unload.txt', 'real unsubscribe') end
        )lua", ",\"needs_ids\":[\"Test::Direct\"],\"packs\":[\"fixture.cdal\"]");
        script(root, "missing", "error('must not run')", ",\"needs_ids\":[\"Unknown::ID\"]");
        script(root, "memory", "local t={}; for i=1,1000 do t[i]=string.rep('x',4096)..i end");
        script(root, "budget", "while true do end");
        bsx::Config config;
        config.plugin_dir = root / "plugins"; config.log_path = root / "bsx.log"; config.cdal_ready = true;
        config.enable_event = [](uint32_t) { return std::string{}; }; // no native hooks or game
        log_path = config.log_path;
        bsx::Loader loader(config); loader.run();
        bsx_plugin native; native.name = "Native keys fixture"; native.state = BSX_PLUGIN_LOADED;
        native.ready = native.decided = true; native.api_version = 3;
        unsigned native_hits = 0; uint64_t native_key = 0;
        CHECK(loader.register_hotkey(&native, 0x74, BSX_KEY_MOD_CTRL,
            [](uint32_t, const void*, void* p) { ++*static_cast<unsigned*>(p); }, &native_hits, "test", &native_key) == BSX_OK);
        CHECK(loader.is_loaded("BSX.Lua"));
        const auto* roster = static_cast<const bsx_companions_service_v1*>(loader.get_service(BSX_COMPANIONS_SERVICE_V1));
        CHECK(roster && roster->struct_size == sizeof(*roster) && roster->api_version == 1);
        bsx_companion_snapshot_v1 unready{};
        unready.struct_size = sizeof unready;
        unready.count = 1;
        char roster_error[192]{};
        CHECK(roster->snapshot(roster->context, 0, &unready, roster_error, sizeof roster_error) == BSX_E_UNAVAILABLE);
        CHECK(!unready.count && roster_error[0]);
        uint32_t ticket = 555;
        CHECK(roster->request(roster->context, 1, BSX_COMPANION_JOIN, 123, 123, &ticket,
                              roster_error, sizeof roster_error) == BSX_E_UNAVAILABLE && !ticket);
        // The read-only status service is registered beside the unchanged roster service.
        const auto* hires = static_cast<const bsx_companions_service_v2*>(loader.get_service(BSX_COMPANIONS_SERVICE_V2));
        CHECK(hires && hires->struct_size == sizeof(*hires) && hires->api_version == 2 && hires->status);
        CHECK(loader.get_public_service(BSX_COMPANIONS_SERVICE_V2) == hires);
        CHECK(static_cast<const void*>(hires) != static_cast<const void*>(roster));
        CHECK(loader.get_service(BSX_COMPANIONS_SERVICE_V1) == roster && roster->api_version == 1);
        const auto* inspect = static_cast<const bsx_companions_service_v3*>(loader.get_service(BSX_COMPANIONS_SERVICE_V3));
        CHECK(inspect && inspect->struct_size == sizeof(*inspect) && inspect->api_version == 3 && inspect->inspect);
        CHECK(loader.get_public_service(BSX_COMPANIONS_SERVICE_V3) == inspect);
        CHECK(loader.get_service(BSX_COMPANIONS_SERVICE_V2) == hires && hires->api_version == 2);
        bsx_companion_inspection_v3 sample{};
        sample.struct_size = sizeof sample;
        sample.ai.profile_key = 1;
        CHECK(inspect->inspect(inspect->context, 77, 88, 770, &sample, roster_error, sizeof roster_error) == BSX_E_UNAVAILABLE);
        CHECK(!sample.status.owned && !sample.ai.profile_key && sample.struct_size == sizeof sample && roster_error[0]);
        bsx_companion_status_v2 hire{};
        CHECK(hires->status(hires->context, 0, 0, 770, &hire, roster_error, sizeof roster_error) == BSX_E_ARGS);
        hire.struct_size = sizeof hire;
        hire.owned = hire.support_registered = 1;
        roster_error[0] = 0;
        CHECK(hires->status(hires->context, 0, 0, 770, &hire, roster_error, sizeof roster_error) == BSX_E_UNAVAILABLE);
        CHECK(!hire.owned && !hire.support_registered && hire.struct_size == sizeof hire && roster_error[0]);
        CHECK(hires->status(hires->context, 0, 0, 0, &hire, roster_error, sizeof roster_error) == BSX_E_ARGS);
        CHECK(hires->status(hires->context, 0, 123, UINT64_MAX, &hire, roster_error, sizeof roster_error) == BSX_E_ARGS);
        const auto* service = static_cast<const bsx_lua_service_v1*>(loader.get_service("BSX.Lua/1"));
        CHECK(service && service->struct_size == sizeof(*service) && service->api_version == 1);
        auto summary = [&] {
            char buffer[512]{}; const auto size = service->status(buffer, sizeof buffer);
            CHECK(size == std::strlen(buffer) + 1); return std::string(buffer);
        };
        CHECK(summary() == "pending: first FRAME");
        const auto* console = static_cast<const bsx_lua_console_service_v1*>(loader.get_service("BSX.Lua.Console/1"));
        CHECK(console && console->api_version == 1);
        const auto* bus = static_cast<const bsx_lua_bus_service_v1*>(loader.get_public_service(BSX_LUA_BUS_SERVICE_V1));
        CHECK(bus && bus->struct_size == sizeof(*bus) && bus->api_version == BSX_LUA_BUS_V1_VERSION);
        // BSX owns BSX.World/1 and passes the commands on to the table the real DLL registered.
        const auto* world = static_cast<const bsx_world_service_v1*>(loader.get_public_service(BSX_WORLD_SERVICE_V1));
        CHECK(world && world->struct_size == sizeof(*world) && world->api_version == BSX_WORLD_VERSION);
        char world_reason[256]{};
        CHECK(world->queue_stat_add(world->context, 0, 1, world_reason, sizeof world_reason) == BSX_E_UNAVAILABLE);
        CHECK(std::string(world_reason) == "BSX.World/1 server commands require [Lua] ServerCommands=1");
        uint64_t bus_sub = 0;
        CHECK(bus->subscribe(bus->context, "integration.*", &bus_sub) == BSX_LUA_BUS_OK && bus_sub != 0);
        const char bus_json[] = R"({"hello":true})";
        CHECK(bus->emit_json(bus->context, "integration.ping", bus_json, sizeof(bus_json) - 1) == BSX_LUA_BUS_OK);
        const char chunk[] = "bsx.log('console integration hi'); return 42";
        CHECK(console->submit(console->context, chunk, sizeof(chunk) - 1) == 1);
        bsx_plugin noisy; noisy.name = "BSX.Lua";
        for (int i = 0; i < 110; ++i) loader.log(&noisy, BSX_LOG_INFO, "quota fixture");
        bsx_frame_event frame{sizeof(frame), 1}; loader.send(BSX_EVENT_FRAME, &frame);
        char bus_topic[BSX_LUA_BUS_MAX_TOPIC + 1]{};
        char bus_out[128]{};
        size_t bus_out_bytes = 0;
        CHECK(bus->poll(bus->context, bus_sub, bus_topic, sizeof bus_topic, bus_out, sizeof bus_out, &bus_out_bytes, nullptr) == BSX_LUA_BUS_OK);
        CHECK(std::string_view(bus_topic) == "integration.ping");
        CHECK(std::string_view(bus_out) == R"({"hello":true})");
        CHECK(bus->unsubscribe(bus->context, bus_sub) == BSX_LUA_BUS_OK);
        CHECK(!fs::exists(root / "scripts/good/data/timer.txt"));
        CHECK(summary().find("3 off, 1 on") != std::string::npos);
        const auto* status = static_cast<const bsx_status_service_v1*>(loader.get_service("BSX.Status/1"));
        CHECK(status && status->count() == 6); // Lua DLL, four scripts and interactive console
        bool budget_row = false;
        for (uint32_t i = 0; i < status->count(); ++i) {
            bsx_status_row_v1 row{}; CHECK(status->at(i, &row) == BSX_OK);
            if (std::string(row.file) == "scripts/budget") {
                budget_row = true; CHECK(std::string(row.status).find("errors=1") == 0);
            }
        }
        CHECK(budget_row);
        char console_output[1024]{};
        console->output(console->context, console_output, sizeof console_output);
        CHECK(std::strstr(console_output, "console integration hi") && std::strstr(console_output, "42"));
        auto log = (loader.flush_log(), read(root / "bsx.log"));
        CHECK(log.find("loading BSX.Lua " BSX_VERSION_STRING " (BSX.Lua.dll)") != std::string::npos);
        CHECK(log.find("off: needs Unknown::ID") != std::string::npos);
        CHECK(log.find("off: memory cap reached") != std::string::npos);
        CHECK(log.find("off: callback time limit exceeded") != std::string::npos);
        CHECK(log.find("Startup summary: BSX ") != std::string::npos);
        CHECK(log.find("scripts/good (Test): loaded") != std::string::npos);
        CHECK(log.find("Startup summary end") != std::string::npos);
        char truncated[2]{}; CHECK(service->status(truncated, sizeof truncated) > sizeof truncated && truncated[1] == 0);
        CHECK(service->status(nullptr, 0) > 1);
        ++frame.frame; loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(eventually(root / "scripts/good/data/timer.txt", "real defer"));
        std::thread keys([&] {
            bsx_hit_event hit{sizeof hit, 123, 456, 789, 1, 8, 999};
            bsx_death_event death{sizeof death, 456, 123, 2, 8, 999};
            bsx_revive_event revive{sizeof revive, 456, 3, 8, 999};
            loader.send(BSX_EVENT_HIT, &hit);
            loader.send(BSX_EVENT_DEATH, &death);
            loader.send(BSX_EVENT_REVIVE, &revive);
            loader.key_observer().observe(0x100, 0x74, (0x3f << 16) | 1, BSX_KEY_MOD_CTRL);
            loader.key_observer().observe(0x100, 0x74, (0x3f << 16) | 1 | (intptr_t(1) << 30), BSX_KEY_MOD_CTRL);
            loader.key_observer().observe(0x101, 0x74, (0x3f << 16) | 1 | (intptr_t(1) << 31), BSX_KEY_MOD_CTRL);
        }); keys.join();
        CHECK(native_hits == 0 && !fs::exists(root / "scripts/good/data/hotkey.txt"));
        CHECK(!fs::exists(root / "scripts/good/data/combat.txt"));
        ++frame.frame; loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(native_hits == 1 && eventually(root / "scripts/good/data/keys.txt", "3"));
        CHECK(eventually(root / "scripts/good/data/hotkey.txt", "1"));
        CHECK(eventually(root / "scripts/good/data/combat.txt", "hit,death,revive"));
        log = (loader.flush_log(), read(root / "bsx.log"));
        CHECK(log.find("hotkey conflict: VK 116 modifiers 1 [good] with Native keys fixture [test]; both still fire") != std::string::npos);
        put(root / "scripts/good/main.lua", "bsx.fs.write('new.txt','real reload')");
        // Notifications are asynchronous. Pump frames through the quiet period
        // rather than assuming one OS completion has consumed every write.
        for (int i = 0; i < 100 && !fs::exists(root / "scripts/good/data/new.txt"); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            ++frame.frame; loader.send(BSX_EVENT_FRAME, &frame);
        }
        CHECK(eventually(root / "scripts/good/data/new.txt", "real reload"));
        CHECK(eventually(root / "scripts/good/data/unload.txt", "real unsubscribe"));
        loader.key_observer().observe(0x100, 0x74, (0x3f << 16) | 1, BSX_KEY_MOD_CTRL);
        bsx_revive_event revive{sizeof revive, 456, 4, 8, 999};
        loader.send(BSX_EVENT_REVIVE, &revive);
        bsx_equip_event equip{sizeof(equip), nullptr, 0, 0, 0}; loader.send(BSX_EVENT_EQUIP, &equip);
        ++frame.frame; loader.send(BSX_EVENT_FRAME, &frame);
        log = (loader.flush_log(), read(root / "bsx.log"));
        CHECK(log.find("stale native subscription") == std::string::npos);
        CHECK(native_hits == 2 && eventually(root / "scripts/good/data/hotkey.txt", "1"));
        CHECK(eventually(root / "scripts/good/data/keys.txt", "3"));
        CHECK(eventually(root / "scripts/good/data/combat.txt", "hit,death,revive"));
        CHECK(loader.remove_hotkey(&native, native_key) == BSX_OK);
        // Failed scripts stay off: host-created data/ must not restart them.
        const auto failure = log.find("[memory] Test: disabled until reload; off: memory cap reached");
        CHECK(failure != std::string::npos && log.find("[memory] Test: disabled until reload; off: memory cap reached", failure + 1) == std::string::npos);
        CHECK(summary().find("3 off, 1 on") != std::string::npos);

        // Real cdal.dll feature table attribution for BSX.Lua and its Lua scripts.
        auto has_cdal_feature = [&](const char* owner, const char* feature, uint32_t state, const char* reason_sub) -> bool {
            const uint32_t n = cdal_feature_count();
            for (uint32_t i = 0; i < n; ++i) {
                cdal_feature_info info{};
                info.struct_size = sizeof info;
                if (cdal_feature_at(i, &info) == CDAL_OK &&
                    std::strcmp(info.owner, owner) == 0 &&
                    std::strcmp(info.feature, feature) == 0 &&
                    info.state == state &&
                    (!reason_sub || std::strstr(info.reason, reason_sub) != nullptr)) {
                    return true;
                }
            }
            return false;
        };
        CHECK(has_cdal_feature("BSX.Lua", "plugin", CDAL_FEATURE_ON, nullptr));
        CHECK(has_cdal_feature("Test", "script:good", CDAL_FEATURE_ON, nullptr));
        CHECK(has_cdal_feature("Test", "script:missing", CDAL_FEATURE_OFF, "needs Unknown::ID"));
        CHECK(has_cdal_feature("Test", "script:memory", CDAL_FEATURE_OFF, "memory cap reached"));
        CHECK(has_cdal_feature("Test", "script:budget", CDAL_FEATURE_OFF, "callback time limit exceeded"));
        for (uint32_t i = 0; i < cdal_feature_count(); ++i) {
            cdal_feature_info info{};
            info.struct_size = sizeof info;
            CHECK(cdal_feature_at(i, &info) == CDAL_OK);
            CHECK(info.feature[0] != '\0');
        }
        std::cout << "PASS real BSX loader + Lua DLL: names/packs, settings, services, defer, key/hotkey/combat FRAME delivery, conflicts, unsubscribe/reload\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        // The log says why a script went off; a CI run keeps no other copy of it.
        if (!log_path.empty()) std::cerr << "--- bsx.log\n" << read(log_path);
        return 1;
    }
}
