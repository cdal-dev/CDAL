// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// One slow, noisy or badly named script must not hold the game or its neighbours.
std::string state_of(const Host& host, const std::string& folder) {
    for (const auto& s : host.status()) if (s.folder == folder) return s.state;
    return "missing";
}
std::string file_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void host_call_limit_test(const fs::path& root) {
    const std::string api5 = R"({"name":"T","version":"1","lua_api":5})";
    // A loop of host calls hardly uses the script's own budget. On a PC with fast file reads its small share still
    // reached 50 ms before the calls reached their limit, so this script gets a host with a bigger budget.
    script(root / "loop", "loop", R"lua(
        bsx.fs.write('a.txt', 'x')
        bsx.on('frame', function(e)
            if e.frame == 2 then while true do bsx.fs.read('a.txt') end end
        end)
    )lua", api5);
    script(root / "others", "provider", R"lua(
        bsx.bus.provide('slow', function() while true do end end)
        bsx.export('slow', function() while true do end end)
        bsx.bus.provide('long', function() local t = os.clock(); while os.clock() - t < 0.03 do end return 1 end)
    )lua", api5);
    // Three calls of 30 ms are more than the caller's own 50 ms, and none of its doing.
    script(root / "others", "waits", R"lua(
        bsx.on('frame', function(e)
            if e.frame ~= 2 then return end
            for _ = 1, 3 do assert(bsx.bus.call('long')) end
            bsx.log('caller of long calls survived')
        end)
    )lua", api5);
    script(root / "others", "caller", R"lua(
        bsx.on('frame', function(e)
            if e.frame ~= 3 then return end
            local ok, why = bsx.bus.call('slow')
            assert(not ok and why:find('time limit'))
            bsx.log('caller of a stuck provider survived')
        end)
    )lua", api5);
    {
        Fake fake; fake.settings["TimeBudgetMs"] = 1000;
        Host host(fake.api, root / "loop", {}, configured_limits(fake.api));
        CHECK(host.start()); fake.frame(1); on(host);
        const auto start = std::chrono::steady_clock::now();
        fake.frame(2);
        const auto took = std::chrono::steady_clock::now() - start;
        const auto state = state_of(host, "loop");
        std::cout << "loop: " << state << '\n'; // which of the two limits stopped it, for a failed run
        CHECK(state == "off: callback time limit exceeded in host calls (move them out of the loop)");
        CHECK(took >= std::chrono::seconds(2) && took < std::chrono::seconds(10));
    }
    Fake fake; Host host(fake.api, root / "others"); CHECK(host.start()); fake.frame(1); on(host, 3);
    fake.frame(2);
    CHECK(fake.logged("caller of long calls survived") && state_of(host, "waits") == "on");
    CHECK(state_of(host, "provider") == "on");
    fake.frame(3);
    CHECK(fake.logged("caller of a stuck provider survived") && state_of(host, "caller") == "on");
    CHECK(state_of(host, "provider") == "off: callback time limit exceeded");
}
void bus_limits_test(const fs::path& root) {
    const std::string api5 = R"({"name":"T","version":"1","lua_api":5})";
    script(root, "a_flood", R"lua(
        bsx.on('frame', function(e)
            if e.frame ~= 2 then return end
            local sent = 0
            for i = 1, 300 do if bsx.bus.emit('spam', i) then sent = sent + 1 end end
            bsx.log('flood sent ' .. sent)
        end)
    )lua", api5);
    script(root, "b_big", R"lua(
        bsx.on('frame', function(e)
            if e.frame ~= 2 then return end
            local big, sent = {}, 0
            for i = 1, 60 do big[i] = string.rep('x', 4096) end
            for _ = 1, 8 do if bsx.bus.emit('big', big) then sent = sent + 1 end end
            assert(sent > 0 and sent < 8, sent)
            bsx.log('big refused by size')
        end)
    )lua", api5);
    script(root, "c_quiet", R"lua(
        bsx.on('frame', function(e) if e.frame == 2 then assert(bsx.bus.emit('hp', 7)) end end)
        assert(bsx.mods.caller() == nil)
        bsx.bus.provide('who', function(_, caller) assert(caller == bsx.mods.caller()); return caller end)
        bsx.export('who', function() return bsx.mods.caller() end)
        bsx.export('wide', function(...) return 1, 2, 3, 4, 5 end)
    )lua", api5);
    script(root, "d_listen", R"lua(
        bsx.bus.on('hp', function(value, topic, sender)
            bsx.log(topic .. '=' .. value .. ' from ' .. tostring(sender))
        end)
        bsx.on('frame', function(e)
            if e.frame ~= 3 then return end
            local ok, who = bsx.bus.call('who')
            assert(ok and who == 'd_listen')
            local quiet = assert(bsx.mods.get('c_quiet'))
            assert(quiet.who() == 'd_listen')
            assert(select('#', quiet.wide(1, 2, 3, 4, 5, 6)) == 4)
            quiet.wide(1, 2, 3, 4, 5, 6)
            bsx.log('callers named')
        end)
    )lua", api5);
    Fake fake; Host host(fake.api, root); CHECK(host.start());
    for (uint64_t frame = 1; frame <= 4; ++frame) fake.frame(frame);
    on(host, 4);
    CHECK(fake.logged("flood sent 256") && fake.logged("big refused by size"));
    CHECK(fake.logged("hp=7 from c_quiet"));
    CHECK(fake.logged("[a_flood] bus message queue full: 44 message(s) not sent"));
    CHECK(!fake.logged("[c_quiet] bus message queue full"));
    CHECK(fake.logged("callers named"));
    CHECK(std::count_if(fake.logs.begin(), fake.logs.end(), [](const auto& line) {
        return line.find("c_quiet.wide: exported functions carry 4 arguments and 4 results; 6 passed and 5 returned") !=
            std::string::npos;
    }) == 1);
}
// A native plugin's message at each limit and one past it, and the reason in the log.
void native_bus_limits_test(const fs::path& root) {
    script(root, "long_text", R"lua(
        bsx.on('frame', function(e)
            if e.frame ~= 2 then return end
            local big = {}
            for i = 1, 17 do big[i] = string.rep('x', 4096) end
            assert(bsx.bus.emit('out.big', big) == 2)
            assert(bsx.bus.emit('out.big', 'small') == 2)
            local many = {}
            for i = 1, 65 do many[i] = i end
            local ok, why = pcall(bsx.bus.emit, 'out.big', many)
            assert(not ok and why:find('entry limit (64)', 1, true), why)
            bsx.log('long text sent')
        end)
    )lua", R"({"name":"T","version":"1","lua_api":5})");
    Fake fake; Host host(fake.api, root); CHECK(host.start());
    auto* bus = host.bus_service();
    CHECK(bus);
    auto list = [](std::size_t n, const std::string& item) {
        std::string json = "[";
        for (std::size_t i = 0; i < n; ++i) json += (i ? "," : "") + item;
        return json + "]";
    };
    auto emit = [&](const char* topic, const std::string& json) {
        return bus->emit_json(bus->context, topic, json.data(), json.size());
    };
    auto logged_times = [&](const std::string& text) {
        return std::count_if(fake.logs.begin(), fake.logs.end(),
            [&](const auto& line) { return line.find(text) != std::string::npos; });
    };
    uint64_t exact = 0, prefix = 0;
    CHECK(bus->subscribe(bus->context, "out.big", &exact) == BSX_LUA_BUS_OK);
    CHECK(bus->subscribe(bus->context, "out.*", &prefix) == BSX_LUA_BUS_OK);
    fake.frame(1);

    CHECK(emit("t.list", list(64, "1")) == BSX_LUA_BUS_OK);
    CHECK(emit("t.list", list(65, "1")) == BSX_LUA_BUS_INVALID);
    CHECK(emit("t.list", list(256, "1")) == BSX_LUA_BUS_INVALID);
    // 2 lists of 62 numbers and one more entry are 127 entries in all.
    const auto part = list(62, "1");
    CHECK(emit("t.all", "[" + part + "," + part + ",1]") == BSX_LUA_BUS_OK);
    CHECK(emit("t.all", "[" + part + "," + part + ",1,1]") == BSX_LUA_BUS_INVALID);
    CHECK(emit("t.deep", "[[[[[[1]]]]]]") == BSX_LUA_BUS_OK);
    CHECK(emit("t.deep", "[[[[[[[1]]]]]]]") == BSX_LUA_BUS_INVALID);
    CHECK(emit("t.text", "\"" + std::string(4096, 'x') + "\"") == BSX_LUA_BUS_OK);
    CHECK(emit("t.text", "\"" + std::string(4097, 'x') + "\"") == BSX_LUA_BUS_INVALID);
    CHECK(emit("t.size", std::string(BSX_LUA_BUS_MAX_JSON_BYTES + 1, ' ')) == BSX_LUA_BUS_INVALID);
    CHECK(emit("t.bad", "{bad") == BSX_LUA_BUS_INVALID);
    // 256 rows fit when they are packed into two texts.
    CHECK(emit("t.packed", list(2, "\"" + std::string(4096, 'x') + "\"")) == BSX_LUA_BUS_OK);
    fake.frame(2);
    CHECK(fake.logged("BSX.Lua.Bus/1: 2 message(s) on 't.list' lost: a list or object has more than 64 entries"));
    CHECK(fake.logged("BSX.Lua.Bus/1: 1 message(s) on 't.all' lost: the lists and objects together have more than 127 entries"));
    CHECK(fake.logged("on 't.deep' lost: tables are nested more than 6 deep"));
    CHECK(fake.logged("on 't.text' lost: a text is longer than 4096 bytes"));
    CHECK(fake.logged("on 't.size' lost: the JSON is longer than 65536 bytes"));
    CHECK(fake.logged("on 't.bad' lost: the text isn't valid JSON"));
    CHECK(!fake.logged("on 't.packed' lost"));
    CHECK(fake.logged("long text sent"));

    // One line for each topic and reason in ten seconds.
    CHECK(emit("t.list", list(65, "1")) == BSX_LUA_BUS_INVALID);
    fake.frame(3);
    fake.frame(4);
    CHECK(logged_times("on 't.list' lost") == 1);

    // The script's long message is lost for both subscriptions, and they can tell.
    CHECK(logged_times("on 'out.big' lost: the JSON is longer than 65536 bytes") == 1);
    for (const uint64_t id : {exact, prefix}) {
        char topic[BSX_LUA_BUS_MAX_TOPIC + 1]{}, json[64]{};
        size_t bytes = 0;
        uint64_t dropped = 0;
        CHECK(bus->poll(bus->context, id, topic, sizeof topic, json, sizeof json, &bytes, &dropped) == BSX_LUA_BUS_OK);
        CHECK(std::string_view(json) == "\"small\"" && dropped == 1);
    }

    // The log names 64 topics and counts the rest in one line. A topic that stays quiet makes room for another one.
    auto& losses = HostTestAccess::runtime(host).native_bus_losses;
    const auto named = losses.size();
    CHECK(named < 64);
    for (int i = 0; i < 80; ++i) CHECK(emit(("many." + std::to_string(i)).c_str(), "{bad") == BSX_LUA_BUS_INVALID);
    fake.frame(5);
    CHECK(losses.size() == 65 && logged_times("message(s) on 'many.") == static_cast<std::ptrdiff_t>(64 - named));
    CHECK(fake.logged("BSX.Lua.Bus/1: " + std::to_string(80 - (64 - named)) +
        " message(s) on 'other topics' lost: too many topics to name each"));
    for (int round = 0; round < 2; ++round) { // the first one still has the line for t.list to write
        for (auto& loss : losses) loss.logged -= std::chrono::seconds(11);
        fake.frame(6 + static_cast<uint64_t>(round));
    }
    CHECK(losses.empty() && logged_times("on 't.list' lost") == 2);
    CHECK(emit("many.new", "{bad") == BSX_LUA_BUS_INVALID);
    fake.frame(8);
    CHECK(fake.logged("BSX.Lua.Bus/1: 1 message(s) on 'many.new' lost: the text isn't valid JSON"));
}
void data_files_test(const fs::path& root) {
    // A player's own copy in data/ only counts towards the quota.
    script(root, "files", R"lua(
        assert(bsx.fs.write('b.txt', string.rep('b', 60)))
        assert(bsx.fs.read('b.txt') == string.rep('b', 60)) -- a read sees the write before it
        assert(bsx.fs.write('b.txt', 'second'))
        assert(bsx.fs.exists('b.txt'))
        assert(not pcall(bsx.fs.write, 'c.txt', string.rep('c', 200)))
        assert(not pcall(bsx.fs.write, 'folder', 'x'))
        bsx.log('files ok')
        bsx.on('frame', function(e)
            if e.frame == 2 then for i = 1, 40 do bsx.fs.write('n.txt', 'n' .. i) end end
            if e.frame == 3 then assert(bsx.fs.read('n.txt') == 'n40') bsx.log('last write wins') end
        end)
    )lua", R"({"name":"Files","version":"1","lua_api":7})");
    put(root / "files/data/presets (1).json", std::string(100, 'x'));
    fs::create_directories(root / "files/data/folder");
    Limits limits; limits.disk_bytes = 256; limits.callback_time = std::chrono::seconds(2);
    Fake fake;
    {
        Host host(fake.api, root, {}, limits); CHECK(host.start()); fake.frame(1); on(host);
        CHECK(fake.logged("files ok"));
        HostTestAccess::finish_writes(host);
        CHECK(file_text(root / "files/data/b.txt") == "second");
        fake.frame(2); fake.frame(3); on(host);
        CHECK(fake.logged("last write wins"));
        // A failure that shows up later names the file in the log and doesn't stop the script.
        fs::remove(root / "files/data/n.txt");
        fs::create_directories(root / "files/data/n.txt");
        HostTestAccess::write_file(host, "files", "n.txt", "late");
        HostTestAccess::finish_writes(host);
        fake.frame(4); on(host);
        CHECK(fake.logged("[files] bsx.fs.write('n.txt') failed: "));
        HostTestAccess::write_file(host, "files", "bye.txt", "queued at exit");
    }
    CHECK(file_text(root / "files/data/bye.txt") == "queued at exit"); // the host finishes queued writes

    // A crash in the middle of a write leaves a temporary file. It must not fill the script's space for good, and the
    // one of settings.ini must not take the player's approval away.
    const std::string gone = "4000000000", self = std::to_string(GetCurrentProcessId()); // no process has the first ID
    script(root, "left", "bsx.log('left ok')", R"({"name":"Left","version":"1","lua_api":7,"changes":true})");
    put(root / "left/lib/.bsx_tmp_1.lua", "return 1");
    Fake after;
    after.settings["Changes/left"] = 1;
    after.strings["Changes.SHA256/left"] = changes_fingerprint(Directory(root / "left").changes_snapshot());
    const auto approved = Directory(root / "left").changes_snapshot();
    const std::vector<std::string> removed{".bsx_settings_tmp_" + gone, "data/.bsx_tmp_" + gone, "data/a/b/.bsx_tmp_" + gone},
        kept{"data/.bsx_tmp_" + self, "data/.bsx_tmp_", "data/.bsx_tmp_" + gone + "0", "data/.bsx_tmp_12x",
             "data/x.bsx_tmp_" + gone, "data/.bsx_settings_tmp_" + gone, "data/presets (1)/.bsx_tmp_" + gone};
    for (const auto& name : removed) put(root / "left" / name, std::string(200, 'x'));
    for (const auto& name : kept) put(root / "left" / name, "x");
    CHECK(Directory(root / "left").changes_snapshot() != approved);
    fs::remove_all(root / "files");
    {
        Host host(after.api, root, {}, limits); CHECK(host.start()); after.frame(1); on(host);
        CHECK(after.logged("left ok") && HostTestAccess::runtime(host).scripts.front()->changes_allowed);
    }
    for (const auto& name : removed) CHECK(!fs::exists(root / "left" / name));
    for (const auto& name : kept) CHECK(fs::exists(root / "left" / name));
    CHECK(Directory(root / "left").changes_snapshot() == approved);
}
void approval_revoke_test(const fs::path& root) {
    const auto dir = root / "scripts", plugins = root / "plugins";
    const std::string changes = R"({"name":"Change","version":"1","lua_api":4,"changes":true})";
    fs::create_directories(plugins);
    script(dir, "change", "bsx.log('started')", changes);
    script(dir, "odd", "bsx.log('odd started')", changes);
    put(dir / "odd/read me (old).txt", "x");
    Fake fake;
    const auto plugin_dir = plugins.u8string();
    fake.api.plugin_dir_utf8 = plugin_dir.c_str();
    Host host(fake.api, dir); CHECK(host.start()); fake.frame(1);
    // The status names the file to rename; the script keeps running without its changes.
    CHECK(state_of(host, "odd").find("cannot be approved: rename or remove 'read me (old).txt'") != std::string::npos);
    auto* svc = host.approval_v3_service();
    CHECK(svc && svc->struct_size == sizeof *svc && svc->api_version == BSX_LUA_APPROVAL_V3_VERSION);
    bsx_lua_pending_approval_v2 pending[8]{}; std::string sha;
    const auto count = svc->list_pending(svc->context, pending, 8);
    for (std::size_t i = 0; i < count && i < 8; ++i) if (std::string(pending[i].folder) == "change") sha = pending[i].sha256;
    CHECK(sha.size() == 64 && svc->list_approved(svc->context, nullptr, 0) == 0);
    char error[256]{}; uint8_t restart = 0;
    const auto approve_as = [&](const std::string& hash) {
        return svc->approve(svc->context, "change", hash.c_str(), 0, &restart, error, sizeof error);
    };
    // Files that differ from what the player saw stay unapproved.
    CHECK(approve_as(std::string(64, '0')) == BSX_E_UNAVAILABLE && std::string(error).find("changed") != std::string::npos);
    // Settings that can't be read in full must not be replaced by a shorter file.
    const auto ini = plugins / "BSX.Lua.dll.ini";
    put(ini, "[Lua]\nServerCommands=1\n");
    HANDLE held = CreateFileW(ini.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    CHECK(approve_as(sha) == BSX_E_UNAVAILABLE);
    CloseHandle(held);
    CHECK(file_text(ini) == "[Lua]\nServerCommands=1\n");
    CHECK(approve_as(sha) == BSX_OK && !restart);
    for (uint64_t frame = 2; frame < 5; ++frame) fake.frame(frame);
    CHECK(state_of(host, "change") == "on");
    CHECK(file_text(ini).find("ServerCommands=1") != std::string::npos && file_text(ini).find(sha) != std::string::npos);
    bsx_lua_approved_script_v1 approved[4]{};
    CHECK(svc->list_approved(svc->context, approved, 4) == 1);
    CHECK(std::string(approved[0].folder) == "change" && approved[0].sha256 == sha);
    // Withdrawn at once, although BSX still holds the INI values it read at start.
    fake.settings["Changes/change"] = 1; fake.strings["Changes.SHA256/change"] = sha;
    CHECK(svc->revoke(svc->context, "change", error, sizeof error) == BSX_OK);
    for (uint64_t frame = 5; frame < 8; ++frame) fake.frame(frame);
    CHECK(state_of(host, "change").find("on (read-only") == 0);
    CHECK(svc->list_approved(svc->context, nullptr, 0) == 0);
    CHECK(file_text(ini).find(sha) == std::string::npos && file_text(ini).find("change=0") != std::string::npos);
    CHECK(svc->revoke(svc->context, "../change", error, sizeof error) == BSX_E_ARGS);
}
void load_recovery_test(const fs::path& root) {
    // A byte order mark from Notepad is not part of the file.
    CHECK(parse_manifest("\xEF\xBB\xBF{\"name\":\"Bom\",\"version\":\"1\"}").name == "Bom");
    // The hint about missing permissions reads calls, not comments or strings that look like them.
    const auto names = lua_call_names("-- game.world.set_time(1)\nlocal w = game . world\nw.set_time(2)\n--[[ game.a() ]] game.b()");
    CHECK(names.find("game.world.set_time(2)") != std::string::npos && names.find("set_time(1)") == std::string::npos);
    CHECK(names.find("game.a") == std::string::npos && names.find("game.b(") != std::string::npos);
    // Something in the way of the scripts folder is reported, and looked at again.
    const auto dir = root / "scripts";
    put(dir, "not a folder");
    Fake fake; Host host(fake.api, dir); CHECK(host.start()); fake.frame(1);
    CHECK(host.status().empty() && host.summary().find("no scripts loaded: cannot open BSX/scripts: ") == 0);
    CHECK(fs::remove(dir));
    script(dir, "late", "bsx.log('loaded late')");
    for (uint64_t frame = 2; frame < 300 && host.status().empty(); ++frame) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10)); fake.frame(frame);
    }
    on(host); CHECK(fake.logged("loaded late"));
}
void watcher_retry_test(const fs::path& root) {
    auto count_logs = [](const Fake& fake, std::string_view needle) {
        return std::count_if(fake.logs.begin(), fake.logs.end(), [&](const std::string& line) {
            return line.find(needle) != std::string::npos;
        });
    };
    // 1. Reparse-point ancestor with zero scripts: keep the security restriction,
    // log once, and never retry permanently failed watcher or discovery setup.
    {
        const auto target = root / "real_game";
        const auto link = root / "linked_game";
        fs::create_directories(target / "scripts");
        junction(link, target);
        struct Cleanup {
            fs::path path;
            ~Cleanup() { RemoveDirectoryW(path.c_str()); }
        } cleanup{link};
        Fake fake;
        Host host(fake.api, link / "scripts");
        CHECK(host.start());
        for (uint64_t f = 1; f <= 50; ++f) fake.frame(f);
        CHECK(!HostTestAccess::has_watcher(host));
        CHECK(HostTestAccess::watcher_permanent(host) && HostTestAccess::watcher_failures(host) == 1);
        CHECK(HostTestAccess::discover_permanent(host) && HostTestAccess::discover_failures(host) == 1);
        CHECK(count_logs(fake, "Hot reload watcher unavailable: reparse points are forbidden") == 1);
        CHECK(count_logs(fake, "no scripts loaded: cannot open BSX/scripts: reparse points are forbidden") == 1);
        // Even if the retry clock is rewound past any backoff deadline, permanent failures do not retry.
        HostTestAccess::set_watcher_next(host, Clock::now() - std::chrono::seconds(120));
        HostTestAccess::set_discover_next(host, Clock::now() - std::chrono::seconds(120));
        for (uint64_t f = 51; f <= 100; ++f) fake.frame(f);
        CHECK(!HostTestAccess::has_watcher(host));
        CHECK(HostTestAccess::watcher_failures(host) == 1 && HostTestAccess::discover_failures(host) == 1);
        CHECK(count_logs(fake, "Hot reload watcher unavailable: reparse points are forbidden") == 1);
        CHECK(count_logs(fake, "no scripts loaded: cannot open BSX/scripts: reparse points are forbidden") == 1);
    }
    // 1b. Broken junction directly at BSX/scripts also classifies as a permanent reparse failure.
    {
        const auto target = root / "gone_target";
        const auto broken = root / "broken_scripts";
        fs::create_directories(target);
        junction(broken, target);
        CHECK(fs::remove(target));
        struct Cleanup {
            fs::path path;
            ~Cleanup() { RemoveDirectoryW(path.c_str()); }
        } cleanup{broken};
        Fake fake;
        Host host(fake.api, broken);
        CHECK(host.start());
        for (uint64_t f = 1; f <= 10; ++f) fake.frame(f);
        CHECK(!HostTestAccess::has_watcher(host));
        CHECK(HostTestAccess::watcher_permanent(host) && HostTestAccess::watcher_failures(host) == 1);
        CHECK(HostTestAccess::discover_permanent(host) && HostTestAccess::discover_failures(host) == 1);
        CHECK(count_logs(fake, "Hot reload watcher unavailable: reparse points are forbidden") == 1);
    }
    // 2. Non-local drive roots classify as permanent PathError without touching the network.
    {
        bool caught_permanent = false;
        try { Directory unc(fs::path(L"\\\\server\\share\\scripts")); }
        catch (const PathError& e) {
            caught_permanent = e.permanent() && std::string(e.what()).find("local drive root") != std::string::npos;
        }
        CHECK(caught_permanent);
    }
    // 3. Transient watcher failure logs once, backs off exponentially (1, 2, 4, 8, 16, 32, 60, 60 s),
    // and recovers when the scripts directory becomes available.
    {
        const auto dir = root / "transient/scripts";
        put(dir, "not a folder");
        Fake fake;
        Host host(fake.api, dir);
        CHECK(host.start());
        const auto t0 = Clock::now();
        fake.frame(1);
        CHECK(!HostTestAccess::has_watcher(host));
        CHECK(!HostTestAccess::watcher_permanent(host) && HostTestAccess::watcher_failures(host) == 1);
        CHECK(count_logs(fake, "Hot reload watcher unavailable: not a directory") == 1);
        const auto first_delay = std::chrono::duration_cast<std::chrono::milliseconds>(
            HostTestAccess::watcher_next(host) - t0).count();
        CHECK(first_delay >= 500 && first_delay <= 2000);
        for (uint64_t f = 2; f <= 20; ++f) fake.frame(f);
        CHECK(HostTestAccess::watcher_failures(host) == 1);
        CHECK(count_logs(fake, "Hot reload watcher unavailable: not a directory") == 1);
        const unsigned expected_sec[] = {2, 4, 8, 16, 32, 60, 60};
        uint64_t frame = 21;
        for (std::size_t i = 0; i < std::size(expected_sec); ++i) {
            HostTestAccess::set_watcher_next(host, Clock::now() - std::chrono::milliseconds(1));
            const auto before = Clock::now();
            fake.frame(frame++);
            CHECK(HostTestAccess::watcher_failures(host) == i + 2);
            const auto delay_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                HostTestAccess::watcher_next(host) - before).count();
            const auto target_ms = static_cast<long long>(expected_sec[i]) * 1000;
            CHECK(delay_ms >= target_ms - 500 && delay_ms <= target_ms + 1000);
            CHECK(count_logs(fake, "Hot reload watcher unavailable: not a directory") == 1);
        }
        CHECK(fs::remove(dir));
        script(dir, "recovered", "bsx.log('watcher recovered ok')");
        HostTestAccess::set_watcher_next(host, Clock::now() - std::chrono::milliseconds(1));
        HostTestAccess::set_discover_next(host, Clock::now() - std::chrono::milliseconds(1));
        fake.frame(frame++);
        CHECK(HostTestAccess::has_watcher(host));
        on(host);
        CHECK(fake.logged("watcher recovered ok"));
    }
    // 4. Missing scripts folder throttles probes without logging warnings, then attaches once created.
    {
        const auto dir = root / "absent/scripts";
        Fake fake;
        Host host(fake.api, dir);
        CHECK(host.start());
        fake.frame(1);
        CHECK(!HostTestAccess::has_watcher(host) && !HostTestAccess::watcher_permanent(host));
        CHECK(HostTestAccess::watcher_failures(host) == 0);
        CHECK(HostTestAccess::watcher_next(host) > Clock::now());
        CHECK(count_logs(fake, "Hot reload watcher") == 0);
        script(dir, "added", "bsx.log('added script ok')");
        HostTestAccess::set_watcher_next(host, Clock::now() - std::chrono::milliseconds(1));
        fake.frame(2);
        CHECK(HostTestAccess::has_watcher(host));
        HostTestAccess::settle(host, "added");
        fake.frame(3);
        on(host);
        CHECK(fake.logged("added script ok"));
    }
}
void save_reload_test(const fs::path& root) {
    const std::string api3 = R"({"name":"Save","version":"1","lua_api":3})";
    script(root, "s", R"lua(
        local done = false
        bsx.on('frame', function()
            if done then return end
            local n = bsx.save.get('n')
            if bsx.save.set('n', (n or 0) + 1) then done = true; bsx.log('n was ' .. tostring(n)) end
        end)
    )lua", api3);
    Fake fake; FakeCoSave service; fake.services[BSX_COSAVE_SERVICE] = &service.api;
    Host host(fake.api, root); CHECK(host.start()); fake.frame(1); service.deliver(); fake.frame(2); on(host);
    CHECK(fake.logged("n was nil"));
    // Nothing is in the save slot yet: a reload must not take the value back.
    HostTestAccess::reload(host, "s"); fake.frame(3); service.deliver(); fake.frame(4); on(host);
    CHECK(fake.logged("n was 1"));
    // Another save slot was loaded: its data counts, not the kept values.
    service.snapshot(); const auto kept = service.stored;
    HostTestAccess::reload(host, "s"); service.stored.clear(); fake.frame(5); service.deliver(); fake.frame(6); on(host);
    CHECK(std::count_if(fake.logs.begin(), fake.logs.end(), [](const auto& l) { return l.find("n was nil") != std::string::npos; }) == 2);
    service.stored = kept; service.deliver(); fake.frame(7); on(host);
}
