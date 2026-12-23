# Camera position, direction, zoom and free fly

**Research and IDs only, 2026-11-01.** IDs **700-701** describe the selected
camera's cached basis and its writer on 2976/3392/3424/3446/3460. The smallest
later addition is a guarded, copied direction read beside `camera_position`.
**No safe single-site zoom or free-fly policy is established.** This map adds no BSX Lua
host, policy, request, event or C ABI implementation.

**Checked** means inspected binary instructions/data or the supplied mod file.
**Inferred** means a semantic interpretation or proposed design. **Unestablished**
means evidence is insufficient to enable the operation. Game addresses are
hexadecimal **RVAs**, preferred image base `0x140000000`; mod addresses are ASI
RVAs, preferred base `0x180000000`. Field offsets are marked separately.

## Evidence boundary and inputs

CDAL's capability and Lua-gap tables supplied leads, not proof. The mods below were inspected without loading them. Their complete features, renderer hooks and scene-editing systems are outside this camera map.

| Build | Image | SHA-256 |
|---|---|---|
| 2976 | `2976.cddump` | `c2543079f48acf02cc51cf6e165482d379592bc51927a49a06dc813ec3921a9a` |
| 3392 | `1.0.0.3392.cddump` | `fc69f3a905f6739700aecf373ef8a6f732c59ec5befdc81b5df1d239cf21a709` |
| 3424 | `1.0.0.3424.exe` | `d4855c08998638f07fa8fae08bd6249261f10c8fec2215effc29cb339e7fa525` |
| 3446 | `1.0.0.3446.exe` | `fec07be1b725a46624d31fcd74bf3730ea809765226cea6bde01607ab2d79f66` |
| 3460 | `1.0.0.3460.exe` | `4e38ce1d8fe98eee7be0e26026a1d24ea6a17e80aa88e906b5f3ed553af11f63` |

The permitted 3392 EXE was absent; its permitted cddump was used. **3424 was
read, hashed and scanned successfully at the start, then the input disappeared
before the deeper caller audit.** Its saved unique scan and 0x140-byte writer
excerpt include every operand used by IDs 700/701. Their checks on 3424 use that
retained evidence; the other four images were re-read and compared. Extended
3424 sites not captured in that first pass are explicitly unestablished below.
No address is filled by applying another build's RVA delta. This is a partial
five-build caller map, not a completed five-build mutation contract.

| Mod / retained version | File | SHA-256 |
|---|---|---|
| 3580 CrimsonTelescope Zoom V2 / 2.4 | `CrimsonTelescope.asi` | `a9b81b72da897a32711d6ceaf56f1c4e8bf8ff418d49419c372ebecce472389f` |
| 3738 CD Friendly HUD / 2.2.2 | `CrimsonFriendlyHUD.asi` | `c40fe24a79259ae30ca6fcd4d139d373a5b83d24109a18e5d6d53b959ec354e7` |

The [byte witnesses](witnesses/CAMERA_WITNESSES.tsv) contain the four deeper native maps and original writer excerpts for all five builds. `pose_saved` labels are the initial scan captures, including 3424. The scripts and full disassembly behind them ran outside the repository and are not SDK or runtime dependencies. No game process was read, launched or modified.

## Existing IDs and the two additions

**Checked existing identity:** reuse `ViewRenderer::sInstance` (512),
`CameraPosition` (513, offset `C8`) and `ActiveCameraReference` (514, offset
`2A0`). Their five unique resolutions agree with the stored values. The native
reference is a borrowed subobject; adjusting it by `-28` is a native operation,
not permission for a Lua read to dereference it. The established
position contract (`bsx/lua/READS_CONTRACT.md`) already
returns copied world XYZ and must not add sector/origin offsets a second time.

**Checked:** IDs 26 `Camera::WriteZoomFov` and 27 `Camera::ZoomFov` have no stored
values on these five builds and their old `r12 + D8` writer signature does not
resolve. The `selected camera + 9C` path below has a different owner/instruction
contract. Neither old ID is silently retargeted. The new names were checked
against the entire symbol catalog and lock file; no existing ID is renumbered.

| Site / field | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Renderer global slot, ID 512 | `6C8CF30` | `70C9068` | `70CAEB0` | `70CDEA8` | `70D1FB0` |
| Pose writer entry, ID 701 | `38ED860` | `3BBF4A0` | `3BC0AB0` | `3BC23B0` | `3BC5EE0` |
| First direction-store instruction | `38ED96B` | `3BBF5AB` | `3BC0BBB` | `3BC24BB` | `3BC5FEB` |
| Direction member offsets, ID 700 + 0/4/8 | `D4/D8/DC` | `D4/D8/DC` | `D4/D8/DC` | `D4/D8/DC` | `D4/D8/DC` |

