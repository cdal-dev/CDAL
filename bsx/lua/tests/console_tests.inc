// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
void pause_reverts_all_game_state(const fs::path& root);
void hardening_and_diagnostics_test(const fs::path& root);
void console_test(const fs::path& root) {
    script(root, "other", "secret = 'other state'; bsx.on('frame', function() assert(x == nil) end)");
    Fake fake; Limits limits; limits.memory_bytes = 1024 * 1024; limits.callback_time = std::chrono::milliseconds(20);
    Host host(fake.api, root, {}, limits); CHECK(host.start());
    CHECK(fake.api.register_service(fake.api.self, "BSX.Lua.Console/1", host.console_service()) == BSX_OK);
    const auto* api = static_cast<const bsx_lua_console_service_v1*>(fake.api.get_service("BSX.Lua.Console/1"));
    CHECK(api && api->api_version == 1 && api->struct_size == sizeof(*api));
    auto submit = [&](const std::string& source) { return api->submit(api->context, source.data(), source.size()); };
    auto output = [&] { char text[32769]{}; api->output(api->context, text, sizeof text); return std::string(text); };
    CHECK(submit("assert(secret == nil); x = 40; bsx.log('hi'); return x + 2") == 1);
    CHECK(output().empty()); // submit never enters Lua on the caller
    fake.frame(); on(host);
    CHECK(fake.logged("[<console>] hi") && output().find("42") != std::string::npos);
    CHECK(submit(R"lua(
        assert(x == 40 and ffi == nil and io == nil and require == nil)
        assert(type(game.stats) == 'table' and type(game.stats.read) == 'function' and game.stats.add == nil)
        assert(type(game.item_name) == 'function' and type(game.item_info) == 'function')
        assert(type(game.stat_name) == 'function' and type(game.time) == 'function' and type(game.weather) == 'table')
        assert(type(game.items.find) == 'function' and type(game.stats.list) == 'function')
        assert(game.items.find('') == nil and game.stats.list() == nil)
        assert(game.weather.scale_precipitation == nil and game.weather.reset_precipitation == nil)
        assert(game.stats(1) == nil) -- callable table; the console declares no IDs
        assert(game.inventory.list() == nil and game.equipment_snapshot() == nil)
        assert(cdal.patch == nil and game.request == nil)
        for _, name in ipairs({'u8','u16','u32','u64','f32','ptr'}) do assert(mem['write_'..name] == nil) end
        bsx.log('console safe API checks passed')
    )lua") == 1);
    fake.frame(); on(host); CHECK(fake.logged("console safe API checks passed"));
    CHECK(submit("error('console error')") == 1); fake.frame();
    CHECK(output().find("console error") != std::string::npos);
    CHECK(submit("bsx.log('recovered')") == 1); fake.frame(); CHECK(fake.logged("recovered"));
    CHECK(submit("print(string.char(0)); print('after nul')") == 1); fake.frame();
    CHECK(output().find("after nul") != std::string::npos);
    CHECK(submit("bsx.on('frame', function() end)") == 1); fake.frame(); CHECK(output().find("subscriptions are disabled") != std::string::npos);
    CHECK(submit("bsx.fs.write('x','x')") == 1); fake.frame(); CHECK(output().find("filesystem is disabled") != std::string::npos);
    CHECK(submit(std::string(4097, 'x')) == 0 && submit(std::string("x\0y", 3)) == 0 && submit("") == 0);
    for (int i = 0; i < 8; ++i) CHECK(submit("return 1") == 1);
    CHECK(submit("return 2") == 0);
    for (int i = 0; i < 8; ++i) fake.frame();
    std::thread producer([&] { CHECK(submit("bsx.log('from worker')") == 1); }); producer.join();
    CHECK(!fake.logged("from worker")); fake.frame(); CHECK(fake.logged("from worker"));
    char truncated[2]{};
    CHECK(api->scripts(api->context, truncated, sizeof truncated) > 2 && truncated[1] == 0);
    CHECK(api->output(api->context, nullptr, 0) == output().size() + 1);
    CHECK(submit("while true do end") == 1); fake.frame();
    CHECK(output().find("time limit exceeded") != std::string::npos); on(host);
    CHECK(submit("bsx.log('must not run')") == 1); fake.frame(); CHECK(!fake.logged("must not run"));
    CHECK(output().find("restart BSX") != std::string::npos);
    // Native folder approval cannot leak into the console, with or without
    // typed changes approval. Verify the native script still gets its tier.
    for (int changes : {0, 1}) {
        const auto dir = root / (changes ? "approved-changes" : "approved-native");
        script(dir, "native", "assert(ffi == require('ffi')); bsx.log('native script approved')",
            R"({"name":"Native Test","version":"1","lua_api":3,"native":true})");
        Fake approved; approve_native(approved, dir, "native");
        approved.settings["Console/Changes"] = changes;
        // These are not supported console permissions, even with a valid
        // digest copied from a separately approved script.
        approved.settings["Native/<console>"] = 1;
        approved.strings["Native.SHA256/<console>"] = approved.strings["Native.SHA256/native"];
        approved.settings["Console/Native"] = 1;
        Host second(approved.api, dir, {}, limits); CHECK(second.start());
        auto* s = second.console_service();
        std::string probe = R"lua(
            assert(ffi == nil and require == nil and cdal.patch == nil)
            for _, name in ipairs({'u8','u16','u32','u64','f32','ptr'}) do assert(mem['write_'..name] == nil) end
            assert(type(game.stats) == 'table' and type(game.stats.read) == 'function')
            assert(game.request == nil)
        )lua";
        probe += changes ? "local ok, why = game.stats.add(0, 1); assert(ok == nil and why == 'stat request semantics and FRAME calling context are not verified');"
                         : "assert(game.stats.add == nil);";
        probe += "bsx.log('console native isolation passed')";
        CHECK(s->submit(s->context, probe.data(), probe.size()) == 1); approved.frame();
        CHECK(approved.logged("native script approved") && approved.logged("console native isolation passed"));
        char text[4096]{}; s->scripts(s->context, text, sizeof text);
        const std::string statuses(text);
        const auto begin = statuses.find("[native]"); CHECK(begin != std::string::npos);
        const auto row = statuses.substr(begin, statuses.find('\n', begin) - begin);
        CHECK(row.find("native: safety promises off") != std::string::npos);
        CHECK(row.find("read-only") == std::string::npos);
        if (!changes) CHECK(statuses.find("[<console>] Lua console: on (read-only)") != std::string::npos);
    }
    {
        Fake limited; Host second(limited.api, root / "limited", {}, limits); CHECK(second.start());
        auto* s = second.console_service();
        const std::string probe = "local t={}; for i=1,1000 do t[i]=string.rep('x',4096)..i end";
        CHECK(s->submit(s->context, probe.data(), probe.size()) == 1); limited.frame();
        char text[4096]{}; s->output(s->context, text, sizeof text);
        CHECK(std::strstr(text, "memory cap reached"));
    }
    // Pause, resume, reload-all and list commands via BSX.Lua.Console/1.
    {
        const auto dir = root / "ctrl";
        script(dir, "worker", R"lua(
            local n = 0
            bsx.on('frame', function() n = n + 1 end)
            local p = bsx.ui.panel('Worker')
            p:button('Ping', function() bsx.log('worker_btn') end)
            bsx.after(0, function() bsx.log('worker_timer') end)
            bsx.bus.provide('ctrl.count', function() return n end)
            bsx.log('worker_loaded')
        )lua", R"({"name":"Worker","version":"1","lua_api":4,"uses":["ui","bus"]})");
        script(dir, "z_observer", R"lua(
            bsx.on('frame', function()
                local ok, c = bsx.bus.call('ctrl.count')
                if ok then bsx.fs.write('count.txt', tostring(c)) end
            end)
        )lua", R"({"name":"Observer","version":"1","lua_api":4,"uses":["bus"]})");
        Fake fake2; Host second(fake2.api, dir, {}, limits); CHECK(second.start());
        auto* s = second.console_service();
        auto* ui2 = second.ui_v2_service();
        CHECK(ui2 && ui2->api_version == 2 && ui2->struct_size == sizeof(*ui2));
        auto wait_logged = [&](const char* needle, int max_frames = 8) {
            for (int i = 0; i < max_frames; ++i) {
                fake2.frame(1);
                if (fake2.logged(needle)) return true;
            }
            return false;
        };
        CHECK(wait_logged("worker_loaded") && wait_logged("worker_timer"));
        char out[8192]{};
        CHECK(s->submit(s->context, ":list", 5) == 1); fake2.frame(1);
        s->output(s->context, out, sizeof out);
        CHECK(std::strstr(out, "[worker] Worker: on") != nullptr);

        // Pause skips frame callbacks and UI action delivery without unloading.
        CHECK(s->submit(s->context, ":pause worker", 13) == 1); fake2.frame(1);
        char scripts_buf[4096]{}; s->scripts(s->context, scripts_buf, sizeof scripts_buf);
        CHECK(std::strstr(scripts_buf, "[worker] Worker: on [paused]") != nullptr);
        std::string count_paused;
        {
            HostTestAccess::finish_writes(second);
            std::ifstream in(dir / "z_observer" / "data" / "count.txt");
            std::getline(in, count_paused);
        }
        fake2.frame(1); fake2.frame(2);
        std::string count_after_pause;
        {
            HostTestAccess::finish_writes(second);
            std::ifstream in(dir / "z_observer" / "data" / "count.txt");
            std::getline(in, count_after_pause);
        }
        CHECK(!count_paused.empty() && count_paused == count_after_pause);
        std::array<bsx_lua_ui_panel_v2, BSX_LUA_UI_MAX_PANELS> panels{};
        CHECK(ui2->snapshot(ui2->context, panels.data(), panels.size()) == 1);
        CHECK(ui2->submit_action(ui2->context, panels[0].panel_id, panels[0].widgets[0].widget_id,
                                 BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 0);
        CHECK(s->submit(s->context, ":resume worker", 14) == 1); fake2.frame(1); fake2.frame(2);
        s->scripts(s->context, scripts_buf, sizeof scripts_buf);
        CHECK(std::strstr(scripts_buf, "[paused]") == nullptr);
        std::string count_resumed;
        {
            HostTestAccess::finish_writes(second);
            std::ifstream in(dir / "z_observer" / "data" / "count.txt");
            std::getline(in, count_resumed);
        }
        CHECK(std::stoi(count_resumed) > std::stoi(count_paused));
        CHECK(ui2->submit_action(ui2->context, panels[0].panel_id, panels[0].widgets[0].widget_id,
                                 BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        fake2.frame(1); CHECK(fake2.logged("worker_btn"));
        CHECK(s->submit(s->context, ":reload-all", 11) == 1); fake2.frame(1);
        s->output(s->context, out, sizeof out);
        CHECK(std::strstr(out, "reloaded all (2 scripts)") != nullptr);

        // :pause-all / :resume-all toggle active scripts in bulk.
        CHECK(s->submit(s->context, ":pause-all", 10) == 1); fake2.frame(1);
        s->scripts(s->context, scripts_buf, sizeof scripts_buf);
        CHECK(std::strstr(scripts_buf, "[worker] Worker: on [paused]") != nullptr);
        CHECK(std::strstr(scripts_buf, "[z_observer] Observer: on [paused]") != nullptr);
        CHECK(s->submit(s->context, ":resume-all", 11) == 1); fake2.frame(1);
        s->scripts(s->context, scripts_buf, sizeof scripts_buf);
        CHECK(std::strstr(scripts_buf, "[paused]") == nullptr);

        auto full_out = [&]() -> std::string {
            const size_t need = s->output(s->context, nullptr, 0);
            std::string buf(need, '\0');
            if (need) s->output(s->context, buf.data(), buf.size());
            if (!buf.empty() && buf.back() == '\0') buf.pop_back();
            return buf;
        };

        const char* tbl_simple = "print('TBL1', {a = 1, b = 'hi'})";
        CHECK(s->submit(s->context, tbl_simple, static_cast<int>(std::strlen(tbl_simple))) == 1);
        fake2.frame(1);
        std::string all = full_out();
        CHECK(all.find("TBL1\t") != std::string::npos);
        CHECK(all.find("a = 1") != std::string::npos);
        CHECK(all.find("b = \"hi\"") != std::string::npos);

        const char* tbl_deep = "print('DEEP', {{{ {x = 1} }}})";
        CHECK(s->submit(s->context, tbl_deep, static_cast<int>(std::strlen(tbl_deep))) == 1);
        fake2.frame(1);
        all = full_out();
        const size_t deep_pos = all.find("DEEP\t");
        CHECK(deep_pos != std::string::npos);
        if (deep_pos != std::string::npos) CHECK(all.find("{...}", deep_pos) != std::string::npos);

        const char* tbl_over = "local o = {}; for i = 1, 20 do o[i] = i end; print('OVER', o)";
        CHECK(s->submit(s->context, tbl_over, static_cast<int>(std::strlen(tbl_over))) == 1);
        fake2.frame(1);
        all = full_out();
        const size_t over_pos = all.find("OVER\t");
        CHECK(over_pos != std::string::npos);
        if (over_pos != std::string::npos) CHECK(all.find(", ...", over_pos) != std::string::npos);

        const char* tbl_cycle = "local c = {x = 1}; c.self = c; print('CYC', c)";
        CHECK(s->submit(s->context, tbl_cycle, static_cast<int>(std::strlen(tbl_cycle))) == 1);
        fake2.frame(1);
        all = full_out();
        const size_t cyc_pos = all.find("CYC\t");
        CHECK(cyc_pos != std::string::npos);
        if (cyc_pos != std::string::npos) CHECK(all.find("<cycle>", cyc_pos) != std::string::npos);

        const char* tbl_long = "local big = {}; for i = 1, 16 do big['k_' .. i] = string.rep('A', 60) end; print('LONG', big)";
        CHECK(s->submit(s->context, tbl_long, static_cast<int>(std::strlen(tbl_long))) == 1);
        fake2.frame(1);
        all = full_out();
        const size_t long_pos = all.find("LONG\t");
        CHECK(long_pos != std::string::npos);
        if (long_pos != std::string::npos) {
            const size_t val_start = long_pos + 5;
            const size_t nl = all.find('\n', val_start);
            const size_t val_len = (nl == std::string::npos ? all.size() : nl) - val_start;
            CHECK(val_len <= 525);
        }
    }
    pause_reverts_all_game_state(root);
    hardening_and_diagnostics_test(root);
}

void dev_bridge_test(const fs::path& root) {
    // Isolate from any live game session using the production pipe on the same machine.
    const std::wstring pipe_name =
        L"\\\\.\\pipe\\BSX.Lua.DevBridge.test." + std::to_wstring(::GetCurrentProcessId());
    const wchar_t* kPipe = pipe_name.c_str();
    // Off when DevMode=0 (default).
    {
        Fake off_fake; Limits off_limits; off_limits.memory_bytes = 1024 * 1024;
        off_limits.dev_bridge_pipe = pipe_name;
        Host off_host(off_fake.api, root / "off", {}, off_limits);
        CHECK(off_host.start());
        off_fake.frame();
        const HANDLE h = ::CreateFileW(kPipe, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(h == INVALID_HANDLE_VALUE && ::GetLastError() == ERROR_FILE_NOT_FOUND);
    }

    const auto dir = root / "on";
    script(dir, "alpha", "bsx.log('alpha_v1')", R"({"name":"Alpha","version":"1","lua_api":3})");
    Fake fake; Limits limits; limits.memory_bytes = 1024 * 1024;
    limits.callback_time = std::chrono::milliseconds(50);
    limits.hot_reload = false;
    limits.dev_mode = true;
    limits.dev_bridge_pipe = pipe_name;
    {
        Host host(fake.api, dir, {}, limits);
        CHECK(host.start());
        fake.frame();
        CHECK(fake.logged("alpha_v1"));

        auto roundtrip = [&](const std::string& req_json) -> std::string {
            std::atomic<bool> done{false};
            std::string resp;
            std::string err;
            std::thread client([&] {
                HANDLE h = INVALID_HANDLE_VALUE;
                for (int attempt = 0; attempt < 50; ++attempt) {
                    h = ::CreateFileW(kPipe, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
                    if (h != INVALID_HANDLE_VALUE) break;
                    const DWORD e = ::GetLastError();
                    if (e == ERROR_PIPE_BUSY) ::WaitNamedPipeW(kPipe, 50);
                    else std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                if (h == INVALID_HANDLE_VALUE) {
                    err = "cannot open pipe: " + std::to_string(::GetLastError());
                    done.store(true, std::memory_order_release);
                    return;
                }
                const std::string wire = req_json + "\n";
                DWORD wrote = 0;
                if (!::WriteFile(h, wire.data(), static_cast<DWORD>(wire.size()), &wrote, nullptr) ||
                    wrote != wire.size()) {
                    err = "write failed";
                    ::CloseHandle(h);
                    done.store(true, std::memory_order_release);
                    return;
                }
                char buf[512];
                DWORD got = 0;
                while (::ReadFile(h, buf, sizeof buf, &got, nullptr) && got > 0) {
                    resp.append(buf, got);
                    if (resp.find('\n') != std::string::npos) break;
                }
                ::CloseHandle(h);
                done.store(true, std::memory_order_release);
            });
            for (int tick = 0; tick < 200 && !done.load(std::memory_order_acquire); ++tick) {
                fake.frame();
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            client.join();
            CHECK(done.load());
            if (!err.empty()) throw std::runtime_error(err);
            return resp;
        };

        const std::string ping = roundtrip(R"({"op":"ping"})");
        CHECK(ping.find("\"ok\":true") != std::string::npos);
        CHECK(ping.find("\"dev_mode\":true") != std::string::npos);

        const std::string st = roundtrip(R"({"op":"status"})");
        CHECK(st.find("\"ok\":true") != std::string::npos);
        CHECK(st.find("\"folder\":\"alpha\"") != std::string::npos);

        const std::string ev1 = roundtrip(R"({"op":"eval","code":"=40 + 2"})");
        CHECK(ev1.find("\"ok\":true") != std::string::npos);
        CHECK(ev1.find("42") != std::string::npos);

        const std::string ev_err = roundtrip(R"json({"op":"eval","code":"error('bridge_boom')"})json");
        CHECK(ev_err.find("\"ok\":false") != std::string::npos);
        CHECK(ev_err.find("bridge_boom") != std::string::npos);

        {
            std::ofstream f(dir / "alpha" / "main.lua", std::ios::binary | std::ios::trunc);
            f << "bsx.log('alpha_v2')";
        }
        const std::string rel = roundtrip(R"({"op":"reload","folder":"alpha"})");
        CHECK(rel.find("\"ok\":true") != std::string::npos);
        CHECK(rel.find("\"reloaded\":1") != std::string::npos);
        CHECK(fake.logged("alpha_v2"));
    }

    // Wave 10: DevBridge inspect, item_search, tweaks_preview/revert, hooks_override, approve_script.
    {
        const auto w10_dir = root / "w10_ops";
        script(w10_dir, "hook_mod", "bsx.on('world_ready', function() assert(game.hooks.add('on_move_speed', { mult = 1.5, priority = 0 })) end)",
               R"({"name":"HookMod","version":"1","lua_api":5,"changes":true,"uses":["server_commands"]})");
        script(w10_dir, "pending_mod", "bsx.log('W10_PENDING_APPROVED')",
               R"({"name":"PendingMod","version":"1","lua_api":5,"changes":true,"uses":["server_commands"]})");

        ServerCommandsFixture fix;
        auto reqs = fix.requirements();
        reqs.read_player_state = [](void*, PlayerStateSnapshot& out, std::string&) -> bool {
            out.has_in_battle = true; out.in_battle = true;
            out.has_weight_level = true; out.weight_level = 1;
            return true;
        };
        reqs.search_items = [](void*, std::string_view q, std::size_t, std::vector<ItemSearchHit>& out, std::string&) -> bool {
            if (q == "potion" || q.empty()) {
                out.push_back({1980, 1980, "Potion_HP_L", "Large HP Potion", 99, 0, false, true, 5000});
            }
            return true;
        };
        reqs.search_table = [](void*, DataTableKind kind, std::string_view q, std::size_t, uint32_t,
                               std::vector<TableRowHit>& out, uint32_t& next_cursor, std::string&) -> bool {
            next_cursor = 0;
            if (kind == DataTableKind::Stores && (q.empty() || q == "merchant")) {
                TableRowHit h; h.row = 3; h.key = 30; h.internal_name = "Store_Merchant";
                h.has_sell_percents = true; h.sell_percents = 150; h.has_is_blocked = true; h.is_blocked = false;
                out.push_back(h);
            } else if (kind == DataTableKind::Buffs) {
                TableRowHit h; h.row = 7; h.key = 70; h.internal_name = "Buff_Fury";
                h.has_min_level = true; h.min_level = 1; h.has_max_level = true; h.max_level = 5;
                out.push_back(h);
            }
            return true;
        };
        Fake f2;
        f2.settings["DevMode"] = 1;
        f2.settings["ServerCommands"] = 1;
        f2.settings["SnapshotProvider"] = 1;
        approve(f2, w10_dir, "hook_mod");
        auto w10_limits = configured_limits(f2.api);
        w10_limits.dev_bridge_pipe = pipe_name;
        Host h2(f2.api, w10_dir, reqs, w10_limits);
        CHECK(h2.start());
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        f2.frame(1);
        f2.send(BSX_EVENT_WORLD_READY, &wr);
        f2.frame(1);
        CHECK(std::abs(fix.move_speed - 1.5f) < 0.01f);

        auto rt2 = [&](const std::string& req_json) -> std::string {
            std::atomic<bool> done{false};
            std::string resp, err;
            std::thread client([&] {
                HANDLE hp = INVALID_HANDLE_VALUE;
                for (int attempt = 0; attempt < 50; ++attempt) {
                    hp = ::CreateFileW(kPipe, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
                    if (hp != INVALID_HANDLE_VALUE) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                if (hp == INVALID_HANDLE_VALUE) { err = "pipe open failed"; done = true; return; }
                const std::string wire = req_json + "\n";
                DWORD w = 0;
                ::WriteFile(hp, wire.data(), static_cast<DWORD>(wire.size()), &w, nullptr);
                char buf[2048];
                DWORD got = 0;
                while (::ReadFile(hp, buf, sizeof buf, &got, nullptr) && got > 0) {
                    resp.append(buf, got);
                    if (resp.find('\n') != std::string::npos) break;
                }
                ::CloseHandle(hp);
                done = true;
            });
            for (int tick = 0; tick < 200 && !done; ++tick) {
                f2.frame();
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            client.join();
            CHECK(done && err.empty());
            return resp;
        };

        const auto insp = rt2(R"({"op":"inspect"})");
        CHECK(insp.find("\"ok\":true") != std::string::npos);
        CHECK(insp.find("\"in_battle\":true") != std::string::npos);
        CHECK(insp.find("\"fov\":70") != std::string::npos);

        const auto items = rt2(R"({"op":"item_search","query":"potion","limit":10})");
        CHECK(items.find("\"ok\":true") != std::string::npos);
        CHECK(items.find("Potion_HP_L") != std::string::npos);
        CHECK(items.find("\"cooldown_ms\":5000") != std::string::npos);

        const auto tbl_stores = rt2(R"({"op":"table_search","table":"stores","query":"merchant","limit":10})");
        CHECK(tbl_stores.find("\"ok\":true") != std::string::npos);
        CHECK(tbl_stores.find("\"Store_Merchant\"") != std::string::npos);
        CHECK(tbl_stores.find("\"sell_percents\":150") != std::string::npos);

        const auto tbl_items = rt2(R"({"op":"table_search","table":"items","query":"potion","limit":5})");
        CHECK(tbl_items.find("\"table\":\"items\"") != std::string::npos);
        CHECK(tbl_items.find("\"cooldown_ms\":5000") != std::string::npos);

        const auto prev = rt2(R"json({"op":"tweaks_preview","tweaks_json":"{\"schema_version\":2,\"gameplay\":{\"damage_dealt\":2.5}}"})json");
        CHECK(prev.find("\"ok\":true") != std::string::npos);
        CHECK(std::abs(fix.damage_dealt - 2.5f) < 0.01f);

        const auto rev = rt2(R"({"op":"tweaks_revert"})");
        CHECK(rev.find("\"reverted\":true") != std::string::npos);
        CHECK(std::abs(fix.damage_dealt - 1.0f) < 0.01f);

        const auto ov = rt2(R"({"op":"hooks_override","channel":"on_move_speed","script_id":"hook_mod","has_muted":true,"muted":true})");
        CHECK(ov.find("\"ok\":true") != std::string::npos);
        CHECK(std::abs(fix.move_speed - 1.0f) < 0.01f);

        const auto clr = rt2(R"({"op":"hooks_override","clear":true})");
        CHECK(clr.find("\"ok\":true") != std::string::npos);
        CHECK(std::abs(fix.move_speed - 1.5f) < 0.01f);

        const auto app = rt2(R"({"op":"approve_script","folder":"pending_mod","caps_mask":0})");
        CHECK(app.find("\"ok\":true") != std::string::npos);
        f2.frame(2);
        f2.frame(3);
        CHECK(f2.logged("W10_PENDING_APPROVED"));

        // Wave 14: Event Spy ring buffer, incremental since_seq, filter, and 200-entry bound.
        const auto spy1 = rt2(R"({"op":"event_spy","since_seq":0,"limit":50})");
        CHECK(spy1.find("\"ok\":true") != std::string::npos);
        CHECK(spy1.find("\"world_ready\"") != std::string::npos);
        CHECK(spy1.find("\"frame\"") == std::string::npos);

        bsx_battle_state_event bs{sizeof bs, nullptr, 1};
        f2.send(BSX_EVENT_BATTLE_STATE, &bs);
        f2.frame(4);
        const auto spy2 = rt2(R"({"op":"event_spy","since_seq":1,"filter":"battle"})");
        CHECK(spy2.find("\"battle_state\"") != std::string::npos);
        CHECK(spy2.find("\"world_ready\"") == std::string::npos);
        CHECK(spy2.find("in_battle=true") != std::string::npos);

        // Push >200 events and confirm ring cap is enforced.
        for (int ei = 0; ei < 230; ++ei) {
            bsx_equipment_applied_event eq{sizeof eq, 0, 1, nullptr, nullptr, 1, uint16_t(ei), 0, 0, 1, 0};
            f2.send(BSX_EVENT_EQUIP_APPLIED, &eq);
        }
        const auto spy3 = rt2(R"({"op":"event_spy","since_seq":0,"limit":200,"filter":"equip_applied"})");
        CHECK(spy3.find("\"equip_applied\"") != std::string::npos);
        CHECK(spy3.find("row=229 ") != std::string::npos);
        CHECK(spy3.find("row=0 ") == std::string::npos);
    }

    // UI introspection (ui_dump.hpp + DevBridge ui_panels) and BSX.UiSkin/1 forwarding.
    {
        // Verify all 44 BSX_LUA_UI_* kinds 0..43 map to exact kind_name strings.
        const char* expected_kinds[44]{
            "text", "separator", "button", "checkbox", "slider",
            "same_line", "progress", "combo", "input_text", "section",
            "end_section", "hud_config", "hotkey", "color", "begin_tab_bar",
            "tab", "end_tab", "end_tab_bar", "tooltip", "tree",
            "end_tree", "drag_float", "multiline", "begin_table", "table_row",
            "table_cell", "end_table", "colored_text", "begin_child", "end_child",
            "listbox", "set_next_width", "push_style_color", "pop_style_color", "text_wrapped",
            "separator_text", "spacing", "indent", "unindent", "begin_disabled",
            "end_disabled", "begin_form", "form_row", "end_form"
        };
        for (uint32_t k = 0; k < 44u; ++k) {
            CHECK(std::string_view(ui_dump_kind_name(k)) == expected_kinds[k]);
        }
        CHECK(std::string_view(ui_dump_kind_name(999u)) == "unknown");
        CHECK(ui_dump_strip_label_id("Reset All##btn_1") == "Reset All");
        CHECK(ui_dump_strip_label_id("Plain") == "Plain");
        CHECK(ui_dump_strip_label_id("##hidden") == "");
        CHECK(ui_dump_panels_json(nullptr, "", "offline") == R"({"ok":true,"source":"offline","panels":[]})");

        const auto ui_dir = root / "ui_introspect";
        script(ui_dir, "ui_mod", R"lua(
            local p = bsx.ui.hud("Main \"Menu\"", {
                alpha = 0.75,
                x = 40,
                y = 80,
                width = 360,
                height = 420,
                resizable = true,
                title_bar = false,
                solo = true,
                hide_when_closed = true
            })
            p:set_theme({
                accent = "#F04B60FF",
                window_bg = "#0D1015F0",
                checkmark = "#D7263DFF"
            })
            p:begin_tab_bar("tabs")
            p:tab("General##t1")
            p:button("Reset##a", function() end)
            p:button("Reset##b", function() end)
            p:button("Reset", function() end)
            p:slider("FOV", 50.0, 120.0, 75.0, function() end)
            local long_combo = {}
            for i = 1, 20 do
                long_combo[i] = string.format("Overflow_Option_%02d_LongLabelText", i)
            end
            p:combo("Preset", long_combo, 2, function() end)
            p:listbox("Poses", {
                { label = "Idle Pose", category = "Combat" },
                "Simple Entry"
            }, { selected = 1, height = 120, searchable = true }, function() end)
            local long_text = string.rep("WrappedInfo_", 14) .. "TAIL_MARKER"
            p:text_wrapped(long_text)
            p:end_tab()
            p:end_tab_bar()
            bsx.log("UI_MOD_READY")
        )lua", R"({"name":"UiMod","version":"1","lua_api":9,"uses":["ui"]})");
        script(ui_dir, "other_mod", R"lua(
            local p = bsx.ui.panel("Other Panel")
            p:button("Ping", function() end)
            bsx.log("OTHER_MOD_READY")
        )lua", R"({"name":"OtherMod","version":"1","lua_api":6,"uses":["ui"]})");

        Fake f3;
        f3.settings["DevMode"] = 1;
        f3.settings["HotReload"] = 0;
        auto l3 = configured_limits(f3.api);
        l3.dev_bridge_pipe = pipe_name;
        Host h3(f3.api, ui_dir, {}, l3);
        CHECK(h3.start());
        f3.frame(1);
        CHECK(f3.logged("UI_MOD_READY") && f3.logged("OTHER_MOD_READY"));

        // Direct bounded-size dump check.
        const std::string tiny_dump = ui_dump_panels_json(h3.ui_v6_service(), "", "offline", 320u);
        CHECK(tiny_dump.size() <= 320u);
        CHECK(tiny_dump.find("\"truncated\":true}") != std::string::npos);

        auto rt3 = [&](const std::string& req_json) -> std::string {
            std::atomic<bool> done{false};
            std::string resp, err;
            std::thread client([&] {
                HANDLE hp = INVALID_HANDLE_VALUE;
                for (int attempt = 0; attempt < 50; ++attempt) {
                    hp = ::CreateFileW(kPipe, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
                    if (hp != INVALID_HANDLE_VALUE) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                if (hp == INVALID_HANDLE_VALUE) { err = "pipe open failed"; done = true; return; }
                const std::string wire = req_json + "\n";
                DWORD w = 0;
                ::WriteFile(hp, wire.data(), static_cast<DWORD>(wire.size()), &w, nullptr);
                char buf[4096];
                DWORD got = 0;
                while (::ReadFile(hp, buf, sizeof buf, &got, nullptr) && got > 0) {
                    resp.append(buf, got);
                    if (resp.find('\n') != std::string::npos) break;
                }
                ::CloseHandle(hp);
                done = true;
            });
            for (int tick = 0; tick < 200 && !done; ++tick) {
                f3.frame();
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            client.join();
            CHECK(done && err.empty());
            return resp;
        };

        // Live ui_panels dump (unfiltered + owner filtered).
        const auto all_panels = rt3(R"({"op":"ui_panels"})");
        CHECK(all_panels.find("\"ok\":true") != std::string::npos);
        CHECK(all_panels.find("\"source\":\"live\"") != std::string::npos);
        CHECK(all_panels.find("\"owner\":\"ui_mod\"") != std::string::npos);
        CHECK(all_panels.find("\"owner\":\"other_mod\"") != std::string::npos);
        CHECK(all_panels.find("\"title\":\"Main \\\"Menu\\\"\"") != std::string::npos);
        CHECK(all_panels.find("\"kind_name\":\"hud_config\"") == std::string::npos);
        CHECK(all_panels.find("\"is_hud\":true") != std::string::npos);
        CHECK(all_panels.find("\"hud_solo\":true") != std::string::npos);
        CHECK(all_panels.find("\"hud_hide_when_closed\":true") != std::string::npos);
        CHECK(all_panels.find("\"hud_w\":360") != std::string::npos);
        CHECK(all_panels.find("\"hud_h\":420") != std::string::npos);
        CHECK(all_panels.find("\"accent\":\"#F04B60FF\"") != std::string::npos);
        CHECK(all_panels.find("\"window_bg\":\"#0D1015F0\"") != std::string::npos);
        CHECK(all_panels.find("\"check_mark\":\"#D7263DFF\"") != std::string::npos);
        CHECK(all_panels.find("\"key\":\"tab:General\"") != std::string::npos);
        CHECK(all_panels.find("\"key\":\"button:Reset\"") != std::string::npos);
        CHECK(all_panels.find("\"key\":\"button:Reset#2\"") != std::string::npos);
        CHECK(all_panels.find("\"key\":\"button:Reset#3\"") != std::string::npos);
        CHECK(all_panels.find("Overflow_Option_20_LongLabelText") != std::string::npos);
        CHECK(all_panels.find("Combat\\u001fIdle Pose") != std::string::npos);
        CHECK(all_panels.find("TAIL_MARKER") != std::string::npos);

        const auto one_panel = rt3(R"({"op":"ui_panels","owner":"ui_mod"})");
        CHECK(one_panel.find("\"owner\":\"ui_mod\"") != std::string::npos);
        CHECK(one_panel.find("\"owner\":\"other_mod\"") == std::string::npos);

        const auto none_panel = rt3(R"({"op":"ui_panels","owner":"missing_owner"})");
        CHECK(none_panel.find("\"panels\":[]") != std::string::npos);

        // BSX.UiSkin/1 absent -> clean unavailable errors on all 4 ops.
        const std::string unavail = "BSX.UiSkin/1 unavailable (enable BSX.Overlay)";
        const auto u_list = rt3(R"({"op":"ui_skin_list"})");
        const auto u_get = rt3(R"({"op":"ui_skin_get","owner":"ui_mod"})");
        const auto u_clr = rt3(R"({"op":"ui_skin_clear","owner":"ui_mod"})");
        const auto u_push = rt3(R"json({"op":"ui_skin_push","owner":"ui_mod","skin_json":"{\"schema\":\"bsx.skin/1\"}"})json");
        CHECK(u_list.find(unavail) != std::string::npos);
        CHECK(u_get.find(unavail) != std::string::npos);
        CHECK(u_clr.find(unavail) != std::string::npos);
        CHECK(u_push.find(unavail) != std::string::npos);

        // Register mock BSX.UiSkin/1 service and exercise all 4 skin forwarding ops.
        struct FakeUiSkin {
            std::map<std::string, std::string> skins;
            int last_persist = -1;
            int last_delete = -1;
            bsx_ui_skin_service_v1 svc{};
            FakeUiSkin() {
                svc.struct_size = sizeof(bsx_ui_skin_service_v1);
                svc.api_version = BSX_UI_SKIN_V1_VERSION;
                svc.context = this;
                svc.set_skin_json = [](void* ctx, const char* owner, const char* json_utf8, size_t json_len,
                                       int persist, char* err_out, size_t err_cap) -> int {
                    auto& self = *static_cast<FakeUiSkin*>(ctx);
                    if (!owner || !*owner || !json_utf8) {
                        if (err_out && err_cap) std::snprintf(err_out, err_cap, "bad args");
                        return 0;
                    }
                    const size_t n = json_len ? json_len : std::strlen(json_utf8);
                    std::string body(json_utf8, n);
                    if (body.find("bsx.skin/1") == std::string::npos) {
                        if (err_out && err_cap) std::snprintf(err_out, err_cap, "expected schema bsx.skin/1");
                        return 0;
                    }
                    self.last_persist = persist;
                    self.skins[owner] = std::move(body);
                    return 1;
                };
                svc.clear_skin = [](void* ctx, const char* owner, int delete_file) -> int {
                    auto& self = *static_cast<FakeUiSkin*>(ctx);
                    if (!owner || !*owner) return 0;
                    self.last_delete = delete_file;
                    self.skins.erase(owner);
                    return 1;
                };
                svc.get_skin_json = [](void* ctx, const char* owner, char* out_utf8, size_t out_cap,
                                       size_t* out_len) -> int {
                    auto& self = *static_cast<FakeUiSkin*>(ctx);
                    if (!owner) return 0;
                    const auto it = self.skins.find(owner);
                    if (it == self.skins.end()) {
                        if (out_len) *out_len = 0;
                        return 0;
                    }
                    const size_t n = it->second.size();
                    if (out_len) *out_len = n;
                    if (!out_utf8 && out_cap == 0) return 1;
                    if (!out_utf8 || out_cap <= n) return 0;
                    std::memcpy(out_utf8, it->second.data(), n);
                    out_utf8[n] = '\0';
                    return 1;
                };
                svc.list_skins_json = [](void* ctx, char* out_utf8, size_t out_cap, size_t* out_len) -> int {
                    auto& self = *static_cast<FakeUiSkin*>(ctx);
                    std::string arr = "[";
                    bool first = true;
                    for (const auto& kv : self.skins) {
                        if (!first) arr += ',';
                        first = false;
                        arr += "{\"owner\":\"" + kv.first + "\",\"enabled\":true,\"mode\":\"inherit\"}";
                    }
                    arr += ']';
                    if (out_len) *out_len = arr.size();
                    if (!out_utf8 && out_cap == 0) return 1;
                    if (!out_utf8 || out_cap <= arr.size()) return 0;
                    std::memcpy(out_utf8, arr.data(), arr.size());
                    out_utf8[arr.size()] = '\0';
                    return 1;
                };
            }
        } fake_skin;
        f3.services[BSX_UI_SKIN_SERVICE_NAME] = &fake_skin.svc;

        const auto list0 = rt3(R"({"op":"ui_skin_list"})");
        CHECK(list0.find("\"ok\":true") != std::string::npos);
        CHECK(list0.find("\"skins\":[]") != std::string::npos);

        const auto get0 = rt3(R"({"op":"ui_skin_get","owner":"ui_mod"})");
        CHECK(get0.find("\"ok\":true") != std::string::npos);
        CHECK(get0.find("\"found\":false") != std::string::npos);
        CHECK(get0.find("\"skin\":null") != std::string::npos);

        const auto push1 = rt3(R"json({"op":"ui_skin_push","owner":"ui_mod","skin_json":"{\"schema\":\"bsx.skin/1\",\"owner\":\"ui_mod\",\"enabled\":true}"})json");
        CHECK(push1.find("\"ok\":true") != std::string::npos);
        CHECK(push1.find("\"persisted\":true") != std::string::npos);
        CHECK(fake_skin.last_persist == 1);

        const auto get1 = rt3(R"({"op":"ui_skin_get","owner":"ui_mod"})");
        CHECK(get1.find("\"ok\":true") != std::string::npos);
        CHECK(get1.find("\"found\":true") != std::string::npos);
        CHECK(get1.find("\"schema\":\"bsx.skin/1\"") != std::string::npos);

        // Push using "json" key (inline JSON object) + persist=false.
        const auto push2 = rt3(R"json({"op":"ui_skin_push","owner":"ui_mod","json":{"schema":"bsx.skin/1","owner":"ui_mod","enabled":false},"persist":false})json");
        CHECK(push2.find("\"ok\":true") != std::string::npos);
        CHECK(push2.find("\"persisted\":false") != std::string::npos);
        CHECK(fake_skin.last_persist == 0);

        const auto list1 = rt3(R"({"op":"ui_skin_list"})");
        CHECK(list1.find("\"ok\":true") != std::string::npos);
        CHECK(list1.find("\"owner\":\"ui_mod\"") != std::string::npos);

        // Reject service validation error and traversal owner.
        const auto bad_schema = rt3(R"json({"op":"ui_skin_push","owner":"ui_mod","json":"{\"bad\":true}"})json");
        CHECK(bad_schema.find("\"ok\":false") != std::string::npos);
        CHECK(bad_schema.find("bsx.skin/1") != std::string::npos);
        const auto bad_owner_push = rt3(R"json({"op":"ui_skin_push","owner":"../evil","json":"{\"schema\":\"bsx.skin/1\"}"})json");
        const auto bad_owner_get = rt3(R"({"op":"ui_skin_get","owner":"../evil"})");
        const auto bad_owner_clr = rt3(R"({"op":"ui_skin_clear","owner":"../evil"})");
        CHECK(bad_owner_push.find("\"ok\":false") != std::string::npos);
        CHECK(bad_owner_get.find("\"ok\":false") != std::string::npos);
        CHECK(bad_owner_clr.find("\"ok\":false") != std::string::npos);

        // Clear with delete_file=false, then re-push and clear with default delete_file=true.
        const auto clr1 = rt3(R"({"op":"ui_skin_clear","owner":"ui_mod","delete_file":false})");
        CHECK(clr1.find("\"ok\":true") != std::string::npos);
        CHECK(clr1.find("\"deleted\":false") != std::string::npos);
        CHECK(fake_skin.last_delete == 0);
        const auto get_after_clr = rt3(R"({"op":"ui_skin_get","owner":"ui_mod"})");
        CHECK(get_after_clr.find("\"found\":false") != std::string::npos);

        const auto push3 = rt3(R"json({"op":"ui_skin_push","owner":"ui_mod","json":"{\"schema\":\"bsx.skin/1\",\"owner\":\"ui_mod\"}"})json");
        CHECK(push3.find("\"ok\":true") != std::string::npos);
        const auto clr2 = rt3(R"({"op":"ui_skin_clear","owner":"ui_mod"})");
        CHECK(clr2.find("\"ok\":true") != std::string::npos);
        CHECK(clr2.find("\"deleted\":true") != std::string::npos);
        CHECK(fake_skin.last_delete == 1);

#ifdef BSX_TEST_OVERLAY_SKINS
        // Use the exact string-valued skin_json shape sent by Companion. A
        // successful transport reply alone cannot prove the overlay applied it.
        bsx::overlay::UiSkinStore skins;
        const auto dir = root / "ui_skins";
        skins.set_skins_dir(dir);
        f3.services[BSX_UI_SKIN_SERVICE_NAME] = skins.service();
        const auto live = rt3(R"json({"op":"ui_skin_push","owner":"ui_mod","skin_json":"{\"schema\":\"bsx.skin/1\",\"owner\":\"ui_mod\",\"window\":{\"mode\":\"solo\",\"section_min_width\":365}}","persist":true})json");
        CHECK(live.find("\"persisted\":true") != std::string::npos);
        const auto loaded = rt3(R"({"op":"ui_skin_get","owner":"ui_mod"})");
        CHECK(loaded.find("\"found\":true") != std::string::npos);
        CHECK(loaded.find("\"section_min_width\":365") != std::string::npos);
        const auto revision = skins.revision();
        const auto rejected = rt3(R"json({"op":"ui_skin_push","owner":"ui_mod","skin_json":"{\"schema\":\"bsx.skin/1\",\"owner\":\"other_mod\"}","persist":true})json");
        CHECK(rejected.find("\"ok\":false") != std::string::npos);
        CHECK(skins.revision() == revision);
        bsx::overlay::UiSkinStore reopened;
        reopened.set_skins_dir(dir);
        CHECK(reopened.load_all_from_disk() == 1);
        std::string saved;
        CHECK(reopened.get_skin_json("ui_mod", saved));
        CHECK(saved.find("\"section_min_width\":365") != std::string::npos);
        f3.services.erase(BSX_UI_SKIN_SERVICE_NAME);
#endif
    }

    // Pipe closed cleanly on shutdown.
    const HANDLE after = ::CreateFileW(kPipe, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(after == INVALID_HANDLE_VALUE);
}

void pause_reverts_all_game_state(const fs::path& root) {
    const auto dir = root / "pause_reverts_state";
    fs::create_directories(dir / "mod_a");
    fs::create_directories(dir / "mod_b");

    auto write_txt = [](const fs::path& p, const std::string& s) {
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out.write(s.data(), static_cast<std::streamsize>(s.size()));
    };
    const std::string man_a = R"({"name":"ModA","version":"1","lua_api":8,"changes":true,"uses":["world","combat","server_commands","server_stats"]})";
    const std::string man_b = R"({"name":"ModB","version":"1","lua_api":8,"changes":true,"uses":["world","combat","server_commands"]})";
    write_txt(dir / "mod_a" / "script.json", man_a);
    write_txt(dir / "mod_b" / "script.json", man_b);
    write_txt(dir / "mod_a" / "tweaks.json", R"json({
        "schema_version": 5,
        "items": { "42": { "max_stack": 999 } },
        "hooks": [ { "channel": "on_gather_mult", "mult": 3 } ]
    })json");
    write_txt(dir / "mod_a" / "main.lua", R"lua(
        local vfx_h = nil
        bsx.on("world_ready", function()
            assert(game.combat.set_attack_speed_scale(1.6))
            assert(game.combat.set_action_speed_scale(1.4))
            assert(game.combat.set_damage_dealt_scale(2.2))
            assert(game.combat.set_stat_bonus(10, 5000))
            assert(game.movement.set_speed(1.5))
            assert(game.camera.set_fov(88.0))
            assert(game.camera.set_dof({ enabled = true, focus_distance = 12.0 }))
            assert(game.world.set_weather({ rain = 0.75, wind_speed = 15.0 }))
            assert(game.appearance.set_part_visibility(777, 0))
            vfx_h = assert(game.vfx.spawn("fx/test.effect", { x = 1, y = 2, z = 3 }))
            bsx.log("MOD_A_APPLIED")
        end)
        bsx.on("frame", function()
            bsx.draw.clear()
            assert(bsx.draw.line(0, 0, 10, 10, "#FFFFFFFF", 1.0))
        end)
    )lua");
    write_txt(dir / "mod_b" / "main.lua", R"lua(
        bsx.on("world_ready", function()
            assert(game.movement.set_speed(2.0))
            bsx.log("MOD_B_APPLIED")
        end)
    )lua");

    struct PauseStateMock {
        float attack_speed = 1.0f;
        float action_speed = 1.0f;
        float move_speed = 1.0f;
        float damage_dealt = 1.0f;
        int32_t gather_mult = 1;
        bool has_fov = false;
        float fov = 60.0f;
        int64_t stat_bonus_10 = 0;
        int64_t item42_stack = 10;
        bool weather_override = false;
        bool dof_override = false;
        int8_t part777_vis = -1;
        uint32_t vfx_stopped = 0;
        std::vector<uint64_t> active_vfx;
    } st;

    Fake fake;
    fake.settings["HotReload"] = 0;
    fake.settings["ServerCommands"] = 1;
    fake.settings["Policies/precipitation"] = 1;
    fake.settings["Changes/mod_a"] = 1;
    fake.settings["Changes/mod_b"] = 1;
    fake.strings["Changes.SHA256/mod_a"] = changes_fingerprint(Directory(dir / "mod_a").changes_snapshot());
    fake.strings["Changes.SHA256/mod_b"] = changes_fingerprint(Directory(dir / "mod_b").changes_snapshot());

    Requirements req{};
    req.user = &st;
    req.require_ids = [](void*, const std::vector<std::string>&) { return std::string{}; };
    req.address = [](void*, std::string_view) { return Address{0x1000u, "resolved"}; };
    req.value = [](void*, std::string_view) { return Value{true, 0u, "resolved"}; };
    req.exact_build = [](void*) -> uint32_t { return 3840u; };
    req.install_server_queue = [](void*, std::string&) -> bool { return true; };
    req.set_attack_speed_scale = [](void* p, float v, std::string&) { static_cast<PauseStateMock*>(p)->attack_speed = v; return true; };
    req.get_attack_speed_scale = [](void* p) { return static_cast<PauseStateMock*>(p)->attack_speed; };
    req.set_action_speed_scale = [](void* p, float v, std::string&) { static_cast<PauseStateMock*>(p)->action_speed = v; return true; };
    req.get_action_speed_scale = [](void* p) { return static_cast<PauseStateMock*>(p)->action_speed; };
    req.set_move_speed = [](void* p, float v, std::string&) { static_cast<PauseStateMock*>(p)->move_speed = v; return true; };
    req.get_move_speed = [](void* p) { return static_cast<PauseStateMock*>(p)->move_speed; };
    req.set_damage_dealt = [](void* p, float v, std::string&) { static_cast<PauseStateMock*>(p)->damage_dealt = v; return true; };
    req.get_damage_dealt = [](void* p) { return static_cast<PauseStateMock*>(p)->damage_dealt; };
    req.set_gather_multiplier = [](void* p, int32_t v, std::string&) { static_cast<PauseStateMock*>(p)->gather_mult = v; return true; };
    req.get_gather_multiplier = [](void* p) { return static_cast<PauseStateMock*>(p)->gather_mult; };
    req.set_camera_fov = [](void* p, bool a, float v, std::string&) {
        auto* m = static_cast<PauseStateMock*>(p);
        m->has_fov = a; m->fov = a ? v : 60.0f; return true;
    };
    req.get_camera_fov = [](void* p, float& v) {
        auto* m = static_cast<PauseStateMock*>(p);
        v = m->fov; return m->has_fov;
    };
    req.set_stat_bonus = [](void* p, uint32_t sid, int64_t d, std::string&) {
        if (sid == 10u) static_cast<PauseStateMock*>(p)->stat_bonus_10 = d;
        return true;
    };
    req.read_item_tweak = [](void* p, uint16_t row, int64_t& stk, uint16_t& dur, std::string&) {
        if (row == 42u) { stk = static_cast<PauseStateMock*>(p)->item42_stack; dur = 100u; return true; }
        return false;
    };
    req.write_item_tweak = [](void* p, uint16_t row, bool ss, int64_t stk, bool, uint16_t, std::string&) {
        if (row == 42u && ss) static_cast<PauseStateMock*>(p)->item42_stack = stk;
        return true;
    };
    req.queue_set_weather = [](void* p, float, float, float, float, float, float, float, std::string&) {
        static_cast<PauseStateMock*>(p)->weather_override = true; return true;
    };
    req.queue_reset_weather = [](void* p, std::string&) {
        static_cast<PauseStateMock*>(p)->weather_override = false; return true;
    };
    req.set_camera_dof = [](void* p, bool active, bool, float, float, float, float, std::string&) {
        static_cast<PauseStateMock*>(p)->dof_override = active; return true;
    };
    req.set_part_visibility = [](void* p, uint32_t k, int8_t m, std::string&) {
        if (k == 777u) static_cast<PauseStateMock*>(p)->part777_vis = m;
        return true;
    };
    req.vfx_availability = [](void*) -> VfxAvailability {
        VfxAvailability a{};
        a.available = a.can_spawn = a.can_transform = a.can_stop = true;
        return a;
    };
    req.vfx_is_alive = [](void* p, uint64_t id) {
        const auto& v = static_cast<const PauseStateMock*>(p)->active_vfx;
        return std::find(v.begin(), v.end(), id) != v.end();
    };
    req.vfx_spawn = [](void* p, const VfxSpawnParams&, uint64_t& id, std::string&) {
        auto* m = static_cast<PauseStateMock*>(p);
        id = 101u + static_cast<uint64_t>(m->active_vfx.size());
        m->active_vfx.push_back(id);
        return true;
    };
    req.vfx_stop = [](void* p, uint64_t id, float, std::string&) {
        auto* m = static_cast<PauseStateMock*>(p);
        auto it = std::find(m->active_vfx.begin(), m->active_vfx.end(), id);
        if (it != m->active_vfx.end()) { m->active_vfx.erase(it); ++m->vfx_stopped; }
        return true;
    };
    req.vfx_stop_handles = [](void* p, const std::vector<uint64_t>& ids, float) {
        auto* m = static_cast<PauseStateMock*>(p);
        for (uint64_t id : ids) {
            auto it = std::find(m->active_vfx.begin(), m->active_vfx.end(), id);
            if (it != m->active_vfx.end()) { m->active_vfx.erase(it); ++m->vfx_stopped; }
        }
    };

    Policies policies_unit;
    const int owner_tag = 1;
    policies_unit.precipitation.publish(&owner_tag, "mod_a", Precipitation{0.5f, 0.25f});
    CHECK(policies_unit.precipitation.snapshot().has_value());
    policies_unit.suspend(&owner_tag);
    CHECK(!policies_unit.precipitation.snapshot().has_value());
    policies_unit.resume(&owner_tag);
    CHECK(policies_unit.precipitation.snapshot().has_value());
    CHECK(std::fabs(policies_unit.precipitation.snapshot()->rain - 0.5f) < 1e-4f);

    Host host(fake.api, dir, req, configured_limits(fake.api));
    CHECK(host.start());
    const auto* con = host.console_service();
    const auto* draw4 = host.draw_v4_service();
    CHECK(con && draw4);

    fake.send(BSX_EVENT_PLUGINS_LOADED);
    fake.frame(1);
    bsx_world_ready_event wr{sizeof wr, 1, reinterpret_cast<void*>(0x100000ULL), 1, 0};
    fake.send(BSX_EVENT_WORLD_READY, &wr);
    fake.frame(2);
    CHECK(fake.logged("MOD_A_APPLIED") && fake.logged("MOD_B_APPLIED"));

    CHECK(std::fabs(st.attack_speed - 1.6f) < 1e-4f);
    CHECK(std::fabs(st.action_speed - 1.4f) < 1e-4f);
    CHECK(std::fabs(st.move_speed - 2.0f) < 1e-4f);
    CHECK(std::fabs(st.damage_dealt - 2.2f) < 1e-4f);
    CHECK(st.gather_mult == 3);
    CHECK(st.has_fov && std::fabs(st.fov - 88.0f) < 1e-4f);
    CHECK(st.stat_bonus_10 == 5000);
    CHECK(st.item42_stack == 999);
    CHECK(st.weather_override && st.dof_override && st.part777_vis == 0);
    CHECK(st.active_vfx.size() == 1u);
    std::array<bsx_lua_draw_primitive_v4, 8> draws{};
    CHECK(draw4->snapshot(draw4->context, draws.data(), draws.size()) == 1);

    // Pause mod_b -> move_speed must fall back to mod_a's 1.5x layer.
    CHECK(con->submit(con->context, ":pause mod_b", 12) == 1);
    fake.frame(3);
    CHECK(std::fabs(st.move_speed - 1.5f) < 1e-4f);
    CHECK(std::fabs(st.attack_speed - 1.6f) < 1e-4f);

    // Pause mod_a as well -> everything reverts to vanilla!
    CHECK(con->submit(con->context, ":pause mod_a", 12) == 1);
    fake.frame(4);
    CHECK(std::fabs(st.attack_speed - 1.0f) < 1e-4f);
    CHECK(std::fabs(st.action_speed - 1.0f) < 1e-4f);
    CHECK(std::fabs(st.move_speed - 1.0f) < 1e-4f);
    CHECK(std::fabs(st.damage_dealt - 1.0f) < 1e-4f);
    CHECK(st.gather_mult == 1);
    CHECK(!st.has_fov && std::fabs(st.fov - 60.0f) < 1e-4f);
    CHECK(st.stat_bonus_10 == 0);
    CHECK(st.item42_stack == 10);
    CHECK(!st.weather_override && !st.dof_override && st.part777_vis == -1);
    CHECK(st.active_vfx.empty() && st.vfx_stopped == 1u);
    CHECK(draw4->snapshot(draw4->context, draws.data(), draws.size()) == 0);

    // Resume mod_a -> mod_a overrides return; resume mod_b -> move_speed returns to 2.0x.
    CHECK(con->submit(con->context, ":resume mod_a", 13) == 1);
    fake.frame(5);
    CHECK(std::fabs(st.attack_speed - 1.6f) < 1e-4f);
    CHECK(std::fabs(st.action_speed - 1.4f) < 1e-4f);
    CHECK(std::fabs(st.move_speed - 1.5f) < 1e-4f);
    CHECK(std::fabs(st.damage_dealt - 2.2f) < 1e-4f);
    CHECK(st.gather_mult == 3);
    CHECK(st.has_fov && std::fabs(st.fov - 88.0f) < 1e-4f);
    CHECK(st.stat_bonus_10 == 5000);
    CHECK(st.item42_stack == 999);
    CHECK(st.weather_override && st.dof_override && st.part777_vis == 0);
    CHECK(draw4->snapshot(draw4->context, draws.data(), draws.size()) == 1);

    CHECK(con->submit(con->context, ":resume mod_b", 13) == 1);
    fake.frame(6);
    CHECK(std::fabs(st.move_speed - 2.0f) < 1e-4f);

    // :pause-all drops everything back to vanilla; :resume-all brings it all back.
    CHECK(con->submit(con->context, ":pause-all", 10) == 1);
    fake.frame(7);
    CHECK(std::fabs(st.attack_speed - 1.0f) < 1e-4f);
    CHECK(std::fabs(st.action_speed - 1.0f) < 1e-4f);
    CHECK(std::fabs(st.move_speed - 1.0f) < 1e-4f);
    CHECK(st.item42_stack == 10);
    CHECK(st.stat_bonus_10 == 0);
    CHECK(draw4->snapshot(draw4->context, draws.data(), draws.size()) == 0);

    CHECK(con->submit(con->context, ":resume-all", 11) == 1);
    fake.frame(8);
    CHECK(std::fabs(st.attack_speed - 1.6f) < 1e-4f);
    CHECK(std::fabs(st.move_speed - 2.0f) < 1e-4f);
    CHECK(st.item42_stack == 999);
    CHECK(st.stat_bonus_10 == 5000);
}

void hardening_and_diagnostics_test(const fs::path& root) {
    const auto dir = root / "hardening_diag";
    fs::create_directories(dir / "mod_a");
    fs::create_directories(dir / "mod_b");
    fs::create_directories(dir / "mod_missing");

    auto write_txt = [](const fs::path& p, const std::string& s) {
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out.write(s.data(), static_cast<std::streamsize>(s.size()));
    };
    write_txt(dir / "mod_a" / "script.json",
              R"({"name":"ModA","version":"1","lua_api":8,"changes":true,"uses":["combat","server_commands"]})");
    write_txt(dir / "mod_b" / "script.json",
              R"({"name":"ModB","version":"1","lua_api":8,"changes":true,"uses":["combat","server_commands"]})");
    write_txt(dir / "mod_missing" / "script.json",
              R"({"name":"ModMissing","version":"1","lua_api":8,"needs_ids":["Unknown::ID"]})");

    write_txt(dir / "mod_a" / "main.lua", R"lua(
        bsx.bus.on("ping", function() end)
        bsx.on("world_ready", function()
            assert(game.combat.set_stat_bonus(10, 500))
            assert(game.combat.set_stat_bonus(20, 100))
            bsx.log("A_READY")
        end)
        bsx.on("frame", function(ev)
            if ev.frame == 3 then
                assert(game.combat.clear_stat_bonuses())
                bsx.log("A_CLEARED")
            end
        end)
    )lua");
    write_txt(dir / "mod_b" / "main.lua", R"lua(
        bsx.on("world_ready", function()
            assert(game.combat.set_stat_bonus(10, 700))
            assert(game.combat.set_stat_bonus(30, 300))
            assert(bsx.bus.emit("ping", 1) == 1)
            bsx.log("B_READY")
        end)
        bsx.on("frame", function(ev)
            if ev.frame == 4 then
                assert(bsx.bus.emit("ping", 2) == 0)
                bsx.log("B_PAUSED_COUNT_OK")
            elseif ev.frame == 5 then
                assert(bsx.bus.emit("ping", 3) == 1)
                assert(game.combat.clear_stat_bonuses())
                bsx.log("B_CLEARED")
            end
        end)
    )lua");
    write_txt(dir / "mod_missing" / "main.lua", "error('should not run')");

    struct DiagState {
        std::map<uint32_t, int64_t> bonuses;
        unsigned clear_all_calls = 0;
        std::vector<std::string> crash_contexts;
        struct FeatureCall {
            std::string owner, feature, reason;
            bool on = false;
            std::vector<std::string> ids;
        };
        std::vector<FeatureCall> features;
    };
    static DiagState* s_diag = nullptr;
    DiagState diag;
    s_diag = &diag;

    Fake fake;
    fake.settings["HotReload"] = 0;
    fake.settings["ServerCommands"] = 1;
    fake.settings["Changes/mod_a"] = 1;
    fake.settings["Changes/mod_b"] = 1;
    fake.strings["Changes.SHA256/mod_a"] = changes_fingerprint(Directory(dir / "mod_a").changes_snapshot());
    fake.strings["Changes.SHA256/mod_b"] = changes_fingerprint(Directory(dir / "mod_b").changes_snapshot());

    Requirements req{};
    req.user = &diag;
    req.require_ids = [](void*, const std::vector<std::string>& names) -> std::string {
        for (const auto& n : names) if (n == "Unknown::ID") return n;
        return {};
    };
    req.exact_build = [](void*) -> uint32_t { return 3850u; };
    req.install_server_queue = [](void*, std::string&) { return true; };
    req.set_stat_bonus = [](void* p, uint32_t sid, int64_t delta, std::string&) {
        auto* d = static_cast<DiagState*>(p);
        if (delta == 0) d->bonuses.erase(sid);
        else d->bonuses[sid] = delta;
        return true;
    };
    req.clear_stat_bonuses = [](void* p, std::string&) {
        auto* d = static_cast<DiagState*>(p);
        ++d->clear_all_calls;
        d->bonuses.clear();
        return true;
    };
    req.set_crash_context = [](const char* ctx) noexcept {
        if (s_diag) s_diag->crash_contexts.emplace_back(ctx ? ctx : "<null>");
    };
    req.report_feature = [](void* p, const char* owner, const char* feature, bool on,
                              const char* reason, const std::vector<std::string>* ids) noexcept {
        auto* d = static_cast<DiagState*>(p);
        DiagState::FeatureCall call;
        call.owner = owner ? owner : "";
        call.feature = feature ? feature : "";
        call.on = on;
        call.reason = reason ? reason : "";
        if (ids) call.ids = *ids;
        d->features.push_back(std::move(call));
    };

    Host host(fake.api, dir, req, configured_limits(fake.api));
    CHECK(host.start());
    const auto* con = host.console_service();
    CHECK(con != nullptr);

    fake.frame(1);
    bsx_world_ready_event wr{sizeof wr, 1, reinterpret_cast<void*>(0x100000ULL), 1, 0};
    fake.send(BSX_EVENT_WORLD_READY, &wr);
    fake.frame(2);
    CHECK(fake.logged("A_READY") && fake.logged("B_READY"));
    CHECK(diag.bonuses[10] == 700 && diag.bonuses[20] == 100 && diag.bonuses[30] == 300);

    // Frame 3: mod_a clears only its own bonuses; mod_b's 10->700 and 30->300 must survive.
    fake.frame(3);
    CHECK(fake.logged("A_CLEARED"));
    CHECK(diag.clear_all_calls == 0);
    CHECK(diag.bonuses[10] == 700 && diag.bonuses.count(20) == 0 && diag.bonuses[30] == 300);

    // Pause mod_a -> bus.emit in frame 4 sees 0 subscribers; resume mod_a -> frame 5 sees 1 and clears mod_b cleanly.
    CHECK(con->submit(con->context, ":pause mod_a", 12) == 1);
    fake.frame(4);
    CHECK(fake.logged("B_PAUSED_COUNT_OK"));

    CHECK(con->submit(con->context, ":resume mod_a", 13) == 1);
    fake.frame(5);
    CHECK(fake.logged("B_CLEARED"));
    CHECK(diag.clear_all_calls == 1 && diag.bonuses.empty());

    // Console chunk must never emit a feature report.
    CHECK(con->submit(con->context, "return 1 + 1", 12) == 1);
    fake.frame(6);

    auto has_ctx = [&](const std::string& needle) {
        return std::any_of(diag.crash_contexts.begin(), diag.crash_contexts.end(),
                           [&](const std::string& s) { return s == needle; });
    };
    CHECK(has_ctx("BSX.Lua:mod_a (load)"));
    CHECK(has_ctx("BSX.Lua:host (frame)"));
    CHECK(has_ctx("BSX.Lua:mod_a (frame)"));
    CHECK(has_ctx("BSX.Lua:mod_b (frame)"));
    CHECK(!diag.crash_contexts.empty() && diag.crash_contexts.back() == "<null>");

    auto count_feat = [&](const std::string& owner, const std::string& feat, bool on, const std::string& reason_sub) {
        int c = 0;
        for (const auto& f : diag.features) {
            if (f.owner == owner && f.feature == feat && f.on == on &&
                (reason_sub.empty() || f.reason.find(reason_sub) != std::string::npos)) {
                ++c;
            }
        }
        return c;
    };
    CHECK(count_feat("ModA", "script:mod_a", true, "") >= 2);
    CHECK(count_feat("ModA", "script:mod_a", false, "paused") == 1);
    CHECK(count_feat("ModB", "script:mod_b", true, "") == 1);
    CHECK(count_feat("ModMissing", "script:mod_missing", false, "needs Unknown::ID") == 1);
    for (const auto& f : diag.features) {
        CHECK(f.owner != "<console>" && f.feature.find("<console>") == std::string::npos);
        CHECK(f.feature.find("__studio_preview__") == std::string::npos);
        if (f.owner == "ModMissing") CHECK(f.ids == std::vector<std::string>({"Unknown::ID"}));
    }
    s_diag = nullptr;
}
