// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
void player_links_test(const fs::path& root) {
    CHECK(player_links::proven("1.0.0.3576", true));
    CHECK(player_links::proven("1.0.0.3663", false));
    CHECK(player_links::proven("1.0.0.3732", false));
    CHECK(!player_links::proven("1.0.0.3732", true));
    for (const char* build : {"1.0.0.3999", "1.0.0.4014", "1.0.0.4090"})
        CHECK(player_links::proven(build, true) && player_links::proven(build, false));
    // No image of these was read.
    for (const char* build : {"1.0.0.3840", "1.0.0.3850", "1.0.0.4084"})
        CHECK(!player_links::proven(build, true) && !player_links::proven(build, false));
    CHECK(!player_links::proven("", false));

    // Independent guarded reads. A missing map entry simulates a failed copy.
    std::map<std::uintptr_t, std::uintptr_t> memory{
        {1000 + 0x48, 2000}, {2000 + 8, 900}, {2000 + 0x18, 3000}, {3000 + 0x10, 31},
        {1000 + 0x70, 4000}, {4000 + 8, 900}, {4000 + 0x38, 51}, {4000 + 0x63, 255}};
    const auto sample = [&](bool type = true, bool mount = true, bool grab = true) {
        return player_links::sample(900, 1000, mount, grab, type, [&](std::uintptr_t at, auto& value) {
            const auto it = memory.find(at);
            if (it == memory.end()) return false;
            std::memcpy(&value, &it->second, sizeof value);
            return true;
        }, [](std::uintptr_t ptr) { return ptr != 0; });
    };
    auto links = sample();
    CHECK(links.has_mount_key && links.mount_key == 31 && links.has_target_key && links.target_key == 51);
    CHECK(links.has_catch_type && links.catch_type == 255 && !sample(false).has_catch_type);
    CHECK(!sample(true, false).has_mount_key && !sample(true, true, false).has_target_key);
    memory.erase(4000 + 0x63);
    memory.erase(3000 + 0x10);
    links = sample();
    CHECK(!links.has_mount_key && links.has_target_key && !links.has_catch_type);
    memory[2000 + 0x18] = 0;
    memory[4000 + 8] = 901; // another actor's component
    links = sample();
    CHECK(links.has_mount_key && !links.mount_key && !links.has_target_key);
    memory.erase(2000 + 0x18);
    CHECK(!sample().has_mount_key);
    memory[2000 + 0x18] = 0;
    memory[2000 + 8] = 901;
    memory[4000 + 8] = 900;
    memory.erase(4000 + 0x38);
    links = sample();
    CHECK(!links.has_mount_key && !links.has_target_key);

    const std::string api10 = R"({"name":"Links","version":"1","lua_api":10,"uses":["snapshots"]})";
    {
        HostSnapshotFixture f;
        const auto dir = root / "links";
        script(dir, "watch", R"lua(
            local mounts, grabs = 0, 0
            bsx.on("mount_changed", function(e)
                mounts = mounts + 1
                assert(e.actor_key == 101 and e.fell == nil and e.target_key == nil)
                if mounts == 1 then assert(e.mounted and e.mount_key == 31 and e.previous_key == nil)
                elseif mounts == 2 then assert(e.mounted and e.mount_key == 32 and e.previous_key == 31)
                elseif mounts == 3 then assert(not e.mounted and e.mount_key == nil and e.previous_key == 32)
                elseif mounts == 4 then assert(e.mounted and e.mount_key == 41 and e.previous_key == nil)
                else error("extra mount event") end
            end)
            bsx.on("grab_changed", function(e)
                grabs = grabs + 1
                assert(e.actor_key == 101 and e.mount_key == nil)
                if grabs == 1 then assert(e.grabbed and e.target_key == 51 and e.previous_key == nil and e.catch_type == 0)
                elseif grabs == 2 then assert(e.grabbed and e.target_key == 52 and e.previous_key == 51 and e.catch_type == nil)
                elseif grabs == 3 then assert(not e.grabbed and e.target_key == nil and e.previous_key == 52 and e.catch_type == nil)
                else error("extra grab event") end
            end)
            bsx.on("frame", function(e)
                if e.frame == 16 then
                    assert(mounts == 3 and grabs == 3)
                    bsx.log("links complete")
                end
            end)
        )lua", api10);
        Fake fake;
        auto req = f.requirements();
        req.snapshot_focused_links = [](void* p, bool mount, bool grab, FocusedPlayerSnapshot& out, std::string&) {
            auto& fixture = *static_cast<HostSnapshotFixture*>(p);
            out = fixture.focused;
            return mount && grab && fixture.focused_ok;
        };
        Host host(fake.api, dir, req, configured_limits(fake.api));
        CHECK(host.start());
        auto& rt = HostTestAccess::runtime(host);
        rt.limits.dev_mode = true; // exercise the spy ring without starting a bridge
        bsx_world_ready_event ready{sizeof ready, 1, nullptr, 3, 0};
        auto& fp = f.focused;
        fp.key = 101;
        const auto tick = [&](uint64_t frame, uint32_t mount, uint32_t target, bool has_mount = true,
                              bool has_target = true, bool type = false) {
            fp.sequence = frame;
            fp.links = {has_mount, has_target, type, mount, target, 0};
            fake.frame(frame);
            on(host);
        };
        tick(1, 21, 41);
        fake.send(BSX_EVENT_WORLD_READY, &ready);
        tick(2, 0, UINT32_MAX);
        tick(3, 31, 51, true, true, true);
        CHECK(std::any_of(rt.event_spy_ring.begin(), rt.event_spy_ring.end(), [](const auto& entry) {
            return entry.name == "mount_changed" && entry.summary.find("mount=31") != std::string::npos;
        }));
        CHECK(std::any_of(rt.event_spy_ring.begin(), rt.event_spy_ring.end(), [](const auto& entry) {
            return entry.name == "grab_changed" && entry.summary.find("catch_type=0") != std::string::npos;
        }));
        tick(4, 32, 52);
        tick(5, UINT32_MAX, 0, true, true, true);
        tick(6, 0, UINT32_MAX);
        tick(7, 0, 0, false, false);
        tick(8, 33, 53);
        tick(9, 0, 53, false);
        tick(10, 0, 0, true, false);
        f.focused_ok = false;
        tick(11, 0, 0);
        f.focused_ok = true;
        tick(12, 34, 54);
        ++fp.character_row; // same actor key, new row and new values at confirmation
        tick(13, 35, 55);
        tick(14, 36, 56);
        fp.key = 102; // actor replacement on the same row
        tick(15, 37, 57);
        fake.send(BSX_EVENT_WORLD_READY, &ready);
        tick(16, 0, 0);
        CHECK(fake.logged("links complete"));
        bsx_load_request_event loading{sizeof loading, nullptr, 8, 6};
        fake.send(BSX_EVENT_LOAD_REQUEST, &loading);
        fake.send(BSX_EVENT_WORLD_READY, &ready);
        tick(17, 38, 58);
        bsx_save_load_event save{sizeof save, 1, 108, 0};
        fake.send(BSX_EVENT_SAVE_LOAD, &save);
        fake.send(BSX_EVENT_WORLD_READY, &ready);
        tick(18, 0, 0);
        tick(20, 39, 59);
        ++fp.actor; // same key, different actor
        tick(21, 0, 0);
        fp.key = 101;
        tick(22, 0, 0);
        fp.links.mount_key = 40;
        fake.frame(23); // repeated sequence cannot establish a change
        tick(24, 41, 0);
        CHECK(std::any_of(rt.event_spy_ring.begin(), rt.event_spy_ring.end(), [](const auto& entry) {
            return entry.name == "mount_changed" && entry.summary.find("mount=41 previous=0") != std::string::npos;
        }));
        CHECK(host.status().front().error_count == 0);
    }
    {
        HostSnapshotFixture f;
        const auto dir = root / "refused";
        script(dir, "old", R"lua(
            for _, name in ipairs({"mount_changed", "grab_changed"}) do
                local ok, why = pcall(bsx.on, name, function() end)
                assert(not ok and why:find("requires Lua API 10", 1, true))
            end
        )lua", R"({"name":"Old","version":"1","lua_api":9})");
        script(dir, "optional", R"lua(
            local ok, why = pcall(bsx.on, "mount_changed", function() end)
            assert(not ok and why:find("unverified", 1, true))
            bsx.on("grab_changed", function(e) bsx.log("grab only") end)
        )lua", api10);
        auto req = f.requirements();
        req.player_link_refusal = [](void*, bool mount) { return mount ? "riding link unverified" : nullptr; };
        Fake fake;
        Host host(fake.api, dir, req, configured_limits(fake.api));
        CHECK(host.start());
        bsx_world_ready_event ready{sizeof ready, 1, nullptr, 3, 1};
        fake.send(BSX_EVENT_WORLD_READY, &ready);
        f.focused.links.has_target_key = true;
        fake.frame(1);
        f.focused.links.target_key = 71;
        ++f.focused.sequence;
        fake.frame(2);
        on(host, 2);
        CHECK(fake.logged("grab only"));
    }
    {
        HostSnapshotFixture f;
        const auto dir = root / "no-build";
        script(dir, "unknown", R"lua(
            local ok, why = pcall(bsx.on, "grab_changed", function() end)
            assert(not ok and why:find("exact game build", 1, true))
            bsx.log("unmatched build refused")
        )lua", api10);
        auto req = f.requirements();
        req.exact_build = [](void*) -> uint32_t { return 0; };
        Fake fake;
        Host host(fake.api, dir, req, configured_limits(fake.api));
        CHECK(host.start());
        fake.frame(1);
        on(host);
        CHECK(fake.logged("unmatched build refused"));
    }
}
