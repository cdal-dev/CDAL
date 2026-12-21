// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// The actual loader and retained UI. Only combat inputs and clicks are synthetic.
#include "test_overlay.hpp"

int main(int argc, char** argv) {
    CHECK(argc == 4 || argc == 5);
    const auto root = fs::absolute("report " + std::to_string(GetCurrentProcessId()) + "-" +
                                   std::to_string(GetTickCount64()));
    CHECK(fs::create_directory(root));
    const auto plugins = root / "plugins", dir = plugins / "CombatReport";
    CHECK(fs::create_directories(dir));
    auto host = plugins / "CombatReport.dll", a = dir / "CombatReport.A.dll", b = dir / "CombatReport.B.dll";
    CHECK(fs::copy_file(argv[1], host));
    CHECK(fs::copy_file(argv[3], b));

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
    NativeUiStore ui;
    bsx::Loader loader(config);
    Overlay overlay{&loader, &provider, &ui};
    ui.set_defer(Overlay::schedule, &overlay);
    loader.run();
    CHECK(loader.plugin_count() == 1 && loader.is_loaded("Combat Report"));
    uint64_t frame = 0;
    auto tick = [&] {
        bsx_frame_event e{sizeof(e), ++frame};
        loader.send(BSX_EVENT_FRAME, &e);
    };
    tick(); // absent UI and missing A
    CHECK(loader.register_service(&provider, BSX_OVERLAY_UI_SERVICE_V1, ui.service()) == BSX_OK);
    uint64_t original = 0;
    auto panel = [&] {
        auto panels = ui.snapshot();
        CHECK(panels.size() == 1 && std::string(panels.front().owner) == "Combat Report");
        auto& p = panels.front();
        CHECK(p.widgets.size() == 2 || p.widgets.size() == 7 ||
              p.widgets.size() == 9 || p.widgets.size() == 13);
        if (!original) original = p.panel_id;
        CHECK(p.panel_id == original && GetModuleHandleW(host.c_str()));
        return p;
    };
    auto click = [&](unsigned index, bool value = true, float number = 0.f) {
        const auto p = panel();
        CHECK(index < p.widgets.size());
        NativeUiAction act;
        act.panel_id = p.panel_id;
        act.widget_id = p.widgets[index].widget_id;
        act.kind = p.widgets[index].kind;
        act.bool_value = value;
        act.float_value = number;
        ui.enqueue_action(act);
    };
    auto status_text = [&] {
        auto p = panel();
        return std::string(p.widgets[p.widgets.size() == 2 ? 0 : 6].label);
    };
    auto wait = [&](const char* status) {
        const auto until = std::chrono::steady_clock::now() + 5s;
        do {
            tick();
            if (!ui.snapshot().empty() && status_text().find(status) != std::string::npos)
                return;
            std::this_thread::sleep_for(2ms);
        } while (std::chrono::steady_clock::now() < until);
        std::fprintf(stderr, "expected %s, got %s\n", status, status_text().c_str());
        std::exit(1);
    };
    wait("rejected");
    CHECK(fs::copy_file(argv[2], a));
    CHECK(panel().widgets.size() == 2);
    click(1);
    wait("DLL A active");
    auto hit = [&](uint32_t skill, uint32_t target, uint64_t epoch) {
        bsx_hit_event h{sizeof(h), 0, target, skill, 1, epoch, 0};
        loader.send(BSX_EVENT_HIT, &h);
    };
    for (unsigned i = 0; i < 40; ++i) hit(i < 8 ? 99 : 13, 42, 1);
    bsx_death_event death{sizeof(death), 7, 0, 41, 1, 0};
    bsx_revive_event revive{sizeof(revive), 7, 42, 1, 0};
    loader.send(BSX_EVENT_DEATH, &death);
    loader.send(BSX_EVENT_REVIVE, &revive);
    tick();
    CHECK(std::string(panel().widgets[1].text_value) == "Skill 13 on 32 of 32 known hits");
    const std::string totals = panel().widgets[2].label;
    CHECK(totals.find("Hits 40   Deaths 1   Revives 1") != std::string::npos);
    click(3);
    click(4);
    tick();
    auto verify = [&](unsigned n) {
        const auto p = panel();
        CHECK(p.widgets.size() == (n % 2 ? 7u : 13u));
        CHECK(p.widgets[1].kind == BSX_OVERLAY_UI_PROGRESS);
        CHECK(p.widgets[3].bool_value && p.widgets[4].bool_value && p.widgets[2].label == totals);
        CHECK(std::string(p.widgets[0].label).find("#" + std::to_string(n)) != std::string::npos);
        CHECK(std::string(p.widgets[0].label).find("Sample  8/8") != std::string::npos);
        const bool second = n % 2 == 0;
        CHECK((GetModuleHandleW(b.c_str()) != nullptr) == second);
        CHECK((GetModuleHandleW(a.c_str()) != nullptr) != second);
        CHECK(std::string(p.widgets[1].text_value) == (second ? "Target 7 reached 4 in a row out of 8 hits"
                                                             : "Skill 41 on 5 of 8 known hits"));
        CHECK(std::fabs(p.widgets[1].float_value - (second ? 0.5f : 0.625f)) < 0.001f);
    };
    verify(1);
    click(5);
    click(5); // coalesce
    wait("DLL A unloaded");
    verify(2);
    const auto first_b = panel();
    CHECK(std::string(first_b.widgets[11].label) == "Test +1");
    click(11);
    click(9, true, 17.f);
    tick();
    CHECK(std::string(panel().widgets[7].label).find("Test clicks: 1") != std::string::npos);
    CHECK(panel().widgets[9].float_value == 17.f);
    if (argc == 5) {
        // The SDK test supplies a watched standalone build and a third DLL.
        click(8);
        tick();
        CHECK(panel().widgets[8].bool_value);
        CHECK(fs::copy_file(argv[4], dir / "stage.tmp"));
        fs::rename(dir / "stage.tmp", dir / "CombatReport.next.dll");
        wait("DLL B unloaded");
        CHECK(!GetModuleHandleW(b.c_str()) && GetModuleHandleW((dir / "CombatReport.1.dll").c_str()));
        CHECK(panel().widgets.size() == 9 && std::string(panel().widgets[8].label) == "Test +5");
        CHECK(panel().widgets[3].bool_value && panel().widgets[4].bool_value);
        CHECK(std::string(panel().widgets[7].label).find("Test clicks: 1") != std::string::npos);
        click(8);
        hit(111, 19, 1);
        tick();
        CHECK(std::string(panel().widgets[7].label) == "Last live skill: 111  |  Test clicks: 6");
        click(5);
        wait("DLL 1 unloaded");
        CHECK(panel().widgets.size() == 7 && GetModuleHandleW(a.c_str()));
        CHECK(!GetModuleHandleW((dir / "CombatReport.1.dll").c_str()));
        CHECK(std::string(panel().widgets[2].label).find("Hits 41   Deaths 1   Revives 1") != std::string::npos);
        std::puts("PASS: live UI and event handling, A -> B -> published C -> A");
        return 0;
    }
    click(3, false);
    tick();
    CHECK(std::string(panel().widgets[1].text_value) == "Target 42 reached 8 in a row out of 8 hits");
    click(3);
    for (unsigned n = 3; n <= 102; ++n) {
        click(5);
        wait(n % 2 ? "DLL B unloaded" : "DLL A unloaded");
        verify(n);
    }
    // Delayed actions from the first instance of B must not reach this one.
    NativeUiAction stale;
    stale.panel_id = original;
    stale.widget_id = first_b.widgets[11].widget_id;
    stale.kind = BSX_OVERLAY_UI_BUTTON;
    ui.enqueue_action(stale);
    tick();
    CHECK(std::string(panel().widgets[7].label).find("Test clicks: 1") != std::string::npos);
    CHECK(panel().widgets[9].float_value == 17.f);
    // A broken build must never replace a working B.
    { std::ofstream out(a, std::ios::binary); out << "incomplete"; }
    click(5);
    wait("rejected");
    verify(102);
    // Confirm one delivery after 101 swaps and a rejected replacement.
    hit(2, 1, 1);
    loader.send(BSX_EVENT_DEATH, &death);
    tick();
    CHECK(std::string(panel().widgets[7].label) == "Tracker: 1 live hits  |  Test clicks: 1");
    click(8);
    tick();
    CHECK(std::string(panel().widgets[7].label).find("0 live deaths") != std::string::npos);
    hit(2, 1, 1);
    loader.send(BSX_EVENT_DEATH, &death);
    tick();
    CHECK(std::string(panel().widgets[7].label).find("1 live deaths") != std::string::npos);
    click(8, false);
    tick();
    CHECK(std::string(panel().widgets[7].label).find("1 live hits") != std::string::npos);
    CHECK(std::string(panel().widgets[2].label).find("Hits 42   Deaths 3   Revives 1") != std::string::npos);
    click(12);
    tick();
    CHECK(std::string(panel().widgets[7].label) == "Tracker: 0 live hits  |  Test clicks: 0");
    CHECK(std::string(panel().widgets[2].label).find("Hits 42") != std::string::npos);
    click(3, false);
    hit(0, 0, 2);
    tick();
    CHECK(std::string(panel().widgets[1].text_value) == "Waiting for a known target");
    CHECK(std::string(panel().widgets[2].label).find("Hits 1   Deaths 0   Revives 0") != std::string::npos);
    loader.send(BSX_EVENT_TITLE_SCREEN, nullptr);
    tick();
    CHECK(std::string(panel().widgets[2].label).find("Hits 0 ") != std::string::npos);
    std::puts("PASS: missing first build, late UI, history and settings, 101 swaps, live controls, event changes, rejection, epoch and title");
}
