// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
struct FakeLocaleService {
    std::string code = "ENG";
    uint32_t source = BSX_LOCALE_SOURCE_GAME;
    uint64_t rev = 1;
    bsx_locale_service_v1 api{};

    FakeLocaleService(std::string initial_code = "ENG", uint32_t initial_source = BSX_LOCALE_SOURCE_GAME)
        : code(std::move(initial_code)), source(initial_source) {
        api = bsx_locale_service_v1{
            sizeof(bsx_locale_service_v1),
            BSX_LOCALE_VERSION,
            this,
            [](void* ctx) -> uint64_t {
                return ctx ? static_cast<const FakeLocaleService*>(ctx)->rev : 0;
            },
            [](void* ctx, bsx_locale_snapshot_v1* out) -> bsx_result {
                if (!ctx || !out || out->struct_size < sizeof(bsx_locale_snapshot_v1)) return BSX_E_ARGS;
                const auto& self = *static_cast<const FakeLocaleService*>(ctx);
                const auto* canon = find_canonical_language(self.code);
                const char* c = canon ? canon->code : "ENG";
                const char* n = canon ? canon->native_name : "English";
                auto copy_z = [](auto& dst, const char* src) {
                    const std::size_t len = src ? std::strlen(src) : 0u;
                    const std::size_t n = (std::min)(len, sizeof(dst) - 1u);
                    if (n) std::memcpy(dst, src, n);
                    dst[n] = 0;
                };
                out->api_version = BSX_LOCALE_VERSION;
                out->revision = self.rev;
                out->source = self.source;
                out->flags = (canon && canon->is_rtl) ? BSX_LOCALE_FLAG_RTL : 0u;
                copy_z(out->code, c);
                copy_z(out->native_name, n);
                copy_z(out->game_code, c);
                copy_z(out->override_code, self.source == BSX_LOCALE_SOURCE_OVERRIDE ? c : "auto");
                return BSX_OK;
            },
            [](void*) -> bsx_result { return BSX_OK; },
            [](void*) -> uint32_t { return static_cast<uint32_t>(kCanonicalLanguageCount); },
            [](void*, uint32_t idx, bsx_locale_info_v1* out) -> bsx_result {
                if (!out || out->struct_size < sizeof(bsx_locale_info_v1)) return BSX_E_ARGS;
                if (idx >= kCanonicalLanguageCount) return BSX_E_NOT_FOUND;
                const auto& lang = canonical_languages()[idx];
                auto copy_z = [](auto& dst, const char* src) {
                    const std::size_t len = src ? std::strlen(src) : 0u;
                    const std::size_t n = (std::min)(len, sizeof(dst) - 1u);
                    if (n) std::memcpy(dst, src, n);
                    dst[n] = 0;
                };
                out->flags = lang.is_rtl ? BSX_LOCALE_FLAG_RTL : 0u;
                copy_z(out->code, lang.code);
                copy_z(out->native_name, lang.native_name);
                return BSX_OK;
            }
        };
    }

    void attach(Fake& fake) {
        fake.services[BSX_LOCALE_SERVICE_V1] = &api;
    }

    void set(std::string next_code, uint32_t next_source = BSX_LOCALE_SOURCE_OVERRIDE) {
        code = std::move(next_code);
        source = next_source;
        ++rev;
    }
};

std::vector<std::string> read_v5_list_items(const bsx_lua_ui_service_v5* svc, uint64_t panel_id, uint64_t widget_id) {
    uint32_t ver = 0;
    size_t needed = 0;
    CHECK(svc->copy_list_items(svc->context, panel_id, widget_id, &ver, nullptr, 0, &needed) == 1);
    CHECK(ver >= 1 && needed >= 2);
    std::string buf(needed, '\0');
    CHECK(svc->copy_list_items(svc->context, panel_id, widget_id, &ver, buf.data(), buf.size(), &needed) == 1);
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos < needed) {
        const std::size_t end = buf.find('\0', pos);
        if (end == std::string::npos || end == pos) break;
        out.push_back(buf.substr(pos, end - pos));
        pos = end + 1;
    }
    return out;
}

