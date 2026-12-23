# CapsuleSweepProbe

This standalone Windows x64 ASI tests [native capsule sweeps](../../docs/guides/CAPSULE_SWEEPS.md).
It compares layers, confirms collision owners where possible and records
approximate surface spans. It makes no steering requests. Native calls can
crash the game. Save first and use a quiet area away from combat.

## Build and test

Use MSVC, CMake 3.24 or later and an extracted CDAL SDK with the
[required IDs](cdal-port-handover.md#works-now). From this directory run

```powershell
cmake -S . -B build -A x64 -DCDAL_SDK=C:/path/to/CDAL-SDK
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

If needed, set `CDAL_LIB` to the import library and `BSX_INCLUDE` to the
folder containing `bsx/world.h`. The offline tests need the matching
`cdal.dll` under the SDK's `lib` directory or on `PATH`. They use synthetic
actors and hook local test functions. No game is needed.

## Run a test

1. Check [PF-194](../../docs/pitfalls/README.md#pf-194-a-capsule-hit-led-to-a-scene-node)
   for the supported layout. Use an ASI loader, [CDAL](../../docs/guides/QUICKSTART.md#players)
   and BSX. The hooks require CDAL 0.2 or later with data
   for all required IDs. Tests used CDAL 0.10.0 and BSX 0.8.0. BSX 0.8.0 and older also need
   BSX.Lua, with `SnapshotProvider=1` under `[Lua]` in `BSX.Lua.dll.ini`.
2. With the game closed, copy `build/Release/CapsuleSweepProbe.asi` and
   [`CapsuleSweepProbe.ini`](CapsuleSweepProbe.ini) into `bin64`. Launch
   and load a save. Allow 12 seconds from startup. Check for `Ready` in
   `bin64/CapsuleSweepProbe.log`. Match the process ID in `CDAL/hooks.log`
   if a feature reports a failure.
3. Stand on flat ground with menus closed and tap **Page Down**. Then
   aim the camera level in third person and compare **Page Up** on an open
   stretch and facing a wall 3–4 m away. A high beep means at least one
   hit, a low beep means two misses and a double beep signals an error.
4. Stand near an animal. Press **Ctrl + Page Down** once and stay still
   until the completion beep. The log should end the study with
   `STUDY END steps=66`. Repeat while mounted. Note the pose and target
   separately. The probe does not establish who is riding or driving.
5. Exit the game and remove the ASI and INI. Keep the log for comparisons.

| Key | Test |
|---|---|
| Page Down | Fixed 6 m downward sweep against Terrain and TerrainAndAllBarrier. |
| Page Up | Camera-forward sweep against Terrain and TerrainAndOtherCharacter. |
| Ctrl + Page Up | Same path against TerrainForVehicle and TerrainWithPushableDynamicObject. |
| Ctrl + Page Down | Start or cancel the study. Leaving the game window also cancels it. |
| Shift + Page Up | Start or stop the crowd test. It ends by itself after two minutes, or when you leave the game window. |

Keys are shared with other mods. The probe passively logs up to three
native capsule examples. Only a key press requests new sweeps.

## Change the forward shape

The Page Up tests read `[Forward]` on every tap. The study and downward
control use fixed dimensions. Distances are in metres.

| Setting | Default | Range |
|---|---:|---|
| Radius | 0.36 | 0.10–1.50 |
| Height | 1.80 | Total length including caps, from twice the radius plus 0.02 to 5 |
| TiltDegrees | 0 | Upright at 0, along travel at 90 |
| Reach | 6 | 0.5–20 |
| Lead | 1.25 | 0.5–6 ahead of the controlled origin |
| Lift | 0.18 | 0–2 from the origin's height to the capsule bottom |

## Test a busy street

Press **Shift + Page Up** once in a town, then walk or ride. Four times a
second the probe sweeps from your own position along the camera's level
direction, with the `[Forward]` radius, height, tilt, reach and lift. Each
time it logs four sweeps on the same line:

1. `test=closest`: the closest hit on `All`. It usually ends at your own body.
2. `test=solid`: the closest hit on `Terrain`, such as the ground or a wall.
3. `CROWD layer=All`: every body on the path, closest first.
4. `CROWD layer=Character`: every character on the path.

`mine` counts the hits on you and your mount. They are not listed, and
`first thing` and `first person` leave them out. `mount` is the nearest actor
on your spot whose origin is 0.8 to 3 m below yours. The path then starts at
its feet, `below` metres down, instead of above the people's heads.

`expected` counts the actors with a character row that BSX's actor list puts
inside the path, and `found` those that the `Character` sweep returned. Look
up the `missed row` numbers: insects and some objects have a character row
too, but no body on that layer. `hidden=1` means the closest hit was your own
body with something else behind it. The `CROWD END` lines sum up the run, with
the times in microseconds. `first object` compares sweep 2 with the first hit
in sweep 3 that has no actor. `sooner on Terrain` is mostly an object that has
an actor key. The [guide](../../docs/guides/CAPSULE_SWEEPS.md#every-body-on-the-path)
says which sweeps to use in a mod. A run stops by itself when a sweep returns more
than 256 hits.

## Read the study

- Steps 0–5 vary geometry and test initial contact and the player's vicinity.
  Check `worldCalls=1` and [read the result codes](../../docs/guides/CAPSULE_SWEEPS.md#interpret-the-result).
  A skipped or incomplete step gives no clearance guarantee.
- Steps 6–41 alternate one, four and eight ground queries. `native_us` times
  each instrumented wrapper. `group_us` includes per-call checks within a
  frame. Both exclude the initial player snapshot and worker logging.
- Steps 42–65 select up to 12 nearby actors from at most 256 snapshot rows.
  A moving crowd can change the selection between steps. Compare the intended
  `target` with each hit's `actorKey`. Zero means unknown. `self=1` identifies
  the player. `row` is a character table index when available.
- Each `SPANS` value needs two positive impacts on the intended key and the
  same nonzero `body` group in one frame. Zero means unavailable. Compare
  `before-ignore` with `ignore-source` to check omission of a single source.
  A missed line does not establish the footprint of a wagon or team.

For the next [road tests](https://github.com/cdal-dev/CDAL/issues/50),
compare an animal's center, flank and clear space beyond it. Repeat along
its length. Record the observed contact along with the log and build.
