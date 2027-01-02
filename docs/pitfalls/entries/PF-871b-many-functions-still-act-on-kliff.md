# PF-871b: Many Lua functions still act on Kliff while Damiane or Oongka is played

- **Status:** open
- **Kind:** contract
- **Reported:** 2027-01-02, by the bug hunt before CDAL 0.12.0, from reading the code.
- **Builds:** doesn't depend on the build. Not tried in the game.
- **IDs:** 194
- **What broke:** PF-867b and PF-867d made spawns, ability damage and the player flags follow the character being played. The changelog then read as if all of BSX Lua did. Stat changes, buffs, items, equipment, teleport, movement speed, damage taken and others still act on Kliff. Two work the other way round: `set_damage_dealt` and `game.world.set_pacify_enemies` leave out Kliff, so Damiane or Oongka count as one of the others while they are played.
- **Root cause:** Confirmed in the code: these functions use `ClientActorManager::ControlledActor` (194), or the server and body objects found through it. That slot still holds Kliff while another character is played.
- **Fix or workaround:** Not fixed. The [Lua guide](../../../bsx/lua/README.md#kliff-damiane-and-oongka) lists the functions. Where one takes an actor, pass `game.focused_player().key`.
- **Check that catches it now:** None.
- **Lessons:** Before a changelog entry says "works as Damiane", list what was changed and what was not. Moving these functions to the played character changes what existing scripts do, so that needs a decision and a test in the game for each.
