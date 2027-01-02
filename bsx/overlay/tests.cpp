// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "model.hpp"
#include "overlay.hpp"
#include "bidi_arabic.hpp"
#include "dx12_safety.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
using namespace bsx::overlay;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
namespace {
std::string_view label_text(const char* lbl) noexcept {
    if (!lbl) return {};
    const std::string_view sv(lbl);
    const size_t pos = sv.find("##");
    return pos == std::string_view::npos ? sv : sv.substr(0, pos);
}
std::string_view label_id(const char* lbl) noexcept {
    if (!lbl) return {};
    const std::string_view sv(lbl);
    const size_t pos = sv.find("##");
    return pos == std::string_view::npos ? std::string_view{} : sv.substr(pos);
}
std::string key, received;
int lines = 200, debug = 0, start_open = 0, nits = 200;
bsx_status_service_v1 statuses{sizeof(statuses), 1, []() -> uint32_t { return 2; },
    [](uint32_t i, bsx_status_row_v1* row) -> bsx_result {
        if (i >= 2) return BSX_E_NOT_FOUND;
        *row = {}; strcpy_s(row->name, i ? "Disabled" : "Live");
        row->state = i ? BSX_PLUGIN_DISABLED : BSX_PLUGIN_LOADED;
        strcpy_s(row->reason, i ? "missing dependency" : "");
        strcpy_s(row->status, "100% ready"); return BSX_OK;
    }};
size_t copy(const char* text, char* out, size_t capacity) {
    if (out && capacity) { const auto n = (std::min)(std::strlen(text), capacity - 1); std::memcpy(out, text, n); out[n] = 0; }
    return std::strlen(text) + 1;
}
bool available = true;
unsigned replayed_texts = 0;
bsx_lua_console_service_v1 console{sizeof(console), 1, nullptr,
    [](void*, char* out, size_t cap) { return copy("[example] on (read-only)\n[bad] off: needs ID\n", out, cap); },
    [](void*, const char* text, size_t n) -> int { received.assign(text, n); return 1; },
    [](void*, char* out, size_t cap) { return copy("hi\n", out, cap); }};
}
namespace {
// BSX.Settings/1 with one page of every item type; changes land in setting_changes.
std::vector<std::string> setting_changes;
bool settings_live = true;
const char* settings_error = "";
bsx_result fake_setting(uint32_t i, bsx_settings_item_v1* out) {
    static const struct { uint32_t type; const char *label, *key, *value; } rows[] = {
        {BSX_SETTING_SECTION, "General", "", ""}, {BSX_SETTING_TEXT, "About", "", ""},
        {BSX_SETTING_CHECKBOX, "Enabled", "Enabled", "1"}, {BSX_SETTING_SLIDER, "Lines", "Lines", "5"},
        {BSX_SETTING_SLIDER, "Scale", "Scale", "0.1"}, {BSX_SETTING_COMBO, "Corner", "Corner", "2"},
        {BSX_SETTING_HOTKEY, "Show now", "Key", "Ctrl+T"}, {BSX_SETTING_INPUT_TEXT, "Name", "Name", "Tally"},
        {BSX_SETTING_COLOR, "Tint", "Tint", "#FF800080"}, {BSX_SETTING_SEPARATOR, "", "", ""}, {99, "Later", "Later", ""}};
    if (i >= std::size(rows)) return BSX_E_NOT_FOUND;
    *out = {};
    out->type = rows[i].type; out->open = 1;
    strcpy_s(out->label, rows[i].label); strcpy_s(out->section, "Main");
    strcpy_s(out->key, rows[i].key); strcpy_s(out->value, rows[i].value);
    if (i == 3) { out->min_value = 1; out->max_value = 20; out->step = 1; }
    if (i == 4) { out->min_value = 0.1; out->max_value = 0.9; }
    if (i == 5) { out->choice_count = 2; std::memcpy(out->choices, "Left\0Right\0", 12); }
    return BSX_OK;
}
bsx_settings_service_v1 settings_fake{sizeof(settings_fake), BSX_SETTINGS_VERSION, nullptr, nullptr, nullptr, nullptr, nullptr,
    []() -> uint64_t { return 1; }, []() -> uint32_t { return 1; },
    [](uint32_t page, bsx_settings_page_v1* out) -> bsx_result {
        if (page) return BSX_E_NOT_FOUND;
        *out = {};
        strcpy_s(out->file, "tally.dll"); strcpy_s(out->name, "Tally"); strcpy_s(out->title, "Fight Tally");
        strcpy_s(out->error, settings_error);
        out->item_count = 11; out->live = settings_live;
        return BSX_OK;
    },
    [](uint32_t page, uint32_t item, bsx_settings_item_v1* out) -> bsx_result {
        return page ? BSX_E_NOT_FOUND : fake_setting(item, out);
    },
    [](const char* file, const char* section, const char* k, const char* value) -> bsx_result {
        setting_changes.push_back(std::string(file) + " " + section + "." + k + "=" + value);
        return BSX_OK;
    },
    [](const char* file) -> bsx_result { setting_changes.push_back(std::string(file) + " reset"); return BSX_OK; }};

void test_plugin_settings() {
    bsx_interface api{}; api.bsx_version = "test"; api.api_version = 4;
    CHECK(settings_panels(api, 0).empty()); // an older BSX has no get_service or no such service
    api.get_service = [](const char* name) -> void* {
        return std::strcmp(name, "BSX.Status/1") == 0 ? static_cast<void*>(&statuses) :
               std::strcmp(name, BSX_SETTINGS_SERVICE) == 0 ? static_cast<void*>(&settings_fake) : nullptr;
    };
    api.config_string = [](bsx_plugin*, const char*, const char*, const char* d, char* out, size_t cap) { return copy(d, out, cap); };
    api.config_int = [](bsx_plugin*, const char*, const char*, int32_t d) { return d; };
    const auto config = configuration(api);
    const auto kinds = [](const bsx_lua_ui_panel_v6& p) {
        std::vector<uint32_t> out;
        for (uint32_t i = 0; i < p.widget_count; ++i) out.push_back(p.widgets[i].kind);
        return out;
    };
    const auto pages = settings_panels(api, 0);
    CHECK(pages.size() == 1 && is_settings_panel(pages[0].panel_id) && !is_settings_panel(42));
    const auto& p = pages[0];
    CHECK(std::string(p.owner) == "Tally" && std::string(p.title) == "Fight Tally");
    CHECK((kinds(p) == std::vector<uint32_t>{BSX_LUA_UI_SECTION, BSX_LUA_UI_TEXT_WRAPPED, BSX_LUA_UI_CHECKBOX, BSX_LUA_UI_SLIDER,
        BSX_LUA_UI_SLIDER, BSX_LUA_UI_COMBO, BSX_LUA_UI_HOTKEY, BSX_LUA_UI_INPUT_TEXT, BSX_LUA_UI_COLOR_PICKER,
        BSX_LUA_UI_SEPARATOR, BSX_LUA_UI_END_SECTION, BSX_LUA_UI_SEPARATOR, BSX_LUA_UI_BUTTON}));
    CHECK(p.widgets[2].bool_value == 1 && p.widgets[3].float_value == 5.0f && p.widgets[3].flags == kWidgetFlagWholeNumber);
    CHECK(p.widgets[4].flags == 0 && p.widgets[5].int_value == 1 && std::string(p.widgets[5].items_nul + 5) == "Right");
    CHECK(std::string(p.widgets[6].text_value) == "Ctrl+T" && p.widgets[8].color[0] == 1.0f && p.widgets[8].color[2] == 0.0f);
    settings_live = false; settings_error = "it cannot be read";
    const auto closed = settings_panels(api, 0);
    CHECK(closed[0].widget_count == p.widget_count + 2);
    CHECK(std::string(closed[0].widgets[12].label) == "These settings were not saved: it cannot be read");
    CHECK(std::string(closed[0].widgets[13].label) == "Changes apply the next time you start the game.");
    settings_live = true; settings_error = "";

    const auto act = [&](uint64_t widget, uint32_t kind, bool b, float f, int32_t i, const char* text, const float* color) {
        setting_changes.clear();
        return submit_ui_action_v3(api, p.panel_id, widget, kind, b, f, i, text, color) && setting_changes.size() == 1
            ? setting_changes[0] : std::string();
    };
    const float tint[4]{1.0f, 0.5f, 0.0f, 0.25f};
    CHECK(act(3, BSX_LUA_UI_CHECKBOX, false, 0, 0, "", nullptr) == "tally.dll Main.Enabled=0");
    CHECK(act(4, BSX_LUA_UI_SLIDER, false, 7.0f, 0, "", nullptr) == "tally.dll Main.Lines=7.000000");
    CHECK(act(5, BSX_LUA_UI_SLIDER, false, 0.9f, 0, "", nullptr) == "tally.dll Main.Scale=0.900000");
    CHECK(act(5, BSX_LUA_UI_SLIDER, false, 0.05f, 0, "", nullptr) == "tally.dll Main.Scale=0.100000");
    CHECK(act(6, BSX_LUA_UI_COMBO, false, 0, 0, "", nullptr) == "tally.dll Main.Corner=1");
    CHECK(act(7, BSX_LUA_UI_HOTKEY, false, 0, 0, "", nullptr) == "tally.dll Main.Key=");
    CHECK(act(8, BSX_LUA_UI_INPUT_TEXT, false, 0, 0, "My tally", nullptr) == "tally.dll Main.Name=My tally");
    CHECK(act(9, BSX_LUA_UI_COLOR_PICKER, false, 0, 0, "", tint) == "tally.dll Main.Tint=#FF800040");
    CHECK(act(1000, BSX_LUA_UI_BUTTON, false, 0, 0, "", nullptr) == "tally.dll reset");
    CHECK(act(0, BSX_LUA_UI_BUTTON, false, 0, 0, "", nullptr).empty() && act(50, BSX_LUA_UI_BUTTON, false, 0, 0, "", nullptr).empty());

    // Only an open overlay asks for the pages. There the slider keeps whole numbers.
    CHECK(snapshot(api, config, "", "", false).script_panels.empty());
    auto app_ptr = std::make_unique<App>();
    App& app = *app_ptr;
    app.open = true; app.structured_ui = true; app.active_tab = 1;
    app.last_viewport_w = 1920.0f; app.last_viewport_h = 1080.0f;
    app.model = snapshot(api, config, "", "", true);
    CHECK(app.model.script_panels.size() == 1);
    app.selected_mod_owner = "Tally";
    record_ui(app);
    const auto slider = std::find_if(app.ui_commands.begin(), app.ui_commands.end(), [](const UiCommand& c) {
        return c.kind == UiCommand::slider_int && label_text(c.label.c_str()) == "Lines";
    });
    CHECK(slider != app.ui_commands.end() && slider->panel_id == p.panel_id && slider->ival == 5 && slider->text_val == "%d");
    CHECK(std::any_of(app.ui_commands.begin(), app.ui_commands.end(), [](const UiCommand& c) {
        return c.kind == UiCommand::slider && label_text(c.label.c_str()) == "Scale";
    }));
    WidgetsV1 ui{[](const char*) {}, [] {}, [](const char*) { return true; }, [](char*, size_t) { return false; },
        [](const char*) { return false; }, [](const char*, bool*) { return false; },
        [](const char*, float*, float, float) { return false; }, [](int) {}, [] {}};
    ui.slider_int = [](const char* label, int* v, int lo, int hi, const char*) {
        if (label_text(label) != "Lines" || lo != 1 || hi != 20) return false;
        *v = 12; return true;
    };
    replay_ui(app, ui);
    CHECK(app.pending_ui.size() == 1 && app.pending_ui[0].kind == BSX_LUA_UI_SLIDER && app.pending_ui[0].float_value == 12.0f &&
          app.pending_ui[0].panel_id == p.panel_id);
}
} // namespace
int main(int argc, char** argv) {
    try {
        CHECK(argc == 2);
        test_plugin_settings();
        void* factory = reinterpret_cast<void*>(1);
        CHECK(backend_create_factory(__uuidof(IUnknown), &factory) == E_NOTIMPL && !factory);
        HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr); CHECK(event);
        CHECK(backend_wait(event, 0) == WAIT_TIMEOUT);
        bool timed_out = false;
        try { backend_wait(event, INFINITE); } catch (const std::runtime_error&) { timed_out = true; }
        CHECK(timed_out); SetEvent(event); CHECK(backend_wait(event, INFINITE) == WAIT_OBJECT_0);
        CloseHandle(event);
        bool assertion = false;
        try { backend_check(false, "test backend failure"); } catch (const std::runtime_error&) { assertion = true; }
        CHECK(assertion);
        QueueWitnesses queues;
        CHECK(!queues.capture(0, 1) && !queues.capture(1, 0));
        queues.presented(1); CHECK(queues.capture(1, 11)); CHECK(queues.select(1) == 0);
        queues.presented(2); CHECK(queues.select(1) == 0);
        queues.presented(1); CHECK(queues.select(1) == 11 && queues.select(2) == 0);
        CHECK(queues.capture(1, 22) && queues.select(1) == 0);
        queues.presented(2); CHECK(queues.select(1) == 0);
        queues.presented(1); CHECK(queues.select(1) == 22);
        for (uintptr_t i = 2; i <= 16; ++i) CHECK(queues.capture(i, 22));
        CHECK(!queues.capture(17, 22));
        bsx_interface api{}; api.bsx_version = "test"; api.api_version = 3;
        api.get_service = [](const char* name) -> void* {
            if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
            if (available && std::strcmp(name, "BSX.Lua.Console/1") == 0) return &console;
            return nullptr;
        };
        api.config_string = [](bsx_plugin*, const char*, const char*, const char*, char* out, size_t cap) { return copy(key.c_str(), out, cap); };
        api.config_int = [](bsx_plugin*, const char*, const char* name, int32_t) {
            if (std::strcmp(name, "Debug") == 0) return debug;
            if (std::strcmp(name, "StartOpen") == 0) return start_open;
            if (std::strcmp(name, "HdrPaperWhiteNits") == 0) return nits;
            return lines;
        };
        CHECK(!configuration(api).debug);
        debug = 1; CHECK(configuration(api).debug);
        debug = 2; CHECK(!configuration(api).debug);
        debug = -1; CHECK(!configuration(api).debug); debug = 0;
        CHECK(!configuration(api).start_open);
        start_open = 1; CHECK(configuration(api).start_open);
        start_open = 2; CHECK(!configuration(api).start_open);
        start_open = -1; CHECK(!configuration(api).start_open); start_open = 0;
        for (const auto* invalid : {"", "insert", "F0", "F13", "F10x", "121", "F99999999999"}) CHECK(toggle_key(invalid) == 0x79);
        CHECK(toggle_key("F1") == 0x70 && toggle_key("F12") == 0x7B && toggle_key("Insert") == 0x2D);
        key = "Insert"; lines = 1000; auto c = configuration(api); CHECK(c.toggle_key == 0x2D && c.log_lines == 1000);
        key = std::string(100, 'x'); lines = -1; c = configuration(api); CHECK(c.toggle_key == 0x79 && c.log_lines == 200);
        lines = 1001; CHECK(configuration(api).log_lines == 200);
        CHECK(configuration(api).hdr_paper_white_nits == 200);
        nits = 80; CHECK(configuration(api).hdr_paper_white_nits == 80);
        nits = 450; CHECK(configuration(api).hdr_paper_white_nits == 450);
        nits = 79; CHECK(configuration(api).hdr_paper_white_nits == 200);
        nits = 1001; CHECK(configuration(api).hdr_paper_white_nits == 200);
        nits = 200;
        const auto m = snapshot(api, c, "0.6.0", "1.0.test");
        CHECK(m.versions.find("API 3") != std::string::npos && m.versions.find("1.0.test") != std::string::npos);
        CHECK(m.plugins.size() == 2 && m.plugins[1].state == "off" && m.plugins[1].reason == "missing dependency");
        CHECK(m.plugins[0].status == "100% ready" && m.scripts.find("read-only") != std::string::npos);
        App ui_app; ui_app.model = m; ui_app.active_tab = 0;
        const WidgetsV1 widgets{
            [](const char*) { ++replayed_texts; }, [] {}, [](const char*) { return true; },
            [](char* out, size_t size) { strcpy_s(out, size, "return 7"); return true; },
            [](const char*) { return false; },
            [](const char*, bool*) { return false; },
            [](const char*, float*, float, float) { return false; },
            [](int) {}, [] {}
        };
        record_ui(ui_app); CHECK(replayed_texts == 0 && !ui_app.ui_commands.empty());
        replay_ui(ui_app, widgets); CHECK(replayed_texts > 0 && ui_app.pending.empty());
        record_ui(ui_app); CHECK(ui_app.pending == "return 7" && ui_app.input[0] == 0 && !ui_app.console_enter);
        CHECK(submit(api, "bsx.log('hi')") && received == "bsx.log('hi')");
        available = false; CHECK(!submit(api, "x") && !snapshot(api, c, "", "").console_available);
        available = true; console.api_version = 2; CHECK(!console_service(api)); console.api_version = 1;
        console.struct_size = 4; CHECK(!console_service(api)); console.struct_size = sizeof(console);

        // BSX.Lua.UI/1 snapshot, panel/widget rendering, checkbox/slider/button action forwarding, and service guards.
        struct UiActionSeen { uint64_t panel, widget; uint32_t kind; uint8_t b; float f; };
        static std::vector<UiActionSeen> ui_seen;
        static bool ui_avail = true;
        ui_seen.clear();
        bsx_lua_ui_service_v1 ui_svc{sizeof(bsx_lua_ui_service_v1), 1, nullptr,
            [](void*, bsx_lua_ui_panel_v1* out, size_t cap) -> size_t {
                if (out && cap >= 1) {
                    bsx_lua_ui_panel_v1 p{};
                    p.panel_id = 42;
                    strcpy_s(p.owner, "demo");
                    strcpy_s(p.title, "HUD");
                    p.widget_count = 4;
                    p.widgets[0].widget_id = 1; p.widgets[0].kind = BSX_LUA_UI_TEXT; strcpy_s(p.widgets[0].label, "info");
                    p.widgets[1].widget_id = 2; p.widgets[1].kind = BSX_LUA_UI_BUTTON; strcpy_s(p.widgets[1].label, "Click");
                    p.widgets[2].widget_id = 3; p.widgets[2].kind = BSX_LUA_UI_CHECKBOX; p.widgets[2].bool_value = 0; strcpy_s(p.widgets[2].label, "Flag");
                    p.widgets[3].widget_id = 4; p.widgets[3].kind = BSX_LUA_UI_SLIDER; p.widgets[3].float_value = 0.25f; p.widgets[3].min_value = 0.0f; p.widgets[3].max_value = 1.0f; strcpy_s(p.widgets[3].label, "Rate");
                    out[0] = p;
                }
                return 1;
            },
            [](void*, uint64_t pid, uint64_t wid, uint32_t k, uint8_t b, float f) -> int {
                ui_seen.push_back({pid, wid, k, b, f});
                return 1;
            }};
        auto prev_get = api.get_service;
        static auto* prev_ptr = &statuses; (void)prev_ptr;
        static bsx_lua_ui_service_v1* active_ui = &ui_svc;
        active_ui = &ui_svc;
        api.get_service = [](const char* name) -> void* {
            if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
            if (ui_avail && std::strcmp(name, BSX_LUA_UI_SERVICE) == 0) return active_ui;
            return nullptr;
        };
        const auto m_ui = snapshot(api, c, "0.7.8", "1.0.test");
        CHECK(m_ui.script_panels.size() == 1 && m_ui.script_panels[0].widget_count == 4);
        ui_app.model = m_ui;
        ui_app.pending_ui.clear();
        const WidgetsV1 interactive{
            [](const char*) {}, [] {}, [](const char*) { return true; },
            [](char*, size_t) { return false; },
            [](const char* lbl) { return std::strcmp(lbl, "Click") == 0; },
            [](const char* lbl, bool* val) { if (std::strcmp(lbl, "Flag") == 0) { *val = true; return true; } return false; },
            [](const char* lbl, float* val, float, float) { if (std::strcmp(lbl, "Rate") == 0) { *val = 0.75f; return true; } return false; },
            [](int) {}, [] {}
        };
        record_ui(ui_app);
        replay_ui(ui_app, interactive);
        CHECK(ui_app.pending_ui.size() == 3);
        for (const auto& act : ui_app.pending_ui) {
            CHECK(submit_ui_action(api, act.panel_id, act.widget_id, act.kind, act.bool_value, act.float_value));
        }
        CHECK(ui_seen.size() == 3 && ui_seen[0].kind == BSX_LUA_UI_BUTTON &&
              ui_seen[1].kind == BSX_LUA_UI_CHECKBOX && ui_seen[1].b == 1 &&
              ui_seen[2].kind == BSX_LUA_UI_SLIDER && ui_seen[2].f == 0.75f);
        ui_svc.api_version = 2; CHECK(!ui_service(api)); ui_svc.api_version = 1;
        ui_svc.struct_size = 4; CHECK(!ui_service(api)); ui_svc.struct_size = sizeof(ui_svc);
        ui_avail = false; CHECK(!submit_ui_action(api, 42, 2, BSX_LUA_UI_BUTTON, false, 0.0f));
        api.get_service = prev_get;

        // Workbench tests: BSX.Lua.UI/2 widgets, section collapse, script row controls, log filtering/clear.
        {
            const auto rows = parse_script_rows(
                "[<console>] Lua console: on (read-only); errors=0\n"
                "[world_inspector] World Inspector: on (read-only); errors=0\n"
                "[paused_mod] Paused Mod: on [paused] (read-only); errors=0\n"
                "[broken_mod] Broken: off: missing ID; errors=1\n");
            CHECK(rows.size() == 3);
            CHECK(rows[0].folder == "world_inspector" && rows[0].name == "World Inspector" && rows[0].is_on && !rows[0].is_paused);
            CHECK(rows[1].folder == "paused_mod" && rows[1].is_on && rows[1].is_paused);
            CHECK(rows[2].folder == "broken_mod" && !rows[2].is_on && !rows[2].is_paused);
            const auto named = parse_script_rows(
                "[camera] Camera: Studio: on (read-only: approval needed) [paused]; errors=0\n"
                "[title] Title: on: off: missing ID; errors=1; last error: on [paused]\n"
                "[off] off: on; errors=0; last error: on [paused]\n");
            CHECK(named.size() == 3 && named[0].name == "Camera: Studio" && named[0].is_on && named[0].is_paused);
            CHECK(named[1].name == "Title: on" && !named[1].is_on && !named[1].is_paused);
            CHECK(named[2].name == "off" && named[2].is_on && !named[2].is_paused);

            struct V2Action { uint64_t panel, widget; uint32_t kind; int32_t ival; std::string txt; };
            static std::vector<V2Action> v2_seen;
            v2_seen.clear();
            bsx_lua_ui_service_v2 ui2{sizeof(bsx_lua_ui_service_v2), 2, nullptr,
                [](void*, bsx_lua_ui_panel_v2* out, size_t cap) -> size_t {
                    if (out && cap >= 1) {
                        bsx_lua_ui_panel_v2 p{};
                        p.panel_id = 77;
                        strcpy_s(p.owner, "workbench");
                        strcpy_s(p.title, "Tools");
                        p.widget_count = 7;
                        p.widgets[0].widget_id = 10; p.widgets[0].kind = BSX_LUA_UI_PROGRESS; p.widgets[0].float_value = 0.6f; strcpy_s(p.widgets[0].text_value, "60%");
                        p.widgets[1].widget_id = 11; p.widgets[1].kind = BSX_LUA_UI_SAME_LINE;
                        p.widgets[2].widget_id = 12; p.widgets[2].kind = BSX_LUA_UI_COMBO; p.widgets[2].int_value = 1; strcpy_s(p.widgets[2].label, "Mode");
                        std::memcpy(p.widgets[2].items_nul, "Low\0Med\0High\0\0", 14);
                        p.widgets[3].widget_id = 13; p.widgets[3].kind = BSX_LUA_UI_INPUT_TEXT; strcpy_s(p.widgets[3].label, "Note"); strcpy_s(p.widgets[3].text_value, "hi");
                        p.widgets[4].widget_id = 14; p.widgets[4].kind = BSX_LUA_UI_SECTION; p.widgets[4].bool_value = 0; strcpy_s(p.widgets[4].label, "Hidden");
                        p.widgets[5].widget_id = 15; p.widgets[5].kind = BSX_LUA_UI_TEXT; strcpy_s(p.widgets[5].label, "SecretText");
                        p.widgets[6].widget_id = 16; p.widgets[6].kind = BSX_LUA_UI_END_SECTION;
                        out[0] = p;
                    }
                    return 1;
                },
                [](void*, uint64_t pid, uint64_t wid, uint32_t k, uint8_t, float, int32_t ival, const char* txt) -> int {
                    v2_seen.push_back({pid, wid, k, ival, txt ? txt : ""});
                    return 1;
                }};
            static bsx_lua_ui_service_v2* active_ui2 = &ui2;
            api.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
                if (std::strcmp(name, "BSX.Lua.Console/1") == 0) return &console;
                if (std::strcmp(name, BSX_LUA_UI_SERVICE_V2) == 0) return active_ui2;
                return nullptr;
            };
            const auto mv2 = snapshot(api, c, "0.7.8", "1.0.test");
            CHECK(mv2.script_panels.size() == 1 && mv2.script_panels[0].widget_count == 7);
            App wb; wb.model = mv2; wb.model.script_rows = rows; wb.active_tab = 0;
            wb.model.log = "[INFO] boot ok\n[WARN] check build\n[INFO] [BSX.Lua] [world_inspector] loaded\n";
            CHECK(filter_log_text(wb.model.log, 1, "").find("[WARN] check build") != std::string::npos);
            CHECK(filter_log_text(wb.model.log, 1, "").find("boot ok") == std::string::npos);
            CHECK(filter_log_text(wb.model.log, 2, "").find("[BSX.Lua]") != std::string::npos);
            static bool secret_drawn = false, same_line_seen = false, progress_seen = false;
            secret_drawn = false; same_line_seen = false; progress_seen = false;
            const WidgetsV1 wb_widgets{
                [](const char* txt) { if (std::strcmp(txt, "SecretText") == 0) secret_drawn = true; },
                [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return label_text(lbl) == "Reload All" || label_text(lbl) == "Pause"; },
                [](const char*, bool*) { return false; },
                [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {},
                [] { same_line_seen = true; },
                [](float f, const char* ov) { progress_seen = (f > 0.5f && std::strcmp(ov, "60%") == 0); },
                [](const char* lbl, int* cur, const char* items) {
                    if (std::strcmp(lbl, "Mode") == 0 && std::strcmp(items, "Low") == 0 &&
                        std::strcmp(items + 4, "Med") == 0 && std::strcmp(items + 8, "High") == 0) {
                        *cur = 2;
                        return true;
                    }
                    return false;
                },
                [](const char* lbl, char* buf, size_t sz) {
                    if (std::strcmp(lbl, "Note") == 0 && std::strcmp(buf, "hi") == 0) {
                        strcpy_s(buf, sz, "updated");
                        return true;
                    }
                    return false;
                },
                [](const char*, bool def_open) { return def_open; }
            };
            record_ui(wb);
            replay_ui(wb, wb_widgets);
            CHECK(same_line_seen && progress_seen && !secret_drawn);
            CHECK(wb.pending_commands.size() == 2 && wb.pending_commands[0] == ":reload-all" &&
                  wb.pending_commands[1] == ":pause world_inspector");
            CHECK(wb.pending_ui.size() == 2);
            for (const auto& act : wb.pending_ui) {
                CHECK(submit_ui_action_v2(api, act.panel_id, act.widget_id, act.kind, act.bool_value,
                                          act.float_value, act.int_value, act.text_value.c_str()));
            }
            CHECK(v2_seen.size() == 2 && v2_seen[0].kind == BSX_LUA_UI_COMBO && v2_seen[0].ival == 2 &&
                  v2_seen[1].kind == BSX_LUA_UI_INPUT_TEXT && v2_seen[1].txt == "updated");
            const WidgetsV1 log_btns{
                [](const char*) {}, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return label_text(lbl) == "Clear"; },
                [](const char*, bool*) { return false; },
                [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            record_ui(wb);
            replay_ui(wb, log_btns);
            CHECK(!wb.log_clear_anchor.empty());
            CHECK(filter_log_text(wb.model.log, 0, wb.log_clear_anchor).find("waiting for new lines") != std::string::npos);
            wb.model.log += "[ERROR] fresh fault\n";
            CHECK(filter_log_text(wb.model.log, 0, wb.log_clear_anchor) == "[ERROR] fresh fault\n");
            api.get_service = prev_get;
        }
        // Native C/C++ plugin UI service (BSX.Overlay.UI/1): CRUD, bounds, rendering, and bsx->defer dispatch.
        {
            static std::vector<void (*)(void*)> deferred_fns;
            static std::vector<void*> deferred_users;
            deferred_fns.clear(); deferred_users.clear();

            App native_app;
            native_app.api = api;
            native_app.api.self = reinterpret_cast<bsx_plugin*>(0x1234);
            native_app.api.defer = [](bsx_plugin*, void (*fn)(void*), void* user) -> bsx_result {
                deferred_fns.push_back(fn);
                deferred_users.push_back(user);
                return BSX_OK;
            };
            native_app.init_native_ui();
            const auto* svc = native_app.native_ui.service();
            CHECK(svc && svc->struct_size >= sizeof(*svc) && svc->api_version == 1);

            uint64_t tmp_pid = 0;
            CHECK(svc->create_panel(svc->context, "test", nullptr, &tmp_pid) == BSX_E_ARGS);
            CHECK(svc->create_panel(svc->context, "test", "", &tmp_pid) == BSX_E_ARGS);
            const std::string too_long(BSX_OVERLAY_UI_MAX_TEXT, 'x');
            CHECK(svc->create_panel(svc->context, "test", too_long.c_str(), &tmp_pid) == BSX_E_ARGS);
            CHECK(svc->remove_panel(svc->context, 9999) == BSX_E_NOT_FOUND);
            CHECK(svc->clear_panel(svc->context, 9999) == BSX_E_NOT_FOUND);

            struct CbEvent {
                uint64_t pid, wid;
                uint32_t kind;
                uint8_t bval;
                float fval;
                int32_t ival;
                std::string text;
            };
            static std::vector<CbEvent> cb_events;
            cb_events.clear();
            auto cb = [](uint64_t pid, uint64_t wid, uint32_t k, uint8_t b, float f, int32_t i,
                         const char* txt, void* u) {
                CHECK(u == reinterpret_cast<void*>(0xBEEF));
                cb_events.push_back({pid, wid, k, b, f, i, txt ? txt : ""});
            };
            void* ctx = svc->context;
            void* u = reinterpret_cast<void*>(0xBEEF);

            uint64_t pid = 0;
            CHECK(svc->create_panel(ctx, "NativeMod", "Native Panel", &pid) == BSX_OK && pid != 0);
            uint64_t w_txt = 0, w_sep = 0, w_same = 0, w_prog = 0, w_btn = 0, w_chk = 0;
            uint64_t w_sld = 0, w_cmb = 0, w_inp = 0, w_sec = 0, w_end = 0;
            CHECK(svc->add_text(ctx, pid, "hello", &w_txt) == BSX_OK);
            CHECK(svc->add_separator(ctx, pid, &w_sep) == BSX_OK);
            CHECK(svc->add_same_line(ctx, pid, &w_same) == BSX_OK);
            CHECK(svc->add_progress(ctx, pid, 0.25f, "25%", &w_prog) == BSX_OK);
            CHECK(svc->add_section(ctx, pid, "Controls", 1, &w_sec) == BSX_OK);
            CHECK(svc->add_button(ctx, pid, "Go", cb, u, &w_btn) == BSX_OK);
            CHECK(svc->add_checkbox(ctx, pid, "Active", 0, cb, u, &w_chk) == BSX_OK);
            CHECK(svc->add_slider(ctx, pid, "Speed", 1.0f, 5.0f, 2.0f, cb, u, &w_sld) == BSX_OK);
            CHECK(svc->add_combo(ctx, pid, "Mode", "A\0B\0C\0\0", 0, cb, u, &w_cmb) == BSX_OK);
            CHECK(svc->add_input_text(ctx, pid, "Tag", "init", cb, u, &w_inp) == BSX_OK);
            CHECK(svc->end_section(ctx, pid, &w_end) == BSX_OK);

            CHECK(svc->set_text(ctx, pid, w_txt, "updated") == BSX_OK);
            CHECK(svc->set_text(ctx, pid, w_prog, "75%") == BSX_OK);
            CHECK(svc->set_value(ctx, pid, w_prog, 0, 0.75f, 0) == BSX_OK);
            CHECK(svc->set_value(ctx, pid, w_chk, 1, 0.0f, 0) == BSX_OK);
            CHECK(svc->set_value(ctx, pid, w_sld, 0, 9.0f, 0) == BSX_OK); // clamped to 5.0
            CHECK(svc->set_value(ctx, pid, w_cmb, 0, 0.0f, 1) == BSX_OK);
            CHECK(svc->add_slider(ctx, pid, "Bad", 5.0f, 1.0f, 2.0f, cb, u, nullptr) == BSX_E_ARGS);
            CHECK(svc->add_combo(ctx, pid, "Bad", "", 0, cb, u, nullptr) == BSX_E_ARGS);
            CHECK(svc->add_combo(ctx, pid, "Bad", "A\0B\0\0", 5, cb, u, nullptr) == BSX_E_ARGS);

            native_app.model = snapshot(api, c, "0.7.8", "1.0.test");
            native_app.model.native_panels = native_app.native_ui.snapshot();
            CHECK(native_app.model.native_panels.size() == 1);
            CHECK(native_app.model.native_panels[0].widgets[3].float_value == 0.75f);
            CHECK(native_app.model.native_panels[0].widgets[7].float_value == 5.0f);

            const WidgetsV1 native_widgets{
                [](const char*) {}, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return std::strcmp(lbl, "Go") == 0; },
                [](const char* lbl, bool* v) { if (std::strcmp(lbl, "Active") == 0) { *v = false; return true; } return false; },
                [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {},
                [] {}, [](float, const char*) {},
                [](const char* lbl, int* cur, const char*) {
                    if (std::strcmp(lbl, "Mode") == 0) { *cur = 2; return true; }
                    return false;
                },
                [](const char* lbl, char* buf, size_t sz) {
                    if (std::strcmp(lbl, "Tag") == 0) { strcpy_s(buf, sz, "next"); return true; }
                    return false;
                },
                [](const char*, bool def_open) { return def_open; }
            };
            record_ui(native_app);
            replay_ui(native_app, native_widgets);
            // Must defer onto FRAME, never execute inline during replay_ui/Present.
            CHECK(cb_events.empty() && deferred_fns.size() == 1);
            for (size_t i = 0; i < deferred_fns.size(); ++i) deferred_fns[i](deferred_users[i]);
            CHECK(cb_events.size() == 4);
            CHECK(cb_events[0].wid == w_btn && cb_events[0].kind == BSX_OVERLAY_UI_BUTTON);
            CHECK(cb_events[1].wid == w_chk && cb_events[1].bval == 0);
            CHECK(cb_events[2].wid == w_cmb && cb_events[2].ival == 2 && cb_events[2].text == "C");
            CHECK(cb_events[3].wid == w_inp && cb_events[3].text == "next");

            // Enforce 32-widget cap and 16-panel cap cleanly.
            uint64_t fill_pid = 0;
            CHECK(svc->create_panel(ctx, "NativeMod", "Cap Panel", &fill_pid) == BSX_OK);
            for (uint32_t i = 0; i < BSX_OVERLAY_UI_MAX_WIDGETS; ++i)
                CHECK(svc->add_text(ctx, fill_pid, "w", nullptr) == BSX_OK);
            CHECK(svc->add_text(ctx, fill_pid, "overflow", nullptr) == BSX_E_UNAVAILABLE);
            CHECK(svc->clear_panel(ctx, fill_pid) == BSX_OK);
            CHECK(svc->add_text(ctx, fill_pid, "after clear", nullptr) == BSX_OK);

            std::vector<uint64_t> extra_pids;
            for (uint32_t i = 2; i < BSX_OVERLAY_UI_MAX_PANELS; ++i) {
                uint64_t ep = 0;
                CHECK(svc->create_panel(ctx, "NativeMod", "Extra", &ep) == BSX_OK);
                extra_pids.push_back(ep);
            }
            CHECK(svc->create_panel(ctx, "NativeMod", "Overflow", &tmp_pid) == BSX_E_UNAVAILABLE);
            CHECK(svc->remove_panel(ctx, pid) == BSX_OK);
            CHECK(svc->create_panel(ctx, "NativeMod", "Reclaimed", &tmp_pid) == BSX_OK);
        }
        // File work runs in order on its own thread, the newest save of a file wins, results reach FRAME.
        {
            std::vector<int> ran;
            std::vector<bool> told;
            std::promise<void> gate;
            {
                FileWorker worker;
                worker.post("slow", [&, open = gate.get_future().share()] { open.wait(); ran.push_back(1); return true; });
                Sleep(20); // the first job is running and blocked
                worker.post("ini", [&] { ran.push_back(2); return true; }, [&](bool ok) { told.push_back(ok); });
                worker.post("hud", [&]() -> bool { ran.push_back(3); throw std::runtime_error("disk"); }, [&](bool ok) { told.push_back(ok); });
                worker.post("ini", [&] { ran.push_back(4); return true; }, [&](bool ok) { told.push_back(ok); });
                worker.deliver();
                CHECK(told.empty());
                gate.set_value();
                worker.wait_idle();
                CHECK((ran == std::vector<int>{1, 4, 3}) && told.empty());
                worker.deliver();
                CHECK((told == std::vector<bool>{true, false}));
                worker.post("last", [&] { Sleep(20); ran.push_back(5); return true; });
            }
            CHECK(ran.back() == 5); // a queued save survives shutdown
        }
        // A button runs as the plugin that registered it, and goes away with that plugin.
        {
            struct Asked { bsx_plugin* self; void (*fn)(void*); void* user; };
            static std::vector<Asked> asked;
            static std::vector<int> calls;
            static bool refuse = false;
            static std::string logged;
            asked.clear(); calls.clear(); logged.clear();
            auto* const overlay = reinterpret_cast<bsx_plugin*>(0x1000);
            static auto* const mod_a = reinterpret_cast<bsx_plugin*>(0xA000);
            static auto* const mod_b = reinterpret_cast<bsx_plugin*>(0xB000);
            const bsx_overlay_ui_action_fn a_cb = [](uint64_t, uint64_t, uint32_t, uint8_t, float, int32_t, const char*, void*) { calls.push_back(1); };
            const bsx_overlay_ui_action_fn b_cb = [](uint64_t, uint64_t, uint32_t, uint8_t, float, int32_t, const char*, void*) {
                calls.push_back(2); throw std::runtime_error("mod B broke");
            };
            const bsx_overlay_ui_action_fn asi_cb = [](uint64_t, uint64_t, uint32_t, uint8_t, float, int32_t, const char*, void*) {
                calls.push_back(3); throw std::runtime_error("asi broke");
            };
            static const void *a_code, *b_code;
            a_code = code_address(a_cb); b_code = code_address(b_cb);
            const bsx_overlay_host_service_v1 host{sizeof(host), BSX_OVERLAY_HOST_VERSION, nullptr,
                [](void*, const void* p) { return p == a_code ? mod_a : p == b_code ? mod_b : nullptr; },
                [](void*, bsx_plugin*, bsx_overlay_plugin_stopped_fn, void*) { return BSX_OK; }};
            App app_;
            app_.api = api;
            app_.api.self = overlay;
            app_.api.log = [](bsx_plugin*, bsx_log_level, const char* text) { logged += text; };
            app_.api.defer = [](bsx_plugin* self, void (*fn)(void*), void* user) -> bsx_result {
                if (refuse) return BSX_E_ARGS;
                asked.push_back({self, fn, user});
                return BSX_OK;
            };
            app_.overlay_host = &host;
            app_.callback_guard = [](void*, const char* label, void (*fn)(void*), void* call) noexcept {
                try { fn(call); return true; } catch (...) { logged += label; return false; }
            };
            app_.init_native_ui();
            app_.init_custom_ui();
            auto& ui = app_.native_ui;
            const auto button = [&](const char* owner, bsx_overlay_ui_action_fn cb) {
                uint64_t p = 0, w = 0;
                CHECK(ui.create_panel(owner, "Panel", &p) == BSX_OK);
                CHECK(ui.add_widget(p, BSX_OVERLAY_UI_BUTTON, "Go", nullptr, nullptr, false, 0, 0, 1, 0, cb, nullptr, &w) == BSX_OK);
                return NativeUiAction{p, w, BSX_OVERLAY_UI_BUTTON};
            };
            const auto run_asked = [&] { auto work = std::move(asked); asked.clear(); for (auto& d : work) d.fn(d.user); };
            const auto a_btn = button("A", a_cb), b_btn = button("B", b_cb), asi_btn = button("Asi", asi_cb);
            ui.enqueue_action(b_btn); ui.enqueue_action(a_btn); ui.enqueue_action(a_btn); ui.enqueue_action(asi_btn);
            CHECK(asked.size() == 3 && asked[0].self == mod_b && asked[1].self == mod_a && asked[2].self == overlay);
            // B's exception reaches the loader, which knows it is running B. A is untouched.
            bool reached = false;
            const auto b_call = asked[0];
            asked.erase(asked.begin());
            try { b_call.fn(b_call.user); } catch (const std::runtime_error&) { reached = true; }
            CHECK(reached && calls == std::vector<int>{2});
            app_.plugin_stopped(mod_b, "Mod B");
            CHECK(logged.find("removed 1 panel(s)") != std::string::npos && logged.find("Mod B") != std::string::npos);
            CHECK(ui.snapshot().size() == 2);
            run_asked();
            CHECK((calls == std::vector<int>{2, 1, 1, 3}) && logged.find("Asi") != std::string::npos);
            // A broken standalone callback is contained and not called again.
            ui.enqueue_action(asi_btn);
            run_asked();
            CHECK(calls.size() == 4 && !ui.has_pending());
            // Refused requests: a full queue never leaves the buttons dead, and one plugin's
            // full queue doesn't take the other's room.
            refuse = true;
            for (int i = 0; i < 70; ++i) ui.enqueue_action(a_btn);
            CHECK(asked.empty() && ui.has_pending());
            refuse = false;
            ui.enqueue_action(a_btn);
            CHECK(asked.size() == 1 && asked[0].self == mod_a);
            calls.clear();
            run_asked();
            CHECK(calls.size() == 64 && !ui.has_pending());
            refuse = true;
            ui.enqueue_action(a_btn);
            refuse = false;
            ui.request_dispatch();
            run_asked();
            CHECK(calls.size() == 65);

            // The same for a custom page.
            static int page_calls = 0;
            page_calls = 0;
            const bsx_custom_ui_event_fn page_cb = [](void*, const char*, const char*, const char*, const char*, const char*) { ++page_calls; };
            a_code = code_address(page_cb);
            const char* doc = R"({"schema":"bsx.ui/1","surfaces":[{"id":"w","kind":"window","visible":true,"children":[{"kind":"button","id":"go","text":"Go"}]}]})";
            std::string err;
            CHECK(app_.custom_ui.mount_json("A", "page", doc, "", page_cb, nullptr, &err));
            CHECK(app_.custom_ui.mount_json("Asi", "page", doc, "", nullptr, nullptr, &err));
            app_.custom_ui.emit_event("A", "page", "w", "go", "click", "{}");
            CHECK(asked.size() == 1 && asked[0].self == mod_a);
            run_asked();
            CHECK(page_calls == 1);
            app_.custom_ui.emit_event("A", "page", "w", "go", "click", "{}");
            app_.plugin_stopped(mod_a, "Mod A");
            run_asked();
            CHECK(page_calls == 1 && app_.custom_ui.list_surfaces().size() == 1);
        }
        // Console history (32 cap, dedup, Up/Down + draft restoration) and Clear anchor.
        {
            App h_app;
            h_app.active_tab = 0;
            h_app.model = snapshot(api, c, "0.7.8", "1.0.test");
            for (int i = 1; i <= 35; ++i) push_console_history(h_app, "cmd_" + std::to_string(i));
            push_console_history(h_app, "cmd_35"); // consecutive duplicate ignored
            CHECK(h_app.console_history.size() == 32 && h_app.console_history.front() == "cmd_4" &&
                  h_app.console_history.back() == "cmd_35");
            strcpy_s(h_app.input, "draft()");
            CHECK(step_console_history(h_app, -1, h_app.input, sizeof(h_app.input)) &&
                  std::string(h_app.input) == "cmd_35");
            CHECK(step_console_history(h_app, -1, h_app.input, sizeof(h_app.input)) &&
                  std::string(h_app.input) == "cmd_34");
            CHECK(step_console_history(h_app, 1, h_app.input, sizeof(h_app.input)) &&
                  std::string(h_app.input) == "cmd_35");
            CHECK(step_console_history(h_app, 1, h_app.input, sizeof(h_app.input)) &&
                  std::string(h_app.input) == "draft()");
            CHECK(!step_console_history(h_app, 1, h_app.input, sizeof(h_app.input)));

            h_app.model.output = "42\n";
            const WidgetsV1 clear_widgets{
                [](const char*) {}, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return label_text(lbl) == "Clear"; },
                [](const char*, bool*) { return false; },
                [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {},
                [] {}, [](float, const char*) {},
                [](const char*, int*, const char*) { return false; },
                [](const char*, char*, size_t) { return false; },
                [](const char*, bool def_open) { return def_open; }
            };
            record_ui(h_app);
            replay_ui(h_app, clear_widgets);
            CHECK(filter_console_text(h_app.model.output, h_app.console_clear_anchor).find("waiting for new output") != std::string::npos);
            h_app.model.output += "42\n"; // repeating identical line still appears!
            CHECK(filter_console_text(h_app.model.output, h_app.console_clear_anchor) == "42\n");
        }
        // Tab bar switching (@tab:0..5) and DefaultTab configuration parsing.
        {
            CHECK(parse_tab("Mods") == 1 && parse_tab("Status") == 2 && parse_tab("Tools") == 2 &&
                  parse_tab("Console") == 3 && parse_tab("Log") == 4 && parse_tab("Settings") == 5 &&
                  parse_tab("All") == 0 && parse_tab("bogus") == 1);
            auto tab_api = api;
            tab_api.config_string = [](bsx_plugin*, const char*, const char* name, const char*, char* out, size_t cap) {
                if (std::strcmp(name, "DefaultTab") == 0) return copy("Console", out, cap);
                return copy("F10", out, cap);
            };
            CHECK(configuration(tab_api).default_tab == 3);

            App tab_app;
            tab_app.config.show_dev_tabs = true;
            tab_app.model = snapshot(api, c, "0.7.8", "1.0.test");
            auto sp_ptr = std::make_unique<bsx_lua_ui_panel_v6>();
            auto& sp = *sp_ptr;
            sp.panel_id = 5; strcpy_s(sp.owner, "demo"); strcpy_s(sp.title, "DemoPanel");
            tab_app.model.script_panels.push_back(sp);
            tab_app.active_tab = 1; // Mods tab
            static std::vector<std::string> seen_headers;
            seen_headers.clear();
            const WidgetsV1 tab_widgets{
                [](const char*) {}, [] {},
                [](const char* lbl) { seen_headers.emplace_back(lbl); return true; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return label_text(lbl) == "Console"; },
                [](const char*, bool*) { return false; },
                [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            record_ui(tab_app);
            replay_ui(tab_app, tab_widgets);
            CHECK(seen_headers.size() == 1 && seen_headers[0] == "DemoPanel [demo]##hdr_panel");
            CHECK(tab_app.active_tab == 3); // clicking "Console" button switched active_tab -> 3
            seen_headers.clear();
            record_ui(tab_app);
            replay_ui(tab_app, tab_widgets);
            CHECK(seen_headers.size() == 1 && seen_headers[0] == "Lua console##hdr_console");
        }
        // Wave A: corner toasts, BSX_LUA_UI_HOTKEY capture (chord/cancel/clear), and overlay ToggleKey rebind/persistence.
        {
            static int toast_svc_mode = 0; // 0=ok, 1=bad_ver, 2=bad_size, 3=off
            toast_svc_mode = 0;
            bsx_lua_toast_service_v1 tsvc{sizeof(tsvc), BSX_LUA_TOAST_VERSION, nullptr,
                [](void*, bsx_lua_toast_v1* out, size_t cap) -> size_t {
                    if (out && cap >= 2) {
                        out[0] = bsx_lua_toast_v1{};
                        out[0].toast_id = 1; out[0].level = BSX_LUA_TOAST_OK; out[0].remaining_ms = 2500; out[0].duration_ms = 3000;
                        strcpy_s(out[0].owner, "tweaks"); strcpy_s(out[0].text, "Free Fly ON");
                        out[1] = bsx_lua_toast_v1{};
                        out[1].toast_id = 2; out[1].level = BSX_LUA_TOAST_WARN; out[1].remaining_ms = 175; out[1].duration_ms = 2000;
                        strcpy_s(out[1].owner, "tweaks"); strcpy_s(out[1].text, "Fading Toast");
                    }
                    return 2;
                }};
            static bsx_lua_toast_service_v1* tsvc_ptr = &tsvc;
            auto wave_api = api;
            wave_api.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
                if (toast_svc_mode != 3 && std::strcmp(name, BSX_LUA_TOAST_SERVICE) == 0) return tsvc_ptr;
                return nullptr;
            };
            const auto fetched = snapshot_toasts(wave_api);
            CHECK(fetched.size() == 2 && std::string(fetched[0].text) == "Free Fly ON");
            tsvc.api_version = 2; toast_svc_mode = 1; CHECK(snapshot_toasts(wave_api).empty()); tsvc.api_version = BSX_LUA_TOAST_VERSION;
            tsvc.struct_size = 4; toast_svc_mode = 2; CHECK(snapshot_toasts(wave_api).empty()); tsvc.struct_size = sizeof(tsvc);
            toast_svc_mode = 0;

            App toast_app;
            toast_app.model.toasts = fetched;
            struct DrawnToast { std::string id; float alpha; float y; uint32_t level; std::string text; };
            static std::vector<DrawnToast> drawn_toasts;
            drawn_toasts.clear();
            draw_toasts(toast_app,
                [](const char* id, float alpha, float right_x, float y, float* out_h) -> bool {
                    CHECK(right_x > 1000.0f);
                    *out_h = 30.0f;
                    drawn_toasts.push_back({id, alpha, y, 0, ""});
                    return true;
                },
                [](uint32_t level, const char* text) {
                    drawn_toasts.back().level = level;
                    drawn_toasts.back().text = text ? text : "";
                },
                [] {}, 1280.0f);
            CHECK(drawn_toasts.size() == 2);
            CHECK(drawn_toasts[0].alpha > 0.85f && drawn_toasts[0].alpha < 0.95f && drawn_toasts[0].level == BSX_LUA_TOAST_OK);
            CHECK(drawn_toasts[1].alpha > 0.25f && drawn_toasts[1].alpha < 0.40f && drawn_toasts[1].y > drawn_toasts[0].y);

            // BSX_LUA_UI_HOTKEY capture: chord, Esc cancel, Backspace clear.
            App hk_app;
            auto hp_ptr = std::make_unique<bsx_lua_ui_panel_v6>();
            auto& hp = *hp_ptr;
            hp.panel_id = 88; hp.widget_count = 1;
            strcpy_s(hp.owner, "demo"); strcpy_s(hp.title, "Keys");
            hp.widgets[0].widget_id = 5; hp.widgets[0].kind = BSX_LUA_UI_HOTKEY;
            strcpy_s(hp.widgets[0].label, "Fly Key"); strcpy_s(hp.widgets[0].text_value, "f7");
            hk_app.model.script_panels.push_back(hp);
            hk_app.active_tab = 1;
            static int cap_mode = 0; // 0=chord, 1=cancel, 2=clear
            static bool click_fly_btn = false;
            WidgetsV1 hk_widgets{
                [](const char*) {}, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return click_fly_btn && std::string(lbl).find("Fly Key") != std::string::npos; },
                [](const char*, bool*) { return false; },
                [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            hk_widgets.poll_hotkey_capture = [](char* out, size_t cap, bool* cancelled, bool* cleared) -> bool {
                if (cancelled) *cancelled = false;
                if (cleared) *cleared = false;
                if (cap_mode == 0) { strcpy_s(out, cap, "ctrl+shift+h"); return true; }
                if (cap_mode == 1) { if (cancelled) *cancelled = true; return true; }
                if (cap_mode == 2) { if (cleared) *cleared = true; return true; }
                return false;
            };
            // Frame 1 clicks "Fly Key" button to enter capture mode; Frame 2 polls chord.
            click_fly_btn = true; record_ui(hk_app); replay_ui(hk_app, hk_widgets);
            CHECK(hk_app.pending_ui.empty() && hk_app.capturing_hotkey &&
                  hk_app.capture_panel_id == 88 && hk_app.capture_widget_id == 5);
            click_fly_btn = false; cap_mode = 0;
            record_ui(hk_app); replay_ui(hk_app, hk_widgets);
            CHECK(hk_app.pending_ui.size() == 1 && hk_app.pending_ui[0].kind == BSX_LUA_UI_HOTKEY &&
                  hk_app.pending_ui[0].text_value == "ctrl+shift+h" && !hk_app.capturing_hotkey &&
                  hk_app.capture_widget_id == 0);
            hk_app.pending_ui.clear();
            // Cancel with Esc.
            click_fly_btn = true; record_ui(hk_app); replay_ui(hk_app, hk_widgets);
            click_fly_btn = false; cap_mode = 1;
            record_ui(hk_app); replay_ui(hk_app, hk_widgets);
            CHECK(hk_app.pending_ui.empty() && !hk_app.capturing_hotkey && hk_app.capture_widget_id == 0);
            // Clear with Backspace.
            click_fly_btn = true; record_ui(hk_app); replay_ui(hk_app, hk_widgets);
            click_fly_btn = false; cap_mode = 2;
            record_ui(hk_app); replay_ui(hk_app, hk_widgets);
            CHECK(hk_app.pending_ui.size() == 1 && hk_app.pending_ui[0].text_value.empty());

            // Overlay toggle key canonical naming, capture rebind, and lossless INI persistence.
            CHECK(toggle_key_name(0x79) == "F10" && toggle_key_name(0x2D) == "Insert" && toggle_key_name(0x41) == "F10");
            App tog_app;
            tog_app.active_tab = 5; // Settings tab
            tog_app.config.toggle_key = 0x79;
            static bool click_toggle_btn = false;
            WidgetsV1 tog_widgets{
                [](const char*) {}, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return click_toggle_btn && std::string(lbl).find("Overlay Toggle Key") != std::string::npos; },
                [](const char*, bool*) { return false; },
                [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            tog_widgets.poll_hotkey_capture = [](char* out, size_t cap, bool* cancelled, bool* cleared) -> bool {
                if (cancelled) *cancelled = false;
                if (cleared) *cleared = false;
                strcpy_s(out, cap, "insert");
                return true;
            };
            click_toggle_btn = true; record_ui(tog_app); replay_ui(tog_app, tog_widgets);
            CHECK(tog_app.capturing_hotkey && tog_app.capture_is_overlay_toggle);
            click_toggle_btn = false; record_ui(tog_app); replay_ui(tog_app, tog_widgets);
            CHECK(tog_app.pending_toggle_key_name == "Insert" &&
                  !tog_app.capturing_hotkey && !tog_app.capture_is_overlay_toggle);

            const auto ini_path = std::filesystem::temp_directory_path() / "bsx-overlay-toggle-test.ini";
            std::filesystem::remove(ini_path);
            {
                std::ofstream out(ini_path, std::ios::binary);
                out << "# keep overlay header\n[Overlay]\nEnabled=1\nToggleKey=F10\nStartOpen=0\n[Other]\nFoo=Bar\n";
            }
            CHECK(save_overlay_toggle_key(ini_path.string(), "F7"));
            CHECK(save_overlay_ini_key(ini_path.string(), "KeepVisible", "1"));
            CHECK(save_overlay_ini_key(ini_path.string(), "PinnedAlpha", "65"));
            {
                std::ifstream in(ini_path, std::ios::binary);
                const std::string txt((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                CHECK(txt.find("# keep overlay header") != std::string::npos);
                CHECK(txt.find("ToggleKey=F7") != std::string::npos);
                CHECK(txt.find("ToggleKey=F10") == std::string::npos);
                CHECK(txt.find("KeepVisible=1") != std::string::npos);
                CHECK(txt.find("PinnedAlpha=65") != std::string::npos);
                CHECK(txt.find("[Other]\nFoo=Bar") != std::string::npos);
            }
            {
                bsx_interface pin_api{};
                pin_api.config_int = [](bsx_plugin*, const char*, const char* key, int32_t fallback) -> int32_t {
                    if (std::strcmp(key, "KeepVisible") == 0) return 1;
                    if (std::strcmp(key, "PinnedAlpha") == 0) return 65;
                    return fallback;
                };
                const auto parsed = configuration(pin_api);
                CHECK(parsed.keep_visible && parsed.pinned_alpha == 65);
                pin_api.config_int = [](bsx_plugin*, const char*, const char* key, int32_t fallback) -> int32_t {
                    if (std::strcmp(key, "PinnedAlpha") == 0) return 999;
                    return fallback;
                };
                CHECK(configuration(pin_api).pinned_alpha == 78);

                App pin_app;
                pin_app.open = true;
                pin_app.keep_visible = false;
                pin_app.play_through = false;
                CHECK(pin_app.is_interactive());
                bool click_pin = false;
                WidgetsV1 pin_w = tog_widgets;
                pin_w.button = [](const char* label) -> bool {
                    return false;
                };
                (void)click_pin;
                pin_app.play_through = true;
                CHECK(!pin_app.is_interactive() && pin_app.open.load());
                pin_app.play_through = false;
                CHECK(pin_app.is_interactive());
            }
            std::filesystem::remove(ini_path);
        }
        // Pinned HUD panel detection, interactive vs locked flags, and settings.ini editor service flow.
        {
            static std::string saved_s_folder, saved_s_sec, saved_s_key, saved_s_val;
            bsx_lua_settings_service_v1 set_svc{sizeof(set_svc), BSX_LUA_SETTINGS_VERSION, nullptr,
                [](void*, const char* folder, bsx_lua_setting_entry_v1* out, uint32_t cap) -> uint32_t {
                    if (!folder || std::strcmp(folder, "demo") != 0) return 0;
                    if (out && cap >= 1) {
                        strcpy_s(out[0].section, "Tweaks");
                        strcpy_s(out[0].key, "GodMode");
                        strcpy_s(out[0].value, "false");
                    }
                    return 1;
                },
                [](void*, const char* folder, const char* sec, const char* skey, const char* val) -> int32_t {
                    saved_s_folder = folder; saved_s_sec = sec; saved_s_key = skey; saved_s_val = val;
                    return BSX_OK;
                }};
            auto hud_api = api;
            static bsx_lua_settings_service_v1* set_ptr = &set_svc;
            hud_api.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
                if (std::strcmp(name, "BSX.Lua.Console/1") == 0) return &console;
                if (std::strcmp(name, BSX_LUA_SETTINGS_SERVICE) == 0) return set_ptr;
                return nullptr;
            };
            App hud_app;
            hud_app.api = hud_api;
            hud_app.model = snapshot(hud_api, c, "0.7.8", "1.0.test");
            CHECK(hud_app.model.settings_available);
            CHECK(!model_has_hud(hud_app.model));

            auto hp_ptr = std::make_unique<bsx_lua_ui_panel_v6>();
            auto& hp = *hp_ptr;
            hp.panel_id = 77;
            strcpy_s(hp.owner, "demo");
            strcpy_s(hp.title, "Combat HUD");
            hp.widget_count = 2;
            hp.widgets[0].kind = BSX_LUA_UI_HUD_CONFIG;
            hp.widgets[0].bool_value = 1;
            hp.widgets[0].float_value = 0.40f;
            hp.widgets[0].min_value = 32.0f;
            hp.widgets[0].max_value = 48.0f;
            hp.widgets[1].widget_id = 99;
            hp.widgets[1].kind = BSX_LUA_UI_TEXT;
            strcpy_s(hp.widgets[1].label, "HP: 1234");
            hud_app.model.script_panels.push_back(hp);

            float ha = 0.0f, hx = 0.0f, hy = 0.0f;
            CHECK(panel_is_hud(hp, ha, hx, hy) && ha > 0.39f && hx == 32.0f && hy == 48.0f);
            CHECK(model_has_hud(hud_app.model));

            static bool saw_hud_window = false;
            static bool saw_hud_interactive = true;
            static std::string saw_hud_text;
            saw_hud_window = false;
            saw_hud_interactive = true;
            saw_hud_text.clear();
            hud_app.open = false; // main menu closed: HUD still draws non-interactively!
            const WidgetsV1 hud_widgets{
                [](const char* txt) { saw_hud_text = txt; }, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; }, [](const char*) { return false; },
                [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            draw_hud_panels(hud_app, hud_widgets,
                [](const char*, float, float x, float y, float, float, bool interactive, float* out_x, float* out_y) -> bool {
                    saw_hud_window = true;
                    saw_hud_interactive = interactive;
                    if (out_x && out_y) { *out_x = x; *out_y = y; }
                    return true;
                },
                [] {});
            CHECK(saw_hud_window && !saw_hud_interactive && saw_hud_text == "HP: 1234");
            CHECK(hud_pos_key("demo", "Combat HUD") == "demo.Combat_HUD");

            // Simulate dragging interactively: new position is recorded & marked dirty.
            hud_app.open = true;
            draw_hud_panels(hud_app, hud_widgets,
                [](const char*, float, float, float, float, float, bool interactive, float* out_x, float* out_y) -> bool {
                    saw_hud_interactive = interactive;
                    if (out_x && out_y) { *out_x = 180.5f; *out_y = 240.0f; }
                    return true;
                },
                [] {});
            CHECK(saw_hud_interactive && hud_app.hud_positions_dirty);

            const auto hud_root = std::filesystem::u8path(argv[1]);
            std::filesystem::create_directories(hud_root);
            const auto hud_ini = (hud_root / "hud_pos.ini").u8string();
            CHECK(save_hud_positions(hud_ini, hud_app.hud_positions));
            App restored;
            restored.model = hud_app.model;
            restored.hud_positions = load_hud_positions(hud_ini);
            static float restored_x = -1.0f, restored_y = -1.0f;
            draw_hud_panels(restored, hud_widgets,
                [](const char*, float, float x, float y, float, float, bool, float*, float*) -> bool {
                    restored_x = x; restored_y = y;
                    return true;
                },
                [] {});
            CHECK(restored_x > 180.0f && restored_x < 181.0f && restored_y == 240.0f);

            // Solo HUD panel: hide_when_closed, initial w/h, paused owner suppression, and @solo_hide_menu.
            {
                App solo_app;
                bsx_lua_ui_panel_v6 sp{};
                sp.panel_id = 88;
                strcpy_s(sp.owner, "crimson_body");
                strcpy_s(sp.title, "CrimsonBody");
                sp.widget_count = 2;
                sp.widgets[0].kind = BSX_LUA_UI_HUD_CONFIG;
                sp.widgets[0].bool_value = 1;
                sp.widgets[0].float_value = 0.94f;
                sp.widgets[0].min_value = -1.0f;
                sp.widgets[0].max_value = -1.0f;
                sp.widgets[0].int_value = BSX_LUA_UI_HUD_FLAG_SOLO | BSX_LUA_UI_HUD_FLAG_HIDE_WHEN_CLOSED;
                sp.widgets[0].color[0] = 560.0f;
                sp.widgets[0].color[1] = 840.0f;
                sp.widgets[1].widget_id = 101;
                sp.widgets[1].kind = BSX_LUA_UI_TEXT;
                strcpy_s(sp.widgets[1].label, "Sculpt");
                solo_app.model.script_panels.push_back(sp);
                solo_app.model.script_rows.push_back({"crimson_body", "CrimsonBody", "on", true, false});

                HudPanelConfig hcfg{};
                CHECK(panel_hud_config(sp, hcfg));
                CHECK(hcfg.solo && hcfg.hide_when_closed && hcfg.w == 560.0f && hcfg.h == 840.0f);
                CHECK(model_has_hud(solo_app.model));
                CHECK(!model_has_pinned_hud(solo_app.model));
                CHECK(model_has_solo_hud(solo_app.model));

                // Paused solo script must not hide the main BSX window.
                solo_app.model.script_rows[0].is_paused = true;
                CHECK(!model_has_solo_hud(solo_app.model));
                solo_app.model.script_rows[0].is_paused = false;
                CHECK(model_has_solo_hud(solo_app.model));

                // Closed overlay hides hide_when_closed solo HUD.
                static int drawn_count = 0;
                static float drawn_w = 0.0f, drawn_h = 0.0f;
                drawn_count = 0; drawn_w = 0.0f; drawn_h = 0.0f;
                solo_app.open = false;
                draw_hud_panels(solo_app, hud_widgets,
                    [](const char*, float, float, float, float w, float h, bool, float*, float*) -> bool {
                        ++drawn_count; drawn_w = w; drawn_h = h; return true;
                    }, [] {});
                CHECK(drawn_count == 0);

                // Open overlay draws it with w=560, h=840 (both interactive and play-through).
                solo_app.open = true;
                draw_hud_panels(solo_app, hud_widgets,
                    [](const char*, float, float, float, float w, float h, bool, float*, float*) -> bool {
                        ++drawn_count; drawn_w = w; drawn_h = h; return true;
                    }, [] {});
                CHECK(drawn_count == 1 && drawn_w == 560.0f && drawn_h == 840.0f);

                solo_app.play_through = true;
                draw_hud_panels(solo_app, hud_widgets,
                    [](const char*, float, float, float, float w, float h, bool, float*, float*) -> bool {
                        ++drawn_count; drawn_w = w; drawn_h = h; return true;
                    }, [] {});
                CHECK(drawn_count == 2 && drawn_w == 560.0f && drawn_h == 840.0f);

                // @solo_hide_menu button in main top bar returns from expanded menu to solo mode.
                solo_app.play_through = false;
                solo_app.has_solo_hud = true;
                solo_app.solo_show_main = true;
                record_ui(solo_app);
                bool saw_hide_cmd = false;
                for (const auto& cmd : solo_app.ui_commands) {
                    if (cmd.kind == UiCommand::button && cmd.command == "@solo_hide_menu") saw_hide_cmd = true;
                }
                CHECK(saw_hide_cmd);
                const WidgetsV1 click_hide{
                    [](const char*) {}, [] {}, [](const char*) { return true; },
                    [](char*, size_t) { return false; },
                    [](const char* lbl) { return lbl && std::string_view(lbl).find("##top_solo_hide") != std::string_view::npos; },
                    [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                    [](int) {}, [] {}
                };
                replay_ui(solo_app, click_hide);
                CHECK(!solo_app.solo_show_main.load());
            }

            // Settings service round-trip helper test.
            const auto rows = list_script_settings(hud_api, "demo");
            CHECK(rows.size() == 1 && rows[0].key == "GodMode" && rows[0].value == "false");
            CHECK(save_script_setting(hud_api, "demo", "Tweaks", "GodMode", "true"));
            CHECK(saved_s_folder == "demo" && saved_s_sec == "Tweaks" && saved_s_key == "GodMode" && saved_s_val == "true");
        }
        // Wave 3: BSX.Lua.Draw/1 foreground rendering, BSX.Lua.Approval/1 1-click approve, and Mods search filter.
        {
            static std::string approved_folder;
            static float vp_w = 0.0f, vp_h = 0.0f;
            approved_folder.clear();
            vp_w = 0.0f; vp_h = 0.0f;
            bsx_lua_draw_service_v1 dsvc{sizeof(dsvc), BSX_LUA_DRAW_VERSION, nullptr,
                [](void*, bsx_lua_draw_primitive_v1* out, size_t cap) -> size_t {
                    if (out && cap >= 4) {
                        out[0] = bsx_lua_draw_primitive_v1{BSX_LUA_DRAW_LINE, 0xFF00FF00u, 0, {}, 1, 2, 30, 40, 0, 2.0f, "hud_overlay", ""};
                        out[1] = bsx_lua_draw_primitive_v1{BSX_LUA_DRAW_RECT, 0xCC112233u, 1, {}, 10, 12, 90, 50, 0, 1.0f, "hud_overlay", ""};
                        out[2] = bsx_lua_draw_primitive_v1{BSX_LUA_DRAW_CIRCLE, 0xFFFFFFFFu, 0, {}, 500, 300, 0, 0, 14.0f, 1.5f, "hud_overlay", ""};
                        out[3] = bsx_lua_draw_primitive_v1{BSX_LUA_DRAW_TEXT, 0xFFFFFFFFu, 0, {}, 25, 35, 0, 0, 0, 1.0f, "hud_overlay", "HUD"};
                    }
                    return 4;
                },
                [](void*, float w, float h) { vp_w = w; vp_h = h; }};
            bsx_lua_approval_service_v1 asvc{sizeof(asvc), BSX_LUA_APPROVAL_VERSION, nullptr,
                [](void*, bsx_lua_pending_approval_v1* out, size_t cap) -> size_t {
                    if (out && cap >= 1) {
                        std::memset(&out[0], 0, sizeof(out[0]));
                        strcpy_s(out[0].folder, "new_chg");
                        strcpy_s(out[0].name, "New Changes");
                        strcpy_s(out[0].sha256, "abcdef01");
                        out[0].changes = 1;
                    }
                    return 1;
                },
                [](void*, const char* folder, char* err, size_t cap) -> int32_t {
                    if (!folder) return BSX_E_ARGS;
                    approved_folder = folder;
                    if (err && cap) err[0] = 0;
                    return BSX_OK;
                }};
            auto w3_api = api;
            static bsx_lua_draw_service_v1* p_dsvc = &dsvc;
            static bsx_lua_approval_service_v1* p_asvc = &asvc;
            w3_api.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
                if (std::strcmp(name, BSX_LUA_DRAW_SERVICE) == 0) return p_dsvc;
                if (std::strcmp(name, BSX_LUA_APPROVAL_SERVICE) == 0) return p_asvc;
                return nullptr;
            };
            set_draw_viewport(w3_api, 1280.0f, 720.0f);
            CHECK(vp_w == 1280.0f && vp_h == 720.0f);

            App w3_app;
            w3_app.api = w3_api;
            w3_app.model = snapshot(w3_api, c, "0.7.8", "1.0.test");
            CHECK(w3_app.model.draws.size() == 4);
            CHECK(w3_app.model.pending_approvals.size() == 1 && std::string(w3_app.model.pending_approvals[0].folder) == "new_chg");

            static int lines_drawn = 0, rects_drawn = 0, circles_drawn = 0, texts_drawn = 0;
            lines_drawn = rects_drawn = circles_drawn = texts_drawn = 0;
            const ForegroundDrawApi fg{
                [](float, float, float, float, uint32_t, float) { ++lines_drawn; },
                [](float, float, float, float, uint32_t, bool, float) { ++rects_drawn; },
                [](float, float, float, uint32_t, bool, float) { ++circles_drawn; },
                [](float, float, uint32_t, const char*) { ++texts_drawn; }
            };
            draw_script_primitives(w3_app, fg);
            CHECK(lines_drawn == 1 && rects_drawn == 1 && circles_drawn == 1 && texts_drawn == 1);

            // Draw/4 font_id and text_style snapshot + text_styled dispatch
            bsx_lua_draw_service_v4 dsvc4{sizeof(dsvc4), BSX_LUA_DRAW_V4_VERSION, nullptr,
                [](void*, bsx_lua_draw_primitive_v4* out, size_t cap) -> size_t {
                    if (out && cap >= 1) {
                        out[0] = bsx_lua_draw_primitive_v4{
                            BSX_LUA_DRAW_TEXT, 0xFF00AAFFu, 0, BSX_LUA_FONT_IMPACT, BSX_LUA_TEXT_STYLE_OUTLINE, 0,
                            100.0f, 200.0f, 0, 0, 0, 0, 0, 1.0f, 1.5f, 0, 0, "dps_meter", "999!"};
                    }
                    return 1;
                },
                nullptr};
            auto w4_api = api;
            static bsx_lua_draw_service_v4* p_dsvc4 = &dsvc4;
            w4_api.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, BSX_LUA_DRAW_SERVICE_V4) == 0) return p_dsvc4;
                return nullptr;
            };
            App w4_app;
            CHECK(has_active_draws(w4_api));
            w4_app.model.draws = snapshot_draws(w4_api);
            CHECK(w4_app.model.draws.size() == 1);
            std::vector<bsx_lua_draw_primitive_v4> reused_draws;
            snapshot_draws_into(w4_api, reused_draws);
            CHECK(reused_draws.size() == 1 && reused_draws[0].font_id == BSX_LUA_FONT_IMPACT);
            bsx_interface no_draw_api = w4_api;
            no_draw_api.get_service = [](const char*) -> void* { return nullptr; };
            CHECK(!has_active_draws(no_draw_api));
            snapshot_draws_into(no_draw_api, reused_draws);
            CHECK(reused_draws.empty());
            CHECK(w4_app.model.draws[0].font_id == BSX_LUA_FONT_IMPACT);
            CHECK(w4_app.model.draws[0].text_style == BSX_LUA_TEXT_STYLE_OUTLINE);
            static uint8_t seen_font = 0, seen_style = 0;
            seen_font = seen_style = 0;
            ForegroundDrawApi fg4{};
            fg4.text_styled = [](float, float, uint32_t, float, uint8_t font_id, uint8_t text_style, const char*) {
                seen_font = font_id;
                seen_style = text_style;
            };
            draw_script_primitives(w4_app, fg4);
            CHECK(seen_font == BSX_LUA_FONT_IMPACT && seen_style == BSX_LUA_TEXT_STYLE_OUTLINE);

            // Heavy outline style + raised 4096 draw primitive cap
            w4_app.model.draws[0].text_style = BSX_LUA_TEXT_STYLE_HEAVY_OUTLINE;
            seen_style = 0;
            draw_script_primitives(w4_app, fg4);
            CHECK(seen_style == BSX_LUA_TEXT_STYLE_HEAVY_OUTLINE);
            CHECK(BSX_LUA_DRAW_V4_MAX_PRIMITIVES == 4096u);

            // Extended Draw/4 font slots (fantasy .. custom)
            w4_app.model.draws[0].font_id = BSX_LUA_FONT_FANTASY;
            seen_font = 0;
            draw_script_primitives(w4_app, fg4);
            CHECK(seen_font == BSX_LUA_FONT_FANTASY);
            w4_app.model.draws[0].font_id = BSX_LUA_FONT_CUSTOM;
            seen_font = 0;
            draw_script_primitives(w4_app, fg4);
            CHECK(seen_font == BSX_LUA_FONT_CUSTOM);

            std::string notice;
            CHECK(approve_script_changes(w3_api, "new_chg", notice));
            CHECK(approved_folder == "new_chg" && notice.find("Approved and queued reload") != std::string::npos);

            // Mods filter hides non-matching panel headers.
            w3_app.model.script_panels.resize(2);
            auto& p1 = w3_app.model.script_panels[0]; p1.panel_id = 1; strcpy_s(p1.owner, "alpha"); strcpy_s(p1.title, "Combat HUD");
            auto& p2 = w3_app.model.script_panels[1]; p2.panel_id = 2; strcpy_s(p2.owner, "beta"); strcpy_s(p2.title, "Weather Tuner");
            w3_app.active_tab = 1;
            strcpy_s(w3_app.mods_filter, "combat");
            static std::vector<std::string> seen_headers;
            seen_headers.clear();
            const WidgetsV1 flt_widgets{
                [](const char*) {}, [] {},
                [](const char* lbl) { seen_headers.emplace_back(lbl ? lbl : ""); return false; },
                [](char*, size_t) { return false; }, [](const char*) { return false; },
                [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            record_ui(w3_app);
            replay_ui(w3_app, flt_widgets);
            CHECK(seen_headers.size() == 1 && seen_headers[0].find("Combat HUD") != std::string::npos);

            // Approval/2 consent banner & @approve_caps command routing
            static uint32_t seen_caps_mask = 0;
            static std::string seen_v2_folder;
            bsx_lua_approval_service_v2 asvc2{sizeof(bsx_lua_approval_service_v2), BSX_LUA_APPROVAL_V2_VERSION, nullptr,
                [](void*, bsx_lua_pending_approval_v2* out, size_t cap) -> size_t {
                    if (out && cap >= 1) {
                        bsx_lua_pending_approval_v2 p{};
                        strcpy_s(p.folder, "cam_mod");
                        strcpy_s(p.name, "Camera Mod");
                        p.changes = 1;
                        p.approved_hash = 0;
                        p.missing_caps_mask = BSX_LUA_CAP_SERVER_COMMANDS | BSX_LUA_CAP_SNAPSHOT_PROVIDER;
                        strcpy_s(p.summary, "Approve script hash, Gameplay & World Changes, Live Game Reads");
                        out[0] = p;
                    }
                    return 1;
                },
                [](void*, const char* folder, uint32_t mask, uint8_t* restart_out, char* err_out, size_t err_cap) -> int32_t {
                    seen_v2_folder = folder ? folder : "";
                    seen_caps_mask = mask;
                    if (restart_out) *restart_out = (mask & BSX_LUA_CAP_COSAVE) ? 1 : 0;
                    if (err_out && err_cap) err_out[0] = 0;
                    return BSX_OK;
                }};
            static bsx_lua_approval_service_v2* p_asvc2 = &asvc2;
            auto v2_api = api;
            v2_api.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
                if (std::strcmp(name, BSX_LUA_APPROVAL_SERVICE_V2) == 0) return p_asvc2;
                return nullptr;
            };
            App v2_app;
            v2_app.api = v2_api;
            v2_app.model = snapshot(v2_api, c, "0.7.8", "1.0.test");
            CHECK(v2_app.model.pending_approvals_v2.size() == 1);
            v2_app.active_tab = 1;
            const WidgetsV1 v2_widgets{
                [](const char*) {}, [] {}, [](const char*) { return false; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return label_text(lbl) == "Approve & Enable"; },
                [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            record_ui(v2_app);
            replay_ui(v2_app, v2_widgets);
            CHECK(v2_app.pending_cap_approvals.size() == 1 &&
                  v2_app.pending_cap_approvals[0].folder == "cam_mod" &&
                  v2_app.pending_cap_approvals[0].caps == (BSX_LUA_CAP_SERVER_COMMANDS | BSX_LUA_CAP_SNAPSHOT_PROVIDER));
            std::string notice2;
            CHECK(approve_script_with_caps(v2_api, v2_app.pending_cap_approvals[0].folder, v2_app.pending_cap_approvals[0].caps, notice2));
            CHECK(seen_v2_folder == "cam_mod" && seen_caps_mask == (BSX_LUA_CAP_SERVER_COMMANDS | BSX_LUA_CAP_SNAPSHOT_PROVIDER));
            CHECK(notice2 == "Approved and queued reload for cam_mod"); // BSX_OK is not proof that the script runs
            bool needs_restart = false;
            CHECK(approve_script_with_caps(v2_api, "cam_mod", BSX_LUA_CAP_COSAVE, notice2, 0, {}, &needs_restart) && needs_restart);
            CHECK(notice2 == "Approved cam_mod (restart the game once to activate Co-Save)");

            // Approval/3: the click carries the file hash the player saw, and an approval can be withdrawn.
            static std::string v3_folder, v3_sha, v3_revoked;
            static bsx_lua_approval_service_v3 asvc3{sizeof(bsx_lua_approval_service_v3), BSX_LUA_APPROVAL_V3_VERSION, nullptr,
                [](void*, bsx_lua_pending_approval_v2*, size_t) -> size_t { return 0; },
                [](void*, const char* folder, const char* sha, uint32_t, uint8_t*, char* err, size_t cap) -> int32_t {
                    v3_folder = folder; v3_sha = sha;
                    if (v3_sha == "abc123") return BSX_OK;
                    strcpy_s(err, cap, "script files changed");
                    return BSX_E_UNAVAILABLE;
                },
                [](void*, bsx_lua_approved_script_v1* out, size_t cap) -> size_t {
                    if (out && cap) strcpy_s(out[0].folder, "cam_mod");
                    return 1;
                },
                [](void*, const char* folder, char*, size_t) -> int32_t { v3_revoked = folder; return BSX_OK; }};
            auto v3_api = v2_api;
            v3_api.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
                if (std::strcmp(name, BSX_LUA_APPROVAL_SERVICE_V2) == 0) return p_asvc2;
                if (std::strcmp(name, BSX_LUA_APPROVAL_SERVICE_V3) == 0) return &asvc3;
                return nullptr;
            };
            CHECK(snapshot_approved_scripts(v2_api).empty());
            CHECK(snapshot_approved_scripts(v3_api) == std::vector<std::string>{"cam_mod"});
            CHECK(approve_script_with_caps(v3_api, "cam_mod", 0, notice2, 0, "abc123") && v3_folder == "cam_mod");
            CHECK(!approve_script_with_caps(v3_api, "cam_mod", 0, notice2, 0, "old") && notice2 == "script files changed");
            CHECK(!revoke_script_approval(v2_api, "cam_mod", notice2, 0) && v3_revoked.empty());
            CHECK(revoke_script_approval(v3_api, "cam_mod", notice2, 0) && v3_revoked == "cam_mod");
            CHECK(notice2.find("approval withdrawn") != std::string::npos);

            // The Mods notice follows an approval: queued first, then only what the runtime reports.
            {
                using Phase = ApprovalNotice::Phase;
                const auto pending_row = [](const char* sha, uint32_t missing) {
                    bsx_lua_pending_approval_v2 pa{};
                    strcpy_s(pa.folder, "cam_mod"); strcpy_s(pa.sha256, sha);
                    pa.changes = 1; pa.missing_caps_mask = missing;
                    return pa;
                };
                const auto script_state = [](const char* state, bool on, bool paused = false) {
                    return std::vector<ScriptRow>{{"cam_mod", "Camera Mod", state, on, paused}};
                };
                Model before;
                before.pending_approvals_v2 = {pending_row("abc123", 0)};
                before.script_rows = script_state("on (read-only: changes not allowed in BSX.Lua.dll.ini); errors=0", true);
                const auto queued = request_approval(v3_api, before, "cam_mod", 0, 0, "abc123");
                CHECK(queued.phase == Phase::Queued && queued.text == "Approved and queued reload for cam_mod");
                CHECK(queued.sha256 == "abc123" && !queued.settled);
                {
                    // A click approves the files it was shown for, never newer ones that wait by now.
                    static std::string waiting, approved_with;
                    static bool was_approved, listed = true;
                    static int approvals;
                    static bsx_lua_approval_service_v2 pin2{sizeof pin2, BSX_LUA_APPROVAL_V2_VERSION, nullptr,
                        [](void*, bsx_lua_pending_approval_v2* out, size_t cap) -> size_t {
                            if (out && cap) { out[0] = {}; strcpy_s(out[0].folder, listed ? "cam_mod" : "other"); strcpy_s(out[0].sha256, waiting.c_str()); }
                            return 1;
                        },
                        [](void*, const char*, uint32_t, uint8_t*, char*, size_t) -> int32_t { ++approvals; return BSX_OK; }};
                    static bsx_lua_approval_service_v3 pin3{sizeof pin3, BSX_LUA_APPROVAL_V3_VERSION, nullptr, pin2.list_pending,
                        [](void*, const char*, const char* sha, uint32_t, uint8_t*, char*, size_t) -> int32_t {
                            ++approvals; approved_with = sha; return BSX_OK;
                        },
                        [](void*, bsx_lua_approved_script_v1* out, size_t cap) -> size_t {
                            if (was_approved && out && cap) strcpy_s(out[0].folder, "cam_mod");
                            return was_approved ? 1 : 0;
                        },
                        [](void*, const char*, char*, size_t) -> int32_t { return BSX_OK; }};
                    static bsx_lua_approval_service_v1 pin1{sizeof pin1, BSX_LUA_APPROVAL_VERSION, nullptr,
                        [](void*, bsx_lua_pending_approval_v1* out, size_t cap) -> size_t {
                            if (out && cap) { out[0] = {}; strcpy_s(out[0].folder, listed ? "cam_mod" : "other"); strcpy_s(out[0].sha256, waiting.c_str()); }
                            return 1;
                        },
                        [](void*, const char*, char*, size_t) -> int32_t { ++approvals; return BSX_OK; }};
                    bsx_interface oldest_host{}, old_host{}, new_host{};
                    oldest_host.get_service = [](const char* name) -> void* {
                        return std::strcmp(name, BSX_LUA_APPROVAL_SERVICE) == 0 ? &pin1 : nullptr;
                    };
                    old_host.get_service = [](const char* name) -> void* {
                        return std::strcmp(name, BSX_LUA_APPROVAL_SERVICE_V2) == 0 ? &pin2 : nullptr;
                    };
                    new_host.get_service = [](const char* name) -> void* {
                        return std::strcmp(name, BSX_LUA_APPROVAL_SERVICE_V2) == 0 ? static_cast<void*>(&pin2)
                             : std::strcmp(name, BSX_LUA_APPROVAL_SERVICE_V3) == 0 ? static_cast<void*>(&pin3) : nullptr;
                    };
                    const auto click = [&](const bsx_interface& host, const char* shown, const char* now, bool approved) {
                        waiting = now; was_approved = approved; approvals = 0; approved_with.clear();
                        // The model can be as new as the host. Its hash is still not what the player saw.
                        Model m;
                        m.pending_approvals_v2 = {pending_row(now, BSX_LUA_CAP_SERVER_COMMANDS)};
                        const auto n = request_approval(host, m, "cam_mod", BSX_LUA_CAP_SERVER_COMMANDS, 0, shown);
                        CHECK(n.sha256 == shown && (n.phase == Phase::Failed) == (approvals == 0));
                        CHECK(approvals || n.text == "Failed to approve cam_mod");
                        CHECK(!n.settled); // also a refusal waits for the first snapshot after the click
                        return approvals == 1;
                    };
                    CHECK(click(new_host, "", "", true) && approved_with.empty()); // only a capability was missing
                    CHECK(click(old_host, "", "", true));
                    CHECK(!click(new_host, "", "def456", true) && !click(old_host, "", "def456", true));
                    CHECK(!click(new_host, "", "", false)); // never approved, and no hash was shown
                    CHECK(click(old_host, "abc123", "abc123", false) && !click(old_host, "abc123", "def456", false));
                    CHECK(click(oldest_host, "abc123", "abc123", false) && !click(oldest_host, "abc123", "def456", false));
                    // The row the player clicked is gone. An older host would approve whatever is on disk.
                    listed = false;
                    for (const auto* host : {&oldest_host, &old_host})
                        CHECK(!click(*host, "abc123", "abc123", false) && !click(*host, "abc123", "", true) && !click(*host, "", "", true));
                    CHECK(click(new_host, "", "", true) && !click(new_host, "", "", false));
                    listed = true;
                    // Approval/3 compares the shown hash with the files and says what is wrong.
                    CHECK(click(new_host, "abc123", "def456", false) && approved_with == "abc123");
                }
                // Settles one queued approval on a model and returns what the Mods tab shows.
                const auto settle = [&](ApprovalNotice n, const Model& m, size_t lang = 0) {
                    std::vector<ApprovalNotice> list{std::move(n)};
                    update_approval_notices(list, m, lang);
                    CHECK(list.size() == 1);
                    return list[0];
                };
                const auto gone = [](ApprovalNotice n, const Model& m) {
                    std::vector<ApprovalNotice> list{std::move(n)};
                    update_approval_notices(list, m);
                    return list.empty();
                };
                CHECK(settle(queued, before).phase == Phase::Queued); // the host has not reloaded it yet
                CHECK(settle(request_approval(v3_api, {}, "cam_mod", 0, 0, "abc123"), {}).phase == Phase::Queued); // no status service

                // One script's row as BSX.Status/1 has it: cut at the size of its fields, diagnostics before the state.
                static std::string row_reason, row_status;
                static bool row_on;
                static bsx_status_service_v1 row_service{sizeof row_service, 1, []() -> uint32_t { return 1; },
                    [](uint32_t, bsx_status_row_v1* row) -> bsx_result {
                        *row = {};
                        strcpy_s(row->file, "scripts/cam_mod"); strcpy_s(row->name, "Camera Mod");
                        row->state = row_on ? BSX_PLUGIN_LOADED : BSX_PLUGIN_DISABLED;
                        std::memcpy(row->reason, row_reason.data(), (std::min)(row_reason.size(), sizeof row->reason - 1));
                        std::memcpy(row->status, row_status.data(), (std::min)(row_status.size(), sizeof row->status - 1));
                        return BSX_OK;
                    }};
                bsx_interface row_api{};
                row_api.get_service = [](const char* name) -> void* {
                    return std::strcmp(name, "BSX.Status/1") == 0 ? &row_service : nullptr;
                };
                const auto reported = [&](std::string reason, std::string status, bool on = false) {
                    row_reason = std::move(reason); row_status = std::move(status); row_on = on;
                    auto m = snapshot(row_api, c, "test", "test");
                    CHECK(m.script_rows.size() == 1 && m.script_rows[0].folder == "cam_mod" && m.script_rows[0].is_on == on);
                    return m;
                };
                const auto on_console = [](const char* line) {
                    Model m;
                    m.script_rows = parse_script_rows(line);
                    CHECK(m.script_rows.size() == 1);
                    return m;
                };

                // Loading is a state of its own, not a word at the end of some other state.
                Model after = reported("pending", "errors=0; pending");
                CHECK(after.script_rows[0].state == "pending; errors=0");
                CHECK(settle(queued, after).phase == Phase::Queued);
                CHECK(settle(queued, reported("waiting for changes approval", "errors=1; last error: old; pending")).phase == Phase::Queued);
                CHECK(settle(queued, on_console("[cam_mod] Camera Mod: pending; errors=0")).phase == Phase::Queued);
                // An older error can quote a state. Loading is still what the row ends with.
                for (const char* reason : {"pending", "waiting for changes approval", ""}) {
                    const auto m = reported(reason, "errors=1; last error: prev; off: x; pending");
                    CHECK(m.script_rows[0].state == "pending; errors=1; last error: prev; off: x");
                    CHECK(settle(queued, m).phase == Phase::Queued);
                }
                CHECK(reported("pending", "errors=1; last error: a; pending; off: a; pending").script_rows[0].state ==
                      "pending; errors=1; last error: a; pending; off: a");
                for (const auto& m : {reported("off: action pending", "errors=1; last error: action pending; off: action pending"),
                                      reported("off: a; pending", "errors=1; last error: a; pending; off: a; pending"),
                                      reported("waiting for changes approval", "errors=1; last error: action pending; off: action pending"),
                                      reported("waiting for changes approval", "errors=1; last error: a; pending; off: a; pending"),
                                      reported("waiting for changes approval", "errors=1; last error: a; pending\nstack traceback:\n  main.lua:4; off: a; pending"),
                                      on_console("[cam_mod] Camera Mod: off: action pending; errors=1; last error: action pending")}) {
                    const auto off = settle(queued, m);
                    CHECK(off.phase == Phase::Inactive && off.text.find("aren't active: off: a") != std::string::npos &&
                          off.text.compare(off.text.size() - 7, 7, "pending") == 0);
                }

                // A long error fills the row before its state. The notice and the Mods list still start with the state.
                {
                    const std::string why = "main.lua:4: " + std::string(200, 'x');
                    std::string trace = "stack traceback:";
                    for (int i = 0; i < 20; ++i) trace += "\n  main.lua:" + std::to_string(100 + i) + " in update_every_companion_close_by";
                    const auto long_status = "errors=1; last error: " + why + "\n" + trace + "; off: " + why;
                    CHECK(long_status.find("; off:") > 1024 - 6);
                    auto m = reported("off: " + why, long_status);
                    CHECK(m.script_rows[0].state.rfind("off: " + why + "; errors=1; last error: main.lua:4: ", 0) == 0);
                    auto cut = settle(queued, m);
                    CHECK(cut.phase == Phase::Inactive && cut.text.find("aren't active: off: main.lua:4: xxx") != std::string::npos);
                    CHECK(cut.text.find("errors=") == std::string::npos && cut.text.find("last error") == std::string::npos);
                    // The reason asks for an approval when the files changed again.
                    m = reported("waiting for changes approval (read-only if otherwise eligible); BSX/plugins/BSX.Lua.dll.ini:\n[Changes]", long_status);
                    CHECK(m.script_rows[0].state.rfind("off: " + why + "; errors=1; ", 0) == 0);
                    CHECK(settle(queued, m).text == cut.text);
                    // The host cuts by bytes. No field may leave half a character behind.
                    for (size_t pad = 0; pad < 4; ++pad) {
                        std::string accents(pad, 'x');
                        while (accents.size() < 1100) accents += "\xE2\x82\xAC";
                        const auto state = reported("off: " + accents, "errors=1; last error: " + accents + "; off: " + accents).script_rows[0].state;
                        const auto end = state.find("; errors=1");
                        CHECK(end != state.npos && state.rfind("off: ", 0) == 0);
                        CHECK(state.compare(end - 3, 3, "\xE2\x82\xAC") == 0 && state.compare(state.size() - 3, 3, "\xE2\x82\xAC") == 0);
                    }
                    // Errors that quote a state don't replace the real one, on or off.
                    CHECK(reported("off: b; off: c", "errors=1; last error: b; off: c; off: b; off: c").script_rows[0].state ==
                          "off: b; off: c; errors=1; last error: b; off: c");
                    CHECK(reported("", "errors=1; off: needs ID").script_rows[0].state == "off: needs ID; errors=1");
                    CHECK(reported("waiting for native approval", "errors=1; last error: b; off: c; off: not approved").script_rows[0].state ==
                          "off: not approved; errors=1; last error: b; off: c"); // not every state is logged as an error
                    m = reported("on (read-only: changes approval withdrawn)",
                                 "errors=1; last error: a; off: b; on (read-only: changes approval withdrawn)", true);
                    CHECK(m.script_rows[0].state == "on (read-only: changes approval withdrawn); errors=1; last error: a; off: b");
                    CHECK(settle(queued, m).phase == Phase::Inactive);
                }

                after.script_rows = script_state("on; errors=0", true);
                auto shown = settle(queued, after);
                CHECK(shown.phase == Phase::Active && shown.text == "Approved and enabled cam_mod (active now)");
                after.script_rows = script_state("on; errors=1; last error: main.lua:4: (read-only", true);
                CHECK(settle(queued, after).phase == Phase::Active); // a logged error is not the state

                // The reload fails: never a success, and the reason is the runtime's own.
                Model failed;
                failed.script_rows = script_state("off: file size limit; errors=7; last error: file size limit main.lua:0", false);
                shown = settle(queued, failed);
                CHECK(shown.phase == Phase::Inactive && shown.detail.empty() &&
                      shown.text == "Approved cam_mod, but its changes aren't active: off: file size limit");
                shown = settle(queued, failed, locale_index_from_code("FRE"));
                CHECK(shown.text == "cam_mod approuv\xC3\xA9, mais ses modifications ne sont pas actives : off: file size limit");
                for (size_t lang = 0; lang < i18n_data::kLocaleCount; ++lang) {
                    shown = settle(queued, failed, lang);
                    CHECK(shown.text.find("cam_mod") != std::string::npos && shown.text.find("off: file size limit") != std::string::npos);
                }
                // On, but the files changed again before the reload, or the player paused it.
                Model read_only;
                read_only.pending_approvals_v2 = {pending_row("def456", 0)};
                read_only.script_rows = script_state("on (read-only: changes approval hash missing or mismatched); errors=0", true);
                shown = settle(queued, read_only);
                CHECK(shown.phase == Phase::Inactive && shown.text.find("missing or mismatched") != std::string::npos);
                Model paused;
                paused.script_rows = script_state("on [paused]; errors=0", true, true);
                CHECK(settle(queued, paused).phase == Phase::Inactive);
                // A long state is cut between characters.
                Model wordy;
                std::string long_state = "off: ";
                while (long_state.size() < 400) long_state += "\xC3\xA9";
                wordy.script_rows = script_state(long_state.c_str(), false);
                shown = settle(queued, wordy);
                CHECK(shown.text.size() < 240 && shown.text.compare(shown.text.size() - 5, 5, "\xC3\xA9...") == 0);

                // Only a capability was missing: the row goes once the host has turned it on.
                Model caps;
                caps.pending_approvals_v2 = {pending_row("", BSX_LUA_CAP_SERVER_COMMANDS)};
                caps.script_rows = script_state("on; errors=0", true);
                const auto caps_queued = request_approval(v2_api, caps, "cam_mod", BSX_LUA_CAP_SERVER_COMMANDS);
                CHECK(settle(caps_queued, caps).phase == Phase::Queued);
                after.script_rows = script_state("on; errors=0", true);
                CHECK(settle(caps_queued, after).phase == Phase::Active);

                // Co-Save waits for a restart, also when the script fails to load.
                const auto save_queued = request_approval(v2_api, caps, "cam_mod", BSX_LUA_CAP_COSAVE);
                CHECK(save_queued.restart && save_queued.phase == Phase::Queued);
                shown = settle(save_queued, after);
                CHECK(shown.phase == Phase::Restart && shown.text.find("restart the game once") != std::string::npos);
                shown = settle(save_queued, failed);
                CHECK(shown.phase == Phase::Inactive && shown.detail.find("restart the game once") != std::string::npos);
                // Another language before or after the result came in: the notice follows it.
                {
                    const size_t french = locale_index_from_code("FRE");
                    const auto restart_in = [&](size_t lang) { return tr_fmt(lang, StrId::NoticeApprovedRestart, {{"folder", "cam_mod"}}); };
                    CHECK(restart_in(0) != restart_in(french));
                    CHECK(settle(save_queued, caps, french).text == restart_in(french)); // still queued
                    shown = settle(save_queued, after, french);
                    CHECK(shown.phase == Phase::Restart && shown.text == restart_in(french));
                    CHECK(settle(shown, after).text == restart_in(0));
                    shown = settle(settle(save_queued, failed), failed, french);
                    CHECK(shown.detail == restart_in(french) && shown.text.find("ne sont pas actives : off: file size limit") != std::string::npos);
                }

                // A refused approval shows the host's reason until something about the script changes.
                const auto clicked = request_approval(v3_api, before, "cam_mod", 0, 0, "old");
                CHECK(clicked.phase == Phase::Failed && clicked.text == "script files changed" && !clicked.settled);
                const auto refused = settle(clicked, before);
                CHECK(refused.settled && settle(refused, before, locale_index_from_code("FRE")).text == "script files changed");
                Model reloaded = before;
                reloaded.script_rows = script_state("on (read-only: changes not allowed in BSX.Lua.dll.ini); errors=3; last error: x", true);
                CHECK(!gone(refused, reloaded)); // another logged error is not a change
                reloaded.pending_approvals_v2 = {pending_row("def456", 0)};
                CHECK(gone(refused, reloaded));  // reloaded: other files wait now
                reloaded.pending_approvals_v2 = {pending_row("abc123", BSX_LUA_CAP_SERVER_COMMANDS)};
                CHECK(gone(refused, reloaded));  // it asks for something else
                reloaded = before;
                reloaded.approved_scripts = {"cam_mod"};
                CHECK(gone(refused, reloaded));  // approved in another way
                CHECK(gone(refused, after) && gone(refused, failed) && gone(refused, {})); // on, off, removed
                {
                    // The page was older than the host at the click: its first snapshot differs, and the refusal stays.
                    Model newer_files = before, other_caps = before, approved_since = after, folder_gone = before;
                    newer_files.pending_approvals_v2 = {pending_row("def456", 0)};
                    other_caps.pending_approvals_v2 = {pending_row("abc123", BSX_LUA_CAP_SERVER_COMMANDS)};
                    approved_since.approved_scripts = {"cam_mod"};
                    folder_gone.script_rows = script_state("off: folder removed; errors=0", false); // the host still lists it
                    const Model* const states[]{&before, &newer_files, &other_caps, &approved_since, &failed, &folder_gone};
                    for (const auto* first : states) {
                        const auto kept = settle(settle(clicked, *first), *first);
                        CHECK(kept.phase == Phase::Failed && kept.text == clicked.text && kept.settled);
                        for (const auto* later : states) CHECK(gone(kept, *later) == (later != first));
                        CHECK(gone(kept, {}));
                    }
                    CHECK(gone(clicked, {})); // no row left that could end it
                    const auto no_status = request_approval(v3_api, {}, "cam_mod", 0, 0, "old");
                    CHECK(settle(settle(no_status, {}), {}).text == "script files changed");
                }
                {
                    // Reload answers "reload before approving", also when the files are the same again.
                    std::vector<ApprovalNotice> list{refused, queued};
                    list[1].folder = "other";
                    drop_refusals_on_reload(list, ":reload other");
                    drop_refusals_on_reload(list, ":pause cam_mod");
                    CHECK(list.size() == 2);
                    drop_refusals_on_reload(list, ":reload cam_mod");
                    CHECK(list.size() == 1 && list[0].phase == Phase::Queued);
                    list.push_back(refused);
                    list.push_back(clicked);
                    drop_refusals_on_reload(list, ":reload-all");
                    CHECK(list.size() == 1 && list[0].phase == Phase::Queued);
                }
                // No approval service at all.
                const auto absent = request_approval(api, before, "cam_mod", 0);
                CHECK(absent.phase == Phase::Failed && !absent.text.empty());

                // A result goes away when the script's state moves on, in both directions.
                std::vector<ApprovalNotice> list{settle(queued, after)};
                update_approval_notices(list, after);
                CHECK(list.size() == 1);
                update_approval_notices(list, failed);
                CHECK(list.empty());
                list = {settle(queued, failed)};
                update_approval_notices(list, after);
                CHECK(list.empty());
                put_approval_notice(list, queued);
                put_approval_notice(list, request_revoke(v3_api, after, "cam_mod"));
                CHECK(list.size() == 1 && list[0].phase == Phase::Revoked);
                // Removed before or after the reload. The host keeps the row and the pending hash of a removed folder.
                Model removed = before;
                removed.script_rows = script_state("off: folder removed; errors=0", false);
                CHECK(gone(queued, removed) && gone(queued, {}));
                CHECK(gone(settle(queued, after), removed) && gone(settle(queued, failed), {}));
                // Newer files wait: "approved" is no longer about them, even when the state reads the same.
                Model newer = failed;
                newer.pending_approvals_v2 = {pending_row("def456", 0)};
                CHECK(gone(settle(queued, failed), newer));

                // A withdrawn approval: kept while the reload is queued and while the script runs read-only.
                Model approved_on = after;
                approved_on.approved_scripts = {"cam_mod"};
                const auto revoked = request_revoke(v3_api, approved_on, "cam_mod");
                CHECK(revoked.phase == Phase::Revoked && settle(revoked, approved_on).phase == Phase::Revoked);
                Model withdrawn;
                withdrawn.script_rows = script_state("on (read-only: changes approval withdrawn); errors=0", true);
                withdrawn.pending_approvals_v2 = {pending_row("abc123", 0)};
                shown = settle(revoked, withdrawn);
                CHECK(shown.phase == Phase::Revoked && shown.settled && settle(shown, withdrawn).text == revoked.text);
                CHECK(settle(shown, withdrawn, locale_index_from_code("FRE")).text ==
                      tr_fmt(locale_index_from_code("FRE"), StrId::NoticeRevoked, {{"folder", "cam_mod"}}));
                // Never green over a script that failed, went away, was approved again or got newer files.
                Model crashed = approved_on;
                crashed.script_rows = failed.script_rows;
                CHECK(gone(revoked, crashed) && gone(revoked, failed) && gone(revoked, removed) && gone(revoked, {}));
                CHECK(gone(shown, failed) && gone(shown, {}) && gone(shown, approved_on));
                Model withdrawn_newer = withdrawn;
                withdrawn_newer.pending_approvals_v2 = {pending_row("def456", 0)};
                CHECK(gone(shown, withdrawn_newer));
                // A refused withdrawal is a failure like any other.
                const auto not_revoked = request_revoke(v2_api, approved_on, "cam_mod");
                CHECK(not_revoked.phase == Phase::Failed && !not_revoked.settled);
                CHECK(gone(settle(not_revoked, approved_on), withdrawn) && !gone(settle(not_revoked, withdrawn), withdrawn));

                // Each result has its own colour: only a confirmed one looks like a success.
                // Only wrapped text counts: a line of colored_text runs out of the window.
                using Color = std::array<float, 4>;
                static std::vector<std::pair<std::string, Color>> notice_lines;
                static std::vector<std::pair<int, Color>> style;
                static std::string plain_lines;
                WidgetsV1 color_widgets = v2_widgets;
                color_widgets.text = [](const char* text) { plain_lines += text; plain_lines += '\n'; };
                color_widgets.button = [](const char*) { return false; };
                color_widgets.colored_text = [](const char* text, const float*) { plain_lines += text; plain_lines += '\n'; };
                color_widgets.push_style_color = [](int idx, const float* c) { style.push_back({idx, {c[0], c[1], c[2], c[3]}}); };
                color_widgets.pop_style_color = [](int count) {
                    CHECK(count >= 0 && style.size() >= static_cast<size_t>(count));
                    style.resize(style.size() - static_cast<size_t>(count));
                };
                color_widgets.text_wrapped = [](const char* text) {
                    CHECK(!style.empty() && style.back().first == BSX_LUA_UI_COLOR_TEXT);
                    notice_lines.push_back({text, style.back().second});
                };
                const auto draw_notice = [&](const ApprovalNotice& n, const WidgetsV1& widgets, bool replay, size_t lang = 0) {
                    App notice_app;
                    notice_app.active_tab = 1;
                    notice_app.locale.display_index = lang;
                    notice_app.approval_notices = {n};
                    notice_lines.clear(); style.clear(); plain_lines.clear();
                    if (replay) { record_ui(notice_app); replay_ui(notice_app, widgets); }
                    else contents(notice_app, widgets);
                    CHECK(style.empty()); // as many pops as pushes
                };
                const auto color_of = [&](const ApprovalNotice& n) {
                    draw_notice(n, color_widgets, true);
                    for (const auto& [text, color] : notice_lines) if (text == n.text) return color;
                    throw std::runtime_error("approval notice not drawn wrapped: " + n.text);
                };
                const auto active_color = color_of(settle(queued, after)), failed_color = color_of(settle(queued, failed));
                CHECK(color_of(queued) != active_color && color_of(queued) != failed_color && active_color != failed_color);
                CHECK(color_of(refused) == failed_color);
                // A long reason in French with its Co-Save detail: both lines wrap, in full, on both drawing paths.
                {
                    const size_t french = locale_index_from_code("FRE");
                    std::string why = "off: ";
                    while (why.size() < 150) why += "param\xC3\xA8tre refus\xC3\xA9 ";
                    Model long_off;
                    long_off.script_rows = script_state(why.c_str(), false);
                    const auto long_notice = settle(save_queued, long_off, french);
                    CHECK(long_notice.text.size() > 200 && long_notice.text.find(why) != std::string::npos && !long_notice.detail.empty());
                    for (const bool replay : {true, false}) {
                        draw_notice(long_notice, color_widgets, replay, french);
                        CHECK(notice_lines.size() == 2 && notice_lines[0].first == long_notice.text && notice_lines[1].first == long_notice.detail);
                        CHECK(notice_lines[0].second == failed_color && notice_lines[1].second == color_of(queued));
                        CHECK(plain_lines.find(why) == std::string::npos);
                    }
                    // Widget tables without wrapping, and without style colours, still show both lines.
                    auto no_wrap = color_widgets, no_style = color_widgets;
                    no_wrap.text_wrapped = nullptr;
                    no_style.push_style_color = nullptr;
                    no_style.text_wrapped = [](const char* text) { CHECK(style.empty()); plain_lines += text; plain_lines += '\n'; };
                    for (const auto& widgets : {no_wrap, no_style}) for (const bool replay : {true, false}) {
                        draw_notice(long_notice, widgets, replay, french);
                        CHECK(notice_lines.empty() && plain_lines.find(long_notice.text + "\n") != std::string::npos &&
                              plain_lines.find(long_notice.detail + "\n") != std::string::npos);
                    }
                }
            }

            // Wave 10: BSX.Lua.Conflicts/1 snapshot parsing, UI buttons, and override callbacks
            static std::string c_seen_ch, c_seen_sid;
            static int32_t c_seen_prio = 0;
            static bool c_seen_mute = false, c_cleared = false;
            bsx_lua_conflicts_service_v1 csvc{
                sizeof(bsx_lua_conflicts_service_v1), BSX_LUA_CONFLICTS_V1_VERSION, nullptr,
                [](void*, char* out, size_t cap) -> size_t {
                    const char* payload = "{\"channels\":[{\"channel\":\"on_move_speed\",\"effective_value\":1.5,\"winner\":\"mod_b\",\"conflict\":true,\"entries\":[{\"script_id\":\"mod_a\",\"priority\":0,\"effective_priority\":0,\"muted\":false,\"enabled\":true,\"mult\":1.25,\"add\":0,\"has_override\":false},{\"script_id\":\"mod_b\",\"priority\":1,\"effective_priority\":1,\"muted\":false,\"enabled\":true,\"mult\":1.5,\"add\":0,\"has_override\":false}]}],\"overrides\":[]}";
                    const size_t len = std::strlen(payload);
                    if (out && cap) {
                        const size_t n = (std::min)(len, cap - 1);
                        if (n) std::memcpy(out, payload, n);
                        out[n] = 0;
                    }
                    return len + 1;
                },
                [](void*, const char* ch, const char* sid, uint8_t hp, int32_t prio, uint8_t hm, uint8_t muted, char* err, size_t cap) -> int32_t {
                    c_seen_ch = ch ? ch : "";
                    c_seen_sid = sid ? sid : "";
                    if (hp) c_seen_prio = prio;
                    if (hm) c_seen_mute = muted != 0;
                    if (err && cap) err[0] = 0;
                    return BSX_OK;
                },
                [](void*, char* err, size_t cap) -> int32_t {
                    c_cleared = true;
                    if (err && cap) err[0] = 0;
                    return BSX_OK;
                }
            };
            static bsx_lua_conflicts_service_v1* p_csvc = &csvc;
            auto conf_api = api;
            conf_api.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
                if (std::strcmp(name, BSX_LUA_CONFLICTS_SERVICE_V1) == 0) return p_csvc;
                return nullptr;
            };
            App absent_app;
            absent_app.api = api;
            absent_app.model = snapshot(api, c, "0.7.8", "1.0.test");
            CHECK(!absent_app.model.conflicts_available && absent_app.model.conflict_channels.empty());

            App conf_app;
            conf_app.api = conf_api;
            conf_app.model = snapshot(conf_api, c, "0.7.8", "1.0.test");
            CHECK(conf_app.model.conflicts_available && conf_app.model.conflict_channels.size() == 1);
            CHECK(conf_app.model.conflict_channels[0].conflict && conf_app.model.conflict_channels[0].entries.size() == 2);
            conf_app.active_tab = 2;
            const WidgetsV1 conf_widgets{
                [](const char*) {}, [] {},
                [](const char* lbl) { return label_text(lbl) == "Conflicts & Load Order"; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return label_text(lbl) == "Mute" || label_text(lbl) == "+"; },
                [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            record_ui(conf_app);
            replay_ui(conf_app, conf_widgets);
            CHECK(!conf_app.pending_conflicts.empty());
            std::string cnotice;
            for (const auto& ca : conf_app.pending_conflicts) {
                CHECK(set_hook_override(conf_api, ca.channel, ca.script_id, ca.has_priority, ca.priority, ca.has_muted, ca.muted, cnotice));
            }
            CHECK(c_seen_ch == "on_move_speed" && c_seen_mute);
            CHECK(clear_hook_overrides(conf_api, cnotice) && c_cleared);
        }
        // UI/3 color picker, tab bar/items, auto-unwind, and Draw/2 font_scale.
        {
            static int bar_begins = 0, bar_ends = 0, tab_begins = 0, tab_ends = 0;
            static std::vector<std::string> drawn_texts;
            static float seen_scale = 0.0f;
            bar_begins = bar_ends = tab_begins = tab_ends = 0;
            drawn_texts.clear();
            seen_scale = 0.0f;

            App ui3_app;
            ui3_app.active_tab = 1;
            ui3_app.open = true;
            auto p_ptr = std::make_unique<bsx_lua_ui_panel_v6>();
            auto& p = *p_ptr;
            p.panel_id = 401;
            strcpy_s(p.owner, "kit");
            strcpy_s(p.title, "UI3 Panel");
            p.widget_count = 6;
            p.widgets[0].widget_id = 1; p.widgets[0].kind = BSX_LUA_UI_TAB_BAR; strcpy_s(p.widgets[0].label, "MainTabs");
            p.widgets[1].widget_id = 2; p.widgets[1].kind = BSX_LUA_UI_TAB_ITEM; strcpy_s(p.widgets[1].label, "TabA");
            p.widgets[2].widget_id = 3; p.widgets[2].kind = BSX_LUA_UI_COLOR_PICKER; strcpy_s(p.widgets[2].label, "Tint");
            p.widgets[2].color[0] = 0.25f; p.widgets[2].color[1] = 0.5f; p.widgets[2].color[2] = 0.75f; p.widgets[2].color[3] = 1.0f;
            p.widgets[3].widget_id = 4; p.widgets[3].kind = BSX_LUA_UI_END_TAB_ITEM;
            p.widgets[4].widget_id = 5; p.widgets[4].kind = BSX_LUA_UI_TAB_ITEM; strcpy_s(p.widgets[4].label, "TabB");
            p.widgets[5].widget_id = 6; p.widgets[5].kind = BSX_LUA_UI_TEXT; strcpy_s(p.widgets[5].label, "HiddenB");
            // Deliberately omit END_TAB_ITEM & END_TAB_BAR to verify auto-unwind.
            ui3_app.model.script_panels.push_back(p);

            static bool mutate_color = true;
            mutate_color = true;
            const WidgetsV1 ui3_widgets{
                [](const char* t) { if (t) drawn_texts.emplace_back(t); },
                [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; }, [](const char*) { return false; },
                [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {},
                nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                [](const char*, float col[4]) {
                    if (!mutate_color) return false;
                    col[0] = 0.9f; col[1] = 0.1f; col[2] = 0.2f; col[3] = 0.8f;
                    mutate_color = false;
                    return true;
                },
                [](const char*) { ++bar_begins; return true; },
                [] { ++bar_ends; },
                [](const char* lbl) { ++tab_begins; return label_text(lbl) == "TabA" && label_id(lbl) == "##tab_401_2"; },
                [] { ++tab_ends; }
            };
            record_ui(ui3_app);
            replay_ui(ui3_app, ui3_widgets);
            CHECK(bar_begins == 1 && bar_ends == 1 && tab_begins == 2 && tab_ends == 1);
            CHECK(ui3_app.pending_ui.size() == 1 && ui3_app.pending_ui[0].kind == BSX_LUA_UI_COLOR_PICKER);
            CHECK(ui3_app.pending_ui[0].color[0] > 0.89f && ui3_app.pending_ui[0].color[3] < 0.85f);
            CHECK(std::find(drawn_texts.begin(), drawn_texts.end(), "HiddenB") == drawn_texts.end());

            bsx_lua_draw_primitive_v4 dp{};
            dp.kind = BSX_LUA_DRAW_TEXT; dp.x1 = 10.0f; dp.y1 = 20.0f; dp.color = 0xFFFFFFFFu;
            dp.font_scale = 2.25f; strcpy_s(dp.text, "Scaled");
            ui3_app.model.draws.push_back(dp);
            const ForegroundDrawApi fg2{
                nullptr, nullptr, nullptr, nullptr,
                [](float, float, uint32_t, float sc, const char* txt) {
                    if (txt && std::strcmp(txt, "Scaled") == 0) seen_scale = sc;
                }
            };
            draw_script_primitives(ui3_app, fg2);
            CHECK(seen_scale > 2.24f && seen_scale < 2.26f);
        }
        {
            // Wave 19: Master-Detail Mods view + auto sub-tabs + Status sub-tabs + UI/4 + Draw/3 + Textures/1.
            static std::vector<std::string> selectables_seen, tabs_seen, table_cols_seen, tooltips_seen, colored_seen;
            selectables_seen.clear(); tabs_seen.clear(); table_cols_seen.clear(); tooltips_seen.clear(); colored_seen.clear();
            static std::string select_click_target;
            select_click_target.clear();

            App w19_app;
            w19_app.structured_ui = true;
            w19_app.open = true;
            w19_app.active_tab = 1;
            w19_app.model.console_available = true;
            w19_app.model.script_rows = {
                {"kit", "Kit Mod", "on", true, false},
                {"env", "Env Tuner", "on [paused]", true, true}
            };
            w19_app.model.script_panels.resize(3);
            auto& kp1 = w19_app.model.script_panels[0]; kp1.panel_id = 10; strcpy_s(kp1.owner, "kit"); strcpy_s(kp1.title, "General");
            kp1.widget_count = 11;
            kp1.widgets[0].widget_id = 1; kp1.widgets[0].kind = BSX_LUA_UI_TREE_NODE; kp1.widgets[0].bool_value = 1; strcpy_s(kp1.widgets[0].label, "StatsTree");
            kp1.widgets[1].widget_id = 2; kp1.widgets[1].kind = BSX_LUA_UI_DRAG_FLOAT; kp1.widgets[1].float_value = 1.5f; kp1.widgets[1].max_value = 10.0f; kp1.widgets[1].color[0] = 0.25f; strcpy_s(kp1.widgets[1].label, "PowerDrag");
            kp1.widgets[2].widget_id = 3; kp1.widgets[2].kind = BSX_LUA_UI_TOOLTIP; strcpy_s(kp1.widgets[2].label, "Adjusts power");
            kp1.widgets[3].widget_id = 4; kp1.widgets[3].kind = BSX_LUA_UI_MULTILINE; kp1.widgets[3].float_value = 64.0f; strcpy_s(kp1.widgets[3].label, "Notes"); strcpy_s(kp1.widgets[3].text_value, "line1\nline2");
            kp1.widgets[4].widget_id = 5; kp1.widgets[4].kind = BSX_LUA_UI_BEGIN_TABLE; kp1.widgets[4].int_value = 2; strcpy_s(kp1.widgets[4].label, "StatsTbl"); std::memcpy(kp1.widgets[4].items_nul, "ColA\0ColB\0", 11);
            kp1.widgets[5].widget_id = 6; kp1.widgets[5].kind = BSX_LUA_UI_TABLE_ROW;
            kp1.widgets[6].widget_id = 7; kp1.widgets[6].kind = BSX_LUA_UI_TABLE_CELL; strcpy_s(kp1.widgets[6].label, "Cell1");
            kp1.widgets[7].widget_id = 8; kp1.widgets[7].kind = BSX_LUA_UI_TABLE_CELL; strcpy_s(kp1.widgets[7].label, "Cell2");
            kp1.widgets[8].widget_id = 9; kp1.widgets[8].kind = BSX_LUA_UI_END_TABLE;
            kp1.widgets[9].widget_id = 10; kp1.widgets[9].kind = BSX_LUA_UI_COLORED_TEXT; kp1.widgets[9].color[0] = 1.0f; kp1.widgets[9].color[3] = 1.0f; strcpy_s(kp1.widgets[9].label, "AlertTxt");
            kp1.widgets[10].widget_id = 11; kp1.widgets[10].kind = BSX_LUA_UI_END_TREE_NODE;

            auto& kp2 = w19_app.model.script_panels[1]; kp2.panel_id = 11; strcpy_s(kp2.owner, "kit"); strcpy_s(kp2.title, "Combat");
            auto& ep1 = w19_app.model.script_panels[2]; ep1.panel_id = 12; strcpy_s(ep1.owner, "env"); strcpy_s(ep1.title, "Sky");

            WidgetsV1 full_ui{
                [](const char* t) { if (t) table_cols_seen.emplace_back(t); }, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; }, [](const char*) { return false; },
                [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            full_ui.begin_child = [](const char*, float, float, bool) { return true; };
            full_ui.end_child = [] {};
            full_ui.selectable = [](const char* lbl, bool) {
                selectables_seen.emplace_back(lbl ? lbl : "");
                return lbl && !select_click_target.empty() && std::string(lbl).find(select_click_target) != std::string::npos;
            };
            full_ui.set_next_item_width = [](float) {};
            full_ui.is_item_hovered = [] { return true; };
            full_ui.begin_tooltip = [] { return true; };
            full_ui.end_tooltip = [] { tooltips_seen.emplace_back("ok"); };
            full_ui.tree_node = [](const char*, bool) { return true; };
            full_ui.tree_pop = [] {};
            full_ui.drag_float = [](const char*, float* v, float, float, float) { *v = 3.25f; return true; };
            full_ui.multiline = [](const char*, char* buf, size_t cap, float) { strcpy_s(buf, cap, "updated\ntext"); return true; };
            full_ui.begin_table = [](const char*, int) { return true; };
            full_ui.end_table = [] {};
            full_ui.table_next_row = [] {};
            full_ui.table_next_column = [] { return true; };
            full_ui.table_setup_column = [](const char* c) { if (c) table_cols_seen.emplace_back(c); };
            full_ui.table_headers_row = [] {};
            full_ui.colored_text = [](const char* t, const float*) { if (t) colored_seen.emplace_back(t); };
            full_ui.begin_tab_bar = [](const char*) { return true; };
            full_ui.end_tab_bar = [] {};
            full_ui.begin_tab_item = [](const char* l) { if (l) tabs_seen.emplace_back(l); return true; };
            full_ui.end_tab_item = [] {};

            contents(w19_app, full_ui);
            CHECK(selectables_seen.size() == 2);
            CHECK(tabs_seen.size() == 2 && tabs_seen[0].find("General") != std::string::npos && tabs_seen[1].find("Combat") != std::string::npos);
            CHECK(!tooltips_seen.empty());
            CHECK(std::find(colored_seen.begin(), colored_seen.end(), "AlertTxt") != colored_seen.end());
            CHECK(std::find(table_cols_seen.begin(), table_cols_seen.end(), "Cell1") != table_cols_seen.end());
            CHECK(w19_app.pending_ui.size() == 2);
            CHECK(w19_app.pending_ui[0].kind == BSX_LUA_UI_DRAG_FLOAT && w19_app.pending_ui[0].float_value > 3.2f);
            CHECK(w19_app.pending_ui[1].kind == BSX_LUA_UI_MULTILINE && w19_app.pending_ui[1].text_value == "updated\ntext");

            // Switching mod via selectable updates selected_mod_owner cleanly via record/replay too.
            select_click_target = "Env Tuner";
            w19_app.pending_ui.clear();
            record_ui(w19_app);
            replay_ui(w19_app, full_ui);
            CHECK(w19_app.selected_mod_owner == "env");

            // Draw/3 Triangle + Image and BSX.Lua.Textures/1 copy_texture.
            static bool saw_tri = false, saw_img = false;
            saw_tri = false; saw_img = false;
            bsx_lua_draw_primitive_v4 tri{}; tri.kind = BSX_LUA_DRAW_TRIANGLE; tri.x1 = 1; tri.y1 = 2; tri.x2 = 3; tri.y2 = 4; tri.x3 = 5; tri.y3 = 6; tri.filled = 1;
            bsx_lua_draw_primitive_v4 img{}; img.kind = BSX_LUA_DRAW_IMAGE; img.texture_id = 777; img.x1 = 10; img.y1 = 20; img.x2 = 74; img.y2 = 84; img.color = 0xFFFFFFFFu;
            w19_app.model.draws = {tri, img};
            const ForegroundDrawApi fg3{
                nullptr, nullptr, nullptr, nullptr, nullptr,
                [](float x1, float, float, float, float x3, float, uint32_t, bool f, float) { saw_tri = (x1 == 1 && x3 == 5 && f); },
                [](uint64_t tid, float, float, float x2, float, uint32_t) { saw_img = (tid == 777 && x2 == 74); }
            };
            draw_script_primitives(w19_app, fg3);
            CHECK(saw_tri && saw_img);

            static bsx_lua_textures_service_v1 tex_svc{sizeof(bsx_lua_textures_service_v1), BSX_LUA_TEXTURES_VERSION, nullptr,
                [](void*, uint64_t tid, uint32_t* ow, uint32_t* oh, uint8_t* dst, size_t cap, size_t* req) -> int {
                    if (tid != 777) return 0;
                    if (ow) *ow = 2; if (oh) *oh = 2; if (req) *req = 16;
                    if (!dst || cap < 16) return 0;
                    for (int i = 0; i < 16; ++i) dst[i] = static_cast<uint8_t>(i + 1);
                    return 1;
                }
            };
            bsx_interface tex_api = api;
            tex_api.get_service = [](const char* n) -> void* {
                return std::strcmp(n, BSX_LUA_TEXTURES_SERVICE) == 0 ? &tex_svc : nullptr;
            };
            uint32_t tw = 0, th = 0; std::vector<uint8_t> pix;
            CHECK(copy_texture(tex_api, 777, tw, th, pix) && tw == 2 && th == 2 && pix.size() == 16 && pix[15] == 16);
        }
        {
            // UI/5: snapshot & copy_listbox_items, search + category filtering, ReShade record/replay round-trip,
            // set_width, leaked push_color auto-unwind, live input_text, and balanced panel theme push/pop.
            static std::vector<std::string> drawn_labels;
            static std::vector<std::string> select_clicks;
            static std::vector<float> seen_widths;
            static std::vector<std::pair<std::string, std::string>> seen_combos;
            static int style_balance = 0;
            static int seen_width = 0;
            drawn_labels.clear();
            select_clicks.clear();
            seen_widths.clear();
            seen_combos.clear();
            style_balance = 0;
            seen_width = 0;

            static const char kListPayload[] = "Weapon\x1F" "42: Iron Sword\0Consumable\x1F" "100: Health Potion\0Weapon\x1F" "43: Steel Sword\0\0";
            static bsx_lua_ui_service_v5 svc5{
                sizeof(svc5), BSX_LUA_UI_V5_VERSION, nullptr,
                [](void*, bsx_lua_ui_panel_v5* out, size_t cap) -> size_t {
                    if (out && cap >= 1) {
                        std::memset(&out[0], 0, sizeof(out[0]));
                        auto& p = out[0];
                        p.panel_id = 505;
                        strcpy_s(p.owner, "kit");
                        strcpy_s(p.title, "Catalog UI5");
                        p.theme_mask = BSX_LUA_UI_THEME_ACCENT | BSX_LUA_UI_THEME_HEADER | BSX_LUA_UI_THEME_BORDER;
                        p.theme_accent[0] = 0.8f; p.theme_accent[1] = 0.2f; p.theme_accent[2] = 0.25f; p.theme_accent[3] = 1.0f;
                        p.widget_count = 6;
                        p.widgets[0].widget_id = 1; p.widgets[0].kind = BSX_LUA_UI_SET_WIDTH; p.widgets[0].float_value = 140.0f;
                        p.widgets[1].widget_id = 2; p.widgets[1].kind = BSX_LUA_UI_INPUT_TEXT; p.widgets[1].bool_value = 1; strcpy_s(p.widgets[1].label, "LiveBox"); strcpy_s(p.widgets[1].text_value, "a");
                        p.widgets[2].widget_id = 3; p.widgets[2].kind = BSX_LUA_UI_LISTBOX; p.widgets[2].bool_value = 1; p.widgets[2].float_value = 220.0f; p.widgets[2].list_version = 1; p.widgets[2].list_count = 3; p.widgets[2].int_value = 0; strcpy_s(p.widgets[2].label, "Item Catalog");
                        // Deliberately push 2 colors and pop 1 to assert auto-unwind balances style_balance == 0.
                        p.widgets[3].widget_id = 4; p.widgets[3].kind = BSX_LUA_UI_PUSH_STYLE_COLOR; p.widgets[3].int_value = BSX_LUA_UI_COLOR_BUTTON; p.widgets[3].color[0] = 0.9f; p.widgets[3].color[3] = 1.0f;
                        p.widgets[4].widget_id = 5; p.widgets[4].kind = BSX_LUA_UI_PUSH_STYLE_COLOR; p.widgets[4].int_value = BSX_LUA_UI_COLOR_BUTTON_HOVERED; p.widgets[4].color[0] = 1.0f; p.widgets[4].color[3] = 1.0f;
                        p.widgets[5].widget_id = 6; p.widgets[5].kind = BSX_LUA_UI_POP_STYLE_COLOR; p.widgets[5].int_value = 1;
                    }
                    return 1;
                },
                [](void*, uint64_t, uint64_t, uint32_t, uint8_t, float, int32_t, const char*, const float*) -> int { return 1; },
                [](void*, uint64_t pid, uint64_t wid, uint32_t* out_ver, char* out, size_t cap, size_t* out_bytes) -> int {
                    if (pid != 505 || wid != 3) return 0;
                    if (out_ver) *out_ver = 1;
                    const size_t total = sizeof(kListPayload) - 1;
                    if (out_bytes) *out_bytes = total;
                    if (!out || cap == 0) return 1;
                    if (cap < total) return 0;
                    std::memcpy(out, kListPayload, total);
                    return 1;
                }
            };
            bsx_interface u5_api = api;
            u5_api.get_service = [](const char* n) -> void* {
                if (std::strcmp(n, "BSX.Status/1") == 0) return &statuses;
                if (std::strcmp(n, BSX_LUA_UI_SERVICE_V5) == 0) return &svc5;
                return nullptr;
            };
            App u5_app;
            u5_app.api = u5_api;
            u5_app.structured_ui = true;
            u5_app.open = true;
            u5_app.active_tab = 1;
            u5_app.config.show_dev_tabs = true; // Include the advanced search width in this fixture.
            u5_app.model = snapshot(u5_api, c, "0.7.8", "1.0.test");
            u5_app.model.script_rows = {{"kit", "Kit", "on", true, false}};
            CHECK(u5_app.model.script_panels.size() == 1 && u5_app.model.script_panels[0].theme_mask != 0);

            std::vector<ListBoxItem> lb_items;
            std::vector<std::string> lb_cats;
            uint32_t lb_ver = 0;
            CHECK(copy_listbox_items(u5_api, 505, 3, lb_ver, lb_items, lb_cats));
            CHECK(lb_ver == 1 && lb_items.size() == 3 && lb_cats.size() == 2);
            CHECK(lb_cats[0] == "Consumable" && lb_cats[1] == "Weapon");
            u5_app.listbox_cache[{505, 3}] = ListBoxCache{lb_ver, lb_items, lb_cats};

            // Filter by "steel" in Search##lbf_3 -> should narrow Items Catalog to 1 matching item ("43: Steel Sword").
            std::snprintf(u5_app.listbox_filters[{505, 3}].data(), u5_app.listbox_filters[{505, 3}].size(), "%s", "steel");

            WidgetsV1 u5_widgets{
                [](const char* t) { if (t) drawn_labels.emplace_back(t); },
                [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; }, [](const char*) { return false; },
                [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            u5_widgets.begin_child = [](const char*, float, float, bool) { return true; };
            u5_widgets.end_child = [] {};
            u5_widgets.selectable = [](const char* lbl, bool) {
                if (lbl) drawn_labels.emplace_back(lbl);
                if (lbl && std::string(lbl).find("43: Steel Sword") != std::string::npos) {
                    select_clicks.emplace_back(lbl);
                    return true;
                }
                return false;
            };
            u5_widgets.set_next_item_width = [](float w) {
                seen_widths.push_back(w);
                if (w > 139.0f && w < 141.0f) seen_width = 140;
            };
            u5_widgets.push_style_color = [](int, const float*) { ++style_balance; };
            u5_widgets.pop_style_color = [](int cnt) { style_balance -= cnt; };
            u5_widgets.input_text = [](const char*, char*, size_t) { return false; };
            u5_widgets.input_text_live = [](const char* lbl, char* buf, size_t cap) {
                if (lbl && std::strcmp(lbl, "LiveBox") == 0) {
                    strcpy_s(buf, cap, "sword");
                    return true;
                }
                return false;
            };
            u5_widgets.begin_combo = [](const char* lbl, const char* preview) {
                seen_combos.emplace_back(lbl ? lbl : "", preview ? preview : "");
                return false;
            };
            u5_widgets.end_combo = [] {};

            record_ui(u5_app);
            replay_ui(u5_app, u5_widgets);
            CHECK(style_balance == 0);
            CHECK(seen_width == 140);
            CHECK(seen_widths.size() == 2 && seen_widths[0] > 239.0f && seen_widths[0] < 241.0f &&
                  seen_widths[1] > 139.0f && seen_widths[1] < 141.0f);
            CHECK(std::none_of(seen_widths.begin(), seen_widths.end(), [](float w) { return w < 0.0f; }));
            CHECK(seen_combos.size() == 1 && seen_combos[0].first == "Category##lbc_3" &&
                  seen_combos[0].second == "All Categories");
            CHECK(select_clicks.size() == 1);
            CHECK(std::find(drawn_labels.begin(), drawn_labels.end(), "Item Catalog (1/3)") != drawn_labels.end());
            CHECK(u5_app.pending_ui.size() == 2);
            CHECK(u5_app.pending_ui[0].kind == BSX_LUA_UI_INPUT_TEXT && u5_app.pending_ui[0].text_value == "sword");
            CHECK(u5_app.pending_ui[1].kind == BSX_LUA_UI_LISTBOX && u5_app.pending_ui[1].int_value == 2);

            // Light snapshot (full = false, used while overlay is closed): keeps HUD panels without querying console/plugins.
            const auto light_m = snapshot(u5_api, c, "0.7.8", "1.0.test", false);
            CHECK(light_m.script_panels.size() == 1);
            CHECK(light_m.plugins.empty() && light_m.scripts.empty() && light_m.log.empty());
        }
        {
            // Mods sidebar: All On/All Off, per-mod tickbox toggle, truncated long label, full-name hover tooltip.
            App sb;
            sb.active_tab = 1;
            sb.structured_ui = true;
            sb.model.console_available = true;
            sb.model.script_rows = {
                {"long_mod", "Spellcraft, Weapon VFX & Sound Studio Ultra Deluxe Extended Edition", "on (read-only)", true, false},
                {"paused_mod", "Paused Helper", "on [paused]", true, true},
                {"broken_mod", "Broken Mod", "off: failed", false, false},
            };
            static std::vector<std::string> sb_selectables, sb_tooltips;
            static std::vector<bool> sb_chk_states;
            static int sb_chk_idx = 0;
            static bool toggle_all_off = true, toggle_chks = false;
            static const char* mode_click = nullptr;
            sb_selectables.clear(); sb_tooltips.clear(); sb_chk_states.clear();
            sb_chk_idx = 0; toggle_all_off = true; toggle_chks = false;
            WidgetsV1 sb_widgets{
                [](const char* t) { if (t) sb_tooltips.emplace_back(t); },
                [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; },
                [](const char* lbl) {
                    if (mode_click) return lbl && label_text(lbl) == mode_click;
                    return toggle_all_off && lbl && label_text(lbl) == "All Off";
                },
                [](const char* lbl, bool* v) {
                    if (lbl && std::strcmp(lbl, "##mod_en") == 0 && v) {
                        sb_chk_states.push_back(*v);
                        if (toggle_chks) { *v = !*v; ++sb_chk_idx; return true; }
                    }
                    return false;
                },
                [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            sb_widgets.same_line = [] {};
            sb_widgets.begin_child = [](const char*, float, float, bool) { return true; };
            sb_widgets.end_child = [] {};
            sb_widgets.selectable = [](const char* lbl, bool) {
                if (lbl) sb_selectables.emplace_back(lbl);
                return false;
            };
            sb_widgets.is_item_hovered = [] { return true; };
            sb_widgets.begin_tooltip = [] { return true; };
            sb_widgets.end_tooltip = [] {};
            sb_widgets.push_style_color = [](int, const float*) {};
            sb_widgets.pop_style_color = [](int) {};

            record_ui(sb);
            replay_ui(sb, sb_widgets);
            CHECK(sb.pending_commands.empty() && sb_chk_states.empty());
            CHECK(!sb_selectables.empty());
            mode_click = "Advanced";
            record_ui(sb);
            replay_ui(sb, sb_widgets);
            CHECK(sb.config.show_dev_tabs && sb.pending_show_dev_tabs_save.load());
            mode_click = "Player";
            record_ui(sb);
            replay_ui(sb, sb_widgets);
            CHECK(!sb.config.show_dev_tabs && sb.active_tab == 1);
            mode_click = nullptr;
            sb_chk_states.clear();
            sb_selectables.clear();
            sb.config.show_dev_tabs = true;
            record_ui(sb);
            replay_ui(sb, sb_widgets);
            CHECK(sb.pending_commands.size() == 1 && sb.pending_commands[0] == ":pause-all");
            CHECK(sb_chk_states.size() == 3 && sb_chk_states[0] && !sb_chk_states[1] && !sb_chk_states[2]);
            CHECK(!sb_selectables.empty() && sb_selectables[0].find("...") != std::string::npos &&
                  sb_selectables[0].size() <= 55);
            const bool has_full_tip = std::any_of(sb_tooltips.begin(), sb_tooltips.end(), [](const std::string& t) {
                return t.find("Spellcraft, Weapon VFX & Sound Studio Ultra Deluxe Extended Edition") != std::string::npos;
            });
            CHECK(has_full_tip);

            sb.pending_commands.clear();
            toggle_all_off = false; toggle_chks = true;
            replay_ui(sb, sb_widgets);
            CHECK(sb.pending_commands.size() == 3);
            CHECK(sb.pending_commands[0] == ":pause long_mod");
            CHECK(sb.pending_commands[1] == ":resume paused_mod");
            CHECK(sb.pending_commands[2] == ":reload broken_mod");

            static bsx_status_service_v1 lua_status{sizeof(lua_status), 1, []() -> uint32_t { return 4; },
                [](uint32_t i, bsx_status_row_v1* row) -> bsx_result {
                    if (i >= 4) return BSX_E_NOT_FOUND;
                    *row = {};
                    strcpy_s(row->file, i == 0 ? "scripts/cam" : i == 1 ? "scripts/pause" :
                                        i == 2 ? "scripts/failed" : "scripts/<console>");
                    strcpy_s(row->name, i == 0 ? "Camera: Studio" : i == 1 ? "Studio: off: pending" : "Camera: on");
                    row->state = i == 2 ? BSX_PLUGIN_DISABLED : BSX_PLUGIN_LOADED;
                    strcpy_s(row->status, i == 0 ? "errors=1; last error: [paused]; on" :
                                          i == 1 ? "errors=0; on [paused] (read-only)" : "errors=1; off: invalid: on");
                    return BSX_OK;
                }};
            auto sidebar_api = api;
            sidebar_api.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, "BSX.Status/1") == 0) return &lua_status;
                if (std::strcmp(name, "BSX.Lua.Console/1") == 0) return &console;
                return nullptr;
            };
            sb.model = snapshot(sidebar_api, c, "test", "test");
            CHECK(sb.model.script_rows.size() == 3);
            CHECK(sb.model.script_rows[0].name == "Camera: Studio");
            CHECK(sb.model.script_rows[1].name == "Studio: off: pending");
            CHECK(sb.model.script_rows[1].state == "on [paused] (read-only); errors=0");
            CHECK(sb.model.script_rows[2].name == "Camera: on");
            sb.pending_commands.clear();
            record_ui(sb);
            replay_ui(sb, sb_widgets);
            CHECK(sb.pending_commands.size() == 3 && sb.pending_commands[0] == ":pause cam");
            CHECK(sb.pending_commands[1] == ":resume pause" && sb.pending_commands[2] == ":reload failed");

            // A stale snapshot must never overwrite a setting that the user
            // left alone. Saving without edits still requests a reload.
            sb.pending_commands.clear();
            toggle_chks = false;
            sb.selected_mod_owner = sb.settings_folder = "cam";
            sb.model.settings_available = true;
            sb.settings_rows = {{"UI", "Title", "original"}, {"UI", "Flag", "0"}};
            strcpy_s(sb.settings_inputs["UI\nTitle"].data(), 192, "original");
            strcpy_s(sb.settings_inputs["UI\nFlag"].data(), 192, "1");
            sb_widgets.button = [](const char* lbl) { return label_id(lbl) == "##settings_save"; };
            record_ui(sb);
            replay_ui(sb, sb_widgets);
            CHECK(sb.pending_settings.size() == 1 && sb.pending_settings_reload);
            CHECK(sb.pending_settings[0].key == "Flag" && sb.pending_settings[0].value == "1");
            sb.pending_settings.clear();
            sb.pending_settings_reload = false;
            sb.settings_rows[1].value = "1";
            record_ui(sb);
            replay_ui(sb, sb_widgets);
            CHECK(sb.pending_settings.empty() && sb.pending_commands.size() == 1 && sb.pending_commands[0] == ":reload cam");
        }
        {
            // Regression: unclosed sibling Section widgets inside a TabItem must unwind on
            // EndTabItem (and sibling Section must close the prior Section) in both direct
            // contents() and record_ui()/replay_ui() paths.
            App tab_app;
            tab_app.active_tab = 1;
            tab_app.structured_ui = true;
            tab_app.selected_mod_owner = "tab_mod";
            tab_app.model.script_rows = {{"tab_mod", "Tab Mod", "on", true, false}};
            bsx_lua_ui_panel_v6 p{};
            p.panel_id = 501;
            strcpy_s(p.owner, "tab_mod");
            strcpy_s(p.title, "Blood & Arena");
            uint32_t wi = 0;
            auto add_w = [&](uint32_t kind, const char* lbl, uint8_t bval = 1u) {
                auto& w = p.widgets[wi];
                w.widget_id = 1000u + wi;
                w.kind = kind;
                w.bool_value = bval;
                if (lbl) strcpy_s(w.label, lbl);
                ++wi;
            };
            add_w(BSX_LUA_UI_TAB_BAR, "BloodArenaTabs");
            add_w(BSX_LUA_UI_TAB_ITEM, "Blood & Gore");
            add_w(BSX_LUA_UI_SECTION, "Presets", 0);
            add_w(BSX_LUA_UI_TEXT, "HiddenInPresets");
            add_w(BSX_LUA_UI_SECTION, "Body Blood", 1);
            add_w(BSX_LUA_UI_TEXT, "VisibleInBodyBlood");
            add_w(BSX_LUA_UI_END_TAB_ITEM, "");
            add_w(BSX_LUA_UI_TAB_ITEM, "Test Arena & Spawner");
            add_w(BSX_LUA_UI_SECTION, "Actor Spawner", 1);
            add_w(BSX_LUA_UI_BUTTON, "Spawn Selected");
            add_w(BSX_LUA_UI_END_TAB_ITEM, "");
            add_w(BSX_LUA_UI_END_TAB_BAR, "");
            p.widget_count = wi;
            tab_app.model.script_panels = {p};

            static std::vector<std::string> seen_tabs, seen_texts, seen_buttons;
            static int tab_balance = 0, bar_balance = 0;
            auto run_check = [&](bool via_replay) {
                seen_tabs.clear(); seen_texts.clear(); seen_buttons.clear();
                tab_balance = 0; bar_balance = 0;
                WidgetsV1 ui{
                    [](const char* t) { if (t) seen_texts.emplace_back(t); },
                    [] {}, [](const char*) { return true; },
                    [](char*, size_t) { return false; },
                    [](const char* b) { if (b) seen_buttons.emplace_back(b); return false; },
                    [](const char*, bool*) { return false; },
                    [](const char*, float*, float, float) { return false; },
                    [](int) {}, [] {}
                };
                ui.begin_child = [](const char*, float, float, bool) { return true; };
                ui.end_child = [] {};
                ui.selectable = [](const char*, bool) { return false; };
                ui.collapsing_header = [](const char* lbl, bool def_open) {
                    return (lbl && label_text(lbl) == "Presets") ? false : def_open;
                };
                ui.begin_tab_bar = [](const char*) { ++bar_balance; return true; };
                ui.end_tab_bar = [] { --bar_balance; };
                ui.begin_tab_item = [](const char* lbl) {
                    if (lbl) seen_tabs.emplace_back(lbl);
                    ++tab_balance;
                    return true;
                };
                ui.end_tab_item = [] { --tab_balance; };
                if (via_replay) {
                    record_ui(tab_app);
                    replay_ui(tab_app, ui);
                } else {
                    contents(tab_app, ui);
                }
                CHECK(bar_balance == 0 && tab_balance == 0);
                CHECK(seen_tabs.size() == 2);
                CHECK(seen_tabs[0] == "Blood & Gore##tab_501_1001" && seen_tabs[1] == "Test Arena & Spawner##tab_501_1007");
                CHECK(std::find(seen_texts.begin(), seen_texts.end(), "HiddenInPresets") == seen_texts.end());
                CHECK(std::find(seen_texts.begin(), seen_texts.end(), "VisibleInBodyBlood") != seen_texts.end());
                CHECK(std::find(seen_buttons.begin(), seen_buttons.end(), "Spawn Selected") != seen_buttons.end());
            };
            run_check(false);
            run_check(true);
        }
        // i18n: all 15 languages, invariant ImGui ## IDs & expand keys, BSX.Locale/1 + Control/1,
        // [Overlay] Language compat, HUD position stability across live title translation,
        // BSX.Lua.UI/5 overflow text/items, and Arabic contextual shaper + visual RTL BiDi.
        {
            // 1. All 15 locales render every tab/subtab with identical invariant ## IDs.
            std::set<std::string> baseline_ids;
            for (size_t li = 0; li < i18n_data::kLocaleCount; ++li) {
                CHECK(locale_index_from_code(locale_code(li)) == li);
                CHECK(is_valid_locale_code(locale_code(li)));
                CHECK(locale_is_rtl(li) == (std::string_view(locale_code(li)) == "ARA"));
                std::set<std::string> seen_ids;
                static std::set<std::string>* active_id_set = nullptr;
                active_id_set = &seen_ids;
                WidgetsV1 w{
                    [](const char*) {}, [] {},
                    [](const char* lbl) {
                        const auto id = label_id(lbl);
                        if (!id.empty() && active_id_set) active_id_set->emplace(id);
                        return true;
                    },
                    [](char*, size_t) { return false; },
                    [](const char* lbl) {
                        const auto id = label_id(lbl);
                        if (!id.empty() && active_id_set) active_id_set->emplace(id);
                        return false;
                    },
                    [](const char*, bool*) { return false; },
                    [](const char*, float*, float, float) { return false; },
                    [](int) {}, [] {}
                };
                w.same_line = [] {};
                w.begin_child = [](const char* id, float, float, bool) {
                    if (id && active_id_set) active_id_set->emplace(id);
                    return true;
                };
                w.end_child = [] {};
                w.selectable = [](const char* lbl, bool) {
                    const auto id = label_id(lbl);
                    if (!id.empty() && active_id_set) active_id_set->emplace(id);
                    return false;
                };
                w.begin_combo = [](const char* lbl, const char*) {
                    const auto id = label_id(lbl);
                    if (!id.empty() && active_id_set) active_id_set->emplace(id);
                    return true;
                };
                w.end_combo = [] {};
                w.input_text = [](const char* lbl, char*, size_t) {
                    const auto id = label_id(lbl);
                    if (!id.empty() && active_id_set) active_id_set->emplace(id);
                    return false;
                };
                w.set_next_item_width = [](float) {};
                w.colored_text = [](const char*, const float*) {};
                w.push_style_color = [](int, const float*) {};
                w.pop_style_color = [](int) {};

                for (bool structured_mode : {false, true}) {
                    App la;
                    la.structured_ui = structured_mode;
                    la.model.console_available = true;
                    la.locale.active_index = li;
                    la.locale.display_index = li;
                    la.locale.active_code = locale_code(li);
                    la.locale.active_native = locale_native_name(li);
                    for (int tab = 0; tab <= 5; ++tab) {
                        la.active_tab = tab;
                        la.config.show_dev_tabs = false;
                        if (tab == 2 && structured_mode) {
                            for (int st = 0; st <= 5; ++st) {
                                la.selected_tools_subtab = st;
                                record_ui(la);
                                replay_ui(la, w);
                            }
                        } else {
                            record_ui(la);
                            replay_ui(la, w);
                        }
                    }
                    if (!structured_mode) {
                        CHECK(la.expanded.count("hdr_plugins") == 1);
                        CHECK(la.expanded.count("hdr_scripts") == 1);
                        CHECK(la.expanded.count("hdr_conflicts") == 1);
                        CHECK(la.expanded.count("hdr_console") == 1);
                        CHECK(la.expanded.count("hdr_log") == 1);
                    }
                }
                CHECK(seen_ids.count("##overlay_language") == 1);
                CHECK(seen_ids.count("##overlay_backend") == 1);
                CHECK(seen_ids.count("##overlay_theme") == 1);
                CHECK(seen_ids.count("##overlay_ui_scale") == 1);
                CHECK(seen_ids.count("##reset_layout") == 1);
                CHECK(seen_ids.count("##top_lang") == 1);
                CHECK(seen_ids.count("##nav_mods") == 1);
                CHECK(seen_ids.count("##nav_settings") == 1);
                CHECK(seen_ids.count("##nav_tools") == 1);
                if (li == 0) baseline_ids = seen_ids;
                else CHECK(seen_ids == baseline_ids);
            }

            // 2. BSX.Locale/1 + BSX.Locale.Control/1 sync, compat bridge, @lang: / @open_lang, INI cleanup.
            struct MockLocale {
                uint64_t rev = 1;
                uint32_t source = BSX_LOCALE_SOURCE_GAME;
                std::string code = "GER";
                std::string game_code = "GER";
                std::string override_code = "auto";
                int refreshes = 0;
                uint8_t last_persist = 0;
            };
            static MockLocale ml;
            ml = {};
            bsx_locale_service_v1 lsvc{
                sizeof(lsvc), BSX_LOCALE_VERSION, &ml,
                [](void* ctx) -> uint64_t { return static_cast<MockLocale*>(ctx)->rev; },
                [](void* ctx, bsx_locale_snapshot_v1* out) -> bsx_result {
                    auto* m = static_cast<MockLocale*>(ctx);
                    if (!out || out->struct_size < sizeof(*out)) return BSX_E_ARGS;
                    out->api_version = BSX_LOCALE_VERSION;
                    out->revision = m->rev;
                    out->source = m->source;
                    const size_t idx = locale_index_from_code(m->code);
                    out->flags = locale_is_rtl(idx) ? BSX_LOCALE_FLAG_RTL : 0u;
                    strcpy_s(out->code, locale_code(idx));
                    strcpy_s(out->native_name, locale_native_name(idx));
                    strcpy_s(out->game_code, m->game_code.c_str());
                    strcpy_s(out->override_code, m->override_code.c_str());
                    return BSX_OK;
                },
                [](void* ctx) -> bsx_result { ++static_cast<MockLocale*>(ctx)->refreshes; return BSX_OK; },
                [](void*) -> uint32_t { return static_cast<uint32_t>(i18n_data::kLocaleCount); },
                [](void*, uint32_t idx, bsx_locale_info_v1* out) -> bsx_result {
                    if (!out || idx >= i18n_data::kLocaleCount) return BSX_E_ARGS;
                    out->flags = locale_is_rtl(idx) ? BSX_LOCALE_FLAG_RTL : 0u;
                    strcpy_s(out->code, locale_code(idx));
                    strcpy_s(out->native_name, locale_native_name(idx));
                    return BSX_OK;
                }
            };
            bsx_locale_control_service_v1 lctrl{
                sizeof(lctrl), BSX_LOCALE_CONTROL_VERSION, &ml,
                [](void* ctx, bsx_plugin*, const char* val, uint8_t persist, char* err, size_t cap) -> bsx_result {
                    auto* m = static_cast<MockLocale*>(ctx);
                    if (err && cap) err[0] = 0;
                    m->last_persist = persist;
                    if (!val || std::strcmp(val, "auto") == 0) {
                        m->override_code = "auto";
                        m->code = m->game_code;
                        m->source = BSX_LOCALE_SOURCE_GAME;
                    } else {
                        m->override_code = val;
                        m->code = val;
                        m->source = BSX_LOCALE_SOURCE_OVERRIDE;
                    }
                    ++m->rev;
                    return BSX_OK;
                }
            };
            static bsx_locale_service_v1* p_lsvc = &lsvc;
            static bsx_locale_control_service_v1* p_lctrl = &lctrl;
            bsx_interface lapi = api;
            lapi.get_service = [](const char* name) -> void* {
                if (std::strcmp(name, BSX_LOCALE_SERVICE_V1) == 0) return p_lsvc;
                if (std::strcmp(name, BSX_LOCALE_CONTROL_SERVICE_V1) == 0) return p_lctrl;
                return nullptr;
            };
            LocaleState ls;
            apply_startup_overlay_language_compat(lapi, "JPN", ls);
            CHECK(ls.active_code == "JPN" && ml.last_persist == 0 && ls.source == BSX_LOCALE_SOURCE_OVERRIDE);
            CHECK(sync_locale(lapi, ls, true) == false && ml.refreshes == 1);

            const auto lang_ini = std::filesystem::u8path(argv[1]) / "lang-compat.ini";
            std::filesystem::create_directories(lang_ini.parent_path());
            { std::ofstream out(lang_ini, std::ios::binary); out << "[Overlay]\nEnabled=1\nLanguage=JPN\n"; }
            std::string cfg_lang = "JPN";
            CHECK(apply_language_selection(lapi, lang_ini.u8string(), cfg_lang, "ARA", ls));
            CHECK(ls.active_code == "ARA" && ls.is_rtl && ml.last_persist == 1 && cfg_lang == "auto");
            {
                std::ifstream in(lang_ini, std::ios::binary);
                const std::string ini_txt((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                CHECK(ini_txt.find("Language=auto") != std::string::npos);
            }
            CHECK(apply_language_selection(lapi, lang_ini.u8string(), cfg_lang, "auto", ls));
            CHECK(ls.active_code == "GER" && ls.override_code == "auto" && ls.source == BSX_LOCALE_SOURCE_GAME);
            std::filesystem::remove(lang_ini);

            // UI @open_lang shortcut and @lang:KOR selection via record_ui/replay_ui.
            App lang_app;
            lang_app.structured_ui = true;
            lang_app.active_tab = 1;
            lang_app.locale = ls;
            WidgetsV1 lang_ui{
                [](const char*) {}, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; },
                [](const char* lbl) { return label_id(lbl) == "##top_lang"; },
                [](const char*, bool*) { return false; },
                [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            lang_ui.begin_child = [](const char*, float, float, bool) { return true; };
            lang_ui.end_child = [] {};
            lang_ui.selectable = [](const char* lbl, bool) { return label_id(lbl) == "##lang_opt_KOR"; };
            lang_ui.begin_combo = [](const char*, const char*) { return true; };
            lang_ui.end_combo = [] {};
            record_ui(lang_app);
            replay_ui(lang_app, lang_ui);
            CHECK(lang_app.active_tab == 5);
            lang_ui.button = [](const char*) { return false; };
            record_ui(lang_app);
            replay_ui(lang_app, lang_ui);
            CHECK(lang_app.locale.pending_override_code == "KOR");

            // 3. HUD dragged position stays pinned across live title translation.
            App hud_tr;
            bsx_lua_ui_panel_v6 hp{};
            hp.panel_id = 777;
            strcpy_s(hp.owner, "demo");
            strcpy_s(hp.title, "Combat HUD");
            hp.widget_count = 1;
            hp.widgets[0].kind = BSX_LUA_UI_HUD_CONFIG;
            hp.widgets[0].bool_value = 1;
            hp.widgets[0].float_value = 0.5f;
            hp.widgets[0].min_value = 20.0f;
            hp.widgets[0].max_value = 30.0f;
            hud_tr.model.script_panels = {hp};
            hud_tr.open = true;
            const WidgetsV1 noop_w{
                [](const char*) {}, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; }, [](const char*) { return false; },
                [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            draw_hud_panels(hud_tr, noop_w,
                [](const char*, float, float, float, float, float, bool, float* ox, float* oy) -> bool {
                    *ox = 310.0f; *oy = 145.0f; return true;
                }, [] {});
            strcpy_s(hud_tr.model.script_panels[0].title, "Kampf-HUD");
            static float seen_hx = 0.0f, seen_hy = 0.0f;
            draw_hud_panels(hud_tr, noop_w,
                [](const char*, float, float x, float y, float, float, bool, float* ox, float* oy) -> bool {
                    seen_hx = x; seen_hy = y; *ox = x; *oy = y; return true;
                }, [] {});
            CHECK(seen_hx == 310.0f && seen_hy == 145.0f);

            // 4. BSX.Lua.UI/5 overflow reader for TOOLTIP, COMBO, BEGIN_TABLE, TEXT, COLORED_TEXT.
            static const std::string kLongTip = std::string(140, 'A') + "\nSecond line of localized tooltip";
            static const std::string kLongText = std::string(150, 'B') + " tail";
            static const std::string kLongColored = std::string(150, 'C') + " tail";
            static const std::string kLongCombo = std::string(90, 'X') + '\0' + std::string(90, 'Y') + '\0' +
                std::string(90, 'Z') + '\0' + '\0';
            static const std::string kLongHeaders = std::string(95, 'H') + '\0' + std::string(95, 'I') + '\0' +
                std::string(95, 'J') + '\0' + '\0';
            static bsx_lua_ui_service_v5 ov_svc{
                sizeof(ov_svc), BSX_LUA_UI_V5_VERSION, nullptr,
                [](void*, bsx_lua_ui_panel_v5*, size_t) -> size_t { return 0; },
                [](void*, uint64_t, uint64_t, uint32_t, uint8_t, float, int32_t, const char*, const float*) -> int { return 1; },
                [](void*, uint64_t pid, uint64_t wid, uint32_t* ver, char* out, size_t cap, size_t* needed) -> int {
                    if (pid != 900) return 0;
                    std::string payload;
                    if (wid == 1) payload = kLongTip + '\0' + '\0';
                    else if (wid == 2) payload = kLongCombo;
                    else if (wid == 3) payload = kLongHeaders;
                    else if (wid == 4) payload = kLongText + '\0' + '\0';
                    else if (wid == 5) payload = kLongColored + '\0' + '\0';
                    else return 0;
                    if (ver) *ver = 7;
                    if (needed) *needed = payload.size();
                    if (!out || cap == 0) return 1;
                    if (cap < payload.size()) return 0;
                    std::memcpy(out, payload.data(), payload.size());
                    return 1;
                }
            };
            bsx_interface ov_api = api;
            ov_api.get_service = [](const char* n) -> void* {
                return std::strcmp(n, BSX_LUA_UI_SERVICE_V5) == 0 ? &ov_svc : nullptr;
            };
            App ov_app;
            ov_app.api = ov_api;
            ov_app.structured_ui = true;
            ov_app.active_tab = 1;
            ov_app.selected_mod_owner = "ov";
            ov_app.model.script_rows = {{"ov", "Overflow Mod", "on", true, false}};
            bsx_lua_ui_panel_v6 ovp{};
            ovp.panel_id = 900; strcpy_s(ovp.owner, "ov"); strcpy_s(ovp.title, "Ov");
            ovp.widget_count = 6;
            ovp.widgets[0].widget_id = 4; ovp.widgets[0].kind = BSX_LUA_UI_TEXT; ovp.widgets[0].list_count = 1; ovp.widgets[0].list_version = 7; strcpy_s(ovp.widgets[0].label, "short");
            ovp.widgets[1].widget_id = 1; ovp.widgets[1].kind = BSX_LUA_UI_TOOLTIP; ovp.widgets[1].list_count = 1; ovp.widgets[1].list_version = 7; strcpy_s(ovp.widgets[1].label, "short");
            ovp.widgets[2].widget_id = 5; ovp.widgets[2].kind = BSX_LUA_UI_COLORED_TEXT; ovp.widgets[2].list_count = 1; ovp.widgets[2].list_version = 7; strcpy_s(ovp.widgets[2].label, "short");
            ovp.widgets[3].widget_id = 2; ovp.widgets[3].kind = BSX_LUA_UI_COMBO; ovp.widgets[3].list_count = 3; ovp.widgets[3].list_version = 7; strcpy_s(ovp.widgets[3].label, "BigCombo");
            ovp.widgets[4].widget_id = 3; ovp.widgets[4].kind = BSX_LUA_UI_BEGIN_TABLE; ovp.widgets[4].int_value = 3; ovp.widgets[4].list_count = 3; ovp.widgets[4].list_version = 7; strcpy_s(ovp.widgets[4].label, "BigTbl");
            ovp.widgets[5].widget_id = 6; ovp.widgets[5].kind = BSX_LUA_UI_END_TABLE;
            ov_app.model.script_panels = {ovp};

            static std::vector<std::string> ov_texts, ov_colored, ov_cols;
            static std::string ov_combo_items;
            ov_texts.clear(); ov_colored.clear(); ov_cols.clear(); ov_combo_items.clear();
            WidgetsV1 ov_w = noop_w;
            ov_w.text = [](const char* t) { if (t) ov_texts.emplace_back(t); };
            ov_w.colored_text = [](const char* t, const float*) { if (t) ov_colored.emplace_back(t); };
            ov_w.combo = [](const char*, int*, const char* items) {
                if (items) {
                    size_t n = 0;
                    while (items[n] || items[n + 1]) ++n;
                    ov_combo_items.assign(items, n + 2);
                }
                return false;
            };
            ov_w.begin_child = [](const char*, float, float, bool) { return true; };
            ov_w.end_child = [] {};
            ov_w.selectable = [](const char*, bool) { return false; };
            ov_w.is_item_hovered = [] { return true; };
            ov_w.begin_tooltip = [] { return true; };
            ov_w.end_tooltip = [] {};
            ov_w.begin_table = [](const char*, int) { return true; };
            ov_w.end_table = [] {};
            ov_w.table_setup_column = [](const char* c) { if (c) ov_cols.emplace_back(c); };
            ov_w.table_headers_row = [] {};
            contents(ov_app, ov_w);
            CHECK(std::find(ov_texts.begin(), ov_texts.end(), kLongText) != ov_texts.end());
            CHECK(std::find(ov_texts.begin(), ov_texts.end(), kLongTip) != ov_texts.end());
            CHECK(std::find(ov_colored.begin(), ov_colored.end(), kLongColored) != ov_colored.end());
            CHECK(ov_combo_items == kLongCombo);
            CHECK(ov_cols.size() == 3 && ov_cols[0] == std::string(95, 'H') && ov_cols[2] == std::string(95, 'J'));

            // 5. Arabic contextual shaper + visual RTL BiDi unit tests.
            {
                const char* ascii = "Reload All##mods_reload_all";
                const auto fast = shape_imgui_label(ascii);
                CHECK(fast.owned.empty() && fast.c_str() == ascii);

                // Three Behs (U+0628 x3): initial (FE91), medial (FE92), final (FE90) -> visually reversed: FE90 FE92 FE91.
                const std::string three_beh = "\xD8\xA8\xD8\xA8\xD8\xA8";
                const auto shaped_beh = shape_imgui_text(three_beh.c_str());
                CHECK(std::string(shaped_beh.c_str()) == "\xEF\xBA\x90\xEF\xBA\x92\xEF\xBA\x91");

                // All 4 Lam-Alef ligatures (isolated and final after Beh) + tashkeel stripping.
                const std::string lam_alef_madda = "\xD9\x84\xD8\xA2";
                const std::string lam_alef_hamza_up = "\xD9\x84\xD8\xA3";
                const std::string lam_alef_hamza_dn = "\xD9\x84\xD8\xA5";
                const std::string lam_alef_plain = "\xD9\x84\xD9\x8E\xD8\xA7"; // Fatha between Lam & Alef stripped
                CHECK(std::string(shape_imgui_text(lam_alef_madda.c_str()).c_str()) == "\xEF\xBB\xB5");
                CHECK(std::string(shape_imgui_text(lam_alef_hamza_up.c_str()).c_str()) == "\xEF\xBB\xB7");
                CHECK(std::string(shape_imgui_text(lam_alef_hamza_dn.c_str()).c_str()) == "\xEF\xBB\xB9");
                CHECK(std::string(shape_imgui_text(lam_alef_plain.c_str()).c_str()) == "\xEF\xBB\xBB");
                const std::string beh_lam_alef = "\xD8\xA8\xD9\x84\xD8\xA7"; // Beh(ini FE91) + Lam-Alef(fin FEFC) -> visual FEFC FE91
                CHECK(std::string(shape_imgui_text(beh_lam_alef.c_str()).c_str()) == "\xEF\xBB\xBC\xEF\xBA\x91");

                // Mixed Arabic + LTR token + brackets + ImGui ### suffix preservation.
                const std::string ar_play = "\xD8\xAA\xD8\xB4\xD8\xBA\xD9\x8A\xD9\x84 (F10)###BSX status";
                const auto shaped_play = shape_imgui_label(ar_play.c_str());
                const std::string sp(shaped_play.c_str());
                CHECK(sp.find("(F10)") != std::string::npos);
                CHECK(sp.size() > 13 && sp.substr(sp.size() - 13) == "###BSX status");

                const std::string ar_svc = "BSX.Lua.Console/1 \xD8\xBA\xD9\x8A\xD8\xB1 \xD9\x85\xD8\xAA\xD8\xA7\xD8\xAD";
                const auto shaped_svc = shape_imgui_text(ar_svc.c_str());
                CHECK(std::string(shaped_svc.c_str()).rfind("BSX.Lua.Console/1 ", 0) == 0);

                // Double-NUL combo items shaping.
                const std::string nul_items = std::string("\xD9\x84\xD8\xA7") + '\0' + "OK" + '\0' + '\0';
                const auto shaped_nul = shape_imgui_items_nul(nul_items.data());
                CHECK(!shaped_nul.owned.empty());
                CHECK(std::string(shaped_nul.c_str()) == "\xEF\xBB\xBB");
                CHECK(std::string(shaped_nul.c_str() + 4) == "OK");

                // Wrapped lines follow the sentence: they are cut before the text is put in visual order.
                // Every character counts as one unit wide. Beh, Teh and Alef stand for three words.
                std::string wrapped;
                const auto wraps = [&](const char* text, float width, const char* expected) {
                    const auto units = [](const char* s) {
                        std::vector<uint32_t> cp;
                        bidi_detail::decode_utf8(s, cp);
                        return static_cast<float>(cp.size());
                    };
                    return wrap_arabic(text, width, units, wrapped) && wrapped == expected;
                };
                CHECK(wraps("\u0628 \u062A \u0627", 1, "\uFE8F\n\uFE95\n\uFE8D"));
                CHECK(wraps("\u0628 \u062A \u0627", 3, "\uFE95 \uFE8F\n\uFE8D"));
                CHECK(wraps("\u0628 \u062A \u0627", 5, shape_imgui_text("\u0628 \u062A \u0627").c_str()));
                CHECK(wraps("\u0628\n\n\u062A\n", 8, "\uFE8F\n\n\uFE95\n"));
                // A word wider than the line is cut and keeps its joined forms. Lam-Alef stays one character.
                CHECK(wraps("\u0628\u0628\u0628", 2, "\uFE92\uFE91\n\uFE90"));
                CHECK(wraps("\u0644\u064E\u0627 \u0628", 1, "\uFEFB\n\uFE8F"));
                CHECK(wraps("\u0628\u062A", .5f, "\uFE91\n\uFE96"));
                // Spaces after such a word start no line, neither at the end of the text nor before the next line.
                CHECK(wraps("\u0628\u0628\u0628 ", 2, "\uFE92\uFE91\n\uFE90"));
                CHECK(wraps("\u0628  ", .5f, "\uFE8F"));
                CHECK(wraps("\u0628 \n\u062A \n", .5f, "\uFE8F\n\uFE95\n"));
                CHECK(wraps("\u0628 \u062A", .5f, "\uFE8F\n\uFE95"));
                // File names and numbers stay readable. A line that starts with one keeps the paragraph's direction.
                CHECK(wraps("\u0628 settings.ini 12/34 \u062A", 20, "settings.ini 12/34 \uFE8F\n\uFE95"));
                CHECK(wraps("\u0628 settings.ini \u062A", 14, "settings.ini \uFE8F\n\uFE95"));
                CHECK(wraps("\u0628 a.lua \u062A", 7, "a.lua \uFE8F\n\uFE95"));
                CHECK(wraps("\u0628\u0628\u0628\u0628\u0628 a.lua \u062A", 7, "\uFE90\uFE92\uFE92\uFE92\uFE91\n\uFE95 a.lua"));
                CHECK(wraps("\u0628\u0628\u0628\u0628\u0628 a.lua:", 6, "\uFE90\uFE92\uFE92\uFE92\uFE91\n:a.lua"));
                wrapped = "kept";
                CHECK(!wrap_arabic("ordinary text", 4, [](const char*) { return 1.f; }, wrapped) && wrapped == "kept");
            }
        }
        // Phase 1 & Phase 3: new [Overlay] config keys, full HUD/window/favorites/placement persistence,
        // Esc close state transitions, derived accent slots, FG banner suppression on detached,
        // favorites pinning, standalone window, search clear, Tools/Settings commands, and Reset Layout.
        {
            CHECK(parse_backend("auto") == OverlayBackend::Auto);
            CHECK(parse_backend("DETACHED") == OverlayBackend::Detached);
            CHECK(parse_backend("dx12") == OverlayBackend::Dx12);
            CHECK(parse_backend("ReShade") == OverlayBackend::ReShade);
            CHECK(parse_backend("unknown") == OverlayBackend::Auto);
            CHECK(std::strcmp(backend_name(OverlayBackend::Detached), "detached") == 0);

            CHECK(parse_theme("crimson") == OverlayTheme::CrimsonDark);
            CHECK(parse_theme("SLATE") == OverlayTheme::SlateNeutral);
            CHECK(parse_theme("high_contrast") == OverlayTheme::HighContrast);
            CHECK(parse_theme("obsidian_gold") == OverlayTheme::ObsidianGold);
            CHECK(parse_theme("OBSIDIAN") == OverlayTheme::ObsidianGold);
            CHECK(parse_theme("bogus") == OverlayTheme::CrimsonDark);
            CHECK(std::strcmp(theme_name(OverlayTheme::HighContrast), "high_contrast") == 0);
            CHECK(std::strcmp(theme_name(OverlayTheme::ObsidianGold), "obsidian_gold") == 0);
            CHECK(parse_tab("hotkeys") == 6 && parse_tab("6") == 6 && parse_tab("settings") == 5);

            // Hotkey chord parsing, canonicalization, and conflict normalization.
            {
                uint32_t vk = 0, mods = 0;
                CHECK(parse_hotkey_chord("ctrl+shift+p", vk, mods) && vk == 'P' &&
                      mods == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
                CHECK(canonical_hotkey_chord("shift+ctrl+p") == "Ctrl+Shift+P");
                CHECK(normalize_hotkey_key("Ctrl+Shift+P") == normalize_hotkey_key("shift+ctrl+p"));
                CHECK(parse_hotkey_chord("mouse4", vk, mods) && vk == 0x05u && mods == 0u);
                CHECK(canonical_hotkey_chord("mouse4") == "Mouse4");
                CHECK(parse_hotkey_chord("f9", vk, mods) && vk == 0x78u && mods == 0u);
                CHECK(canonical_hotkey_chord("f9") == "F9");
                CHECK(parse_hotkey_chord("alt+grave", vk, mods) && vk == 0xC0u && mods == BSX_KEY_MOD_ALT);
                CHECK(!parse_hotkey_chord("", vk, mods));
                CHECK(!parse_hotkey_chord("ctrl+alt", vk, mods));
                CHECK(!parse_hotkey_chord("not_a_real_key", vk, mods));
            }

            CHECK(parse_ui_scale("auto") == 0);
            CHECK(parse_ui_scale("85") == 85 && parse_ui_scale("175") == 175);
            CHECK(parse_ui_scale("84") == 0 && parse_ui_scale("176") == 0 && parse_ui_scale("abc") == 0);
            CHECK(ui_scale_ini_value(0) == "auto" && ui_scale_ini_value(125) == "125");

            bsx_interface cfg_api{};
            cfg_api.config_string = [](bsx_plugin*, const char*, const char* key, const char* def, char* out, size_t cap) {
                if (std::strcmp(key, "Backend") == 0) return copy("detached", out, cap);
                if (std::strcmp(key, "Theme") == 0) return copy("slate", out, cap);
                if (std::strcmp(key, "UiScale") == 0) return copy("125", out, cap);
                return copy(def, out, cap);
            };
            cfg_api.config_int = [](bsx_plugin*, const char*, const char* key, int32_t def) -> int32_t {
                if (std::strcmp(key, "OverlayAlpha") == 0) return 82;
                if (std::strcmp(key, "ShowDevTabs") == 0) return 1;
                return def;
            };
            const Config pc = configuration(cfg_api);
            CHECK(pc.backend == OverlayBackend::Detached);
            CHECK(pc.theme == OverlayTheme::SlateNeutral);
            CHECK(pc.ui_scale_pct == 125);
            CHECK(pc.overlay_alpha == 82);
            CHECK(pc.show_dev_tabs);

            cfg_api.config_int = [](bsx_plugin*, const char*, const char* key, int32_t def) -> int32_t {
                if (std::strcmp(key, "OverlayAlpha") == 0) return 20;
                if (std::strcmp(key, "ShowDevTabs") == 0) return 2;
                return def;
            };
            const Config bad_pc = configuration(cfg_api);
            CHECK(bad_pc.overlay_alpha == 96 && !bad_pc.show_dev_tabs);

            // Direct INI fallback when an older BSX loader (0.8.0) drops unknown keys and returns defaults.
            {
                const auto ini_dir = std::filesystem::u8path(argv[1]) / "ini_fallback";
                std::filesystem::create_directories(ini_dir);
                const auto ini_file = ini_dir / "BSX.Overlay.dll.ini";
                {
                    std::ofstream out(ini_file, std::ios::binary | std::ios::trunc);
                    out << "[Overlay]\nEnabled=1\nBackend=dx12\nTheme=obsidian_gold\n"
                           "UiScale=125\nOverlayAlpha=88\nShowDevTabs=1\nDefaultTab=Hotkeys\n";
                }
                const std::string ini_dir_u8 = ini_dir.u8string();
                bsx_interface old_bsx{};
                old_bsx.plugin_dir_utf8 = ini_dir_u8.c_str();
                old_bsx.config_string = [](bsx_plugin*, const char*, const char*, const char* def, char* out, size_t cap) {
                    return copy(def, out, cap);
                };
                old_bsx.config_int = [](bsx_plugin*, const char*, const char*, int32_t def) -> int32_t {
                    return def;
                };
                const Config fb = configuration(old_bsx);
                CHECK(fb.backend == OverlayBackend::Dx12);
                CHECK(fb.theme == OverlayTheme::ObsidianGold);
                CHECK(fb.ui_scale_pct == 125);
                CHECK(fb.overlay_alpha == 88);
                CHECK(fb.show_dev_tabs);
                CHECK(fb.default_tab == 6);
                CHECK(read_overlay_ini_key(old_bsx, "Backend") == "dx12");

                // Loader-provided values still win over disk fallback.
                old_bsx.config_string = [](bsx_plugin*, const char*, const char* key, const char* def, char* out, size_t cap) {
                    if (std::strcmp(key, "Theme") == 0) return copy("slate", out, cap);
                    return copy(def, out, cap);
                };
                const Config fb2 = configuration(old_bsx);
                CHECK(fb2.theme == OverlayTheme::SlateNeutral);
                CHECK(fb2.ui_scale_pct == 125);
            }

            // OverlayHudState round-trip persistence + save_hud_positions preserves other sections.
            const auto state_root = std::filesystem::u8path(argv[1]);
            std::filesystem::create_directories(state_root);
            const auto state_ini = (state_root / "hud_state_full.ini").u8string();
            OverlayHudState st;
            st.positions["mod_a.HUD"] = {120.0f, 80.0f};
            st.window = {true, 200.0f, 150.0f, 1080.0f, 680.0f};
            st.viewport = {3440, 1440, 144};
            CHECK(st.viewport.valid());
            CHECK(!(OverlayViewport{0, 0, 96}.valid()));
            st.favorites = {"alpha", "gamma"};
            st.hub_owners = {"beta"};
            st.play_owners = {"crimson_frame"};
            st.solo_owners = {"crimson_frame"};
            st.mod_hotkeys["crimson_frame"] = "Ctrl+Shift+P";
            st.mod_hotkeys["alpha"] = "F8";
            CHECK(save_hud_state(state_ini, st));
            st.positions["mod_a.HUD"] = {300.0f, 200.0f};
            CHECK(save_hud_positions(state_ini, st.positions));
            const OverlayHudState loaded = load_hud_state(state_ini);
            CHECK(loaded.viewport == st.viewport);
            CHECK(loaded.positions.count("mod_a.HUD") == 1 && loaded.positions.at("mod_a.HUD").first == 300.0f);
            CHECK(loaded.window.valid && loaded.window.x == 200.0f && loaded.window.y == 150.0f &&
                  loaded.window.w == 1080.0f && loaded.window.h == 680.0f);
            CHECK(loaded.favorites.count("alpha") == 1 && loaded.favorites.count("gamma") == 1);
            CHECK(loaded.hub_owners.count("beta") == 1);
            CHECK(loaded.play_owners.count("crimson_frame") == 1);
            CHECK(Config{}.ui_scale_pct == 100 && parse_ui_scale("auto") == 0);
            const auto legacy = state_root / "legacy_layout.ini";
            std::ofstream(legacy) << "[Popouts]\nbeta=1\nalpha=1\n[ModDisplay]\nbeta=hub\n";
            const auto migrated = load_hud_state(legacy.u8string());
            CHECK(migrated.solo_owners.count("alpha") == 1 && migrated.solo_owners.count("beta") == 0);
            CHECK(migrated.hub_owners.count("beta") == 1 && migrated.play_owners.empty());
            CHECK(loaded.solo_owners.count("crimson_frame") == 1);
            CHECK(loaded.mod_hotkeys.count("crimson_frame") == 1 &&
                  loaded.mod_hotkeys.at("crimson_frame") == "Ctrl+Shift+P");
            CHECK(loaded.mod_hotkeys.count("alpha") == 1 && loaded.mod_hotkeys.at("alpha") == "F8");

            // Esc close semantics.
            CHECK(should_esc_close_overlay(true, false, false, false, true));
            CHECK(!should_esc_close_overlay(true, true, false, false, true));
            CHECK(!should_esc_close_overlay(true, false, true, false, true));
            CHECK(!should_esc_close_overlay(true, false, false, true, true));
            CHECK(!should_esc_close_overlay(false, false, false, false, true));
            App esc_app;
            esc_app.open = true; esc_app.keep_visible = false; esc_app.play_through = false;
            apply_esc_close(esc_app);
            CHECK(!esc_app.open.load() && esc_app.clear_input.load());
            esc_app.open = true; esc_app.keep_visible = true; esc_app.play_through = false; esc_app.clear_input = false;
            apply_esc_close(esc_app);
            CHECK(esc_app.open.load() && esc_app.play_through.load() && esc_app.clear_input.load());
            // Esc closes open standalone Solo drawers when Hub is not interactive.
            esc_app.open = false; esc_app.keep_visible = false; esc_app.play_through = false; esc_app.clear_input = false;
            esc_app.open_solo_owners.insert("crimson_frame");
            esc_app.sync_surface_flags();
            CHECK(esc_app.is_interactive() && esc_app.has_interactive_solo.load());
            apply_esc_close(esc_app);
            CHECK(esc_app.open_solo_owners.empty() && !esc_app.has_interactive_solo.load() &&
                  !esc_app.is_interactive() && esc_app.clear_input.load());

            // Detached mode suppresses Frame Generation warning banner.
            App fg_app;
            fg_app.structured_ui = true;
            fg_app.active_tab = 1;
            fg_app.detached = true;
            fg_app.framegen.rate(true);
            static std::vector<std::string> fg_texts;
            fg_texts.clear();
            WidgetsV1 fg_w{
                [](const char* t) { if (t) fg_texts.emplace_back(t); }, [] {}, [](const char*) { return true; },
                [](char*, size_t) { return false; }, [](const char*) { return false; },
                [](const char*, bool*) { return false; }, [](const char*, float*, float, float) { return false; },
                [](int) {}, [] {}
            };
            fg_w.colored_text = [](const char* t, const float*) { if (t) fg_texts.emplace_back(t); };
            contents(fg_app, fg_w);
            CHECK(std::none_of(fg_texts.begin(), fg_texts.end(), [](const std::string& t) {
                return t.find("Frame Generation") != std::string::npos;
            }));

            // Derived accent colors (13..18) and one whole-mod window in Player mode.
            static std::vector<int> pushed_slots;
            static int color_bal = 0;
            static std::vector<std::string> hud_titles_seen;
            pushed_slots.clear(); color_bal = 0; hud_titles_seen.clear();
            App pop_app;
            pop_app.open = true;
            pop_app.structured_ui = true;
            pop_app.active_tab = 1;
            pop_app.model.console_available = true;
            pop_app.model.script_rows = {
                {"alpha", "Alpha Mod", "on", true, false},
                {"beta", "Beta Mod", "on", true, false}
            };
            pop_app.model.script_panels.resize(2);
            auto& ap = pop_app.model.script_panels[0];
            ap.panel_id = 601;
            strcpy_s(ap.owner, "beta");
            strcpy_s(ap.title, "Beta Controls");
            ap.theme_mask = BSX_LUA_UI_THEME_ACCENT;
            ap.theme_accent[0] = 0.2f; ap.theme_accent[1] = 0.7f; ap.theme_accent[2] = 0.4f; ap.theme_accent[3] = 1.0f;
            ap.widget_count = 1;
            ap.widgets[0].widget_id = 1; ap.widgets[0].kind = BSX_LUA_UI_TEXT; strcpy_s(ap.widgets[0].label, "InsideBeta");
            pop_app.model.script_panels.back() = ap;
            pop_app.model.script_panels.back().panel_id = 602;
            strcpy_s(pop_app.model.script_panels.back().title, "More Controls");
            pop_app.config.show_dev_tabs = false;
            pop_app.selected_mod_owner = "beta";

            WidgetsV1 ux_w = fg_w;
            ux_w.begin_child = [](const char*, float, float, bool) { return true; };
            ux_w.end_child = [] {};
            ux_w.selectable = [](const char* lbl, bool) {
                if (lbl) hud_titles_seen.emplace_back(lbl);
                return false;
            };
            ux_w.push_style_color = [](int idx, const float*) {
                pushed_slots.push_back(idx);
                ++color_bal;
            };
            ux_w.pop_style_color = [](int cnt) { color_bal -= cnt; };
            ux_w.button = [](const char* lbl) {
                return lbl && (label_id(lbl) == "##mod_fav" || label_id(lbl) == "##mod_display_mode");
            };
            contents(pop_app, ux_w);
            CHECK(color_bal == 0);
            CHECK(pop_app.favorite_mods.count("beta") == 1);
            CHECK(pop_app.solo_owners.count("beta") == 1 && !pop_app.open);
            for (int slot : {13, 14, 15, 16, 17, 18}) {
                CHECK(std::find(pushed_slots.begin(), pushed_slots.end(), slot) != pushed_slots.end());
            }

            // The favorite remains first, and both panels use the same standalone window.
            hud_titles_seen.clear();
            ux_w.button = [](const char*) { return false; };
            contents(pop_app, ux_w);
            CHECK(!hud_titles_seen.empty() && hud_titles_seen[0].find("Beta Mod") != std::string::npos);

            pushed_slots.clear(); color_bal = 0; hud_titles_seen.clear();
            ux_w.button = [](const char* lbl) { return lbl && label_id(lbl) == "##solo_to_hub"; };
            draw_hud_panels(pop_app, ux_w,
                [](const char* title, float, float, float, bool, float* ox, float* oy) -> bool {
                    if (title) hud_titles_seen.emplace_back(title);
                    if (ox) *ox = 50.0f; if (oy) *oy = 60.0f;
                    return true;
                }, [] {});
            CHECK(color_bal == 0);
            CHECK(std::find(pushed_slots.begin(), pushed_slots.end(), 12) != pushed_slots.end());
            CHECK(hud_titles_seen.size() == 1 && hud_titles_seen[0].find("Beta Mod") != std::string::npos);
            CHECK(pop_app.solo_owners.empty() && pop_app.hub_owners.count("beta") && pop_app.open);

            // Search clear button clears mods_filter.
            strcpy_s(pop_app.mods_filter, "beta");
            ux_w.button = [](const char* lbl) { return lbl && label_id(lbl) == "##mods_flt_clear"; };
            contents(pop_app, ux_w);
            CHECK(pop_app.mods_filter[0] == 0);

            // Settings tab: Reset Layout clears positions and window geometry and sets reset flag.
            pop_app.active_tab = 5;
            pop_app.hud_positions["k"] = {10.0f, 20.0f};
            pop_app.window_geometry = {true, 50.0f, 60.0f, 900.0f, 600.0f};
            ux_w.button = [](const char* lbl) { return lbl && label_id(lbl) == "##reset_layout"; };
            contents(pop_app, ux_w);
            CHECK(pop_app.hud_positions.empty() && !pop_app.window_geometry.valid && pop_app.reset_layout_requested);
            CHECK(!pop_app.layout_notice.empty());

            // Settings tab: slider_int updates OverlayAlpha via record/replay.
            pop_app.config.overlay_alpha = 96;
            ux_w.button = [](const char*) { return false; };
            ux_w.slider_int = [](const char* lbl, int* v, int, int, const char*) {
                if (lbl && label_id(lbl) == "##overlay_alpha") { *v = 77; return true; }
                return false;
            };
            record_ui(pop_app);
            replay_ui(pop_app, ux_w);
            CHECK(pop_app.config.overlay_alpha == 77 && pop_app.pending_overlay_alpha_save.load() && pop_app.style_dirty.load());

            // Per-mod Solo (Own Window) mode, standalone drawer lifecycle, and unified Hotkeys tab with conflicts.
            {
                auto solo_ptr = std::make_unique<App>();
                App& solo_app = *solo_ptr;
                solo_app.open = true;
                solo_app.structured_ui = true;
                solo_app.active_tab = 1;
                solo_app.last_viewport_w = 2560.0f;
                solo_app.last_viewport_h = 1440.0f;
                solo_app.current_ui_scale = 1.25f;
                solo_app.model.script_rows = {
                    {"alpha", "Alpha Mod", "on", true, false},
                    {"beta", "Beta Photo", "on", true, false}
                };
                solo_app.model.script_panels.resize(2);
                auto& p1 = solo_app.model.script_panels[0];
                p1.panel_id = 801;
                strcpy_s(p1.owner, "beta");
                strcpy_s(p1.title, "Camera");
                p1.widget_count = 2;
                p1.widgets[0].widget_id = 1; p1.widgets[0].kind = BSX_LUA_UI_TEXT; strcpy_s(p1.widgets[0].label, "BetaBodyText");
                p1.widgets[1].widget_id = 2; p1.widgets[1].kind = BSX_LUA_UI_HOTKEY; strcpy_s(p1.widgets[1].label, "Freeze World"); strcpy_s(p1.widgets[1].text_value, "F9");
                auto& p2 = solo_app.model.script_panels[1];
                p2.panel_id = 802;
                strcpy_s(p2.owner, "alpha");
                strcpy_s(p2.title, "Alpha Panel");
                p2.widget_count = 1;
                p2.widgets[0].widget_id = 10; p2.widgets[0].kind = BSX_LUA_UI_HOTKEY; strcpy_s(p2.widgets[0].label, "Quick Boost"); strcpy_s(p2.widgets[0].text_value, "F9");
                solo_app.selected_mod_owner = "beta";
                solo_app.config.show_dev_tabs = true; // Exercise the advanced window management controls.

                static std::vector<std::string> seen_texts;
                static std::vector<std::string> seen_buttons;
                static std::string solo_win_title;
                static bool saw_open_flag = false;
                static bool force_close_x = false;
                seen_texts.clear(); seen_buttons.clear(); solo_win_title.clear(); saw_open_flag = false; force_close_x = false;

                WidgetsV1 sw = ux_w;
                sw.text = [](const char* t) { if (t) seen_texts.emplace_back(t); };
                sw.colored_text = [](const char* t, const float*) { if (t) seen_texts.emplace_back(t); };
                sw.text_wrapped = [](const char* t) { if (t) seen_texts.emplace_back(t); };
                sw.button = [](const char* lbl) {
                    if (lbl) seen_buttons.emplace_back(lbl);
                    return lbl && label_id(lbl) == "##mod_display_mode";
                };
                // Clicking display mode toggles Beta Photo to Own Window (Solo) and opens its drawer.
                contents(solo_app, sw);
                CHECK(solo_app.solo_owners.count("beta") == 1 && solo_app.open_solo_owners.count("beta") == 1);
                CHECK(solo_app.has_interactive_solo.load() && solo_app.hud_positions_dirty);

                // In Hub, Solo mod shows card instead of duplicating its widgets.
                seen_texts.clear();
                sw.button = [](const char*) { return false; };
                contents(solo_app, sw);
                CHECK(std::none_of(seen_texts.begin(), seen_texts.end(),
                                   [](const std::string& s) { return s == "BetaBodyText"; }));

                // Standalone Solo drawer renders with Hub CLOSED and saves pos/size + closes via titlebar X.
                solo_app.open = false;
                seen_texts.clear();
                draw_hud_panels_v2(solo_app, sw,
                    [](const HudWindowSpec& spec, float* ox, float* oy, float* ow, float* oh) -> bool {
                        solo_win_title = spec.title ? spec.title : "";
                        saw_open_flag = (spec.open_flag != nullptr);
                        if (ox) *ox = 1900.0f; if (oy) *oy = 120.0f;
                        if (ow) *ow = 520.0f; if (oh) *oh = 980.0f;
                        if (force_close_x && spec.open_flag) *spec.open_flag = false;
                        return true;
                    }, [] {});
                CHECK(saw_open_flag && solo_win_title.find("Beta Photo") != std::string::npos);
                CHECK(std::find(seen_texts.begin(), seen_texts.end(), "BetaBodyText") != seen_texts.end());
                CHECK(solo_app.hud_positions.count("solo_beta.drawer") == 1 &&
                      solo_app.hud_sizes.count("solo_beta.drawer") == 1);

                // Record a shortcut with the hub closed. The mod already uses F9.
                static bool allow_input = true;
                const auto render_window = [&]() {
                    draw_hud_panels_v2(solo_app, sw,
                        [](const HudWindowSpec& spec, float*, float*, float*, float*) -> bool {
                            allow_input = spec.interactive;
                            return true;
                        }, [] {});
                };
                sw.button = [](const char* l) { return l && label_id(l) == "##solo_hk"; };
                render_window();
                CHECK(solo_app.capturing_hotkey && solo_app.capture_mod_hotkey_owner == "beta");
                sw.button = [](const char*) { return false; };
                sw.poll_hotkey_capture = [](char* out, size_t cap, bool*, bool*) {
                    strcpy_s(out, cap, "F9"); return true;
                };
                render_window();
                CHECK(!solo_app.capturing_hotkey && solo_app.mod_hotkeys.empty() && !solo_app.mod_hotkey_notice.empty());
                sw.poll_hotkey_capture = nullptr;

                // Pin leaves the same window visible and releases input. The
                // overlay key edits it in place, Esc resumes the game.
                sw.button = [](const char* l) { return l && label_id(l) == "##solo_play"; };
                render_window();
                CHECK(solo_app.play_owners.count("beta") && solo_app.has_pinned_hud && !solo_app.is_interactive());
                sw.button = [](const char*) { return false; };
                render_window();
                CHECK(!allow_input && solo_app.pinned_solo_visible && !solo_app.open);
                solo_app.toggle_pin_visibility();
                CHECK(solo_app.open_solo_owners.empty() && solo_app.hidden_pins && !solo_app.is_interactive());
                CHECK(!solo_app.has_pinned_hud && !solo_app.toggle_pinned_focus());
                solo_app.toggle_pin_visibility();
                CHECK(solo_app.open_solo_owners.count("beta") && !solo_app.hidden_pins && !solo_app.is_interactive());
                CHECK(solo_app.has_pinned_hud && solo_app.toggle_pinned_focus());
                solo_app.sync_surface_flags();
                render_window();
                CHECK(allow_input && !solo_app.open && solo_app.is_interactive());
                apply_esc_close(solo_app);
                CHECK(!solo_app.is_interactive() && solo_app.open_solo_owners.count("beta"));
                CHECK(solo_app.toggle_pinned_focus() && solo_app.is_interactive());
                CHECK(solo_app.toggle_pinned_focus() && !solo_app.is_interactive());
                CHECK(solo_app.toggle_pinned_focus() && solo_app.is_interactive());

                force_close_x = true;
                draw_hud_panels_v2(solo_app, sw,
                    [](const HudWindowSpec& spec, float*, float*, float*, float*) -> bool {
                        if (spec.open_flag) *spec.open_flag = false;
                        return true;
                    }, [] {});
                CHECK(solo_app.open_solo_owners.empty() && !solo_app.has_interactive_solo.load());

                // Unified Hotkeys tab (@tab:6): detects F9 collision between Alpha and Beta, rebinds mod window hotkey.
                solo_app.open = true;
                solo_app.active_tab = 6;
                seen_texts.clear(); seen_buttons.clear();
                static bool clicked_win_hk = false;
                clicked_win_hk = false;
                sw.button = [](const char* lbl) {
                    if (lbl) seen_buttons.emplace_back(lbl);
                    if (!clicked_win_hk && lbl && label_id(lbl) == "##hk_win_btn") {
                        clicked_win_hk = true;
                        return true;
                    }
                    return false;
                };
                contents(solo_app, sw);
                CHECK(std::any_of(seen_texts.begin(), seen_texts.end(),
                                  [](const std::string& s) { return s.find("Conflict") != std::string::npos; }));
                CHECK(solo_app.capturing_hotkey && !solo_app.capture_mod_hotkey_owner.empty());

                const std::string cap_owner = solo_app.capture_mod_hotkey_owner;
                sw.button = [](const char*) { return false; };
                sw.poll_hotkey_capture = [](char* out, size_t cap, bool* cancelled, bool* cleared) -> bool {
                    if (cancelled) *cancelled = false;
                    if (cleared) *cleared = false;
                    strcpy_s(out, cap, "ctrl+shift+p");
                    return true;
                };
                contents(solo_app, sw);
                CHECK(!solo_app.capturing_hotkey && solo_app.capture_mod_hotkey_owner.empty());
                CHECK(solo_app.mod_hotkeys.count(cap_owner) == 1 &&
                      solo_app.mod_hotkeys.at(cap_owner) == "Ctrl+Shift+P" &&
                      solo_app.mod_hotkeys_dirty);

                // Clearing mod window hotkey via ##hk_win_clr removes it cleanly.
                sw.poll_hotkey_capture = nullptr;
                sw.button = [](const char* lbl) { return lbl && label_id(lbl) == "##hk_win_clr"; };
                contents(solo_app, sw);
                CHECK(solo_app.mod_hotkeys.count(cap_owner) == 0);
            }

            // Phase 4: BSX.Lua.UI/6 snapshot/overflow, new layout widgets, hidden labels,
            // disabled scope read-only fallback, all 5 new theme slots, UI/5 downgrade safety,
            // and sized/resizable/frameless floating HUDs persisted via [HudSizes].
            {
                static const std::string kLongWrapped = std::string(180, 'W') + "\nwrapped line 2";
                static bsx_lua_ui_service_v5 compat_v5{
                    sizeof(compat_v5), BSX_LUA_UI_V5_VERSION, nullptr,
                    [](void*, bsx_lua_ui_panel_v5* out, size_t cap) -> size_t {
                        if (out && cap >= 1) {
                            std::memset(&out[0], 0, sizeof(out[0]));
                            out[0].panel_id = 699;
                            strcpy_s(out[0].owner, "legacy5");
                            strcpy_s(out[0].title, "V5 Panel");
                            out[0].theme_mask = BSX_LUA_UI_THEME_ACCENT | 0x7C0u; // upper bits must be stripped on v5
                            out[0].theme_accent[0] = 0.7f; out[0].theme_accent[3] = 1.0f;
                            out[0].widget_count = 1;
                            out[0].widgets[0].widget_id = 1;
                            out[0].widgets[0].kind = BSX_LUA_UI_TEXT;
                            strcpy_s(out[0].widgets[0].label, "from_v5");
                        }
                        return 1;
                    },
                    [](void*, uint64_t, uint64_t, uint32_t, uint8_t, float, int32_t, const char*, const float*) -> int { return 1; },
                    [](void*, uint64_t, uint64_t, uint32_t*, char*, size_t, size_t*) -> int { return 0; }
                };
                bsx_interface v5_only_api = api;
                v5_only_api.get_service = [](const char* n) -> void* {
                    return std::strcmp(n, BSX_LUA_UI_SERVICE_V5) == 0 ? &compat_v5 : nullptr;
                };
                const Model mv5_down = snapshot(v5_only_api, pc, "0.9.2", "1.0.test");
                CHECK(mv5_down.script_panels.size() == 1 && mv5_down.script_panels[0].panel_id == 699);
                CHECK(mv5_down.script_panels[0].theme_mask == BSX_LUA_UI_THEME_ACCENT);
                CHECK(mv5_down.script_panels[0].hud_width == 0.0f && mv5_down.script_panels[0].hud_flags == 0u);

                static bsx_lua_ui_service_v6 svc6{
                    sizeof(svc6), BSX_LUA_UI_V6_VERSION, nullptr,
                    [](void*, bsx_lua_ui_panel_v6* out, size_t cap) -> size_t {
                        if (out && cap >= 1) {
                            auto& p = out[0];
                            std::memset(&p, 0, sizeof(p));
                            p.panel_id = 701;
                            strcpy_s(p.owner, "ui6mod");
                            strcpy_s(p.title, "UI6 Studio");
                            p.theme_mask = BSX_LUA_UI_THEME_ACCENT | BSX_LUA_UI_THEME_WINDOW_BG |
                                BSX_LUA_UI_THEME_TITLE_BG | BSX_LUA_UI_THEME_CHECK_MARK |
                                BSX_LUA_UI_THEME_SLIDER_GRAB | BSX_LUA_UI_THEME_TAB;
                            p.theme_accent[0] = 0.8f; p.theme_accent[3] = 1.0f;
                            p.theme_window_bg[0] = 0.1f; p.theme_window_bg[3] = 0.9f;
                            p.theme_title_bg[0] = 0.2f; p.theme_title_bg[3] = 1.0f;
                            p.theme_check_mark[1] = 0.9f; p.theme_check_mark[3] = 1.0f;
                            p.theme_slider_grab[2] = 0.9f; p.theme_slider_grab[3] = 1.0f;
                            p.theme_tab[0] = 0.3f; p.theme_tab[3] = 1.0f;
                            p.hud_width = 360.0f;
                            p.hud_height = 240.0f;
                            p.hud_flags = BSX_LUA_UI_HUD_FLAG_RESIZABLE | BSX_LUA_UI_HUD_FLAG_NO_TITLE_BAR;
                            uint32_t wi = 0;
                            p.widgets[wi].widget_id = 1; p.widgets[wi].kind = BSX_LUA_UI_HUD_CONFIG; p.widgets[wi].bool_value = 1; p.widgets[wi].float_value = 0.8f; ++wi;
                            p.widgets[wi].widget_id = 2; p.widgets[wi].kind = BSX_LUA_UI_TEXT_WRAPPED; p.widgets[wi].bool_value = 1; p.widgets[wi].color[0] = 0.9f; p.widgets[wi].color[3] = 1.0f; p.widgets[wi].list_count = 1; p.widgets[wi].list_version = 3; strcpy_s(p.widgets[wi].label, "short"); ++wi;
                            p.widgets[wi].widget_id = 3; p.widgets[wi].kind = BSX_LUA_UI_SEPARATOR_TEXT; strcpy_s(p.widgets[wi].label, "Tuning"); ++wi;
                            p.widgets[wi].widget_id = 4; p.widgets[wi].kind = BSX_LUA_UI_SPACING; ++wi;
                            p.widgets[wi].widget_id = 5; p.widgets[wi].kind = BSX_LUA_UI_INDENT; p.widgets[wi].float_value = 16.0f; ++wi;
                            p.widgets[wi].widget_id = 6; p.widgets[wi].kind = BSX_LUA_UI_BEGIN_FORM; p.widgets[wi].float_value = 140.0f; ++wi;
                            p.widgets[wi].widget_id = 7; p.widgets[wi].kind = BSX_LUA_UI_FORM_ROW; strcpy_s(p.widgets[wi].label, "Scale"); ++wi;
                            p.widgets[wi].widget_id = 8; p.widgets[wi].kind = BSX_LUA_UI_SLIDER; p.widgets[wi].flags = BSX_LUA_UI_WIDGET_FLAG_HIDE_LABEL; p.widgets[wi].float_value = 1.0f; p.widgets[wi].min_value = 0.5f; p.widgets[wi].max_value = 2.0f; strcpy_s(p.widgets[wi].label, ""); ++wi;
                            p.widgets[wi].widget_id = 9; p.widgets[wi].kind = BSX_LUA_UI_FORM_ROW; strcpy_s(p.widgets[wi].label, "Drag"); ++wi;
                            p.widgets[wi].widget_id = 10; p.widgets[wi].kind = BSX_LUA_UI_DRAG_FLOAT; p.widgets[wi].flags = BSX_LUA_UI_WIDGET_FLAG_HIDE_LABEL; p.widgets[wi].float_value = 2.0f; p.widgets[wi].min_value = 0.0f; p.widgets[wi].max_value = 5.0f; ++wi;
                            p.widgets[wi].widget_id = 11; p.widgets[wi].kind = BSX_LUA_UI_FORM_ROW; strcpy_s(p.widgets[wi].label, "Mode"); ++wi;
                            p.widgets[wi].widget_id = 12; p.widgets[wi].kind = BSX_LUA_UI_COMBO; p.widgets[wi].flags = BSX_LUA_UI_WIDGET_FLAG_HIDE_LABEL; std::memcpy(p.widgets[wi].items_nul, "A\0B\0\0", 5); ++wi;
                            p.widgets[wi].widget_id = 13; p.widgets[wi].kind = BSX_LUA_UI_FORM_ROW; strcpy_s(p.widgets[wi].label, "Name"); ++wi;
                            p.widgets[wi].widget_id = 14; p.widgets[wi].kind = BSX_LUA_UI_INPUT_TEXT; p.widgets[wi].flags = BSX_LUA_UI_WIDGET_FLAG_HIDE_LABEL; strcpy_s(p.widgets[wi].text_value, "abc"); ++wi;
                            p.widgets[wi].widget_id = 15; p.widgets[wi].kind = BSX_LUA_UI_FORM_ROW; strcpy_s(p.widgets[wi].label, "Tint"); ++wi;
                            p.widgets[wi].widget_id = 16; p.widgets[wi].kind = BSX_LUA_UI_COLOR_PICKER; p.widgets[wi].flags = BSX_LUA_UI_WIDGET_FLAG_HIDE_LABEL; p.widgets[wi].color[3] = 1.0f; ++wi;
                            p.widgets[wi].widget_id = 17; p.widgets[wi].kind = BSX_LUA_UI_END_FORM; ++wi;
                            p.widgets[wi].widget_id = 18; p.widgets[wi].kind = BSX_LUA_UI_UNINDENT; p.widgets[wi].float_value = 16.0f; ++wi;
                            p.widgets[wi].widget_id = 19; p.widgets[wi].kind = BSX_LUA_UI_BEGIN_DISABLED; p.widgets[wi].bool_value = 1; ++wi;
                            p.widgets[wi].widget_id = 20; p.widgets[wi].kind = BSX_LUA_UI_BUTTON; strcpy_s(p.widgets[wi].label, "LockedBtn"); ++wi;
                            // Deliberately omit END_DISABLED to assert auto-unwind.
                            p.widget_count = wi;
                        }
                        return 1;
                    },
                    [](void*, uint64_t, uint64_t, uint32_t, uint8_t, float, int32_t, const char*, const float*) -> int { return 1; },
                    [](void*, uint64_t pid, uint64_t wid, uint32_t* ver, char* out, size_t cap, size_t* needed) -> int {
                        if (pid != 701 || wid != 2) return 0;
                        const std::string payload = kLongWrapped + '\0' + '\0';
                        if (ver) *ver = 3;
                        if (needed) *needed = payload.size();
                        if (!out || cap == 0) return 1;
                        if (cap < payload.size()) return 0;
                        std::memcpy(out, payload.data(), payload.size());
                        return 1;
                    }
                };
                bsx_interface v6_api = api;
                v6_api.get_service = [](const char* n) -> void* {
                    if (std::strcmp(n, BSX_LUA_UI_SERVICE_V6) == 0) return &svc6;
                    if (std::strcmp(n, BSX_LUA_UI_SERVICE_V5) == 0) return &compat_v5; // v6 must win over v5
                    return nullptr;
                };
                App u6_app;
                u6_app.api = v6_api;
                u6_app.open = true;
                u6_app.model = snapshot(v6_api, pc, "0.9.2", "1.0.test");
                CHECK(u6_app.model.script_panels.size() == 1 && u6_app.model.script_panels[0].panel_id == 701);

                static int wrapped_hits = 0, sep_txt_hits = 0, spacing_hits = 0, indent_bal = 0, disabled_bal = 0, form_bal = 0, hide_label_hits = 0, full_w_hits = 0, u6_color_bal = 0;
                static std::vector<int> u6_slots;
                wrapped_hits = sep_txt_hits = spacing_hits = indent_bal = disabled_bal = form_bal = hide_label_hits = full_w_hits = u6_color_bal = 0;
                u6_slots.clear();
                WidgetsV1 u6_w = fg_w;
                u6_w.push_style_color = [](int idx, const float*) { u6_slots.push_back(idx); ++u6_color_bal; };
                u6_w.pop_style_color = [](int n) { u6_color_bal -= n; };
                u6_w.text_wrapped = [](const char* t) { if (t && std::string(t) == kLongWrapped) ++wrapped_hits; };
                u6_w.separator_text = [](const char* l) { if (l && std::strcmp(l, "Tuning") == 0) ++sep_txt_hits; };
                u6_w.spacing = [] { ++spacing_hits; };
                u6_w.indent = [](float w) { if (w > 15.0f) ++indent_bal; };
                u6_w.unindent = [](float w) { if (w > 15.0f) --indent_bal; };
                u6_w.begin_disabled = [](bool d) { if (d) ++disabled_bal; };
                u6_w.end_disabled = [] { --disabled_bal; };
                u6_w.begin_form = [](const char*, float lw) { if (lw > 139.0f) ++form_bal; return true; };
                u6_w.end_table = [] { --form_bal; };
                u6_w.table_next_row = [] {};
                u6_w.table_next_column = [] { return true; };
                u6_w.set_next_item_width = [](float w) { if (w < 0.0f) ++full_w_hits; };
                u6_w.slider = [](const char* l, float* v, float, float) { if (l && std::strcmp(l, "##w") == 0) ++hide_label_hits; *v = 1.5f; return true; };
                u6_w.drag_float = [](const char* l, float* v, float, float, float) { if (l && std::strcmp(l, "##w") == 0) ++hide_label_hits; *v = 3.0f; return true; };
                u6_w.combo = [](const char* l, int* v, const char*) { if (l && std::strcmp(l, "##w") == 0) ++hide_label_hits; *v = 1; return true; };
                u6_w.input_text = [](const char* l, char*, size_t) { if (l && std::strcmp(l, "##w") == 0) ++hide_label_hits; return false; };
                u6_w.color_edit4 = [](const char* l, float*) { if (l && std::strcmp(l, "##w") == 0) ++hide_label_hits; return false; };
                u6_w.button = [](const char* l) { return l && std::strcmp(l, "LockedBtn") == 0; };

                static bool saw_res = false, saw_notitle = false;
                static float saw_w = 0.0f, saw_h = 0.0f;
                draw_hud_panels_v2(u6_app, u6_w,
                    [](const HudWindowSpec& spec, float* ox, float* oy, float* ow, float* oh) -> bool {
                        saw_res = spec.resizable; saw_notitle = spec.no_title_bar;
                        saw_w = spec.w; saw_h = spec.h;
                        if (ox) *ox = 90.0f; if (oy) *oy = 110.0f;
                        if (ow) *ow = 420.0f; if (oh) *oh = 310.0f;
                        return true;
                    }, [] {});
                CHECK(wrapped_hits == 1 && sep_txt_hits == 1 && spacing_hits == 1);
                CHECK(indent_bal == 0 && disabled_bal == 0 && form_bal == 0 && u6_color_bal == 0);
                CHECK(hide_label_hits == 5 && full_w_hits >= 5);
                CHECK(std::none_of(u6_app.pending_ui.begin(), u6_app.pending_ui.end(),
                                   [](const PendingUiAction& act) { return act.kind == BSX_LUA_UI_BUTTON; }));
                for (int slot : {11, 12, 13, 14, 16}) {
                    CHECK(std::find(u6_slots.begin(), u6_slots.end(), slot) != u6_slots.end());
                }
                CHECK(saw_res && saw_notitle && saw_w == 360.0f && saw_h == 240.0f);
                CHECK(u6_app.hud_sizes.count("ui6mod.UI6_Studio") == 1 &&
                      u6_app.hud_sizes.at("ui6mod.UI6_Studio").first == 420.0f &&
                      u6_app.hud_sizes.at("ui6mod.UI6_Studio").second == 310.0f);

                // Round-trip [HudSizes] in BSX.Overlay.hud.ini.
                OverlayHudState hs;
                hs.positions = u6_app.hud_positions;
                hs.sizes = u6_app.hud_sizes;
                const auto hs_ini = (state_root / "hud_sizes_v6.ini").u8string();
                CHECK(save_hud_state(hs_ini, hs));
                const OverlayHudState hs_back = load_hud_state(hs_ini);
                CHECK(hs_back.sizes.count("ui6mod.UI6_Studio") == 1 &&
                      hs_back.sizes.at("ui6mod.UI6_Studio").first == 420.0f &&
                      hs_back.sizes.at("ui6mod.UI6_Studio").second == 310.0f);
            }

            // Phase 5: BSX.UiSkin/1 schema, path confinement, persistence, mtime hot-reload,
            // widget key parity, hidden containers, label/accent/width overrides, Solo/Hub mode,
            // and style push/pop balance across direct and ReShade record/replay paths.
            {
                // 5a. Strict owner validation & path confinement
                CHECK(is_valid_skin_owner("crimson_frame"));
                CHECK(is_valid_skin_owner("Mod-1.0_beta"));
                CHECK(is_valid_skin_owner("a"));
                CHECK(is_valid_skin_owner(std::string(63, 'a')));
                CHECK(!is_valid_skin_owner(""));
                CHECK(!is_valid_skin_owner("."));
                CHECK(!is_valid_skin_owner(".."));
                CHECK(!is_valid_skin_owner("../escape"));
                CHECK(!is_valid_skin_owner("a/b"));
                CHECK(!is_valid_skin_owner("a\\b"));
                CHECK(!is_valid_skin_owner("a:b"));
                CHECK(!is_valid_skin_owner(".leading"));
                CHECK(!is_valid_skin_owner("trailing."));
                CHECK(!is_valid_skin_owner("bad..dots"));
                CHECK(!is_valid_skin_owner("has space"));
                CHECK(!is_valid_skin_owner(std::string(64, 'a')));
                CHECK(resolve_bsx_skins_dir(".").empty());
                CHECK(resolve_bsx_skins_dir("").empty());
                const auto resolved_dir = resolve_bsx_skins_dir("C:/Game/bin64/BSX/plugins");
                CHECK(resolved_dir.filename() == "ui_skins");
                CHECK(resolved_dir.parent_path().filename() == "BSX");

                // 5b. Deterministic widget key parity
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_TEXT), "text") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_SEPARATOR), "separator") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_BUTTON), "button") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_CHECKBOX), "checkbox") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_SLIDER), "slider") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_SECTION), "section") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_END_SECTION), "end_section") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_TAB_ITEM), "tab") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_END_TAB_ITEM), "end_tab") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_TREE_NODE), "tree") == 0);
                CHECK(std::strcmp(lua_widget_kind_name(BSX_LUA_UI_END_TREE_NODE), "end_tree") == 0);
                CHECK(clean_widget_visible_label("Speed##spd_1") == "Speed");
                CHECK(clean_widget_visible_label("##hidden_only").empty());
                std::map<std::string, uint32_t> key_counts;
                CHECK(make_widget_skin_key("button", "Reset##r1", key_counts) == "button:Reset");
                CHECK(make_widget_skin_key("button", "Reset##r2", key_counts) == "button:Reset#2");

                // 5c. Schema parsing, validation, size limit, and round-trip serialization
                const char* full_skin_json = R"JSON({
                    "schema": "bsx.skin/1",
                    "owner": "crimson_frame",
                    "enabled": true,
                    "window": {
                        "mode": "solo",
                        "x": 140, "y": 90, "w": 460, "h": 540, "placement_scale": 1.25,
                        "alpha": 0.92, "no_title_bar": true, "resizable": false
                    },
                    "style": {
                        "window_bg": "#0D1015",
                        "child_bg": "#11151B",
                        "frame_bg": "#171B22",
                        "header": "#202630",
                        "border": "#2A2F38",
                        "text": "#F1F2F4",
                        "text_muted": "#A0A7B2",
                        "accent": "#F04B60",
                        "title_bg": "#141820",
                        "check_mark": "#F04B60",
                        "slider_grab": "#D7263D",
                        "tab": "#1D222B",
                        "radius": 2,
                        "border_width": 1,
                        "padding_x": 12,
                        "padding_y": 10,
                        "spacing_x": 8,
                        "spacing_y": 6,
                        "frame_padding_x": 8,
                        "frame_padding_y": 4,
                        "font_scale": 1.15
                    },
                    "widgets": {
                        "checkbox:God Mode": {"label": "Invulnerable", "accent": "#FF2244"},
                        "button:Reset#2": {"hidden": true},
                        "slider:FOV": {"width": 240}
                    }
                })JSON";
                UiSkin parsed{};
                std::string serr;
                CHECK(parse_ui_skin_json("crimson_frame", full_skin_json, parsed, serr));
                CHECK(parsed.owner == "crimson_frame" && parsed.enabled);
                CHECK(parsed.window.mode == UiSkinWindowMode::Solo);
                CHECK(parsed.window.w && *parsed.window.w == 460.0f && parsed.window.h && *parsed.window.h == 540.0f);
                CHECK(parsed.window.no_title_bar && *parsed.window.no_title_bar == true);
                CHECK(parsed.window.resizable && *parsed.window.resizable == false);
                CHECK(parsed.style.radius && *parsed.style.radius == 2.0f);
                CHECK(parsed.style.font_scale && std::fabs(*parsed.style.font_scale - 1.15f) < 0.001f);
                CHECK(parsed.style.window_bg.set && parsed.style.accent.set && parsed.style.tab.set);
                CHECK(parsed.widgets.size() == 3);
                CHECK(parsed.widgets.at("button:Reset#2").hidden);
                CHECK(parsed.widgets.at("checkbox:God Mode").label && *parsed.widgets.at("checkbox:God Mode").label == "Invulnerable");
                CHECK(parsed.widgets.at("slider:FOV").width && *parsed.widgets.at("slider:FOV").width == 240.0f);

                const std::string reser = serialize_ui_skin_json(parsed);
                UiSkin reparsed{};
                CHECK(parse_ui_skin_json("crimson_frame", reser, reparsed, serr));
                CHECK(reparsed.window.mode == UiSkinWindowMode::Solo && reparsed.widgets.size() == 3);

                CHECK(reparsed.window.placement_factor(1.25f) == 1.0f);
                CHECK(reparsed.window.placement_factor(2.0f) == 1.6f);
                CHECK(UiSkinWindow{}.placement_factor(2.0f) == 1.0f);
                CHECK(UiSkinWindow{}.placement_factor(2.0f, true) == 2.0f);
                reparsed.window.placement_scale = 0.0f;
                CHECK(reparsed.window.placement_factor(2.0f, true) == 1.0f);

                // Reject bad schema, bad mode, bad owner, oversized payload
                UiSkin bad{};
                CHECK(!parse_ui_skin_json("x", R"({"schema":"bsx.skin/1","owner":"x","window":{"placement_scale":0.1}})", bad, serr));
                CHECK(!parse_ui_skin_json("x", R"({"schema":"wrong/1","owner":"x"})", bad, serr));
                CHECK(!parse_ui_skin_json("x", R"({"schema":"bsx.skin/1","owner":"x","window":{"mode":"floating"}})", bad, serr));
                CHECK(!parse_ui_skin_json("x", R"({"schema":"bsx.skin/1","owner":"other"})", bad, serr));
                CHECK(!parse_ui_skin_json("x", R"({"schema":"bsx.skin/1","owner":"x","style":{"accent":"not_a_color"}})", bad, serr));
                CHECK(!parse_ui_skin_json("x", R"({"schema":"bsx.skin/1","owner":"x","widgets":{"button:A":{"width":"wide"}}})", bad, serr));
                CHECK(!parse_ui_skin_json("x", R"({"schema":"bsx.skin/1","owner":"x","widgets":{"button:A":{"hidden":"yes"}}})", bad, serr));
                UiSkin full_w{};
                CHECK(parse_ui_skin_json("x", R"({"schema":"bsx.skin/1","owner":"x","widgets":{"slider:A":{"width":-1}}})", full_w, serr));
                CHECK(full_w.widgets.at("slider:A").width && *full_w.widgets.at("slider:A").width == -1.0f);
                const std::string huge_json(BSX_UI_SKIN_MAX_JSON_BYTES + 16, ' ');
                CHECK(!parse_ui_skin_json("x", huge_json, bad, serr));

                // 5d. UiSkinStore C ABI, atomic persistence, auto-load, and 500 ms mtime hot-reload
                const auto skins_dir = state_root / "ui_skins_test";
                std::error_code sec;
                std::filesystem::remove_all(skins_dir, sec);
                UiSkinStore store;
                store.set_skins_dir(skins_dir);
                bsx_ui_skin_service_v1* ssvc = store.service();
                CHECK(ssvc && ssvc->struct_size == sizeof(bsx_ui_skin_service_v1) &&
                      ssvc->api_version == BSX_UI_SKIN_V1_VERSION);

                char err_buf[256]{};
                CHECK(ssvc->set_skin_json(ssvc->context, "../bad", full_skin_json, 0, 1, err_buf, sizeof(err_buf)) == 0);
                CHECK(err_buf[0] != '\0');
                CHECK(ssvc->clear_skin(ssvc->context, "../bad", 1) == 0);

                const uint64_t rev0 = store.revision();
                CHECK(ssvc->set_skin_json(ssvc->context, "crimson_frame", full_skin_json, 0, 1, err_buf, sizeof(err_buf)) == 1);
                CHECK(store.revision() > rev0);
                const auto disk_file = skins_dir / "crimson_frame.json";
                CHECK(std::filesystem::exists(disk_file, sec));

                // get_skin_json size query, too-small rejection, and full read
                size_t got_len = 0;
                CHECK(ssvc->get_skin_json(ssvc->context, "crimson_frame", nullptr, 0, &got_len) == 1 && got_len > 20);
                char tiny[8]{};
                size_t tiny_need = 0;
                CHECK(ssvc->get_skin_json(ssvc->context, "crimson_frame", tiny, sizeof(tiny), &tiny_need) == 0 && tiny_need == got_len);
                std::string got_buf(got_len + 1, '\0');
                size_t copied_len = 0;
                CHECK(ssvc->get_skin_json(ssvc->context, "crimson_frame", got_buf.data(), got_buf.size(), &copied_len) == 1);
                CHECK(copied_len == got_len && got_buf.find("\"bsx.skin/1\"") != std::string::npos);

                // Non-persisted in-memory skin
                const char* mem_skin = R"({"schema":"bsx.skin/1","owner":"ephemeral","enabled":true,"style":{"radius":0}})";
                CHECK(ssvc->set_skin_json(ssvc->context, "ephemeral", mem_skin, std::strlen(mem_skin), 0, err_buf, sizeof(err_buf)) == 1);
                CHECK(!std::filesystem::exists(skins_dir / "ephemeral.json", sec));

                // list_skins_json returns both owners
                size_t list_len = 0;
                CHECK(ssvc->list_skins_json(ssvc->context, nullptr, 0, &list_len) == 1 && list_len > 2);
                std::string list_buf(list_len + 1, '\0');
                CHECK(ssvc->list_skins_json(ssvc->context, list_buf.data(), list_buf.size(), &list_len) == 1);
                CHECK(list_buf.find("\"crimson_frame\"") != std::string::npos);
                CHECK(list_buf.find("\"ephemeral\"") != std::string::npos);

                // Fresh store auto-loads persisted file from disk
                UiSkinStore store2;
                store2.set_skins_dir(skins_dir);
                CHECK(store2.load_all_from_disk() == 1);
                const auto loaded_skin = store2.find("crimson_frame");
                CHECK(loaded_skin && loaded_skin->enabled && loaded_skin->window.mode == UiSkinWindowMode::Solo);

                // 500 ms throttled mtime hot-reload detects external file edits and deletions
                const auto t0 = std::chrono::steady_clock::now();
                (void)store.poll_disk_changes(t0);
                {
                    std::ofstream ofs(disk_file, std::ios::binary | std::ios::trunc);
                    ofs << R"({"schema":"bsx.skin/1","owner":"crimson_frame","enabled":true,"style":{"radius":0,"accent":"#00FFAA"}})";
                }
                const auto orig_ft = std::filesystem::last_write_time(disk_file, sec);
                std::filesystem::last_write_time(disk_file, orig_ft + std::chrono::seconds(3), sec);

                // Within 500 ms window -> throttled
                CHECK(!store.poll_disk_changes(t0 + std::chrono::milliseconds(150)));
                CHECK(store.find("crimson_frame")->style.radius && *store.find("crimson_frame")->style.radius == 2.0f);

                // Past 500 ms window -> hot-reloaded live
                const uint64_t rev_before_reload = store.revision();
                CHECK(store.poll_disk_changes(t0 + std::chrono::milliseconds(650)));
                CHECK(store.revision() > rev_before_reload);
                const auto reloaded = store.find("crimson_frame");
                CHECK(reloaded && reloaded->style.radius && *reloaded->style.radius == 0.0f);
                CHECK(store.find("ephemeral") != nullptr); // in-memory skin preserved

                // External deletion removes disk-backed skin while keeping in-memory skin
                std::filesystem::remove(disk_file, sec);
                CHECK(store.poll_disk_changes(t0 + std::chrono::milliseconds(1300)));
                CHECK(store.find("crimson_frame") == nullptr);
                CHECK(store.find("ephemeral") != nullptr);

                // clear_skin removes memory + persisted file
                CHECK(ssvc->set_skin_json(ssvc->context, "crimson_frame", full_skin_json, 0, 1, err_buf, sizeof(err_buf)) == 1);
                CHECK(std::filesystem::exists(disk_file, sec));
                CHECK(ssvc->clear_skin(ssvc->context, "crimson_frame", 1) == 1);
                CHECK(store.find("crimson_frame") == nullptr && !std::filesystem::exists(disk_file, sec));
                std::filesystem::remove_all(skins_dir, sec);

                // 5e. Live ui.cpp rendering: widget hide (leaf + section/tab/tree), label override keeping ##,
                // accent, width, style balance, Solo vs Hub mode, and ReShade record/replay round-trip
                App skin_app;
                skin_app.open = true;
                skin_app.active_tab = 1;
                skin_app.selected_mod_owner = "skinmod";
                skin_app.model.script_rows.push_back({"skinmod", "Skin Mod", "on", true, false});
                skin_app.model.script_panels.resize(1);
                auto& sp = skin_app.model.script_panels[0];
                std::memset(&sp, 0, sizeof(sp));
                sp.panel_id = 901;
                strcpy_s(sp.owner, "skinmod");
                strcpy_s(sp.title, "Skin Controls");
                uint32_t wi = 0;
                sp.widgets[wi].widget_id = 1; sp.widgets[wi].kind = BSX_LUA_UI_CHECKBOX; strcpy_s(sp.widgets[wi].label, "God Mode##gm"); ++wi;
                sp.widgets[wi].widget_id = 2; sp.widgets[wi].kind = BSX_LUA_UI_BUTTON; strcpy_s(sp.widgets[wi].label, "Reset"); ++wi;
                sp.widgets[wi].widget_id = 3; sp.widgets[wi].kind = BSX_LUA_UI_BUTTON; strcpy_s(sp.widgets[wi].label, "Reset"); ++wi;
                sp.widgets[wi].widget_id = 4; sp.widgets[wi].kind = BSX_LUA_UI_SLIDER; strcpy_s(sp.widgets[wi].label, "FOV"); sp.widgets[wi].float_value = 90.0f; sp.widgets[wi].min_value = 60.0f; sp.widgets[wi].max_value = 120.0f; ++wi;
                sp.widgets[wi].widget_id = 5; sp.widgets[wi].kind = BSX_LUA_UI_SECTION; strcpy_s(sp.widgets[wi].label, "Hidden Sec"); sp.widgets[wi].bool_value = 1; ++wi;
                sp.widgets[wi].widget_id = 6; sp.widgets[wi].kind = BSX_LUA_UI_BUTTON; strcpy_s(sp.widgets[wi].label, "LeakInSec"); ++wi;
                sp.widgets[wi].widget_id = 7; sp.widgets[wi].kind = BSX_LUA_UI_END_SECTION; ++wi;
                sp.widgets[wi].widget_id = 8; sp.widgets[wi].kind = BSX_LUA_UI_TAB_BAR; strcpy_s(sp.widgets[wi].label, "MainTabs"); ++wi;
                sp.widgets[wi].widget_id = 9; sp.widgets[wi].kind = BSX_LUA_UI_TAB_ITEM; strcpy_s(sp.widgets[wi].label, "Hidden Tab"); ++wi;
                sp.widgets[wi].widget_id = 10; sp.widgets[wi].kind = BSX_LUA_UI_BUTTON; strcpy_s(sp.widgets[wi].label, "LeakInTab"); ++wi;
                sp.widgets[wi].widget_id = 11; sp.widgets[wi].kind = BSX_LUA_UI_END_TAB_ITEM; ++wi;
                sp.widgets[wi].widget_id = 12; sp.widgets[wi].kind = BSX_LUA_UI_TAB_ITEM; strcpy_s(sp.widgets[wi].label, "Visible Tab"); ++wi;
                sp.widgets[wi].widget_id = 13; sp.widgets[wi].kind = BSX_LUA_UI_BUTTON; strcpy_s(sp.widgets[wi].label, "ShownInTab"); ++wi;
                sp.widgets[wi].widget_id = 14; sp.widgets[wi].kind = BSX_LUA_UI_END_TAB_ITEM; ++wi;
                sp.widgets[wi].widget_id = 15; sp.widgets[wi].kind = BSX_LUA_UI_END_TAB_BAR; ++wi;
                sp.widgets[wi].widget_id = 16; sp.widgets[wi].kind = BSX_LUA_UI_TREE_NODE; strcpy_s(sp.widgets[wi].label, "Hidden Tree"); sp.widgets[wi].bool_value = 1; ++wi;
                sp.widgets[wi].widget_id = 17; sp.widgets[wi].kind = BSX_LUA_UI_BUTTON; strcpy_s(sp.widgets[wi].label, "LeakInTree"); ++wi;
                sp.widgets[wi].widget_id = 18; sp.widgets[wi].kind = BSX_LUA_UI_END_TREE_NODE; ++wi;
                sp.widgets[wi].widget_id = 19; sp.widgets[wi].kind = BSX_LUA_UI_BUTTON; strcpy_s(sp.widgets[wi].label, "AfterContainers"); ++wi;
                sp.widget_count = wi;

                const char* hub_skin_json = R"JSON({
                    "schema": "bsx.skin/1",
                    "owner": "skinmod",
                    "enabled": true,
                    "window": {"mode": "hub"},
                    "style": {
                        "window_bg": "#0D1015",
                        "child_bg": "#11151B",
                        "border": "#2A2F38",
                        "accent": "#F04B60",
                        "radius": 2,
                        "border_width": 1,
                        "padding_x": 10,
                        "padding_y": 8,
                        "spacing_x": 6,
                        "spacing_y": 5,
                        "frame_padding_x": 8,
                        "frame_padding_y": 4,
                        "font_scale": 1.15
                    },
                    "widgets": {
                        "checkbox:God Mode": {"label": "Invulnerable", "accent": "#FF2244"},
                        "button:Reset#2": {"hidden": true},
                        "slider:FOV": {"width": 240},
                        "section:Hidden Sec": {"hidden": true},
                        "tab:Hidden Tab": {"hidden": true},
                        "tree:Hidden Tree": {"hidden": true}
                    }
                })JSON";
                CHECK(skin_app.ui_skins.set_skin_json("skinmod", hub_skin_json, 0, false, &serr));
                skin_app.sync_ui_skins_state();

                static int sk_color_bal = 0, sk_color_pushes = 0, sk_var_bal = 0, sk_var_pushes = 0;
                static int sk_sec_bal = 0, sk_tabbar_bal = 0, sk_tabitem_bal = 0, sk_tree_bal = 0;
                static float sk_max_font = 0.0f, sk_last_font = 1.0f;
                static std::vector<float> sk_widths;
                static std::vector<std::string> sk_buttons, sk_checks;
                auto reset_sk_counters = [&]() {
                    sk_color_bal = sk_color_pushes = sk_var_bal = sk_var_pushes = 0;
                    sk_sec_bal = sk_tabbar_bal = sk_tabitem_bal = sk_tree_bal = 0;
                    sk_max_font = 0.0f; sk_last_font = 1.0f;
                    sk_widths.clear(); sk_buttons.clear(); sk_checks.clear();
                };
                WidgetsV1 sk_w = ux_w;
                sk_w.push_style_color = [](int, const float*) { ++sk_color_bal; ++sk_color_pushes; };
                sk_w.pop_style_color = [](int n) { sk_color_bal -= n; };
                sk_w.push_style_var_float = [](int, float) { ++sk_var_bal; ++sk_var_pushes; };
                sk_w.push_style_var_vec2 = [](int, float, float) { ++sk_var_bal; ++sk_var_pushes; };
                sk_w.pop_style_var = [](int n) { sk_var_bal -= n; };
                sk_w.set_window_font_scale = [](float s) { if (s > sk_max_font) sk_max_font = s; sk_last_font = s; };
                sk_w.set_next_item_width = [](float w) { sk_widths.push_back(w); };
                sk_w.collapsing_header = [](const char*, bool) { ++sk_sec_bal; return true; };
                sk_w.section_end = [] { --sk_sec_bal; };
                sk_w.begin_tab_bar = [](const char*) { ++sk_tabbar_bal; return true; };
                sk_w.end_tab_bar = [] { --sk_tabbar_bal; };
                sk_w.begin_tab_item = [](const char*) { ++sk_tabitem_bal; return true; };
                sk_w.end_tab_item = [] { --sk_tabitem_bal; };
                sk_w.tree_node = [](const char*, bool) { ++sk_tree_bal; return true; };
                sk_w.tree_pop = [] { --sk_tree_bal; };
                sk_w.button = [](const char* l) { if (l) sk_buttons.emplace_back(l); return false; };
                sk_w.checkbox = [](const char* l, bool*) { if (l) sk_checks.emplace_back(l); return false; };

                reset_sk_counters();
                contents(skin_app, sk_w);
                CHECK(sk_color_bal == 0 && sk_color_pushes > 0);
                CHECK(sk_var_bal == 0 && sk_var_pushes > 0);
                CHECK(sk_sec_bal == 0 && sk_tabbar_bal == 0 && sk_tabitem_bal == 0 && sk_tree_bal == 0);
                CHECK(std::fabs(sk_max_font - 1.15f) < 0.01f && std::fabs(sk_last_font - 1.0f) < 0.01f);
                CHECK(std::any_of(sk_checks.begin(), sk_checks.end(),
                                  [](const std::string& s) { return s == "Invulnerable##gm"; }));
                CHECK(std::count(sk_buttons.begin(), sk_buttons.end(), std::string("Reset")) == 1);
                CHECK(std::any_of(sk_widths.begin(), sk_widths.end(),
                                  [](float w) { return std::fabs(w - 240.0f) < 0.5f; }));
                CHECK(std::find(sk_buttons.begin(), sk_buttons.end(), "LeakInSec") == sk_buttons.end());
                CHECK(std::find(sk_buttons.begin(), sk_buttons.end(), "LeakInTab") == sk_buttons.end());
                CHECK(std::find(sk_buttons.begin(), sk_buttons.end(), "LeakInTree") == sk_buttons.end());
                CHECK(std::find(sk_buttons.begin(), sk_buttons.end(), "ShownInTab") != sk_buttons.end());
                CHECK(std::find(sk_buttons.begin(), sk_buttons.end(), "AfterContainers") != sk_buttons.end());

                // ReShade record_ui -> replay_ui balances style vars, colors, and font scale
                reset_sk_counters();
                skin_app.structured_ui = true;
                record_ui(skin_app);
                replay_ui(skin_app, sk_w);
                CHECK(sk_color_bal == 0 && sk_color_pushes > 0);
                CHECK(sk_var_bal == 0 && sk_var_pushes > 0);
                CHECK(std::fabs(sk_max_font - 1.15f) < 0.01f && std::fabs(sk_last_font - 1.0f) < 0.01f);

                // Solo window mode pops mod into floating window with overridden geometry, alpha, flags
                const char* solo_skin_json = R"JSON({
                    "schema": "bsx.skin/1",
                    "owner": "skinmod",
                    "enabled": true,
                    "window": {
                        "mode": "solo",
                        "x": 120, "y": 80, "w": 480, "h": 560,
                        "alpha": 0.91,
                        "no_title_bar": true,
                        "resizable": false
                    },
                    "style": {"window_bg": "#0D1015", "radius": 0, "border_width": 1},
                    "widgets": {"section:Hidden Sec": {"hidden": true}}
                })JSON";
                CHECK(skin_app.ui_skins.set_skin_json("skinmod", solo_skin_json, 0, false, &serr));
                skin_app.sync_ui_skins_state();
                CHECK(skin_app.is_owner_solo_effective("skinmod"));

                // Hub no longer renders mod's widgets while in Solo mode
                reset_sk_counters();
                contents(skin_app, sk_w);
                CHECK(std::find(sk_buttons.begin(), sk_buttons.end(), "AfterContainers") == sk_buttons.end());

                // draw_hud_panels_v2 renders Solo window with exact skin geometry and one-shot force flags
                static HudWindowSpec got_spec{};
                got_spec = {};
                reset_sk_counters();
                draw_hud_panels_v2(skin_app, sk_w,
                    [](const HudWindowSpec& spec, float*, float*, float*, float*) -> bool {
                        got_spec = spec;
                        return true;
                    }, [] {});
                CHECK(sk_color_bal == 0 && sk_var_bal == 0 && sk_var_pushes > 0);
                CHECK(std::find(sk_buttons.begin(), sk_buttons.end(), "AfterContainers") != sk_buttons.end());
                CHECK(std::find(sk_buttons.begin(), sk_buttons.end(), "LeakInSec") == sk_buttons.end());
                CHECK(std::fabs(got_spec.x - 120.0f) < 0.5f && std::fabs(got_spec.y - 80.0f) < 0.5f);
                CHECK(std::fabs(got_spec.w - 480.0f) < 0.5f && std::fabs(got_spec.h - 560.0f) < 0.5f);
                CHECK(std::fabs(got_spec.alpha - 0.91f) < 0.01f);
                CHECK(got_spec.no_title_bar && !got_spec.resizable);
                CHECK(got_spec.force_pos && got_spec.force_size);

                // Second frame without revision bump does not force pos/size again
                got_spec = {};
                draw_hud_panels_v2(skin_app, sk_w,
                    [](const HudWindowSpec& spec, float*, float*, float*, float*) -> bool {
                        got_spec = spec;
                        return true;
                    }, [] {});
                CHECK(!got_spec.force_pos && !got_spec.force_size);
            }
            // Skin textures, 9-slice, decorations, widget height, path confinement, replace_default_ui,
            // parse_panels_dump_json, and read_app_bound_widget / write_app_bound_widget
            {
                std::string serr;
                UiSkin rich;
                const char* rich_json = R"JSON({
                    "schema": "bsx.skin/1",
                    "owner": "artmod",
                    "enabled": true,
                    "window": {
                        "mode": "hub",
                        "bg_image": "backdrop.png",
                        "bg_fit": "tile",
                        "bg_opacity": 0.75,
                        "bg_tint": "#FFEEDD",
                        "nine_slice": {"image": "frame.webp", "l": 12, "t": 10, "r": 12, "b": 10, "tint": "#FFFFFFCC"},
                        "header_image": "banner.jpg",
                        "header_height": 64,
                        "replace_default_ui": false
                    },
                    "widgets": {
                        "button:Cast": {"width": 180, "height": 44},
                        "checkbox:God": {"height": 32},
                        "listbox:Items": {"height": 260}
                    },
                    "decorations": [
                        {"id": "bg_art", "kind": "image", "layer": "menu_bg", "anchor": "top_left", "x": 4, "y": 4, "w": 64, "h": 64, "image": "crest.png", "fit": "contain", "opacity": 0.9},
                        {"id": "fg_line", "kind": "line", "layer": "menu_fg", "anchor": "bottom_left", "x": 0, "y": -4, "w": 200, "h": 0, "color": "#F04B60", "border_width": 2},
                        {"id": "hud_xhair", "kind": "crosshair", "layer": "hud", "anchor": "center", "x": 0, "y": 0, "w": 24, "h": 24, "radius": 10, "color": "#00FFAA", "border_color": "#000000", "border_width": 2, "visible_in_gameplay": true, "visible_in_menu": false},
                        {"id": "hud_lbl", "kind": "text", "layer": "hud", "anchor": "top_right", "x": -12, "y": 12, "text": "COMBAT", "font_size": 18, "color": "#FFFFFF"}
                    ]
                })JSON";
                CHECK(parse_ui_skin_json("artmod", rich_json, rich, serr));
                CHECK(rich.window.bg_image == "backdrop.png");
                CHECK(rich.window.bg_fit == UiImageFit::Tile);
                CHECK(rich.window.bg_opacity && std::fabs(*rich.window.bg_opacity - 0.75f) < 0.01f);
                CHECK(rich.window.bg_tint.set);
                CHECK(rich.window.nine_slice.active && rich.window.nine_slice.image == "frame.webp" && rich.window.nine_slice.l == 12.0f);
                CHECK(rich.window.header_image == "banner.jpg");
                CHECK(rich.window.header_height && std::fabs(*rich.window.header_height - 64.0f) < 0.01f);
                CHECK(rich.widgets.at("button:Cast").height && std::fabs(*rich.widgets.at("button:Cast").height - 44.0f) < 0.01f);
                CHECK(rich.widgets.at("checkbox:God").height && std::fabs(*rich.widgets.at("checkbox:God").height - 32.0f) < 0.01f);
                CHECK(rich.widgets.at("listbox:Items").height && std::fabs(*rich.widgets.at("listbox:Items").height - 260.0f) < 0.01f);
                CHECK(rich.decorations.size() == 4);
                CHECK(rich.decorations[2].kind == UiSkinDecoKind::Crosshair && rich.decorations[2].layer == UiSkinDecoLayer::Hud);
                CHECK(rich.decorations[2].visible_in_gameplay && !rich.decorations[2].visible_in_menu);

                // Round-trip serialization preserves all new fields
                const std::string reser = serialize_ui_skin_json(rich);
                UiSkin rt;
                CHECK(parse_ui_skin_json("artmod", reser, rt, serr));
                CHECK(rt.window.bg_image == "backdrop.png" && rt.window.bg_fit == UiImageFit::Tile);
                CHECK(rt.window.nine_slice.active && rt.window.header_image == "banner.jpg");
                CHECK(rt.decorations.size() == 4 && rt.decorations[3].text == "COMBAT");

                // Decorations > 32 rejected
                {
                    std::string too_many = R"({"schema":"bsx.skin/1","owner":"artmod","decorations":[)";
                    for (int di = 0; di < 33; ++di) {
                        if (di > 0) too_many += ",";
                        too_many += R"({"id":"d)" + std::to_string(di) + R"(","kind":"rect","layer":"hud","x":0,"y":0,"w":8,"h":8})";
                    }
                    too_many += "]}";
                    UiSkin bad;
                    CHECK(!parse_ui_skin_json("artmod", too_many, bad, serr));
                }

                // Path confinement checks on skin JSON and resolve_skin_asset_path
                {
                    UiSkin bad;
                    CHECK(!parse_ui_skin_json("artmod", R"({"schema":"bsx.skin/1","owner":"artmod","window":{"bg_image":"../escape.png"}})", bad, serr));
                    CHECK(!parse_ui_skin_json("artmod", R"({"schema":"bsx.skin/1","owner":"artmod","window":{"bg_image":"C:/Windows/win.png"}})", bad, serr));
                    CHECK(!parse_ui_skin_json("artmod", R"({"schema":"bsx.skin/1","owner":"artmod","window":{"bg_image":"\\\\srv\\sh\\x.png"}})", bad, serr));
                    CHECK(!parse_ui_skin_json("artmod", R"({"schema":"bsx.skin/1","owner":"artmod","window":{"bg_image":"assets/other/x.png"}})", bad, serr));
                    CHECK(!parse_ui_skin_json("artmod", R"({"schema":"bsx.skin/1","owner":"artmod","window":{"bg_image":"evil.exe"}})", bad, serr));
                    CHECK(!parse_ui_skin_json("artmod", R"({"schema":"bsx.skin/1","owner":"artmod","window":{"bg_image":"nested/sub.png"}})", bad, serr));

                    namespace fs = std::filesystem;
                    const fs::path sdir = fs::temp_directory_path() / "bsx_skin_asset_confinement_test";
                    std::error_code ec;
                    fs::remove_all(sdir, ec);
                    fs::create_directories(sdir / "assets" / "artmod", ec);
                    const fs::path ok_file = sdir / "assets" / "artmod" / "ok.png";
                    { std::ofstream ofs(ok_file, std::ios::binary); ofs << "PNGDATA"; }
                    const fs::path big_file = sdir / "assets" / "artmod" / "huge.png";
                    {
                        std::ofstream ofs(big_file, std::ios::binary);
                        ofs.seekp(static_cast<std::streamoff>(kMaxAssetFileBytes + 16));
                        ofs.put('\0');
                    }
                    fs::path res_p;
                    std::string perr;
                    CHECK(resolve_skin_asset_path(sdir, "artmod", "ok.png", res_p, &perr));
                    CHECK(resolve_skin_asset_path(sdir, "artmod", "assets/artmod/ok.png", res_p, &perr));
                    CHECK(resolve_skin_asset_path(sdir, "artmod", "new.webp", res_p, &perr));
                    CHECK(!resolve_skin_asset_path(sdir, "artmod", "huge.png", res_p, &perr));
                    CHECK(!resolve_skin_asset_path(sdir, "artmod", "../other/ok.png", res_p, &perr));
                    CHECK(!resolve_skin_asset_path(sdir, "artmod", "assets/other/ok.png", res_p, &perr));
                    CHECK(!resolve_skin_asset_path(sdir, "artmod", "C:/ok.png", res_p, &perr));
                    CHECK(!resolve_skin_asset_path(sdir, "artmod", "\\\\server\\share\\ok.png", res_p, &perr));
                    CHECK(!resolve_skin_asset_path(sdir, "artmod", "bad.dll", res_p, &perr));
                    fs::remove_all(sdir, ec);
                }

                // parse_panels_dump_json + hydrate_app_panels_from_dump + live bind_widget read/write
                {
                    const std::string long_text(200, 'A');
                    std::string big_combo_items;
                    for (int ci = 0; ci < 30; ++ci) {
                        if (ci > 0) big_combo_items += ",";
                        big_combo_items += "\"OptionNumberLongLabel_" + std::to_string(ci) + "\"";
                    }
                    const std::string dump_json = std::string(R"JSON({
                        "ok": true,
                        "source": "static",
                        "panels": [
                            {
                                "panel_id": 77,
                                "owner": "artmod",
                                "title": "Art Mod",
                                "is_hud": false,
                                "hud_solo": false,
                                "hud_hide_when_closed": false,
                                "hud_alpha": 0.8,
                                "hud_x": -1,
                                "hud_y": -1,
                                "hud_w": 0,
                                "hud_h": 0,
                                "hud_flags": 0,
                                "theme_mask": 3,
                                "theme": {"accent": "#F04B60FF", "window_bg": "#0D1015FF"},
                                "widgets": [
                                    {"widget_id": 1, "kind": 3, "kind_name": "checkbox", "key": "checkbox:God", "label": "God##gm", "bool_value": true, "float_value": 0, "min_value": 0, "max_value": 0, "int_value": 0, "text_value": "", "color": "#FFFFFFFF", "flags": 0, "items": []},
                                    {"widget_id": 2, "kind": 4, "kind_name": "slider", "key": "slider:Speed", "label": "Speed", "bool_value": false, "float_value": 1.5, "min_value": 0.5, "max_value": 4.0, "int_value": 0, "text_value": "", "color": "#FFFFFFFF", "flags": 0, "items": []},
                                    {"widget_id": 3, "kind": 2, "kind_name": "button", "key": "button:Cast", "label": "Cast", "bool_value": false, "float_value": 0, "min_value": 0, "max_value": 0, "int_value": 0, "text_value": "", "color": "#FFFFFFFF", "flags": 0, "items": []},
                                    {"widget_id": 4, "kind": 30, "kind_name": "listbox", "key": "listbox:Items", "label": "Items", "bool_value": true, "float_value": 220, "min_value": 0, "max_value": 0, "int_value": 1, "text_value": "", "color": "#FFFFFFFF", "flags": 0, "items": ["Weapons|Sword", "Armor|Helm"]},
                                    {"widget_id": 5, "kind": 7, "kind_name": "combo", "key": "combo:Preset", "label": "Preset", "bool_value": false, "float_value": 0, "min_value": 0, "max_value": 0, "int_value": 2, "text_value": "", "color": "#FFFFFFFF", "flags": 0, "items": [)JSON") + big_combo_items + R"JSON(]},
                                    {"widget_id": 6, "kind": 0, "kind_name": "text", "key": "text:Long", "label": ")JSON" + long_text + R"JSON(", "bool_value": false, "float_value": 0, "min_value": 0, "max_value": 0, "int_value": 0, "text_value": "", "color": "#FFFFFFFF", "flags": 0, "items": []},
                                    {"widget_id": 7, "kind": 13, "kind_name": "color", "key": "color:Tint", "label": "Tint", "bool_value": false, "float_value": 0, "min_value": 0, "max_value": 0, "int_value": 0, "text_value": "", "color": "#336699FF", "flags": 0, "items": []},
                                    {"widget_id": 8, "kind": 8, "kind_name": "input_text", "key": "input_text:Tag", "label": "Tag", "bool_value": true, "float_value": 0, "min_value": 0, "max_value": 0, "int_value": 0, "text_value": "Kliff", "color": "#FFFFFFFF", "flags": 0, "items": []}
                                ]
                            },
                            {
                                "panel_id": 88,
                                "owner": "hudmod",
                                "title": "Mini HUD",
                                "is_hud": true,
                                "hud_solo": true,
                                "hud_hide_when_closed": true,
                                "hud_alpha": 0.6,
                                "hud_x": 40,
                                "hud_y": 50,
                                "hud_w": 240,
                                "hud_h": 120,
                                "hud_flags": 1,
                                "theme_mask": 0,
                                "theme": {},
                                "widgets": [
                                    {"widget_id": 1, "kind_name": "text", "label": "HP: 100"}
                                ]
                            }
                        ]
                    })JSON";

                    std::vector<bsx_lua_ui_panel_v6> parsed_panels;
                    std::map<uint64_t, std::map<uint64_t, std::vector<std::string>>> parsed_lists;
                    std::string perr;
                    CHECK(parse_panels_dump_json(dump_json, parsed_panels, parsed_lists, perr));
                    CHECK(parsed_panels.size() == 2);
                    CHECK(parsed_panels[0].panel_id == 77 && std::string(parsed_panels[0].owner) == "artmod");
                    CHECK((parsed_panels[0].theme_mask & BSX_LUA_UI_THEME_ACCENT) != 0);
                    CHECK((parsed_panels[0].theme_mask & BSX_LUA_UI_THEME_WINDOW_BG) != 0);
                    CHECK(parsed_lists[77][4].size() == 2 && parsed_lists[77][4][0] == "Weapons|Sword");
                    CHECK(parsed_lists[77][5].size() == 30); // overflow combo stored in out_lists
                    CHECK(parsed_lists[77][6].size() == 1 && parsed_lists[77][6][0].size() == 200); // overflow text
                    // HUD panel synthesized BSX_LUA_UI_HUD_CONFIG at index 0
                    CHECK(parsed_panels[1].widget_count == 2);
                    CHECK(parsed_panels[1].widgets[0].kind == BSX_LUA_UI_HUD_CONFIG);
                    CHECK(parsed_panels[1].widgets[0].bool_value == 1);
                    CHECK((parsed_panels[1].widgets[0].int_value & BSX_LUA_UI_HUD_FLAG_SOLO) != 0);
                    CHECK((parsed_panels[1].widgets[0].int_value & BSX_LUA_UI_HUD_FLAG_HIDE_WHEN_CLOSED) != 0);
                    CHECK(std::fabs(parsed_panels[1].hud_width - 240.0f) < 0.5f);

                    // Error & bare-array handling
                    CHECK(!parse_panels_dump_json(R"({"ok":false,"error":"script syntax error"})", parsed_panels, parsed_lists, perr));
                    CHECK(perr == "script syntax error");
                    CHECK(parse_panels_dump_json(R"([{"panel_id":5,"owner":"bare","title":"Bare","widgets":[]}])", parsed_panels, parsed_lists, perr));
                    CHECK(parsed_panels.size() == 1 && parsed_panels[0].panel_id == 5);

                    // Hydrate App + verify read_app_bound_widget / write_app_bound_widget
                    CHECK(parse_panels_dump_json(dump_json, parsed_panels, parsed_lists, perr));
                    auto bapp_ptr = std::make_unique<App>();
                    App& bapp = *bapp_ptr;
                    bapp.open = true;
                    bapp.structured_ui = true;
                    bapp.active_tab = 1;
                    bapp.selected_mod_owner = "artmod";
                    hydrate_app_panels_from_dump(bapp, parsed_panels, parsed_lists);
                    CHECK(bapp.has_hud.load() && bapp.has_solo_hud.load());
                    const auto lb_k = std::make_pair(77ULL, 4ULL);
                    CHECK(bapp.listbox_cache[lb_k].items.size() == 2);
                    CHECK(bapp.listbox_cache[lb_k].categories.size() == 2);

                    BoundWidgetSnapshot snap;
                    CHECK(read_app_bound_widget(bapp, "artmod", "checkbox:God", snap));
                    CHECK(snap.panel_id == 77 && snap.widget_id == 1 && snap.bool_value);
                    CHECK(read_app_bound_widget(bapp, "other", "artmod::slider:Speed", snap));
                    CHECK(std::fabs(snap.float_value - 1.5f) < 0.01f && std::fabs(snap.max_value - 4.0f) < 0.01f);
                    CHECK(read_app_bound_widget(bapp, "artmod", "listbox:Items", snap));
                    CHECK(snap.items.size() == 2 && snap.int_value == 1);
                    CHECK(read_app_bound_widget(bapp, "artmod", "combo:Preset", snap));
                    CHECK(snap.items.size() == 30 && snap.int_value == 2);
                    CHECK(read_app_bound_widget(bapp, "artmod", "input_text:Tag", snap));
                    CHECK(snap.text_value == "Kliff");

                    BoundWidgetWrite wr;
                    wr.field = BoundWidgetWrite::Field::Bool; wr.bool_value = false;
                    CHECK(write_app_bound_widget(bapp, "artmod", "checkbox:God", wr));
                    wr.field = BoundWidgetWrite::Field::Float; wr.float_value = 3.25f;
                    CHECK(write_app_bound_widget(bapp, "artmod", "slider:Speed", wr));
                    wr.field = BoundWidgetWrite::Field::Action;
                    CHECK(write_app_bound_widget(bapp, "artmod", "button:Cast", wr));
                    wr.field = BoundWidgetWrite::Field::Int; wr.int_value = 0;
                    CHECK(write_app_bound_widget(bapp, "artmod", "listbox:Items", wr));
                    wr.field = BoundWidgetWrite::Field::Text; wr.text_value = "Pywel";
                    CHECK(write_app_bound_widget(bapp, "artmod", "input_text:Tag", wr));
                    CHECK(bapp.pending_ui.size() == 5);
                    CHECK(bapp.pending_ui[0].kind == BSX_LUA_UI_CHECKBOX && !bapp.pending_ui[0].bool_value);
                    CHECK(bapp.pending_ui[1].kind == BSX_LUA_UI_SLIDER && std::fabs(bapp.pending_ui[1].float_value - 3.25f) < 0.01f);
                    CHECK(bapp.pending_ui[2].kind == BSX_LUA_UI_BUTTON);
                    CHECK(bapp.pending_ui[3].kind == BSX_LUA_UI_LISTBOX && bapp.pending_ui[3].int_value == 0);
                    CHECK(bapp.pending_ui[4].kind == BSX_LUA_UI_INPUT_TEXT && bapp.pending_ui[4].text_value == "Pywel");
                    // Optimistic write-back updated model
                    CHECK(read_app_bound_widget(bapp, "artmod", "input_text:Tag", snap) && snap.text_value == "Pywel");

                    bapp.model.script_rows.push_back({"artmod", "Art", "on", true, true});
                    CHECK(!write_app_bound_widget(bapp, "artmod", "input_text:Tag", wr));
                    bapp.model.script_rows.pop_back();
                    auto& leading = bapp.model.script_panels.front().widgets[0];
                    const auto original = leading;
                    leading.kind = BSX_LUA_UI_BEGIN_DISABLED;
                    leading.bool_value = 1;
                    CHECK(!write_app_bound_widget(bapp, "artmod", "input_text:Tag", wr));
                    leading = original;
                    CHECK(bapp.pending_ui.size() == 5);

                    // Skin widget height, backdrop, header, decorations callbacks & replace_default_ui
                    CHECK(bapp.ui_skins.set_skin_json("artmod", rich_json, 0, false, &serr));
                    bapp.sync_ui_skins_state();
                    CHECK(bapp.has_skin_hud.load());

                    static int g_btn_sized = 0, g_h_bal = 0, g_h_push = 0, g_bdrop = 0, g_hdr = 0, g_deco_bg = 0, g_deco_fg = 0;
                    static float g_btn_h = 0.0f, g_lb_h = 0.0f;
                    g_btn_sized = g_h_bal = g_h_push = g_bdrop = g_hdr = g_deco_bg = g_deco_fg = 0;
                    g_btn_h = g_lb_h = 0.0f;
                    WidgetsV1 hw{};
                    hw.text = [](const char*) {};
                    hw.separator = [] {};
                    hw.header = [](const char*) { return true; };
                    hw.input = [](char*, size_t) { return false; };
                    hw.button = [](const char*) { return false; };
                    hw.checkbox = [](const char*, bool*) { return false; };
                    hw.slider = [](const char*, float*, float, float) { return false; };
                    hw.push_id = [](int) {};
                    hw.pop_id = [] {};
                    hw.begin_child = [](const char* id, float, float h, bool) {
                        if (id && std::strncmp(id, "##lb_s_", 7) == 0) g_lb_h = h;
                        return true;
                    };
                    hw.end_child = [] {};
                    hw.selectable = [](const char*, bool) { return false; };
                    hw.button_sized = [](const char* lbl, float, float h) {
                        if (lbl && std::strcmp(lbl, "Cast") == 0) { ++g_btn_sized; g_btn_h = h; }
                        return false;
                    };
                    hw.push_item_height = [](float) { ++g_h_bal; ++g_h_push; };
                    hw.pop_item_height = [] { --g_h_bal; };
                    hw.draw_skin_backdrop = [](const UiSkin*) { ++g_bdrop; };
                    hw.draw_skin_header = [](const UiSkin*) { ++g_hdr; return true; };
                    hw.draw_skin_decorations = [](const UiSkin*, UiSkinDecoLayer l) {
                        if (l == UiSkinDecoLayer::MenuBg) ++g_deco_bg;
                        if (l == UiSkinDecoLayer::MenuFg) ++g_deco_fg;
                    };

                    contents(bapp, hw);
                    CHECK(g_btn_sized == 1 && std::fabs(g_btn_h - 44.0f) < 0.5f);
                    CHECK(std::fabs(g_lb_h - 260.0f) < 0.5f);
                    CHECK(g_h_bal == 0 && g_h_push > 0);
                    CHECK(g_bdrop == 1 && g_hdr == 1 && g_deco_bg == 1 && g_deco_fg == 1);

                    // replace_default_ui via CustomUiDoc suppresses artmod's stock panel in Hub
                    const char* cui_rep = R"({"schema":"bsx.ui/1","id":"rep","replace_default_ui":true,"surfaces":[{"id":"s","kind":"window","children":[]}]})";
                    CHECK(bapp.custom_ui.mount_json("artmod", "rep", cui_rep, "", nullptr, nullptr, &serr));
                    CHECK(bapp.is_default_ui_replaced("artmod"));
                    g_btn_sized = 0;
                    contents(bapp, hw);
                    CHECK(g_btn_sized == 0);
                    CHECK(bapp.custom_ui.unmount("artmod", "rep"));
                    CHECK(!bapp.is_default_ui_replaced("artmod"));

                    // replace_default_ui via UiSkinWindow also suppresses stock panel
                    const char* skin_rep = R"({"schema":"bsx.skin/1","owner":"artmod","window":{"replace_default_ui":true}})";
                    CHECK(bapp.ui_skins.set_skin_json("artmod", skin_rep, 0, false, &serr));
                    CHECK(bapp.is_default_ui_replaced("artmod"));
                    g_btn_sized = 0;
                    contents(bapp, hw);
                    CHECK(g_btn_sized == 0);

                    // Solo window default x/y must be computed AFTER applying skin w/h overrides
                    // so wide solo drawers never clip off the right edge of a 1280x720 viewport.
                    {
                        auto sapp_ptr = std::make_unique<App>();
                        App& sapp = *sapp_ptr;
                        sapp.open = true;
                        sapp.last_viewport_w = 1280.0f;
                        sapp.last_viewport_h = 720.0f;
                        sapp.current_ui_scale = 1.0f;
                        hydrate_app_panels_from_dump(sapp, parsed_panels, parsed_lists);
                        const char* wide_solo_skin = R"JSON({
                            "schema": "bsx.skin/1",
                            "owner": "artmod",
                            "enabled": true,
                            "window": {"mode": "solo", "w": 660, "h": 560}
                        })JSON";
                        CHECK(sapp.ui_skins.set_skin_json("artmod", wide_solo_skin, 0, false, &serr));

                        static HudWindowSpec captured_solo{};
                        static bool saw_solo_win = false;
                        saw_solo_win = false;
                        draw_hud_panels_v2(sapp, hw,
                            [](const HudWindowSpec& spec, float* ox, float* oy, float* ow, float* oh) -> bool {
                                if (spec.title && std::strstr(spec.title, "###solo_artmod") != nullptr) {
                                    captured_solo = spec;
                                    saw_solo_win = true;
                                    if (ox) *ox = spec.x;
                                    if (oy) *oy = spec.y;
                                    if (ow) *ow = spec.w;
                                    if (oh) *oh = spec.h;
                                }
                                return false;
                            }, [] {});
                        CHECK(saw_solo_win);
                        CHECK(std::fabs(captured_solo.w - 660.0f) < 0.5f);
                        CHECK(std::fabs(captured_solo.h - 560.0f) < 0.5f);
                        CHECK(std::fabs(captured_solo.x - 596.0f) < 0.5f);
                        CHECK(std::fabs(captured_solo.y - 80.0f) < 0.5f);
                        CHECK(captured_solo.x + captured_solo.w <= 1280.0f);
                        CHECK(captured_solo.force_pos && captured_solo.force_size);

                        // Live reload widening an already-positioned solo drawer also clamps x inside viewport.
                        sapp.hud_positions["solo_artmod.drawer"] = {816.0f, 79.0f};
                        const char* wider_solo_skin = R"JSON({
                            "schema": "bsx.skin/1",
                            "owner": "artmod",
                            "enabled": true,
                            "window": {"mode": "solo", "w": 720, "h": 560}
                        })JSON";
                        CHECK(sapp.ui_skins.set_skin_json("artmod", wider_solo_skin, 0, false, &serr));
                        saw_solo_win = false;
                        draw_hud_panels_v2(sapp, hw,
                            [](const HudWindowSpec& spec, float*, float*, float*, float*) -> bool {
                                if (spec.title && std::strstr(spec.title, "###solo_artmod") != nullptr) {
                                    captured_solo = spec;
                                    saw_solo_win = true;
                                }
                                return false;
                            }, [] {});
                        CHECK(saw_solo_win);
                        CHECK(std::fabs(captured_solo.w - 720.0f) < 0.5f);
                        CHECK(captured_solo.x + captured_solo.w <= 1280.0f + 0.5f);
                        CHECK(captured_solo.force_pos && captured_solo.force_size);
                    }
                }
            }
        }
        const auto root = std::filesystem::u8path(argv[1]); std::filesystem::create_directories(root);
        const auto log = root / "tail.log";
        { std::ofstream out(log, std::ios::binary); out << "first\nsecond\n100% last\n"; }
        CHECK(log_tail(log, 2) == "second\n100% last\n");
        CHECK(log_tail(log, 1) == "100% last\n");
        { std::ofstream out(log, std::ios::binary); out << std::string(300000, 'x') << "\nlast"; }
        CHECK(log_tail(log, 200) == "last");
        CHECK(log_tail(root / "absent.log", 200) == "bsx.log unavailable");
        std::cout << "PASS overlay: queue witnesses, FRAME UI snapshot/replay, config, status model, service boundaries, bounded log tail\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