void i18n_tests(const fs::path& root) {
    // 1. Default ENG fallback when BSX.Locale/1 is absent, missing locales/ folder tolerance, and inline tables.
    {
        const auto dir = root / "default_no_service";
        script(dir, "noloc", R"lua(
            local code, info = bsx.i18n.language()
            assert(code == "ENG")
            assert(info.code == "ENG" and info.native_name == "English" and info.source == "default" and info.is_rtl == false)
            assert(bsx.i18n.is_rtl() == false)
            local all = bsx.i18n.languages()
            assert(#all == 15)
            assert(all[1].code == "ENG" and all[15].code == "ARA" and all[15].is_rtl == true)

            -- Missing locales/ folder on Safe script must not throw.
            local T = bsx.i18n.load()
            assert(T("missing.key") == "missing.key")
            assert(T("missing.key", "Fallback Text") == "Fallback Text")
            assert(T("missing.key", { n = 42 }, "Count: {n}") == "Count: 42")
            assert(T.t("missing.key", "DotFallback") == "DotFallback")
            assert(T:t("missing.key", "ColonFallback") == "ColonFallback")
            assert(T.language() == "ENG")
            assert(T.is_rtl() == false)
            assert(bsx.i18n.t("missing.key", "GlobalFallback") == "GlobalFallback")

            local inline_t = bsx.i18n.load({
                ENG = { hello = "Hello {user}!", only_en = "English Only" },
                GER = { hello = "Hallo {user}!" },
            })
            assert(inline_t("hello", { user = "Kliff" }) == "Hello Kliff!")
            assert(inline_t("only_en") == "English Only")
            local arr = inline_t.list({ "hello", "only_en" }, { user = "Ada" })
            assert(#arr == 2 and arr[1] == "Hello Ada!" and arr[2] == "English Only")
            bsx.log("I18N_DEFAULT_OK")
        )lua", R"({"name":"NoLoc","version":"1","lua_api":4})");

        Fake fake;
        Host host(fake.api, dir);
        CHECK(host.start());
        fake.frame(1);
        on(host, 1);
        CHECK(fake.logged("I18N_DEFAULT_OK"));
    }

    // 2. Live BSX.Locale/1 switching BEFORE world_ready, folder auto-reload, SPA-MX -> SPA-ES -> ENG fallback,
    //    BOM + @source metadata, _mod_name in BSX.Lua.Status/1 (including data_only packs), and handle cancel.
    {
        const auto dir = root / "live_switch";
        script(dir, "locmod", R"lua(
            local T = bsx.i18n.load()
            local c0, info0 = bsx.i18n.language()
            bsx.log("INIT:" .. c0 .. ":" .. info0.source .. ":" .. T("greet", { name = "Kliff" }) .. ":" .. T("en_only"))

            local h1 = bsx.on("language_changed", function(ev)
                bsx.log("EV1:" .. ev.previous .. "->" .. ev.language .. ":" .. ev.source .. ":" .. tostring(ev.is_rtl) .. ":" .. T("greet", { name = "Kliff" }) .. ":" .. T("es_shared"))
            end)
            local h2
            h2 = bsx.i18n.on_change(function(ev)
                bsx.log("EV2:" .. ev.language)
                h2:cancel()
            end)
            assert(h1 and h2)
        )lua", R"({"name":"Loc Mod","version":"1.0","lua_api":4})");

        // UTF-8 BOM + @source metadata in ENG.json
        put(dir / "locmod/locales/ENG.json",
            "\xEF\xBB\xBF{\"@source\":{\"greet\":\"12345678\"},\"_mod_name\":\"Loc Mod EN\",\"greet\":\"Hello {name}\",\"es_shared\":\"Shared EN\",\"en_only\":\"Only EN\"}");
        put(dir / "locmod/locales/GER.json",
            "{\"_mod_name\":\"Loc Mod DE\",\"greet\":\"Hallo {name}\",\"es_shared\":\"Geteilt DE\"}");
        put(dir / "locmod/locales/SPA-ES.json",
            "{\"_mod_name\":\"Loc Mod ES\",\"greet\":\"Hola ES {name}\",\"es_shared\":\"Compartido ES\"}");
        put(dir / "locmod/locales/SPA-MX.json",
            "{\"_mod_name\":\"Loc Mod MX\",\"greet\":\"Hola MX {name}\"}");
        put(dir / "locmod/locales/ARA.json",
            "{\"_mod_name\":\"Loc Mod AR\",\"greet\":\"\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 {name}\"}");

        // data_only pack with _mod_name localization
        put(dir / "datapack/script.json", R"({"name":"Data Pack","version":"1.0","lua_api":5,"changes":true,"data_only":true})");
        put(dir / "datapack/tweaks.json", R"({"schema_version":1,"items":{}})");
        put(dir / "datapack/locales/ENG.json", R"({"_mod_name":"Balance Pack EN"})");
        put(dir / "datapack/locales/GER.json", R"({"_mod_name":"Balance Pack DE"})");

        const auto dp_digest = changes_fingerprint(Directory(dir / "datapack").changes_snapshot());
        FakeLocaleService loc("GER", BSX_LOCALE_SOURCE_GAME);
        Fake fake;
        loc.attach(fake);
        fake.settings["Changes/datapack"] = 1;
        fake.strings["Changes.SHA256/datapack"] = dp_digest;
        Host host(fake.api, dir);
        CHECK(host.start());
        // Notice: NO WORLD_READY sent! Poll must work unconditionally on FRAME.
        fake.frame(1);
        on(host, 2);
        CHECK(fake.logged("INIT:GER:game:Hallo Kliff:Only EN"));

        auto* status_svc = host.script_status_service();
        CHECK(status_svc != nullptr);
        auto find_row_name = [&](const char* file_key) -> std::string {
            uint32_t n = 0;
            CHECK(status_svc->count(status_svc->context, &n) == BSX_OK);
            for (uint32_t i = 0; i < n; ++i) {
                bsx_status_row_v1 row{};
                CHECK(status_svc->at(status_svc->context, i, &row) == BSX_OK);
                if (std::string(row.file) == file_key) return row.name;
            }
            return {};
        };
        CHECK(find_row_name("scripts/locmod") == "Loc Mod DE");
        CHECK(find_row_name("scripts/datapack") == "Balance Pack DE");

        // Switch to SPA-MX: must inherit es_shared from SPA-ES and en_only from ENG!
        loc.set("SPA-MX", BSX_LOCALE_SOURCE_OVERRIDE);
        fake.frame(2);
        CHECK(fake.logged("EV1:GER->SPA-MX:override:false:Hola MX Kliff:Compartido ES"));
        CHECK(fake.logged("EV2:SPA-MX"));
        CHECK(find_row_name("scripts/locmod") == "Loc Mod MX");
        CHECK(find_row_name("scripts/datapack") == "Balance Pack EN");

        // Switch to ARA: h2 was cancelled, h1 fires with is_rtl=true.
        loc.set("ARA", BSX_LOCALE_SOURCE_OVERRIDE);
        fake.frame(3);
        CHECK(fake.logged("EV1:SPA-MX->ARA:override:true:\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 Kliff:Shared EN"));
        CHECK(!fake.logged("EV2:ARA"));
        CHECK(find_row_name("scripts/locmod") == "Loc Mod AR");
    }

    // 3. Snapshot TOCTOU isolation for approved changes:true script.
    {
        const auto dir = root / "snapshot_isolation";
        script(dir, "chgmod", R"lua(
            local T = bsx.i18n.load()
            bsx.on("language_changed", function()
                bsx.log("SNAP_GER:" .. T("msg"))
            end)
        )lua", R"({"name":"ChgMod","version":"1","lua_api":4,"changes":true})");
        put(dir / "chgmod/locales/ENG.json", R"({"msg":"Original EN"})");
        put(dir / "chgmod/locales/GER.json", R"({"msg":"Approved DE"})");

        const auto digest = changes_fingerprint(Directory(dir / "chgmod").changes_snapshot());
        FakeLocaleService loc("ENG", BSX_LOCALE_SOURCE_GAME);
        Fake fake;
        loc.attach(fake);
        fake.settings["Changes/chgmod"] = 1;
        fake.strings["Changes.SHA256/chgmod"] = digest;

        Host host(fake.api, dir);
        CHECK(host.start());
        fake.frame(1);
        on(host, 1);

        // Tamper with GER.json on disk AFTER approval snapshot was taken.
        put(dir / "chgmod/locales/GER.json", R"({"msg":"Tampered Disk DE"})");
        loc.set("GER", BSX_LOCALE_SOURCE_OVERRIDE);
        fake.frame(2);
        CHECK(fake.logged("SNAP_GER:Approved DE"));
        CHECK(!fake.logged("Tampered Disk DE"));
    }

    // 4. bsx.ui live refresh (set_title, set_items on table, overflow tooltip/text/colored_text/combo),
    //    bsx.ui.mcm live builder-function rebuild + localized built-in buttons, and CJK measure_text.
    {
        const auto dir = root / "ui_live_and_overflow";
        script(dir, "uimod", R"lua(
            local T = bsx.i18n.load({
                ENG = { title = "Panel EN", tip = "Line1\nLine2 " .. string.rep("E", 160), col1 = "Key", col2 = "Value" },
                GER = { title = "Panel DE", tip = "Zeile1\nZeile2 " .. string.rep("G", 160), col1 = "Schluessel", col2 = "Wert" },
            })
            local p = bsx.ui.panel(T("title"))
            local long_txt = string.rep("T", 200)
            local tid = p:text(long_txt)
            local ctid = p:colored_text(string.rep("C", 180), "#FFAA00FF")
            local tip_id = p:tooltip(T("tip"))

            -- Overflow combo (>254B, <=2048B)
            local big_items = {}
            for i = 1, 10 do big_items[i] = string.format("Item_%02d_%s", i, string.rep("X", 30)) end
            local cid = p:combo("BigCombo", big_items, 1, function(idx, item)
                bsx.log("OVERFLOW_COMBO:" .. tostring(idx) .. ":" .. tostring(item))
            end)

            -- Table headers updated via set_items (including >254B overflow)
            local tbl_id = p:begin_table("Stats", 2, { T("col1"), T("col2") })
            p:end_table()

            -- Check >512B text rejected cleanly
            assert(not pcall(p.text, p, string.rep("Z", 513)))
            assert(not pcall(p.tooltip, p, string.rep("Z", 513)))

            -- CJK measure_text wider than equal-char ASCII
            local m_ascii = bsx.draw.measure_text("ABC", 1.0, "default")
            local m_cjk = bsx.draw.measure_text("\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", 1.0, "default")
            assert(m_cjk.w > m_ascii.w * 1.4, "CJK measure_text must be wider than ASCII")

            -- MCM live builder-function form
            local mcm = bsx.ui.mcm(function()
                local lang = bsx.i18n.language()
                return {
                    title = lang == "GER" and "MCM DE" or "MCM EN",
                    section = "Main",
                }, {
                    { type = "checkbox", key = "Flag", label = lang == "GER" and "Aktiv" or "Active", default = false },
                }
            end)
            assert(mcm.set("Flag", true) == true)

            bsx.on("language_changed", function()
                assert(p:set_title(T("title")) == true)
                assert(p:set_text(tip_id, T("tip")) == true)
                assert(p:set_text(tid, string.rep("U", 190)) == true)
                assert(not pcall(p.set_items, p, tbl_id, { "A", "B", "C" }))
                assert(p:set_items(tbl_id, { string.rep("P", 127), string.rep("Q", 127) }) == true)
                assert(mcm.get("Flag") == true)
                bsx.log("UI_SWITCH_DONE")
            end)
            bsx.log("UI_INIT_DONE")
        )lua", R"({"name":"UiMod","version":"1","lua_api":4,"uses":["ui"]})");

        FakeLocaleService loc("ENG", BSX_LOCALE_SOURCE_GAME);
        Fake fake;
        loc.attach(fake);
        Host host(fake.api, dir);
        CHECK(host.start());
        fake.frame(1);
        on(host, 1);
        CHECK(fake.logged("UI_INIT_DONE"));

        auto* svc5 = host.ui_v5_service();
        CHECK(svc5 != nullptr);
        std::vector<bsx_lua_ui_panel_v5> snap(BSX_LUA_UI_V5_MAX_PANELS);
        CHECK(svc5->snapshot(svc5->context, snap.data(), snap.size()) == 2);
        CHECK(std::string(snap[0].title) == "Panel EN");
        CHECK(std::string(snap[1].title) == "MCM EN");

        // Verify overflow TEXT, COLORED_TEXT, TOOLTIP, and COMBO via read_listbox
        const auto& p0 = snap[0];
        uint64_t combo_wid = 0, tip_wid = 0, text_wid = 0;
        for (uint32_t i = 0; i < p0.widget_count; ++i) {
            const auto& w = p0.widgets[i];
            if (w.kind == BSX_LUA_UI_TEXT) {
                text_wid = w.widget_id;
                CHECK(std::strlen(w.label) == 127 && w.list_count == 1);
                const auto items = read_v5_list_items(svc5, p0.panel_id, w.widget_id);
                CHECK(items.size() == 1 && items[0] == std::string(200, 'T'));
            } else if (w.kind == BSX_LUA_UI_COLORED_TEXT) {
                CHECK(std::strlen(w.label) == 127 && w.list_count == 1);
                const auto items = read_v5_list_items(svc5, p0.panel_id, w.widget_id);
                CHECK(items.size() == 1 && items[0] == std::string(180, 'C'));
            } else if (w.kind == BSX_LUA_UI_TOOLTIP) {
                tip_wid = w.widget_id;
                CHECK(std::string(w.label).find('\n') == std::string::npos);
                CHECK(w.list_count == 1);
                const auto items = read_v5_list_items(svc5, p0.panel_id, w.widget_id);
                CHECK(items.size() == 1 && items[0].rfind("Line1\nLine2 ", 0) == 0 && items[0].size() == 172);
            } else if (w.kind == BSX_LUA_UI_COMBO) {
                combo_wid = w.widget_id;
                CHECK(w.list_count == 10);
                const auto items = read_v5_list_items(svc5, p0.panel_id, w.widget_id);
                CHECK(items.size() == 10 && items[9].rfind("Item_10_", 0) == 0);
            }
        }
        CHECK(combo_wid != 0 && tip_wid != 0 && text_wid != 0);

        // Click item #10 (index 9, past the 254B items_nul prefix!) and verify full item delivered to Lua!
        CHECK(svc5->submit_action(svc5->context, p0.panel_id, combo_wid, BSX_LUA_UI_COMBO, 0, 0.0f, 9, nullptr, nullptr) == 1);
        fake.frame(2);
        CHECK(fake.logged("OVERFLOW_COMBO:10:Item_10_" + std::string(30, 'X')));

        // Switch language to GER: verify set_title, updated overflow tooltip/text/table, and MCM auto-rebuild!
        loc.set("GER", BSX_LOCALE_SOURCE_OVERRIDE);
        fake.frame(3);
        CHECK(fake.logged("UI_SWITCH_DONE"));

        CHECK(svc5->snapshot(svc5->context, snap.data(), snap.size()) == 2);
        CHECK(std::string(snap[0].title) == "Panel DE");
        CHECK(std::string(snap[1].title) == "MCM DE");

        // Verify overflow table headers updated via set_items
        bool saw_tbl = false;
        for (uint32_t i = 0; i < snap[0].widget_count; ++i) {
            const auto& w = snap[0].widgets[i];
            if (w.kind == BSX_LUA_UI_BEGIN_TABLE) {
                saw_tbl = true;
                CHECK(w.list_count == 2);
                const auto hdrs = read_v5_list_items(svc5, snap[0].panel_id, w.widget_id);
                CHECK(hdrs.size() == 2 && hdrs[0] == std::string(127, 'P') && hdrs[1] == std::string(127, 'Q'));
            }
        }
        CHECK(saw_tbl);

        // Verify MCM panel rebuilt with German labels + localized Reset/Save buttons and preserved Flag=true
        bool saw_aktiv = false, saw_de_reset = false, saw_de_save = false;
        for (uint32_t i = 0; i < snap[1].widget_count; ++i) {
            const auto& w = snap[1].widgets[i];
            if (w.kind == BSX_LUA_UI_CHECKBOX && std::string(w.label) == "Aktiv" && w.bool_value == 1) saw_aktiv = true;
            if (w.kind == BSX_LUA_UI_BUTTON && std::string(w.label) == "Standardwerte") saw_de_reset = true;
            if (w.kind == BSX_LUA_UI_BUTTON && std::string(w.label) == "INI speichern") saw_de_save = true;
        }
        CHECK(saw_aktiv && saw_de_reset && saw_de_save);
    }
    // 5. Folder-mode catalog deduplication and 16-catalog cap on distinct loads
    {
        const auto dir = root / "folder_dedup_limit";
        script(dir, "dedupmod", R"lua(
            local T = bsx.i18n.load()
            assert(T("msg") == "EN msg")
            for i = 1, 20 do
                local t2 = bsx.i18n.load("locales")
                assert(t2("msg") == "EN msg")
            end

            -- Distinct inline catalogs consume remaining slots up to max 16; 17th rejects cleanly.
            for i = 2, 16 do
                local it = bsx.i18n.load({ ENG = { n = tostring(i) } })
                assert(it("n") == tostring(i))
            end
            local ok17, err17 = pcall(bsx.i18n.load, { ENG = { n = "17" } })
            assert(not ok17 and tostring(err17):find("i18n catalog limit exceeded", 1, true) ~= nil)

            -- Existing folder catalog still resolves/reuses even while 16 catalogs are allocated.
            local switches = 0
            bsx.on("language_changed", function(ev)
                local t_switch = bsx.i18n.load()
                switches = switches + 1
                local expected = (ev.language == "GER") and "DE msg" or "EN msg"
                assert(t_switch("msg") == expected)
                if switches == 1 or switches == 20 then
                    bsx.log("DEDUP_SW:" .. tostring(switches) .. ":" .. t_switch("msg"))
                end
            end)
            bsx.log("DEDUP_INIT_OK")
        )lua", R"({"name":"DedupMod","version":"1","lua_api":4})");
        put(dir / "dedupmod/locales/ENG.json", R"({"msg":"EN msg"})");
        put(dir / "dedupmod/locales/GER.json", R"({"msg":"DE msg"})");

        FakeLocaleService loc("ENG", BSX_LOCALE_SOURCE_GAME);
        Fake fake;
        loc.attach(fake);
        Host host(fake.api, dir);
        CHECK(host.start());
        fake.frame(1);
        on(host, 1);
        CHECK(fake.logged("DEDUP_INIT_OK"));

        for (int s = 1; s <= 20; ++s) {
            const char* code = (s % 2 == 1) ? "GER" : "ENG";
            loc.set(code, BSX_LOCALE_SOURCE_OVERRIDE);
            fake.frame(static_cast<uint64_t>(s + 1));
        }
        on(host, 1);
        CHECK(fake.logged("DEDUP_SW:1:DE msg"));
        CHECK(fake.logged("DEDUP_SW:20:EN msg"));
    }
}
