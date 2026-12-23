# Menu pause behaviour: five-build contract

**Result: no safe single-site `game.rules.menu_pause(mode)` is established.**
Keep the policy unavailable. The two supplied mods change different parts of
menu-time composition; neither establishes the player's ownership of a
particular menu. This is research and ID coverage only. It changes no BSX Lua
host, policy registry, INI schema, public C ABI or native runtime behaviour.

**Checked** means instructions, data or retained mod files were inspected.
**Inferred** labels interpretation and a future design. **Unestablished** means
the evidence is insufficient to enable a policy. Every game address is a
hexadecimal **RVA**, preferred image base `0x140000000`; ASI RVAs are relative
to the named mod, preferred base `0x180000000`. Field offsets are labelled.
Database status is `resolved`, not an in-game verification claim.

## Inputs and reproduction

Existing IDs 140, 217, 323 and 325-330 were inspected first and reused. The [typed policy framework](../../bsx/lua/POLICIES.md), [client request boundary](REQUEST_PIPELINE.md) and guarded-read contract (`bsx/lua/READS_CONTRACT.md`) constrain any later work.

The 2976/3392 inputs are memory images; the three later inputs are EXEs.
The supplied 3392 EXE was absent, so the explicitly allowed cddump was used.
No game process was started, attached to, dumped or changed.

| Build | Read-only image | Bytes | SHA-256 |
| --- | --- | --- | --- |
| 2976 | `2976.cddump` | 389722112 | `c2543079f48acf02cc51cf6e165482d379592bc51927a49a06dc813ec3921a9a` |
| 3392 | `1.0.0.3392.cddump` | 339058688 | `fc69f3a905f6739700aecf373ef8a6f732c59ec5befdc81b5df1d239cf21a709` |
| 3424 | `1.0.0.3424.exe` | 336264088 | `d4855c08998638f07fa8fae08bd6249261f10c8fec2215effc29cb339e7fa525` |
| 3446 | `1.0.0.3446.exe` | 332786072 | `fec07be1b725a46624d31fcd74bf3730ea809765226cea6bde01607ab2d79f66` |
| 3460 | `day6/bin/1.0.0.3460.exe` | 329084312 | `4e38ce1d8fe98eee7be0e26026a1d24ea6a17e80aa88e906b5f3ed553af11f63` |

The verification scripts ran outside the repository and only read the supplied files. They check PE fingerprints, unique signature results, instruction boundaries, both native samples, both script evaluations and the two complete neutral virtual methods. Native code is never executed by these checks.

The 3424 executable became unavailable after its full-image entry/RTTI scans, SHA-256, disassembly and member/caller checks were captured. Final 3424 recipe validation used those captured records; a fresh image replay could not run. IDs 710-712/715 reuse the exact previously unique 140/323 entry patterns, with guarded instruction-relative recipes checked against the captured bytes. IDs 713/714 reuse the already completed unique RTTI resolutions. This is explicitly retained binary evidence, not a claim of a second full-image scan.

## What the retained mods change

**Checked mod scope:** Instant Menu Pause file 17088, version 1.2, and
CrimSouls Unpaused Menus file 17127, whose README/binary identify 0.3.1.
Earlier retained packages have different hashes and are not assigned the
latest version's implementation contract. Neither latest package supplies
source here; these findings come from ASI disassembly, INI and README.

| ASI | Bytes | SHA-256 |
| --- | --- | --- |
| InstantMenuPause.asi 1.2 | 428544 | `caa5cabfa81dd3e84a0dc53547af93a01fe7733f4dfc1b87bf76b55ab6ce27de` |
| CrimsonUnpausedMenus.asi 0.3.1 | 184320 | `589dd33d4af6a32bb0c20de2fe9c3de2b65ff60a89c4973376a45f1dfbe9446a` |

### Instant Menu Pause 1.2 (3647)

**Checked:** its getter wrapper at ASI `2360` calls the original 323 through
the saved trampoline at `2371`. With `FullPauseSlowMenus=1`, it considers a
native result strictly above zero and below approximately `0.999`. Its
bounded inspection at `2870` scans at most 1024 controls, accepts descriptor
state 0/1, and records the first non-neutral **descriptor** speed. At
`23DC..242D`, that speed must match the native aggregate result within
`0.0001`, and the result must match one configured `FullPauseSpeeds` value
within that tolerance. `2473` selects zero. The shipped list is `0.3`.
No script is called by this inspection; a coincident script result and
descriptor speed can pass the numeric comparison. This is not a provenance
or controlled-player test. The INI's quick-wheel and 0.5 quick-time-event
interpretations are **mod claims**, not native identities proven by a float.

