# Damage numbers, target health and blood effects: five-build contract

**Research and IDs only.** IDs 690-695 identify two stat members and four
decal/effect functions on 2976/3392/3424/3446/3460. There is **no verified damage
amount in the existing HIT record**, no bounded actor-key HP read contract, and
no safe single-site equivalent of the four complete mods. Keep those additions
unavailable. This change does not modify the BSX Lua host, events or policies.

**Checked** means inspected instructions or supplied mod files. **Inferred**
means an interpretation or a proposed future design. **Unestablished** means
the evidence does not support enabling it. Every game address below is a
hexadecimal **RVA**, with preferred image base `0x140000000`. Add the actual
module base at runtime; field offsets are explicitly marked. A checked address
does not establish native ownership, calling-thread safety or gameplay timing.

## Inputs and reproducible evidence

CDAL's capability and Lua-gap tables were treated as leads, then compared with the mods' ASI files. In particular, 3190's 1.2 binary is a UI implementation, not an ApplyStatDelta observer. A historical compatibility row cannot replace that distinction.

| Build | Image | SHA-256 |
|---|---|---|
| 2976 | `2976.cddump` | `c2543079f48acf02cc51cf6e165482d379592bc51927a49a06dc813ec3921a9a` |
| 3392 | `1.0.0.3392.cddump` | `fc69f3a905f6739700aecf373ef8a6f732c59ec5befdc81b5df1d239cf21a709` |
| 3424 | `1.0.0.3424.exe` | `d4855c08998638f07fa8fae08bd6249261f10c8fec2215effc29cb339e7fa525` |
| 3446 | `1.0.0.3446.exe` | `fec07be1b725a46624d31fcd74bf3730ea809765226cea6bde01607ab2d79f66` |
| 3460 | `1.0.0.3460.exe` | `4e38ce1d8fe98eee7be0e26026a1d24ea6a17e80aa88e906b5f3ed553af11f63` |

The 3392 executable was not available; its memory dump was used. Files were read only; no process was opened. The inspection scripts ran outside the repository. Their final check re-resolved the database entries, compared the recorded instruction bytes with each image and wrote the [byte witnesses](witnesses/DAMAGE_HEALTH_WITNESSES.tsv). It passed **155 ID/build pairs** (31 IDs on five images), including all 30 new-ID pairs, and kept **337 byte witnesses**. Every successful signature variant was unique and equalled its stored value.

## What the supplied mods actually do

All ASI addresses in this section are **ASI RVAs**, not game addresses.
The selected files are under the read-only `asi-mods/mods` collection.

| Mod / selected file | Size | SHA-256 |
|---|---:|---|
| 3383 Damage Numbers, `14561-1/files/EnemyHpDamage.asi` | 194048 | `4e219a0bdf6dffa7e81d70084f9c99ed0f8a2d3dd3cea9c5a5e1f477cdac0d07` |
| 3190 Enemy HP Bars, `12998-1.2/files/EnemyHpDamage.asi` | 115200 | `71c135d81e3d3cc4dd5372a45a22e8d4a7d707e1cb6695692d504e5d56c1fed3` |
| 3609 Crimson Carnage, `16607-1.4/files/BloodLifetime20302.asi` | 179712 | `460997c989b6c5e34e116e4c78bfdbcf13b93cdceb07e7baee7d32cd4b203f99` |

**Checked, 3383:** scanner `1840` reads the byte/wildcard table at `2A000`.
Its 35-byte pattern uniquely reaches existing ID 10 on all five images. The
generated trampoline replaces 20 entry bytes and returns to entry+`14`;
construction at `1CA8..1D0C` passes saved delta and selector to callback `1620`.
That callback accepts selector zero and a negative signed delta, excludes
`INT64_MIN`, computes `max(1, (-delta + 500) / 1000)`, applies its display bound
and queues up to 32 entries. It does not compare before/after HP, identify an
enemy or copy the target actor. The displayed quantity is a requested negative
delta under a hardcoded selector assumption. Signature portability does not
validate the mod's custom trampoline/register preservation on later builds.

**Checked, 3190:** latest retained 1.2 validates four fixed-address 16-byte gates
from table `103A0` before installing its hooks (`1260`). All four gates fail in
each supplied game image. The two older retained versions use other fixed
addresses; they do not provide a checked five-build port.

