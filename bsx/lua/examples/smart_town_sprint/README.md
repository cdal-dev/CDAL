# Smart Town Sprint

A BSX Lua 5 example created with CDAL Companion's **Visual Flow Builder** (`flow.json` -> `main.lua` + `script.json`):

- Checks **MCM Checkbox** (`Enable town movement boost`), `in_town == true`, and `in_battle == false` using API 5 `game.player_state()`.
- Automatically applies `game.hooks.add('on_move_speed', { mult = 1.40 })` while exploring safely in town and removes it cleanly when combat begins or leaving town.

Approve Changes in BSX Overlay and enable `ServerCommands=1` for the movement hook. The panel remains usable without approval. Check the script log if the speed boost stays on or off unexpectedly. If the host refuses removal, the rule keeps the existing handle and retries while the boost should be off.

See [BSX Lua Examples](../../EXAMPLES.md#example-scripts).