**Checked on all five:** the writer loads matrix float32 elements
`[RDX+08/18/28]` into XMM9/10/11 and stores them at renderer `+D4/D8/DC`.
It also copies R8's world XYZ to `+C8/CC/D0` and the 64-byte RDX matrix to
`+48`. These basis components do not receive a sector translation. **Inferred:**
this third view-basis column is the rendered camera's forward axis. The
perspective projection's positive-Z convention is checked in the four deeper
maps; camera-facing sign, normalization and mode coverage still require a live
correlation. This is not the player's facing, compass heading or yaw.

| New ID | Kind | Contract and resolution |
|---|---|---|
| 700 `ViewRenderer::CameraDirection` | offset | `D4` on all five; float3 from the matrix basis, observation only. Match the same unique writer entry as 701, add `10B`, require the exact three store instructions, then read their first displacement at `+4`. |
| 701 `ViewRenderer::WriteCameraPose` | function | Entry RVAs above. RCX renderer, RDX matrix, R8 world XYZ are checked in the saved five-build excerpts. Other origin/local-position arguments and all return slots must be preserved. No callable prototype metadata is published. |

The signature and operand bytes, not an executable version switch, supply the
values. 3424's original full-image scan found exactly one writer match; the
saved operand bytes establish the added recipe's result. A fresh 3424 rescan
remains blocked by the missing input. **702-709 remain unallocated.** Renderer
vtable, composition, FOV-reader, distance-evaluator and packed-transform leads
below receive no ID without the missing fifth-build checks.

## What the retained mods do

**Checked in CrimsonTelescope 2.4:** installer `D830..DDB7` prepares the FOV
hooks. Emitter `D540` reproduces the source load and conditionally substitutes
its mod-owned float before the integer store to camera `+9C`. Emitter `D440`
preserves the original scalar store and conditionally substitutes the mod
float for the blend store. The entry wrapper at `16F60` calls the next function,
preserves RAX/XMM0, then passes the saved R9 camera argument to `ED10`, which
reads/writes `+9C` through guarded copies. The configured target is an angle
(default 7.5 degrees), with key/toggle and ramp state, not a native magnification
request. The composition function has already built its projection when that
post-call adjustment runs; the inline store changes are consequential.

**Checked distance patch:** installer `DDC0` and emitter `D5E0` replace the first
six bytes of the script evaluator. Disabled, the stub executes those bytes and
continues at entry `+6`; enabled, it returns XMM0 = zero immediately. That
bypasses native evaluation for every receiver reaching the patch. It neither
multiplies distance nor compares a controlled-player identity. The retained
E0-offset signature finds 2976, but not the later 1FC-offset evaluator; semantic
cross-build matching was necessary. Successful scan of an FOV site alone does
not make the complete mod compatible.

**Checked in CD Friendly HUD 2.2.2:** resolver `76630` identifies the renderer
using the singleton and two vtable function fingerprints. Reader `776C0`
loads renderer `+428`, copies a `B00`-byte frame block with guarded OS reads,
compares its `+20` stamp before/after, rechecks identities and bounds retries
to three. The native frame-block member is `428` on 2976 but `430` on the three
later re-read images below. 3424's frame member was not captured. Equal stamp
reads do not prove ownership or atomicity. Do not port that fixed `428` reader
or its full frame-block schema into the small direction read.

## Native composition, distance and transform paths

The following table's numeric cells are **checked in the named binary**. A dash
means the 3424 image disappeared before that specific check; it is not a zero
address or an inferred equivalent. The FOV stores and scene-setter entry were
captured on all five in the first scan. None of these sites except the pose
writer is allocated a new ID in this change.

