# Pets, mounts and trust: native mapping contract

**Research and IDs only. No Lua host change and no safe single-site equivalent
of these five complete mods is established.** Keep owned-pet/mount reads,
summon requests and trust/appearance/loot/stamina policies unavailable until
the ownership, native calling phase and feature-specific checks below pass.
IDs 730-739 are observation and layout anchors, with values checked on all
five supplied images. Existing IDs are reused; none is renumbered or retired.

## Evidence and coverage

**Checked** means instructions or data inspected in the specified disk image,
or bytes/configuration inspected in the specified ASI package. **Inferred**
means an analysis name, gameplay interpretation or proposed design.
**Unestablished** means the evidence does not authorize an implementation.
Game addresses below are hexadecimal RVAs, preferred base `0x140000000`;
ASI addresses are module-relative RVAs, preferred base `0x180000000`.
Offsets are explicitly labelled. Stored status is `resolved`, not an in-game
`verified` claim. No game process, game folder or installed mod was accessed.

Inputs are the four mods below. Read the [typed policy framework](../../bsx/lua/POLICIES.md), [request pipeline](REQUEST_PIPELINE.md) and guarded-read/ownership contract (`bsx/lua/READS_CONTRACT.md`) with this map.

**Input availability limit:** the permitted `1.0.0.3424.exe` was read
successfully for the initial complete core-body/call/RTTI capture, then
disappeared before the additional mod-path investigation. Its earlier
whole-image pattern matches and decoded core instructions are retained.
Therefore every new ID has five-build evidence, but the supplementary table
explicitly lacks 3424 results. No missing value was extrapolated from adjacent
builds. This is a partial four-mod audit, not a complete five-build port or
compatibility certification. Restore that input and finish those rows before
claiming the broader research brief complete.

| Mod | Retained package | Checked mod evidence and scope |
|---|---|---|
| Pack Leader 3676 | file 17183, version 1.6 | Native-address/pattern table `22850..229A0`, diagnostic strings and PackLeader.ini; menu, accompaniment and unsummon paths |
| Pets and Mounts Looks Live 3705 | file 17174, version 1.5 | Native-address/pattern table `1165F0..116678`, initialization at `14820`, diagnostic strings and PetLooksLive.ini |
| Pet Loot Collection Toggle 3479 | file 16403, version 5.0 | Installer checks around `D1BB`/`D26E`, ownership diagnostics, README and INI; condition, corpse-collection and selection paths |
| Real infinite Horse Stamina 2365 | files 16274/16275, version 10 | Both All_Stats and Speed ASIs; entry `1000`, exception handler `1580`, filters/writes `1613..166A` |

The reproduction tools ran outside the repository and are not runtime dependencies; a unique block match from them is a relocation lead, not a semantic proof. The included [instruction witnesses](witnesses/PETS_MOUNTS_WITNESSES.tsv) keep the core evidence. 2976 and 3392 used memory dumps; the other inputs were executables.

## IDs and five-build core addresses

Every recipe below has one matching source on each original image and names
the same checked site. The final rerun resolved 40 entries against the four available
images and replayed ten 3424 results against the initial whole-image scan and
captured instructions. It did not rescan a missing 3424 file. Function prototype
metadata is supplied only for 732, whose complete two-argument leaf body is
checked. All other missing prototypes remain unknown contracts.

| ID / name | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| 730 `PetUi::HandleSummon` | `10A0780` | `1249CB0` | `124ADA0` | `124B820` | `124D040` |
| 731 `ClientMercenaryClan::RequestSetMainPetAndSpawn` | `9E1020` | `AE4540` | `AE4D40` | `AE4E00` | `AE5810` |
| 732 `OwnedMercenaryMap::FindByMercenaryNo` | `2146170` | `2306AA0` | `2307D20` | `2308ED0` | `230C5C0` |
| 733 `ClientRequest::SendUnsetMainPetAndUnspawn` | `BE2370` | `D08E10` | `D09610` | `D096D0` | `D0AB10` |
| 734 `CommonMercenaryClan::UnsummonMember` | `2152070` | `2314D10` | `2315F90` | `2317140` | `231A870` |
| 735 `ServerMercenaryClan::Unsummon` | `2B99050` | `2E2D420` | `2E2EA50` | `2E303A0` | `2E33EF0` |
| 736 `TrocTrFriendlyDataListAck::Receive` | `BA8070` | `CC8E70` | `CC9670` | `CC9730` | `CCAB70` |
| 737 `TrocTrCallVehicleMercenaryAck::Receive` | `B693D0` | `C75710` | `C75F10` | `C75FD0` | `C77300` |
| 738 `ActorComponents::MercenaryClan` (offset) | `110` | `110` | `110` | `110` | `110` |
| 739 `OwnedMercenaryRecord::SummonTag` (offset) | `148` | `158` | `158` | `158` | `158` |

