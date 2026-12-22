# Movement on foot and horseback without simulating Shift

The same input hooks can request a walk, jog or sprint on foot and a walk,
trot or gallop on horseback. Keep the steering vector constant and change
which native action queries you answer. Walking alone can reach input
band 3.

The [standalone C++ example](../../examples/horse_input_probe/README.md) uses CDAL
hooks. It sends no W, Shift or controller events. These are experimental input
requests. The game still chooses the gait, applies its timing and stamina rules
and handles braking. See the [on-foot and mounted test results](../pitfalls/README.md#pf-193-the-base-input-hooks-missed-the-horses-action-checks)
for the builds and limits of the evidence.

## What to request

Hold one key at a time on clear ground. Release it and come to a stop between
trials. The example uses the same forward vector for each test. The gait
columns describe what the tester saw. The probe records input and conditions.

| Key | On foot | On horseback | What to supply when the game asks |
|---|---|---|---|
| F3 | Walk | Walk | Forward only. Leave all action answers unchanged. |
| F5 | Jog | Trot | Add `Key_Run` for matching movement conditions and worker queries. |
| F6 | Untested | Trot with acceleration | Keep Run. Also allow `Key_Run_Once_AccByInput` in the movement worker. |
| F7 | Sprint | Gallop | Keep Run and worker acceleration. For movement conditions under Standard controls, allow `Key_Run_Press` after 200 ms and `Key_Run_Once` only on the first accepted forward update. |

Allow the first eligible acceleration request immediately. Start a 500 ms
cooldown only when you supply an acceleration response. Keep it per actor
and per command, even when the game changes threads. This spacing is a test
setting. The Press threshold comes from the input map. Both sprint and gallop
triggered Press queries. The probe supplied no Once response.
Leave Dash and Brake alone. Classic controls may take a different branch.

## 1. Follow the vector through the copy

Use the named constants under `cdal::ids`. The table gives the numbers for
[looking them up](../reference/builds.md). Require all IDs for each feature
and check each shared hook installation. Several IDs describe addresses only.
Verify the observed layouts and calling conventions again after a patch.

| ID | Name | What to check |
|---|---|---|
| 185 | `ClientInputActorComponent::ControlGateBranch` | RDI holds the input component. Compare BL with `PlayerInputMode` (764). Leave the mode unchanged. |
| 6553 | `ClientInputActorComponent::MoveVectorAfterRead` | RAX points to a borrowed pair of floats. Redirect RAX to a stable, mod-owned pair for this copy only. Never write into the original pair. |
| 5276 | `Unclassified::ProperHorseControlsSiteD` | Check the pair stored at component +0x48. This site can also run when the update skipped the read. Require a matching redirect first. |

**On foot**, supply `(0, 1)` to the controlled player's input component.
Check for `player-forward` and the stored pair on the local line. No mount
or seat lookup is required for this owner.

**On horseback**, check the horse's own component. Both the rider and the
horse can receive updates in the same controller mode. The probe supplied
forward to both verified owners. The horse started walking without an extra
`MoveUp` or `VehicleAccelerate` response.

At 5276 the processed pair at +0x38 and the strength band at +0x94 still
describe the previous update. Look across several updates.

**For camera-independent steering**, keep your direction calculation.
Replace both the fixed pair in `onAfter()` and the exact-forward `straight()`
check in `onStored()`. Compare the stored pair with the vector you requested
for that component. Otherwise an angled vector can steer the horse while the
action logic waits forever for `(0, 1)`.

## 2. Identify the actor before answering

The active reader gets a context and a hash. Many actors share the context.
The [probe callbacks](../../examples/horse_input_probe/HorseInputProbe.cpp)
identify the caller in two places.

| ID | Name | How to scope the request |
|---|---|---|
| 2337 | `Unclassified::KeyedWorldLookup` | In `onKeyed()`, read the control owner at `[RCX + 8]` and the action hash at `[[RDX] + 8]`. Save the previous thread-local state, set the actor and hash while calling the original, then restore it. A positive condition passes when 2337 returns **zero**. Preserve that result. |
| 1913 | `NormalMovementMethod::UpdateMovementRecordCall` | In `onWorker()`, check that RCX and RDI both point to the movement method and read its owner at `[RDI + 0x20]`. |
| 1125 | `NormalMovementMethod::UpdateWorker` | In `origin()`, accept worker queries only from this function after 1913. An unrecognized caller gets the original answer. |

Resolve the controlled actor through `WorldSystem::sInstance` (1),
`WorldSystem::ActorManager` (193) and `ClientActorManager::ControlledActor` (194).
Use `Actor::Components` (195) and `Actor::Key` (306). On foot, match the
input owner directly to the controlled player. For a second owner, the
[`paired()` check](../../examples/horse_input_probe/probe.hpp) requires the
rider's link to name this mount and seat zero, the mount's enabled driver
seat to name the rider, and the mount's input slot to match this component.

Keep a record per owner only after confirming the vector copy. Match the
command, owner, component and input context on the querying thread. The
example expires records after 80 ms and rechecks input blocks for both
owners and the driver's seat for the mount. Saving an address for comparison
does not keep the game object alive.

## 3. Hook the reader the game actually uses

The same virtual slots have two implementations. The layered functions have
historical names in CDAL. Hooking only the [base readers](../research/INPUT_SYSTEM.md#call-and-ownership-contracts)
can leave both counters at zero even while 2337 checks Run.

| Virtual slot | Base context | Layered context seen in both tests |
|---|---|---|
| +0x48 · vector | 408 `InputContext::ReadActionVector` | 2303 `RadialCursor::CheckActionB` |
| +0x40 · active | 409 `InputContext::IsActionActive` | 5126 `Unclassified::KeepTwoHandedWeaponSelectedFunctionE` |

`identifyContext()` recognizes the base table (414) or verifies both layered
slots. The [table reader and action rules](../../examples/horse_input_probe/probe.hpp)
use separate layouts. The active and mask bytes are +0x5E and +0x78 on the
layered action, +0x1C and +0x1D on the base action.

In the active hook, call the original `bool(context, uint32_t hash)` first.
Preserve true. Only add true for a [requested action](#what-to-request) when
the action is known, inactive and unmasked. Respect `InputContext::AcceptEvents`
(411), `ClientInputActorComponent::MoveBlocked` (413), its adjacent action
block, real steering, brake, focus loss and release. Never force 2337 to pass
or change the shared action table.

### Action hashes

These are game action hashes. CDAL ID 407 is `InputMap::HashActionName`.
The example uses precomputed values to avoid allocating in the hooks.

| Action | Hash | Action | Hash |
|---|---|---|---|
| `MoveAnalog` | `0xF623030B` | `Key_Run` | `0x9D910FC4` |
| `Key_Run_Once` | `0x6E1DFF47` | `Key_Run_Press` | `0xB5E8B03C` |
| `Key_Run_Once_AccByInput` | `0xEDD763DD` | `Key_Brake` | `0x377B9DB8` |
| `MoveUp` | `0xE644CE16` | `VehicleAccelerate` | `0xD20DE77E` |