| Site / field | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| View update entry | `38EDBD0` | `3BBFA10` | - | `3BC2920` | `3BC6450` |
| Composition entry | `38EDE00` | `3BBFC80` | - | `3BC2B90` | `3BC66C0` |
| FOV copy store to camera +9C | `38EE049` | `3BBFEE6` | `3BC14F6` | `3BC2DF6` | `3BC6926` |
| FOV blend store to camera +9C | `38EE630` | `3BC050E` | `3BC1B1E` | `3BC341E` | `3BC6F4E` |
| Perspective FOV read | `38EEE19` | `3BC0DDD` | - | `3BC3CED` | `3BC781D` |
| Perspective projection math | `12B8290` | `1492560` | - | `14941A0` | `14972B0` |
| Script distance evaluator | `11B88C0` | `1388E20` | - | `138A9E0` | `138DAF0` |
| Script distance call instruction | `11B949F` | `1389B0C` | - | `138B6CC` | `138E7DC` |
| Camera packed-transform wrapper | `38B7110` | `3B88D20` | - | `3B8BC30` | `3B8F760` |
| Wrapper call to scene setter | `38B723A` | `3B88E4A` | - | `3B8BD5A` | `3B8F88A` |
| General scene-transform setter | `26D4B40` | `28FC480` | `28FD710` | `28FE8C0` | `2901E90` |
| Renderer vtable | `5D20718` | `60DBDA0` | - | `60DFC10` | `60E4240` |
| Projection-metadata writer, virtual +58 | `3B4E940` | `3E289D0` | - | `3E2BB90` | `3E2F6C0` |
| Frame-block load instruction | `3B4E979` | `3E28A09` | - | `3E2BBC9` | `3E2F6F9` |
| Frame-block member offset | `428` | `430` | - | `430` | `430` |
| PhotoCamera vtable | `55CA780` | `5949470` | - | `594D4D8` | `59514D0` |
| FreeCamCamera vtable | `55CA438` | `59497B8` | - | `594D820` | `5951818` |
| Both cameras world-position getter | `38B7270` | `3B88E80` | - | `3B8BD90` | `3B8F8C0` |

**Checked on 2976/3392/3446/3460:** the view update loads the selected reference
at renderer `+2A0`, derives base `-28`, and passes it as R9 to composition (RCX
renderer, RDX view-matrix output, R8 projection-matrix output). Composition
selects/blends camera records, copies FOV from reference `+74` to camera `+9C`
and has a separate blend store there. Its perspective path reads `+9C`, converts
degrees to radians, and constructs a projection using the half-angle tangent;
there are also non-perspective/empty-state branches. Width/height and near/far
values remain native. This is not a one-value getter.

The enclosing update then obtains camera world XYZ through virtual `+2B8`,
obtains packed local/cell data, and dispatches the pose writer through renderer
virtual `+270`. It later reads camera `+9C` again for projection metadata at
virtual `+58`; that writer updates renderer projection storage and frame-block
FOV extents (`+850/854`) and near-plane data (`+860`). A hook that substitutes
only the first perspective XMM0 read would leave these consumers inconsistent.
Later builds also have an optional correction call after composition. A recipe
that resolves merely the call immediately before ID 514 therefore picks the
wrong function on those builds; the checked composition call is the one after
the four matrix-initialization stores.

**Checked on the same four builds:** the script evaluator returns a float in
XMM0 from RCX's transition fields. On 2976 elapsed/target/previous members are
`1E0/1D8/1DC`; later they are `1FC/1F4/1F8`. Above the `0.25` threshold it
converts the unsigned target to float; otherwise it clamps elapsed/0.25,
uses native easing selector 5 and blends with the previous float. A caller
loads the script from camera component `+340`. **Inferred:** its role is a
camera distance setting from this consumer and the mod's patch. Its units,
complete mode ownership and collision behavior are unestablished. A future
distance multiplier here would be a dolly policy, not optical magnification.
No prototype is published without the 3424 function/caller check.

**Checked on the same four builds:** the camera transform wrapper takes RCX
camera and RDX packed transform; camera's scene link is `E0` on 2976 and `E8`
later. It checks the linked subobject/flag and calls the general scene setter
with adjusted scene receiver, a local packed buffer and R8B/R9B = 1. Without
that link it copies the packed transform into camera `+50`. The general setter
has other scene callers. A return-address filter establishes only that caller,
not player ownership, lifetime, legal mode or streaming safety.

**Checked on the same four builds:** RTTI finds both `pa::PhotoCamera` and
`pa::FreeCamCamera`, with the same world-position getter at virtual `+2B8`.
Those class names do not establish a safe create/activate/deactivate request.
No complete native camera-mode builder, ownership transfer, input takeover or
restore transaction was established in the examined paths. The
existing five-build position evidence (`bsx/lua/READS_CONTRACT.md`)
also records those vtables; its 3424 values are prior evidence, not a replacement
for the missing deeper check.

## Controlled identity, request classification and threads

**Existing contract:** the controlled player is reached through WorldSystem
ID 1, ActorManager offset 193 and controlled-actor offset 194, with manager
vtable 82 and actor vtable 6. These signatures were rechecked on the four
available images. The 3424 branch uses the established position contract;
its full ownership path was not independently re-audited here.

