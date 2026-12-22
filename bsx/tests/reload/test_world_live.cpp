// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Real BSX loader, deferred overlay and DLL swaps. Only world data and inputs are simulated.
#include "test_overlay.hpp"
#include "../../src/world.hpp"
#include <bsx/world.h>

namespace {
int64_t hp = 72, delta = 0;
uint32_t key = 123, attempts = 0;
bool deny = true, dead = false;
NativeUiAction during_sample{};
// What BSX.World/1 reads from the game, without a game.
bsx::WorldBackend world(NativeUiStore& ui) {
    bsx::WorldBackend backend;
    backend.install = [] { return std::string{}; };
    backend.snapshot = [&ui](uint32_t, bool, bsx::WorldView& out, std::string&) {
        if (during_sample.widget_id) {
            // FRAME has drained its deferred actions, but the old panel is still visible.
            ui.enqueue_action(during_sample);
            during_sample = {};
        }
        bsx_world_actor_v1 actor{};
        actor.struct_size = sizeof(actor);
        actor.controlled = actor.has_position = actor.has_dead = 1;
        actor.dead = dead;
        actor.position[0] = 123.5;
        out.controlled = 1000u + key;
        out.controlled_key = key;
        out.total_count = 1;
        out.actors.push_back(actor);
        return true;
    };
    backend.read_stat = [](uintptr_t actor, uint32_t stat, bsx_world_stat_v1& out, std::string&) {
        CHECK(actor == 1000u + key && !stat);
        out.current = hp;
        out.max = 100;
        return true;
    };
    return backend;
}
// The table BSX.Lua registers. BSX uses its commands only.
bsx_world_service_v1 commands() {
    bsx_world_service_v1 service{};
    service.struct_size = sizeof(service);
    service.api_version = 1;
    service.queue_stat_add = [](void*, uint32_t stat, int64_t amount, char*, size_t) {
        CHECK(!stat && amount > 0 && amount <= 100 - hp);
        ++attempts;
        if (deny) return BSX_E_UNAVAILABLE;
        delta = amount;
        return BSX_OK;
    };
    return service;
}
}

