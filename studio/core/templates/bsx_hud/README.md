# {{NAME}}

A C++ BSX API 3 Overlay HUD plugin for Crimson Desert, built on [CDAL](https://github.com/cdal-dev/CDAL).
Consumes `BSX.Overlay.UI/1` and `BSX.World/1`.

**Requires CDAL 0.8 or later and BSX 0.4 or later (API 3 or later) with BSX Overlay enabled.**

## Build

```cmd
cmake -S . -B build -A x64 -DCDAL_SDK="C:\CDAL-SDK"
cmake --build build --config Release
```

Copy `build\Release\{{TARGET}}.dll` into the game's `bin64\BSX\plugins` folder and enable `[Overlay] Enabled=1`. Heal actions also need BSX.Lua with `[Lua] ServerCommands=1`. BSX 0.8 and older need BSX.Lua with `[Lua] SnapshotProvider=1` for the player data too.
