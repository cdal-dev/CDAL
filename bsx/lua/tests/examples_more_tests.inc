// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// These run the shipped scripts and manifests unchanged against synthetic objects.
std::size_t example_log_count(const Fake& fake, const std::string& text) {
    return std::count_if(fake.logs.begin(), fake.logs.end(), [&](const auto& line) {
        return line.find(text) != std::string::npos;
    });
}
void copy_example(const fs::path& root, const char* name) {
    fs::create_directories(root);
    fs::copy(fs::u8path(BSX_LUA_EXAMPLES_DIR) / name, root / name, fs::copy_options::recursive);
}
void check_example_manifest(const char* folder, std::vector<std::string> expected) {
    std::ifstream in(fs::u8path(BSX_LUA_EXAMPLES_DIR) / folder / "script.json", std::ios::binary);
    CHECK(bool(in));
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto actual = parse_manifest(text);
    CHECK(actual.lua_api == 3 && !actual.changes && !actual.native);
    CHECK(actual.plugins.empty() && actual.packs.empty());
    std::sort(actual.ids.begin(), actual.ids.end()); std::sort(expected.begin(), expected.end());
    CHECK(actual.ids == expected);
}

// The real host still registers, queues and delivers the callback; this service
// supplies the native registration endpoint and lets the test fire its token.
struct ExampleHotkeys {
    bsx_event_fn fn = nullptr;
    void* user = nullptr;
    uint32_t key = 0, modifiers = 0;
    unsigned removed = 0;
    bsx_hotkeys_service_v1 api{sizeof(bsx_hotkeys_service_v1), 1,
        [](bsx_plugin* self, uint32_t key, uint32_t modifiers, bsx_event_fn fn,
           void* user, const char*, uint64_t* token) {
            auto& fake = *reinterpret_cast<Fake*>(self);
            auto& service = *static_cast<ExampleHotkeys*>(fake.services.at("example-hotkeys-state"));
            service.key = key; service.modifiers = modifiers; service.fn = fn; service.user = user;
            *token = 1; return BSX_OK;
        },
        [](bsx_plugin* self, uint64_t token) {
            auto& fake = *reinterpret_cast<Fake*>(self);
            auto& service = *static_cast<ExampleHotkeys*>(fake.services.at("example-hotkeys-state"));
            CHECK(token == 1); ++service.removed; return BSX_OK;
        }};
    void attach(Fake& fake) {
        fake.services["example-hotkeys-state"] = this;
        fake.services[BSX_HOTKEYS_SERVICE] = &api;
    }
    void press() const {
        CHECK(fn);
        bsx_key_event event{sizeof event, key, 0, 1, 0, modifiers, 1, 0};
        fn(BSX_EVENT_KEY, &event, user);
    }
};