**Checked on the four deeper maps:** ID 186 sits after PlayerCameraComponent's
script operation, with RDI the component and script at `+340`. The surrounding
path has an actor scope and actor guard bytes; it is not a final selected-camera
singleton. A future mutator would need a fresh equality between that scoped
actor and the controlled actor, plus a witnessed link to the currently selected
renderer camera. Vtable IDs 201/202 identify the script family; they do not
establish that equality. All five ID-186/201/202 signature resolutions were
captured successfully, but calling-thread identity is absent from offline
instructions.

| Build | ID 186 site (checked resolution) | Engine hook thread / equality to BSX FRAME | Controlled actor equals selected camera owner |
|---|---|---|---|
| 2976 | `C2740E` | Unestablished | Unestablished |
| 3392 | `D5669F` | Unestablished | Unestablished |
| 3424 | `D56E9F` | Unestablished; deeper audit interrupted | Unestablished |
| 3446 | `D56F5F` | Unestablished | Unestablished |
| 3460 | `D5839F` | Unestablished | Unestablished |

**Classification:** cached direction is a read. A future FOV override belongs
to the compiled [typed policy framework](../../bsx/lua/POLICIES.md), subject to its
ownership and native-register contracts. It is not a typed client request:
no camera builder reaching sender 335 was established in the inspected paths.
The [request pipeline](REQUEST_PIPELINE.md) does not authorize synthesizing a
camera packet or calling the sender directly. A native free-camera mode would
require its own checked entry/exit contract before choosing a request or policy
implementation; the existence of a vtable is insufficient.

## Exact scope for a later implementation

**Proposed read design, not implemented:** API-3 `game.camera.direction()` may
return copied `{x, y, z}` or `nil, reason`, using the existing safe camera-position
adapter's exact-build, declared-ID, callback and guarded-copy rules. Declare
IDs 1, 6, 82, 193, 194, 512, 514 and 700; ID 701 is a research/trace anchor and
is not called or hooked for this read. In a normal host game-thread callback:

1. Require a controlled player and read a nonzero renderer root/vptr and
   selected-reference token. Do not adjust/dereference the reference.
2. Copy the three floats twice with SEH on every copy; recheck the entire
   controlled-player/root/vptr/reference path. Refuse differences, faults,
   non-finite data or zero length. No retry loop, native scope or native call.
3. Return the copied **raw basis vector**. Do not normalize silently or add
   origin data, and do not return yaw/heading or imply a unit vector. Callers
   may normalize their copy for local calculations after checking its length.
4. Retain no game pointer or result cache across callbacks. Loading, switching
   cameras and teardown may make the result unavailable. Stable double copies
   cannot rule out ABA reuse, a stale cache or every concurrent writer.

The minimal implementation can share the current position guard without a new
renderer-vtable ID. A nonzero stable vptr is a consistency check, not a proven
class/ownership witness. Adding `direction` must not silently promote the
observation to a fresh-frame or ordinary-player-camera guarantee. Fake-host
checks should cover relocated offsets, undeclared/missing IDs, unknown builds,
faulting and changing copies/tokens, non-finite/zero vectors and no native calls.

**Proposed zoom contract:** keep `game.camera.zoom(factor)` unavailable, with a
specific reason: ordinary-player camera ownership and a coherent single native
FOV site are not established. The unavailable path performs no game reads,
hooks, writes or sends. Do not expose Telescope's zero-distance bypass as zoom.

If later evidence closes those blockers, the intended operation is optical
magnification: finite factor `1..8`, 1 neutral, perspective angle
`2*atan(tan(native_fov/2)/factor)` with unit conversion at the native boundary.
This bound and formula are a **proposed API choice**, not a discovered game
range. It must adjust one freshly selected ordinary-player camera FOV value
before **all** projection and metadata consumers, while retaining native aspect,
near/far planes, interpolation, collision/distance, orthographic cameras,
cutscene/photo selection and other actors. No such safe single site is verified
here. Writing only an output matrix, only XMM0 at the reader, or camera `+9C`
after composition fails that coherence condition.

A later approved policy must use one compiled per-name default-off gate, Changes
folder/hash approval, one owner and a FRAME-published atomic scalar. Its native
detour must freshly verify controlled ownership, forward the original chain
exactly once, preserve all native arguments/register outputs/return slots,
propagate native faults, and run no Lua, logging, allocation or blocking work.
Unknown mode, ownership, lifetime, build or non-finite native data forwards
unchanged. The weather getter wrapper is not an ABI template for this larger
camera function. A typed native mode is preferable only if its own constructor,
entry, ownership and cleanup are proven; no fabricated mode/descriptor is allowed.