**Checked:** `Instant=1` has a separate effect. The mid-hook callback at ASI
`27C0` reads the saved frame-owner RCX from its hook context, obtains the UI
owner through `frame+18 -> +88 -> +78 -> [pointer]`, calls its own filtered
getter at `2840`, then writes that result to UI owner `+312C0` at
`2848/284F` through the guarded four-byte store at `406C`. The mid hook is
installed at 2976 `FrameTimer::Update+1F`, **not the function entry**. It
therefore seeds native smoothing before the timer's normal two getter calls,
adding another evaluation. It is not simply a result-only hook on 323.

**Checked portability:** the mod's getter AOB resolves to 323 on all five
images. Its frame AOB contains literal timer layout bytes `60/64/60` and
matches only `AD131F` on 2976; it has no match on the other four. The
corresponding later prologue instruction exists at update+`1F`, but that does
not make the old pattern or `+312C0` write portable. The diagnostic code also
retains previous frame/UI pointers; that is not an approved lifetime model.

### CrimSouls Unpaused Menus 0.3.1 (3711)

**Checked:** startup checks the executable SHA-256 named by its README and
15 entry bytes at fixed game RVA `35CD990`, then installs the replacement
at ASI `1610` (`1CB1..1CCE`). The pre-scan caps the control count at 4096 and
looks for an eligible script whose vptr equals fixed 2976 main-menu
`5668068` or world-map `566FF50`. If neither is found, it tail-calls its
original trampoline at `16B8`.

**Checked:** with a target present, `16EA..175D` replaces the list traversal.
It skips the whole control for either matching vptr, including its descriptor
speed, and samples other scripts/descriptors in order until a non-1 result
is found, or returns 1. It does **not** call the original getter in this
branch, and does not reproduce the original selected-control second
evaluation. This is incompatible with the policy framework's forward-once
contract. It also cannot chain an arbitrary downstream mod's list behaviour
by reconstructing the getter. No smoothing field is written in this wrapper.

**Checked/inferred boundary:** RTTI confirms the main-menu and world-map
types. Their native time virtuals are neutral 1.0 methods; descriptor speed
is separate. The replacement has no current-player comparison. The README's
Esc/map gameplay report is not a test performed for this map and does not
establish inventory, loading, cutscene or five-build compatibility. This mod
removes whole contributions, including full pauses, whereas the requested
narrow policy must only change proven slowed-menu contributions.

## Native path and data

The following paths and operands are **checked on all five images**. Names
such as frame owner and UI manager remain analysis labels unless RTTI is
explicitly listed.

| Witness | 2976 | 3392 | 3424 | 3446 | 3460 |
| --- | --- | --- | --- | --- | --- |
| 217 FrameLoop::Update | `AD2380` | `BDCB70` | `BDD370` | `BDD430` | `BDE760` |
| 140 FrameTimer::Update | `AD1300` | `BDBAB0` | `BDC2B0` | `BDC370` | `BDD6A0` |
| 323 UiControlManager::GetMenuTimeScale | `35CD990` | `3893470` | `3894A20` | `3896320` | `3899E50` |
| Caller CALL 217 | `6173ED` | `6D44FC` | `6D4D7C` | `6D4D6C` | `6D590C` |
| 217 CALL 140 | `AD23BA` | `BDCBAA` | `BDD3AA` | `BDD46A` | `BDE79A` |
| 140 CALL 323, first | `AD143C` | `BDBBEC` | `BDC3EC` | `BDC4AC` | `BDD7DC` |
| 140 CALL 323, second | `AD14D6` | `BDBC86` | `BDC486` | `BDC546` | `BDD876` |
| Later scale virtual CALL | `AD193F` | `BDC0F2` | `BDC8F2` | `BDC9B2` | `BDDCE2` |

The native frame-loop caller loads its frame owner, calls 217, and 217
passes the same owner to 140. ID 140 loads the UI manager through
`frame+18 -> +88 -> +78 -> [pointer]` and calls 323 twice. The second call
is conditional on the native flow state being 1, 3, 4 or 5 and a separate
enable byte being nonzero. These are native gates, not proof of an ordinary
player menu. The flow chain uses `frame+28 -> +1100/+1158 -> byte +48`;
the enable chain uses `frame+40/+48 -> byte +CA0` (2976/later).

