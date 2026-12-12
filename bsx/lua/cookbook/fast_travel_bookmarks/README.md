# Teleport Bookmarks (`fast_travel_bookmarks`)

Save named world coordinates to sandboxed JSON (`bookmarks.json`), filter waypoints in the BSX Overlay (`F10`), teleport cleanly with terrain snap, and copy shareable waypoint JSON to the clipboard.

Search uses the full name even when a long label is shortened in the list. Teleport, copy and delete act on the highlighted search result. If the file contains invalid entries, you can still use valid ones. Repair the file and reload the script to resume saving and deleting.

## Requirements

- CDAL `0.8.0` and BSX / BSX Lua `0.4.0`
- `[Lua] ServerCommands=1` (for `game.world.teleport`)
- Script `changes` approval (via `Approve BSX scripts.cmd` or BSX Overlay `[Approve Changes & Reload]`)
- `[Overlay] Enabled=1` to open the **Waypoints & Bookmarks** panel (`F10`)