The source of truth is [pet_mapping.json](../../db/symbols/pet_mapping.json).
730 uses the pet-menu entry pattern. 731/732/733 follow its direct calls at
entry +`249`, +`98` and +`20D`; 738/739 decode the member displacements at
entry +`8D` and +`198`. 734/735 use complete prologue leads and checked bodies;
735 is independently server-clan vtable byte slot `188`. 736/737 use their
unique primary RTTI vtable, slot 2. The descriptive UI/map/member names are
**inferred labels**, while RTTI class names are checked native identities.

**Reused:** 53 `CharacterInfo::GetByRow`, 63 client clan vtable, 170/171 legacy
trust writers, 305 reference release, 306 full actor key, 319 read acquisition,
335 sender, 338/339 server-character ownership lookup, 340 dispatch, and the
existing controlled-player/world IDs. There is no new raw call, raw write,
event, policy registry entry or C ABI field. IDs 170/171 retain only their
2976 values because their later arguments/layouts are incompatible.

## Owned records and controlled identity

The later experimental [companion roster](../../bsx/lua/README.md#companion-roster) reads a bounded owned array and separate active entries on selected layouts. The five-build findings below concern the earlier pet and trust investigation. Kind, trust and live commands remain outside that reader.

**Checked on all five:** the native menu obtains the controlled client actor
through the reference getter below, tests scope validity, acquires the actor
read lock, follows actor +`68` to components and member 738 (+`110`) to its
client mercenary clan. It calls 732 on clan +`18`. Component +8 is the owner
actor in the request wrapper. Native scope release is separate from unlocking.

| Site | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Controlled actor reference getter | `8B44E0` | `99C1C0` | `99C9F0` | `99CAB0` | `99D600` |
| Client clan primary vtable (existing 63) | `55BE900` | `593E1D0` | `59401A0` | `5942240` | `5946250` |
| Server clan primary vtable | `5B2C6C8` | `5EE4898` | `5EE68A0` | `5EE8A70` | `5EECC68` |

**Checked 732:** map +`14` is tested before bucket count +`10`. Hashing uses
the low 32 bits, but a candidate node must match the **full u64** key at +8.
Buckets at map +`20` have `0x100`-byte stride; node storage is at +`28`, and the
returned record pointer is stored at node +`10`. A miss is null. The function
neither takes a lock nor owns its result and can loop over a native bucket.
It is not a safe enumeration API or a bounded Lua read.

| Checked owned-record field | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Character definition row, u16 | `+20` | `+24` | `+24` | `+24` | `+24` |
| Mercenary number, u64, -1 invalid | `+28` | `+28` | `+28` | `+28` | `+28` |
| Spawned actor key, u32, zero tested | `+50` | `+50` | `+50` | `+50` | `+50` |
| SummonTag, u16, FFFF tested (739) | `+148` | `+158` | `+158` | `+158` | `+158` |

The UI tests both SummonTag and actor key; neither alone proves that a pet is
out or that the actor is alive. Pet/mount kind, custom/display name and trust
level are **not established** by these fields. A CharacterInfo row is not a
persistent mercenary number, a full actor key, a name or a kind enum. Pack
Leader's diagnostics explicitly use a compiled pet list and search for a
definition field agreeing with it; that is not a general native kind contract.
Do not extend the ItemInfo/StatusInfo internal-name offset to CharacterInfo
without a separate consumer witness.

**Checked 735 on all five:** the native server unsummon path obtains a target
reference, locks it, reads target components +`118`, owner key +`18`, unlocks,
and compares that key with the clan owner's actor key +`60`. The matching
branch obtains mercenary number from that component +`20` and invokes the
native clan operation. A foreign-owner branch calls native logout with reason
`58`. This comparison must remain native. It does not prove that this server
clan equals the locally controlled client's clan during possession or loading.

**Checked 736 on all five:** the friendly-list acknowledgement parses a native
list and resolves native actor/context scopes. Its actor-kind-1 branch reaches
the friendly component through components +`140`, then calls the apply path:

| Site | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Friendly list receiver (736) | `BA8070` | `CC8E70` | `CC9670` | `CC9730` | `CCAB70` |

The downstream apply calls captured in those receivers are
`787C50 / 862300 / 862B30 / 862B60 / 863500`, respectively. **Checked call
edges on all five;** the complete downstream 3424 body was not captured.
An acknowledgement is not an owned-pet snapshot and can describe NPC trust.
No checked join from its friendly record to an individual owned mercenary
number and displayed bond level is established.

### Smallest later read design (inferred; unavailable)

Proposed `game.owned_companions(limit)` returns copied records containing a
session token, decimal-string mercenary number, independently verified kind,
bounded name and native trust/bond value plus explicit units/level semantics.
Do not publish this method with guessed kind/name/zero trust values.

1. Establish an ordinary native owned-list observation point, its full owner
   identity and protected phase on every build. Copy a bounded list of keys
   there. Do not walk a borrowed map or call 732 from FRAME as a substitute.
2. Prove reference acquisition, lock acquisition and cleanup at that phase,
   including contention and teardown. The existing 304/319 blocking scopes
   cannot be bounded by the Lua watchdog. Native locks must be released before
   Lua, allocation that can longjmp or any queued publication.
3. Map name storage/encoding, native pet-versus-mount classification and the
   friendly-record/owned-number join, including level calculation and limits.
   The raw 2976 +20 trust value and the mod's literal 100 are insufficient.
4. Copy only finite/bounded scalars and strings, cap work and records, and
   attach the controlled key plus lifecycle generation. Return an unavailable
   reason on an unknown field, stale generation or unsupported build.
5. Invalidate on save load, character/controlled-actor replacement, travel,
   death, summon/dismiss, title and script reload. Retain no actor, component,
   map, record, definition or native scope pointer in Lua or a queued result.

## Ordinary pet request and mount refusal

**Checked on all five:** 730 obtains the selected mercenary number and uses
the owned record. Depending on native record/dependent-actor state it calls
the pet-dismiss builder 733 or the validating client action 731. 731 rejects
an invalid number, re-looks up the record under the owner lock, validates the
row/summon state and calls a separate native eligibility routine. It constructs
a `0x20`-byte typed action containing the number and a callback, dispatches it
through the native action machinery, then frees temporary list/string/action
storage and releases the reference. Native validation must run unchanged.

**Checked on 2976/3392/3446/3460:** the later callback reaches the typed summon
builder below. It copies a u64 number plus **12 native bytes**, derives the
routing byte from actor virtual +`168`, refuses FF and uses sender 335 with
session index 4, flag 0, selector `10`. The payload is 20 bytes; packet IDs are
BFD on 2976 and AEE on these three later images. The 12-byte value's complete
construction/meaning and asynchronous lifetime have not been established as
a script input. Its appearance does not authorize a fabricated xyz buffer.

| Site | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Pet action callback adapter | `9E7380` | `AEA710` | not captured | `AEAFD0` | `AEB9E0` |
| Pet callback body | `9E1510` | `AE4A70` | not captured | `AE5330` | `AE5D40` |
| Typed summon builder, observation only | `BE21B0` | `D08C50` | not captured | `D09510` | `D0A950` |

The 3424 action's checked callback LEA targets `AEAF10`; its adapter/body/builder
were not captured before the image disappeared. Do not infer their addresses
or packet IDs from the other builds.

**Checked on all five:** 733 copies only the u64 number and reaches sender
335 with the same routing rules. Packet ID is `8C3 / BA2 / BA2 / BA2 / BA2`.
It discards sender status. The receiver anchors are:

| Site | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Native pet-dismiss receiver, RTTI slot 2 | `2A308F0` | `2CAE470` | `2CAFC00` | `2CB1550` | `2CB5090` |
| Vehicle acknowledgement, RTTI slot 2 (737) | `B693D0` | `C75710` | `C75F10` | `C75FD0` | `C77300` |

**Inferred later request design:** one Changes-approved, declared-ID,
exact-build client action for one already-owned pet, for example
`game.request.summon_owned_pet(token)`. Recheck the token's controlled owner,
generation, current owned record and native eligibility immediately before the
action. Let the native action build its temporary data and eventual packet.
Do not expose the lower serializer or server receiver. Single ownership of
host pending work, bounded capacity and cancellation before dispatch apply.

The equip helper's short TLS token around a synchronous builder is **not yet
shown sufficient** for this action: wrapper zero can precede a later callback.
First prove action-to-callback-to-sender correlation, cancellation and thread
ordering. Only a uniquely correlated accepted native packet means requested;
matching owned-record/actor state and the native acknowledgement are separate
application observations. Do not retry an uncertain send. Cancel host tokens
on save/owner changes; already accepted native work cannot be rolled back by
blindly summoning or dismissing another actor.

**Mount verdict:** 737 identifies a vehicle acknowledgement, not an ordinary
owned-mount whistle builder. The mod's mount "Send away" uses native server
operations and asks the player to whistle again. The complete client whistle
action, spawn descriptor, eligibility and correlation are unestablished here.
Keep a mount summon request unavailable. Existing dragon restriction IDs
29/30 do not supply that action and must not be forced to success.

## What the mods change and why a single policy is insufficient

**Checked native ABI split on the four available images:** 2976 record writers
copy 0x68-byte records with key +0, character row +4 and raw trust +20. The
later pet writer takes a separate u16 key in DX and the record in R8, resolves
a per-key map and reads character row +64; records are 0x78 bytes and the key
is +60. The two-argument legacy hook cannot be reused. From 3392 on the NPC
and pet writers are `Friendly::SetNpcRecord78` (752) and
`Friendly::SetPetRecord78` (753), found by a live write trace on 3462 and
checked on all five later builds; where trust sits inside the 0x78-byte record
is not established. A trust policy needs
a proven native gain operation, target/source identity, units, clamping,
side effects and save semantics. Replacing every copied record or replaying
a stale record is not the framework's scalar result policy.

**Pack Leader, checked package behavior/anchors:** its configuration specifies
several pets, native-menu selection, extra-pet dismissal/rejoin and MaxPets
1..8. Its native table names AccompanyMercenary, RemoveAccompany,
DisbandByKeys, member/clan unsummon, 731 and 730. Diagnostics describe changing
MercenaryInfo's Pet `summon_owner_option` temporarily to zero and changing
`default_limit_summon_count`, plus re-calling pets after switches. These field
names and live effects are **mod claims**; the inferred offset-search result
was not executed. The native accompaniment, list removal, owner comparison,
logout and scope cleanup paths are distinct. No single getter-result override
can safely implement the whole feature, and no shared-definition write is
authorized by this map.

**Looks Live, checked package behavior/anchors:** it shares native clan lookup,
reference/read-lock and accompaniment leads with Pack Leader, and hooks the
server dispatcher. Its configuration states that applying a pet look dismisses
then recalls it, while a mount is sent away for a later whistle. Picks persist
in its own INI. Size 50..200% affects other creatures using the same look;
the initialization diagnostics separately identify model/skeleton variation
and explicitly preserve mount skeleton variation. Thus this is shared
definition/resource behavior plus native lifecycle actions, not an owned-pet
scalar. The complete definition-write/restore and renderer lifetime contract
has not been established, and no appearance policy is proposed as ready.

**Pet Loot Toggle, checked installer/configuration:** the ASI validates the
2976 corpse-collection and selection prologues before hooking them. Its stated
contract uses an owned kind-6 collector, mode-0/mask-1 primary records, cached
corpse definitions and an empty compact source; exclusions skip records before
copy/erase and withhold a filtered completion acknowledgement to retain manual
lootability. Those ownership/ACK claims are **package claims**, not live proof.
The checked native collection body itself reads collector components +118,
owner key +18 under a read lock and resolves a native reference. The generic
condition evaluator chooses virtual +8/+10 using context +828; it is not a
pet-only collection permission. A later allow/deny policy would need one
proven owned-pet decision before consumption with native skip/ACK behavior,
manual-loot isolation and no stale target cache. The whole mod has no proven
safe single site here.

**Horse Stamina, checked ASI bytes:** both variants compare bytes at fixed
2976 RVAs E68B5C and E68F09, plant INT3 at E68F09 and use a vectored exception
handler with single-step re-arming. The filter requires the captured record
pointer to equal the captured owner pointer +230, byte +25 = 3, maximum +8 =
5000, +10 = 0, +18 = 1000 and current +0 <= maximum. All_Stats additionally
accepts byte +26 in 0F..11 with u16 +28 = byte+20; Speed accepts only 0F/002F.
It writes maximum to record +0 and the saved RDX register. These are raw stat
shape checks, with **no controlled-player or owned-horse identity check**.
The native consumer has other stat branches and reordered control flow later;
do not port its breakpoint/register assumptions. The title does not prove a
single mount-stamina consumption site. A future cost policy needs an owned
mount, exact named stat/cost and original native limits, separate from trust.

### Supplementary native paths

The following are **checked entries/call or body witnesses on the four listed
available images**; 3424 is explicitly incomplete. Broad-function labels are
analysis labels or mod labels, not complete callable prototypes. Protected
NPC-writer entry jumps were followed. Relocated large appearance/loot bodies
are observation leads and do not establish every mod behavior.

| Site | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| NPC record writer (170 only on 2976) | `DBB7750` | `2073D50` | not captured | `2075FE0` | `20793B0` |
| Pet/mount record writer (171 only on 2976) | `1ECB810` | `2074300` | not captured | `2076590` | `2079960` |
| AccompanyMercenary (mod label; ABI changes) | `2150930` | `2313410` | not captured | `2315840` | `2318F70` |
| RemoveAccompany (mod label) | `2151570` | `2314210` | not captured | `2316640` | `2319D70` |
| DisbandByKeys (mod label) | `2BA10A0` | `2E356B0` | not captured | `2E38630` | `2E3C180` |
| Generic condition evaluator | `2440800` | `262C070` | not captured | `262E4D0` | `2631AA0` |
| Corpse collection entry | `2B81410` | `2E15220` | not captured | `2E181A0` | `2E1BCF0` |
| Corpse selection entry | `2B84650` | `2E18540` | not captured | `2E1B4C0` | `2E1F010` |
| Looks Live historical hook lead | `2439D90` | `2625670` | not captured | `2627AD0` | `262B0A0` |
| Generic custom-stat update containing horse site | `E68410` | `1010930` | not captured | `1012270` | `1013920` |

## Thread, cleanup and save consequences

**Checked call topology:** the pet selection/action is a client/UI path;
friendly/vehicle handlers are acknowledgement paths; 735 and the mods'
dispatcher hooks are server-side paths. **Inferred/unestablished on all five:**
actual operating-system thread IDs, MAIN/FRAME equivalence for these actions,
server TLS realm, lock phase and reentrancy. A server dispatcher or native
acknowledgement does not make a safe FRAME callback. The request pipeline's
mode-1 immediate fallback also prevents deriving a fixed worker solely from
a queue label. No live thread measurements were taken.

Read snapshots have no save side effects and must expire with the world/owner
generation. Native summon/dismiss, trust and experience operations may affect
saved state; exact persistence and reload ordering remain **unestablished**.
Do not promise that disabling a mod restores previous trust, progression,
companions or oversized/shared definition values. No save writer is called.

Any later typed policy must preserve the existing compiled registry, per-name
default-off INI gate, folder/hash Changes approval, FRAME-only scalar
publication, one owner, BSX.Lua priority zero and pre-teardown disable/reset.
The hook forwards exactly once, preserves all arguments/results and native
exceptions, runs no Lua, and refuses unknown owner/build/context. None of the
five full mods currently meets the required single-site/context contract.
No cached game pointer, retained Lua state or unreviewed shared-definition
restoration belongs in the scalar publication slot.

## Required live and remaining binary checks

1. Restore the permitted 3424 image, rerun the ten recipes against the full
   image, and finish its supplementary bodies, callback/builder and trust ABI
   witnesses. Do not infer missing addresses from build-to-build deltas.
2. Observe ordinary pet-menu summon/dismiss and mount whistles on each build,
   without injecting calls. Record thread/TLS, controlled key, clan owner,
   full mercenary number, native rejection, callback generation, sender result,
   acknowledgement and owned-record/actor changes. Trace native failures too.
3. Observe the owned list with pets/mounts at home and out, two of the same
   kind, custom names, different bond levels, possession changes and no player.
   Establish the name/kind/trust join and a bounded locked copy phase; exercise
   contention, actor destruction and failed reference cleanup.
4. For requests, establish that the native action owns every delayed input and
   identify cancellation between wrapper, callback, send and application.
   Check full slots, region/roof/interior restrictions, cooldowns, combat,
   death, travel, reload and return to title. Never retry an uncertain request.
5. Separately trace natural trust gain, horse experience/stat changes and pet
   loot. Record authoritative versus client copies, clamping, native skip and
   ACK behavior, and save/reload results with the candidate absent/disabled.
   Manual loot and foreign actors must remain unchanged.
6. Before any policy release, verify default-off zero hooks, permission/hash
   refusals, reset/reload/error cancellation and coexistence through CDAL.
   Fake-host tests and address resolution cannot replace these game checks.
