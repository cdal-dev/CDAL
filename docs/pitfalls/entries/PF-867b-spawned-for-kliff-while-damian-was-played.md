# PF-867b: A friendly spawn was sent kilometres away while Damian was played

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2027-01-01, from a mod author's log on a test build of BSX 0.9.0.
- **Builds:** reported on 1.0.0.4090. The code doesn't depend on the build.
- **IDs:** 62, 191, 194, 5825
- **What broke:** `game.world.spawn_actor` with `mode = "friendly"` worked as Kliff. As Damian, the actor appeared beside the player and read about 6,700 m away roughly a second later, every time.
- **Root cause:** Confirmed in the code: BSX took the summoner and the default position from `ClientActorManager::ControlledActor` (194). That slot still holds Kliff while another character is played; the played one is in the user actor (62, 191). `spawn_prop` did the same. Inferred, not seen: the game keeps a friendly summon near its summoner, so it moved the actor to Kliff. A wrong position read at the world's origin is not ruled out.
- **Fix or workaround:** Both spawns use the verified focused character. The server falls back to Kliff when it can't summon for that character. `summoner_key` in `spawned_actors()` says who it was. On BSX 0.9.0, spawn friendly actors only as Kliff. The author confirmed it in the game on 1.0.0.4090: as Damian, the actor appeared 3.1 m from her and stayed, with her as the summoner.
- **Check that catches it now:** `arena_lifecycle_tests` in `bsx/lua/tests/api9_tests.inc` covers the choice of the summoner.
- **Lessons:** "The controlled actor" is Kliff, not the played character. A feature that acts for the player has to ask for the focused character, and be tried once as Damian.
