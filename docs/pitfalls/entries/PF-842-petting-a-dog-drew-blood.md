# PF-842: Petting a dog drew blood

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-24, by a player of the Havok Physics script with its Realistic Physics profile.
- **Builds:** Not tied to one build. The game's animation files were read on 2026-12-24.
- **IDs:** 381, 385
- **What broke:** Dogs bled when the player petted them. Horses, and small animals the player picks up, go the same way in the game's files. Hit flinches use the same check, so an animal could flinch too.
- **Root cause:** The player's petting and pick-up animations carry an `AttackCatch` frame event, the one grabs use. The game sends its result to `ClientAttackActorComponent::HandleTargetResult` (381) as a confirmed hit. BSX Lua took every confirmed hit for a wound and never looked at the target's health. [PF-105](../README.md#pf-105-spawnbyevent-mud-footprints-rendered-zero-particles-and-unconfirmed-targetresult-or-canactorscollide-calls-triggered-phantom-0-hp-npc-hits) had filtered out the results that weren't confirmed, but petting is confirmed. Read from the code and the game's action charts, not traced in game.
- **Fix or workaround:** `bsx/lua/blood_physics_runtime.cpp` notes when the server takes health from an NPC (`StatusComponent::ApplyHpDelta`, 385). A hit bleeds or flinches only if the target lost health up to one second before the hit result, or within a quarter of a second after it. Hits on dead or dying targets still bleed. On a build without that hook every confirmed hit counts, as before. Until players have the update, they can turn off Spawn Blood on Hits & Kills, Arterial Spray Bursts and Living Hit Flinches. Tried in game on 1.0.0.4090 on 2026-12-24 with Realistic Physics on: the maintainer found it working, and the log shows blood pools, footprints and spatter from the first fight on.
- **Check that catches it now:** `api9` in the BSX Lua host tests checks the time rule and the list of health losses. Nothing automatic pets a dog.
- **Lessons:** A hit result says that an attack event reached its target, not that it hurt. Before a feature reacts to damage, watch the health, and try the friendly actions too: petting, picking up, grabbing.