| 3190 label / fixed game RVA | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| `internClassName`, `FF5C10` | gate differs | gate differs | gate differs | gate differs | gate differs |
| `damageSender`, `9E70640` | gate differs | gate differs | gate differs | gate differs | gate differs |
| `addClass`, `2E630E0` | gate differs | gate differs | gate differs | gate differs | gate differs |
| `removeClass`, `2E631B0` | gate differs | gate differs | gate differs | gate differs | gate differs |

The short remove-class bytes uniquely match `41913D5 / 4487915 / 44892D5 /
448ABD5 / 448E705`, respectively, but those are not established UI methods.
The other gates are ambiguous as signatures. None is promoted to a CDAL ID.
The TSV retains the expected and actual fixed-address bytes, rather than
pretending the fixed addresses are usable on these builds.

**Checked ASI behavior, unestablished native correspondence:** helper `1000`
interns `cpp-critical`; wrapper `10C0` saves R9B into mod TLS and forwards the
native call. Wrappers `1070/1150` forward add/remove-class, then compare RDX
with the value at game RVA `60AFD48` and conditionally add/remove the critical
class through helper `1200`. Worker `1390..13BE`, via `11D0`, repeatedly writes
one to game byte `610F938` at 25 ms intervals until stopped or after 400
consecutive already-one checks. No restoration of that byte or injected classes
was witnessed. This is several native UI interventions, not an HP read or
single-site damage-number policy. The two UI data addresses remain unmapped
on all five supported builds. No enemy identity or calling-thread guarantee
can be obtained from these labels.

**Checked, 3609:** the selected blood ASI self-identifies as 1.3.7 despite the
1.4 download folder. The supplied INI requests 300 seconds, body and ground
effects, body limit 64, swimming wash, 250 ms confirmation and 1200 ms fade.
Patch table `2B040` redirects five native calls through near relays:

| ASI wrapper | Original 2976 call -> callee | Checked modification |
|---|---|---|
| `1000` | `4B0A56 -> 4AB780` | Copies a `78`-byte descriptor, extends positive u64 lifetime at `+40`, passes the copy to insertion. After bounds checks, helper `24C0` raises list capacity at `+0` to configured body limit plus one when smaller and when the list equals component+`F8`; it does not lower it. |
| `1570` | `6BBBC2 -> ABCDE0` | Tests descriptor byte `+116 == 9`; copies the first `94` bytes, sets mask `+90` bit `20`, substitutes finite nonnegative float `+54` when below the chosen seconds. |
| `17D0` | `4B04E0 -> 4AB310` | Runs swimming/wash helper `2C90`, then forwards the list update with RCX, XMM1, R8, R9 and its fifth byte. |
| `1700`, twice | `4AB45D / 4AB4BD -> 4AB160` | For matching extended-lifetime elements, saves elapsed `+BC`, temporarily rewrites it for hold/fade, calls native, conditionally restores only if the temporary value is still present. |

**Checked ASI details:** after a refused insertion, helper `25F0` searches for
matching owner/vptr/lifetime elements and selects the largest finite elapsed
value above its 0.05 threshold to set lifetime `+80 = 1` (`26F3..2720`). Native
expiry then removes the element; the mod is not merely multiplying a return
value. Its water helper `2540` checks
hardcoded component vptr `game+55831C0`, walks owner `+68 -> +40`, verifies that
component's owner at `+8`, then reads through `+D8` to byte `+F0` and float
`+E8`. These offsets are checked as **mod operations only**: their water
semantics, native lifetime and five-build correspondence are unestablished.
The per-list confirmation timers and wash writes are another distinct policy.

**Checked asset boundary:** retained 1.0 packages also contain character,
ragdoll and hit-material XML. Their configured effect scales are asset data;
no stock-asset baseline was supplied for an exact before/after diff. The
retained 1.5 ModHub ASI is a shared UI/configuration broker, not the blood
implementation above. Complete Crimson Carnage parity therefore also requires
asset and renderer work outside a damage/health observation contract.

## Existing stat and combat IDs: reuse, do not duplicate

**Checked on every build:** these are the relevant native entries already in
the catalog. The requested delta is an input to 10; it is not an output of 381.

