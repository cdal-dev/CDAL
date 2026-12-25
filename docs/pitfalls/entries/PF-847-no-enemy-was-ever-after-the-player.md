# PF-847: No enemy was ever after the player

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-25, by a mod author: `game.actors.has_aggro` answered no for every enemy, also in a fight.
- **Builds:** Read offline and seen in game on 1.0.0.4090. The old code read the same lists on every build.
- **IDs:** 191, 194, 1044, 1069, 1944, 3172, 3580, 3943, 7051, 7052
- **What broke:** `game.actors.has_aggro` returned `false` for enemies that attacked the player. Everything built on it missed them: `use_aggro` in spell targeting, child actors as targets, the enemy filter of Combat Meter and the sprint bump filter of the Havok script.
- **Root cause:** The function copied what the game's own aggro test (3172) and list search (3943) read, and nobody asked who fills those lists. The game fills them on the machine that simulates the actor. For an enemy simulated by the server, the client's lists stay empty. What the client does get for every enemy is its current target, in a message (1944). A second difference: the game compares with the key of the character in focus (191), BSX compared with the key of `ControlledActor` (194). Those differ when Damiane or Oongka is in focus.
- **Fix or workaround:** `has_aggro` reads the current target key (7051) first and the lists after it, and compares with both keys when it is asked about the player. On a build without a value for 7051 it works as before. A script on BSX Lua 0.9.0 or older can use the factions (`game.factions.agreement`) and the distance instead.
- **Check that catches it now:** `bsx_lua_api10` covers an enemy with empty lists and a current target, the second key, and the rule for the last list. No offline test can show that the game fills a field. In game on 25 December 2026 it turned to yes about a second after a bandit was spawned; `bsx/STATUS.md` lists what is not seen yet.
- **Lessons:** Reading the same field as a game function is only half of the contract. Also find who writes it, and on which side. A check that can only answer "no" looks like it works until someone tests the "yes". Then test the "yes" on everything around you: as soon as the check worked, pigeons, a weasel and a dragonfly counted as enemies, because they target the player too. `use_aggro` now also asks the game's own mark on creatures that don't fight (7052).
