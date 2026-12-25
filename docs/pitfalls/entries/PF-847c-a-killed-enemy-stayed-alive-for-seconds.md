# PF-847c: A killed enemy stayed alive for five seconds

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-25, during an in-game test: scripts still found an enemy that had just been killed.
- **Builds:** Seen in game on 1.0.0.4090. The two flags are the same on 1.0.0.3999 and 1.0.0.4014 (read offline).
- **IDs:** 317, 386, 1062, 7053
- **What broke:** `game.actors()` had `dead = false` for about five seconds after the killing blow. Spell targeting, `game.targeting.around` and `watch_attacks` could pick a falling enemy instead of a living one.
- **Root cause:** The game has two flags next to each other. A fatal hit sets the first one (`FatalFlag`, 7053). The dead flag (317) follows when the game has dealt with the death, and the first one is cleared then. BSX read only the dead flag. The description of 317 already warned that zero doesn't prove that an actor is alive.
- **Fix or workaround:** `game.actors()` has `dying` for the first flag, and the targeting helpers skip an actor with either one. `dead` keeps its meaning. On BSX Lua 0.9.0 or older, read the health with `game.actors.stat(key, 0)`: it is 0 at once.
- **Check that catches it now:** `bsx_lua_abilities` (a dying enemy is no target) and `bsx_lua_snapshot_provider` (the field reaches the script). No offline test shows when the game sets a flag. In game on 25 December 2026 three killed bandits left the searches in the frame that `dying` turned true, about five seconds before `dead`.
- **Lessons:** A downed character that can still be revived has the first flag too, so it isn't proof of a death. When a description says what a flag does not prove, look for the other half before you build on it.