| Existing ID / native entry | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| 10 `StatusComponent::ApplyStatDelta` | `17AE080` | `18E06D0` | `18E1930` | `18E2500` | `18E5610` |
| 385 `StatusComponent::ApplyHpDelta` | `17AC040` | `18DE710` | `18DF970` | `18E0540` | `18E3650` |
| 47 `StatusComponent::GetStatEntry` | `17ADCC0` | `18E0320` | `18E1580` | `18E2150` | `18E5260` |
| 157 `StatEntry::GetValueAt` | `17B4040` | `18E6A30` | `18E7C90` | `18E8860` | `18EB970` |
| 283 `StatusComponent::GetValueByKey` | `17AD670` | `18DFD70` | `18E0FD0` | `18E1BA0` | `18E4CB0` |
| 223 `StatEntry::ApplyDelta` | `C7E7960` | `B79BBF0` | `B8DBDD0` | `B763F80` | `B5B0C60` |
| 380 server attack-result path | `28B0F30` | `2B04480` | `2B057E0` | `2B06F70` | `2B0A530` |
| 381 client attack-result application | `451020` | `4F48C0` | `4F4BC0` | `4F4C30` | `4F55F0` |
| 382 client acknowledgement | `B59280` | `C63420` | `C63C20` | `C63CE0` | `C65010` |
| 382's checked call to 381 | `B59496` | `C63736` | `C63F36` | `C63FF6` | `C65326` |

**Checked stat path, all five:** 10 preserves the eleven-argument contract in
`bsx/STAT_CHANGE.md`. R9 is the requested signed delta; zero
exits before the result-copy path. The selector is compared with a runtime u16
at definition member `+A0`, not against zero. TLS selects root 252 or 253;
the code loads the root slot, then dereferences `+0`, `+8`, `+10` to reach the
definition containing that member. On the HP branch it calls 385. The fifth
argument is actor/null in the checked paths; never reinterpret it as an owner
context with an actor at `+68`.

**Checked, all five:** 385 takes native scopes, calls the time-aware value
reader and can fill its output before a later eligibility failure. It can
redirect negative change into a secondary stat when HP is already depleted.
223 clamps against floor `+28` and, on the positive-delta path, maximum `+18`
plus overcap `+20`, then preserves native current/time/regen bookkeeping.
Consequently a negative request, an output scalar or a normal function return
alone is not an applied-damage amount. Even a before/after subtraction needs
a verified common snapshot time, row, ownership and causal transaction.

**Checked, all five:** 47 maps the status row through native definitions to a
`90`-byte stat entry; the selector is not a physical array index. Existing 14
(`StatEntry::Current`, offset `8`) is stored current, while 157 computes a
time-aware value and can reach definition loading. Existing 15 (`Max`, `18`)
is base maximum; adding overcap is a native clamp rule, not yet a verified HUD
maximum. 283 can return a native fallback scalar for missing rows without a
separate success flag. Do not use that fallback as a successful zero-HP read.

**Checked combat path, all five:** 381 receives the attack component in RCX,
its owner at component+`8`, and a decoded result in RDX. The copied actor key
at result+`0` and skill at `+20` are already used by HIT. The float at `+28`
participates in reaction handling; it is **not verified damage**. The server
row stride is `1F0` on 2976 and `1F8` later. The copied result payload does not
establish which value is applied HP loss. The existing
[combat map](COMBAT_MAPPING.md) remains authoritative for events 26-28.
No causal token joining this result to a particular invocation of 10/385/223
was established. Same-thread nesting, source actor and near timestamps are
insufficient substitutes, especially for multi-hit, periodic or reflected damage.

## Controlled identity, ownership and threads

**Checked on all five:** the manager scope getter loads member `+50` and
invokes the actor's `+C0` slot to establish validity. Its controlled-character
meaning remains **inferred from callers**, pending possession/switch traces.
It is not interchangeable with the user actor's `+D8` character pointer, and
definition roots are not either identity.

| Witness / existing ID | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| 252 definition root slot | `6D69528` | `71ACF58` | `71AEDE8` | `71B1DD8` | `71B6038` |
| 253 alternate definition root slot | `6D69530` | `71ACF60` | `71AEDF0` | `71B1DE0` | `71B6040` |
| Manager scope getter | `8B44E0` | `99C1C0` | `99C9F0` | `99CAB0` | `99D600` |
| Getter's member `+50` read (194) | `8B44FA` | `99C1DA` | `99CA0A` | `99CACA` | `99D61A` |
| Getter's `+C0` validity call | `8B4514` | `99C1F4` | `99CA24` | `99CAE4` | `99D634` |
| 319 read-scope acquisition | `393DF0` | `3E3540` | `3E3640` | `3E3680` | `3E3B00` |
| 319 retry back-edge | `393E69 -> 393E57` | `3E35B9 -> 3E35A7` | `3E36B9 -> 3E36A7` | `3E36F9 -> 3E36E7` | `3E3B79 -> 3E3B67` |

