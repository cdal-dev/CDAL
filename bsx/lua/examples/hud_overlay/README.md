# HUD Overlay

Safe-tier Lua API 4 showcase demonstrating:
- `bsx.ui.mcm` schema-driven settings panel persisted to `settings.ini` with **Reset Defaults** and **Save INI** buttons
- `game.camera.world_to_screen(x, y, z)` 3D-to-2D projection
- `bsx.draw.*` (`clear`, `line`, `rect`, `circle`, `text`, `world_label`) rendered via BSX Overlay's foreground draw list even while the `F10` overlay menu is closed

The reticle follows the center of the overlay viewport. Ctrl+Alt+H toggles the HUD by default. Change the key in the panel to rebind it immediately, then save the INI to keep it. A busy key leaves the previous binding active.

## Requirements
- [BSX Overlay](../../../overlay/README.md) enabled (`[Overlay] Enabled=1`)
- `[Lua] SnapshotProvider=1` in `BSX/plugins/BSX.Lua.dll.ini` for nearby actor health bars
