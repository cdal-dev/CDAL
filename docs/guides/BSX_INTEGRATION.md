# Integrating with BSX and BSX Lua

Use this guide to pick the right integration layer for your mod and plug into BlackSpace Extender (BSX `0.9.0` Public Alpha) or BSX Lua (`0.9.0` Public Alpha) without reinventing hooks, overlays, or save persistence. Note that BSX Overlay is Experimental (default off) and `game.vfx` v2 is Experimental Test. Deep reference details stay in [API.md](../agents/API.md), [bsx/README.md](../../bsx/README.md), and [bsx/lua/README.md](../../bsx/lua/README.md).

## 1. Choose your integration layer

| Layer | Where it lives | Best for | Player setup &amp; trust |
|---|---|---|---|
| **Data-only `tweaks.json` pack** | `bin64/BSX/scripts/<id>/` | Stack sizes, item prices, recipe/store multipliers, named hook scales (`"data_only": true`) | Requires BSX Lua; approved without Lua code review; automatically reverted on unload |
| **BSX Lua script** | `bin64/BSX/scripts/<id>/` | HUD panels, gameplay helpers, events, timers, hotkeys, or `cdal.rule` hooks (`lua_api` 1-9 or [experimental 10](BSX_ABILITIES.md)) | Requires BSX Lua; players approve `changes` or `native` tiers with `Approve BSX scripts.cmd` or CDAL Companion |
| **Native C / C++ BSX plugin** | `bin64/BSX/plugins/*.dll` | Compiled plugins that want BSX events, load-order dependencies, F10 UI panels, `CoSave`, or `BSX.World/1` | Requires BSX (`BSX.asi`); BSX isolates callbacks and switches missing features off cleanly |
| **Standalone CDAL `.asi` mod** | `bin64/*.asi` | Existing `.asi` mods or standalone hooks that need only CDAL IDs and `cdal::hooks` | Requires CDAL (`cdal.dll`) + ASI loader; no BSX or INI switches needed. With BSX installed it can also [get `FRAME`, save, world and key events](../../bsx/EVENTS.md#events-for-standalone-asi-mods) |

After a program update, check the [Lua host and script versions](../../bsx/lua/README.md) separately from the native plugin API.

On builds without `bsx_checked` in CDAL's build database, BSX leaves game events (including `FRAME` for BSX Lua) off by default unless `[BSX] UncheckedBuild=1` is set in `bin64/BSX/bsx.ini` for testing.

## 2. Integrating a C or C++ mod with BSX

### Moving from `.asi` (`DllMain`) to a BSX plugin

If you already use CDAL in an `.asi` mod ([QUICKSTART.md](QUICKSTART.md#plugin-authors)), moving onto BSX replaces your boilerplate entry point:

1. Remove `DllMain` worker-thread creation, `in_game_process()`, and `cdal::init()`. `BSX.asi` checks the process, initializes CDAL once, and checks your required IDs before calling your plugin.
2. Export `bsx_plugin_query()` returning a static `bsx_plugin_info` struct ([bsx.h](../../bsx/include/bsx/bsx.h)), listing every required `cdal_ids` entry (`CDAL_ID_*`), `requires_plugins`, `load_after`, and `min_api_version = 3`. Version ranges, optional plugins and known conflicts are in [INTEROP.md](INTEROP.md#versions-optional-mods-and-known-conflicts).
3. Export `bsx_plugin_load(const bsx_interface* bsx)` to subscribe to events, [describe your settings](../../bsx/README.md#settings-for-c-and-c-plugins) and read them via `bsx->config_int` / `bsx->config_string`, register or look up services, and install any extra `cdal::hooks` detours using your plugin name as owner.
4. Keep registrations and panel callbacks in the resident plugin. Remove retained panels explicitly when your feature closes. BSX API 3 does not call `bsx_plugin_unload`. Use [native hot reload](../../bsx/examples/reload_starter/README.md) for panel controls, selected event handlers, named settings and hook decisions. [World HUD Live](../../bsx/examples/world_hud_live/README.md) shows how to request a resident action.

### Consuming BSX services from C or C++

Built-in BSX plugins expose versioned C ABI tables through `bsx->get_service(name)`, and standalone `.asi` mods can query the same public services via `BSX.asi`'s exported `bsx_get_service(name)` (`bsx_get_service_fn` in [bsx.h](../../bsx/include/bsx/bsx.h); see [INTEROP.md](INTEROP.md#3-c--asi-plugins-calling-bsx-services)). Re-check optional services inside `BSX_EVENT_PLUGINS_LOADED` as well as `bsx_plugin_load`, and always verify `struct_size` and `api_version` before calling any function pointer (see [world_hud.cpp](../../bsx/examples/world_hud/world_hud.cpp)):

```cpp
#include <bsx/bsx.h>
#include <bsx/ui.h>
#include <bsx/world.h>

static const bsx_interface* g_bsx = nullptr;
static const bsx_overlay_ui_service_v1* g_ui = nullptr;
static const bsx_world_service_v1* g_world = nullptr;
static uint64_t g_panel = 0;

static void bind_services() {
    if (!g_bsx || !g_bsx->get_service) return;
    if (!g_ui) {
        const auto* u = static_cast<const bsx_overlay_ui_service_v1*>(
            g_bsx->get_service(BSX_OVERLAY_UI_SERVICE_V1));
        if (u && u->struct_size >= sizeof(*u) && u->api_version >= 1) g_ui = u;
    }
    if (!g_world) {
        const auto* w = static_cast<const bsx_world_service_v1*>(
            g_bsx->get_service(BSX_WORLD_SERVICE_V1));
        if (BSX_WORLD_HAS(w, snapshot_player_state)) g_world = w;
    }
    if (g_ui && !g_panel) {
        g_ui->create_panel(g_ui->context, "MyPlugin", "My Plugin", &g_panel);
    }
    g_bsx->set_status(g_bsx->self, (g_ui && g_world) ? "on" : "waiting for opt-in services");
}
```

| Service name | Provider &amp; INI gate | Header | What it gives your C / C++ plugin |
|---|---|---|---|
| `BSX.UiSkin/1` | `BSX.Overlay.dll` (`[Overlay] Enabled=1`) | [ui_skin.h](../../bsx/include/bsx/ui_skin.h) | Set, read, list and clear the look of a mod's panels at run time with a [`bsx.skin/1`](../../bsx/overlay/README.md#design-a-player-page) JSON, without editing the mod |
| `BSX.Overlay.UI/1` | `BSX.Overlay.dll` (`[Overlay] Enabled=1`) | [ui.h](../../bsx/include/bsx/ui.h) | Retained ImGui panels, sliders, combos, and button callbacks on `FRAME` without hooking DX12 |
| `BSX.Overlay.State/1` &amp; `BSX.ExternalMenu.State/1` | `BSX.Overlay.dll` (`[Overlay] Enabled=1`) / external menu bridge plugin (`BSX.ExternalMenu.Host/1` or raw `bsx->register_service`) | [external_menu.h](../../bsx/include/bsx/external_menu.h) / [lua_service.h](../../bsx/include/bsx/lua_service.h) | Report `is_open` so custom cameras, hotkeys, `game.input.set_capture`, and `bsx.ui.mouse().external_menu_open` yield while the F10 overlay or an external menu is open |
| `BSX.Lua.UI/6` &amp; `BSX.Lua.UI/5` | `BSX.Lua.dll` | [lua_service.h](../../bsx/include/bsx/lua_service.h) | Thread-safe `snapshot()` of `bsx.ui.mcm` / `bsx.ui.panel` widgets (`UI/6` appends forms, wrapping, disabled blocks, hidden labels, full `set_theme`, and resizable HUDs) and `FRAME`-queued `submit_action()` |
| `BSX.Lua.Settings/1` | `BSX.Lua.dll` | [lua_service.h](../../bsx/include/bsx/lua_service.h) | Thread-safe `list_entries()` and atomic `set_entry()` for each script's `settings.ini`, subject to the [editor limits](INTEROP.md) |
| `BSX.World/1` | `BSX.asi`; its commands need `BSX.Lua.dll` with `[Lua] ServerCommands=1` ([guide](../../bsx/README.md#world-reads-and-bsxworld1)) | [world.h](../../bsx/include/bsx/world.h) | Safe `FRAME` snapshots (player, actors, weather, stats), raycasts, the UI state (menus, map, cutscene, photo mode, hidden HUD) and queued stats/inventory/weather/teleport |
| `BSX.Companions/1`, `BSX.Companions/2`, `BSX.Companions/3` | Experimental `BSX.Lua.dll` with SnapshotProvider | [companions.h](../../bsx/include/bsx/companions.h) | [Companion roster](../../bsx/lua/README.md#companion-roster) on FRAME, optional formation and AI keys in v3 (activity names on verified profiles only), single-hire status in v2 and offline command simulation in v1 |
| `BSX.Hotkeys/1` | `BSX.asi` (`[BSX] Keys=1`, default on) | [hotkeys.h](../../bsx/include/bsx/hotkeys.h) | Shared hotkey callbacks with exact modifier matching and optional `[BSX] Gamepad=1` support |
| `BSX.Settings/1` | `BSX.asi` (always on) | [settings.h](../../bsx/include/bsx/settings.h) | A settings page in the overlay and in CDAL Companion, checked values and saving, from [one description in your plugin](../../bsx/README.md#settings-for-c-and-c-plugins) |
| `BSX.Locale/1` | `BSX.asi` (`[BSX] Language=auto`, always on) | [locale.h](../../bsx/include/bsx/locale.h) | Active Crimson Desert text language across all 15 codes (`ENG`..`ARA`), RTL flag, and live revision polling (zero game hooks; BSX plugins can also persist overrides via internal `BSX.Locale.Control/1`) |
| `BSX.Camera/1` | `BSX.asi` (lazy hooks on first use; exact checked build) | [camera.h](../../bsx/include/bsx/camera.h) | Thread-safe camera pose, view and projection matrices and controlled-player pose reads ([drawing your own model](DRAW_IN_WORLD.md)), exclusive lease ownership (`BSX_E_BUSY` conflict detection shared with Lua Free Cam), direct `set_pose`/`look_at`/FOV/roll/depth of field, rotation/input suppression, fixed-step pause support, and automatic restoration without `BSX.Lua.dll` |
| `BSX.CoSave/1` | `BSX.asi` (`[BSX] CoSave=1`) | [bsx.h](../../bsx/include/bsx/bsx.h) | Bounded per-save-slot binary storage keyed cleanly per DLL and registration name |
| `BSX.ResourceProvider/1` (experimental) | `BSX.asi` (early plugins, inside `bsx_plugin_load`; exact checked build) | [resource_provider.h](../../bsx/include/bsx/resource_provider.h) | Replace or add game files in memory. [Several plugins can do it](BSX_RESOURCE_PROVIDER.md), and `[BSX] ResourceOrder` says who wins |
| `BSX.ResourceReport/1` (experimental) | `BSX.asi` (always on) | [resource_report.h](../../bsx/include/bsx/resource_report.h) | Which plugins change game files, in which order, and which files lost |
| `BSX.Lua.Conflicts/1` | `BSX.Lua.dll` | [lua_service.h](../../bsx/include/bsx/lua_service.h) | JSON snapshot of shared `game.hooks` / `tweaks` channels plus priority override and mute calls |
| `BSX.Lua.Bus/1` | `BSX.Lua.dll` | [lua_service.h](../../bsx/include/bsx/lua_service.h) | Thread-safe bidirectional JSON bridge (`emit_json`, `subscribe`, `poll`, `unsubscribe`) with `bsx.bus` |
| `BSX.Lua/1` &amp; `BSX.Lua.Console/1` | `BSX.Lua.dll` | [lua_service.h](../../bsx/include/bsx/lua_service.h) | Query loaded script status JSON, read console tail output, or queue `:reload <folder>` |

### Exposing your own plugin service

Other BSX plugins can integrate with yours via `bsx->register_service(bsx->self, "MyMod.Api/1", &g_api)`. Include a `struct_size` and version in your API struct, keep the struct in static storage for the process lifetime, and bump the `/N` version suffix only when making incompatible changes.

For full C++ plugin walkthroughs, see [Write your first BSX plugin](../../bsx/FIRST_PLUGIN.md), [BSX Events](../../bsx/EVENTS.md), and [BSX CoSave](../../bsx/COSAVE.md).

## 3. Integrating with BSX Lua

For location triggers, read [the controlled character and position](../../bsx/lua/GAME_READS.md#focused-character-observation-gamefocused_player-and-character_changed) together after `world_ready`. Check [CoSave](../../bsx/COSAVE.md) independently before using quest data.

Mods built in BSX Lua integrate at the script, hook, overlay, and persistence layers (details in [Interoperability and Load Order](INTEROP.md)):

- **Library exports &amp; load order**: A producer calls `bsx.export("fn", fn)` (`lua_api: 4+`); a consumer adds `"requires": ["my_library"]` in `script.json` and calls `bsx.mods.get("my_library")` (`lua_api: 5+`). Missing dependencies cleanly disable the consumer without crashing.
- **Event bus**: Use `bsx.bus.on(topic, fn)` and `bsx.bus.emit(topic, payload)` (or `bsx.bus.provide` / `bsx.bus.call`) when scripts should talk without hard dependencies.
- **Composable gameplay hooks &amp; tweaks**: Prefer `game.hooks.add(channel, ...)` and `tweaks.json` over private code patches so multiple mods multiply/add in priority order and players can tune overrides live in `BSX/lua_overrides.ini`.
  Check each edit for a refusal reason. The host validates pack structure before applying overrides or replacing a live preview. See the [Lua guide](../../bsx/lua/README.md) for save and reload behavior.
- **Shared F10 overlay &amp; CoSave**: Use `bsx.ui.panel(...)` and `bsx.ui.hud(...)` instead of separate DX12 hooks, and `bsx.save.set` / `bsx.save.get` for per-save state.
- **Multi-language UI (`bsx.i18n`)**: Ship `locales/<CODE>.json` catalogs (including optional `"_mod_name"` for the Overlay sidebar, also supported on zero-code `tweaks.json` packs) and use `bsx.i18n.load()` + `bsx.i18n.on_change(...)` (`lua_api: 4+`, Safe tier) to follow the game's language and live overlay overrides across all 15 languages ([bsx/lua/README.md](../../bsx/lua/README.md#multi-language-mods-bsxi18n)).

### C++ and BSX Lua boundaries

Native C/C++ plugins and BSX Lua scripts work side by side today through:

- **Built-in BSX services**: A C++ BSX plugin (`bsx->get_service`) or standalone `.asi` (via read-only `bsx_get_service`, which hides internal `BSX.WindowInput/1`, `BSX.ExternalMenu.Host/1`, `BSX.Locale.Control/1`, `BSX.Camera.Host/1`, `BSX.Overlay.Host/1`, `BSX.ResourceProvider/1`, `BSX.Lua.Approval/1`, `BSX.Lua.Approval/2`, `BSX.Lua.Approval/3`, and `BSX.Lua.Console/1`) can consume public services (`BSX.Events/1` for `.asi` mods, `BSX.Locale/1`, `BSX.Camera/1`, `BSX.Control/1`, `BSX.Lua.UI/6` / `BSX.Lua.UI/5`, `BSX.CustomUI/1`, and `BSX.Lua.Settings/1` to host Safe-tier `settings.ini` settings in an external menu, `BSX.Lua.Bus/1` for native/Lua JSON messaging, `BSX.World/1`, `BSX.Overlay.UI/1`, `BSX.Lua.Conflicts/1`), while BSX plugins can also publish `"BSX.ExternalMenu.State/1"` via `"BSX.ExternalMenu.Host/1"` (or raw `bsx->register_service`), switch `[BSX] Language` live via `"BSX.Locale.Control/1"`, or trigger `:reload <folder>` via `BSX.Lua.Console/1` (see [INTEROP.md](INTEROP.md#building-an-external-menu-bridge)).
- **Shared CDAL hook chains**: Any `FunctionHook` or compatible hook installed through `cdal::hooks` chains automatically alongside BSX's and BSX Lua's own hooks.

> **Important:** Third-party C++ plugins cannot register arbitrary native callbacks directly into the sandboxed BSX Lua global environment. If you want a shared API usable by Lua scripts, publish a Lua library script with `bsx.export(...)` or communicate over `BSX.Lua.Bus/1`, `BSX.Lua.UI/6` / `BSX.Lua.UI/5`, `BSX.Lua.Settings/1`, `BSX.Lua.Console/1`, and `BSX.Overlay.UI/1`.

Start a new script with [Write your first Lua mod](../../bsx/lua/FIRST_MOD.md), or inspect the API and native hook rules in [BSX Lua](../../bsx/lua/README.md) and [BSX Hook Rules](../../bsx/lua/HOOK_RULES.md).

## 4. Testing, packaging, and shipping

1. **Test offline before launching the game**:
   - **BSX Lua**: run `bsx-lua-run <folder>` (SDK `bsx/bin`), `bsx-lua-run --mock-world --language <CODE>` to test localized UIs across all 15 languages, and `python -m cdal_tools.lua_locale_check <folder>` to validate `locales/*.json` catalogs.
   - **C / C++ BSX plugins**: run `bsx-plugin-run <plugin>.dll <tests>.test` (SDK `bsx/bin`), which loads the plugin in the real BSX loader and sends it events, keys, settings and saves ([guide](../../bsx/PLUGIN_TESTS.md)). For functions of your own, a small C or C++ test beside the source works too (see [test_fight_tally.c](../../bsx/examples/fight_tally/test_fight_tally.c) and [test_world_hud.cpp](../../bsx/examples/world_hud/test_world_hud.cpp)).
   - Run `python -m cdal_tools bsx-doctor "<game>\bin64"` to verify layout, INIs, [Lua source sizes](../../bsx/lua/README.md#lua-source-files-and-modules) and script approval hashes.
2. **Package only your own mod files**: ship `<plugin>.dll` (and `<plugin>.dll.ini` if you don't describe your settings) under `BSX\plugins\`, or `<script>\script.json` + `.lua` / `tweaks.json` under `BSX\scripts\<id>\`. Never ship `cdal.dll`, `BSX.asi`, `BSX.Lua.dll`, or `BSX.Overlay.dll`.
3. **State requirements clearly on your mod page**: list the minimum CDAL/BSX version, required INI toggles (such as `[Overlay] Enabled=1`, `[Lua] SnapshotProvider=1`, `[Lua] ServerCommands=1`, or `[BSX] CoSave=1`), and whether players need `BSX\Approve BSX scripts.cmd`. See [MOD_AUTHORS.md](MOD_AUTHORS.md#what-to-ship) for Nexus dependency rules.
4. **Enroll for patch-day tracking**: enroll native mods or BSX Lua scripts (`enroll --source <folder>`) per [ENROLL.md](ENROLL.md) and [ENROLLMENT.md](../reference/ENROLLMENT.md#enroll-a-bsx-lua-script).
