# Item stack limits: five-build offline contract

**Not safe to enable `game.rules.stack_limit_multiplier(factor)` yet.** This is research and ID mapping only: there is no safe-tier policy, new policy setting, item-count edit or gameplay acceptance. The [stack_limits](../../bsx/lua/examples/stack_limits/main.lua) example raises the limits on flat-cache layouts from the native tier instead, which is full process trust, not the policy described here.

**Checked** means inspected instructions in each of the five supplied images,
with the addresses below. **Inferred** means an interpretation or proposed
design that still needs validation. An RTTI name establishes a native path's
identity; it does not prove which player interaction reaches it in a live game.
The call paths here are witnesses, not an exhaustive list of all consumers.

## Inputs and reproduction

All addresses in the game tables are **RVAs**, hexadecimal. Each supplied PE
has image base `0x140000000`; add the running module base to an RVA for a VA.
Offsets are explicitly marked. All images and mod files were read only.

| Build | Authorized image | PE timestamp | SizeOfImage |
|---|---|---|---|
| 2976 | `2976.cddump` | `6AB28F00` | `173AB000` |
| 3392 | `1.0.0.3392.cddump` | `6AE2C6A6` | `1435A000` |
| 3424 | `1.0.0.3424.exe` | `6AE387F2` | `145B9000` |
| 3446 | `1.0.0.3446.exe` | `6AE46DD0` | `14268000` |
| 3460 | `1.0.0.3460.exe` | `6AE58024` | `13EE0000` |

The 3392 executable was not available, so its memory dump was used. **Checked:** the PE reader rejected truncated sections and each timestamp/size matched the build database.

The signature proof, run outside the repository, covered every variant, including misses, for existing 92-95/267/450-452/457 and new 640-642: **60 ID/build pairs passed**. Every successful variant is unique and equals the stored value. The final 642 recipe uses `ptr 32`, checked separately. Automatic displacement matches from the caller scan are only candidates; only the row-provenance witnesses discussed below are interpreted as maximum-stack reads.

## IDs and the effective limit

Names and numbers were checked against the existing catalog before allocation.
Reuse 267 for the raw member and 92-95/450-452/457 for cache identity. Only
**640-642** are added; **643-649 remain unallocated**. Full descriptions and
signature recipes are in [the ID catalog](../reference/ids.md) and
`db/symbols/stack_limits.json`.

| ID / site | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| 640 `ItemInfo::GetEffectiveMaxStackCount`, entry | `2413300` | `25FE3F0` | `25FF6A0` | `2600850` | `2603FD0` |
| 640 entry's jump destination | `F4C69F0` | `DAA4B60` | `DC1CE60` | `D9724A0` | `D9088D0` |
| 641 `ItemInfo::ReadDefinition` | `150ECB0` | `17133B0` | `17144E0` | `1715090` | `17181A0` |
| 642 `ItemInfoManager::LoadTable` | `241B8D0` | `2606BC0` | `2607E70` | `2609020` | `260C7A0` |
| 267 serialized-read witness | `150ED70` | `171347F` | `17145AF` | `171515F` | `171826F` |
| 267 member **offset**, signed i64 | `18` | `10` | `10` | `10` | `10` |

**Checked, all five:** 640 takes an ItemInfo row in RCX and a byte mode in DL,
returns a signed i64 in RAX and consumes no stack arguments. Its complete body
reads 267. For base greater than one, or mode zero, it returns that base.
Otherwise it compares a row category-like member (`+428` on 2976, `+240`
later) with a TLS-selected definition-root member and tests another u16 member
(`+42` / `+4A`) against `FFFF`. That special branch returns a sign-extended
native i32 global instead. The category's gameplay meaning is **inferred**;
it must not be generalized into permission to stack gear.

**Checked:** the 3392 protected body expresses the comparison constant as
`0x83482405 XOR [0x11C64664]`; the image holds `0x83482404`, yielding one.
The other builds directly compare with one. These are checked bodies behind
entry jumps, not assumed equivalent because a signature matched.

**Checked:** 640 is a read/calculation function, not an item-count normalizer.
Its callers use the result as a signed divisor and in capacity accounting.
It has no player/holder identity argument: the mode byte is not an ownership
token. The entry is useful for observation, but hooking it alone misses the
direct reads below. Caller-live register preservation and thread/realm
coverage still need adapter-specific proof before any policy implementation.

