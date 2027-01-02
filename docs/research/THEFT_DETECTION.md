# Theft, bounty and detection mapping (IDs 720-724)

**Result: no safe single-site `game.rules.theft_detection(enabled)` policy is
established.** The examined crime predicate also governs broader crime/target
eligibility. The general detection predicates affect combat and awareness.
Replacing any of their returns globally does not isolate ordinary theft by the
controlled player. The policy remains unavailable. A read of the controlled
player's wanted state and bounties exists since
[the client's own copy](#the-players-own-copy) was found; everything else below
was written before that.

**Checked:** five-build instruction evidence for existing ID 174 and new IDs
720-724. **Incomplete:** the 3424 image became unavailable after the initial
full-image scans and retained body/caller disassembly, before the separate
bounty-price and supplementary helper checks. Those missing checks are labelled
below; nearby-build address deltas are not substituted for them. The new IDs do not depend on those unresolved sites.

## Evidence and address convention

All game addresses below are hexadecimal **RVAs**, not absolute runtime
addresses. Preferred base is `0x140000000` on each input; use the actual module
base in a debugger. An **ASI RVA** is relative to that mod's own image.
**Checked** means inspected instructions, operands or file bytes. **Inferred**
means an interpretation of those observations. **Unknown** means no supporting
witness, including every actual calling-thread identity and live verdict here.
Descriptive function names are not recovered native symbols.

| Build | Read-only input | SHA-256 |
|---|---|---|
| 2976 | `2976.cddump` | `c2543079f48acf02cc51cf6e165482d379592bc51927a49a06dc813ec3921a9a` |
| 3392 | `1.0.0.3392.cddump` (EXE unavailable) | `fc69f3a905f6739700aecf373ef8a6f732c59ec5befdc81b5df1d239cf21a709` |
| 3424 | `1.0.0.3424.exe` (initial scan; later unavailable) | `d4855c08998638f07fa8fae08bd6249261f10c8fec2215effc29cb339e7fa525` |
| 3446 | `1.0.0.3446.exe` | `fec07be1b725a46624d31fcd74bf3730ea809765226cea6bde01607ab2d79f66` |
| 3460 | `1.0.0.3460.exe` | `4e38ce1d8fe98eee7be0e26026a1d24ea6a17e80aa88e906b5f3ed553af11f63` |

PE timestamp/SizeOfImage matched the database on all five initial scans. The reproduction scripts ran outside the repository. The original signatures used for IDs 720-724 each had one full executable-section match on every image. Final CDAL recipe resolution was repeated on four complete images; 3424 operand extraction was checked against retained instruction bytes plus the saved initial unique-scan result. That last check is not a new full-image scan.

CDAL's capability tables supplied leads, not callable contracts; they already reject blanket wanted-result replacement. Existing [IDs](../reference/ids.md), [policies](../../bsx/lua/POLICIES.md), [client requests](REQUEST_PIPELINE.md) and guarded-read contracts (`bsx/lua/READS_CONTRACT.md`) remain authoritative for those boundaries.

## What the supplied mods actually change

These are the selected current files from the matrix, not assertions about all
historical downloads. They were disassembled without loading them.

| Mod | File version / ASI | SHA-256 |
|---|---|---|
| Crimson Stealth Overhaul (3674) | `17266-1/CrimsonStealth.asi` | `eea6a3ae6072e67db83b583251fa2edf6cc5ccca7f4d0fbffec162bd9a278456` |

### Crimson Stealth Overhaul

**Checked selected ASI:** nine hook sites plus data-mod inputs. Some hooks
observe or carry context rather than override their native result.

| Game site on 2976 | ASI site | Checked intervention |
|---|---|---|
| `209BDC0` | `3370` | Establishes/restores per-thread combat context around the native call; retains native return. |
| Existing ID 10, `17AE080` | `19F0`, helper `77C0` | For a negative stat delta with key 0 and matching combat/actor context, multiplies the requested signed delta before forwarding. Checks overflow and a once-per-context flag. It does not measure applied damage. |
| `20B1C70` | `9BC0` | Establishes/restores per-thread detection context around native traversal. |
| ID 721, `20B6D60` | `9CB0` | Calls native, records successful candidate/context in TLS, retains native result. |
| `20B74D0` | `9D50` | Establishes/restores geometry-test TLS context; retains native result. |
| `20B7680` | `8ED0` | Copies a `24`-byte parameter record, scales float members at `0/C/10`, passes the temporary copy to native. Guarded paths use approximately `0.8666667` or `1.3333334`; these compose with the data changes. |
| `1831560` | `B950` | Calls native concealment, then can force true using its stationary/concealment state; retains existing native concealment on the ordinary path. A separate guard clears mod-local cached entries and forces the result false. |
| `2215750` | `D160` | Calls native relationship query, records actor/relationship observations for the concealment logic, retains native return. |
| **Mid-site `85FA5A`** | `80D0`, helper `1010` | Preserves flags/volatile registers, conditionally changes SIL from 1 to 0 before the native mode store. Guard checks component owner, normal-client actor vptr, component equality and an actor-key timer within 15,000 ms. |

**Checked damage selector:** ASI `72E0` chooses integer factors 1/4/6/8/10 from
native-row numbers and category bytes; ASI `77C0` changes only the matching
negative requested delta. The readme's named-character/weapon interpretation
of those row numbers is inferred here; row identities were not independently
resolved from licensed game definitions on five builds.

**Checked mid-site correction:** `85F1A0` is an enclosing function lead from
older hook research, not this ASI's actual patch address. At `85FA5A`, 2976
executes `movzx eax,sil; mov [rdi+1FC],eax`. A broad prologue-only signature produced a false later-build match and was
rejected. Matching the actual store and inspecting its surrounding instructions
locates the mid-site on 3392/3446/3460 (table below). Those bodies retain
RDI/SIL and member `1FC`, but their downstream mode branches differ, including
a comparison against 2. Do not transplant the 2976 mode-1 override into them.
The 3424 mid-site is unchecked and this family receives no ID.

**Checked data file, not checked game archives:** `crimson_stealth.json` carries
47 patches for `allygroupinfo.staticinfobody`, 152 for `detectinfo.staticinfobody`,
3,924 for `detectdetailinfo.staticinfobody` and two for
`interactioninfo.staticinfobody`. Examples include reporting 1 to 0, distance
20 to 15, event radius 50 to 25, and interaction byte changes at file offsets
85041/85157 labelled angle and battle-state gates by the mod. Exact applicability
and semantic identity in five game archives are unknown. These are broad data
and assassination changes, not a theft-only native decision. This job did not
read or modify game archives.

## Native map

**Checked on each of the five images:** the following entry/body identities,
local branches and direct-call relationships. This does not verify every
argument or confer permission to call the functions. Full prototypes are
therefore omitted for new IDs 720 and 721.

| Site / use | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Wanted state (existing 174) | `25D76C0` | `27FAE00` | `27FC0B0` | `27FD260` | `2800830` |
| Crime-target predicate (720) | `25D8570` | `27FBCD0` | `27FCF80` | `27FE130` | `2801700` |
| Concealment predicate (Stealth) | `1831560` | `196B1D0` | `196C430` | `196D000` | `19701A0` |
| Candidate acquisition (721; Stealth) | `20B6D60` | `226F3C0` | `2270600` | `22717B0` | `2274B70` |
| Detection context traversal (Stealth) | `20B1C70` | `226A010` | `226B250` | `226C400` | `226F7C0` |
| Detection parameter consumer (Stealth) | `20B7680` | `226FD00` | `2270F40` | `22720F0` | `22754B0` |
| Relationship query (Stealth hook) | `2215750` | `23E0380` | `23E1610` | `23E27C0` | `23E5F40` |
| Combat calculation context (Stealth) | `209BDC0` | `2253890` | `2254AD0` | `2255C80` | `2259040` |
| Stat delta (existing 10; Stealth) | `17AE080` | `18E06D0` | `18E1930` | `18E2500` | `18E5610` |

**Partially checked supplementary map:** `unknown` cells are deliberately not
addresses inferred from neighboring builds. Only the four listed images were
available for this follow-up. No ID is allocated to these rows.

| Site | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Faction-price wrapper | `1801AB0` | `193A370` | unknown | `193C1A0` | `193F360` |
| Native tribe selector called by price wrapper | `259B5A0` | `27954B0` | unknown | `2797910` | `279AEE0` |
| Target cleanup helper | `221EF50` | `23EA3A0` | unknown | `23EC7E0` | `23EFF60` |
| Detection recomputation helper | `20B6170` | `226E8B0` | unknown | `2270CA0` | `2274060` |
| `FindDetectTargetTask` primary vtable slot 3 | `974FF0` | `A754F0` | unknown | `A75DB0` | `A76900` |
| Exact mode-store mid-site used by Stealth | `85FA5A` | `942BF8` | unknown | `943458` | `943F98` |

### State evaluator and crime-target call paths

**Checked on all five:** ID 174 takes the record owner in RCX and native time
in RDX; the existing verified prototype remains unchanged. Its record pointer
is at owner+`40`, u32 count at +`48`, stride `38`. These are separate from the
price list. Each record is eligible only when qword +`18` is zero and either:

- dword +`30` is nonzero and byte +`34` is nonzero; or
- dword +`30` is zero and unsigned expiry qword +`10` is at least the supplied time.

Byte +`2C` is the state type. Type 7 is ignored; other non-1 types select the
largest type, using 7 as the initial none sentinel. Type 1 adds qword +`20` to
a 64-bit accumulator. The final **signed strict-greater** comparison against a
sign-extended global i32 promotes the result to at least 1; equality does not.
Those amounts are not established as the current displayed bounty price.

**Checked on all five:** the evaluator has no writes or own lock acquisition.
Its callers include AI detection, conditions and wanted-component update
paths. Some callers acquire a native actor read lock before accessing the
component; an arbitrary FRAME call would bypass that synchronization. Native
time is realm-sensitive; preserve the caller's supplied stamp/TLS rather than
substituting an OS clock.

| Witness | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Detection call to ID 174 | `20B7163` | `226F7BB` | `22709FB` | `2271BAB` | `2274F6B` |
| Wanted update call to ID 174 | `295997D` | `2BC124D` | `2BC29DD` | `2BC432D` | `2BC7BFD` |
| Same update path call to ID 720 | `2959A0B` | `2BC12DB` | `2BC2A6B` | `2BC43BB` | `2BC7C8B` |
| Actor wrapper call to ID 720 | `1801E1B` | `193A6DB` | `193B93B` | `193C50B` | `193F6CB` |
| Native traversal call to ID 721 | `20B1E9F` | `226A23D` | `226B47D` | `226C62D` | `226F9ED` |

**Checked on all five:** the actor wrapper loads actor+`68` -> component
array+`120` before ID 720, with a fifth byte argument 7. ID 720 has nine direct
call instructions from eight enclosing native functions. The caller set has
no proven theft-only discriminator. RCX is the wanted
component family; RDX and R8 carry actor/context inputs, R9 is forwarded to the
initial prerequisite, and entry RSP+`28` supplies the fifth byte. Full argument
roles and a theft-only selector value are unknown; 7 must not be named theft.
The predicate traverses category/status/relationship/region and scoped actor
lookup paths, with native acquisition and cleanup. It returns bool in AL.

**Checked on all five:** ID 721 uses RCX's owner at +8 and candidate actor R8;
it calls ID 174 and the relationship query. Other input and stack slots remain
partially characterized. The concealment body also changed: 2976 examines
nested mode flags at +`10B`, whereas later builds add null guards and use
members +`111`/+`118`. Returning concealed globally suppresses wider awareness,
not an isolated theft witness. Preserve the native path and build-specific
members; the mods' 2976 constants are not a later-build API.

### Names of the states and crime types

**Checked offline on 3576, 3999 and 4014.** The game registers each enum with its
names at startup, and these two are the same on all three builds:

| Value | Wanted state (3649, 3453) | Crime type (3176, 1033, 6891) |
|---|---|---|
| 0 | Normal | Threat |
| 1 | Witness | Vandalism |
| 2 | Arrest | Thief |
| 3 | | Steal |
| 4 | | AnimalCruelty |
| 5 | | Violence |
| 6 | | Murder |

Crime type 7 means none. The state has no value for jail, release, escape or a
failed arrest, so an outcome can't be read from it. What the game does in each
state is not traced.

On 4014, `Actor::GetWantedCrimeType` (3176) and `Actor::GetWantedPrice` (3451)
walk the same array at component+`30`, count +`38`, stride `40`. In each entry the
key is at +`28`, the crime type at +`2C` and the price at +`30`.

`TribeInfo::WantedCrimeType` (6891) separates people from animals. In the 4090
table 187 animal tribes have AnimalCruelty and 109 tribes of people and machines
have Violence. The other 87 have 7, among them fish, golems and worms. A guard, a
civilian and a bandit can share one tribe, and livestock has no value of its own.

### Bounty price, ownership and thread

**Checked on 2976/3392/3446/3460 only:** RTTI
`pa::ConditionData_CheckWantedPrice` reaches the faction-price wrapper above.
The wrapper starts with actor RCX and a u16 selector carried in EDX, resolves a
tribe row and native selection, acquires an actor read lock through existing
ID 319, then follows actor+`68` -> components+`120`. It scans the **different**
array at component+`30`, u32 count +`38`, stride `40`; matches record dword
+`28` against a resolved native key and returns record qword +`30`, or zero
when no matching record exists. Native lock release occurs before return.
A missing selector/row also returns zero, so zero alone does not distinguish
no bounty from missing context. The complete callable prototype is withheld.
On 3576 and 3663 this wrapper is ID 3451 (`Actor::GetWantedPrice`); it and
the wanted-boundary IDs are in [GAME_RULES.md](GAME_RULES.md).

For example, on 3460 the wrapper is `193F360`, lookup/selection call sites are
`193F381`/`193F38C`, actor-lock call is `193F3BE`, array loads are
`193F3DB`/`193F3DF`, match is `193F3F0` and amount load is `193F400`.
The 2976 condition's call is `2260153` -> `1801AB0`. Definitions and native
scope acquisition may block; this is not a permitted FRAME-time convenience
getter. Whether that faction's native amount equals each visible UI bounty
and how prices serialize are **unknown**.

**Controlled identity is not established at a theft decision.** Existing
world/user/controlled-actor IDs 1/62/191/193/194 and full Actor::Key (306) are
reused identity leads, not new IDs. A future implementation must obtain the
same current controlled character through the host's owned-player contract,
match realm and full transient key, compare the native actor/component owner,
and reject possession changes, stale generations, companions and foreign
client/server objects. The observer in ID 721 is not necessarily the player;
R8 is its candidate. The actor holding a wanted component is likewise not
implicitly the controlled player. Never infer ownership from a vptr, a low
20-bit key, a nonnull pointer or a previous frame's pointer alone.

**Thread identity is unknown on every build.** The checked task-vtable route
on four builds calls the detection update from `FindDetectTargetTask`; task
naming suggests scheduler work but does not prove a specific worker thread.
Other routes are condition evaluation, component updates and actor wrappers.
None establishes FRAME affinity. The mods' startup/toggle threads do not
establish the detours' execution thread. Native scopes/locks must stay in the
native chain; neither SEH nor a callback timeout supplies ownership or bounded
lock acquisition. See the retained scope refusal (`bsx/lua/READS_CONTRACT.md`).

### The player's own copy

**Checked offline on 3999, 4014 and 4090.** The client keeps its own wanted
component, so a read needs no server object and no native call that can block:

- The client actor's installer puts a component in slot `24` (components+`120`),
  the slot `Actor::GetWantedPrice` uses. Its vtable is not the server's (2016):
  `5B7CE48` against `60DEF60` on 4090, `5B79D98` against `60DB2F8` on 3999 and
  4014. The constructor stores the owner at +`8` and clears the state at +`18`
  and the records at +`30`/+`38`.
- Four client functions (`77C090`, `77CCB0`, `77CF70` and `77D770` on 4090) take
  the actor's write lock and change the state and the records. Their callers lie
  together and read their arguments from a message buffer. That these are the
  handlers of the three wanted packets is **inferred** from that.
- Client code reads the state at +`18` of client actors under the actor's shared
  lock (`6FDDCD` and `B8CEFC` on 4090) and calls 3451 and 3176 on them.
- 3453, 3176 and 3451 read the same offsets on all three builds: state +`18`,
  records +`30`, count +`38`, stride `40`, key +`28`, crime type +`2C`, s64 price
  +`30`. The key is the serialized key of a `FactionInfo` row, which those two
  functions take from the region the actor is in.

`game.wanted.read()` and `wanted_changed` in BSX Lua copy this component for the
focused client actor. They take the same shared lock with a try-lock, require
the owner at +`8` to be that actor, decode the offsets from the three functions
at run time, and refuse a build that isn't in `wanted_state::proven`. They don't
merge in anything from the server and give no price for a faction without a
record.

**Seen in game on 4090, one session:** two citizens killed as Kliff gave
`witness` at once, `arrest` with a price of 4000 and crime 6 (murder) 15 s later,
`normal` 13 s after that, and price 0 another 13 s later, around the time the
player was in jail. The reset of the state and of the price are two separate
changes. As Damian the read found no component. The installer explains it
(`A1EB40` on 4090): it puts a component in slot `24` only on the path for actor
type 1 (`cmp r8b, 1`), and no other path fills that slot. Whether a crime
committed as Damian changes Kliff's copy is open.

**Needs a game test:** that the price equals the one the game shows, and what is
left after paying or a pardon.

## IDs and reuse

Names were compared with the existing catalog before allocation. Reuse
`Wanted::EvaluateState` (174), stat delta (10), actor identity/scopes and sender
335; do not create aliases for those sites. Only **720-724** are allocated;
**725-729 remain unused**. All new entries are offline `resolved` values,
rendered as found in the generated catalog, not live-verified values.

| ID | Name / kind | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|---|
| 720 | `Wanted::CheckCrimeTarget`, function | `25D8570` | `27FBCD0` | `27FCF80` | `27FE130` | `2801700` |
| 721 | `Detection::EvaluateTarget`, function | `20B6D60` | `226F3C0` | `2270600` | `22717B0` | `2274B70` |
| 722 | `Wanted::StateRecords`, offset | `40` | `40` | `40` | `40` | `40` |
| 723 | `Wanted::StateRecordCount`, offset | `48` | `48` | `48` | `48` | `48` |
| 724 | `Wanted::TypeOneThreshold`, data | `6CE3B68` | `7123718` | `7125558` | `7128548` | `712C7A8` |

**Checked extraction:** IDs 720/721 resolve directly at their unique body
signatures. IDs 722/723 share ID 174's unique body anchor, then verify
`48 8B 41 40` at +5 / `8B 49 48` at +12 and read the encoded member byte.
ID 724 verifies `48 63 05 ?? ?? ?? ??` at +`77` and extracts its RIP-relative
operand. It names the i32 scalar itself: read a dword at that address, without
another pointer dereference. No code or data write is authorized by these IDs.

## Exact boundary for a later implementation

The following is a design contract, **not a working API**. The immediately
implementable behavior is refusal, with no native reads, calls, hooks or
mutation. A later job must close the stated evidence gaps before enabling
native behavior.

| Desired operation | Classification | Current decision |
|---|---|---|
| Observe the controlled player's wanted state / faction bounty | Read of copied scalar observations | Done for the client's own copy ([above](#the-players-own-copy)), not tested in the game. The design below was for an observer of the server's functions. |
| `game.rules.theft_detection(enabled)` | Fixed typed policy in the existing host framework | No safe single site identified; keep unavailable. |
| Send a bounty/theft action via ID 335 | Typed client request only if a native builder is proven | No matching ordinary builder/packet/completion contract established here. Do not fabricate packets or invoke server receivers. |

### Smallest read design

This was written for an observer of the server's functions and was not built. The
read that exists copies [the client's own component](#the-players-own-copy), takes
its lock with a try-lock that never waits, and gives prices as Lua numbers, which
are exact up to 2^53.

1. Observe an already executing, owned native state evaluation and a separately
   proven faction-price observation. Forward all native arguments/results;
   copy scalar results only at a point where actor identity and native lifetime
   are established. ID 174's result is a raw type with 7 meaning none, not a
   boolean or price. A price is a separate raw 64-bit value with a native
   selector; preserve exact decimal representation in Lua.
2. Capture only full actor key, realm/context discriminator, lifecycle
   generation, native sample stamp and bounded result fields. No actor, row,
   record or scope pointer escapes the observation. Use bounded per-thread
   capture/FRAME delivery; no Lua on native threads. Overflow, missing selector,
   failed copies and unknown identity produce unavailable, never a fake zero.
3. Expose age/provenance and distinguish stale/missing from a current zero.
   Queueing does not make the observation current, and matching generations
   does not make separate state/price samples atomic. Do not merge them into a
   supposedly simultaneous snapshot without evidence.
4. Invalidate before save-load/world replacement, character/realm change and
   script teardown. Reacquire on fresh native observations. Do not actively call
   the wrapper or acquire IDs 304/319's blocking scopes on FRAME, and do not
   replace this design with a raw walk through 722/723. A live trace must show
   that the observation is actually sampled when the UI needs it; otherwise
   the read continues to refuse.

A passive return hook is a **candidate**, not yet a safe enabled design: its
caller-owned actor lifetime and controlled identity still require proof. The
3424 price path needs binary inspection before any five-build implementation.

### Typed theft policy

The only acceptable future adjustment is **one theft-specific detection
verdict for the currently controlled player**, after native eligibility and
bookkeeping have executed. `enabled=true` preserves native detection;
`enabled=false` suppresses only that proven verdict. This map identifies no
site where that can currently be done. In particular, do not adjust ID 720's
whole bool, ID 721's whole bool, concealment, ID 174's type or global 724.

If a later investigation establishes such a single verdict, use the existing
compiled [policy framework](../../bsx/lua/POLICIES.md): exact one-boolean input,
API-3 Changes folder/hash approval, per-name default-off host gate, resolved
feature requirements, single script owner and one lock-free scalar publication
on FRAME. The proposed per-name gate belongs to that later implementation;
this package adds no configuration key. One CDAL adapter, owner `BSX.Lua`,
priority 0, forwards the native chain exactly once with every argument, output,
return and caller-live register preserved. Apply only the identified verdict
change, never an early return that skips native work. Unknown build, identity,
action, context or nonmatching actor forwards unchanged.

The native adapter must not allocate, lock, loop, log, call Lua or retain script
objects. The ownership check must itself be proven bounded and safe on the
native caller thread; merely copying the weather policy's pointer comparison
would not establish actor ownership. Native faults continue to propagate.
Retain a process-lifetime forwarding binding after installation; reset only
publishes disabled state and releases that folder's ownership. A second owner
must receive the framework's ownership refusal. Reset must work without a live
world or available IDs and must not clear another owner's policy.

**Must remain native:** action/range/quest/faction/ownership eligibility,
non-theft crimes, combat and assassination gates, NPC/companion detection,
awareness memory, reporting, wanted-state and price updates, cooldowns, scope
release, request construction and save serialization. Do not clear existing
records, bypass native authority, change detection distances or replace an
interaction definition to implement this narrow policy. If preserving those
requires additional mutation sites, the requested one-site policy remains
unavailable instead of growing into a broad stealth override.

**Cleanup/save/reload contract:** publish disabled and cancel queued
observations before stop, reload, approval revocation, error, world/save-load
or controlled-actor replacement; never replay old keys or restore cached native
pointers. Hooks forward after reset. No policy state is written into a save or
co-save by this design. Native crimes already committed are not undone by
turning the policy off. Existing awareness and bounty persistence, autosave
serialization and disable-after-theft behavior remain unverified; do not promise
that resetting a return filter restores a pre-theft world.

## Required live checks and remaining evidence

This job did not start the game, install hooks/mods, touch bin64, collect dumps
or run patch-day/watch. A later, separately authorized observation session must:

1. First restore access to the exact 3424 image and finish the missing binary
   paths, including price, geometry, mode-store and scope helpers. Record
   complete argument/output and cleanup contracts before any
   callable prototype or native hook is added.
2. Trace ordinary theft of owned/unowned items with and without witnesses,
   legal pickup, assault/vandalism, NPC theft, companions, mounts, all controlled
   characters and possession changes. Record native caller RVA, full actor keys,
   realm, actual OS thread, FRAME correlation and verdict, with bounded scalar
   output. Find a theft-only discriminator rather than inferring one from a
   mod title or a selector byte.
3. Compare ID 174's raw type and the selected faction-price result against the
   native UI before/after a crime, reporting, expiry/payment and region/faction
   changes. Test no-price/missing-row separately. Establish the time domain,
   sampling coverage, stale interval and lock/owner lifetime without introducing
   new FRAME-time calls.
4. Check new/load/quick-load/autoload, death/respawn, travel, title return,
   character changes and save during/after a crime. Prove cancellation and no
   stale read or policy across generations. Compare saved native bounty after
   reset; do not infer persistence from an in-memory return value.
5. Only after one safe verdict site is demonstrated, compare off/native/on/off
   behavior while preserving all unrelated refusals, witness reporting, combat,
   NPC behavior and existing bounty. Test reload/revocation/error/conflicting
   owner and other CDAL hook owners. If one site cannot meet these conditions,
   retain the unavailable result.

Actual gameplay timing, thread identities, player-only coverage, save effects,
mod coexistence and full five-build supplementary mapping are not claimed by
this offline package.
