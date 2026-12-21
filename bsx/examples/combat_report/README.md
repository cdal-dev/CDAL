# Combat Report

Switch the controls, event subscriptions and calculation of a native BSX overlay while playing. [The resident plugin](plugin.cpp) owns the live history and the settings. [The shared model](model.h) and [panel helpers](view.h) let the companions work on copies. For your own plugin, follow [the SDK steps](../reload_starter/README.md#reload-a-panel-and-its-event-handlers).

## Build and install

Use Windows x64, BSX plugin API 3, BSX Overlay, Visual Studio 2022 with Desktop development with C++ and CMake 3.21 or later. Run PowerShell in a working copy of this example in the unpacked SDK. Close the game for this step. Set `$bin` to your own bin64 path.

```powershell
$bin = "C:/Games/Crimson Desert/bin64"
cmake -S . -B build-dev -G "Visual Studio 17 2022" -A x64 "-DBSX_RELOAD_PLUGINS=$bin/BSX/plugins"
cmake --build build-dev --config Release --target CombatReport_install
```

## Switch controls without fighting

1. Open **F10 → Mods → Combat Report**. DLL A shows [Skill mix](skills.c). Turn on **Sample data** and **Last 8 only**. Skill 41 appears on 5 of 8 hits.
2. Press **Swap DLL** once. DLL B shows [Target focus](targets.cpp) and target 7 on 4 consecutive hits. Wait for **DLL A unloaded**. Scroll down for the tracker.
3. Press **Test +1**. Test clicks should increase by one. Move **Goal** to 17. Switch to A and back to B. The tracker disappears and returns with the same goal and test clicks. Both checkboxes stay checked.
4. **Reset tracker** clears its local counts and test clicks. Live totals stay untouched. Test clicks never generate combat events.

## Switch event subscriptions

Turn **Sample data** off. On B with **Count deaths instead** off, get hits until the local hit count changes. Check the box and get another hit. The death count should only grow on a death observation. Uncheck it to resume the previous hit count. Events while a counter was off are skipped. The global totals at the top keep observing all three event types throughout.

## Publish another layout

Start on B. In a disposable copy of the example, replace the contents of `skills.c` with [variety.c](variety.c), leaving the shared headers unchanged. Build the following target with the game still running.

```powershell
cmake --build build-dev --config Release --target CombatReport_reload
```

Look for **Skill variety** in slot 1 or 2 and **DLL B unloaded**. The tracker changes to **Last live skill** and **Test +5**. Press it to add five to the same test counter. Get a hit to update the skill key. Press **Swap DLL** to return to the installed A. Undo your source edit before the next full install.

In `BSX/bsx.log`, check the active slot and the unload confirmation for every swap. Look for subscription and panel changes and compare totals across builds. New events can increase them. **Event unavailable** means the selected event could not be subscribed. You can still try the controls.

Totals count HIT, DEATH and REVIVE observations from all actors. A hit does not establish damage or kill credit. Keys can be unknown. Title, loading and a new combat generation clear live history. The panel uses at most the last 32 hits.

With the game closed, uninstall by removing only `BSX/plugins/CombatReport.dll` and its matching folder. See [packaging and troubleshooting](../reload_starter/README.md#package-for-players) for the developer files and failure behavior.
