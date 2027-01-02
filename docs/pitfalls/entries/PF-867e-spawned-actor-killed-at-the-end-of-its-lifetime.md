# PF-867e: A spawned actor was killed at the end of its lifetime, not removed

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2027-01-01, by a mod author, on a test build of BSX 0.9.0.
- **Builds:** reported on 1.0.0.4090. The spawn data is the same on every build BSX spawns on.
- **IDs:** 5825, 6214
- **What broke:** An actor spawned with a lifetime of 20 seconds gave a `kill` event about 20 seconds after the request, as Kliff and as Damian. Its body was still in `game.actors` and `spawned_actors()` 50 seconds after the request.
- **Root cause:** BSX left the end to the game, with the time limit in the spawn data. In the log, that limit brings the actor's health to zero. BSX never dropped its own record either. The limit was always there, at 10 minutes, so nobody had looked at the end.
- **Fix or workaround:** BSX keeps the time itself and logs the actor out, the same way `despawn_actor` does, and drops the record. The game's limit is a minute later, as a backstop. On older builds, call `game.world.despawn_actor` before the time is over. The author confirmed it in the game on 1.0.0.4090 (2027-01-02): once as Kliff and twice as Damian, the actor was gone from both lists 20 seconds after the request, and no `kill` event came.
- **Check that catches it now:** `arena_lifecycle_tests` in `bsx/lua/tests/api9_tests.inc` covers which actors are due and when.
- **Lessons:** Watch a limit that belongs to the game run out once before a guide says what happens then.