### Getter selection and reevaluation

**Checked:** 323 takes only RCX, the live UI list owner, and returns a float
in XMM0. It dereferences `owner+38` to a list with pointer at +0 and u32
count at +8. For each non-null control, it reaches a descriptor through
`control+A0 -> +10/+28`. Only state byte `+26F/+281` values 0/1 qualify.
A script pointer at descriptor+118 supplies virtual `+168/+178`; if that
result is unequal to 1.0, including NaN, the control is selected. Otherwise
descriptor float `+23C/+24C` is sampled with the same selection test.

**Checked, easily missed:** selection is not the return. At getter+`C9`,
native code reacquires the selected descriptor, checks state again, calls
its script again if present, and returns that second non-neutral script
result or the descriptor speed. If the selected state ceased qualifying,
it returns 1.0 rather than resuming the list scan. Thus one getter call may
execute the selected script twice. The initial XMM0 is provisional. A 1.0
return does not prove that no menu is open. Null/dead dependencies are not
made safe by this function's pointer tests.

| Witness / field | 2976 | 3392 | 3424 | 3446 | 3460 |
| --- | --- | --- | --- | --- | --- |
| First script CALL | `35CDA0D` | `38934ED` | `3894A9D` | `389639D` | `3899ECD` |
| First descriptor load | `35CDA1B` | `38934FB` | `3894AAB` | `38963AB` | `3899EDB` |
| Selected control reacquisition | `35CDA59` | `3893539` | `3894AE9` | `38963E9` | `3899F19` |
| Second script CALL | `35CDA89` | `3893569` | `3894B19` | `3896419` | `3899F49` |
| Final descriptor load | `35CDA97` | `3893577` | `3894B27` | `3896427` | `3899F57` |
| Descriptor link offset | `10` | `28` | `28` | `28` | `28` |
| State byte offset | `26F` | `281` | `281` | `281` | `281` |
| Speed float offset | `23C` | `24C` | `24C` | `24C` | `24C` |
| Main-menu script vtable | `5668068` | `59F2290` | `59F3CC0` | `59F62A0` | `59FA2B8` |
| World-map script vtable | `566FF50` | `59F7F60` | `59F8320` | `59FA398` | `59FFF88` |
| Both script time virtuals (complete leaf) | `63DA70` | `6FE700` | `6FEE40` | `6FEE30` | `6FF970` |
| Time virtual slot / byte offset | `45 / 168` | `47 / 178` | `47 / 178` | `47 / 178` | `47 / 178` |

### Smoothing and the separate scale path

**Checked:** the first 323 result affects XMM7/R15B. A non-neutral result
replaces XMM7 with that unsmoothed result and clears R15B; a near-1 result
keeps the prior world scale and sets R15B. XMM7 later reaches a native
virtual call as XMM1. The second 323 result becomes XMM8 and is compared
with the stored UI smoothing float in XMM6.

If the samples differ or compare unordered, the timer uses the raw delta
and a native rate/math call to interpolate stored state toward XMM8, stores
the result, and snaps to the target within its epsilon. A separate floor
can select **effective XMM6=0 without storing zero**. Equality skips that
interpolation/floor block. The join then compares XMM6 with 1 and conditionally
multiplies GameDelta. It updates XMM7 by this multiplier only when R15B is
set. This is why replacing only XMM6 is not equivalent to changing both
timer channels, and why merely replacing the getter result with zero does
not remove the smoothing transition.

| Witness / field | 2976 | 3392 | 3424 | 3446 | 3460 |
| --- | --- | --- | --- | --- | --- |
| Second sample continuation | `AD14DB` | `BDBC8B` | `BDC48B` | `BDC54B` | `BDD87B` |
| Stored float load | `AD14DF` | `BDBC8F` | `BDC48F` | `BDC54F` | `BDD87F` |
| Stored float offset | `312C0` | `31380` | `31380` | `31380` | `31380` |
| Effective multiplier join | `AD1550` | `BDBD00` | `BDC500` | `BDC5C0` | `BDD8F0` |
| Interpolated state store | `AD1519` | `BDBCC9` | `BDC4C9` | `BDC589` | `BDD8B9` |
| Target snap store | `AD1534` | `BDBCE4` | `BDC4E4` | `BDC5A4` | `BDD8D4` |
| Native initialization to 1.0 | `35CC989` | `3892359` | `3893909` | `3895209` | `3898D39` |
| Mutable rate global | `6D2A028` | `716BF88` | `716DE18` | `7170E08` | `7175068` |
| Mutable floor global | `6D2A1B8` | `716C118` | `716DFA8` | `7170F98` | `71751F8` |

