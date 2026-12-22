# PF-821b: A script's raycast doesn't say which character it hit

- **Status:** open
- **Kind:** contract
- **Reported:** 2026-12-22, while PF-821's fix was checked in game.
- **Builds:** 1.0.0.4090
- **IDs:** 304, 305, 5916
- **What broke:** `actor_key` was 0 in every hit of `raycast_segment()` and `raycast_dir()`, also where the ray ended on a person. The `raycast_projectiles` and `spellcraft_recipes` examples wait for an `actor_key` to pierce or damage a character directly, so that part only works in the mock world.
- **Root cause:** Not known. Layers `0x55` and `0x01`, which the examples used for characters, hit no person or deer at all. A sweep of layers 1 to 200 found 51 that hit both of two people, judged by the distance, and none of them gave a key.
- **Fix or workaround:** Find characters with `game.actors.nearby` and compare their distance to the ray, as `hit_radius` in `abilities.lua` does. For a clear line of sight, the default layer `0x56` works, because it passes through characters.
- **Check that catches it now:** none. The mock world gives a key, so the examples' tests pass. It needs a ray at a known character in the game.
- **Lessons:** A mock that answers more than the game does hides a feature that never worked. When a mock is the only proof, say so in the example.