int main(int argc, char** argv) {
    CHECK(argc == 4 || argc == 5);
    const auto root = fs::absolute("hud " + std::to_string(GetCurrentProcessId()));
    const auto plugins = root / "plugins", dir = plugins / "WorldHudReload";
    CHECK(fs::create_directories(dir));
    auto host = plugins / "WorldHudReload.dll";
    CHECK(fs::copy_file(argv[1], host));
    CHECK(fs::copy_file(argv[2], dir / "WorldHudReload.A.dll"));
    CHECK(fs::copy_file(argv[3], dir / "WorldHudReload.B.dll"));

    bsx::Config config{};
    config.plugin_dir = plugins;
    config.log_path = root / "bsx.log";
    config.locale_use_default_option_file = false;
    config.cdal_error = "offline, game hooks disabled";
    config.enable_event = [](uint32_t) { return std::string{}; };
    bsx_plugin provider;
    provider.name = "Offline services";
    provider.ready = provider.decided = true;
    provider.state = BSX_PLUGIN_LOADED;
    bsx_plugin lua;
    lua.name = "BSX.Lua";
    lua.ready = lua.decided = true;
    lua.state = BSX_PLUGIN_LOADED;
    NativeUiStore ui;
    bsx::Loader loader(config);
    loader.set_world_backend(world(ui));
    Overlay overlay{&loader, &provider, &ui};
    ui.set_callback_host(overlay.host());
    loader.run();
    CHECK(loader.plugin_count() == 1 && loader.is_loaded("Native World HUD"));
    CHECK(loader.register_service(&provider, BSX_OVERLAY_UI_SERVICE_V1, ui.service()) == BSX_OK);
    uint64_t frame = 0, panel = 0;
    auto tick = [&] {
        bsx_frame_event e{sizeof(e), ++frame};
        loader.send(BSX_EVENT_FRAME, &e);
    };
    auto text = [&] {
        auto panels = ui.snapshot();
        if (panels.empty()) return std::string{};
        CHECK(panels.size() == 1 && std::string(panels.front().owner) == "Native World HUD");
        const auto& p = panels.front();
        if (!panel) panel = p.panel_id;
        CHECK(p.panel_id == panel && GetModuleHandleW(host.c_str()));
        std::string s;
        for (const auto& w : p.widgets) s += std::string(w.label) + w.text_value + "\n";
        return s;
    };
    auto has = [&](const char* s) { return text().find(s) != std::string::npos; };
    auto wait = [&](const char* expected) {
        const auto until = std::chrono::steady_clock::now() + 5s;
        do {
            tick();
            if (has(expected)) return;
            std::this_thread::sleep_for(2ms);
        } while (std::chrono::steady_clock::now() < until);
        std::fprintf(stderr, "expected %s, got %s\n", expected, text().c_str());
        std::exit(1);
    };
    auto action_for = [&](const char* name) {
        const auto p = ui.snapshot().at(0);
        for (const auto& w : p.widgets) if (std::string(w.label) == name) {
            NativeUiAction act;
            act.panel_id = p.panel_id;
            act.widget_id = w.widget_id;
            act.kind = w.kind;
            return act;
        }
        std::fprintf(stderr, "no control %s in %s\n", name, text().c_str());
        std::exit(1);
    };
    auto click = [&](const char* name, bool on = true, float value = 0.f) {
        auto act = action_for(name);
        act.bool_value = on;
        act.float_value = value;
        ui.enqueue_action(act);
        tick();
        return act;
    };
    wait("Hook sample 10");
    CHECK(has("Waiting for live HP") && !has("Heal missing"));
    auto service = commands();
    CHECK(loader.register_service(&provider, BSX_WORLD_SERVICE_V1, &service) == BSX_E_ARGS);
    CHECK(loader.register_service(&lua, BSX_WORLD_SERVICE_V1, &service) == BSX_OK);
    bsx_world_ready_event ready{sizeof(ready), 4, nullptr, 1, 1};
    loader.send(BSX_EVENT_WORLD_READY, &ready);
    wait("HP 72 / 100");
    CHECK(has("Position  123.5"));
    bsx_battle_state_event battle{sizeof(battle), nullptr, 1};
    loader.send(BSX_EVENT_BATTLE_STATE, &battle);
    tick();
    CHECK(has("Live HUD calls 1") && has("Last badge 10"));
    click("Swap DLL");
    wait("DLL A unloaded");
    CHECK(has("Hook sample 20") && has("Threshold 35%"));
    loader.send(BSX_EVENT_BATTLE_STATE, &battle);
    tick();
    CHECK(has("Live HUD calls 2") && has("Last badge 20"));

    click("Warn below (%)", true, 55.f);
    click("Preview 10% HP");
    CHECK(has("PREVIEW - LOW HP") && has("HP 72 / 100") && !has("Heal missing"));
    click("Preview 10% HP", false);
    CHECK(has("Threshold 55%") && has("Previews 1") && attempts == 0);
    bsx_equipment_applied_event gear{};
    gear.struct_size = sizeof(gear);
    loader.send(BSX_EVENT_EQUIP_APPLIED, &gear);
    gear.struct_size = offsetof(bsx_equipment_applied_event, player_flags);
    loader.send(BSX_EVENT_UNEQUIP_APPLIED, &gear);
    gear.struct_size = 1;
    loader.send(BSX_EVENT_UNEQUIP_APPLIED, &gear);
    gear.struct_size = sizeof(gear);
    bsx_save_loaded_event saved{sizeof(saved), 1, 4, 321, nullptr};
    loader.send(BSX_EVENT_SAVE_LOADED, &saved);
    loader.send(BSX_EVENT_WORLD_READY, &ready);
    tick();
    CHECK(has("Equipment changes 2") && has("Worlds 1") && has("Saves 1"));
    click("Track equipment", false);
    loader.send(BSX_EVENT_EQUIP_APPLIED, &gear);
    tick();
    CHECK(has("Equipment changes 2"));
    click("Track equipment");
    const auto stale = click("Heal missing HP");
    tick();
    CHECK(attempts == 1 && delta == 0 && has("Heal unavailable"));
    click("Swap DLL");
    wait("DLL B unloaded");
    loader.send(BSX_EVENT_EQUIP_APPLIED, &gear);
    tick();
    CHECK(has("Hook sample 10") && !has("Threshold"));
    click("Swap DLL");
    wait("DLL A unloaded");
    ui.enqueue_action(stale);
    tick();
    CHECK(attempts == 1 && has("Threshold 55%") && has("Previews 1") && has("Equipment changes 2"));
    loader.send(BSX_EVENT_EQUIP_APPLIED, &gear);
    tick();
    CHECK(has("Equipment changes 3"));

    hp = 25;
    wait("Live warnings 1");
    dead = true;
    click("Heal missing HP");
    dead = false;
    ++key;
    click("Heal missing HP");
    // Even on the sample-refresh FRAME, a click from the old player must fail.
    for (int i = 0; i < 9; ++i) tick();
    click("Heal missing HP");
    CHECK(attempts == 1);
    tick();
    deny = false;

    // Both players are injured, so the button stays in the same position.
    // A click during refresh and a later click from the old UI snapshot must both expire.
    const auto previous_heal = action_for("Heal missing HP");
    during_sample = previous_heal;
    ++key;
    hp = 40;
    wait("HP 40 / 100");
    CHECK(!during_sample.widget_id && attempts == 1);
    tick();
    CHECK(attempts == 1 && delta == 0);
    ui.enqueue_action(previous_heal);
    tick();
    CHECK(attempts == 1 && delta == 0);
    CHECK(action_for("Heal missing HP").widget_id != previous_heal.widget_id);

    hp = 90; // HP changed since the last sample. Only the fresh deficit may be queued.
    click("Heal missing HP");
    tick();
    CHECK(attempts == 2 && delta == 10 && has("Heal queued") && has("HP 90 / 100"));
    hp = 100;
    wait("HP 100 / 100");
    CHECK(!has("Heal missing HP") && attempts == 2);
    if (argc == 5) {
        CHECK(fs::copy_file(argv[4], dir / "WorldHudReload.next.dll"));
        wait("DLL B unloaded");
        CHECK(has("Hook sample 30") && has("Threshold 55%") && has("Extra key 7"));
        click("Swap DLL");
        wait("DLL 1 unloaded");
        CHECK(has("Hook sample 10") && attempts == 2);
    }
    std::puts("PASS: named state, new events, resident decisions and click-gated world actions");
}
