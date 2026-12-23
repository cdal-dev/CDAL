// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Offline test of Native World HUD with fake BSX.Overlay.UI/1, BSX.World/1, and BSX.Locale/1 services.
#include "world_hud.cpp"

#include <iostream>
#include <stdexcept>
#include <string>

#define CHECK(expr) do { if (!(expr)) { throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #expr); } } while (false)

namespace {
bool services_enabled = false;
bool locale_enabled = false;
uint64_t next_wid = 1;
uint64_t next_panel = 42;
uint64_t created_panel = 0;
int remove_count = 0;
bool panel_removed = false;
std::string last_status;
std::string last_panel_title;
std::string last_heal_button;
std::string last_pos_text, last_hp_text, last_env_text, last_feedback;
bool stat_error = false;
int64_t hp_max = 300000;
float last_hp_frac = -1.0f;
uint64_t heal_wid = 0;
bsx_overlay_ui_action_fn heal_cb = nullptr;
void* heal_user = nullptr;
int64_t queued_heal_delta = 0;
bsx_event_fn sub_fns[32]{};

uint64_t fake_locale_rev = 1;
std::string fake_locale_code = "ENG";

bsx_result fk_create_panel(void*, const char*, const char* title, uint64_t* out) {
    created_panel = next_panel++;
    last_panel_title = title ? title : "";
    panel_removed = false;
    *out = created_panel;
    return BSX_OK;
}
bsx_result fk_remove_panel(void*, uint64_t pid) {
    CHECK(pid == created_panel);
    panel_removed = true;
    ++remove_count;
    return BSX_OK;
}
bsx_result fk_clear_panel(void*, uint64_t) { return BSX_OK; }
bsx_result fk_add_text(void*, uint64_t, const char*, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_add_sep(void*, uint64_t, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_add_same(void*, uint64_t, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_add_prog(void*, uint64_t, float, const char*, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_add_btn(void*, uint64_t, const char* label, bsx_overlay_ui_action_fn cb, void* u, uint64_t* out) {
    heal_wid = next_wid++;
    heal_cb = cb;
    heal_user = u;
    last_heal_button = label ? label : "";
    *out = heal_wid;
    return BSX_OK;
}
bsx_result fk_add_chk(void*, uint64_t, const char*, uint8_t, bsx_overlay_ui_action_fn, void*, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_add_sld(void*, uint64_t, const char*, float, float, float, bsx_overlay_ui_action_fn, void*, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_add_cmb(void*, uint64_t, const char*, const char*, int32_t, bsx_overlay_ui_action_fn, void*, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_add_inp(void*, uint64_t, const char*, const char*, bsx_overlay_ui_action_fn, void*, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_add_sec(void*, uint64_t, const char*, uint8_t, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_end_sec(void*, uint64_t, uint64_t* out) { *out = next_wid++; return BSX_OK; }
bsx_result fk_set_text(void*, uint64_t, uint64_t wid, const char* text) {
    if (wid == g_pos_widget) last_pos_text = text ? text : "";
    else if (wid == g_hp_widget) last_hp_text = text ? text : "";
    else if (wid == g_env_widget) last_env_text = text ? text : "";
    else if (wid == g_feedback_widget) last_feedback = text ? text : "";
    return BSX_OK;
}
bsx_result fk_set_value(void*, uint64_t, uint64_t wid, uint8_t, float f, int32_t) {
    if (wid == g_hp_widget) last_hp_frac = f;
    return BSX_OK;
}

bsx_overlay_ui_service_v1 fake_ui{
    sizeof(bsx_overlay_ui_service_v1), 1, nullptr,
    fk_create_panel, fk_remove_panel, fk_clear_panel,
    fk_add_text, fk_add_sep, fk_add_same, fk_add_prog,
    fk_add_btn, fk_add_chk, fk_add_sld, fk_add_cmb, fk_add_inp,
    fk_add_sec, fk_end_sec, fk_set_text, fk_set_value
};

bsx_result fk_player_state(void*, bsx_world_player_state_v1* out, char*, size_t) {
    out->world_ready = 1;
    out->has_position = 1;
    out->position[0] = 100.0; out->position[1] = 20.0; out->position[2] = -30.0;
    out->has_yaw = 1; out->yaw_deg = 90.0;
    out->in_town = 1;
    out->actor_total_count = 16;
    out->has_character_row = 1; out->character_row = 5;
    return BSX_OK;
}
bsx_result fk_read_stat(void*, uint64_t, uint32_t sid, bsx_world_stat_v1* out, char*, size_t) {
    out->stat_id = sid;
    out->current = 150000;
    out->max = hp_max;
    return stat_error ? BSX_E_UNAVAILABLE : BSX_OK;
}
bsx_result fk_queue_stat_add(void*, uint32_t sid, int64_t delta, char*, size_t) {
    CHECK(sid == 0);
    queued_heal_delta = delta;
    return BSX_OK;
}

bsx_world_service_v1 fake_world{
    offsetof(bsx_world_service_v1, raycast), 1, nullptr,  // BSX before the raycast was added
    fk_player_state, nullptr, nullptr, fk_read_stat, fk_queue_stat_add,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr
};

uint64_t fk_locale_revision(void*) { return fake_locale_rev; }
bsx_result fk_locale_snapshot(void*, bsx_locale_snapshot_v1* out) {
    if (!out || out->struct_size < sizeof(*out)) return BSX_E_ARGS;
    out->api_version = BSX_LOCALE_VERSION;
    out->revision = fake_locale_rev;
    out->source = BSX_LOCALE_SOURCE_OVERRIDE;
    out->flags = fake_locale_code == "ARA" ? BSX_LOCALE_FLAG_RTL : 0u;
    std::snprintf(out->code, sizeof(out->code), "%s", fake_locale_code.c_str());
    std::snprintf(out->native_name, sizeof(out->native_name), "%s", fake_locale_code.c_str());
    std::snprintf(out->game_code, sizeof(out->game_code), "ENG");
    std::snprintf(out->override_code, sizeof(out->override_code), "%s", fake_locale_code.c_str());
    return BSX_OK;
}
bsx_result fk_locale_refresh(void*) { return BSX_OK; }
uint32_t fk_locale_count(void*) { return 15u; }
bsx_result fk_locale_at(void*, uint32_t, bsx_locale_info_v1*) { return BSX_E_NOT_FOUND; }

bsx_locale_service_v1 fake_locale{
    sizeof(bsx_locale_service_v1), BSX_LOCALE_VERSION, nullptr,
    fk_locale_revision, fk_locale_snapshot, fk_locale_refresh,
    fk_locale_count, fk_locale_at
};

void verify_all_15_tables() {
    const char* const expected[15] = {
        "ENG", "GER", "FRE", "SPA-ES", "SPA-MX", "ITA", "POL", "POR-BR",
        "RUS", "TUR", "JPN", "KOR", "ZHO-CN", "ZHO-TW", "ARA"
    };
    for (int i = 0; i < 15; ++i) {
        const auto& s = kStrings[i];
        CHECK(std::strcmp(s.code, expected[i]) == 0);
        CHECK(strings_for_code(expected[i]) == &s);
        const char* fields[] = {
            s.title, s.pos, s.waiting, s.unavailable, s.yaw, s.hp, s.actors, s.zone, s.row,
            s.zone_town, s.zone_safe, s.zone_combat, s.zone_open, s.heal_button,
            s.hp_read_err, s.hp_full, s.heal_queued, s.heal_blocked
        };
        for (const char* f : fields) {
            CHECK(f && f[0] != '\0' && std::strlen(f) < BSX_OVERLAY_UI_MAX_TEXT);
        }
    }
    CHECK(strings_for_code("UNKNOWN") == &kStrings[0]);
}
} // namespace

int main() {
    try {
        verify_all_15_tables();

        const auto* info = bsx_plugin_query();
        CHECK(info && info->min_api_version == 3 && std::string(info->name) == "Native World HUD");

        bsx_interface api{};
        api.struct_size = sizeof(api);
        api.api_version = BSX_API_VERSION;
        api.bsx_version = "0.6.0";
        api.self = reinterpret_cast<bsx_plugin*>(1);
        api.log = [](bsx_plugin*, bsx_log_level, const char*) {};
        api.subscribe = [](bsx_plugin*, uint32_t ev, bsx_event_fn fn, void*) -> bsx_result {
            if (ev < 32) sub_fns[ev] = fn;
            return BSX_OK;
        };
        api.set_status = [](bsx_plugin*, const char* s) { last_status = s ? s : ""; };
        api.get_service = [](const char* name) -> void* {
            if (locale_enabled && std::strcmp(name, BSX_LOCALE_SERVICE_V1) == 0) return &fake_locale;
            if (!services_enabled) return nullptr;
            if (std::strcmp(name, BSX_OVERLAY_UI_SERVICE_V1) == 0) return &fake_ui;
            if (std::strcmp(name, BSX_WORLD_SERVICE_V1) == 0) return &fake_world;
            return nullptr;
        };

        // 1. Loads cleanly without BSX.Locale/1 (older BSX.asi) and falls back to ENG.
        services_enabled = false;
        locale_enabled = false;
        CHECK(bsx_plugin_load(&api) == 1);
        CHECK(created_panel == 0 && last_status.find("waiting:") != std::string::npos);

        services_enabled = true;
        sub_fns[BSX_EVENT_PLUGINS_LOADED](BSX_EVENT_PLUGINS_LOADED, nullptr, nullptr);
        CHECK(created_panel == 42 && heal_cb != nullptr && last_status == "on: overlay panel + world service");
        CHECK(last_panel_title == "Native World HUD" && last_heal_button == "Full Heal (Native)");

        bsx_frame_event fe{sizeof(fe), 1};
        sub_fns[BSX_EVENT_FRAME](BSX_EVENT_FRAME, &fe, nullptr);
        CHECK(last_pos_text == "Pos: (100.0, 20.0, -30.0) yaw=90");
        CHECK(last_hp_text == "HP: 150000 / 300000" && last_hp_frac > 0.49f && last_hp_frac < 0.51f);
        CHECK(last_env_text == "Actors: 16 | Zone: town | Row: 5");

        heal_cb(created_panel, heal_wid, BSX_OVERLAY_UI_BUTTON, 0, 0.0f, 0, nullptr, heal_user);
        CHECK(queued_heal_delta == 150000);
        refresh_hud();
        CHECK(last_feedback == g_strings->heal_queued);
        CHECK(last_env_text == "Actors: 16 | Zone: town | Row: 5");
        stat_error = true;
        refresh_hud();
        CHECK(last_hp_frac == 0.0f && last_hp_text == "HP: -- / --");
        stat_error = false;
        refresh_hud();
        CHECK(last_hp_frac == 0.5f);
        hp_max = 0;
        refresh_hud();
        CHECK(last_hp_frac == 0.0f && last_hp_text == "HP: -- / --");
        hp_max = 300000;
        sub_fns[BSX_EVENT_TITLE_SCREEN](BSX_EVENT_TITLE_SCREEN, nullptr, nullptr);
        CHECK(last_feedback.empty());

        bsx_plugin_unload();
        CHECK(panel_removed);

        // 2. Live switching with BSX.Locale/1: startup in GER, live switch on FRAME to JPN, ARA, and fallback ENG.
        locale_enabled = true;
        fake_locale_rev = 1;
        fake_locale_code = "GER";
        remove_count = 0;
        CHECK(bsx_plugin_load(&api) == 1);
        CHECK(last_panel_title == "Natives Welt-HUD" && last_heal_button == "Vollheilung (Nativ)");

        fe.frame = 1;
        sub_fns[BSX_EVENT_FRAME](BSX_EVENT_FRAME, &fe, nullptr);
        CHECK(last_hp_text == "LP: 150000 / 300000");
        CHECK(last_env_text == "Akteure: 16 | Zone: Stadt | Zeile: 5");

        // Switch live to JPN on frame 2 (not a multiple of 30) -> rebuilds panel and refreshes HUD immediately.
        const uint64_t panel_before = created_panel;
        fake_locale_code = "JPN";
        ++fake_locale_rev;
        fe.frame = 2;
        sub_fns[BSX_EVENT_FRAME](BSX_EVENT_FRAME, &fe, nullptr);
        CHECK(remove_count == 1 && created_panel != panel_before);
        CHECK(last_panel_title == "\xE3\x83\x8D\xE3\x82\xA4\xE3\x83\x86\xE3\x82\xA3\xE3\x83\x96\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89 HUD");
        CHECK(last_heal_button == "\xE5\xAE\x8C\xE5\x85\xA8\xE5\x9B\x9E\xE5\xBE\xA9 (Native)");
        CHECK(last_env_text.find("\xE8\xA1\x97") != std::string::npos);

        // Switch live to ARA -> rebuilds panel with Arabic strings.
        fake_locale_code = "ARA";
        ++fake_locale_rev;
        fe.frame = 3;
        sub_fns[BSX_EVENT_FRAME](BSX_EVENT_FRAME, &fe, nullptr);
        CHECK(remove_count == 2);
        CHECK(last_panel_title == "\xD9\x88\xD8\xA7\xD8\xAC\xD9\x87\xD8\xA9 \xD8\xA7\xD9\x84\xD8\xB9\xD8\xA7\xD9\x84\xD9\x85 HUD");

        // Unknown code falls back to ENG cleanly.
        fake_locale_code = "BOGUS";
        ++fake_locale_rev;
        fe.frame = 4;
        sub_fns[BSX_EVENT_FRAME](BSX_EVENT_FRAME, &fe, nullptr);
        CHECK(remove_count == 3 && last_panel_title == "Native World HUD");

        bsx_plugin_unload();
        CHECK(panel_removed);
        std::cout << "PASS world_hud: service binding, FRAME snapshot updates, 15-language BSX.Locale/1 live switch, fallback, unload cleanup\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
}
