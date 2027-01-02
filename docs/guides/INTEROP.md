# Interoperability and Load Order

Mods written in Lua and C++ (`.asi` plugins) can share functions, hook channels, and game-overlay state without overwriting each other. This guide covers each layer.

## 1. Lua-to-Lua exports and load order

Any BSX Lua script (`"lua_api": 4` or higher) can publish helper functions for other scripts to consume:

```lua
-- Producer script: BSX/scripts/my_library/main.lua
local handle = bsx.export("get_profile", function(key)
    return { tier = key or "default" }
end)
```

In the consumer's `script.json`, list `"my_library"` in `"requires"`:

```json
{
  "name": "Consumer Mod",
  "version": "1.0.0",
  "lua_api": 5,
  "requires": ["my_library"]
}
```

- **Topological startup**: `BSX.Lua` loads every dependency in `"requires"` before starting the consumer. Missing dependencies or cycles disable the consumer with a clear message and never crash the host.
- **Reload** stops the changed script and all scripts that require it, directly or indirectly. The host reads their manifests again and starts providers first. If a provider disappears or fails to start, its consumers stay off. Restoring and reloading the provider restarts the affected chain.
- **Consumer lookup**:
  ```lua
  local lib = bsx.mods.get("my_library")
  if lib then
      local profile = lib.get_profile("custom")
  end
  ```
- **Event bus**: For loose publish/subscribe messaging between unrelated scripts, use `bsx.bus.on(topic, fn)` and `bsx.bus.emit(topic, payload)` (no `"requires"` dependency needed). The handler gets `payload, topic, sender`, so it can check which script sent a message.

### Versions, optional mods and known conflicts

A mod can say which versions of another mod it works with, which mods it uses when they are there, and which it is known to clash with. BSX compares that with what is installed and writes one plain sentence in `BSX/bsx.log` and the overlay's status page when something doesn't fit. CDAL Companion shows the same for installed scripts before the game starts.

Write each entry as a name, with a range if you need one: `"Name"`, `"Name >=1.2"`, `"Name <2"` or `"Name >=1.2 <2"`. Only the numbers at the start of a version count (up to four), so `1.2-beta` counts as `1.2`, and `1.10` is newer than `1.9`.

In a script's `script.json`:

```json
{
  "name": "Consumer Mod",
  "version": "1.0.0",
  "lua_api": 5,
  "requires": ["my_library >=1.2"],
  "needs_plugins": ["Fight Tally >=1.0"],
  "optional": ["map_pack >=2"],
  "conflicts": ["old_map_pack", "camera_kit <1.4"]
}
```

| Field | Names | When it isn't met |
|---|---|---|
| `requires` | script folders | the script stays off |
| `needs_plugins` | BSX plugins | the script stays off |
| `optional` | script folders or BSX plugins | a warning when the installed version is outside the range; nothing when the mod is missing. An optional script starts first |
| `conflicts` | script folders or BSX plugins | a warning when that mod is installed in that range. Both mods still load |

In a C or C++ plugin, set the last two fields of `bsx_plugin_info` ([bsx.h](../../bsx/include/bsx/bsx.h), plugin API 4):

```c
static const char* const requires_plugins[] = {"Core", NULL};
static const char* const version_rules[] = {"Core >=1.2", "Map Kit >=2", NULL};
static const char* const conflicts[] = {"Old Map Kit", "Camera Kit <1.4", NULL};
```

A version rule for a plugin in `requires_plugins` must be met, or the plugin stays off. Any other name in `version_rules` is optional: it loads first when it is there, and a version outside the range is a warning.

If the other mod's version doesn't start with a number, BSX can't compare it: a required script or plugin is still accepted, with a warning.

**Older BSX releases.** BSX before plugin API 4 ignores the two plugin fields, so keep `min_api_version` at what the plugin really needs. BSX Lua in CDAL 0.10.0 and older refuses `optional`, `conflicts` and ranges in `script.json` and leaves the script off. Say on your mod page that the script needs CDAL 0.11; `cdal-studio check` tells you when that applies.

