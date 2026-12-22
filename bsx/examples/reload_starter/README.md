# Hot reload for native BSX plugins

Change a C or C++ function, build it while playing and see its next result without restarting the game. Your existing plugin stays loaded. It keeps its subscriptions, settings, UI and data. A small companion DLL runs the function on a copy of that data.

Use **Windows x64**, **BSX plugin API 3**, a CDAL SDK containing [reload.h](../../include/bsx/reload.h), Visual Studio 2022 with Desktop development with C++ and CMake 3.21 or later. The resident helper needs C++17 even with a C11 plugin. You need the plugin's source. BSX.asi and the public plugin ABI stay unchanged.

**Want to try it first?** [Build this folder](#build-and-install-once) as `ReloadStarter`. It needs only FRAME and the BSX log. For a panel with live combat data, see [Combat Report](../combat_report/README.md).

[Existing plugin](#add-it-to-an-existing-plugin) · [First install](#build-and-install-once) · [Live edit](#edit-while-playing) · [UI and events](#reload-a-panel-and-its-event-handlers) · [Named values](#add-named-values-while-playing) · [Player actions](#read-the-player-and-request-an-action) · [Hooks](#change-a-hook-decision) · [Visual Studio projects](#keep-a-visual-studio-project) · [Shipping](#package-for-players) · [Troubleshooting](#when-a-reload-fails)

## Add it to an existing plugin

Pick one synchronous calculation, such as a score, layout or rule. Move its inputs and outputs into a small struct. Leave game reads, UI updates, hooks and BSX calls in your existing plugin.

### 1. Copy two files

Copy [model.h](model.h) and [logic.c](logic.c) into your project. For a C++ project, name the second file `logic.cpp`. Use the same model header on both sides.

```c
/* model.h */
#pragma once
#include <bsx/reload.h>

typedef struct Score {
    uint32_t base, points;
    uint64_t updates;
} Score;
BSX_RELOAD_MODEL(Score, 1);
```

```c
/* logic.c or logic.cpp */
#include "model.h"

static int calculate(Score* score) {
    score->points = score->base * 10u;
    ++score->updates;
    return 1;
}
BSX_RELOAD_EXPORT(calculate)
```

One plugin has one model. Keep it at most 64 KiB. Use fixed-width numbers and fixed arrays. Keep pointers, handles, heap-backed strings, objects with lifetimes and callbacks out of it. Increment the revision in `BSX_RELOAD_MODEL` whenever a field's layout **or meaning** changes, even if the size stays the same.

### 2. Connect your existing FRAME handler

Include `"model.h"` in your plugin. In `bsx_plugin_load`, replace the existing FRAME subscription. Keep your callback, user pointer and error handling.

```diff
- if (api->subscribe(api->self, BSX_EVENT_FRAME, frame, user) != BSX_OK) return 0;
+ if (bsx_reload_subscribe(api, frame, user) != BSX_OK) return 0;
```

If you have no FRAME handler yet, copy the callback and subscription from [plugin.c](plugin.c). Use `NULL` for an unused user pointer. Subscribe once. The helper owns that subscription for the plugin lifetime. To disable a feature, gate its work inside the handler.

In that handler, pass a pointer to data the resident plugin owns. Keep your existing fallback for startup and failed updates.

```c
static Score score = {2, 0, 0};
if (!bsx_reload_update(&score)) score.points = score.base;
/* Use score.points in your normal UI or game code here. */
```

Call the update regularly, even when your panel is closed. The wrapper skips overlapping and recursive frames. Transfer data from other threads safely before calling it.

### 3. Add two lines to CMake

Already using a Visual Studio project file? [Keep that project](#keep-a-visual-studio-project) and skip the CMake project changes.

After your existing `add_library(MyMod MODULE ...)` or `SHARED` target, add the following. Substitute the **CMake target name** for `MyMod`. Use `logic.cpp` if you renamed it.

```cmake
include("${CDAL_SDK}/bsx/include/bsx/reload.cmake")
bsx_enable_reload(MyMod LOGIC logic.c)
```

List the moved source only under `LOGIC`. Multiple source files are allowed. Add any extra include paths, definitions or libraries for the calculation to `MyMod_logic` separately. Use a Windows-safe target name of up to 63 ASCII characters. Start with a letter, digit or underscore. Dots and hyphens can appear inside the name. See [CMakeLists.txt](CMakeLists.txt) for a complete project.

## Build and install once

With the game **closed**, run PowerShell from the folder containing your plugin's CMakeLists.txt. For this starter keep `ReloadStarter`. For an existing plugin use your target name. Set both paths to your own folders. Keep the build directory outside the game.

```powershell
$mod = "ReloadStarter"
$sdk = "C:/CDAL-SDK"
$bin = "C:/Games/Crimson Desert/bin64"
cmake -S . -B build-dev -G "Visual Studio 17 2022" -A x64 "-DCDAL_SDK=$sdk" "-DBSX_RELOAD_PLUGINS=$bin/BSX/plugins"
cmake --build build-dev --config Release --target "${mod}_install"
```

The install target builds the plugin and its companion and installs the matching CMake component. Keep your normal setup for other resources. Launch the game and check `BSX/bsx.log` for `#1 [A] DLL A active.` The starter also logs `points=20 updates=1`.

## Edit while playing

Change `10u` to `20u` in the starter calculation. Save and run this one command in the same shell.

```powershell
cmake --build build-dev --config Release --target "${mod}_reload"
```

The target builds only the calculation and publishes a complete file. Visual Studio, Ninja and Makefile development builds recompile the calculation even when a copied source keeps an older timestamp. The helper checks for updates about twice a second while FRAME is running. Look for `#2 [1] DLL 1 active.`, `points=40` with a higher update count, and `DLL A unloaded. Ready.` Further edits alternate between slots 1 and 2. A queued file alone does not confirm activation.

| What changed | Can I reload it while playing? |
|---|---|
| A score, filter or rule in the companion | Yes. Build the reload target. |
| A HUD label, color or position | Yes, if the companion returns that value and the existing panel already uses it. |
| A panel layout, controls, actions or supported event selections | Yes, after enabling [LIVE](#reload-a-panel-and-its-event-handlers) once. |
| A named setting or counter | Yes. Add a key to the LIVE state in the companion. |
| A decision in an existing hook or a request for an already bound action | Yes, after connecting the resident callback once. |
| A raw draw callback, broader event allowlist, new hook, service binding or direct game call | No. Keep these in the resident plugin and restart after rebuilding. |
| Shared fields or their meaning, even at the same size | No. Bump the model revision and install both DLLs with the game closed. |
| Other resident code or dependencies | No. Rebuild and install with the game closed. |
| Switch between two installed calculations | Yes. Add `ALTERNATE other.cpp` after the LOGIC sources. Call `bsx_reload_request()` from a resident callback. See [Combat Report](../combat_report/README.md). |

## Reload a panel and its event handlers

With `LIVE`, a companion can describe one overlay panel and choose which supported events it wants. The SDK keeps the actual BSX callbacks and widget handles in your plugin. Try [Combat Report](../combat_report/README.md) to see a button, checkbox, slider and event counter change while playing.

1. In your shared header include [reload_live.h](../../include/bsx/reload_live.h) and add a `bsx_live` field. Use the live model macro in place of the ordinary one. Increment the revision if converting an existing model.

```c
#include <bsx/reload_live.h>
typedef struct Meter {
    bsx_live live;
    uint64_t hits;
} Meter;
BSX_RELOAD_LIVE_MODEL(Meter, 2, live);
```

2. Use `bsx_enable_reload(MyMod LIVE LOGIC logic.c)`. While loading, call `bsx_reload_live_subscribe(api, frame, user, "My Mod", BSX_LIVE_HIT)` once and check for `BSX_OK`. In your FRAME handler, keep a zero-initialized `static Meter meter` and call `bsx_reload_live_update(&meter)` every FRAME. Check its return for fallback as above. Install both DLLs with the game closed.
3. Put your controls and handlers in the companion. For example, start with this function and then change the button or calculation and build `MyMod_reload`.

```c
#include "model.h"
#include <stdio.h>

static int calculate(Meter* m) {
    bsx_live* ui = &m->live;
    for (uint32_t i = 0; i < ui->inbox.count; ++i) {
        const bsx_live_event* e = &ui->inbox.events[i];
        if (e->type == BSX_EVENT_HIT) ++m->hits;
        if (e->type == BSX_LIVE_ACTION && e->data.action.id == 1) m->hits = 0;
    }
    char text[80];
    snprintf(text, sizeof(text), "Observed hits %llu", (unsigned long long)m->hits);
    bsx_live_begin(ui, "My Mod", BSX_LIVE_HIT);
    bsx_live_text(ui, ui->unavailable ? "Hit events unavailable" : text);
    bsx_live_button(ui, 1, "Reset");
    bsx_live_status(ui);
    return 1;
}
BSX_RELOAD_EXPORT(calculate)
```

The last argument to `bsx_reload_live_subscribe` sets the allowed events. Combine `BSX_LIVE_HIT`, `BSX_LIVE_DEATH`, `BSX_LIVE_REVIVE`, `BSX_LIVE_KEY`, `BSX_LIVE_WORLD_READY`, `BSX_LIVE_SAVE_LOADED`, `BSX_LIVE_EQUIP` and `BSX_LIVE_UNEQUIP` with `|`, or use zero for UI only. Pass any subset to `bsx_live_begin` on each update. The resident plugin adds and removes subscriptions after accepting the result. Check `unavailable` on subsequent updates. Toggle a failed subscription off and on to retry. Key events are passive observations.

Use the event's `type` to choose `data.hit`, `data.death`, `data.revive`, `data.key`, `data.world`, `data.save`, `data.equipment` or `data.action`. The equipment flags select EQUIP_APPLIED and UNEQUIP_APPLIED. World, save and equipment observations omit borrowed pointers. The inbox keeps the first 64 observations and UI actions in order. Check `inbox.dropped` for overflow. Inputs belong to one update. A new build starts with an empty inbox so a queued click cannot trigger a new control. A rejected trial leaves the original batch for the previous build. Keep essential history in the resident plugin if it must also cover the switch.

Use a distinct nonzero ID for each button, checkbox and slider. `data.action.value` is 1 for a click, 0 or 1 for a checkbox and the current value for a slider. Reserve `BSX_LIVE_SWAP` for an A/B button. See [the common controls](../combat_report/view.h) and [the switchable tracker](../combat_report/targets.cpp).

Call `bsx_live_begin` with an empty title and no widgets to remove the panel. Enable BSX Overlay to see it. Use up to 32 widgets and 127 UTF-8 bytes per label. Malformed descriptions and disallowed subscriptions reject the update. If the overlay is absent or full, logic can run while the helper retries the panel.

## Add named values while playing

Rebuild your resident plugin and companions together once when adopting this LIVE header. Increment the shared revision. From then on, add scalar settings inside the companion without editing the shared struct. In [World HUD Live](../world_hud_live/README.md), only the second DLL knows the alert settings.

```cpp
auto& state = hud->live.state;
auto& combo = state.get<int>("combo", 0);
auto& limit = state.get("limit", 35.f);
if (landed_hit) ++combo;
```

C uses `int32_t* combo = bsx_state_int(&hud->live.state, "combo", 0);`. The [state helpers](../../include/bsx/reload_state.h) support signed and unsigned 32-bit and 64-bit integers, float, double and bool. Use up to 48 nonempty, case-sensitive keys of at most 47 bytes each. A default applies only to a new key. Keep references local to this update.

Unused keys survive A → B → A until game exit. A type mismatch, invalid key, full store or nonfinite value rejects the update. For a new meaning, use a new key. To migrate, read the old value with its original type, copy it by value, then call `state.erase("combo")` or `bsx_state_erase` before storing the converted value. Only a successful update commits changes.

## Read the player and request an action

Add `BSX_LIVE_WORLD` to the resident allowlist, outside the panel's event mask. On FRAME the helper samples `BSX.World/1` every 12 updates. Read `live.world` after checking `ready` and the relevant `has_hp`, `has_position`, `has_dead` or `has_battle` flag. For one extra stat call `bsx_reload_live_watch_stat(id)` before subscribing and check `has_stat`. Missing services leave flags clear.

1. Reserve a stable button ID for each operation. In the resident plugin call `bsx_reload_live_bind_heal(10)` before subscribing. Check for `BSX_OK`. This binding explicitly opts into real healing.
2. In your companion add `bsx_live_button(ui, 10, "Heal 50 HP")` when injured. For its click call `bsx_live_request(ui, 10, 50)`. No request runs during a trial. One request per update is allowed and the host checks the original button click before accepting.
3. On the next update check `ui->receipt.button == 10` and `ui->receipt.result`. When the sampled player key changes, the helper replaces the controls and discards pending clicks from the old panel. The built-in handler rechecks the player and HP, caps the amount at the missing HP and respects BSX.Lua's existing server command gates. Request 1 to 1,000,000 HP. `BSX_OK` means queued. Observe HP separately.

For another service, use `bsx_reload_live_bind(id, handler, user)` with a permanent `bsx_result handler(int64_t value, void* user)`. Validate the argument, readiness and permissions in that resident function. It runs synchronously on FRAME after acceptance. Never reuse that ID for a different operation. A new binding requires a restart.

## Change a hook decision

Keep the hook, callback, ownership and fallback in the resident plugin. Include [reload_hook.h](../../include/bsx/reload_hook.h) on both sides. This works with or without LIVE. See [the resident callback](../world_hud_live/plugin.cpp) and [the replaceable decision](../world_hud_live/alerts.cpp).

1. In the callback initialize `bsx_reload_hook event = {0};`. Set a nonzero `kind`, up to four signed 64-bit scalar inputs and a fallback `result`. Call `bsx_reload_hook_call(&event)`. Use the fallback on zero.
2. In the companion add `BSX_RELOAD_HOOK(decide)`. Implement `int decide(bsx_reload_hook* event)` to write `result` and return 1, or return 0 to decline. Keep it short and thread-safe. It can run concurrently with other decisions and the FRAME calculation. Use only inputs and constants.
3. Rebuild the companion. FRAME defers a swap while an old decision runs. During a swap, on recursive entry or without the export, callers immediately get their fallback. Only the result crosses back. Never pass addresses, retain a packet or access the LIVE state here.

## Keep a Visual Studio project

After steps 1 and 2, you can keep your existing `.vcxproj`. Use CMake only to publish a completed build.

1. In both x64 DLL projects, add the SDK's `bsx/include` to **Additional Include Directories**. Create a shared header containing `#define BSX_RELOAD_OWNER "MyMod"`. Under **C/C++ → Advanced → Forced Include File**, give both projects the **absolute path** to that header. The owner must match the subfolder and companion prefix.
2. In your existing plugin, compile [host.cpp](../../include/bsx/reload/host.cpp) separately with C++17, C++ exceptions enabled and precompiled headers off for this file. For live UI and events, compile [live.cpp](../../include/bsx/reload/live.cpp) with the same settings. Define `BSX_RELOAD_WATCH=1` for development only.
3. Build the calculation alone as `MyMod.A.dll` with C11 or C++17. With the game closed, copy `MyMod.dll` to `BSX/plugins` and `MyMod.A.dll` to `BSX/plugins/MyMod`. Keep compiler output outside the game.
4. While playing, rebuild only the calculation project. Set `$bin` and `$sdk` as above and run this in PowerShell from the folder containing the rebuilt DLL.

```powershell
cmake "-Dsource=$PWD/MyMod.A.dll" "-Dfolder=$bin/BSX/plugins/MyMod" -Dname=MyMod -P "$sdk/bsx/include/bsx/reload/publish.cmake"
```

For distribution, remove the `BSX_RELOAD_WATCH` definition completely and rebuild. Use the same folder layout as below.

## Package for players

Configure a **fresh** build directory without `BSX_RELOAD_PLUGINS`. This disables watching and omits the development targets. Build your plugin and install its component into a clean staging folder.

```powershell
cmake -S . -B build-ship -G "Visual Studio 17 2022" -A x64 "-DCDAL_SDK=$sdk"
cmake --build build-ship --config Release --target $mod
cmake --install build-ship --config Release --component $mod --prefix "$PWD/package"
```

Ship the resident DLL and its matching subfolder together. For the starter, the layout under bin64 is

```text
BSX/plugins/ReloadStarter.dll
BSX/plugins/ReloadStarter/ReloadStarter.A.dll
BSX/plugins/ReloadStarter/LICENSE
BSX/plugins/ReloadStarter/THIRD_PARTY_NOTICES.md
```

Include your own resources and applicable licenses and notices. Only an `ALTERNATE` build needs the B DLL. Keep companions out of the top-level plugin scan. Leave `.next.dll`, `.1.dll` and `.2.dll` out of the package. Each launch starts with A. For the starter, uninstall with the game closed by removing its DLL and matching folder.

## When a reload fails

| Symptom | Check |
|---|---|
| No reload target | Configure the development build with the path ending in `BSX/plugins`. Install that build once with the game closed. |
| A build is still pending | Wait for FRAME and check the log. A queued `<target>.next.dll` can apply on the next launch. To discard it, remove only that file with the game closed. |
| Missing file or dependency | Check the installed subfolder, target name and architecture. Use a self-contained calculation. After fixing a missing initial A, retry with `bsx_reload_request()` or restart. |
| Rejected or declined | Check the owner, export, revision, size and alignment. Returning zero discards changes. If a new calculation declines its trial, the previous calculation runs on the original data in that frame. While no calculation is active yet, a declined one is tried again after 0.5 seconds, then with growing pauses up to 30 seconds. |
| Crashed | The log gives the exception and the place as `DLL+0x...`. In its first update a crash counts as declined. Later, the update stays off until the next reload. Fix the code and build the reload target again. Data outside the model that the code already changed stays changed. This needs a plugin built with MSVC or clang. |
| Release uncertain | Close the game before retrying. The helper stops swaps if it cannot confirm the previous DLL unloaded. |

On FRAME, `bsx_reload_status()` returns the active slot, generation, busy and stopped flags and a borrowed message. The first accepted result starts generation 1. A failed active update returns zero for your fallback. Pending manual requests coalesce.

**Load only trusted code.** Windows runs DLL initialization before the SDK checks the export. Keep the companion synchronous and free of custom DLL initialization, static cleanup, thread-local state, background work, exceptions and borrowed references that outlive the call. BSX API 3 has no unload callback for a loaded plugin. Loading and release run on a worker. Only the wrapped FRAME can try and accept new logic. The helper catches a null pointer or another bad access in the calculation, but not memory the code damaged before that, so the game can still crash.

**Attached debugger.** A debugger keeps the PDB of each DLL it has seen open. With MSVC, development builds give every link its own PDB name in `<build>/<target>_pdb` and delete the old ones when they are free. In your own `.vcxproj`, set **Linker → Debugging → Generate Program Database File** to a name with `$([System.DateTime]::Now.ToString('HHmmss'))` in it.
