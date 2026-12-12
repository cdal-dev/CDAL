// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Reuse the equipment sender fixture: a stat refusal must never activate it.
void stat_requests(const fs::path& root) {
    for (auto build : {2976u, 3392u, 3424u, 3446u, 3460u, 3462u, 9999u}) {
        const auto dir = root / std::to_string(build);
        RequestFixture data; data.build = build;
        data.global = 1;
        for (const char* name : {"ClientRequest::SendVaryStatByAccInput", "GameTime::Now",
                                "StatusComponent::ApplyStatDelta"}) data.addresses[name] = {1, "resolved"};
        script(dir, "stat", R"lua(
            saved_request = function() return game.stats.add(0, 5000) end
            bsx.on('frame', function()
                for _, amount in ipairs({-1000000, -1, 1, 5000, 1000000}) do
                    local ok, value, why = pcall(game.stats.add, 0, amount)
                    assert(ok and value == nil and why == 'stat request semantics and FRAME calling context are not verified')
                end
                for _, stat in ipairs({17, 18}) do
                    local value, why = game.stats.add(stat, 5000)
                    assert(value == nil and why == 'stat request semantics and FRAME calling context are not verified')
                end
                for _, stat in ipairs({'Hp', 'Stamina', 65535, -1}) do
                    local value, why = game.stats.add(stat, 5000)
                    assert(value == nil and why == 'stat_id must be an integer from 0 through 65534')
                end
                bsx.log('stat refusal remains active')
            end)
        )lua", R"({"name":"Stat refusal","version":"1","lua_api":3,"changes":true,"needs_ids":[]})");
        Fake f; approve(f, dir, "stat");
        Host h(f.api, dir, data.requirements());
        ReadQueries reads; HostTestAccess::read_query(h, ReadQueries::query);
        CHECK(h.start()); f.frame(); on(h);
        CHECK(HostTestAccess::request_refused(h, "game thread", true));
        CHECK(HostTestAccess::request_refused(h, "permission", false, true));
        CHECK(HostTestAccess::request_refused(h, "unload", false, false, true));
        RequestObservation outer; in_flight_request = &outer;
        const bool refused = HostTestAccess::request_refused(h, "stat request semantics");
        const bool untouched = in_flight_request == &outer && outer.sends == 0;
        in_flight_request = nullptr;
        CHECK(refused && untouched);
        f.frame(2); on(h);
        CHECK(reads.calls == 0 && data.calls == 0 && data.clocks == 0 && data.builders == 0 &&
              data.send_calls == 0 && data.installs == 0 && f.logged("stat refusal remains active"));
    }
    // Declaring an unavailable ID still disables the script during load.
    const auto dir = root / "missing-id"; RequestFixture data; Fake f;
    script(dir, "stat", "error('must not run')",
        R"({"name":"Stat refusal","version":"1","lua_api":3,"changes":true,"needs_ids":["ClientRequest::SendVaryStatByAccInput"]})");
    approve(f, dir, "stat"); Host h(f.api, dir, data.requirements()); CHECK(h.start()); f.frame();
    off(h, "needs ClientRequest::SendVaryStatByAccInput");
    CHECK(data.calls == 0 && data.clocks == 0 && data.send_calls == 0 && data.installs == 0);
}

void heal_hotkey_test(const fs::path& root) {
    for (const std::string mode : {"on", "off", "stale", "no-event", "reload", "commands"}) {
        const auto dir = root / mode; fs::create_directories(dir);
        fs::copy(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "heal_hotkey", dir / "heal_hotkey", fs::copy_options::recursive);
        RequestFixture data; data.global = 1; Fake f;
        if (mode != "off") approve(f, dir, "heal_hotkey");
        if (mode == "stale") put(dir / "heal_hotkey/note.txt", "unapproved edit");
        if (mode == "no-event") f.unavailable = BSX_EVENT_KEY;
        Limits limits; limits.server_commands = mode == "commands";
        auto req = data.requirements();
        req.queue_stat_add = [](void*, uint32_t, int64_t, std::string&) {
            ++ChangeFixture::active->queued;
            return true;
        };
        Host h(f.api, dir, req, limits);
        ReadQueries reads; HostTestAccess::read_query(h, ReadQueries::query);
        CHECK(h.start()); f.frame();
        CHECK(h.status()[0].state.find("on") == 0);
        if (mode == "no-event") CHECK(f.logged("KEY unavailable"));
        if (mode == "commands") f.send(BSX_EVENT_WORLD_READY, nullptr);
        bsx_key_event key{sizeof key, 0x77, 0x42, 1, 0, 1, 1, 0};
        // Repeat, release, reset, wrong key and extra modifier do not attempt a change.
        auto ignored = key; ignored.repeat = 1; f.send(BSX_EVENT_KEY, &ignored);
        ignored = key; ignored.down = 0; f.send(BSX_EVENT_KEY, &ignored);
        ignored = key; ignored.flags = BSX_KEY_RESET; f.send(BSX_EVENT_KEY, &ignored);
        ignored = key; ignored.virtual_key = 0x76; f.send(BSX_EVENT_KEY, &ignored);
        ignored = key; ignored.modifiers = 3; f.send(BSX_EVENT_KEY, &ignored);
        f.frame(2);
        CHECK(!f.logged("changes approved;") && !f.logged("read-only; changes"));
        std::thread producer([&] { f.send(BSX_EVENT_KEY, &key); }); producer.join();
        CHECK(!f.logged("changes approved;") && !f.logged("read-only; changes"));
        if (mode == "reload") {
            // Invalidate approval while a key is queued: replacement must not use it.
            put(dir / "heal_hotkey/note.txt", "unapproved edit");
            HostTestAccess::settle(h, "heal_hotkey");
        }
        f.frame(3);
        if (mode == "on" || mode == "commands") CHECK(f.logged("changes approved; no request sent"));
        if (mode == "off" || mode == "stale") CHECK(f.logged("read-only; changes approval required"));
        if (mode == "reload") {
            CHECK(!f.logged("changes approved;") && h.status()[0].state.find("hash missing or mismatched") != std::string::npos);
            f.send(BSX_EVENT_KEY, &key); f.frame(4); CHECK(f.logged("read-only; changes approval required"));
        }
        CHECK(h.status()[0].state.find("on") == 0 && data.queued == 0);
        CHECK(reads.calls == 0 && data.calls == 0 && data.clocks == 0 && data.builders == 0 && data.send_calls == 0 && data.installs == 0);
    }
}