**Cleanup/save/reload design:** clear policy publication before script stop,
error, reload, approval loss and teardown; clear it at save/load/world-change
invalidation and require explicit reacquisition after readiness. Never restore
a cached game pointer or a captured FOV into a replacement camera. Hooks, if
later installed, keep forwarding when disabled. No camera native state or
active policy should be persisted into co-save. The read has no native cleanup
and persists no pointer. Actual save serialization and restoration of modded
camera state are **unestablished**; this research performs no mutation and
therefore cannot demonstrate reversibility in game.

Free fly remains excluded. Do not substitute player teleportation, raw actor
position writes, a scene-transform override or a renderer matrix replacement
for a verified native mode. Keep native ownership, streaming, input capture,
cutscene arbitration and teardown intact.

## The main update, photo mode and the sun (2026-12-23)

Read offline from 1.0.0.4090, with the same functions compared on 1.0.0.4014. RVAs are 4090's.

Seen in game on 1.0.0.4090 (2026-12-23, two runs, 928 readings, FSR on): photo mode was found on and off twice, the view
matrix and the projection put the character where the picture shows them, with the zoom and in photo mode too, and the sun
stood where 6685 says. The projection never had a sub-pixel offset (`m[8]` and `m[9]` were 0). The moon was below the
horizon and wasn't compared.

- **Order in one main update (`3DD95D0`):** ComposeCamera (`3DD9840`), then an optional correction of the projection in
  place (`3DD93D0`, behind two config switches at `708BBC8` and `708BC18`, using camera `+118` to `+120`), then the camera's
  world position, the pose writer (virtual `+280` here, `+270` on older builds) and last the projection writer
  (virtual `+58`). The projection the game stores is therefore the matrix as it stands when the pose is written.
- **Camera list:** ComposeCamera blends the records at renderer `+1B8` (count `+1C0`). A record starts with a reference
  `28` bytes into its camera. The camera ComposeCamera gets in R9 is the destination, a generic one.
- **Photo mode:** the photo camera (class of 3984) exists from game start. Entering photo mode (`1379D10`) puts it in that
  list through `C5D2B0` and `3DDB1C0`; leaving it (`1379E50`) takes it out through `C5D620`. No other caller passes the
  photo camera's index.
- **Sun and moon:** `[[1] + 331] + 6684` is a block of per-frame scene values, with the unit vectors to the sun at 6685 and
  to the moon at 6686. `ConditionData_CheckLookAtSunDirection` (3266) reaches them through virtual `+140` of an actor
  component and compares the camera's forward direction with the sun if its Y is above 0 or above the moon's, else with
  the moon. The gimmick target `SunDirection` (`1514540`) reads the same field. The code that computes the vectors is
  protected and was left alone. Two more vectors at `+2C0` and `+2D0` are not identified, and the light's colour and
  strength were not found.

## Remaining evidence and live acceptance

The offline completion prerequisite is restoration of the same 3424 image (or
an explicitly approved replacement), then fresh final-ID resolution and the
composition, projection, distance, transform, frame-block and ownership checks
marked absent above. Broader native IDs cannot be assigned from the four-build
results. No extra ID is needed merely to document an unsafe candidate.

Live checks are **not run** and must be separately authorized. A later observer
should record bounded scalar samples, thread IDs and lifecycle generations,
forward all native calls unchanged and avoid retaining game pointers:

- Correlate cached direction/position with the rendered view: stationary camera
  pan, known front/right/up turns, orbit, aim, telescope and photo/cutscene modes.
  Establish sign, length, stale intervals and switch ordering rather than assume
  a compass convention. Verify missing-player/loading observations refuse.
- Correlate the scoped ID-186 actor, controlled actor and final selected camera
  within the same observed native path, including mount, spectator/photo,
  cutscene, title, death/respawn, fast travel and player replacement. A matching
  sampled pointer or same thread alone does not establish lifetime ownership.
- Compare composition, distance evaluator, pose writer and BSX FRAME thread IDs
  and reentrancy on each intended build/mode. Measure bounded read cost and
  mismatches during resize, camera changes and load; static disassembly supplies
  no caller-thread guarantee.
- Only after a coherent site and owner are proven, test neutral/active zoom,
  native zoom ramps, aspect/near/far consistency, walls/collision, non-player
  cameras and third-party hook coexistence. Native and metadata FOV must agree.
  Stop/reload/error and approval removal must return to native behavior without
  stale writes; test save/load, exit/re-entry and repeated ownership changes.
- Free-camera exploration requires an observation of the native mode's full
  entry/exit and streaming/input cleanup first. No enabled free-fly experiment
  follows merely from these IDs.

Python/generator/docs validation checks database and documentation consistency;
it is not camera gameplay, mutation safety, lifetime or calling-thread evidence.