## 2. Shared Lua gameplay hooks and `BSX/lua_overrides.ini`

When two scripts tweak the same mechanic (for example, `on_move_speed` or `on_damage` with `target = "dealt"`), `game.hooks.add(...)` and `tweaks.json` compose sequentially instead of racing:

```
acc = 1.0
for entry in active_entries_sorted_by(effective_priority, script_id):
    acc = acc * entry.mult + entry.add
```

- **Higher priority runs last** (`priority` in `-1000..1000`), so a higher-priority `add` or scaling factor dominates the final value pushed to the game.
- **Check each edit.** If the game rejects a value, `game.hooks.add`, `:set` and `:enable` return `nil, reason`. A rejected `:remove` returns `false, reason`. The previous registration stays in place. The host logs a failed write and reports the hook inactive if the value cannot be applied.
- **Register once.** At `world_ready` the host restores persistent tweaks, then reapplies active hooks. Adding a second copy on each load would multiply the effect again.
- **Resolving conflicts without editing mods**:
  - In-game via the BSX Overlay (**Tools -> Status -> Conflicts & Load Order**, or top-level **Status** when `ShowDevTabs=1`), press `-`/`+` to nudge a script's priority or `Mute`/`Unmute` to silence one mod on that channel.
  - From CDAL Companion (`Inspector -> Hooks & Conflicts`), view shared channels and override priorities/mutes live over DevBridge.
  - Persistent overrides are saved to `bin64/BSX/lua_overrides.ini` under `[HookOverrides]`:
    ```ini
    [HookOverrides]
    on_move_speed|mod_a=prio=10,muted=0
    ```

## 3. C++ / `.asi` plugins calling BSX services

