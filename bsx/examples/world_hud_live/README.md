# World HUD Live

Add a warning panel, new settings and event handlers to a running native plugin. The [resident plugin](plugin.cpp) owns the BSX services and the battle HUD callback. [Basic](basic.cpp) and [Alerts](alerts.cpp) use the same [model](model.hpp). The model knows nothing about the threshold or alert counters.

## Build and install

Use Windows x64, Visual Studio 2022 with Desktop development with C++, CMake 3.21 or later and an unpacked CDAL SDK. You need BSX plugin API 3 and BSX Overlay. For live HP and position, load BSX.Lua with its snapshot provider enabled. Close the game and run PowerShell here after setting your own bin64 path. Use only one plugin named **Native World HUD**.

```powershell
$bin = "C:/Games/Crimson Desert/bin64"
cmake -S . -B build-dev -G "Visual Studio 17 2022" -A x64 "-DBSX_RELOAD_PLUGINS=$bin/BSX/plugins"
cmake --build build-dev --config Release --target WorldHudReload_install
```

## Test without taking damage

1. Load a save and open **F10 → Mods → Native World HUD**. A shows HP, position and **Hook sample 10**. Move a little to check position.
2. Press **Swap DLL** once. Wait for **DLL A unloaded**. B shows **Hook sample 20**. Set **Warn below (%)** around 55 and turn **Preview 10% HP** on and off once. The preview leaves the real HP bar alone.
3. Switch to A and back to B, waiting for the unload message each time. The sample goes 10 then 20. The threshold stays where you put it and **Previews** stays at 1. Named values last until game exit.
4. With **Track equipment** on, change gear, then check **Equipment changes**. Turn tracking off, change gear again and check that the count holds. Re-enable it to resume. Each changed slot can produce an observation. Save and world counts cover completions observed while B is active.
5. The sample runs the same decision as the resident battle HUD callback using a fixed input. Only **Live HUD calls** counts actual requests. Entering or leaving combat may produce several requests. A request alone cannot establish the battle outcome.

If a service or event is unavailable, check `BSX/bsx.log`. Reload and preview work without the world service. Optional **Heal missing HP** requests a real change when injured with preview off. Use it only if you want to heal. After switching characters, wait for the new HP reading and click again if needed. It needs the existing BSX.Lua server command settings and a supported build. Check the HP bar separately after a queued request.

## Edit while playing

Change the score in [basic.cpp](basic.cpp) or copy [alerts.cpp](alerts.cpp) over it in a working copy and add another named value. Build `WorldHudReload_reload` in the same build folder. Check the new slot and unload message. **Swap DLL** returns from a development slot to A. See the [SDK guide](../reload_starter/README.md) for the API, limitations and release packaging.