**Checked member paths:** reuse 1/193 for world -> client manager, 191 for the
user's controlled-character member, 194 for the manager member, 304/305 for
actor-key reference scope acquisition/release, and 306 for the actor key.
Actor `+68` (195) -> status component `+20` (197) -> separate stat container
`+18` (198) is three borrowed pointer reads. The component is not the container.
Acquiring a reference scope does not lock these fields. Release the actor read
scope before the reference scope; neither may cross a script callback or frame.

**Checked refusal basis:** 304/319 can block and retry without a bounded
deadline. The 1,000-spin comparison is not a timeout. SEH/VirtualQuery only
checks memory access, not ownership, lock order or an atomic multi-field
snapshot. Follow guarded reads and the scope refusal (`bsx/lua/READS_CONTRACT.md`).
Do not call 47/157/283 from FRAME to sidestep it: definition loading is another
native operation, and the Lua time limit cannot interrupt a native wait.

**Calling thread, all five: unestablished live.** Static calls show stat work
on native stat callers, HIT production on the client acknowledgement path,
decal insertion/update on their owner/effect callers, and mod 3190's enable
byte on its own worker. They do not establish a shared thread with FRAME or
with rendering, nor a safe cross-thread pointer handoff. The existing HIT
producer records its actual thread and delivers copied scalars later at FRAME;
retain that separation. There is no claim of main-thread affinity here.

## New IDs and five-build decal paths

The table below records the five original builds. For 690 on 1.0.0.3999 and 1.0.0.4014 the comparison in ApplyStatDelta and the word load in ApplyHpDelta both use +0x80. The [ID catalog](../reference/ids.md) records the intervening layout changes.

Names were checked against the existing catalog before allocation. Only
**690-695** were added in this study. **696-699 remained unallocated**. Each original
signature had one executable-section match per image and resolved to its stored value.
All values are `resolved`, not gameplay-verified. Full descriptions and recipes
are in `db/symbols/damage_health.json` and the generated [catalog](../reference/ids.md).
No new function has prototype metadata: the complete construction/input/return
contract is not established. Partial register observations are not callable APIs.

| New ID / value | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| 690 `StatDefinitions::HpSelector`, **offset** | `A0` | `A0` | `A0` | `A0` | `A0` |
| 690 comparison witness | `17AE0DA` | `18E072A` | `18E198A` | `18E255A` | `18E566A` |
| 691 `StatEntry::Overcap`, **offset** | `20` | `20` | `20` | `20` | `20` |
| 691 load, followed by max addition | `C7E79C8` | `B79BC58` | `B8DBE38` | `B763FE8` | `B5B0CC8` |
| 692 `SkinnedDecalList::TryCreateElement` | `4AB780` | `556930` | `5571C0` | `557230` | `557BF0` |
| 693 `SkinnedDecalList::Update` | `4AB310` | `5564C0` | `556D50` | `556DC0` | `557780` |
| 694 `GameSkinnedDecalElement::UpdateMaterialFade` | `4AB160` | `556310` | `556BA0` | `556C10` | `5575D0` |
| 695 `EffectParameterMap::ApplyOverrides` | `ABCDE0` | `BC8140` | `BC8940` | `BC8A00` | `BC9990` |

**Checked native consumers on all five:** 692 receives the embedded list
(owner component+`F8`) in RCX, the component in RDX, a borrowed descriptor in
R8 and writable byte output in R9; AL reports insertion. It checks native
capacity and copies descriptor u64 `+40` to element `+80`. The allocated
element has RTTI `pa::GameSkinnedDecalElement`. The list/function names are
descriptive names assigned from their consumers, not exported symbols.