## Where consumers read the limit

### Stacking and insertion planning

**Checked, all five:** existing ID 146, `Inventory::InsertIntoHolder`, reads
ItemInfo through 95 or its later by-value worker. It directly compares the
raw limit with one while selecting merge candidates. It also loads the raw
limit into R9 for an ownership-limit branch, subtracts the accumulated count,
and refuses that branch when the remainder is nonpositive. Separate calls to
640 divide existing and proposed counts to compute occupied-slot changes.
These branches also depend on definition flags and holder mode.

| Build | Planner entry (146) | First raw `== 1` test | Raw R9 load | Calls to 640 |
|---|---|---|---|---|
| 2976 | `24077D0` | `2407962` | `2407AD0` | `2407CF8`, `2407D26` |
| 3392 | `25F2430` | `25F25BC` | `25F270F` | `25F296F`, `25F2995` |
| 3424 | `25F36E0` | `25F386C` | `25F39BF` | `25F3C1F`, `25F3C45` |
| 3446 | `25F4890` | `25F4A1C` | `25F4B6F` | `25F4DCF`, `25F4DF5` |
| 3460 | `25F8010` | `25F819C` | `25F82EF` | `25F854F`, `25F8575` |

**Checked:** 146 prepares native placements; it is not a standalone committed
add operation. Preserve its nine arguments, partial-output failure handling,
native capacity checks, and cleanup through 263. See the
[existing item contracts](ITEMS_EQUIPMENT.md#item-mapping-contracts-ids-260-275).

### Splitting / internal movement

**Checked, all five:** primary RTTI vtable slot 2 for
`pa::TrocTrRequestMoveItemInternalReq` reaches the following routines. The
consumer reads the source item's definition, tests raw maximum greater than
one, then constructs temporary chunks of `min(remaining, raw maximum)`;
the nonstackable branch uses individual items. The count is subtracted from
the remaining amount on each iteration. These reads bypass 640.

| Build | Request receiver → handler → chunk builder | Raw test / load |
|---|---|---|
| 2976 | `2A0B340 → 2C45AD0 → 2B64750` | `2B64A4C` / `2B64A5F` |
| 3392 | `2C86DD0 → 2EDD890 → 2DF5AF0` | `2DF5DEC` / `2DF5DFF` |
| 3424 | `2C88560 → 2EDF060 → 2DF7120` | `2DF741C` / `2DF742F` |
| 3446 | `2C89EB0 → 2EE09B0 → 2DF8A70` | `2DF8D6C` / `2DF8D7F` |
| 3460 | `2C8D9F0 → 2EE4500 → 2DFC5C0` | `2DFC8BC` / `2DFC8CF` |

**Inferred:** associating every mouse/controller Split action with this
internal-move request still requires a live trace. This is checked native
chunk construction, not proof that lowering a limit automatically splits all
existing records or that a fabricated request is safe.

### Picking up

**Checked, all five:** the primary RTTI slot-2 handler of
`pa::TrocTrProcessPickUpItemOnceTimer` has a direct-call path through native
transaction preparation to 146. The table lists the first checked call site
inside that handler, the subsequent callee entries, and the final planner call.
The timer has protected code; no complete inventory of its other branches is
claimed.

| Build | Timer call → callee chain | Final call to 146 |
|---|---|---|
| 2976 | `10836760 → 2AA8D30 → 2781490 → 277FE00 → 27AE730 → 212E6B0` | `212EB65` |
| 3392 | `EA283A2 → 2D2D3A0 → 29AFD70 → 29AE770 → 29E0880 → 22ED910` | `22EDDA5` |
| 3424 | `EBD8E7B → 2D2E9D0 → 29B1000 → 29AFA00 → 29E1B10 → 22EEB90` | `22EF025` |
| 3446 | `E9BC872 → 2D30320 → 29B21D0 → 29B0BD0 → 29E2CE0 → 22EFD40` | `22F01D5` |
| 3460 | `E8203FB → 2D33E70 → 29B5780 → 29B4180 → 29E6290 → 22F3280` | `22F3715` |

**Inferred/live boundary:** ground pickup, corpse loot, rewards, automatic
pickup and full-inventory refusal need separate observations. One timer path
does not prove all pickup routes use the same checks. The old
`TrocTrPushTargetToInventoryReq` RTTI exists on 2976 but is absent on the four
later images; it was not silently used as a cross-build identity.

### Buying

**Checked, all five:** primary RTTI slot 2 of
`pa::TrocTrBuyStockFromStoreReq` reaches the capacity consumer below, through
the listed direct calls. It uses 640 for remaining capacity/slot arithmetic
and bounds the proposed amount. The enclosing purchase path has additional
stock, ownership and transaction checks; changing a limit must not bypass them.

| Build | Receiver → handler → purchase preparation → capacity preparation → consumer | Consumer calls to 640 |
|---|---|---|
| 2976 | `2A06F50 → 2BFFB00 → 2C00850 → 21F3360 → 21F3E30` | `21F42CB`, `21F4307` |
| 3392 | `2C82150 → 2E968A0 → 2E97480 → 23BD990 → 23BE450` | `23BE818`, `23BE84D` |
| 3424 | `2C838E0 → 2E980A0 → 2E98C80 → 23BEC20 → 23BF6E0` | `23BFAA8`, `23BFADD` |
| 3446 | `2C85230 → 2E999F0 → 2E9A5D0 → 23BFDD0 → 23C0890` | `23C0C58`, `23C0C8D` |
| 3460 | `2C88D70 → 2E9D540 → 2E9E120 → 23C3500 → 23C3FC0` | `23C4388`, `23C43BD` |

**Inferred:** ordinary vendor UI timing, buyback, special shops and the absence
of a separate client-side cap are not established by this request path.

### Moving between storages

**Checked, all five:** primary RTTI slot 2 of
`pa::TrocTrMoveItemInventoryToOtherInventoryReq` reaches a transfer consumer
which directly divides by raw 267, multiplies by it, and has a `39 * raw`
bound. Another branch compares it with one. This is independent of 640.
The source of the row is the item lookup; unrelated structure members with
the same displacement are not counted as stack-limit evidence.

| Build | Receiver → handler → transfer consumer | Raw divide / multiply / 39-times bound |
|---|---|---|
| 2976 | `2A0BA20 → 2B6ABF0 → 2B52B20` | `2B532DA` / `2B532F8` / `2B53370` |
| 3392 | `2C87510 → 2DFDFE0 → 2DE3240` | `2DE3A88` / `2DE3AA3` / `2DE3B0C` |
| 3424 | `2C88CA0 → 2DFF610 → 2DE4870` | `2DE50B8` / `2DE50D3` / `2DE513C` |
| 3446 | `2C8A5F0 → 2E00F60 → 2DE61C0` | `2DE6A08` / `2DE6A23` / `2DE6A8C` |
| 3460 | `2C8E130 → 2E04AB0 → 2DE9D10` | `2DEA558` / `2DEA573` / `2DEA5DC` |

**Inferred:** 39 is a path-specific batch/placement bound, not a universal
inventory-capacity setting. Private, region, vehicle and other storage kinds,
both transfer directions and locked/full destinations still need live coverage.

## Definition construction, caching and replacement

**Checked, all five:** 95 returns an already cached row without parsing it
again. On a miss it can acquire backing iteminfo data, construct a native row,
call 641 and publish the pointer into the cache. Thus a parser-only hook does
not change rows already cached when it installs. Later 95 is an adapter to a
by-value worker; hooking the adapter alone does not cover its direct callers.

| Build | Lookup worker | Lazy materializer | Row publication store | 642 cache-array replacement store |
|---|---|---|---|---|
| 2976 | `38AB60` | `38AE70` | `38B0A1` | `241BA76` |
| 3392 | `3DCA00` | `3D72F0` | `3D7525` | `2606DB4` |
| 3424 | `3DCB00` | `3D73F0` | `3D7625` | `2608064` |
| 3446 | `3DCB40` | `3D7430` | `3D7665` | `2609214` |
| 3460 | `3DCFC0` | `3D78B0` | `3D7AE5` | `260C994` |

**Checked:** 642 is slot 4 of existing ItemInfoManager RTTI/vtable 93. It
loads table/index data, allocates replacement cache storage, releases the old
array and assigns the new array at manager `+58`. This is an invalidation
witness, not proof of an exclusive write phase or every destruction path.
The lazy path separately publishes individual rows. Existing members are:

| ID / identity | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| 92 manager pointer slot RVA | `6D69AA8` | `71ADB40` | `71AF9D0` | `71B29C0` | `71B6C20` |
| 93 primary vtable RVA | `59BE2E8` | `5D6DEE8` | `5D6FDD8` | `5D722B0` | `5D76158` |
| 94 empty-row pointer slot RVA | `6CFD9B8` | `713EBC8` | `7140A08` | `71439F8` | `7147C58` |
| 450 capacity / 451 cached-rows **offsets** | `8 / 58` | `8 / 58` | `8 / 58` | `8 / 58` | `8 / 58` |
| 452 numeric key / 457 name-holder **offsets** | `0 / 8` | `8 / 0` | `8 / 0` | `8 / 0` | `8 / 0` |

**Checked:** the serialized key, compact cache ordinal, name and native item
instance identity are distinct. A zero-valued offset is available. Names and
rows remain borrowed; the read contract (`bsx/lua/READS_CONTRACT.md`)
still applies.

**Inferred / not established:** which startup/save/region/teardown events
invoke 642, whether every rebuild changes the array address, concurrent
readers/writers, synchronization and native calling threads. There is no
checked rule that definitions rebuild on every save load. A timer or FRAME
callback plus stable pointer comparisons does not prove ownership, prevent ABA
replacement, or authorize restoring a stale pointer. Calling 95 to force all
rows to load would itself execute native loading code.

## What the inspected mod changes

The exact inspected package is Stack Master **3548 / 17648-1.0.3**. The
statements below separate checked ASI instructions from its README's runtime
claims. ASI addresses are module RVAs, not game RVAs. The ASI was not executed.

**Checked, Stack Master:** ASI `6C00` forwards its reader hook, checks AL and
the supplied output pointer, then calls `64E0`. `6508/651E` reads row `+18`
and excludes values at most one; `6530..6542` excludes values at or above
999999. `658B..65A3` multiplies, bounds the result and writes row `+18`.
It excludes three numeric item keys before the multiplication and records
row/original/last-written triples, bounded to 8192 entries. `66B0` contains
the live-update path, with a decrease refusal and foreign-value checks.
The signature at ASI `28120` identifies the **2976** max-stack parser witness
`150ED70`; the enclosing function is 641 at `150ECB0`, not `150ED70` itself.
Its hardcoded `+18` layout is not evidence that this ASI supports the four
later layouts. A hook on a reader followed by a definition write is still a
definition-write strategy, not a consumer policy.

**README claims, not independently verified gameplay:** Stack Master offers
integer factors 1..1000, defers decreases to restart, can coordinate with
Private Storage Master for live increases, and excludes replenishing ammunition.
It warns about returning to lower limits. Its instructions do not establish
safe save migration, ownership of all definitions, or coexistence with arbitrary
other writers. No claim is made for other versions of the mod.

## Existing oversized stacks and save/reload

**Checked, all five:** count storage and definition limits are separate.
Changing a definition or returning a different value from 640 does not itself
rewrite inventory records. The planner's signed quotient/remainder arithmetic
can account for a positive count larger than the divisor using more logical
slots. The internal-move path explicitly chunks a requested amount, whereas
the transfer path applies its own raw-limit arithmetic. These are different
operations; there is no universal normalization event in this map.

**Checked, all five:** save-model field machinery names `_stackCount` with
type `TStackCount`. The first accessor below copies a qword from its input to
model `+40` before notification, without a stack-limit comparison in that
accessor. This is a save-model witness, not proof of the complete serializer,
disk round trip, deserializer, or conversion into live inventory.

| Build | `_stackCount` string | Qword-copy accessor | Field metadata routine |
|---|---|---|---|
| 2976 | `57DC160` | `1885700` | `1885920` |
| 3392 | `5C562D0` | `19C0FD0` | `19C11F0` |
| 3424 | `5C57678` | `19C2230` | `19C2450` |
| 3446 | `5C59A78` | `19C2E00` | `19C3020` |
| 3460 | `5C5DB60` | `19C5FA0` | `19C61C0` |

**Inferred consequence:** an oversized count can outlive the setting that made
it possible, and lowering the divisor changes capacity/transfer calculations
without changing that count. Full-stack retention, automatic splitting,
clamping, rejection, stranded stacks and item loss during later operations or
reload are **not established**. Neither “the game deletes excess” nor “all
excess is preserved” is a checked result. The exact outcome after saving and
restarting with lower limits remains a release blocker on every build.

A clean restart is therefore **not** a proven safe reset or migration. No
stock-save deserializer/clamp ID is added on incomplete evidence. Backing up a
save does not turn an unverified conversion into a safe runtime policy.

## Smallest safe design

**Design conclusion: keep the requested method unavailable.** The existing
[host-owned policy framework](../../bsx/lua/POLICIES.md) requires scalar
publication on FRAME, one owner, default-off per-name opt-in, Changes
folder/hash approval, and reset before stop/reload/error/teardown. It cannot
retain an unsafe stack increase indefinitely after its owner disappears.
The immediate-reset contract and the unproven oversized-count downgrade are
incompatible today. Do not add a pretend working setter, configuration key,
cached-pointer rollback, or native-tier bypass.

For a later implementation, **inferred preferred architecture** is a compiled
consumer-side adapter, because it can forward native calls without modifying
shared definition memory. However, 640 alone is insufficient. First establish
one common decision point or a reviewed, complete set of consumer adapters
covering direct raw reads, occupancy accounting, requests and UI calculations.
Publishing a factor between phases of one transaction must not let its checks
and application use different limits. The existing scalar slot does not by
itself provide that transaction consistency or identify the controlled owner.

The bounded contract should accept an integer factor **1..1000**, preserve
factor-one semantics, and consider only explicitly eligible definitions whose
native base is **greater than one and below 999999**. Keep sentinel, gear,
quest and native special-policy/exempt definitions unchanged. Use checked
integer multiplication with a **999999** ceiling; do not turn an already
larger base into a reduction. Eligibility and exclusions need native evidence,
not just names or the fact that a base exceeds one. Never edit item counts,
instance IDs, durability, ownership limits or capacity, fabricate requests,
or run Lua on a native hook thread.

**Inferred alternative, currently rejected:** writing definitions in a proven
native construction phase would naturally reach direct readers, but 641/642
do not establish exclusive writer ownership. It would need a native lifetime
and generation contract, original/last-written values per identity/generation,
proof against duplicate multiplication, and foreign-writer conflict handling.
An arbitrary FRAME cache walk is not that phase. Restoring borrowed pointers
after invalidation is forbidden; a mismatch must refuse, not overwrite another
writer. This is substantially more than the current eight-byte scalar policy
slot and is not the smallest safe extension.

Before either design can enable increases, it must also establish a lossless
disable/reset policy for already oversized stacks, across all owned storages
and save/reload. Do not silently split/delete, retry uncertain moves, rewrite
saves, or defer an unsafe reset to a supposedly clean reload. If native
reconciliation cannot be proven, the feature remains unavailable.

## Live acceptance required, not performed

Run only in a separately authorized session with disposable copied saves and
recorded exact builds. These checks are needed for **each** supported build;
an offline signature match or fake-definition test cannot replace them.

1. Trace the listed consumers, native threads/realm, controlled owner,
   transaction boundaries and cache identities during startup, first item
   access, save loading, travel, title return and teardown. Include unloaded
   rows and repeated table loads. Establish every invalidation/destruction path.
2. With no changes first, trace stacking, Split, both directions of each
   storage move, ground/corpse/automatic pickup, purchase/buyback and full or
   locked destinations. Confirm which UI actions reach the mapped paths and
   find any consumers that bypass them.
3. Exercise ordinary stackables, base-one items, sentinel/large-count items,
   quest/gear/exempt items, and counts around each base/effective boundary.
   Check exact count conservation, instance identity, capacity, error results
   and ordinary refusal behavior through native completion/readback.
4. Create an oversized stack only after that intervention is separately
   approved. Test a decrease, reset, script removal/error/reload, gate
   revocation and process restart. Confirm that no lifecycle path strands,
   duplicates or loses items, including with full destinations.
5. Save and reload oversized stacks with the same factor, a lower factor,
   factor one and the modifier absent. Inspect both saved and reconstructed
   counts in every storage; repeat after a supported game update. Establish
   whether reconciliation is needed before saving, before load, or both.
6. Test coexistence with both inspected mods and a foreign definition writer,
   including same-value writes, cache-address reuse and mid-transaction
   changes. Refusal must preserve native behavior and the other owner.

Until these gates are met, the deliverable is the checked map and three IDs,
with a **not-safe** policy result. No game launch, live hook, save modification
or BSX Lua host change was part of it.
