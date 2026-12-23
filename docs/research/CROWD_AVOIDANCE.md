# How the game's characters step around each other

A mod that moves a character through a city wants to know who is in the way. The game answers that for its own characters with one object of the class `pa::gameClientScript::RVOScript`. RVO is the usual short name for this kind of avoidance. This page says what is known about it.

**Checked** below means read offline in the disassembly of 1.0.0.3999, 1.0.0.4014 and 1.0.0.4090. Nothing here was run in game, and none of it is an interface to call yet: the layouts of the structures it fills are not established. For finding free space today, use [capsule sweeps](../guides/CAPSULE_SWEEPS.md) and the actor list of [`BSX.World/1`](../../bsx/README.md).

## The IDs

| ID | Name | What it is |
|---|---|---|
| 7040 | `pa::gameClientScript::RVOScript::vftable` | The class |
| 7041 | `RVOScript::sInstance` | The address of the pointer to the one object; null until the game has made it |
| 7042 | `RVOScript::BuildInput` | Slot 1: collects what is around an actor |
| 7043 | `RVOScript::Evaluate` | Slot 2: decides whether the actor's way is free |
| 7044 | `RVOScript::EvaluateForActor` | Runs both for one actor and changes nothing on it |

## Checked: the path of one question

1. The caller holds the actor's read lock (`ReadLockScope::Acquire`, 319).
2. `BuildInput(object, input, actor, distance, ...)` fills `input`, a structure on the caller's stack. The fourth argument points to a float, which `EvaluateForActor` takes from its component at `+0xC8`. A fifth argument is a reference-counted object the caller releases afterwards.
3. The caller prepares a result structure: two floats at `+0xF8` and `+0xFC` start as `-1`, and the float at `+0x100` as the largest float there is, because the nearest neighbour wins.
4. `Evaluate(object, actor, input, dry_run, result)` returns in `AL`:

   | AL | Meaning |
   |---|---|
   | 0 | Nothing in the way |
   | 1 | Nothing to do: a distance test at the start of the function ends it |
   | 2, 3 | A neighbour is in the way, at two levels |
   | 4 | Nothing to do: the actor hardly moves |

   With `dry_run` set to 1 the result is not written to the actor. The neighbours it compares are records of `0xF8` bytes, and the nearest one is copied to the start of the result.

`EvaluateForActor` does exactly this with `dry_run` set, and returns nonzero in `AL` when the answer is neither 2 nor 3. It also hands back the byte at `+0x51` and the `u32` at `+0x54` of the result; what they name is not established. It returns "free" at once when the component's switch at `+0xCC` is off or its distance is not above zero. No code calls it directly. It is reached through a table, so what asks for it is not established either.

The other user is `NPCMovement_Path`, slot 11 (`0x14FAE90` on 1.0.0.4090). It asks the same two questions while it moves a character along a path, and reads the same status numbers.

| Place | 1.0.0.3999 | 1.0.0.4014 | 1.0.0.4090 |
|---|---|---|---|
| 7040 | `5CEF800` | `5CEF800` | `5CF3500` |
| 7041 | `6FC9420` | `6FC9420` | `6FCD4A0` |
| 7042 | `1425590` | `1425660` | `1427C10` |
| 7043 | `1425D50` | `1425E20` | `14283D0` |
| 7044 | `6A4280` | `6A4280` | `6A44B0` |

## Not established

- The layout of `input` and of a neighbour record, so a mod can't make them itself.
- Which thread asks, and whether the player's own character is ever asked about.
- Whether anything outside `NPCMovement_Path` acts on the answer.

## What to check in game first

Observe, don't call. With a hook on 7043 that only counts and copies `AL`, walk an ordinary character past a crowd, and compare the counts of 0, 2 and 3 with what is on screen. Note the thread. Only when the numbers fit is it worth mapping a neighbour record.