| Native witness | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Owner tick containing insertion | `4B0780` | `55BBC0` | `55C450` | `55C4C0` | `55CE80` |
| Call to 692 | `4B0A56` | `55BE96` | `55C726` | `55C796` | `55D156` |
| Descriptor `+40` load -> element `+80` store | `4ABBC3 -> 4ABBC7` | `556D21 -> 556D25` | `5575B1 -> 5575B5` | `557621 -> 557625` | `557FE1 -> 557FE5` |
| Element RTTI vtable | `5583320` | `5900A10` | `59029C0` | `5904A70` | `5908A90` |
| Owner update containing call to 693 | `4AFD70` | `55B1C0` | `55BA50` | `55BAC0` | `55C480` |
| Call to 693 | `4B04E0` | `55B913` | `55C1A3` | `55C213` | `55CBD3` |
| Two calls to 694 | `4AB45D / 4AB4BD` | `55660D / 55666D` | `556E9D / 556EFD` | `556F0D / 556F6D` | `5578CD / 55792D` |
| Selected effect-start caller | `6BB840` | `789ED0` | `78A610` | `78A600` | `78AFA0` |
| Its call to 695 | `6BBBC2` | `78A3A2` | `78AAE2` | `78AAD2` | `78B472` |
| 695 float `+54` reads | `ABD2B9 / ABD344` | `BC8619 / BC86A4` | `BC8E19 / BC8EA4` | `BC8ED9 / BC8F64` | `BC9E69 / BC9EF4` |

**Checked, all five:** 693 takes list RCX, float step XMM1 and owner actor R8;
R9 and the fifth byte at entry RSP+`28` also must be preserved. It advances
elapsed floats `+BC/+C0`, compares elapsed with u64 lifetime `+80` divided by
1,000, invokes 694 and removes/releases expired elements. 694 receives actor
RDX and element R8, computes attenuation using lifetimes `+80/+88` and elapsed
`+BC/+C0`, and writes material scalar fields reached through the owner model
and element identifier `+B8`. Its caller's RCX and native result still must be
forwarded; source-level return semantics are not established.

**Checked, all five:** under descriptor `+90` mask `20`, 695 reads float `+54`
and inserts both `ParticleLifeTime` and `ParticleLifeTimeMax` into the native
parameter map. Other masks and callers have other purposes. The mod's category
9 test does not prove a blood-only or controlled-player resource. Its short
descriptor copy must not become a public native-call ABI. Allocation, resource
references, renderer records, capacity, expiry and removal all remain native.

## Exact boundary for a later implementation

The following is a **proposed design**, not newly available behavior.

| Capability | Appropriate mechanism | Current decision |
|---|---|---|
| Requested negative HP delta | Read-only native observation at existing 10, correctly identify the runtime HP selector | Can be labelled only as requested change; cannot populate HIT damage or prove enemy identity. Preserve the STAT_CHANGE contract. |
| Applied damage and current/max HP on HIT | Copied scalar observation within a proved native transaction and owned read phase | Keep fields absent until causality, row identity and synchronization are proven. No inferred amount from result+`28`, request magnitude, return bool or time correlation. |
| Current/max HP by actor key | Guarded, owned read with a proven bounded acquisition path, then scalar copy | Keep unavailable; do not introduce a FRAME pointer walk or call blocking 304/319. |
| Showing native enemy HP UI / critical styling | Native UI lifecycle and eligibility, potentially a typed policy only after ownership and one adjustment site are established | No safe site established; 3190's fixed-address UI hooks and enable-byte write are refused. |
| Body/ground blood lifetime, colour hold, cap and swim wash | Separate typed policies only if each can be reduced to a verified narrow adjustment | Whole feature is not safe at one site. 692 alone cannot reproduce fade, capacity, ground effects or wash. No policy is enabled by these IDs. |
| Client request through sender 335 | Only a verified ordinary-action builder, following the [request pipeline](REQUEST_PIPELINE.md) | None of these display/read capabilities needs a gameplay request. No HP request builder is established here. Never fabricate a packet or reuse equip/stat-cheat messages. |

### Proposed HIT extension

1. Retain the `[BSX] CombatEvents` switch, exact-build gates and the existing
   HIT hook chain. Current source uses owner `BSX`, priority 1000; this mapping
   does not change it. Observe only on the native caller, forward all arguments
   and return values exactly once and allow native faults to propagate.
2. Establish a native **owned and synchronized** read phase for the same target
   and same hit before adding reads. A reference, valid page or current HIT
   callback is not by itself that proof. Do not add a second lock acquisition,
   lazy stat-definition call, heap allocation, Lua callback or log to the hook.
   If no such phase is found, implement no HP fields.
3. Prove which mapped row is HP using 690 and the correct realm, validate its
   entry, and copy signed 64-bit `stored_current_raw`, `base_max_raw` and
   `overcap_raw` together with actor key and generation. Treat these as raw
   stored values, not time-aware HP or final HUD maximum. A later time-aware
   snapshot needs an independently checked native value and timestamp. Do not
   silently replace one interpretation with the other.
