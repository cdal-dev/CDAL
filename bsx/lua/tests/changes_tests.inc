// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Included after the fake interface and InventoryFixture in host_tests.cpp.
struct ChangeFixture : InventoryFixture {
    std::uintptr_t manager_vtable[1]{}, normal_vtable[1]{}, child_vtable[1]{}, status_vtable[1]{};
    unsigned char definition[0xa8]{}, definition_data[0x18]{}, definition_holder[0x10]{};
    std::uintptr_t definition_root = 0, definition_slot = 0;
    static ChangeFixture* active;
    unsigned calls = 0, clocks = 0, queued = 0;
    int fault = 0;
    bool wide_result = false;
    std::array<std::uint64_t, 11> arguments{};
    static constexpr std::int64_t timestamp = 0x123456789123LL;
    static std::int64_t clock() {
        ++active->clocks;
        if (active->fault == 5) write_bad(1);
        return timestamp;
    }
    __declspec(noinline) static void write_bad(std::uintptr_t address) {
        *reinterpret_cast<volatile unsigned char*>(address) = 1;
    }
    __declspec(noinline) static void read_bad(std::uintptr_t address) {
        const volatile auto value = *reinterpret_cast<volatile unsigned char*>(address);
        (void)value;
    }
    static void apply(void* container, std::uint16_t stat, std::int64_t time, std::int64_t delta, void* source,
                      std::uint8_t a6, std::uint8_t a7, std::uint8_t a8, std::uint8_t a9, std::uint8_t a10,
                      std::uint64_t* result) {
        auto& f = *active; ++f.calls;
        f.arguments = {at(container), stat, static_cast<std::uint64_t>(time), static_cast<std::uint64_t>(delta),
                       at(source), a6, a7, a8, a9, a10, at(result)};
        if (f.fault == 1) write_bad(1);
        if (f.fault == 3) read_bad(1);
        if (f.fault == 4) reinterpret_cast<void(*)()>(std::uintptr_t(1))();
        if (f.fault == 6) RaiseException(EXCEPTION_ILLEGAL_INSTRUCTION, 0, 0, nullptr);
        if (f.fault == 7) {
            const ULONG_PTR details[]{0, 0x1234, 0xC0000185};
            RaiseException(EXCEPTION_IN_PAGE_ERROR, 0, 3, details);
        }
        if (f.fault == 8) RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
        if (f.fault == 9) {
            const ULONG_PTR details[]{7, 0x5678};
            RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 2, details);
        }
        if (f.fault == 2) throw std::runtime_error("fake native failure");
        std::int64_t before = 0; std::memcpy(&before, f.hp + 8, 8);
        const auto after = (std::max)(std::int64_t(0), (std::min)(std::int64_t(200000), before + delta));
        set(f.hp, 8, after);
        *result = f.wide_result ? UINT64_MAX : static_cast<std::uint64_t>(after);
    }
    ChangeFixture() {
        active = this;
        set(manager, 0, at(manager_vtable)); set(actor, 0, at(normal_vtable));
        set(status, 0, at(status_vtable)); set(status, 8, at(actor)); set(stats, 0, at(status));
        definition_root = at(definition_holder); definition_slot = at(&definition_root);
        set(definition_holder, 8, at(definition_data)); set(definition_data, 0x10, at(definition));
        set(definition, 0xa0, std::uint16_t(0));
        addresses["pa::ClientActorManager::vftable"] = {at(manager_vtable), "resolved"};
        addresses["pa::ClientNormalInGameActor::vftable"] = {at(normal_vtable), "resolved"};
        addresses["pa::ClientChildOnlyInGameActor::vftable"] = {at(child_vtable), "resolved"};
        addresses["pa::ClientStatusActorComponent::vftable"] = {at(status_vtable), "resolved"};
        addresses["StatDefinitions::ClientRoot"] = {at(&definition_slot), "resolved"};
        addresses["StatDefinitions::ServerRoot"] = {at(&definition_slot), "resolved"};
        addresses["GameTime::Now"] = {reinterpret_cast<std::uintptr_t>(&clock), "resolved"};
        addresses["StatusComponent::ApplyStatDelta"] = {reinterpret_cast<std::uintptr_t>(&apply), "resolved"};
    }
};
ChangeFixture* ChangeFixture::active = nullptr;
const std::string changes_manifest = R"({"name":"Changes","version":"1","lua_api":3,"changes":true,"needs_ids":[
    "WorldSystem::sInstance","WorldSystem::ActorManager","ClientActorManager::ControlledActor",
    "pa::ClientActorManager::vftable","pa::ClientNormalInGameActor::vftable","pa::ClientChildOnlyInGameActor::vftable",
    "Actor::Components","ActorComponents::Status","pa::ClientStatusActorComponent::vftable",
    "CommonStatusActorComponent::StatContainer","StatusComponent::StatEntries","StatEntry::Current",
    "StatDefinitions::ClientRoot","StatDefinitions::ServerRoot","GameTime::Now","StatusComponent::ApplyStatDelta"]})";
