# PF-873c: A refusal didn't name the setting that was off

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2027-01-02, by the bug hunt before CDAL 0.12.0. No player or author reported it.
- **Builds:** doesn't depend on the game build.
- **IDs:** none
- **What broke:** With `[Lua] SnapshotProvider=0`, `game.actors`, `game.position`, `game.stats.read`, `game.in_cutscene` and `game.player_state` gave reasons about read locks and ownership. Nobody can tell from them that a setting is off. `game.combat.watch_attacks` gave no reason at all: it returned a handle and its function was never called.
- **Root cause:** The texts are from before the setting existed, when nobody could turn these reads on. `watch_attacks` looks for enemies five times a second through `game.targeting.around` and didn't look at its reason, so a refusal was the same to it as no enemies.
- **Fix or workaround:** All of them name the setting. `watch_attacks` returns `nil` and the reason.
- **Check that catches it now:** `bsx_lua_scope_reads`, `bsx_lua_snapshot_provider` and `bsx_lua_abilities` run with the setting off and look for its name in the reason.
- **Lessons:** When a refusal becomes a setting, change its text to the setting's name. A helper that polls has to tell "nothing there" from "not allowed" before it starts.