**Checked data distinction:** the two memory images contain rate `2.5` and
floor `0.05` at the listed globals. The later on-disk EXEs contain zero at
those mutable slots; those zeroes are not their proven in-game settings.
No policy should overwrite those globals or infer runtime defaults from
the disk zeroes. The native initialization witness stores 1.0 to the
per-manager smoothing member. Only pdata-bounded instruction operands were
used to enumerate the recorded member writers; this is not proof against
an indirect or external writer.

World scaling precedes this block; native gameplay factors, Mode/Scale,
small-delta handling and an explicit later override remain downstream.
Mode 2 zeros both GameDelta and UnscaledDelta, while Mode 3 writes a
single-step value then returns to Mode 2. RawDelta is separate. Preserve
these existing 325-330 contracts: making a menu contribution 1.0 must not
resume a world paused for a different native reason, and a menu-only policy
must not promise to defeat a later native override to force total pause.

## Controlled identity and thread boundary

**Checked:** neither retained mod's decision compares the selected menu
with a current controlled player. The native 323 body receives a UI manager,
not an actor, and its two direct callers are in 140. The RTTI types establish
script class only. The timer's frame/UI chain and gates do not identify the
owner of a selected menu.

**Checked independent identity witnesses:** existing 1/193/194 resolve the
world slot, actor-manager member +30 and borrowed manager member +50.
Existing 191 resolves the distinct ClientUserActor +D8 controlled-character
member; the witness loads that user through manager+58. Existing 306 is the
actor key member +60. These existing recipes were re-resolved on each image
and their surrounding instructions inspected. Do not substitute the server
root at ID 2 or treat the +50 and +D8 pointers as interchangeable.

| Independent witness | 2976 | 3392 | 3424 | 3446 | 3460 |
| --- | --- | --- | --- | --- | --- |
| World slot (1) | `6D69190` | `71ACBC0` | `71AEA50` | `71B1A40` | `71B5CA0` |
| World/manager member witness (193/194) | `39A0F8` | `3EAC28` | `3EAD28` | `3EAD68` | `3EB1E8` |
| Controlled-character witness (191) | `8B465B` | `99C33B` | `99CB6B` | `99CC2B` | `99D77B` |
| Actor key member witness (306) | `17EA4E0` | `19222C0` | `1923520` | `19240F0` | `1927200` |
| Manager / borrowed actor / user avatar / key offsets | `30 / 50 / D8 / 60` | `30 / 50 / D8 / 60` | `30 / 50 / D8 / 60` | `30 / 50 / D8 / 60` | `30 / 50 / D8 / 60` |

**Unestablished on 2976, 3392, 3424, 3446 and 3460:** selected control ->
active local UI session -> controlled client/character equality, native
reference ownership, destruction phase, and validity across possession or
save changes. Knowing an offset or repeating a readable pointer does not
establish those properties. No arbitrary FRAME getter call, raw list walk
or stale pointer cache is authorized by this mapping.

**Checked calling path:** 217 -> 140 -> 323 is synchronous at the callsites
above, with no direct call to sender 335 in 323. Its two calls are the script
virtuals. The compared neutral virtuals are complete nine-byte leaf methods.
No native menu-pause packet builder/acknowledgement was established in these
paths. This bounded result does not prove that no indirect request exists
elsewhere in the engine. Sender 335's equipment protocol must not be reused
by fabricating a menu packet or calling a server receiver.

**Inferred only on each of the five builds:** the timing path belongs to the
engine's frame/update execution. Its actual OS thread ID, affinity to BSX
FRAME, held scopes and permitted reentrancy are unmeasured. The ASI installer
thread is not evidence of a safe calling thread. Existing equipment MAIN
observations do not validate a menu/timer hook. A future policy must adjust
only an already-running native path; Lua must never run there.

## From 1.0.0.3999 on: two new places

**Checked offline on 2026-12-23** on 1.0.0.3999, 1.0.0.4014 and 1.0.0.4090. The game was built with other registers around 711 and 712, so neither has a value there. Two new IDs name the same two moments, and promise only what they need:

| ID / name (code) | 3999 | 4014 | 4090 | Promises |
| --- | --- | --- | --- | --- |
| 6993 `FrameTimer::MenuTimeScaleReturn` | `C8A9EB` | `C8AABB` | `C8B21B` | XMM0 is the wanted scale the second call to 323 just returned; RBX is the UI list owner |
| 6994 `FrameTimer::MenuTimeScaleResult` | `C8AA65` | `C8AB35` | `C8B295` | XMM6 is the smoothed scale the game is about to compare with 1; RBX is the UI list owner |

At 6993 the game copies XMM0 and loads the smoothed scale (710) right after. A write of XMM0 to that field there makes the two equal, so the game skips the smoothing, as it did at 711. Tried in the game on 1.0.0.4090 on 2026-12-23 with the `menu_instant_smoothing` example: the quick wheel slowed the game within the next frames, about 10 frames sooner than without it, and the full speed came back after 20 to 40 frames instead of about 70. Everything below about ownership and the two scale channels applies to them too.

## IDs and the later implementation contract

Only **710-715** were allocated for this map; **716-719 remain unused**.

| ID / name (kind) | 2976 | 3392 | 3424 | 3446 | 3460 |
| --- | --- | --- | --- | --- | --- |
| 710 `UiControlManager::SmoothedMenuTimeScale` (offset) | `312C0` | `31380` | `31380` | `31380` | `31380` |
| 711 `FrameTimer::MenuTimeScaleSample` (code) | `AD14DB` | `BDBC8B` | `BDC48B` | `BDC54B` | `BDD87B` |
| 712 `FrameTimer::ApplyMenuTimeScale` (code) | `AD1550` | `BDBD00` | `BDC500` | `BDC5C0` | `BDD8F0` |
| 713 `pa::uiCommonScript::UIGamePlayControl_Root_MainMenu::vftable` (vtable) | `5668068` | `59F2290` | `59F3CC0` | `59F62A0` | `59FA2B8` |
| 714 `pa::uiCommonScript::UIGamePlayControlRootWorldMap::vftable` (vtable) | `566FF50` | `59F7F60` | `59F8320` | `59FA398` | `59FFF88` |
| 715 `UiControlManager::SelectedTimeScaleControl` (code) | `35CDA59` | `3893539` | `3894AE9` | `38963E9` | `3899F19` |

The source of truth is [menu_pause.json](../../db/symbols/menu_pause.json).
All new recipes resolve uniquely to the checked site on all five builds.
No existing ID is renamed or renumbered. No new function entry is allocated,
so no incomplete function prototype is published. These IDs expose scalar,
instruction and RTTI witnesses, not permission to mutate.

**Design classification:** the proposed API is a **typed host-owned policy**.
It is neither a pure read nor an established typed client request. 323 calls
script code and assumes a live owner; exposing it as a safe read would be
misleading. The native builder/sender model used by `game.request.equip`
has no proven corresponding menu operation here.

**Exact refusal for a later implementation job:** leave the method absent,
or if its API surface is introduced separately, validate the typed argument
and return `nil, "menu contribution ownership and single-site timing are not verified"`
without native reads, calls, writes or hook installation. Do not substitute
a success-shaped fake path. There is currently **no accepted adjustment
site** for both requested modes.

The intended, **inferred** policy contract is:

1. `game.rules.menu_pause(mode)` accepts exactly one string: `"native"`
   releases the caller's claim, `"pause"` requests an immediate zero
   contribution for an identified ordinary slowed menu, and `"run"` removes
   only that menu's slowing contribution. Unknown strings, coercions and
   extra arguments fail. A zero-speed native full pause, nonfinite value,
   script-defined quick-time event or unknown owner remains native.
   A speed of 0.3 alone is never the allowlist.
2. Use the existing compiled registry and eight-byte scalar publication,
   API-3 Changes folder/hash approval, a separate default-off per-name host
   gate, exact builds and declared IDs. The mode is FRAME-published and one
   script owns it. Native-only approval and the console grant no access.
   A second owner receives `owned by <folder>`. No script-selected addresses,
   callbacks, pointers or UI objects enter the scalar slot.