void approve(Fake& fake, const fs::path& root, const std::string& folder) {
    fake.settings["Changes/" + folder] = 1;
    fake.strings["Changes.SHA256/" + folder] = changes_fingerprint(Directory(root / folder).changes_snapshot());
}
// What an approval client may conclude, and when: BSX_OK only queues the reload. The hash stays in the
// pending list until FRAME has reloaded the script; only then does the state say how it went.
void approval_outcomes(const fs::path& root) {
    const auto dir = root / "approval-outcomes", plugins = root / "approval-outcomes-plugins";
    const char* changes = R"({"name":"Outcome","version":"1","lua_api":3,"changes":true})";
    script(dir, "works", "bsx.log('works ran')", changes);
    script(dir, "breaks", "error('boom at load')", changes);
    script(dir, "refused", "bsx.log('refused ran')", changes);
    const std::string name = "update_every_companion_that_is_close_enough_to_the_player_and_not_busy_with_a_task";
    script(dir, "deep", "local function " + name + "(n) if n == 0 then error(string.rep('x', 200)) end local r = " + name +
        "(n - 1) return r end " + name + "(20)", changes);
    fs::create_directories(plugins);
    const auto plugins_utf8 = plugins.u8string();
    Fake fake; fake.api.plugin_dir_utf8 = plugins_utf8.c_str();
    Host host(fake.api, dir); CHECK(host.start()); fake.frame();
    auto* service = host.approval_v3_service();
    const auto pending = [&] {
        bsx_lua_pending_approval_v2 rows[4]{};
        std::map<std::string, std::string> out;
        const auto count = service->list_pending(service->context, rows, 4);
        CHECK(count <= 4);
        for (size_t i = 0; i < count; ++i) out[rows[i].folder] = rows[i].sha256;
        return out;
    };
    const auto approved = [&](const std::string& folder) {
        bsx_lua_approved_script_v1 rows[4]{};
        const auto count = service->list_approved(service->context, rows, 4);
        for (size_t i = 0; i < count && i < 4; ++i) if (folder == rows[i].folder) return true;
        return false;
    };
    const auto state = [&](const std::string& folder) {
        for (const auto& s : host.status()) if (s.folder == folder) return s.state;
        return std::string("missing");
    };
    const auto before = pending();
    CHECK(before.size() == 4);
    uint8_t restart = 0; char err[256]{};
    for (const char* folder : {"works", "breaks", "deep"})
        CHECK(service->approve(service->context, folder, before.at(folder).c_str(), 0, &restart, err, sizeof err) == BSX_OK);
    CHECK(service->approve(service->context, "refused", std::string(64, '0').c_str(), 0, &restart, err, sizeof err) != BSX_OK);
    CHECK(std::string(err).find("changed since load") != std::string::npos);
    CHECK(pending() == before && !approved("works") && !approved("breaks")); // queued, not reloaded
    fake.frame();
    const auto after = pending();
    CHECK(after.size() == 1 && after.count("refused") && !approved("refused"));
    CHECK(approved("works") && state("works") == "on");
    CHECK(approved("breaks") && state("breaks").rfind("off: ", 0) == 0 && state("breaks").find("boom at load") != std::string::npos);
    // A long traceback fills the status field before the state, so the overlay takes the state from the reason.
    auto* rows = host.script_status_service();
    uint32_t count = 0, deep = 0; bsx_status_row_v1 row{};
    CHECK(rows->count(rows->context, &count) == BSX_OK);
    for (uint32_t i = 0; i < count; ++i) {
        CHECK(rows->at(rows->context, i, &row) == BSX_OK);
        if (std::string(row.file) != "scripts/deep") continue;
        ++deep;
        CHECK(std::string(row.status).size() == sizeof row.status - 1 && std::string(row.status).find("; off:") == std::string::npos);
        CHECK(row.reason == state("deep") && std::string(row.reason).rfind("off: ", 0) == 0);
    }
    CHECK(deep == 1);
}
void changes_permissions(const fs::path& root) {
    approval_outcomes(root);
    // Independent Python hashlib vector for the documented length-prefixed format.
    CHECK(changes_fingerprint({{"a", "bc"}, {"ab", "c"}}) ==
          "c1a2fece94a87eb44747fa8618accf5ea6c2cee0aac14606c103317b5fe63523");
    // Adding runtime data must not tip an otherwise valid static-entry limit.
    const auto bounded = root / "snapshot-limit";
    for (unsigned i = 0; i < 1024; ++i) put(bounded / (std::to_string(i) + ".txt"), "");
    Directory checked(bounded);
    const auto before_data = changes_fingerprint(checked.changes_snapshot());
    put(bounded / "data/result.txt", "mutable");
    CHECK(changes_fingerprint(checked.changes_snapshot()) == before_data);
    put(bounded / "extra.txt", "");
    bool bounded_out = false;
    try { checked.changes_snapshot(); } catch (const std::exception&) { bounded_out = true; }
    CHECK(bounded_out);
    CHECK(!parse_manifest(manifest).changes);
    CHECK(parse_manifest(changes_manifest).changes);
    for (const char* invalid : {R"({"name":"x","version":"1","lua_api":3,"changes":1})",
                               R"({"name":"x","version":"1","lua_api":2,"changes":true})",
                               R"({"name":"x","version":"1","lua_api":3,"changes":true,"changes":false})"}) {
        bool refused = false; try { parse_manifest(invalid); } catch (...) { refused = true; } CHECK(refused);
    }
    ChangeFixture data;
    const std::string source = R"lua(
        assert(type(game.stats) == 'table' and type(game.stats.read) == 'function')
        assert((game.request ~= nil) == (game.stats.add ~= nil))
        if game.stats.add then
            assert(type(game.stats.add) == 'function' and game.stats.set == nil)
            assert(game.stats(game.player()))
            -- Approval covers the static files: no code from anywhere else.
            local ok, err = pcall(load, 'return 1')
            assert(not ok and tostring(err):find('load is off', 1, true))
            assert(not pcall(loadstring, 'return 1'))
            bsx.log('approved')
        else
            assert(game.stats.add == nil)
            assert(load('return 1')() == 1)
            bsx.log('read-only still running')
        end
        bsx.on('frame', function() bsx.log('read-only frame') end)
    )lua";
    for (const std::string mode : {"off", "on", "no-manifest", "no-hash", "mismatch", "data", "copied-name", "bad-snapshot", "case"}) {
        const auto dir = root / mode;
        auto json = changes_manifest;
        if (mode == "no-manifest") json.replace(json.find("\"changes\":true"), 14, "\"changes\":false");
        script(dir, "change", source, json);
        if (mode == "case") {
            fs::rename(dir / "change/main.lua", dir / "change/MAIN.LUA");
            fs::rename(dir / "change/script.json", dir / "change/SCRIPT.JSON");
        }
        Fake fake;
        if (mode != "off") approve(fake, dir, "change");
        if (mode == "no-hash") fake.strings.clear();
        if (mode == "mismatch") put(dir / "change/notes.txt", "new static file");
        if (mode == "bad-snapshot") put(dir / "change/too-big.dat", std::string(8 * 1024 * 1024, 'x'));
        if (mode == "data") put(dir / "change/data/counter.txt", "mutable output");
        if (mode == "copied-name") { fake.settings.clear(); fake.settings["Changes/OtherFolder"] = 1; }
        Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame();
        const bool allowed = mode == "on" || mode == "data" || mode == "case";
        CHECK(fake.logged(allowed ? "] approved" : "read-only still running"));
        CHECK(fake.logged("read-only frame") && data.calls == 0);
        if (allowed || mode == "no-manifest") on(host);
        else CHECK(host.status()[0].state.find("on (read-only:") == 0 && host.summary().find("read-only:") != std::string::npos);
    }
    const auto dir = root / "reload";
    script(dir, "change", source, changes_manifest);
    put(dir / "change/nested/helper.lua", "-- first\n");
    Fake fake; approve(fake, dir, "change");
    Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
    CHECK(HostTestAccess::wrong_change_thread(host) && data.calls == 0);
    put(dir / "change/nested/helper.lua", "-- second\n");
    HostTestAccess::settle(host, "change"); fake.frame(2);
    CHECK(fake.logged("read-only still running") && host.status()[0].state.find("hash missing or mismatched") != std::string::npos);
}
void changes_native(const fs::path& root) {
    ChangeFixture data;
    script(root, "change", R"lua(
        bsx.on('frame', function()
            for _, bad in ipairs({-1, 1, 0.5, '0', math.huge, 0/0}) do assert(game.stats.add(bad, 1000) == nil) end
            for _, bad in ipairs({0, 1.5, '1000', math.huge, -math.huge, 0/0, 1000001, -1000001}) do
                local n, why = game.stats.add(0, bad); assert(n == nil and string.find(why, 'delta', 1, true))
            end
            for _, delta in ipairs({5000, -5000, 1000000, -1000000}) do
                local n, why = game.stats.add(0, delta)
                assert(n == nil and why == 'stat request semantics and FRAME calling context are not verified')
            end
            bsx.log('refused without native calls')
        end)
    )lua", changes_manifest);
    Fake fake; approve(fake, root, "change");
    Host host(fake.api, root, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
    CHECK(data.calls == 0 && data.clocks == 0 && HostTestAccess::wrong_change_thread(host));
    // Even invalid game pointers/targets cannot be touched by the refused helper.
    data.global = 1; data.addresses["GameTime::Now"].value = 1;
    data.addresses["StatusComponent::ApplyStatDelta"].value = 1;
    fake.frame(2); on(host); CHECK(fake.logged("refused without native calls") && data.calls == 0 && data.clocks == 0);

    // Exercise the retained diagnostic leaf through a TEST-ONLY C++ binding.
    // No live script or production configuration can enable this probe.
    for (int fault = 0; fault <= 9; ++fault) {
        const auto dir = root / ("fault" + std::to_string(fault));
        ChangeFixture target; target.fault = fault;
        script(dir, "change", R"lua(
            bsx.on('frame', function(e)
                if e.frame == 1 then return end
                local ok, n, why = pcall(native_probe)
                assert(ok)
                if n then bsx.log('native probe success') else
                    assert(type(why) == 'string'); bsx.log(why)
                    assert(native_probe() == nil) -- poisoning survives Lua pcall
                end
            end)
        )lua", changes_manifest);
        script(dir, "safe", "bsx.on('frame', function() bsx.log('safe continues') end)");
        Fake f; approve(f, dir, "change"); Host h(f.api, dir, target.requirements()); CHECK(h.start()); f.frame();
        StatChange call{reinterpret_cast<std::uintptr_t>(&ChangeFixture::clock),
            reinterpret_cast<std::uintptr_t>(&ChangeFixture::apply), ChangeFixture::at(target.stats), 5000, 125000};
        HostTestAccess::install_native_probe(h, call); f.frame(2);
        if (!fault) {
            on(h, 2); CHECK(call.result == 130000 && target.calls == 1 && target.clocks == 1);
            const auto& a = target.arguments;
            CHECK(a[0] == call.container && a[1] == 0 && a[2] == ChangeFixture::timestamp && a[3] == 5000);
            CHECK(a[4] == 0 && a[5] == 0 && a[6] == 0 && a[7] == 0x13 && a[8] == 0x0a && a[9] == 0 && a[10] != 0);
            continue;
        }
        const auto state = h.status()[0].state;
        CHECK(state.find("off: native stat change") != std::string::npos);
        if (fault == 2) CHECK(state.find("C++ exception during apply") != std::string::npos);
        else {
            CHECK(state.find(fault == 5 ? "during clock at " : "during apply at ") != std::string::npos);
            CHECK(state.find("; tid=" + std::to_string(GetCurrentThreadId())) != std::string::npos);
            if (fault == 4) CHECK(state.find("at 0x1 (module unavailable); access=execute type=8 address=0x1") != std::string::npos);
            else CHECK(state.find("+0x") != std::string::npos);
            if (fault == 1 || fault == 5) CHECK(state.find("access=write type=1 address=0x1") != std::string::npos);
            if (fault == 3) CHECK(state.find("access=read type=0 address=0x1") != std::string::npos);
            if (fault == 6 || fault == 8) CHECK(state.find("access=unavailable") != std::string::npos);
            if (fault == 7) CHECK(state.find("access=read type=0 address=0x1234; in_page_status=0xC0000185") != std::string::npos);
            if (fault == 9) CHECK(state.find("access=unknown type=7 address=0x5678") != std::string::npos);
        }
        CHECK(target.calls == (fault == 5 ? 0u : 1u) && target.clocks == 1 && f.logged("safe continues"));
        f.frame(3); CHECK(target.calls == (fault == 5 ? 0u : 1u) && target.clocks == 1);
    }
}
void heal_examples(const fs::path& root) {
    for (const std::string mode : {"on", "off", "no-event", "commands"}) {
        const auto dir = root / mode;
        fs::create_directories(dir);
        fs::copy(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "heal_on_load", dir / "heal_on_load", fs::copy_options::recursive);
        ChangeFixture data; Fake f;
        if (mode != "off") approve(f, dir, "heal_on_load");
        if (mode == "no-event") f.unavailable = BSX_EVENT_WORLD_READY;
        Limits limits; limits.server_commands = mode == "commands";
        auto req = data.requirements();
        req.queue_stat_add = [](void*, uint32_t id, int64_t delta, std::string&) {
            ++ChangeFixture::active->queued;
            return id == 0 && delta == 5000;
        };
        Host h(f.api, dir, req, limits); CHECK(h.start()); f.frame();
        CHECK(h.status()[0].state.find("on") == 0 && data.calls == 0);
        bsx_world_ready_event loaded{sizeof loaded, 1, nullptr, 0, 0};
        f.send(BSX_EVENT_WORLD_READY, &loaded); f.frame(2);
        CHECK(!f.logged("heal_on_load: read-only") && !f.logged("heal_on_load: refused"));
        loaded.follows_save = 1;
        ++loaded.generation;
        f.send(BSX_EVENT_WORLD_READY, &loaded); f.frame(3);
        if (mode == "on") CHECK(data.calls == 0 && data.clocks == 0 && f.logged("refused: stat request semantics and FRAME calling context are not verified"));
        else if (mode == "off") CHECK(data.calls == 0 && f.logged("read-only; HP before=125000"));
        else if (mode == "commands") CHECK(f.logged("queued +5 HP") && f.logged("application unconfirmed"));
        else CHECK(data.calls == 0 && f.logged("WORLD_READY unavailable"));
        f.send(BSX_EVENT_WORLD_READY, &loaded); f.frame(4);
        CHECK(data.calls == 0 && data.clocks == 0 && data.queued == (mode == "commands" ? 1u : 0u));
        CHECK(h.status()[0].state.find("on") == 0);
    }
}
