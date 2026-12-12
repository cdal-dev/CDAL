# Resume Anywhere (`resume_anywhere`)

Save exact world coordinates (plus optional in-game time and weather) automatically or on demand and warp back on load (`lua_api: 7`).

## Features

- **Dual Storage Fallback:** Writes to `data/last_location.json` and mirrors into per-save `[BSX] CoSave=1` storage (`bsx.save`), falling back to JSON when CoSave is empty or older. The JSON file is shared across saves. The panel shows which stores accepted the position and keeps the previous point if both writes fail. A CoSave-only update requires a game save to persist.
- **While CoSave loads:** Wait for the slot to load before saving, clearing or teleporting. These actions leave the shared file untouched while the slot is loading. Auto-resume waits up to five seconds after world entry. If the slot arrives later, use **Teleport Now** to resume manually.
- **Fast-Travel Guard & Terrain/Prop Snap:** Uses `e.follows_save` to distinguish reloads from map fast-travel, preserves saved elevation above terrain heightmaps under boulders/props, probes surfaces with `game.world.raycast_segment`, and runs a post-resume anti-clip nudge.
- **Fade Curtain:** Masks terrain streaming behind a smooth `bsx.draw` + `bsx.tween` transition. Without Changes approval, auto-resume skips the curtain and teleport.

## Requirements

- CDAL `0.8.0` and BSX / BSX Lua `0.4.0`
- `[Lua] ServerCommands=1`
- Script `changes` approval (via `Approve BSX scripts.cmd` or BSX Overlay `[Approve Changes & Reload]`)
- `[Overlay] Enabled=1` (`F10`) and optional `[BSX] CoSave=1`
