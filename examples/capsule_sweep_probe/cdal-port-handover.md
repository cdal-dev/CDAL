# CapsuleSweepProbe integration checklist

## Verdict

Fully ported for the [tested layout](../../docs/pitfalls/README.md#pf-194-a-capsule-hit-led-to-a-scene-node). [Issue #50](https://github.com/cdal-dev/CDAL/issues/50) tracks the remaining road tests.

## Works now

The [native call guide](../../docs/guides/CAPSULE_SWEEPS.md) explains
how to make a bounded closest-hit query on the game thread. The following
names are relative to `cdal::ids`. The crowd test asks for
[every body on the path](../../docs/guides/CAPSULE_SWEEPS.md#every-body-on-the-path)
instead.

| Feature | Required names | Tested database |
|---|---|---|
| Manual capsule queries | `Game::Update`, `PhysicsQuery::ShapeBufferQuery`, `PhysicsQuery::WorldCastShape`, `WorldSystem::sInstance`, `WorldSystem::ActorManager`, `ClientActorManager::ControlledActor`, `Actor::Key`, `PhysicsWorld::Manager`, `PhysicsWorld::ReaderInstance` | Resolved |
| Forward camera | `ViewRenderer::sInstance`, `ViewRenderer::ActiveCameraReference`, `ViewRenderer::CameraPosition`, `ViewRenderer::CameraDirection` | Resolved |
| Crowd test | The names of the two rows above | Resolved |
| Native capsule examples | `PhysicsQuery::ShapeBufferQuery` | Resolved |
| Hit type witness | `PhysicsQuery::HitToRecord` | Resolved |
| Scoped actor lookup | `ClientActorManager::FindActorScope`, `ClientActorScope::Release`, `pa::ClientNormalInGameActor::vftable`, `pa::ClientChildOnlyInGameActor::vftable`, `WorldSystem::sInstance`, `WorldSystem::ActorManager`, `Actor::Key` | Resolved |

## Off until you do something

None.

## I could not do

None.

## Done means

- [x] `DllMain` checks the process and starts the worker. The worker logs `cdal::last_error()` if initialization fails.
- [x] Each feature requires its IDs. Failed hooks report the reason and switch that feature off.
- [x] All hooks use CDAL with the probe name and priority zero. No game address, pattern, executable fingerprint or independent hook library is needed.
- [x] `cdal::build()` selects the checked layout for unnumbered fields. No site pack or bundled helper is required.
- [x] The build uses `CDAL_SHARED` and `cdal.lib`. The example ships no runtime DLL.
- [x] The [build and test steps](README.md) list dependencies, settings and expected results. Check `CDAL/hooks.log` for `Game::Update`, `WorldCastShape` and the optional `ShapeBufferQuery` and `HitToRecord` observations. Check `CapsuleSweepProbe.log` for `Ready`, `Scoped lookup` and `hitType`.
- [x] Before publishing a derivative mod, list CDAL and BSX dependencies on its mod page and follow the [licence](../../LICENSE). This example has no separate release or enrollment.

### Fields to check before supporting another build

These fields have no dedicated offset IDs. The layouts in
[probe.hpp](probe.hpp) and [CapsuleSweepProbe.cpp](CapsuleSweepProbe.cpp)
are candidates for further verification. No new database entries are required
to build the example.

| Structure | Offsets in bytes |
|---|---|
| Context | World system `+0xD8`, physics manager `+0x10`, live world on the global manager `+0x60`, world query interface `+0x20`, cast slot `+0x1F0` |
| Descriptor | Size `0xA8`, layer `+8`, omit one source `+0x20`, shape `+0x28`, local centers `+0x2C/+0x38`, radius `+0x44`, world travel `+0x48/+0x54`, rotation `+0x80`, options `+0x90…+0x92` |
| Result | Collector type `+0x88`, record size `0x58`, fraction `+0`, distance `+4`, point `+8`, normal `+0x24`, body token `+0x40`, source `+0x50`. A list's records start at `+0x10`, behind the pointer, count and capacity |
| Owner | Source link `+0x20`, scene reference `+8`, base adjustment `−0x28`, optional parent `+0x88`, parts `+0x180`, actor binding `+0xB0`, scope `+0x28`, valid byte `+0x10`, actor `+8` |

The horse matched the first node and an actor snapshot. Parent traversal
and the scoped fallback still need live confirmation.

### Optional enrollment

Run from the example directory if preparing a separate enrollment.

```powershell
cdal-studio enroll --name "CapsuleSweepProbe" --author Ratty123 --source . --code
```
