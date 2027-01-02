# PF-867d: Player damage was refused, and kills didn't count, while Damian was played

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2027-01-01, by a mod author, from two logs on test builds of BSX 0.9.0.
- **Builds:** reported on 1.0.0.4090. The code doesn't depend on the build.
- **IDs:** 10, 62, 191, 194
- **What broke:** As Damian, `game.combat.damage_actor` returned "caster changed". The author's mod writes a refusal only once, so the log looked like two rare failures. Every request was refused. In five fights as Damian, no `kill` event had `is_player_killer`; a session as Kliff had eight.
- **Root cause:** Confirmed in the code: BSX compared the source with `ClientActorManager::ControlledActor` (194), which still holds Kliff while another character is played. `game.actors` gives scripts the played one, from the user actor (62, 191), so the two never matched. The player flags of damage, hit, kill and buff events used the same slot. `game.vfx` took the effect component and the default sockets from it too.
- **Fix or workaround:** The damage request, the check before the server applies it and the player flags use the focused character. Without a verified focus they use the slot, as before. Effects and default sockets use the character in the user actor. The damage scales, life steal and attack speed still act on Kliff only. The author confirmed it in the game on 1.0.0.4090 (2027-01-02): as Damian, `damage_actor` was applied six times with no refusal, and a `kill` event had `is_player_killer`. The attacker, target and buff flags, and the effects, are not checked there yet.
- **Check that catches it now:** `arena_lifecycle_tests` in `bsx/lua/tests/api9_tests.inc` covers who counts as the player. Nothing offline covers the reads from the game.
- **Lessons:** PF-867b was the same mistake in the spawns, and it was fixed only there. Search for every other use of the controlled slot when one turns out wrong. "Refused once" in a mod's log can mean "refused always": look at how the mod logs.