3. At a future **proven single site**, change only the identified menu's
   transient contribution: zero for pause; neutral contribution for run,
   with native evaluation continuing so another menu can still slow/pause.
   Preserve state eligibility, list order, script evaluation count/results,
   both time channels and all other native factors. Forward a function chain
   exactly once, or preserve the complete mid-hook context and native flow;
   no replacement list implementation and no extra original calls.
4. The present candidates fail that requirement. A return filter at 323
   loses selected-control provenance, does not resume the scan for run,
   and leaves smoothing for pause. ID 715 is before a second evaluation
   that overwrites a simple scalar change. ID 711 (6993) follows only the second
   sample. ID 712 (6994) has only aggregate state and cannot repair the prior
   XMM7/R15B decision. Writing 710 alongside a getter result would introduce
   persistent state ownership and still would not prove menu provenance or
   preservation of independent contributions. None may be enabled by the
   later job on this evidence.
5. Before choosing an enabled adapter, establish the exact ordinary-menu
   owner and contribution, then prove how a single site preserves both
   native channels, the second evaluation and other controls. If that
   requires additional intervention sites or persistent writes, report a
   new design for review; do not silently widen this result-only policy.
   Matching bytes or passing fake-host tests cannot close that gap.

### Cleanup and save/reload consequences

**Required future design, not implemented:** reset the scalar before unload,
reload/removal/error cleanup, immediately on file-approval revocation, and
on gate revocation. Native detours may remain inert for process lifetime as
the framework requires. Reset needs no live world/IDs and clears only the
caller's claim. A previously acquired scalar snapshot can finish its one
bounded calculation, but must hold no script or game pointer.

Invalidate policy application on save-load, return-to-title, world/UI-owner
replacement and possession changes before queued callbacks can reapply it;
require a fresh approved publication in a proven new context. Do not replay
an old menu decision. Keep the policy session-only, with no co-save entry,
calendar write, packet, timer-mode write or native smoothing restoration.
If an implementation writes 710, it needs a separately proven ownership and
restoration design; restoring a saved float through an old UI pointer is
forbidden. Native smoothing may naturally resume after a transient policy
ends; disappearance of a visual slowdown is not evidence of safe cleanup.

**Unestablished live consequences:** UI/world teardown ordering, native save
serialization, close/reopen timing and effects on AI, physics, cooldowns,
quest timers, camera and input. Neither an offline member layout nor the
absence of an explicit save call proves harmless save/reload behaviour.

## Live acceptance required before enablement

No live check below was performed. Use a separately authorized session and
test each build for which a runtime claim will be made.

1. Begin with ordinary native menus and an observation-only adapter. Record
   thread IDs/call stacks at 217/140/323/711/712/715 (6993/6994 from 1.0.0.3999 on) alongside BSX FRAME,
   retaining exact native register outputs and fault propagation. The
   default-off observer must install nothing until explicitly enabled.
2. Open/close the ordinary quick wheel, Esc, world map and inventory
   separately, then overlap controls. Record the selected control/script
   type, descriptor state/speed, each script invocation/result, both 323
   samples, stored/effective smoothing, XMM7/R15B and final delta channels.
   Prove the active local UI session and the controlled client/character
   relationship at the **same call**, including character/possession changes.
3. Exercise quick-time events, cutscenes, dialogue, loading, title, nested
   dialogs and native mode-2/mode-3 states. An allowed slowed menu plus an
   unrelated pause must leave the unrelated pause intact. Repeated speed
   values, speed 1 and main/map/quick-slot RTTI alone must not authorize changes.
4. Only after the structural blocker is resolved, test the actual native
   adapter with fake chains for exact forwarding, script call counts,
   all live registers/flags, type/gate/ownership failures, invalid/foreign
   context, nonfinite samples, reset races and native exception propagation.
   A fake adapter must not pretend it proves native thread or ownership.
5. In game, measure the first affected update, sustained open state, nested
   menu and close transition for each proposed mode. Compare both timer
   channels and observable world behaviour; preserve world scaling,
   gameplay factors, independent pauses and native eligibility. Exercise
   a compatible chained mod separately from the two legacy ASIs, which
   may replace the same getter and cannot be assumed chain-compatible.
6. Repeat reset/stop/error/reload/removal, stale approval, owner replacement,
   travel, save/reload, return-to-title and another script claiming ownership.
   Use a disposable save; verify no stale UI write, automatic reapplication,
   repeated request, stuck pause or changed save state. Until these pass,
   neither the IDs nor the document constitute gameplay acceptance.