Lua [focused reads](../../bsx/lua/GAME_READS.md#focused-character-observation-gamefocused_player-and-character_changed) may differ from the primary actor in `BSX.World/1`. Native command targets keep their existing meaning. Do not mix the two positions for a quest trigger.

BSX plugins (`api->get_service(...)`, defined in [bsx/include/bsx/lua_service.h](../../bsx/include/bsx/lua_service.h); `bsx/lua/service.h` forwards to it) and standalone `.asi` mods can cooperate cleanly with BSX Lua and the overlay without touching Lua states directly:

- **`"BSX.Lua.UI/6"` and `"BSX.Lua.UI/5"`** (`bsx_lua_ui_service_v6`, `bsx_lua_ui_service_v5`): Thread-safe `snapshot()` of active `bsx.ui.mcm` / `bsx.ui.panel` widgets plus `submit_action()` to queue player edits back onto `BSX.Lua`'s `FRAME` thread. `UI/6` appends `text_wrapped`, `separator_text`, `spacing`/`indent`/`unindent`, `begin_disabled`/`end_disabled`, `begin_form`/`form_row`/`end_form`, `BSX_LUA_UI_WIDGET_FLAG_HIDE_LABEL`, color targets `11..18`, full `set_theme` slots, and sized/resizable floating HUD fields while leaving `UI/1`-`UI/5` unchanged.
- **`"BSX.Lua.Settings/1"`** (`bsx_lua_settings_service_v1`): Thread-safe `list_entries()` and atomic `set_entry()` for each script's `settings.ini`. The service lists up to 64 editable entries. It skips sections and keys over 63 bytes and values over 191 bytes. Submit only changed fields so an older snapshot cannot overwrite newer values.
- **`"BSX.Lua.Conflicts/1"`** (`bsx_lua_conflicts_service_v1`): Read-only JSON snapshot (`snapshot_json`) of shared hook channels and overrides, plus `set_hook_override` / `clear_overrides` to adjust priorities/mutes programmatically.
- **`"BSX.Lua.Bus/1"`** (`bsx_lua_bus_service_v1`): Thread-safe bidirectional JSON bridge (`emit_json`, `subscribe` on exact topics or `<prefix>.*`, `poll`, `unsubscribe`) between native C/C++ plugins or `.asi` mods and Lua `bsx.bus` without polling disk files. The [bus limits](../../bsx/lua/README.md#available-lua-functions) apply to the JSON too: 64 entries in one array or object, 127 in all of them together, 6 levels and 4 KiB per string. `emit_json` refuses more with `BSX_LUA_BUS_INVALID`, and BSX newer than 0.9.0 names the topic and the limit in `BSX/bsx.log`. Send a longer list in parts, or pack its rows into strings.
- **`"BSX.World/1"`** (`bsx_world_service_v1`, defined in [bsx/include/bsx/world.h](../../bsx/include/bsx/world.h)): `FRAME` and `WORLD_READY`-gated actor/player snapshots and raycasts, built into `BSX.asi`, the UI state on any thread, and queued server actions that need `BSX.Lua.dll` with `ServerCommands=1` ([guide](../../bsx/README.md#world-reads-and-bsxworld1)).
- **`"BSX.Overlay.State/2"` and `"BSX.Overlay.State/1"`** (`bsx_overlay_state_service_v2`, `bsx_overlay_state_service_v1`): Provided by `BSX.Overlay.dll` so Safe-tier scripts and `bsx.ui.mouse()` know whether the BSX Overlay is open (`overlay_open`), hovered (`ui_hovered`), and where the overlay cursor/buttons are (`mouse_state`), while `game.input.set_capture` auto-releases. Detached, DX12, and ReShade backends report the interactive pointer through `State/2`.
- **`"BSX.Companions/1"`**, **`"BSX.Companions/2"`** and **`"BSX.Companions/3"`** ([companions.h](../../bsx/include/bsx/companions.h)) provide roster snapshots, single-hire status and inspection of a verified actor for the experimental [companion roster](../../bsx/lua/README.md#companion-roster) through BSX.Lua on FRAME. For custom AI profiles, v3 returns raw keys with unknown activities. Orders are mock-only.
- **`"BSX.ExternalMenu.State/1"`** (`bsx_overlay_state_service_v1`): Registered by an external mod-menu bridge plugin in `BSX/plugins` via the built-in `"BSX.ExternalMenu.Host/1"` service (`register_external_menu` / `unregister_external_menu` in [bsx/include/bsx/external_menu.h](../../bsx/include/bsx/external_menu.h)) for a loader-owned, SEH-guarded, drainable proxy (raw `bsx->register_service(bsx->self, BSX_EXTERNAL_MENU_STATE_SERVICE_V1, &svc)` remains supported as a fallback). `BSX.Lua` re-queries `is_open()` dynamically so `game.input.set_capture` auto-releases and `bsx.ui.mouse().external_menu_open` reports when the external menu is open (kept separate from `overlay_open`).
- **`"BSX.Status/1"`** (`bsx_status_service_v1`, defined in [bsx/include/bsx/status.h](../../bsx/include/bsx/status.h)): Read-only copied status rows for loaded BSX plugins and scripts (script rows use `file = "scripts/<folder>"`).
- **`"BSX.Settings/1"`** (`bsx_settings_service_v1`, defined in [bsx/include/bsx/settings.h](../../bsx/include/bsx/settings.h)): The settings C and C++ plugins [describe](../../bsx/README.md#settings-for-c-and-c-plugins), as copied rows, with `change` and `reset` for a settings page. It refuses a value that doesn't fit the description.
- **`"BSX.Locale/1"`** (`bsx_locale_service_v1`, defined in [bsx/include/bsx/locale.h](../../bsx/include/bsx/locale.h)): Thread-safe, read-only active Crimson Desert text language across all 15 canonical codes (`ENG`..`ARA`), auto-detected from `user_engine_option_save.xml` or overridden via `[BSX] Language` / BSX Overlay (zero game hooks; available even when `BSX.Overlay.dll` is disabled). Poll `revision()` cheaply and call `snapshot()` when it advances (see [world_hud.cpp](../../bsx/examples/world_hud/world_hud.cpp)). Internal BSX-plugin-only **`"BSX.Locale.Control/1"`** (`bsx_locale_control_service_v1`) lets `BSX.Overlay` or an external menu bridge plugin update and persist `[BSX] Language`.
- **`"BSX.Camera/1"`** (`bsx_camera_service_v1`, defined in [bsx/include/bsx/camera.h](../../bsx/include/bsx/camera.h)): Built-in `BSX.asi` service (zero dependency on `BSX.Lua.dll`) for thread-safe camera pose and matrices (`get_pose`, `get_view`, `world_to_screen`), controlled-character position and facing (`get_player_pose`), exclusive camera ownership with `BSX_E_BUSY` conflict reporting (`acquire`, `release`, `is_active`, `get_owner`, `set_flags`), direct pose/framing control (`set_pose`, `look_at`, `set_fov`/`reset_fov`, `set_roll`/`reset_roll`, `set_dof`/`reset_dof`), optional TPS camera rotation suppression (`BSX_CAMERA_FLAG_SUPPRESS_ROTATION`) and input blocking (`BSX_CAMERA_FLAG_SUPPRESS_INPUT`), both refused with a reason when their hooks are missing, fixed-step pause compatibility, and automatic restoration on save loads, world transitions, unload, or plugin faults. `BSX.Lua.dll` delegates onto the same core via internal `"BSX.Camera.Host/1"`, so native camera plugins and Lua Free Cam scripts share one hook set and lease lock.
- **`"BSX.ResourceReport/1"`** (`bsx_resource_report_v1`, defined in [bsx/include/bsx/resource_report.h](../../bsx/include/bsx/resource_report.h), experimental): which BSX plugins change game files, in which order, and which files lost to another plugin ([guide](BSX_RESOURCE_PROVIDER.md)). Registering files needs an early BSX plugin.

- **`"BSX.Control/1"`** (`bsx_control_service_v1`, defined in [bsx/include/bsx/control.h](../../bsx/include/bsx/control.h)): built into `BSX.asi`. One owner at a time for the game's speed, pause, player input and HUD, shared by plugins, standalone mods and BSX Lua ([how to take it, and when it ends](../../bsx/README.md#one-owner-at-a-time-bsxcontrol1)).
- **`"BSX.Events/1"`** (`bsx_events_service_v1`, defined in [bsx/include/bsx/events.h](../../bsx/include/bsx/events.h)): built into `BSX.asi` for standalone `.asi` mods. It delivers `FRAME`, save, world and key events to a mod that isn't a BSX plugin ([how to connect, and what happens after a crash](../../bsx/EVENTS.md#events-for-standalone-asi-mods)). A BSX plugin uses `bsx->subscribe`.

Standalone `.asi` mods (such as an external mod menu) that are not BSX plugins can look up public BSX services through `BSX.asi`'s `bsx_get_service` export (`bsx_get_service_fn` in [bsx/include/bsx/bsx.h](../../bsx/include/bsx/bsx.h)):

```c
#include <bsx/bsx.h>
#include <bsx/locale.h>
#include <bsx/lua_service.h>

HMODULE bsx = NULL;
if (GetModuleHandleExA(0, "BSX.asi", &bsx) && bsx) {
    bsx_get_service_fn get_svc = (bsx_get_service_fn)GetProcAddress(bsx, "bsx_get_service");
    if (get_svc) {
        const bsx_lua_ui_service_v5* ui =
            (const bsx_lua_ui_service_v5*)get_svc(BSX_LUA_UI_SERVICE_V5);
        // Check ui != NULL && ui->struct_size >= sizeof(*ui) && ui->api_version >= BSX_LUA_UI_V5_VERSION

        const bsx_locale_service_v1* loc =
            (const bsx_locale_service_v1*)get_svc(BSX_LOCALE_SERVICE_V1);
        if (loc && loc->struct_size >= sizeof(*loc) && loc->api_version >= BSX_LOCALE_VERSION) {
            bsx_locale_snapshot_v1 snap = { sizeof(snap) };
            if (loc->snapshot(loc->context, &snap) == BSX_OK) {
                // snap.code is "ENG".."ARA", (snap.flags & BSX_LOCALE_FLAG_RTL) for Arabic
            }
        }
    }
    FreeLibrary(bsx);
}
```

`bsx_get_service` is a lookup and returns `NULL` before BSX finishes initializing, when a service is unavailable, or for internal services (`BSX.WindowInput/1`, `BSX.ExternalMenu.Host/1`, `BSX.Locale.Control/1`, `BSX.Camera.Host/1`, `BSX.Lua.Approval/1`, `BSX.Lua.Approval/2`, `BSX.Lua.Approval/3`, `BSX.Lua.Console/1`). It does not register services back into BSX; publishing `"BSX.ExternalMenu.State/1"`, setting `[BSX] Language` through `"BSX.Locale.Control/1"`, or accessing internal services requires a BSX plugin using `bsx->get_service` / `bsx->register_service`. External mod menus and native plugins should bridge Safe-tier BSX Lua mods through `"BSX.Lua.UI/6"` (falling back to `"BSX.Lua.UI/5"`), `"BSX.Lua.Settings/1"`, and `"BSX.Lua.Bus/1"` instead of passing Lua FFI callbacks into native render or host threads.

### Building an external menu bridge

- **Ship the bridge as a BSX plugin in `BSX/plugins`**: A BSX plugin gets `BSX_EVENT_PLUGINS_LOADED` for service discovery, `"BSX.ExternalMenu.Host/1"` (or raw `bsx->register_service`) to publish `"BSX.ExternalMenu.State/1"`, and access to `BSX.Lua.Console/1` (`:reload <folder>`) if a player disabled `HotReload`. Keep the bridge and any published service tables resident. BSX API 3 provides no unload callback.
- **Discover scripts and map UI snapshots**: Query `BSX.Status/1` to find loaded `settings.ini`-only scripts (`file` starts with `"scripts/"`) that have no panel. On `BSX.Lua.UI/5` snapshots, `panel.owner` is the script folder name (capped at 63 bytes) to pass to `BSX.Lua.Settings/1`; `set_entry` updates `settings.ini` atomically and relies on default `HotReload=1` for automatic reload.
- **Filter HUDs and manage snapshot memory**: Pinned `bsx.ui.hud` panels contain a `BSX_LUA_UI_HUD_CONFIG` widget so a settings menu bridge can skip HUD-only panels. Fetch listbox items via `copy_list_items`, and allocate `bsx_lua_ui_panel_v5` buffers on the heap (each panel struct is about 72 KB, ~4.6 MB at the 64-panel cap).

## 4. C++ `.asi` hook chains and `CDAL/hooks.log`

All C++ `.asi` mods should hook through `cdal::hooks` (`FunctionHook`, `MidHook`, `Patch`, `HookGroup`) with their mod name as owner:

```cpp
static cdal::hooks::FunctionHook<MyFn> g_hook;
std::string err;
if (!g_hook.install(cdal::ids::..., &my_detour, {"My ASI Mod", 0}, &err)) { /* disable feature */ }
```

- **Shared chains**: When two `.asi` mods hook the same ID through CDAL, CDAL chains both hooks cleanly in registration/priority order.
- **Diagnosing overlaps**: CDAL writes every hook, chain change, foreign patch, and refusal to `bin64/CDAL/hooks.log`. Open **CDAL Companion -> Inspector -> Hooks & Conflicts** (`C++ / .asi Hook Overlaps`) or **Live log** to see multi-owner hook chains, foreign (non-CDAL) patches, and refused byte overlaps.
