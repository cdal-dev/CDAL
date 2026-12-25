# PF-844: Hits never saw that a target had no health left

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-24, from the exception log of a test session for [PF-843](PF-843-script-damage-left-enemies-at-zero-health.md).
- **Builds:** Not tied to one build. The log is from 1.0.0.4090, and BSX 0.9.0 has the same code.
- **IDs:** 14, 15, 47, 198, 381
- **What broke:** With blood, hit flinches or one of the kill and hit reaction controls on, a confirmed hit on a living target could end in a caught memory error (more than 18 in three minutes). The check behind it, whether the target has any health left, never gave a usable answer. A hit on an enemy at zero health that the game had not marked as dead yet was treated as a hit on a living one: No Kill Animations and the heavier blood of a killing hit could miss it.
- **Root cause:** The status component holds a pointer to its stat container at `StatContainer` (198). `bsx/lua/blood_physics_runtime.cpp` passed the address of that field to `StatusComponent::GetStatEntry` (47) instead of the pointer stored there. The game then read a wrong object, which faulted or returned something that wasn't health. The other readers in BSX do read the pointer first. The names invite the mistake: 47 is called a `StatusComponent` function and its description said the same, but the object it takes is the stat container.
- **Fix or workaround:** The read goes through `read_health` in `blood_physics_runtime.hpp`, which reads the pointer first and answers only when the entry has a maximum above zero, so a target without health never counts as one that ran out. The description of 47 now says which object it takes. The error is caught and does no harm, so players need no workaround until they have the update. Tried in game on 1.0.0.4090 on 2026-12-25 with Realistic Physics on: hits drew blood and set off flinches, and the exception log had no error from this read.
- **Check that catches it now:** `bsx_lua_api9` checks which object `GetStatEntry` gets, and the answers for a living target, one at zero, one without health and one without a container.
- **Lessons:** A caught error on every hit looks like nothing in the game, so read the exception log after a clean session too. An offset ID says where a member is, not what it holds: check whether it is a pointer before passing it on.
