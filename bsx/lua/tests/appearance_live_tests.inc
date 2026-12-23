// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// The readers of appearance_live.hpp on made-up memory, then game.appearance and appearance_ready in the real host.
void appearance_reader_test() {
    namespace al = appearance_live;
    static_assert(sizeof(std::uintptr_t) == 8);
    std::vector<unsigned char> memory(0x20000);
    constexpr std::uintptr_t base = 0x100000;
    const auto put = [&](std::uintptr_t at, auto value) {
        CHECK(at >= base && at - base + sizeof value <= memory.size());
        std::memcpy(&memory[at - base], &value, sizeof value);
    };
    const auto ptr = [&](std::uintptr_t at, std::uintptr_t value) { put(at, value); };
    const auto read = [&](std::uintptr_t at, auto& value) noexcept {
        if (at < base || at - base + sizeof value > memory.size()) return false;
        std::memcpy(&value, &memory[at - base], sizeof value);
        return true;
    };
    al::Layout l{0x68, 0x20, 0x40, 0x100000, {0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17}};
    const auto at = [&](unsigned slot) { return base + slot * 0x1000ULL; };
    const auto actor = at(1), components = at(2), status = at(3), control = at(4), wrapper = at(5), controller = at(6);
    ptr(actor, l.vt.normal);
    ptr(actor + 0x68, components);
    ptr(components + 0x20, status); ptr(status, l.vt.status); ptr(status + 8, actor);
    ptr(components + 0x40, control); ptr(control, l.vt.control); ptr(control + 8, actor);
    ptr(control + 0xB8, wrapper); ptr(wrapper + 0x20, controller); ptr(controller, l.vt.controller);
    al::Paths p;
    CHECK(al::find(l, actor, p, read) == nullptr && p.controller == controller && p.status == status);
    ptr(status + 8, actor + 8); // a component of somebody else
    CHECK(al::find(l, actor, p, read) != nullptr);
    ptr(status + 8, actor);
    ptr(actor, 0x99);
    CHECK(al::find(l, actor, p, read) != nullptr);
    ptr(actor, l.vt.child);
    CHECK(al::find(l, actor, p, read) == nullptr);

    // Definitions, the controller's arrays and the stored look.
    const auto mesh_defs = at(7), param_defs = at(8), rows = at(9), param_rows = at(10), arrays = at(0x15), stored = at(0x16);
    ptr(controller + 0x128, mesh_defs); ptr(controller + 0x130, param_defs);
    ptr(mesh_defs + 0x48, rows); put(mesh_defs + 0x50, uint32_t{16});
    for (uint32_t i = 0; i < 16; ++i) put(rows + i * 0xC0 + 0xB8, uint32_t{10 + i});
    ptr(param_defs + 0x48, param_rows); put(param_defs + 0x50, uint32_t{64});
    for (uint32_t i = 0; i < 64; ++i) {
        put(param_rows + i * 0xB0 + 0x7C, std::array<uint8_t, 3>{1, 100, 50});
        put(param_rows + i * 0xB0 + 0x80, uint32_t{i == 63 ? 7u : 2u});
    }
    AppearanceLook look;
    CHECK(al::sample(l, p, look, read) != nullptr); // nothing has set the look yet
    ptr(status + 0x3B0, stored);
    ptr(stored, arrays); put(stored + 8, uint32_t{16});
    ptr(stored + 0x10, arrays + 0x100); put(stored + 0x18, uint32_t{250});
    put(stored + 0x20, uint32_t{3});
    put(arrays + 1, uint8_t{9});
    put(arrays + 0x100 + 63, uint8_t{53});
    CHECK(al::sample(l, p, look, read) == nullptr); // before any barber visit: the look the character came with
    CHECK(look.mesh[1] == 9 && look.params[63] == 53 && look.param_count == 64 && look.mesh_options[1] == 11);
    CHECK(look.version == 7); // the newest row's version, not the look's own 3
    ptr(controller + 0xA0, arrays + 0x400); put(controller + 0xA8, uint32_t{16});
    put(arrays + 0x401, uint8_t{4});
    CHECK(al::sample(l, p, look, read) == nullptr && look.mesh[1] == 4 && look.params[63] == 53);

    // A row that picks from a list: its real maximum is the list's last choice, not the row's 100.
    const auto manager = at(0x1C), lists = manager + 0x100, list_rows = manager + 0x200;
    const auto pick = [&](uint32_t row, uint8_t list, uint8_t kind) {
        put(param_rows + row * 0xB0 + 0x7F, list); put(param_rows + row * 0xB0 + 0xA4, kind);
    };
    pick(5, 1, 1); pick(6, 0, 2); pick(7, 2, 1); pick(8, 0xFF, 2);
    CHECK(al::sample(l, p, look, read) != nullptr); // the lists are not loaded
    ptr(base, manager); ptr(manager + 8, lists);
    ptr(lists + 0x50, list_rows); put(lists + 0x58, uint32_t{2}); put(list_rows + 16 + 8, uint32_t{12});
    ptr(lists + 0x40, list_rows + 0x80); put(lists + 0x48, uint32_t{1}); put(list_rows + 0x80 + 8, uint32_t{4});
    CHECK(al::sample(l, p, look, read) == nullptr && look.param_max[4] == 100 && look.param_max[5] == 11 &&
          look.param_max[6] == 3 && look.param_max[7] == 0 && look.param_max[8] == 0);

    AppearanceLookChange change;
    change.mesh[1] = 10; change.params[2] = 77;
    std::string error;
    CHECK(!al::refused(look, change, error));
    const auto record = al::record_with(look, change);
    CHECK(record.version == 7 && record.mesh[1] == 10 && record.params[2] == 77 && record.params[63] == 53);
    unsigned char raw[sizeof record];
    std::memcpy(raw, &record, sizeof raw);
    CHECK(raw[0] == 7 && raw[6] == 10 && raw[0x15 + 63] == 53);
    change.mesh[1] = 11;
    CHECK(al::refused(look, change, error) && error.find("head has choices 0 to 10") != std::string::npos);
    change.mesh[1] = 255; change.params[64] = 1;
    CHECK(al::refused(look, change, error) && error.find("params[64]") != std::string::npos);

    // The part set, a part that is being removed, and the material of a slot.
    const auto handle = at(0x17), ref = handle + 0x100, scene = handle + 0x200, set = handle + 0x400, list = handle + 0x500;
    CHECK(al::ready(p, read) != nullptr);
    ptr(control + 0x130, handle); ptr(handle, ref); ptr(ref + 8, scene); ptr(scene + 0xB0, set);
    ptr(controller + 0x60, ref);
    CHECK(al::ready(p, read) == nullptr);
    put(scene + 0x15, uint8_t{1});
    CHECK(al::ready(p, read) != nullptr);
    put(scene + 0x15, uint8_t{0});
    std::uintptr_t found_set = 0;
    CHECK(al::part_set(control, found_set, read) && found_set == set);
    ptr(set + 0x58, list); put(set + 0x60, uint32_t{2});
    const auto entry = at(0x18), mesh = entry + 0x400, mesh_ref = entry + 0x200, slots = at(0x19), old_entry = entry + 0x100;
    put(list, uint32_t{101}); ptr(list + 8, entry);
    put(list + 16, uint32_t{102}); ptr(list + 24, old_entry); ptr(old_entry + 0x78, 1); // not shown
    ptr(entry + 0x28, mesh_ref); ptr(mesh_ref + 8, mesh + 0x28); ptr(mesh, l.vt.skinned_mesh); ptr(mesh + 0xB8, slots);
    put(slots + 0xA0, uint32_t{2});
    const auto materials = slots + 0x200, material = slots + 0x300, other = slots + 0x400, resource = at(0x1A), color = at(0x1B);
    ptr(slots + 0x40, materials); ptr(materials, material); ptr(materials + 8, material);
    std::vector<al::Part> parts;
    CHECK(al::each_part(l, set, read, [&](const al::Part& part) noexcept { parts.push_back(part); }));
    CHECK(parts.size() == 1 && parts[0].name == 101 && parts[0].mesh == mesh && parts[0].slots == slots && parts[0].materials == 2);
    std::uintptr_t got = 0;
    CHECK(al::slot_material(parts[0], 1, got, read) && got == material && !al::slot_material(parts[0], 2, got, read));
    ptr(slots + 0x50, materials + 0x40); put(slots + 0x58, uint32_t{1}); ptr(materials + 0x40, other);
    CHECK(al::slot_material(parts[0], 0, got, read) && got == other);
    CHECK(al::slot_material(parts[0], 1, got, read) && got == material);

    // A colour in the material itself hides one of the same name in its base; a number parameter is no colour.
    ptr(material + 0x18, resource + 0x28);
    ptr(resource + 0x78, resource + 0x200); put(resource + 0x80, uint32_t{2});
    ptr(resource + 0x200, color); ptr(resource + 0x208, color + 0x40);
    ptr(color, l.vt.color); put(color + 0x28, uint32_t{201}); put(color + 0x30, uint32_t{0xFF102030u});
    ptr(color + 0x40, 0x99); put(color + 0x68, uint32_t{202});
    const auto shared = resource + 0x300, parent = resource + 0x400;
    ptr(resource + 0x140, shared); ptr(shared + 0x38, parent + 0x28);
    ptr(parent + 0x78, parent + 0x200); put(parent + 0x80, uint32_t{1}); ptr(parent + 0x200, color + 0x80);
    ptr(color + 0x80, l.vt.color); put(color + 0xA8, uint32_t{203}); put(color + 0xB0, uint32_t{0x80FFFFFFu});
    std::vector<std::pair<uint32_t, uint32_t>> colors;
    al::each_color(l, material, read, [&](uint32_t key, uint32_t argb) noexcept { colors.emplace_back(key, argb); });
    CHECK(colors.size() == 2 && colors[0] == std::make_pair(201u, 0xFF102030u) && colors[1] == std::make_pair(203u, 0x80FFFFFFu));

    // Code that doesn't look like the game's: nothing is used.
    CHECK(!al::verify_look(l, {base, base, base, base}, [](std::uintptr_t, std::size_t) { return al::Bytes{}; }));
    CHECK(!al::choices_cell({base, base, base, base}, [](std::uintptr_t, std::size_t n) { return al::Bytes(n); }));
    CHECK(!al::verify_materials(l, {base, base, base}, [](std::uintptr_t, std::size_t n) { return al::Bytes(n); }));
}