4. An eventual public C event extension must append fields after the frozen
   `bsx_hit_event` prefix, honor `struct_size` and its version contract, and
   include explicit validity/interpretation bits. Do not overwrite key, skill,
   sequence, generation or producer-thread fields. Lua should receive exact
   decimal strings for signed 64-bit values and omit unavailable values with a
   reason, never turn failure into zero. No `/1000` display conversion is
   approved without a native/UI unit witness.
5. Leave `damage_amount` absent until a causal result field or a before/after
   pair under one verified native transaction is found. Define overkill,
   absorption, periodic damage, regeneration and secondary-row behavior before
   naming it damage. Do not join STAT_CHANGE and HIT solely by thread or time.
6. Queue only bounded copied scalars for FRAME delivery. Preserve overflow
   accounting, concurrent producers, event ordering, world/load generation
   cancellation and plugin teardown. Never retain actor/component/entry/list
   pointers in a queued event. Existing HIT remains useful without these fields.

### Proposed actor-key health read and typed policies

For a future `game.health.read(key)`, first validate the existing actor-key
format, declarations and exact build, then refuse with
`target health ownership and bounded read phase are not verified` until an
approved provider exists. Refusal must perform no game walk, native scope call
or wait. This job does not add that public method. A later provider must own
and release native reference/read scopes on a proved phase, copy scalars, bind
them to the full key and world generation, and refuse expired/foreign snapshots.
Acquiring 304 then 319 on demand from FRAME is expressly not this design.

Any future visual adjustment must follow the existing
[typed policy framework](../../bsx/lua/POLICIES.md): compiled registry, independent
default-off per-name INI gate, Changes folder/hash approval, declared IDs,
FRAME-only scalar publication, one script owner, a bounded atomic value, CDAL
owner `BSX.Lua` at priority 0, unchanged native forwarding and reset before
script teardown. No arbitrary address, descriptor or Lua hook is exposed.
Identity must be compared against fresh native context; unknown or foreign
context forwards unchanged. This mapping establishes no new policy name,
configuration key, argument range or safe one-site colour/lifetime adapter.

## Cleanup, save/reload and acceptance

**Checked source contract:** current HIT copies keys/skill into a bounded queue
after the native chain returns, records producer thread/sequence/generation,
and dispatches on FRAME. Its sampling of keys does not authorize extra stat
reads. Keep lifecycle cancellation and paired DEATH/REVIVE tracking. A future
read-only extension must clear pending health on load, world change, plugin
stop and script reload, with no raw address or stale key association surviving.
Copied observations do not need game-state restoration and must never write HP.

**Checked visual distinction:** the Carnage wrappers modify capacity, element
age/lifetime and parameter inputs, while native code owns actual expiry and
resource cleanup. Resetting a scalar policy cannot reconstruct an already
removed decal or undo elapsed native time. The supplied UI mod has no witnessed
restore path for its enable byte. **Unestablished:** whether those UI/decal
changes persist into any save or alter reload behavior. Do not promise rollback,
save isolation or complete cleanup merely because the feature is cosmetic.

The later authorized live investigation must cover each supported build:

- Trace native producer thread IDs against FRAME and renderer threads, nested
  calls, load/teardown and possession changes. Establish full controlled-key,
  target-key, component/container and client/server correspondence without
  retaining pointers beyond their owned scope.
- Record ordinary hits, multi-hit, misses, criticals, block/parry, damage over
  time, reflected/self damage, healing, immunity, overkill and the already-zero
  HP branch. Establish exact result-to-stat causality and distinguish requested,
  stored, time-adjusted and displayed values before exposing any amount.
- Check bounded acquisition and native release on success, missing/dead actor,
  fault, callback cancellation and world teardown. A fake no-call test or a
  watchdog timeout does not prove a native lock can be released safely.
- Verify HP selector/units and base maximum/overcap through ordinary health
  changes, equipment, regeneration, death/revive and controlled-character
  switching; test signed overflow and unavailable-value reporting offline too.
- For any separate visual policy, identify actual blood resources and UI
  ownership on every caller; exercise expiry, capacity refusal, water entry,
  simultaneous effects, reset, reload, save/load and mod coexistence. Leave
  allocation, material ownership, range/eligibility and destruction native.
- Verify disabled features add no hooks/reads and unknown contexts forward
  unchanged; verify queues cannot deliver an earlier world's health after load.

No in-game acceptance, native build or Lua implementation is claimed. The
checked result is a reusable map plus explicit refusal boundaries for the next
implementation job.