void item_tracker_example(const fs::path& root) {
    copy_example(root, "item_tracker");
    put(root / "item_tracker/settings.ini", "[ItemTracker]\nItemRow=1980\nIntervalMs=5000\n");
    ReadFixture data;
    Fake fake; Host host(fake.api, root, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
    CHECK(HostTestAccess::timers(host) == 1);
    CHECK(HostTestAccess::timer_between(host, "item_tracker", 3000, 5000));
    bsx_save_loaded_event loaded{sizeof loaded, 108, 1, 5, nullptr};
    bsx_equipment_applied_event equip{}; equip.struct_size = sizeof equip;
    fake.send(BSX_EVENT_SAVE_LOADED, &loaded); fake.frame(2);
    CHECK(fake.logged("item tracker: row 1980 (Money_Copper) count 7"));
    fake.send(BSX_EVENT_EQUIP_APPLIED, &equip); fake.frame(3);
    CHECK(example_log_count(fake, "item tracker: row ") == 1); // unchanged counts stay quiet
    data.set(data.slots0, 0x10, int64_t(5));
    fake.send(BSX_EVENT_EQUIP_APPLIED, &equip); fake.frame(4);
    CHECK(fake.logged("item tracker: row 1980 (Money_Copper) count 9"));
    data.set(data.slots1, 0x10, int64_t(1));
    fake.send(BSX_EVENT_UNEQUIP_APPLIED, &equip); fake.frame(5);
    CHECK(fake.logged("item tracker: row 1980 (Money_Copper) count 6"));
    data.global = 0;
    fake.send(BSX_EVENT_EQUIP_APPLIED, &equip); fake.frame(6);
    fake.send(BSX_EVENT_EQUIP_APPLIED, &equip); fake.frame(7);
    CHECK(example_log_count(fake, "count unavailable (no world yet)") == 1);
    data.global = data.at(data.read_world); data.item_rows[1980] = 0;
    data.set(data.slots1, 0x10, int64_t(2));
    fake.send(BSX_EVENT_EQUIP_APPLIED, &equip); fake.frame(8);
    CHECK(fake.logged("item tracker: row 1980 (name unavailable:"));
    CHECK(fake.logged("not loaded) count 7"));
    data.item_rows[1980] = data.at(data.item_row);
    data.set(data.slots1, 0x10, int64_t(3));
    HostTestAccess::expire_timers(host, "item_tracker"); fake.frame(9); fake.frame(10); on(host);
    CHECK(fake.logged("item tracker: row 1980 (Money_Copper) count 8"));
    CHECK(HostTestAccess::timers(host) == 1);

    // The user can choose a different row and interval without editing the script.
    const auto configured = root / "configured"; copy_example(configured, "item_tracker");
    put(configured / "item_tracker/settings.ini", "[ItemTracker]\nItemRow=0\nIntervalMs=2000\n");
    ReadFixture custom; custom.item_rows[0] = custom.at(custom.item_row);
    Fake configured_fake; Host configured_host(configured_fake.api, configured, custom.requirements());
    CHECK(configured_host.start()); configured_fake.frame(); on(configured_host);
    CHECK(HostTestAccess::timer_between(configured_host, "item_tracker", 500, 2000));
    configured_fake.send(BSX_EVENT_SAVE_LOADED, &loaded); configured_fake.frame(2);
    CHECK(configured_fake.logged("item tracker: row 0 (Money_Copper) count 0"));
}

void clock_log_example(const fs::path& root) {
    {
        const auto dir = root / "hotkey"; copy_example(dir, "clock_log");
        ReadFixture data; ExampleHotkeys keys; Fake fake; keys.attach(fake);
        {
            Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
            CHECK(keys.key == 0x76 && keys.modifiers == BSX_KEY_MOD_CTRL); // Ctrl+F7
            CHECK(HostTestAccess::timers(host) == 0);
            keys.press(); fake.frame(2); on(host);
            CHECK(fake.logged("clock log: day 8, time 12:34:56.789"));
            CHECK(fake.logged("clock log: raw rain base 0.25, raw snow base 0.5"));
            data.field_time[1] = 24; data.set(data.weather, 0x60, std::uintptr_t(0));
            keys.press(); fake.frame(3); on(host);
            CHECK(fake.logged("clock log: time unavailable (invalid field time fields)"));
            CHECK(fake.logged("clock log: weather unavailable ("));
        }
        CHECK(keys.removed == 1);
    }
    {
        const auto dir = root / "fallback"; copy_example(dir, "clock_log");
        ReadFixture data; Fake fake; Host host(fake.api, dir, data.requirements());
        CHECK(host.start()); fake.frame(); on(host);
        CHECK(fake.logged("hotkey unavailable (") && fake.logged("BSX.Hotkeys/1 unavailable"));
        CHECK(HostTestAccess::timers(host) == 1);
        CHECK(HostTestAccess::timer_between(host, "clock_log", 298000, 300000));
        HostTestAccess::expire_timers(host, "clock_log"); fake.frame(2); fake.frame(3); on(host);
        CHECK(fake.logged("clock log: day 8, time 12:34:56.789"));
        CHECK(fake.logged("clock log: raw rain base 0.25, raw snow base 0.5"));
        data.field_time[1] = 24; data.global = 0;
        HostTestAccess::expire_timers(host, "clock_log"); fake.frame(4); fake.frame(5); on(host);
        CHECK(fake.logged("time unavailable (invalid field time fields)"));
        CHECK(fake.logged("weather unavailable (no world yet)"));
        CHECK(example_log_count(fake, "hotkey unavailable (") == 1);
        CHECK(HostTestAccess::timers(host) == 1);
    }
    {
        const auto dir = root / "configured"; copy_example(dir, "clock_log");
        put(dir / "clock_log/settings.ini", "[ClockLog]\nHotkey=shift+f8\nIntervalMinutes=0\n");
        ReadFixture data; ExampleHotkeys keys; Fake fake; keys.attach(fake);
        Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
        CHECK(keys.key == 0x77 && keys.modifiers == BSX_KEY_MOD_SHIFT);
        CHECK(fake.logged("IntervalMinutes must be 1..1440; using 5"));
    }
    {
        const auto dir = root / "configured-fallback"; copy_example(dir, "clock_log");
        put(dir / "clock_log/settings.ini", "[ClockLog]\nHotkey=ctrl+f7\nIntervalMinutes=2\n");
        ReadFixture data; Fake fake; Host host(fake.api, dir, data.requirements());
        CHECK(host.start()); fake.frame(); on(host);
        CHECK(HostTestAccess::timer_between(host, "clock_log", 118000, 120000));
    }
}

void key_echo_example(const fs::path& root) {
    {
        const auto dir = root / "keys"; copy_example(dir, "key_echo");
        Fake fake; Host host(fake.api, dir); CHECK(host.start()); fake.frame(); on(host);
        CHECK(fake.logged("key echo: listening for 30 seconds"));
        CHECK(HostTestAccess::timers(host) == 1);
        bsx_key_event key{sizeof key, 116, 63, 1, 0, BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT, 1, 0};
        fake.send(BSX_EVENT_KEY, &key);
        key.repeat = 1; fake.send(BSX_EVENT_KEY, &key);
        key.down = 0; key.repeat = 0; fake.send(BSX_EVENT_KEY, &key);
        key.virtual_key = 0; key.flags = BSX_KEY_RESET; fake.send(BSX_EVENT_KEY, &key);
        fake.frame(2); on(host);
        CHECK(fake.logged("key echo: virtual key 116, modifiers 5"));
        CHECK(example_log_count(fake, "key echo: virtual key ") == 1);
        CHECK(fake.logged("key echo: reset marker"));
        bsx_key_event pad{sizeof pad, 0xC3, 1, 1, 0, 0, 1, BSX_KEY_GAMEPAD}; // controller 1, A
        fake.send(BSX_EVENT_KEY, &pad); fake.frame(3); on(host);
        CHECK(fake.logged("key echo: controller 1 button, virtual key 195"));
        key.virtual_key = 117; key.down = 1; key.flags = 0;
        HostTestAccess::expire_timers(host, "key_echo"); fake.frame(4); fake.frame(5); on(host);
        CHECK(fake.logged("key echo: finished") && HostTestAccess::timers(host) == 0);
        const auto lines = fake.logs.size();
        fake.send(BSX_EVENT_KEY, &key); fake.frame(6); on(host);
        CHECK(fake.logs.size() == lines); // the retained callback is now inert
    }
    {
        const auto dir = root / "unavailable"; copy_example(dir, "key_echo");
        Fake fake; fake.unavailable = BSX_EVENT_KEY;
        Host host(fake.api, dir); CHECK(host.start()); fake.frame(); on(host);
        CHECK(fake.logged("key echo: key events unavailable (") && fake.logged("BSX event unavailable"));
        CHECK(HostTestAccess::timers(host) == 0);
    }
}

void api4_flagship_examples(const fs::path& root) {
    {
        std::ifstream in(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "world_inspector" / "script.json", std::ios::binary);
        CHECK(bool(in));
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto m = parse_manifest(text);
        CHECK(m.lua_api == 4 && !m.changes && !m.native);
        CHECK((m.uses == std::vector<std::string>{"ui", "player", "snapshots", "positions", "world", "bus"}));
    }
    {
        std::ifstream in(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "world_controller" / "script.json", std::ios::binary);
        CHECK(bool(in));
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto m = parse_manifest(text);
        CHECK(m.lua_api == 4 && m.changes && !m.native);
        CHECK((m.uses == std::vector<std::string>{"ui", "snapshots", "positions", "world", "server_commands", "bus"}));
    }
    // World Inspector: safe API 4 retained panel + BSX.Lua.UI/2 widgets + bus provider/events.
    {
        const auto dir = root / "inspector";
        copy_example(dir, "world_inspector");
        script(dir, "bus_probe", R"lua(
            bsx.bus.on('world_inspector.snapshot', function(payload)
                bsx.log('probe_evt:' .. tostring(payload and payload.sort) .. ':' .. tostring(payload and payload.filter))
            end)
            bsx.on('frame', function(e)
                if e.frame == 3 then
                    local ok, res = bsx.bus.call('world_inspector.summary')
                    assert(ok and type(res) == 'table')
                    bsx.log('probe_call:' .. tostring(res.sort) .. ':' .. tostring(res.filter))
                end
            end)
        )lua", R"({"name":"BusProbe","version":"1","lua_api":4,"uses":["bus"]})");

        ServerCommandsFixture insp_fix;
        Fake fake;
        Host host(fake.api, dir, insp_fix.requirements());
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        CHECK(host.start());
        fake.frame(1);
        on(host, 2);
        CHECK(fake.logged("world_inspector: panel active"));

        auto* svc2 = static_cast<const bsx_lua_ui_service_v2*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V2));
        CHECK(svc2 != nullptr);
        std::vector<bsx_lua_ui_panel_v2> snap(BSX_LUA_UI_MAX_PANELS);
        const std::size_t n = svc2->snapshot(svc2->context, snap.data(), snap.size());
        CHECK(n == 1 && std::string(snap[0].title) == "World Inspector");
        const auto& p = snap[0];
        auto find_widget = [&](uint32_t kind, const char* label) -> const bsx_lua_ui_widget_v2* {
            for (uint32_t i = 0; i < p.widget_count; ++i) {
                if (p.widgets[i].kind == kind && std::string(p.widgets[i].label) == label)
                    return &p.widgets[i];
            }
            return nullptr;
        };
        const auto* sort_w = find_widget(BSX_LUA_UI_COMBO, "Sort by");
        const auto* filter_w = find_widget(BSX_LUA_UI_INPUT_TEXT, "Filter name/row");
        const auto* refresh_w = find_widget(BSX_LUA_UI_BUTTON, "Refresh");
        const auto* hud_w = find_widget(BSX_LUA_UI_CHECKBOX, "Mini HUD");
        const auto* heal_w = find_widget(BSX_LUA_UI_BUTTON, "Heal +5k");
        const auto* dmg_w = find_widget(BSX_LUA_UI_BUTTON, "Dmg -5k");
        const auto* kill_w = find_widget(BSX_LUA_UI_BUTTON, "Kill Target");
        CHECK(sort_w && filter_w && refresh_w && hud_w && heal_w && dmg_w && kill_w);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, hud_w->widget_id, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, sort_w->widget_id, BSX_LUA_UI_COMBO, 0, 0.0f, 2, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, filter_w->widget_id, BSX_LUA_UI_INPUT_TEXT, 0, 0.0f, 0, "normal") == 1);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, refresh_w->widget_id, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        fake.frame(2);
        fake.frame(3);
        on(host, 2);
        CHECK(svc2->snapshot(svc2->context, snap.data(), snap.size()) == 2 &&
              snap[1].widget_count >= 1 && snap[1].widgets[0].kind == BSX_LUA_UI_HUD_CONFIG && snap[1].widgets[0].bool_value == 1);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, hud_w->widget_id, BSX_LUA_UI_CHECKBOX, 0, 0.0f, 0, nullptr) == 1);
        fake.frame(4);
        CHECK(svc2->snapshot(svc2->context, snap.data(), snap.size()) == 1);
        CHECK(fake.logged("probe_evt:Row:normal"));
        CHECK(fake.logged("probe_call:Row:normal"));
    }
    // World Inspector: recovers world_ready state automatically after script reload in-world.
    {
        const auto dir = root / "inspector-reload";
        copy_example(dir, "world_inspector");
        HostSnapshotFixture fix;
        auto req = fix.requirements();
        req.require_ids = [](void*, const std::vector<std::string>&) -> std::string { return {}; };
        Fake fake;
        fake.settings["SnapshotProvider"] = 1;
        Host host(fake.api, dir, req, configured_limits(fake.api));
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        CHECK(host.start());
        fake.send(BSX_EVENT_WORLD_READY, nullptr);
        fake.frame(1);
        on(host, 1);
        CHECK(example_log_count(fake, "WORLD_INSPECTOR_READY") == 1);

        auto* console = host.console_service();
        constexpr char reload_cmd[] = ":reload world_inspector";
        CHECK(console && console->submit && console->submit(console->context, reload_cmd, sizeof reload_cmd - 1) == 1);
        fake.frame(2); // console reload runs on FRAME; reloaded script recovers without another WORLD_READY
        fake.frame(3);
        on(host, 1);
        CHECK(example_log_count(fake, "WORLD_INSPECTOR_READY") == 2);
    }
    // World Controller: blocks commands gracefully when ServerCommands=0, and dispatches when enabled.
    {
        const auto dir = root / "controller-off";
        copy_example(dir, "world_controller");
        ServerCommandsFixture fix;
        Fake fake;
        approve(fake, dir, "world_controller");
        Host host(fake.api, dir, fix.requirements());
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        CHECK(host.start());
        fake.send(BSX_EVENT_WORLD_READY, nullptr);
        fake.frame(1);
        on(host, 1);
        auto* svc2 = static_cast<const bsx_lua_ui_service_v2*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V2));
        std::vector<bsx_lua_ui_panel_v2> snap(BSX_LUA_UI_MAX_PANELS);
        CHECK(svc2->snapshot(svc2->context, snap.data(), snap.size()) == 2);
        CHECK(std::string(snap[0].title) == "World Controller" && snap[0].widget_count <= BSX_LUA_UI_MAX_WIDGETS);
        CHECK(std::string(snap[1].title) == "World Tools" && snap[1].widget_count <= BSX_LUA_UI_MAX_WIDGETS);
        uint64_t apply_time_id = 0;
        for (uint32_t i = 0; i < snap[0].widget_count; ++i) {
            if (snap[0].widgets[i].kind == BSX_LUA_UI_BUTTON && std::string(snap[0].widgets[i].label) == "Apply Time")
                apply_time_id = snap[0].widgets[i].widget_id;
        }
        CHECK(apply_time_id != 0);
        CHECK(svc2->submit_action(svc2->context, snap[0].panel_id, apply_time_id, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        fake.frame(2);
        on(host, 1);
        CHECK(fake.logged("Time blocked:") && fix.queue_calls == 0);
    }
    {
        const auto dir = root / "controller-on";
        copy_example(dir, "world_controller");
        ServerCommandsFixture fix;
        Fake fake;
        fake.settings["ServerCommands"] = 1;
        approve(fake, dir, "world_controller");
        Host host(fake.api, dir, fix.requirements(), configured_limits(fake.api));
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V5, host.ui_v5_service()) == BSX_OK);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(host.start());
        fake.frame(1);
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        fake.frame(2);
        on(host, 1);
        auto* svc2 = static_cast<const bsx_lua_ui_service_v2*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V2));
        std::vector<bsx_lua_ui_panel_v2> snap(BSX_LUA_UI_MAX_PANELS);
        CHECK(svc2->snapshot(svc2->context, snap.data(), snap.size()) == 2);
        const auto& p = snap[0];
        const auto& pt = snap[1];
        CHECK(std::string(pt.title) == "World Tools" && pt.widget_count <= BSX_LUA_UI_MAX_WIDGETS);
        auto find_w_in = [&](const bsx_lua_ui_panel_v2& pan, uint32_t kind, const char* label) -> uint64_t {
            for (uint32_t i = 0; i < pan.widget_count; ++i) {
                if (pan.widgets[i].kind == kind && std::string(pan.widgets[i].label) == label)
                    return pan.widgets[i].widget_id;
            }
            return 0;
        };
        auto find_w = [&](uint32_t kind, const char* label) -> uint64_t {
            return find_w_in(p, kind, label);
        };
        const auto time_preset = find_w(BSX_LUA_UI_COMBO, "Time preset");
        const auto apply_time = find_w(BSX_LUA_UI_BUTTON, "Apply Time");
        const auto weather_preset = find_w(BSX_LUA_UI_COMBO, "Weather preset");
        const auto apply_weather = find_w(BSX_LUA_UI_BUTTON, "Apply Weather");
        const auto reset_weather = find_w(BSX_LUA_UI_BUTTON, "Reset Weather");
        CHECK(time_preset && apply_time && weather_preset && apply_weather && reset_weather);

        CHECK(svc2->submit_action(svc2->context, p.panel_id, time_preset, BSX_LUA_UI_COMBO, 0, 0.0f, 0, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, weather_preset, BSX_LUA_UI_COMBO, 0, 0.0f, 5, nullptr) == 1);
        fake.frame(3);

        CHECK(svc2->submit_action(svc2->context, p.panel_id, apply_time, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, apply_weather, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, reset_weather, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        fake.frame(4);
        on(host, 1);

        CHECK(fix.times.size() == 1 && fix.times[0].h == 6 && fix.times[0].m == 0 && fix.times[0].s == 0 && fix.times[0].same_day);
        CHECK(fix.weathers.size() == 1 && fix.weathers[0].p == 1.0f && fix.weathers[0].h == 0.95f && fix.weathers[0].c == 1.0f && fix.weathers[0].rain == 1.0f && fix.weathers[0].snow == 0.0f && fix.weathers[0].ex.fog == 0.52f && fix.weathers[0].ex.cloud_density == 0.92f);
        CHECK(fix.reset_weather_calls == 1);

        // Freeze Time checkbox re-applies selected time every ~60 frames and stops when unchecked.
        const auto freeze_cb = find_w(BSX_LUA_UI_CHECKBOX, "Freeze Time");
        CHECK(freeze_cb != 0);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, freeze_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr) == 1);
        fake.frame(5);
        fake.frame(6);
        CHECK(fix.times.size() == 2 && fix.times[1].h == 6);
        for (uint64_t f = 7; f <= 67; ++f) fake.frame(f);
        CHECK(fix.times.size() == 3);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, freeze_cb, BSX_LUA_UI_CHECKBOX, 0, 0.0f, 0, nullptr) == 1);
        for (uint64_t f = 68; f <= 140; ++f) fake.frame(f);
        CHECK(fix.times.size() == 3);

        // World Speed slider/preset, TP to Map Pin, and Up +10m buttons.
        const auto speed_slider = find_w(BSX_LUA_UI_SLIDER, "World Speed");
        const auto speed_1x = find_w(BSX_LUA_UI_BUTTON, "1.0x");
        const auto tp_pin = find_w(BSX_LUA_UI_BUTTON, "TP to Map Pin");
        const auto up_10m = find_w(BSX_LUA_UI_BUTTON, "Up +10m");
        CHECK(speed_slider && speed_1x && tp_pin && up_10m);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, speed_slider, BSX_LUA_UI_SLIDER, 0, 0.5f, 0, nullptr) == 1);
        fake.frame(141);
        CHECK(fix.time_scale == 0.5f);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, speed_1x, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, tp_pin, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, p.panel_id, up_10m, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        fake.frame(142);
        on(host, 1);
        CHECK(fix.time_scale == 1.0f && fake.logged("Map Pin unavailable:") &&
              fake.logged("Position unavailable:"));

        // Bus teleport is enabled by default and can be toggled off via "Allow Bus Teleports".
        const auto bus_tp_cb = find_w(BSX_LUA_UI_CHECKBOX, "Allow Bus Teleports");
        CHECK(bus_tp_cb != 0);

        // World Tools second panel: TP to Crosshair, Map Zoom Scale, and Open Panel.
        const auto tp_cross = find_w_in(pt, BSX_LUA_UI_BUTTON, "TP to Crosshair");
        const auto zoom_sl = find_w_in(pt, BSX_LUA_UI_SLIDER, "Map Zoom Scale");
        const auto open_btn = find_w_in(pt, BSX_LUA_UI_BUTTON, "Open Panel");
        CHECK(tp_cross && zoom_sl && open_btn);
        CHECK(svc2->submit_action(svc2->context, pt.panel_id, tp_cross, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, pt.panel_id, zoom_sl, BSX_LUA_UI_SLIDER, 0, 2.5f, 0, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, pt.panel_id, open_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        fake.frame(143);
        on(host, 1);
        CHECK(fix.teleports.size() == 1 && fix.teleports[0].snap_ground &&
              fix.map_zoom_scale == 2.5f && fix.opened_panels.size() == 1 &&
              fix.opened_panels[0] == "InventoryEquipmentPanel");
    }
    // World Inspector -> World Controller bus teleport handshake + opt-in gate.
    {
        const auto insp_dir = root / "insp-bus";
        copy_example(insp_dir, "world_inspector");
        script(insp_dir, "tp_sink", R"lua(
            bsx.bus.on('world_controller.teleport_request', function(req)
                bsx.log(string.format('sink_tp:%.1f,%.1f,%.1f', req.x, req.y, req.z))
            end)
        )lua", R"({"name":"TpSink","version":"1","lua_api":4,"uses":["bus"]})");
        HostSnapshotFixture snap_fix;
        auto sreq = snap_fix.requirements();
        sreq.require_ids = [](void*, const std::vector<std::string>&) -> std::string { return {}; };
        Fake insp_fake;
        insp_fake.settings["SnapshotProvider"] = 1;
        Host insp_host(insp_fake.api, insp_dir, sreq, configured_limits(insp_fake.api));
        CHECK(insp_fake.api.register_service(insp_fake.api.self, BSX_LUA_UI_SERVICE_V2, insp_host.ui_v2_service()) == BSX_OK);
        CHECK(insp_host.start());
        insp_fake.frame(1);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        insp_fake.send(BSX_EVENT_WORLD_READY, &wr);
        insp_fake.frame(2);
        on(insp_host, 2);
        auto* insp_svc = static_cast<const bsx_lua_ui_service_v2*>(insp_fake.api.get_service(BSX_LUA_UI_SERVICE_V2));
        std::vector<bsx_lua_ui_panel_v2> isnap(BSX_LUA_UI_MAX_PANELS);
        CHECK(insp_svc->snapshot(insp_svc->context, isnap.data(), isnap.size()) == 1);
        uint64_t alive_cb = 0, hide_obj_cb = 0, prev_btn = 0, next_btn = 0, tp_sel_btn = 0;
        for (uint32_t i = 0; i < isnap[0].widget_count; ++i) {
            const auto& w = isnap[0].widgets[i];
            if (w.kind == BSX_LUA_UI_CHECKBOX && std::string(w.label) == "Alive only")
                alive_cb = w.widget_id;
            if (w.kind == BSX_LUA_UI_CHECKBOX && std::string(w.label) == "Hide Objects")
                hide_obj_cb = w.widget_id;
            if (w.kind == BSX_LUA_UI_BUTTON && std::string(w.label) == "< Prev")
                prev_btn = w.widget_id;
            if (w.kind == BSX_LUA_UI_BUTTON && std::string(w.label) == "Next >")
                next_btn = w.widget_id;
            if (w.kind == BSX_LUA_UI_BUTTON && std::string(w.label) == "TP to Selected")
                tp_sel_btn = w.widget_id;
        }
        CHECK(alive_cb && hide_obj_cb && prev_btn && next_btn && tp_sel_btn);
        // Uncheck "Alive only" first because HostSnapshotFixture's second actor is dead.
        CHECK(insp_svc->submit_action(insp_svc->context, isnap[0].panel_id, alive_cb, BSX_LUA_UI_CHECKBOX, 0, 0.0f, 0, nullptr) == 1);
        insp_fake.frame(3);
        CHECK(insp_svc->submit_action(insp_svc->context, isnap[0].panel_id, next_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        CHECK(insp_svc->submit_action(insp_svc->context, isnap[0].panel_id, prev_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        CHECK(insp_svc->submit_action(insp_svc->context, isnap[0].panel_id, tp_sel_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        insp_fake.frame(4);
        insp_fake.frame(5);
        // Must pick selected non-controlled actor (-90.0, 25.0 + 1.5, 400.0) over controlled (-100.5, 25.0, 420.25).
        CHECK(insp_fake.logged("sink_tp:-90.0,26.5,400.0"));
    }
    {
        const auto ctrl_dir = root / "ctrl-bus";
        copy_example(ctrl_dir, "world_controller");
        script(ctrl_dir, "tp_sender", R"lua(
            bsx.on('frame', function(e)
                if e.frame == 3 or e.frame == 6 then
                    bsx.bus.emit('world_controller.teleport_request', { x = -90.0, y = 25.0, z = 400.0, yaw_deg = 45.0, label = 'npc' })
                end
            end)
        )lua", R"({"name":"TpSender","version":"1","lua_api":4,"uses":["bus"]})");
        ServerCommandsFixture srv_fix;
        Fake ctrl_fake;
        ctrl_fake.settings["ServerCommands"] = 1;
        approve(ctrl_fake, ctrl_dir, "world_controller");
        Host ctrl_host(ctrl_fake.api, ctrl_dir, srv_fix.requirements(), configured_limits(ctrl_fake.api));
        CHECK(ctrl_fake.api.register_service(ctrl_fake.api.self, BSX_LUA_UI_SERVICE_V2, ctrl_host.ui_v2_service()) == BSX_OK);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(ctrl_host.start());
        ctrl_fake.frame(1);
        ctrl_fake.send(BSX_EVENT_WORLD_READY, &wr);
        ctrl_fake.frame(2);
        on(ctrl_host, 2);
        auto* ctrl_svc = static_cast<const bsx_lua_ui_service_v2*>(ctrl_fake.api.get_service(BSX_LUA_UI_SERVICE_V2));
        std::vector<bsx_lua_ui_panel_v2> csnap(BSX_LUA_UI_MAX_PANELS);
        CHECK(ctrl_svc->snapshot(ctrl_svc->context, csnap.data(), csnap.size()) == 2);
        uint64_t bus_cb = 0;
        uint8_t bus_cb_val = 0;
        for (uint32_t i = 0; i < csnap[0].widget_count; ++i) {
            if (csnap[0].widgets[i].kind == BSX_LUA_UI_CHECKBOX && std::string(csnap[0].widgets[i].label) == "Allow Bus Teleports") {
                bus_cb = csnap[0].widgets[i].widget_id;
                bus_cb_val = csnap[0].widgets[i].bool_value;
            }
        }
        CHECK(bus_cb != 0 && bus_cb_val == 1);
        // Allow Bus Teleports defaults on; toggle off first to verify blocking, then re-enable.
        CHECK(ctrl_svc->submit_action(ctrl_svc->context, csnap[0].panel_id, bus_cb, BSX_LUA_UI_CHECKBOX, 0, 0.0f, 0, nullptr) == 1);
        ctrl_fake.frame(3);
        ctrl_fake.frame(4);
        CHECK(ctrl_fake.logged("Bus teleport ignored") && srv_fix.teleports.empty());
        // Frame 5 re-enables checkbox, frame 6 emits, frame 7 delivers bus teleport.
        CHECK(ctrl_svc->submit_action(ctrl_svc->context, csnap[0].panel_id, bus_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr) == 1);
        ctrl_fake.frame(5);
        ctrl_fake.frame(6);
        ctrl_fake.frame(7);
        on(ctrl_host, 2);
        CHECK(srv_fix.teleports.size() == 1 && srv_fix.teleports[0].x == -90.0f &&
              srv_fix.teleports[0].y == 25.0f && srv_fix.teleports[0].z == 400.0f &&
              srv_fix.teleports[0].has_yaw && srv_fix.teleports[0].yaw == 45.0f);
    }
    // Player Toolkit: manifest, graceful ServerCommands=0 refusal, and stat/inventory commands when enabled.
    {
        std::ifstream in(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "player_toolkit" / "script.json", std::ios::binary);
        CHECK(bool(in));
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto m = parse_manifest(text);
        CHECK(m.lua_api == 4 && m.changes && !m.native);
        CHECK((m.uses == std::vector<std::string>{"ui", "player", "snapshots", "inventory", "definitions", "server_commands", "bus"}));
    }
    {
        const auto dir = root / "toolkit-off";
        copy_example(dir, "player_toolkit");
        ServerCommandsFixture fix;
        Fake fake;
        approve(fake, dir, "player_toolkit");
        Host host(fake.api, dir, fix.requirements());
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V5, host.ui_v5_service()) == BSX_OK);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(host.start());
        fake.frame(1);
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        fake.frame(2);
        on(host, 1);
        auto* svc5 = static_cast<const bsx_lua_ui_service_v5*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V5));
        std::vector<bsx_lua_ui_panel_v5> snap(BSX_LUA_UI_V5_MAX_PANELS);
        CHECK(svc5->snapshot(svc5->context, snap.data(), snap.size()) == 1);
        auto find_w = [&](uint32_t kind, const char* label) -> uint64_t {
            for (const auto& pan : snap) {
                if (std::string(pan.owner) != "player_toolkit") continue;
                for (uint32_t i = 0; i < pan.widget_count; ++i) {
                    if (pan.widgets[i].kind == kind && std::string(pan.widgets[i].label) == label)
                        return pan.widgets[i].widget_id;
                }
            }
            return 0;
        };
        const auto add1000 = find_w(BSX_LUA_UI_BUTTON, "+1000");
        const auto add_copper = find_w(BSX_LUA_UI_BUTTON, "+100 Silver (10k)");
        CHECK(add1000 && add_copper);
        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, add1000, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, add_copper, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(3);
        on(host, 1);
        CHECK(fake.logged("Stat add blocked:") && fake.logged("Item grant blocked:") && fix.queue_calls == 0);
    }
    {
        const auto dir = root / "toolkit-on";
        copy_example(dir, "player_toolkit");
        ServerCommandsFixture fix;
        auto reqs = fix.requirements();
        reqs.search_table = [](void*, DataTableKind kind, std::string_view q, std::size_t lim,
                               uint32_t cursor, std::vector<TableRowHit>& out, uint32_t& next_cursor, std::string&) -> bool {
            out.clear();
            next_cursor = 0;
            std::vector<TableRowHit> rows;
            if (kind == DataTableKind::Items) {
                auto add_it = [&](uint32_t r, const char* nm, const char* disp, uint16_t cat, uint8_t itype, int64_t ms, uint16_t md) {
                    TableRowHit h; h.row = r; h.key = r; h.internal_name = nm; h.display_name = disp;
                    h.has_category_row = true; h.category_row = cat;
                    h.has_item_type = true; h.item_type = itype;
                    h.has_max_stack = true; h.max_stack = ms;
                    h.has_max_durability = true; h.max_durability = md;
                    rows.push_back(std::move(h));
                };
                add_it(42, "Sword_Iron", "Iron Sword", 3, 3, 1, 100);
                add_it(100, "Potion_Health", "Health Potion", 2, 2, 99, 0xFFFFu);
                add_it(2075, "Money_Copper", "Copper", 1, 1, 999999999, 0xFFFFu);
            } else if (kind == DataTableKind::Categories) {
                auto add_cat = [&](uint32_t r, const char* nm) {
                    TableRowHit h; h.row = r; h.key = r; h.internal_name = nm; rows.push_back(std::move(h));
                };
                add_cat(1, "Category_Currency");
                add_cat(2, "Category_Consumable");
                add_cat(3, "Category_Weapon");
            }
            for (const auto& h : rows) {
                if (h.row < cursor) continue;
                if (q.empty() || h.internal_name.find(q) != std::string::npos ||
                    h.display_name.find(q) != std::string::npos || std::to_string(h.row) == q) {
                    if (out.size() >= (lim ? lim : 50)) { next_cursor = h.row; break; }
                    out.push_back(h);
                }
            }
            return true;
        };
        reqs.read_table_row = [](void*, DataTableKind kind, uint32_t row, TableRowHit& out, std::string& err) -> bool {
            out = {};
            if (kind == DataTableKind::Categories) {
                if (row == 1) { out.row = 1; out.key = 1; out.internal_name = "Category_Currency"; return true; }
                if (row == 2) { out.row = 2; out.key = 2; out.internal_name = "Category_Consumable"; return true; }
                if (row == 3) { out.row = 3; out.key = 3; out.internal_name = "Category_Weapon"; return true; }
            }
            if (kind == DataTableKind::Items && row == 42) {
                out.row = 42; out.key = 42; out.internal_name = "Sword_Iron"; out.display_name = "Iron Sword";
                out.has_category_row = true; out.category_row = 3; out.has_item_type = true; out.item_type = 3;
                out.has_max_stack = true; out.max_stack = 1; out.has_max_durability = true; out.max_durability = 100;
                return true;
            }
            err = "not found";
            return false;
        };
        Fake fake;
        fake.settings["ServerCommands"] = 1;
        approve(fake, dir, "player_toolkit");
        Host host(fake.api, dir, reqs, configured_limits(fake.api));
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V5, host.ui_v5_service()) == BSX_OK);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(host.start());
        fake.frame(1);
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        fake.frame(2);
        on(host, 1);
        CHECK(fake.logged("PLAYER_TOOLKIT_READY"));
        auto* svc5 = static_cast<const bsx_lua_ui_service_v5*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V5));
        std::vector<bsx_lua_ui_panel_v5> snap(BSX_LUA_UI_V5_MAX_PANELS);
        CHECK(svc5->snapshot(svc5->context, snap.data(), snap.size()) == 1);
        const auto& p = snap[0];
        CHECK(std::string(p.title) == "Player Toolkit" && p.theme_mask != 0 && p.widget_count <= BSX_LUA_UI_V5_MAX_WIDGETS);
        auto find_w = [&](uint32_t kind, const char* label) -> uint64_t {
            for (uint32_t i = 0; i < p.widget_count; ++i) {
                if (p.widgets[i].kind == kind && std::string(p.widgets[i].label) == label)
                    return p.widgets[i].widget_id;
            }
            return 0;
        };
        const auto stat_combo = find_w(BSX_LUA_UI_COMBO, "Stat");
        const auto btn_p1k = find_w(BSX_LUA_UI_BUTTON, "+1000");
        const auto btn_p10k = find_w(BSX_LUA_UI_BUTTON, "+10000");
        const auto btn_c10k = find_w(BSX_LUA_UI_BUTTON, "+100 Silver (10k)");
        const auto btn_c1m = find_w(BSX_LUA_UI_BUTTON, "+10k Silver (1M)");
        const auto catalog_btn = find_w(BSX_LUA_UI_BUTTON, "Catalog");
        const auto my_bag_btn = find_w(BSX_LUA_UI_BUTTON, "My Bag");
        const auto refresh_cat_btn = find_w(BSX_LUA_UI_BUTTON, "Refresh Catalog");
        const auto catalog_lb = find_w(BSX_LUA_UI_LISTBOX, "Item Catalog");
        const auto search_in = find_w(BSX_LUA_UI_INPUT_TEXT, "Search Item");
        const auto row_in = find_w(BSX_LUA_UI_INPUT_TEXT, "Item Row");
        const auto qty_sl = find_w(BSX_LUA_UI_SLIDER, "Quantity");
        const auto grant_btn = find_w(BSX_LUA_UI_BUTTON, "Grant Item");
        const auto cat_lb = find_w(BSX_LUA_UI_LISTBOX, "Categories");
        const auto prev_btn = find_w(BSX_LUA_UI_BUTTON, "< Prev");
        const auto next_btn = find_w(BSX_LUA_UI_BUTTON, "Next >");
        const auto all_cats_btn = find_w(BSX_LUA_UI_BUTTON, "All Cats");
        const auto clear_btn = find_w(BSX_LUA_UI_BUTTON, "Clear");
        CHECK(stat_combo && btn_p1k && btn_p10k && btn_c10k && btn_c1m &&
              catalog_btn && my_bag_btn && refresh_cat_btn && cat_lb && prev_btn && next_btn &&
              all_cats_btn && clear_btn && catalog_lb && search_in &&
              row_in && qty_sl && grant_btn);

        uint32_t lb_ver = 0;
        size_t lb_bytes = 0;
        CHECK(svc5->copy_list_items(svc5->context, p.panel_id, catalog_lb, &lb_ver, nullptr, 0, &lb_bytes) == 1);
        CHECK(lb_ver >= 1 && lb_bytes > 10);
        std::string lb_buf(lb_bytes, '\0');
        CHECK(svc5->copy_list_items(svc5->context, p.panel_id, catalog_lb, &lb_ver, lb_buf.data(), lb_buf.size(), &lb_bytes) == 1);
        CHECK(lb_buf.find("[Weapon] 42: Iron Sword (Sword_Iron)") != std::string::npos);

        uint32_t cat_ver = 0;
        size_t cat_bytes = 0;
        CHECK(svc5->copy_list_items(svc5->context, p.panel_id, cat_lb, &cat_ver, nullptr, 0, &cat_bytes) == 1);
        std::string cat_buf(cat_bytes, '\0');
        CHECK(svc5->copy_list_items(svc5->context, p.panel_id, cat_lb, &cat_ver, cat_buf.data(), cat_buf.size(), &cat_bytes) == 1);
        CHECK(cat_buf.find("All Categories (3)") != std::string::npos);
        CHECK(cat_buf.find("Weapon (1)") != std::string::npos);

        // Select row 42 via listbox, set quantity to 5, also test stat buttons.
        CHECK(svc5->submit_action(svc5->context, p.panel_id, catalog_lb, BSX_LUA_UI_LISTBOX, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, btn_p1k, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, stat_combo, BSX_LUA_UI_COMBO, 0, 0.0f, 1, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, qty_sl, BSX_LUA_UI_SLIDER, 0, 5.0f, 0, nullptr, nullptr) == 1);
        fake.frame(3);

        CHECK(svc5->submit_action(svc5->context, p.panel_id, btn_p10k, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, btn_c10k, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, btn_c1m, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, grant_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(4);
        on(host, 1);

        CHECK(fix.queued.size() == 2);
        CHECK(fix.queued[0].first == 0 && fix.queued[0].second == 1000);
        CHECK(fix.queued[1].first == 25 && fix.queued[1].second == 10000);
        CHECK(fix.inv_adds.size() == 3);
        CHECK(fix.inv_adds[0].row == 2075 && fix.inv_adds[0].count == 10000);
        CHECK(fix.inv_adds[1].row == 2075 && fix.inv_adds[1].count == 1000000);
        CHECK(fix.inv_adds[2].row == 42 && fix.inv_adds[2].count == 5);

        // Dedicated game.items.search (with filters & pagination) and game.categories.{find,info} contract check.
        const auto cat_dir = root / "items-categories";
        std::filesystem::remove_all(cat_dir);
        script(cat_dir, "cat_probe", R"lua(
            bsx.on("world_ready", function()
                local all, nxt = assert(game.items.search("", 2, 0))
                assert(#all == 2 and all[1].row == 42 and all[1].category_row == 3 and nxt == 2075)
                local rest, nxt2 = assert(game.items.search("", 2, nxt))
                assert(#rest == 1 and rest[1].row == 2075 and nxt2 == nil)
                local wpn = assert(game.items.search("", 10, 0, { category_row = 3 }))
                assert(#wpn == 1 and wpn[1].name == "Sword_Iron" and wpn[1].max_durability == 100)
                local by_type = assert(game.items.search("", 10, 0, { item_type = 2 }))
                assert(#by_type == 1 and by_type[1].row == 100)
                local cats = assert(game.categories.find("", 10, 0))
                assert(#cats == 3 and cats[1].name == "Category_Currency")
                local c3 = assert(game.categories.info(3))
                assert(c3.row == 3 and c3.name == "Category_Weapon")
                bsx.log("ITEMS_CATEGORIES_OK")
            end)
        )lua", R"({"name":"CatProbe","version":"1","lua_api":4,"uses":["definitions"]})");
        Fake cat_fake;
        Host cat_host(cat_fake.api, cat_dir, reqs, configured_limits(cat_fake.api));
        CHECK(cat_host.start());
        cat_fake.frame(1);
        cat_fake.send(BSX_EVENT_WORLD_READY, &wr);
        cat_fake.frame(2);
        CHECK(cat_fake.logged("ITEMS_CATEGORIES_OK"));
    }
    // Player Toolkit: full-catalog indexing (> 1500 items), pagination, multi-token search, and categories.
    {
        const auto dir = root / "toolkit-large-catalog";
        copy_example(dir, "player_toolkit");
        ServerCommandsFixture fix;
        auto reqs = fix.requirements();
        reqs.search_table = [](void*, DataTableKind kind, std::string_view q, std::size_t lim,
                               uint32_t cursor, std::vector<TableRowHit>& out, uint32_t& next_cursor, std::string&) -> bool {
            out.clear();
            next_cursor = 0;
            if (kind == DataTableKind::Categories) {
                auto add_cat = [&](uint32_t r, const char* nm) {
                    if (r < cursor) return;
                    TableRowHit h; h.row = r; h.key = r; h.internal_name = nm;
                    if (q.empty() || h.internal_name.find(q) != std::string::npos) out.push_back(std::move(h));
                };
                add_cat(1, "Category_Materials");
                add_cat(4, "Category_Bags");
                add_cat(5, "Category_Pouches");
                return true;
            }
            if (kind != DataTableKind::Items) return true;
            const std::size_t max_out = lim ? lim : 50;
            const uint32_t start_r = cursor > 0 ? cursor : 1u;
            for (uint32_t r = start_r; r <= 2600u; ++r) {
                TableRowHit h;
                h.row = r;
                h.key = r;
                if (r == 2400u) {
                    h.internal_name = "Item_Small_Bag";
                    h.display_name = "Small Leather Bag";
                    h.has_category_row = true; h.category_row = 4;
                } else if (r == 2550u) {
                    h.internal_name = "Item_Travel_Pouch";
                    h.display_name = "Traveler's Pouch";
                    h.has_category_row = true; h.category_row = 5;
                } else {
                    h.internal_name = "Item_" + std::to_string(r);
                    h.display_name = "Material " + std::to_string(r);
                    h.has_category_row = true; h.category_row = 1;
                }
                h.has_item_type = true; h.item_type = 1;
                h.has_max_stack = true; h.max_stack = 99;
                h.has_max_durability = true; h.max_durability = 0xFFFFu;
                if (q.empty() || h.internal_name.find(q) != std::string::npos ||
                    h.display_name.find(q) != std::string::npos || std::to_string(r) == q) {
                    if (out.size() >= max_out) {
                        next_cursor = r;
                        break;
                    }
                    out.push_back(std::move(h));
                }
            }
            return true;
        };
        reqs.read_table_row = [](void*, DataTableKind kind, uint32_t row, TableRowHit& out, std::string& err) -> bool {
            out = {};
            if (kind == DataTableKind::Categories) {
                if (row == 1) { out.row = 1; out.key = 1; out.internal_name = "Category_Materials"; return true; }
                if (row == 4) { out.row = 4; out.key = 4; out.internal_name = "Category_Bags"; return true; }
                if (row == 5) { out.row = 5; out.key = 5; out.internal_name = "Category_Pouches"; return true; }
            }
            if (kind == DataTableKind::Items && (row == 2400u || row == 2550u)) {
                out.row = row; out.key = row;
                out.internal_name = row == 2400u ? "Item_Small_Bag" : "Item_Travel_Pouch";
                out.display_name = row == 2400u ? "Small Leather Bag" : "Traveler's Pouch";
                out.has_category_row = true; out.category_row = row == 2400u ? 4 : 5;
                out.has_item_type = true; out.item_type = 1;
                out.has_max_stack = true; out.max_stack = 1;
                out.has_max_durability = true; out.max_durability = 0xFFFFu;
                return true;
            }
            err = "not found";
            return false;
        };
        Fake fake;
        fake.settings["ServerCommands"] = 1;
        approve(fake, dir, "player_toolkit");
        Host host(fake.api, dir, reqs, configured_limits(fake.api));
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V5, host.ui_v5_service()) == BSX_OK);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(host.start());
        fake.frame(1);
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        for (int f = 2; f <= 10 && !fake.logged("player_toolkit: catalog ready items=2600"); ++f) {
            fake.frame(static_cast<uint64_t>(f));
        }
        on(host, 1);
        CHECK(fake.logged("player_toolkit: catalog ready items=2600 categories=3 max_row=2600"));

        auto* svc5 = static_cast<const bsx_lua_ui_service_v5*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V5));
        std::vector<bsx_lua_ui_panel_v5> snap(BSX_LUA_UI_V5_MAX_PANELS);
        CHECK(svc5->snapshot(svc5->context, snap.data(), snap.size()) == 1);
        const auto& p = snap[0];
        auto find_w = [&](uint32_t kind, const char* label) -> uint64_t {
            for (uint32_t i = 0; i < p.widget_count; ++i) {
                if (p.widgets[i].kind == kind && std::string(p.widgets[i].label) == label)
                    return p.widgets[i].widget_id;
            }
            return 0;
        };
        const auto catalog_lb = find_w(BSX_LUA_UI_LISTBOX, "Item Catalog");
        const auto cat_lb = find_w(BSX_LUA_UI_LISTBOX, "Categories");
        const auto search_in = find_w(BSX_LUA_UI_INPUT_TEXT, "Search Item");
        const auto clear_btn = find_w(BSX_LUA_UI_BUTTON, "Clear");
        const auto prev_btn = find_w(BSX_LUA_UI_BUTTON, "< Prev");
        const auto next_btn = find_w(BSX_LUA_UI_BUTTON, "Next >");
        const auto all_cats_btn = find_w(BSX_LUA_UI_BUTTON, "All Cats");
        const auto grant_btn = find_w(BSX_LUA_UI_BUTTON, "Grant Item");
        CHECK(catalog_lb && cat_lb && search_in && clear_btn && prev_btn && next_btn && all_cats_btn && grant_btn);

        auto read_lb = [&](uint64_t wid) -> std::string {
            uint32_t ver = 0;
            size_t bytes = 0;
            CHECK(svc5->copy_list_items(svc5->context, p.panel_id, wid, &ver, nullptr, 0, &bytes) == 1);
            std::string buf(bytes, '\0');
            CHECK(svc5->copy_list_items(svc5->context, p.panel_id, wid, &ver, buf.data(), buf.size(), &bytes) == 1);
            return buf;
        };

        // Page 1 shows rows 1..200; Next > shows rows 201..400; < Prev returns to page 1.
        std::string page1 = read_lb(catalog_lb);
        CHECK(page1.find("[Materials] 1: Material 1 (Item_1)") != std::string::npos);
        CHECK(page1.find("201: Material 201 (") == std::string::npos);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, next_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(11);
        std::string page2 = read_lb(catalog_lb);
        CHECK(page2.find("[Materials] 201: Material 201 (Item_201)") != std::string::npos);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, prev_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(12);
        CHECK(read_lb(catalog_lb).find("[Materials] 1: Material 1 (Item_1)") != std::string::npos);

        // Multi-token search finds items past the old 1500/2048 limits ("small bag" -> row 2400, "pouch" -> row 2550).
        CHECK(svc5->submit_action(svc5->context, p.panel_id, search_in, BSX_LUA_UI_INPUT_TEXT, 0, 0.0f, 0, "small bag", nullptr) == 1);
        fake.frame(13);
        CHECK(read_lb(catalog_lb).find("[Bags] 2400: Small Leather Bag (Item_Small_Bag)") != std::string::npos);

        CHECK(svc5->submit_action(svc5->context, p.panel_id, search_in, BSX_LUA_UI_INPUT_TEXT, 0, 0.0f, 0, "pouch", nullptr) == 1);
        fake.frame(14);
        CHECK(read_lb(catalog_lb).find("[Pouches] 2550: Traveler's Pouch (Item_Travel_Pouch)") != std::string::npos);

        // Categories listbox exposes categories past row 2000 ("Pouches (1)" at index 3: All=0, Bags=1, Materials=2, Pouches=3).
        CHECK(read_lb(cat_lb).find("Pouches (1)") != std::string::npos);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, clear_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, cat_lb, BSX_LUA_UI_LISTBOX, 0, 0.0f, 3, nullptr, nullptr) == 1);
        fake.frame(15);
        CHECK(read_lb(catalog_lb).find("2550: Traveler's Pouch (Item_Travel_Pouch)") != std::string::npos);

        // Searching "small bag" inside Pouches shows cross-category hint; clicking All Cats reveals row 2400, then Grant Item.
        CHECK(svc5->submit_action(svc5->context, p.panel_id, search_in, BSX_LUA_UI_INPUT_TEXT, 0, 0.0f, 0, "small bag", nullptr) == 1);
        fake.frame(16);
        CHECK(read_lb(catalog_lb).find("All Categories") != std::string::npos);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, all_cats_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(17);
        CHECK(read_lb(catalog_lb).find("[Bags] 2400: Small Leather Bag (Item_Small_Bag)") != std::string::npos);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, catalog_lb, BSX_LUA_UI_LISTBOX, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, grant_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(18);
        on(host, 1);
        CHECK(fix.inv_adds.size() == 1 && fix.inv_adds[0].row == 2400u && fix.inv_adds[0].count == 1);
    }
    // Gameplay Tweaks: manifest, graceful ServerCommands=0 refusal, and gameplay/bag controls.
    {
        std::ifstream in(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "gameplay_tweaks" / "script.json", std::ios::binary);
        CHECK(bool(in));
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto m = parse_manifest(text);
        CHECK(m.lua_api == 4 && m.changes && !m.native);
        CHECK((m.uses == std::vector<std::string>{"ui", "player", "snapshots", "inventory", "definitions", "server_commands"}));
        CHECK(std::find(m.ids.begin(), m.ids.end(), "ItemInfo::DisplayName") != m.ids.end());
        CHECK(std::find(m.ids.begin(), m.ids.end(), "Localization::sTextPoolManager") != m.ids.end());
    }
    {
        const auto dir = root / "tweaks-off";
        copy_example(dir, "gameplay_tweaks");
        ServerCommandsFixture fix;
        Fake fake;
        approve(fake, dir, "gameplay_tweaks");
        Host host(fake.api, dir, fix.requirements());
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(host.start());
        fake.frame(1);
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        fake.frame(2);
        on(host, 1);
        auto* svc2 = static_cast<const bsx_lua_ui_service_v2*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V2));
        std::vector<bsx_lua_ui_panel_v2> snap(BSX_LUA_UI_MAX_PANELS);
        CHECK(svc2->snapshot(svc2->context, snap.data(), snap.size()) == 3);
        uint64_t interact_cb = 0;
        for (uint32_t i = 0; i < snap[0].widget_count; ++i) {
            if (snap[0].widgets[i].kind == BSX_LUA_UI_CHECKBOX &&
                std::string(snap[0].widgets[i].label) == "Instant Interact")
                interact_cb = snap[0].widgets[i].widget_id;
        }
        CHECK(interact_cb != 0);
        CHECK(svc2->submit_action(svc2->context, snap[0].panel_id, interact_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr) == 1);
        fake.frame(3);
        on(host, 1);
        CHECK(fake.logged("Instant Interact blocked:") && !fix.interact_hold_active);
    }
    {
        struct TweaksFixture : BrowseFixture {
            ServerCommandsFixture srv;
            std::uintptr_t mgr_vtable[1] = {0x3100}, normal_vtable[1] = {0x3150}, child_vtable[1] = {0x3200};
            unsigned char actor_type[2]{0, 1};
            TweaksFixture() : BrowseFixture(3732) {
                std::snprintf(second_stat_text, sizeof second_stat_text, "%s", "Breath");
                item_rows[1980] = at(item_row);
                set(item_table, 8, uint32_t(1981));
                set(manager, 0, at(mgr_vtable));
                set(actor, 0, at(child_vtable));
                set(actor, 0x60, uint32_t(77));
                set(actor, 0x88, at(actor_type));
                set(equipment, 8, at(actor));
                set(holder, 8, at(actor));
                set(bucket0, 0x10, uint16_t(7));
                set(bucket1, 0x10, uint16_t(8));
                set(slots0, 0, uint64_t(1001));
                set(slots1, 0, uint64_t(1002));
                values["Actor::Key"] = {true, 0x60, "resolved"};
                values["InventoryBucket::Tag"] = {true, 0x10, "resolved"};
                values["InventoryItem::ItemNo"] = {true, 0, "resolved"};
                addresses["pa::ClientActorManager::vftable"] = {at(mgr_vtable), "resolved"};
                addresses["pa::ClientChildOnlyInGameActor::vftable"] = {at(child_vtable), "resolved"};
                addresses["pa::ClientNormalInGameActor::vftable"] = {at(normal_vtable), "resolved"};
            }
            Requirements requirements() {
                auto r = BrowseFixture::requirements();
                r.user = this;
                r.require_ids = [](void*, const std::vector<std::string>&) -> std::string { return {}; };
                r.exact_build = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.build; };
                r.install_server_queue = [](void* p, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    ++s.install_calls; return s.install_ok ? true : (e = s.install_error, false);
                };
                r.queue_stat_add = [](void* p, uint32_t id, int64_t d, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    ++s.queue_calls; if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.queued.emplace_back(id, d); return true;
                };
                r.queue_inventory_remove = [](void* p, uint16_t b, int16_t idx, int64_t c, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    ++s.queue_calls; if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.inv_removes.push_back({b, idx, c}); return true;
                };
                r.set_interact_hold = [](void* p, bool act, float sec, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.interact_hold_active = act; s.interact_hold_seconds = act ? sec : 0.0f; return true;
                };
                r.get_interact_hold = [](void* p, float& sec) {
                    const auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.interact_hold_active) return false; sec = s.interact_hold_seconds; return true;
                };
                r.set_durability_wear = [](void* p, float sc, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.durability_wear = sc; return true;
                };
                r.get_durability_wear = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.durability_wear; };
                r.set_gather_multiplier = [](void* p, int32_t m, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.gather_mult = m; return true;
                };
                r.get_gather_multiplier = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.gather_mult; };
                r.set_damage_dealt = [](void* p, float sc, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.damage_dealt = sc; return true;
                };
                r.get_damage_dealt = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.damage_dealt; };
                r.set_damage_taken = [](void* p, float sc, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.damage_taken = sc; return true;
                };
                r.get_damage_taken = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.damage_taken; };
                r.set_skill_xp_multiplier = [](void* p, float m, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.skill_xp_mult = m; return true;
                };
                r.get_skill_xp_multiplier = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.skill_xp_mult; };
                r.set_ammo_saving = [](void* p, bool en, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.ammo_saving = en; return true;
                };
                r.get_ammo_saving = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.ammo_saving; };
                r.set_infinite_items = [](void* p, int32_t m, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.infinite_items = m; return true;
                };
                r.get_infinite_items = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.infinite_items; };
                r.set_stamina_cost_scale = [](void* p, float sc, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.stamina_cost_scale = sc; return true;
                };
                r.get_stamina_cost_scale = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.stamina_cost_scale; };
                r.set_mp_cost_scale = [](void* p, float sc, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.mp_cost_scale = sc; return true;
                };
                r.get_mp_cost_scale = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.mp_cost_scale; };
                r.set_flight_freedom = [](void* p, bool en, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.flight_freedom = en; return true;
                };
                r.get_flight_freedom = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.flight_freedom; };
                r.set_no_timewrap_cooldown = [](void* p, bool en, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.no_timewrap_cooldown = en; return true;
                };
                r.get_no_timewrap_cooldown = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.no_timewrap_cooldown; };
                r.set_parry_window_scale = [](void* p, float sc, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.parry_window_scale = sc; return true;
                };
                r.get_parry_window_scale = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.parry_window_scale; };
                r.set_menu_time_scale = [](void* p, bool a, float sc, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.menu_time_scale_active = a; s.menu_time_scale = a ? sc : 0.3f; return true;
                };
                r.get_menu_time_scale = [](void* p, float& sc) {
                    const auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.menu_time_scale_active) return false;
                    sc = s.menu_time_scale; return true;
                };
                r.set_camera_fov = [](void* p, bool a, float d, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.camera_fov_active = a; s.camera_fov = a ? d : 70.0f; return true;
                };
                r.get_camera_fov = [](void* p, float& d) {
                    const auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.camera_fov_active) return false;
                    d = s.camera_fov; return true;
                };
                r.set_free_fly = [](void* p, bool en, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.free_fly = en; return true;
                };
                r.get_free_fly = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.free_fly; };
                r.set_fly_speed = [](void* p, float v, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.fly_speed = v; return true;
                };
                r.get_fly_speed = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.fly_speed; };
                r.set_move_speed = [](void* p, float v, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.move_speed = v; return true;
                };
                r.get_move_speed = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.move_speed; };
                r.set_jump_scale = [](void* p, float v, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.jump_scale = v; return true;
                };
                r.get_jump_scale = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.jump_scale; };
                r.set_game_speed = [](void* p, bool a, float v, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.game_speed_active = a; s.game_speed = a ? v : 1.0f; return true;
                };
                r.get_game_speed = [](void* p, float& v) {
                    const auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.game_speed_active) return false;
                    v = s.game_speed; return true;
                };
                r.set_stealth = [](void* p, bool en, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.stealth = en; return true;
                };
                r.get_stealth = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.stealth; };
                r.set_no_wanted = [](void* p, bool en, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.no_wanted = en; return true;
                };
                r.get_no_wanted = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.no_wanted; };
                r.set_shop_price_scale = [](void* p, float v, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.shop_price_scale = v; return true;
                };
                r.get_shop_price_scale = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.shop_price_scale; };
                r.set_craft_cost_scale = [](void* p, float v, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.craft_cost_scale = v; return true;
                };
                r.get_craft_cost_scale = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.craft_cost_scale; };
                r.set_map_zoom_scale = [](void* p, float v, std::string& e) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    if (!s.queue_ok) { e = s.queue_error; return false; }
                    s.map_zoom_scale = v; return true;
                };
                r.get_map_zoom_scale = [](void* p) { return static_cast<TweaksFixture*>(p)->srv.map_zoom_scale; };
                r.reset_server_queue = [](void* p) {
                    auto& s = static_cast<TweaksFixture*>(p)->srv;
                    ++s.reset_calls; s.interact_hold_active = false; s.interact_hold_seconds = 0.0f;
                    s.durability_wear = 1.0f; s.gather_mult = 1; s.damage_dealt = 1.0f; s.damage_taken = 1.0f;
                    s.skill_xp_mult = 1.0f; s.ammo_saving = false; s.infinite_items = 0;
                    s.stamina_cost_scale = 1.0f; s.mp_cost_scale = 1.0f; s.flight_freedom = false;
                    s.no_timewrap_cooldown = false; s.parry_window_scale = 1.0f;
                    s.menu_time_scale_active = false; s.camera_fov_active = false;
                    s.free_fly = false; s.fly_speed = 25.0f; s.move_speed = 1.0f; s.jump_scale = 1.0f;
                    s.game_speed_active = false; s.game_speed = 1.0f; s.stealth = false;
                    s.no_wanted = false; s.shop_price_scale = 1.0f;
                    s.craft_cost_scale = 1.0f; s.map_zoom_scale = 1.0f;
                };
                return r;
            }
        } fix;
        const auto dir = root / "tweaks-on";
        copy_example(dir, "gameplay_tweaks");
        Fake fake;
        ExampleHotkeys hk;
        hk.attach(fake);
        fake.settings["ServerCommands"] = 1;
        approve(fake, dir, "gameplay_tweaks");
        Host host(fake.api, dir, fix.requirements(), configured_limits(fake.api));
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V5, host.ui_v5_service()) == BSX_OK);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(host.start());
        fake.frame(1);
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        fake.frame(2);
        on(host, 1);
        CHECK(fake.logged("GAMEPLAY_TWEAKS_READY"));
        CHECK(fake.logged("discovered breath stat Breath [id:1]"));
        auto* svc5 = static_cast<const bsx_lua_ui_service_v5*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V5));
        CHECK(svc5 != nullptr);
        std::vector<bsx_lua_ui_panel_v5> snap(BSX_LUA_UI_V5_MAX_PANELS);
        CHECK(svc5->snapshot(svc5->context, snap.data(), snap.size()) == 3);
        const auto& p = snap[0];
        const auto& p2 = snap[1];
        const auto& p3 = snap[2];
        CHECK(std::string(p.title) == "Gameplay Tweaks" && p.widget_count <= BSX_LUA_UI_V5_MAX_WIDGETS);
        CHECK(std::string(p2.title) == "Combat & Exploration" && p2.widget_count <= BSX_LUA_UI_V5_MAX_WIDGETS);
        CHECK(std::string(p3.title) == "Movement & World" && p3.widget_count <= BSX_LUA_UI_V5_MAX_WIDGETS);
        auto find_w_in = [&](const bsx_lua_ui_panel_v5& pnl, uint32_t kind, const char* label) -> uint64_t {
            for (uint32_t i = 0; i < pnl.widget_count; ++i) {
                if (pnl.widgets[i].kind == kind && std::string(pnl.widgets[i].label) == label)
                    return pnl.widgets[i].widget_id;
            }
            return 0;
        };
        auto find_w = [&](uint32_t kind, const char* label) -> uint64_t {
            return find_w_in(p, kind, label);
        };
        const auto interact_cb = find_w(BSX_LUA_UI_CHECKBOX, "Instant Interact");
        const auto unbreak_cb = find_w(BSX_LUA_UI_CHECKBOX, "Unbreakable Gear");
        const auto breath_cb = find_w(BSX_LUA_UI_CHECKBOX, "Keep Breath (O2)");
        const auto hud_cb = find_w(BSX_LUA_UI_CHECKBOX, "Mini HUD");
        const auto god_cb = find_w(BSX_LUA_UI_CHECKBOX, "God Mode");
        const auto gather_sl = find_w(BSX_LUA_UI_SLIDER, "Gather Multiplier");
        const auto dealt_sl = find_w(BSX_LUA_UI_SLIDER, "Damage Dealt");
        const auto reset_btn = find_w(BSX_LUA_UI_BUTTON, "Reset Gameplay");
        const auto load_bag = find_w(BSX_LUA_UI_BUTTON, "Load Bag");
        const auto bag_listbox = find_w(BSX_LUA_UI_LISTBOX, "Bag Items");
        const auto remove1_btn = find_w(BSX_LUA_UI_BUTTON, "Remove 1");
        const auto flight_cb = find_w_in(p2, BSX_LUA_UI_CHECKBOX, "Mount Flight Freedom (No-Fly)");
        const auto ammo_cb = find_w_in(p2, BSX_LUA_UI_CHECKBOX, "Ammo Saving");
        const auto fov_sl = find_w_in(p2, BSX_LUA_UI_SLIDER, "Camera FOV (deg)");
        const auto craft_sl = find_w_in(p2, BSX_LUA_UI_SLIDER, "Craft Cost Scale (0=Free)");
        const auto mapzoom_sl = find_w_in(p2, BSX_LUA_UI_SLIDER, "Map Zoom Scale");
        const auto reset_ext_btn = find_w_in(p2, BSX_LUA_UI_BUTTON, "Reset Extended");
        const auto free_fly_cb = find_w_in(p3, BSX_LUA_UI_CHECKBOX, "Free Fly (WASD/Space/Ctrl/Shift)");
        const auto stealth_cb = find_w_in(p3, BSX_LUA_UI_CHECKBOX, "Stealth (Hide from NPCs)");
        const auto no_wanted_cb = find_w_in(p3, BSX_LUA_UI_CHECKBOX, "No Bounty / Crime");
        const auto move_sl = find_w_in(p3, BSX_LUA_UI_SLIDER, "Move Speed");
        const auto shop_sl = find_w_in(p3, BSX_LUA_UI_SLIDER, "Shop Price Scale");
        const auto reset_mw_btn = find_w_in(p3, BSX_LUA_UI_BUTTON, "Reset Movement & World");
        const auto free_fly_hk = find_w_in(p3, BSX_LUA_UI_HOTKEY, "Free Fly Hotkey");
        const auto profile_cmb = find_w_in(p3, BSX_LUA_UI_COMBO, "Profile");
        const auto load_prof_btn = find_w_in(p3, BSX_LUA_UI_BUTTON, "Load Profile");
        const auto save_prof_btn = find_w_in(p3, BSX_LUA_UI_BUTTON, "Save Profile");
        const auto save_ini_btn = find_w_in(p3, BSX_LUA_UI_BUTTON, "Save Defaults to INI");
        CHECK(free_fly_hk && profile_cmb && load_prof_btn && save_prof_btn && save_ini_btn);
        CHECK(interact_cb && unbreak_cb && breath_cb && hud_cb && god_cb && gather_sl && dealt_sl && reset_btn && load_bag && bag_listbox && remove1_btn);
        CHECK(flight_cb && ammo_cb && fov_sl && craft_sl && mapzoom_sl && reset_ext_btn);
        CHECK(free_fly_cb && stealth_cb && no_wanted_cb && move_sl && shop_sl && reset_mw_btn);

        CHECK(svc5->submit_action(svc5->context, p.panel_id, interact_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, unbreak_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, god_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, hud_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, gather_sl, BSX_LUA_UI_SLIDER, 0, 5.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, dealt_sl, BSX_LUA_UI_SLIDER, 0, 2.5f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, load_bag, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p2.panel_id, flight_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p2.panel_id, ammo_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p2.panel_id, fov_sl, BSX_LUA_UI_SLIDER, 0, 92.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p2.panel_id, craft_sl, BSX_LUA_UI_SLIDER, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p2.panel_id, mapzoom_sl, BSX_LUA_UI_SLIDER, 0, 2.25f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, free_fly_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, stealth_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, no_wanted_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, move_sl, BSX_LUA_UI_SLIDER, 0, 2.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, shop_sl, BSX_LUA_UI_SLIDER, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(3);
        on(host, 1);
        CHECK(fix.srv.interact_hold_active && fix.srv.interact_hold_seconds == 0.0f);
        CHECK(fix.srv.durability_wear == 0.0f && fix.srv.gather_mult == 5);
        CHECK(fix.srv.damage_dealt == 2.5f && fix.srv.damage_taken == 0.0f);
        CHECK(fix.srv.flight_freedom && fix.srv.ammo_saving && fix.srv.camera_fov_active && fix.srv.camera_fov == 92.0f);
        CHECK(fix.srv.craft_cost_scale == 0.0f && fix.srv.map_zoom_scale == 2.25f);
        CHECK(fix.srv.free_fly && fix.srv.stealth && fix.srv.no_wanted && fix.srv.move_speed == 2.0f && fix.srv.shop_price_scale == 0.0f);
        CHECK(svc5->snapshot(svc5->context, snap.data(), snap.size()) == 4);
        CHECK(snap[3].widget_count >= 1 && snap[3].widgets[0].kind == BSX_LUA_UI_HUD_CONFIG &&
              snap[3].widgets[0].bool_value == 1 && std::string(snap[3].title) == "Gameplay HUD");
        bool saw_localized_bag = false;
        {
            uint32_t lb_ver = 0;
            size_t lb_bytes = 0;
            if (svc5->copy_list_items(svc5->context, p.panel_id, bag_listbox, &lb_ver, nullptr, 0, &lb_bytes) == 1 && lb_bytes > 0) {
                std::string lb_buf(lb_bytes, '\0');
                if (svc5->copy_list_items(svc5->context, p.panel_id, bag_listbox, &lb_ver, lb_buf.data(), lb_buf.size(), &lb_bytes) == 1) {
                    saw_localized_bag = (lb_buf.find("Copper Coin") != std::string::npos);
                }
            }
        }
        CHECK(saw_localized_bag);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, remove1_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(4);
        CHECK(fix.srv.inv_removes.size() == 1 && fix.srv.inv_removes[0].count == 1 && fix.srv.inv_removes[0].bucket == 7);
        CHECK(svc5->submit_action(svc5->context, p.panel_id, reset_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p2.panel_id, reset_ext_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, reset_mw_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(5);
        CHECK(!fix.srv.interact_hold_active && fix.srv.durability_wear == 1.0f && fix.srv.gather_mult == 1 &&
              fix.srv.damage_dealt == 1.0f && fix.srv.damage_taken == 1.0f &&
              !fix.srv.flight_freedom && !fix.srv.ammo_saving && !fix.srv.camera_fov_active &&
              !fix.srv.free_fly && !fix.srv.stealth && !fix.srv.no_wanted &&
              fix.srv.move_speed == 1.0f && fix.srv.shop_price_scale == 1.0f);

        // Wave A: Free Fly Hotkey rebind, preset/JSON profile save/load, Save Defaults to INI, and toasts.
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, free_fly_hk, BSX_LUA_UI_HOTKEY, 0, 0.0f, 0, "ctrl+shift+f7", nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, profile_cmb, BSX_LUA_UI_COMBO, 0, 0.0f, 1, nullptr, nullptr) == 1); // Combat
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, load_prof_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(6);
        CHECK(svc5->snapshot(svc5->context, snap.data(), snap.size()) == 4);
        {
            bool found_hk = false;
            for (uint32_t i = 0; i < snap[2].widget_count; ++i) {
                if (snap[2].widgets[i].widget_id == free_fly_hk) {
                    found_hk = (std::string(snap[2].widgets[i].text_value) == "ctrl+shift+f7");
                }
            }
            CHECK(found_hk);
        }
        CHECK(fix.srv.damage_dealt > 1.0f && fix.srv.parry_window_scale > 1.0f);

        CHECK(svc5->submit_action(svc5->context, p3.panel_id, profile_cmb, BSX_LUA_UI_COMBO, 0, 0.0f, 3, nullptr, nullptr) == 1); // Custom 1
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, save_prof_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, save_ini_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(7);
        HostTestAccess::finish_writes(host);
        CHECK(fs::exists(dir / "gameplay_tweaks/data/profiles/custom_1.json"));
        {
            std::ifstream ini_in(dir / "gameplay_tweaks/settings.ini", std::ios::binary);
            const std::string ini_txt((std::istreambuf_iterator<char>(ini_in)), std::istreambuf_iterator<char>());
            CHECK(ini_txt.find("FreeFlyHotkey=ctrl+shift+f7") != std::string::npos);
        }

        // Reset via Default preset, then reload Custom 1 from JSON to verify round-trip restore.
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, profile_cmb, BSX_LUA_UI_COMBO, 0, 0.0f, 0, nullptr, nullptr) == 1); // Default
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, load_prof_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(8);
        CHECK(fix.srv.damage_dealt == 1.0f && fix.srv.parry_window_scale == 1.0f);
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, profile_cmb, BSX_LUA_UI_COMBO, 0, 0.0f, 3, nullptr, nullptr) == 1); // Custom 1
        CHECK(svc5->submit_action(svc5->context, p3.panel_id, load_prof_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(9);
        on(host, 1);
        CHECK(fix.srv.damage_dealt > 1.0f && fix.srv.parry_window_scale > 1.0f);
        CHECK(!fix.srv.free_fly);
        hk.press();
        fake.frame(10);
        CHECK(fix.srv.free_fly && hk.removed >= 1);
        {
            std::array<bsx_lua_toast_v1, BSX_LUA_TOAST_MAX_ACTIVE> tw_toasts{};
            CHECK(host.toast_service()->snapshot(host.toast_service()->context, tw_toasts.data(), tw_toasts.size()) >= 3);
        }

        // Fast-travel / save reload must preserve configured tweaks and re-apply them on the new world_ready.
        fix.srv.damage_dealt = 1.0f;
        fix.srv.parry_window_scale = 1.0f;
        bsx_load_request_event lr{sizeof lr, nullptr, 1, 1};
        bsx_world_ready_event wr2{sizeof wr2, 2, nullptr, 0, 1};
        fake.send(BSX_EVENT_LOAD_REQUEST, &lr);
        fake.frame(11);
        fake.send(BSX_EVENT_WORLD_READY, &wr2);
        fake.frame(12);
        on(host, 1);
        CHECK(fix.srv.damage_dealt > 1.0f && fix.srv.parry_window_scale > 1.0f);
    }
    // Crimson Frame (crimson_frame): manifest, 4 panels, Free Cam, Roll, FOV, DOF presets, raycast teleport, bookmarks JSON, INI save.
    {
        const auto psp_dir = fs::u8path(BSX_LUA_EXAMPLES_DIR).parent_path() / "cookbook" / "crimson_frame";
        std::ifstream in(psp_dir / "script.json", std::ios::binary);
        CHECK(bool(in));
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto m = parse_manifest(text);
        CHECK(m.lua_api == 9 && m.changes && !m.native);
        CHECK((m.uses == std::vector<std::string>{"ui", "hud", "camera", "photo", "snapshots", "positions", "world", "server_commands"}));
        CHECK(std::find(m.ids.begin(), m.ids.end(), "WorldSystem::sInstance") != m.ids.end());
        CHECK(std::find(m.ids.begin(), m.ids.end(), "ViewRenderer::sInstance") != m.ids.end());
    }
    {
        const auto psp_src = fs::u8path(BSX_LUA_EXAMPLES_DIR).parent_path() / "cookbook" / "crimson_frame";
        const auto dir = root / "photo-studio-pose";
        fs::create_directories(dir);
        fs::copy(psp_src, dir / "crimson_frame", fs::copy_options::recursive);
        // First launch, then two approved configurations without ServerCommands:
        // a build missing photo support, and a build with client-side posing.
        for (const int mode : {0, 1, 2}) {
            ServerCommandsFixture startup_fix;
            auto startup_req = startup_fix.requirements();
            startup_req.photo_availability = [](void*) { return PhotoAvailabilityConfig{}; };
            if (mode == 2) startup_req.photo_availability = [](void*) {
                return PhotoAvailabilityConfig{true, true, true, true, true, true, true, true, true};
            };
            Fake startup;
            ExampleHotkeys keys;
            keys.attach(startup);
            if (mode != 0) approve(startup, dir, "crimson_frame");
            Host initial(startup.api, dir, startup_req, configured_limits(startup.api));
            CHECK(initial.start());
            startup.frame(1);
            bsx_world_ready_event ready{sizeof ready, 1, nullptr, 0, 1};
            startup.send(BSX_EVENT_WORLD_READY, &ready);
            startup.frame(2);
            CHECK(initial.status().size() == 1 && initial.status()[0].error_count == 0);
            auto* ui = initial.ui_v5_service();
            std::vector<bsx_lua_ui_panel_v5> panels(5);
            const auto count = ui->snapshot(ui->context, panels.data(), panels.size());
            if (mode == 0) {
                CHECK(count == 1 && panels[0].widget_count == 1 && panels[0].widgets[0].kind == BSX_LUA_UI_TEXT);
                CHECK(!keys.fn && !startup.logged("PHOTO_STUDIO_POSE_READY"));
            } else {
                CHECK(count == 4);
                CHECK(startup.logged(mode == 2 ? "PHOTO_STUDIO_POSE_READY" : "PHOTO_STUDIO_POSE_UNAVAILABLE"));
                bool has_poses = false;
                for (uint32_t p = 0; p < count; ++p) {
                    for (uint32_t w = 0; w < panels[p].widget_count; ++w) {
                        const std::string label = panels[p].widgets[w].label;
                        if (label == "Pose Catalog") has_poses = true;
                        CHECK(label != "Free Cam" && label != "TP Crosshair");
                    }
                }
                CHECK(has_poses == (mode == 2));
            }
        }
        ServerCommandsFixture fix;
        Fake fake;
        ExampleHotkeys hk;
        hk.attach(fake);
        fake.settings["ServerCommands"] = 1;
        approve(fake, dir, "crimson_frame");
        auto photo_req = fix.requirements();
        photo_req.address = [](void*, std::string_view name) -> Address {
            static const uint32_t clock[8]{7, 9, 24, 17};
            if (name == "FieldTime::sClientTime") return {reinterpret_cast<uintptr_t>(clock), "resolved"};
            return {0, "unresolved"};
        };
        photo_req.photo_availability = [](void*) {
            return PhotoAvailabilityConfig{true, true, true, true, true, true, true, true, true};
        };
        Host host(fake.api, dir, photo_req, configured_limits(fake.api));
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V5, host.ui_v5_service()) == BSX_OK);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(host.start());
        fake.frame(1);
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        fake.frame(2);
        on(host, 1);
        CHECK(fake.logged("PHOTO_STUDIO_POSE_READY"));
        auto* svc5 = static_cast<const bsx_lua_ui_service_v5*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V5));
        CHECK(svc5 != nullptr);
        std::vector<bsx_lua_ui_panel_v5> snap(BSX_LUA_UI_V5_MAX_PANELS);
        CHECK(svc5->snapshot(svc5->context, snap.data(), snap.size()) == 4);
        CHECK(snap[0].widget_count <= BSX_LUA_UI_V5_MAX_WIDGETS);
        auto find_w = [](const bsx_lua_ui_panel_v5& pnl, uint32_t kind, const char* label) -> uint64_t {
            for (uint32_t i = 0; i < pnl.widget_count; ++i) {
                if (pnl.widgets[i].kind == kind && std::string(pnl.widgets[i].label) == label)
                    return pnl.widgets[i].widget_id;
            }
            return 0;
        };
        const auto fc_cb = find_w(snap[0], BSX_LUA_UI_CHECKBOX, "Free Cam");
        const auto roll_sl = find_w(snap[0], BSX_LUA_UI_SLIDER, "Roll (deg)");
        const auto fov_sl = find_w(snap[0], BSX_LUA_UI_SLIDER, "FOV (deg)");
        const auto tp_cross = find_w(snap[0], BSX_LUA_UI_BUTTON, "TP Crosshair");
        const auto save_shot = find_w(snap[0], BSX_LUA_UI_BUTTON, "Save Shot");
        const auto load_shot = find_w(snap[0], BSX_LUA_UI_BUTTON, "Load Shot");
        const auto reset_view = find_w(snap[0], BSX_LUA_UI_BUTTON, "Reset View");
        const auto save_ini = find_w(snap[0], BSX_LUA_UI_BUTTON, "Save INI");
        const auto portrait = find_w(snap[0], BSX_LUA_UI_BUTTON, "Portrait");
        CHECK(fc_cb && roll_sl && fov_sl && tp_cross && save_shot && load_shot && reset_view && save_ini && portrait);

        uint64_t hide_props_cb = 0;
        uint8_t hide_props_val = 1;
        for (uint32_t i = 0; i < snap[1].widget_count; ++i) {
            const auto& w = snap[1].widgets[i];
            if (w.kind == BSX_LUA_UI_CHECKBOX && std::string(w.label) == "Hide Idle Props") {
                hide_props_cb = w.widget_id;
                hide_props_val = w.bool_value;
                break;
            }
        }
        CHECK(hide_props_cb != 0 && hide_props_val == 0);

        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, fc_cb, BSX_LUA_UI_CHECKBOX, 1, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, roll_sl, BSX_LUA_UI_SLIDER, 0, 15.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, fov_sl, BSX_LUA_UI_SLIDER, 0, 82.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, tp_cross, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, portrait, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, save_shot, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, save_ini, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(3);
        on(host, 1);
        CHECK(fix.free_cam && fix.camera_roll_deg == 15.0f && fix.camera_fov == 82.0f &&
              fix.dof.override_active && fix.dof.enabled && fix.dof.focal_length == 85.0f &&
              fix.teleports.size() == 1 && fix.teleports[0].snap_ground);
        HostTestAccess::finish_writes(host);
        CHECK(fs::exists(dir / "crimson_frame/data/bookmarks.json"));

        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, reset_view, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(4);
        CHECK(!fix.free_cam && fix.camera_roll_deg == 0.0f && !fix.camera_fov_active);
        CHECK(svc5->submit_action(svc5->context, snap[0].panel_id, load_shot, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr, nullptr) == 1);
        fake.frame(5);
        CHECK(fix.free_cam && fix.free_cam_pos_set && fix.camera_roll_deg == 15.0f && fix.camera_fov == 82.0f);
        CHECK(std::abs(fix.free_cam_direction.pitch + 0.5236f) < 0.001f);

        // A paused script misses SAVE_LOAD and receives WORLD_READY on resume.
        // Resetting the environment must never submit the old save's clock.
        const auto apply_env = find_w(snap[2], BSX_LUA_UI_BUTTON, "Apply Env");
        const auto reset_env = find_w(snap[2], BSX_LUA_UI_BUTTON, "Reset Env");
        CHECK(apply_env && reset_env);
        CHECK(svc5->submit_action(svc5->context, snap[2].panel_id, apply_env, BSX_LUA_UI_BUTTON, 0, 0, 0, nullptr, nullptr) == 1);
        fake.frame(6);
        CHECK(fix.times.size() == 1);
        CHECK(HostTestAccess::set_paused(host, "crimson_frame", true));
        bsx_save_load_event load{sizeof load, 5, 108, 0};
        fake.send(BSX_EVENT_SAVE_LOAD, &load);
        fake.frame(7);
        bsx_world_ready_event next_world{sizeof next_world, 2, nullptr, 0, 1};
        fake.send(BSX_EVENT_WORLD_READY, &next_world);
        fake.frame(8);
        CHECK(fix.times.empty());
        CHECK(HostTestAccess::set_paused(host, "crimson_frame", false));
        fake.frame(9);
        CHECK(svc5->submit_action(svc5->context, snap[2].panel_id, reset_env, BSX_LUA_UI_BUTTON, 0, 0, 0, nullptr, nullptr) == 1);
        fake.frame(10);
        on(host, 1);
        CHECK(fix.times.empty());
    }
    // Appearance Studio: manifest, observed parts, hide/show/native/clear, JSON preset round-trip, customization.
    {
        std::ifstream in(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "appearance_studio" / "script.json", std::ios::binary);
        CHECK(bool(in));
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto m = parse_manifest(text);
        CHECK(m.lua_api == 4 && m.changes && !m.native);
        CHECK((m.uses == std::vector<std::string>{"ui", "player", "snapshots", "inventory", "definitions", "server_commands"}));
        for (const char* need : {"CommonEquipSlotActorComponent::StorageOffset", "EquipmentSlotRecord::Stride",
                                 "EquipmentSlotRecord::SlotTag", "ItemInfo::DisplayName", "Localization::sTextPoolManager"}) {
            CHECK(std::find(m.ids.begin(), m.ids.end(), need) != m.ids.end());
        }
    }
    {
        const auto dir = root / "appearance-studio";
        copy_example(dir, "appearance_studio");
        ServerCommandsFixture fix;
        Fake fake;
        fake.settings["ServerCommands"] = 1;
        approve(fake, dir, "appearance_studio");
        Host host(fake.api, dir, fix.requirements(), configured_limits(fake.api));
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V2, host.ui_v2_service()) == BSX_OK);
        CHECK(fake.api.register_service(fake.api.self, BSX_LUA_UI_SERVICE_V5, host.ui_v5_service()) == BSX_OK);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(host.start());
        fake.frame(1);
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        fake.frame(2);
        on(host, 1);
        CHECK(fake.logged("APPEARANCE_STUDIO_READY"));
        auto* svc2 = static_cast<const bsx_lua_ui_service_v2*>(fake.api.get_service(BSX_LUA_UI_SERVICE_V2));
        std::vector<bsx_lua_ui_panel_v2> snap(BSX_LUA_UI_MAX_PANELS);
        CHECK(svc2->snapshot(svc2->context, snap.data(), snap.size()) == 1);
        CHECK(snap[0].widget_count <= BSX_LUA_UI_MAX_WIDGETS);
        auto find_w = [&](uint32_t kind, const char* label) -> uint64_t {
            for (uint32_t i = 0; i < snap[0].widget_count; ++i) {
                if (snap[0].widgets[i].kind == kind && std::string(snap[0].widgets[i].label) == label)
                    return snap[0].widgets[i].widget_id;
            }
            return 0;
        };
        const auto hide_btn = find_w(BSX_LUA_UI_BUTTON, "Hide (0)");
        const auto clear_btn = find_w(BSX_LUA_UI_BUTTON, "Clear All Overrides");
        const auto save_pre = find_w(BSX_LUA_UI_BUTTON, "Save Preset");
        const auto load_pre = find_w(BSX_LUA_UI_BUTTON, "Load Preset");
        CHECK(hide_btn && clear_btn && save_pre && load_pre);

        CHECK(svc2->submit_action(svc2->context, snap[0].panel_id, hide_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        CHECK(svc2->submit_action(svc2->context, snap[0].panel_id, save_pre, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        fake.frame(3);
        CHECK(fix.parts[0].override_mode == 0 || fix.parts[1].override_mode == 0);
        HostTestAccess::finish_writes(host);
        CHECK(fs::exists(dir / "appearance_studio/data/preset_1.json"));

        CHECK(svc2->submit_action(svc2->context, snap[0].panel_id, clear_btn, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        fake.frame(4);
        CHECK(fix.parts[0].override_mode == -1 && fix.parts[1].override_mode == -1);
        CHECK(svc2->submit_action(svc2->context, snap[0].panel_id, load_pre, BSX_LUA_UI_BUTTON, 0, 0.0f, 0, nullptr) == 1);
        fake.frame(5);
        CHECK(fix.parts[0].override_mode == 0 || fix.parts[1].override_mode == 0);
    }
    // HUD Overlay: safe-tier manifest, MCM menu, camera world_to_screen, bsx.draw primitives.
    {
        std::ifstream in(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "hud_overlay" / "script.json", std::ios::binary);
        CHECK(bool(in));
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto m = parse_manifest(text);
        CHECK(m.lua_api == 4 && !m.changes && !m.native);
        CHECK((m.uses == std::vector<std::string>{"ui", "player", "snapshots", "positions"}));
    }
    {
        const auto dir = root / "hud-overlay";
        copy_example(dir, "hud_overlay");
        ServerCommandsFixture fix;
        Fake fake;
        ExampleHotkeys hk;
        hk.attach(fake);
        fake.settings["SnapshotProvider"] = 1;
        Host host(fake.api, dir, fix.requirements(), configured_limits(fake.api));
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 1};
        CHECK(host.start());
        fake.frame(1);
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        fake.frame(2);
        on(host, 1);
        CHECK(fake.logged("HUD_OVERLAY_READY"));
        auto* dsvc = host.draw_service();
        std::array<bsx_lua_draw_primitive_v1, BSX_LUA_DRAW_MAX_PRIMITIVES> prims{};
        CHECK(dsvc && dsvc->snapshot(dsvc->context, prims.data(), prims.size()) >= 4);
    }
}

void more_examples(const fs::path& root) {
    check_example_manifest("item_tracker", {"WorldSystem::sInstance", "WorldSystem::ActorManager",
        "ClientActorManager::ControlledActor", "Actor::Components", "ActorComponents::Inventory",
        "pa::ClientInventoryActorComponent::vftable", "InventoryHolder::Buckets", "InventoryHolder::BucketCount",
        "InventoryBucket::SlotCount", "InventoryItem::Stride", "InventoryItem::Row", "InventoryItem::Amount",
        "ItemInfoManager::sInstance", "pa::ItemInfoManager::vftable", "ItemInfoManager::sEmptyRow",
        "DefinitionTable::Capacity", "DefinitionTable::CachedRows", "DefinitionRow::Key", "DefinitionRow::InternalName"});
    check_example_manifest("clock_log", {"FieldTime::sClientTime", "WorldSystem::sInstance", "WorldSystem::RenderManager",
        "RenderManager::WeatherState", "WeatherState::Resource", "WeatherResource::Climate", "Climate::RainBase", "Climate::SnowBase"});
    check_example_manifest("key_echo", {});
    item_tracker_example(root / "item-tracker");
    clock_log_example(root / "clock-log");
    key_echo_example(root / "key-echo");
    api4_flagship_examples(root / "api4-flagship");
}
