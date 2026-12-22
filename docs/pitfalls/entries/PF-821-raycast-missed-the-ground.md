# PF-821: A script's raycast missed the ground

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-22, during the in-game check of the clean install.
- **Builds:** 1.0.0.4090
- **IDs:** 5916, 5931
- **What broke:** `game.world.raycast()` gave a point 112.86 m away in the air, while the ground on the same line was 14.5 m away. A ray straight down from 2 m above the ground hit nothing.
- **Root cause:** Two mistakes. (1) The default layer was `0x55` (`Query_Terrain`). In 105 rays it never hit the ground, a rock, a camp object or a character. Its hits lie on multiples of 160 m with a normal along one axis: they are the walls between the game's physics cells. `0x43` gave the same results in the 22 rays that compared them. (2) `raycast()` looked for the terrain only when the physics query hit nothing, so a far wall hid the near ground.
- **Fix or workaround:** The default layer is `0x56` (`Query_TerrainIgnoreSmallObject`), which hits the ground, rocks and objects and none of the walls. `raycast()` returns the nearer of the terrain and the physics hit. Checked in game with the fix on 1.0.0.4090 on 2026-12-22: 10, 30 and 60 degrees down, level, up, straight down, a rock and two cliffs at 156 m and 222 m. A house wall was not tested. With an older BSX Lua, a script can pass `0x56` to `raycast_segment()` or `raycast_dir()`.
- **Check that catches it now:** `terrain_ray_tests` in `bsx/lua/tests/host_tests.cpp` covers the terrain search. Which layer hits what can only be checked in game.
- **Lessons:** A layer's name doesn't say what it hits; measure it in game with a ray straight down, a level ray and a ray at a known object. [PF-102](../README.md#pf-102-open-world-grass-blood-missed-on-layer-0x55-and-030-birth-scale-while-enablevelocitystabilizer-and-20x-per-bone-impulses-launched-dead-ragdolls) moved the blood code from `0x55` to `0x56`, and nobody checked the other user of the same layer. The layer is a number, not a bit mask: two examples got that wrong because the mock world treated it as one.