MockLook& appearance_mock(void*) { static MockLook m; return m; }

void appearance_live_test(const fs::path& root) {
    appearance_reader_test();
    auto& mock = appearance_mock(nullptr);
    mock = {};
    const auto dir = root / "scripts";
    script(dir, "look", R"lua(
        assert(game.appearance.state and game.appearance.apply and game.appearance.set_mesh_part)
        local events = 0
        bsx.on("appearance_ready", function(e)
            events = events + 1
            bsx.log("READY " .. events .. " " .. e.reason .. " " .. table.concat(e.parts, ",") .. " " .. e.actor_key)
        end)
        bsx.on("world_ready", function()
            local s = assert(game.appearance.state())
            if s.mesh.head.value == 144 then return end -- the second load
            assert(s.ready and s.actor_key == 1001 and s.param_count == 120)
            assert(s.mesh.head.value == 1 and s.mesh.head.options == 160 and s.mesh[1].name == "head" and s.mesh.hair.part == 2)
            assert(s.params[0] == 50 and s.params[119] == 50 and s.params[120] == nil and s.param_max[3] == 100)

            local r = assert(game.appearance.apply{ mesh = { head = 144 }, params = { [63] = 53, [64] = 200 } })
            assert(r.mesh.head.asked == 144 and r.mesh.head.worn == 144)
            assert(r.params[63].worn == 53 and r.params[64].asked == 200 and r.params[64].worn == 100)
            local busy, why = game.appearance.apply{ mesh = { head = 3 } }
            assert(busy == nil and why:find("still loading"))
            local s2 = assert(game.appearance.state())
            assert(not s2.ready and s2.reason:find("still loading") and s2.mesh.head.value == 144)

            for _, bad in ipairs{ {}, { mesh = { nose = 1 } }, { mesh = { head = 1.5 } }, { params = { [250] = 1 } },
                                  { mesh = { head = 256 } }, { colour = {} }, { mesh = 4 } } do
                local none, text = game.appearance.apply(bad)
                assert(none == nil and type(text) == "string")
            end
            local none, text = game.appearance.set_mesh_part("head", 200)
            assert(none == nil and text:find("head has choices 0 to 159"))
            none, text = game.appearance.set_decoration(130, 1)
            assert(none == nil and text:find("does not exist"))
            bsx.log("STATE OK")
        end)
    )lua", R"({"name":"Look","version":"1","lua_api":10,"changes":true,"uses":["server_commands"]})");
    script(dir, "second", R"lua(
        local handle
        bsx.on("appearance_ready", function(e)
            if e.reason == "equipment" then
                assert(handle:active() and handle:stop() and not handle:active())
                bsx.log("COLOR STOPPED")
            end
            if handle then return end
            assert(game.appearance.set_mesh_part("hair", 7) and game.appearance.set_decoration(63, 60, 1))
            assert(game.appearance.state().mesh.hair.value == 2) -- nothing changes before rebuild
            local ok, r = game.appearance.rebuild()
            assert(ok == true and r.mesh.hair.worn == 7 and r.params[63].worn == 60)

            local parts = assert(game.appearance.part_materials())
            assert(#parts == 3 and parts[1].name == "mock_head_part" and parts[1].materials[2].name == "mock_eye")
            assert(parts[1].materials[2].colors._irisColor == "#336699ff")
            handle = assert(game.appearance.set_material_color("mock_hair_part", 1, "_hairColor", "#ff0000"))
            assert(handle:active())
            local none, why = game.appearance.set_material_color("mock_hair_part", 2, "_hairColor", "#ff0000")
            assert(none == nil and why:find("part_materials"))
            assert(not game.appearance.set_material_color("mock_hair_part", 1, "_hairColor", "red"))
            assert(not game.appearance.set_material_color("mock_hair_part", 0, "_hairColor", "#ff0000"))
            bsx.log("SECOND OK")
        end)
    )lua", R"({"name":"Second","version":"1","lua_api":10,"changes":true,"uses":["server_commands"]})");
    script(dir, "reader", R"lua(
        assert(game.appearance.state and game.appearance.part_materials)
        assert(game.appearance.apply == nil and game.appearance.set_mesh_part == nil and game.appearance.set_material_color == nil)
        bsx.log("READER OK")
    )lua", R"({"name":"Reader","version":"1","lua_api":10})");
    script(dir, "api9", R"lua(
        assert(game.appearance.state == nil and game.appearance.set_decoration ~= nil and game.appearance.apply == nil)
        assert(not pcall(bsx.on, "appearance_ready", function() end))
        bsx.log("API9 OK")
    )lua", R"({"name":"Old","version":"1","lua_api":9,"changes":true,"uses":["server_commands"]})");

    ServerCommandsFixture fix;
    auto reqs = fix.requirements();
    use_mock_look<appearance_mock>(reqs);
    Fake fake;
    fake.settings["ServerCommands"] = 1;
    fake.settings["HotReload"] = 0;
    for (const char* name : {"look", "second", "api9"}) approve(fake, dir, name);
    Host host(fake.api, dir, reqs, configured_limits(fake.api));
    CHECK(host.start());
    uint64_t frame = 0;
    const auto run = [&](int ms) {
        for (int i = 0; i < ms / 10; ++i) { fake.frame(++frame); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    };
    const auto color = [&] { return mock.color(102, 0, 203)->now; };
    fake.frame(++frame);
    bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
    fake.send(BSX_EVENT_WORLD_READY, &wr);
    fake.frame(++frame);
    if (!fake.logged("STATE OK")) for (const auto& msg : fake.logs) std::cerr << msg << '\n';
    CHECK(fake.logged("STATE OK") && fake.logged("READER OK") && fake.logged("API9 OK"));
    CHECK(mock.applies == 1);
    CHECK(!fake.logged("READY 1")); // the head is still loading

    run(1500);
    if (!fake.logged("SECOND OK") || !fake.logged("READY 2")) for (const auto& msg : fake.logs) std::cerr << msg << '\n';
    CHECK(fake.logged("READY 1 load mock_head_part,mock_hair_part,mock_chest_part 1001"));
    CHECK(fake.logged("SECOND OK") && fake.logged("READY 2 customization mock_hair_part 1001") && !fake.logged("READY 3"));
    CHECK(mock.look.mesh[2] == 7 && mock.look.params[63] == 60 && color() == 0xFFFF0000u);
    const auto writes = mock.writes;
    run(150);
    CHECK(mock.writes == writes); // the colour is there: nothing is written

    // A new part brings its own colour: the script's one goes on again, and the new one is what comes back.
    mock.color(102, 0, 203)->now = 0xFF010203u;
    run(150);
    CHECK(color() == 0xFFFF0000u);
    CHECK(HostTestAccess::set_paused(host, "second", true));
    CHECK(mock.look.mesh[2] == 2 && mock.look.params[63] == 53); // `look` still wants 53
    run(200);
    CHECK(color() == 0xFF010203u);
    CHECK(HostTestAccess::set_paused(host, "second", false));
    run(200);
    CHECK(mock.look.mesh[2] == 7 && mock.look.params[63] == 60 && color() == 0xFFFF0000u);

    // A change of the player's own stays when the script stops.
    mock.look.mesh[1] = 5;
    CHECK(HostTestAccess::set_paused(host, "look", true));
    CHECK(mock.look.mesh[1] == 5 && mock.look.params[63] == 60 && mock.look.params[64] == 50);
    CHECK(HostTestAccess::set_paused(host, "look", false));
    CHECK(mock.look.mesh[1] == 5 && mock.look.params[64] == 100);

    // While parts load nothing can be put back; it is tried again.
    mock.loading = 3;
    CHECK(HostTestAccess::set_paused(host, "look", true));
    CHECK(mock.look.params[64] == 100);
    run(900);
    CHECK(mock.look.params[64] == 50);
    CHECK(HostTestAccess::set_paused(host, "look", false));

    // Another save, then new armour, then another character.
    const auto count = [&](const char* text) {
        return std::count_if(fake.logs.begin(), fake.logs.end(), [&](const auto& line) { return line.find(text) != std::string::npos; });
    };
    fake.send(BSX_EVENT_SAVE_LOAD);
    fake.frame(++frame);
    mock.look.mesh[1] = 144;
    mock.color(102, 0, 203)->now = 0xFF010203u; // loaded again
    fake.send(BSX_EVENT_WORLD_READY, &wr);
    run(500);
    CHECK(count(" load mock_head_part") == 2);
    HostTestAccess::set_paused(host, "look", true);
    CHECK(count("READY") >= 3);
    HostTestAccess::set_paused(host, "look", false);
    mock.parts[2].token += 0x100;
    run(400);
    CHECK(count(" equipment mock_chest_part 1001") == 1 && count("COLOR STOPPED") == 1);
    CHECK(color() == 0xFF010203u);
    mock.look.actor = 0x2000;
    mock.look.actor_key = 1002;
    run(400);
    CHECK(count(" character mock_head_part,mock_hair_part,mock_chest_part 1002") == 1);

    std::string bad;
    for (const auto& line : fake.logs) if (line.find("last error") != std::string::npos || line.find("assertion") != std::string::npos) bad = line;
    if (!bad.empty()) std::cerr << bad << '\n';
    CHECK(bad.empty());
}
