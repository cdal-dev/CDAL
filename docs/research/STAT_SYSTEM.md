# Native stat system: offline map

Day-6 follow-up: [the client request investigation](#client-stat-request-follow-up) identifies a movement-input caller and an ID-10 observation gap on all five builds. `game.stats.add` refuses by default. [heal_hotkey](../../bsx/lua/examples/heal_hotkey/main.lua) reports approval without sending a request.

This map was checked by disassembly on **1.0.0.2976, 3392, 3424, 3446 and 3460**. “Checked” below means instructions/data in the supplied images, not a successful call in a running game. Gameplay meanings, clock units, thread requirements and proposed script helpers are explicitly **inferred** until probed. No BSX/Lua API is added here.

IDs 290–299 add definition lookup, mutation predicates, maximum/minimum contributions, a regeneration hold and deadline maintenance. They have unique signature resolutions and stored `resolved` values on all five builds. The function names describe observed operations; they are not recovered source names. See the per-build addresses below.

## Stat names and numeric keys

The d6-scope read audit (`bsx/lua/READS_CONTRACT.md`) rechecks 47/157's definition-lookup edges on all five builds. `game.stats.read` still refuses: bounded ownership/lock acquisition, FRAME phase and non-loading current-value evaluation are unestablished. The new hotkey diagnostic reports this reason and elapsed refusal time, never substitutes stored HP for current/max, and does not call mutation ID 77.

**Checked correction:** the supplied 3460 run reports `stat row key differs` for `game.stat_name(0)`. The helper incorrectly compared the compact cache ordinal with `_key`. Disassembly of ID 290 and the row parsers on all five builds confirms direct ordinal indexing and independent serialized keys. The fix retains guarded reads and stable root/row/key/string checks. Fake-host fixtures reproduce a row at ordinal 0 with serialized key 90001 on each build; the expected name succeeds. The actual 3460 name after this fix remains an in-game check.

Lua read-helper follow-up: the five-build evidence (`bsx/lua/READS_CONTRACT.md`) now checks the shared item/StatusInfo narrow-string storage on all five builds, including 2976. This supersedes the earlier unverified-string caveat below. Lua API 3 `game.stat_name(id)` copies the internal name of an already cached row selected by compact ordinal, independently of its serialized `_key`. `game.stats.read(actor, id)` explicitly refuses because it cannot acquire native actor ownership/read locks under the no-native-call contract; it returns neither stored nor time-dependent values. See [the module reference](../../bsx/lua/GAME_READS.md#lua-api-3-read-snapshots).

**Checked:** a lazy resource named `statusinfo` supplies rows indexed by compact ordinal; the serialized u32 `_key` is a separate identity. `StatusInfo::sTable` (291) is the address of a pointer; dereference once to get the table. Table `+0x08` is a u32 compact-row capacity; `+0x58` points to a cache of row pointers, indexed by `ordinal * 8`. A null cache slot is unloaded, not proof that the key is absent. The lookup can allocate/load data and can return a default row, so a non-null result alone is not a valid-key check.

`StatusInfo::LookupByKey` (290) has **different ABIs**:

| Build | Arguments at entry | Result |
|---|---|---|
| 2976 | RCX = readable `const uint16_t*` | RAX = borrowed row/default-row pointer |
| 3392, 3424, 3446, 3460 | EDX = zero-extended key; RCX unused by the entry | RAX = borrowed row/default-row pointer |

No stack arguments. Keep the compact ordinal below `0xFFFF` and the table capacity. Do not compare the returned serialized row key with that ordinal: the native cached-return path does not impose that equality. The historical `LookupByKey` name is retained for compatibility. The lookup is not a side-effect-free script read; loader/cache synchronization is not established by this map. Prefer guarded reads of already loaded rows on a validated game callback, and copy strings into script-owned storage.

**Checked row offsets** (hex; unused padding is omitted):

| Field | Type | 2976 | 3392–3460 |
|---|---|---:|---:|
| `_key` | u32 | 00 | 08 |
| `_stringKey` | string reference | 08 | 00 |
| `_isBlocked` | byte | 10 | 0C |
| `_regenerateType` | byte | 11 | 1A |
| `_statusIndexXXXXX` | u32 | 14 | 2C |
| `_isHardCoded` | byte | 18 | 18 |
| `_initValueType` | byte | 19 | 1B |
| `_minResistanceStatusInfo` | u16 | 1A | 24 |
| `_maxResistanceStatusInfo` | u16 | 1C | 1E |
| `_isResistanceStat` | byte | 1E | 19 |
| `_isElementalStat` | byte | 1F | 17 |
| `_blockRegenOnMinStatTick` | u64 | 20 | 48 |
| `_decreaseOnItemBroken` | byte | 28 | 1C |
| `_buffInfo` | u16 | 2A | 22 |
| `_actualStatusKeyToRefer` | u32 | 2C | 34 |
| `_statType` / `_staticStatType` | byte each | 30 / 31 | 10 / 11 |
| `_elementalStatType` | byte | 32 | 0F |
| `_activeKnowledgeInfo` | u16 | 34 | 20 |
| `_sendGimmickEventKeyForStatChanged` | u32 | 38 | 30 |
| `_reserveSlotInfoList` | container, internals not mapped | 40 | 50 |
| `_useLimitHitMinStat` / `_useLimitHitMaxStat` | byte each | 50 / 51 | 0D / 0E |
| `_statusKeyHashCode32` / `_minHashCode32` / `_maxHashCode32` | u32 each | 54 / 58 / 5C | 38 / 40 / 3C |
| `_isFullRecoverWhenRevived` / `_usePercent` | byte each | 60 / 61 | 15 / 16 |
| `_isRepeatUpdateFromServer` | byte | 62 | 14 |
| `_statLevelData` / `_frameEventAttributeListByLevel` | containers, internals not mapped | 68 / 78 | 60 / 70 |
| `_isResetOnRevive` / `_mustShowInUITooltip` | byte each | 88 / 89 | 12 / 13 |
| `_notEnoughResourceMessage` | u32 | 8C | 28 |
| `_uiTemplateName` / `_uiComponentName` | u16 each | 90 / 92 | 82 / 80 |
| `_minPassiveSkillList` / `_maxPassiveSkillList` | containers, internals not mapped | 98 / A8 | 88 / 98 |

The diagnostic names and destination offsets come from each build's row parser. On 3460 the string reference is a pointer to a holder whose first pointer addresses the text; guard both reads and impose a length bound. That string representation is **not yet checked on 2976**. These are internal data names, not localized display labels.

### The HP-special runtime definition

**Checked:** the object whose `+0xA0` is compared in `ApplyStatDelta` is a separate runtime name-to-key object, not a `StatusInfo` row. Its initializer hashes names, looks them up through the table's hash buckets, and stores the resulting u16 key (or `0xFFFF`). On 3460 the TLS-selected global slots are RVAs `0x71B6038` and `0x71B6040`; from the selected slot, follow `*slot`, then `+8`, then `+0x10` to the name object. These RVAs are research evidence, not addresses to embed in a mod.

The following field/name pairs are **checked on all five builds**. They are runtime object offsets, **not numeric stat IDs**:

| Fields | Names in field order |
|---|---|
| A0, A2, A4 | `Hp`, `Fatal`, `KnockOut` |
| A6, A8, AA, AC, AE | `DDD`, `DPV`, `DHIT`, `DDV`, `DPVRate` |
| B0, B2, B4, B6 | `CriticalDamage`, `CriticalRate`, `AttackedDamageRate`, `AttackedDamageReduction` |
| B8, BA, BC, BE | `AttackSpeedRate`, `MoveSpeedRate`, `ClimbSpeedRate`, `SwimSpeedRate` |
| C0, C2, C4, C6, C8, CA | `EquipDropRate`, `AddMoneyDropRate`, `MoveSpeedLevel`, `AccLevel`, `RotationLevel`, `JumpLevel` |
| CC, CE | `Temperature`, `Electricity` |
| E0, E2, E4, E6, E8, EA | configurable defaults: `pressure`, `GuardPVRate`, `KnockOutPVRate`, `Stamina`, `RangeHitRate`, `morale` |
| EC, EE, F0, F2, F4 | configurable defaults: `EquipMainWeapon`, `EquipLeftMainWeapon`, `EquipSubWeapon1`, `EquipSubWeapon2`, `EquipBow` |
| F6, F8, FA, FC, FE, 100, 102 | configurable defaults: `DDD`, `DPV`, `BareHandDDD`, `BareFootDDD`, `Hp`, `Mp`, `Fury` |

**Not established:** a complete u16-to-name enumeration. The populated tables/rows are heap objects outside the supplied module dumps; disk images contain initialization code, not that live state. HP=0, stamina=17 and spirit=18 are **mod-source leads**, not five-build numeric proofs. `Mp`/spirit equivalence also needs a live row/UI correlation. The reported 3460 HP reading of 1650000 is a user observation; with HP's x1000 scale it represents 1650, but it does not identify every key or every stat's display unit.

**Helper sketch (not implemented):** `game.stats.describe(key)` returns `{key, internal_name, regen_type}` from a guarded, bounded, already-cached row; unknown/unloaded or concurrently changed rows return unavailable; a serialized key differing from the compact ordinal is valid. A separate controlled native probe can witness lazy lookup. Do not scan the whole key space by calling the loader from Lua.

## GetStatEntry and the entry structure

**Checked:** ID 47 takes `(StatusComponent* RCX, u16 DX)`, no stack arguments, and returns a borrowed entry or null for mapping `-1`. It does not index the entry array directly by key:

1. Follow `*component` to its owner and read owner `+0x30` for the character-info key.
2. Character-info row selects a stat group: u16 `+0x5B8` on 2976, `+0x3A6` later.
3. Read the requested StatusInfo row's `statusIndexXXXXX`: `+0x14` on 2976, `+0x2C` later.
4. Index the group's i32 mapping array: pointer `+0x58` on 2976, `+0x50` later.
5. If mapped index is not `-1`, return `component.entries(+0x58) + index * 0x90`.

**Checked:** component `+0x60` is the entry count used by the reset loop. This function does not guard arbitrary object pointers or all array bounds. Future helpers must validate the key, mapping/count, entry key and actor lifetime. `CanChangeStat` (292) also tests nonzero definition `regenerateType`, nonempty stat group and mapping != -1; its AL Boolean is a native eligibility predicate, not a lifetime/thread-safety check.

| Entry offset | Type | Checked storage/arithmetic role; meaning qualifiers |
|---:|---|---|
| 00 | u16 | definition key |
| 08 | i64 | stored current; not necessarily the current value at a later time |
| 10 | i64 | active signed regeneration/drain rate |
| 18 | i64 | computed nominal maximum |
| 20 | i64 | excess above nominal maximum; effective upper bound is `+18 + +20`; setter recomputes remaining excess |
| 28 | i64 | lower bound |
| 30 | i64 | threshold used with byte `+52`; gameplay interpretation remains inferred |
| 38 | u64 | last materialization timestamp |
| 40 | u64 | regeneration deadline after reaching the lower bound |
| 48 | u64 | update serial, incremented on writes |
| 50 | 16 bits | signed in value arithmetic; native fractional/carry state |
| 52 | byte | threshold latch; gameplay label remains inferred |
| 53 | signed byte | nested regeneration hold count; positive blocks time advance |
| 58 / 60 | i64 each | base maximum / base lower bound |
| 68 / 70 | i64 each | additive lower-bound / maximum contributions |
| 78 | i64 | proportional maximum contribution; neutral 0, multiplier construction adds 1000000 |
| 80 / 88 | i64 each | base / additive regeneration contributions, summed into `+10` by rebuild |

**Helper sketch:** `game.stats.snapshot(key)` uses ID 47 for the live controlled actor, copies bounds and calls ID 157 at the same native clock epoch. Decimal strings preserve i64 values. Do not retain entry pointers across actor replacement/save load or write these fields from a script.

## Current value, time and regeneration

### GetValueAt (existing ID 157)

**Checked ABI:** `int64_t* fn(entry RCX, int64_t* out RDX, uint64_t time R8, int16_t* carry R9)`, no stack arguments; returns `out`. It writes `out` and sometimes `carry`, not the entry itself; definition lookup may load/cache a row. Initialize carry to zero, because early exits do not write it.

**Checked:** returns stored current if definition regenerateType != 2, time <= last time, hold count > 0, or stored current <= lower bound while time <= deadline. Otherwise it calculates a signed rate coefficient with double arithmetic:

`coefficient = trunc((rate / 1000.0) / (RateDivisor / 1000.0) * 1000.0)`

Elapsed time normally starts at `+38`. If a nonzero deadline lies strictly between last time and requested time, the baseline becomes the lower bound and elapsed time starts at the deadline. It adds `trunc((elapsed * coefficient + signed16(+50)) / 100)` and clamps to the lower/effective upper bounds. Integer arithmetic is native 64-bit arithmetic, not an overflow-safe mathematical model. The unclamped carry path operates on the already divided increment (another division by 100, followed by a low-word remainder calculation); do not replace it with the conventional numerator modulo 100.

**Checked:** ID 299 is the scalar's address, not a pointer-to-pointer. It is 10000 in the supplied 2976/3392 dumps and zero before runtime initialization in the later disk images. **Inferred:** interpreting time as milliseconds and rate as displayed units per second; measure the clock before relying on either. Do not write this shared scalar.

**Helper sketch:** the snapshot helper calls the native value function after validating initialization and lifetime; it does not emulate regeneration in Lua.

### SetCurrent (existing ID 79)

**Checked ABI:** `(entry RCX, u64 time RDX, i64 newValue R8, raw16 carry R9W)`, no stack arguments. Treat return as void. It clamps, updates the threshold latch and excess, increments the serial, and stores current/time/carry. No owner scope or higher-level notification is established here. This is an internal primitive, not a complete actor setter.

**Helper sketch:** a future `game.stats.set_current` should calculate a bounded delta through an actor-level path with all its arguments and notifications, rather than expose ID 79 directly. Reaching a lower bound has extra deadline semantics in ID 223.

### Add regeneration (existing ID 77, named ApplyStaminaNet)

**Checked ABI:** `bool fn(component RCX, u16 key DX, u64 time R8, i64 rateDelta R9, Snapshot* out [entry RSP+0x28])`. This operates on a selected stat, not exclusively stamina. It returns false for failed native eligibility or zero delta; otherwise materializes current when appropriate, adds delta to `+10` and `+88`, refreshes the deadline, fills the snapshot and returns true in AL. The fifth argument is **required writable storage**, not an opaque scalar. No owner scope is acquired in this function.

**Checked snapshot writes:** u32 key `+00`; i64 current/min/max/excess/threshold `+08/+10/+18/+20/+28`; time/rate/serial `+30/+38/+40`; carry `+48` (u16); latch/hold `+4A/+4B` (bytes); deadline `+50` (u64). The buffer must cover at least `0x58` bytes and have suitable alignment; padding is not written. Its fill helper is internal and has no new ID.

**Helper sketch:** `game.stats.add_regen(key, decimal_delta)` would need an established owner scope, native timestamp and snapshot notification path. An absolute `set_regen` must account for base/contribution ownership; subtracting a stale observed rate is not a safe implementation.

### AdjustRegenHold (297) and RefreshRegenDeadline (298)

**Checked:** 297 takes `(component RCX, bool acquire DL, u16 key R8W)`, no stack arguments, no caller timestamp, return treated as void. It obtains the native time with a TLS adjustment, owns an actor scope, materializes current as required, adjusts the signed-byte hold counter, and uses native snapshot notifications. Decrementing to zero restarts its timestamp. Native arithmetic does not guard unbalanced acquire/release or byte overflow.

**Helper sketch:** a future hold token could pair acquisition and release, bound nesting and invalidate on actor replacement. Script unload cannot blindly release against a new actor. Live reentrancy and lifecycle validation is required.

**Checked:** 298 takes `(entry RCX, u64 time RDX)`, no stack arguments, return treated as void. The ID names the published JMP thunk. If the definition has a floor-delay duration, the body may leave an active floor delay alone, clear the deadline for nonnegative rate, or estimate time to reach the lower bound using float arithmetic and then add the definition delay. Delay-addition overflow saturates to `UINT64_MAX`; this is not general overflow validation. It writes `+40`, and does not acquire an actor scope or notify the owner.

**Helper sketch:** use 298 only inside a correctly scoped regeneration helper; it is not an independent script operation.

## Maximum, minimum and fill mutations

All four entries below are **checked on all five builds**. They obtain an actor scope through the owner chain, operate on an entry, release the scope and dispatch native owner callbacks. Calls can therefore reenter game/plugin code. This proves an internal scope exists, **not** that a worker-thread call is permitted. The game-thread restriction for future helpers is a conservative **inference** pending a trace. Keep the actor alive throughout the call and use the game's clock epoch. Do not construct a fake component.

| ID | Complete entry arguments | Checked effect / return |
|---:|---|---|
| 293 AddMaxFlat | RCX component, DX key, R8 u64 time, R9 **const i64 pointer**, stack `+28` Boolean preserveRatio | Adds pointed delta to `+70`, rebuilds bounds/current; treat return as void |
| 294 AddMaxRate | RCX component, DX key, R8 u64 time, R9 **i64 scalar**, stack `+28` Boolean preserveRatio | Adds to `+78`; accumulated <= -1000000 becomes -990000; rebuilds bounds/current; void |
| 295 AddMinFlat | RCX component, DX key, R8 u64 time, R9 **const i64 pointer**; no stack arguments | Adds pointed delta to `+68`, rebuilds floor/current; void |
| 296 RaiseOvercapAndFill | RCX component, DX key, R8 u64 time, R9 **const i64 pointer**; no stack arguments | Only acts if proposed excess > existing `+20`; raises it, then applies an effective-cap-sized delta; void |

**Checked:** bounds rebuilding uses base maximum, flat contribution and `(1000000 + proportional contribution)` through the native checked-arithmetic helper; a failure can fall back to base+flat. It also handles HP-specific floor logic, elemental state, current/time/rate/carry/deadline and snapshots. **Inferred normal-case formula:** `(base + flat) * (1000000 + rate) / 1000000`; do not emulate its overflow/rounding/error paths. The preserveRatio flag feeds the old fill ratio into rebuilding; verify rounding and behavior for zero/negative spans in game.

**Helper sketches:** `game.stats.add_max(key, delta, preserve_ratio)`, `add_max_rate(key, millionths, preserve_ratio)`, and `add_min(key, delta)` could call 293/294/295 after policy, range, lifetime and thread checks. Contribution ownership and reversal need design. An overcap helper would need separate semantics and bounded nonnegative inputs. **296 is not a generic restore-full function:** it cannot lower excess, does nothing for an unchanged excess, and a cap-sized delta is not a universal fill operation for negative ranges.

## Other checked regeneration entry points

These two functions have checked sites on all five builds but no IDs yet. Their RVAs are evidence only.

| Operation | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---:|---:|---:|---:|---:|
| Materialize current and notify | 17AE1E0 | 18E0830 | 18E1A90 | 18E2660 | 18E5770 |
| Manage regeneration contribution | 17AFB10 | 18E2130 | 18E3390 | 18E3F60 | 18E7070 |

**Checked:** materialization takes `(component RCX, u16 key DX, u64 time R8)`, no stack arguments, return ignored. It checks the definition/group, obtains an owner scope, calls GetValueAt then SetCurrent and builds a snapshot. After releasing the scope it notifies the owner when the value changed. This supplies more surrounding protocol than calling ID 79 alone. **Helper sketch (inferred):** a future native refresh helper could use this path after it receives an ID and live thread/lifetime validation; read-only Lua snapshots should still avoid materializing a write.

**Checked:** the contribution wrapper takes **ten slots**, not the five used by ID 77: RCX component, DL mode byte, R8W target key, R9 timestamp; stack `+28` i64 contribution, `+30` nullable source object (reads source `+60`), `+38/+40` byte selectors, `+48` u16 related-stat key, `+50` readable u16-pointer related key. It builds a contribution record, queries related stats, owns an actor scope, calls a contribution-list helper then ID 77, and dispatches owner/elemental callbacks. Return is ignored. All six stack-slot widths and both ID-77 branches were checked on all five; the meanings of both trailing byte selectors and complete ownership rules remain unresolved. On **3460**, the contribution-list helper uses 0x30-byte records keyed by two u16 fields and branches on the mode to add/remove a contribution. Treat add/remove naming on other builds as **inferred** pending that subhelper's audit. **Helper sketch (inferred):** a contribution token API needs these keys and rollback rules; passing only `(stat, rate)` to this wrapper is unsafe.

An additional **HP bound-modifier path** is checked at RVAs `17AC9D0 / 18DF120 / 18E0380 / 18E0F50 / 18E4060` respectively. Its five entry slots are RCX component, RDX writable u32 result, R8D tag/index (meaning unresolved), R9 native modifier descriptor, and stack `+28` byte mode. It returns the result pointer and writes zero on the inspected completion path. It selects HP through runtime `+A0`, reads descriptor `+98/+A0`, updates component contribution state, rebuilds HP bounds/current under an owner scope and invokes native callbacks. **Helper sketch (inferred):** keep this as a probe lead until descriptor construction, tag semantics and rollback ownership are known; do not substitute a scalar max/min setter for its full protocol.

## Restore and buffs: checked coverage and remaining work

**Checked:** a reset loop selects only definitions with `isResetOnRevive`, calculates a target using `initValueType`, collects deltas, releases its owner scope and calls ID 10 for each selected stat. Target modes are lower bound (0), maximum (1), randomized between bounds (2), or character-defined initial value (3). A stat-type branch substitutes a caller-provided i64 delta. This is broader than restore-full. The interpretation “revive reset” is **inferred from the field names and control flow**, not a witnessed gameplay event. No new ID is assigned to it.

**Checked on all five:** eight buff processor leads from the earlier ID 10 research reach ID 10, sometimes through relocated bodies. They include `CommonSetStatRate`, `CommonVaryDataDefinedStat`, `CommonVaryDataDefinedStatNeedUnapply`, `CommonVaryDataDefinedStatOtherDataDefineStat`, `CommonVaryDataDefinedStatRate`, `CommonVaryStat`, `CommonVaryStatRate`, and `CommonVaryStaticStat` processors. “SetStatRate” computes a current-value target as a proportion of a maximum; it is not the additive regeneration path at ID 77. Processor class/slot labels originate in that earlier research; call edges were independently rechecked here. Full buff construction, dispatcher ownership and all virtual call sites remain unmapped.

**Helper sketch:** `game.stats.restore(key)` would calculate the bounded difference between effective max and native value, then use the fully specified actor delta path. An `apply_buff` helper is **not ready**: invoking a processor directly bypasses buff allocation, lifetime, unapply state and dispatch. Native buff objects and actor references cannot be synthesized from a Lua number.

The 3460 processor ABI and individual evidence are recorded in the day-5 CONTRACTS handoff. These mappings are a bounded inventory of the checked entry family and eight buff leads, not proof that every stat write in protected code or every indirect buff path has been found.

## Live probes before a helper is enabled

1. After save load, log ID 291's pointer, capacity, bounded loaded row keys/names, and the HP/Stamina runtime fields at `+A0/+E6`. Correlate HP/stamina/spirit UI changes with keys 0/17/18, without assuming those leads are correct. Repeat after actor replacement.
2. At ID 157, log entry key, requested time, `+08/+10/+18/+20/+28/+38/+40/+50/+53`, ID 299 and outputs before/after a short measured interval. Cover drain, regeneration, lower-bound delay, hold/release and fractional carry. This establishes clock/rate units and rounding.
3. Observe natural calls to 293–297: thread ID, actor generation, all entry/stack arguments, scope entry/exit and callback order. Correlate known equipment/buff changes with flat/proportional/floor contributions and preserveRatio behavior. Do not inject a change until those observations agree.
4. Observe ID 77's caller-owned scope and snapshot delivery; observe reset and buff paths during a normal revive and one naturally applied/removed buff. Confirm source actor, reason bytes, callback reentrancy and restoration behavior.

No live probe, game launch, installation or process read was performed for this map.

## Per-build evidence addresses

All values below are **RVAs**; the preferred image base in these inputs is `0x140000000`. Mods use CDAL IDs rather than these literals. IDs 293/294/297 address native relocated bodies; ID 298 addresses its checked thunk.

| Site | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---:|---:|---:|---:|---:|
| 290 LookupByKey | `0x5835F0` | `0x3DCE80` | `0x3DCF80` | `0x3DCFC0` | `0x3DD440` |
| 291 sTable | `0x6D69AE8` | `0x71ADB98` | `0x71AFA28` | `0x71B2A18` | `0x71B6C78` |
| 292 CanChangeStat | `0x17B05D0` | `0x18E2BE0` | `0x18E3E40` | `0x18E4A10` | `0x18E7B20` |
| 293 AddMaxFlat | `0xC7C85E0` | `0xB781EB0` | `0xB8C8530` | `0xB749FD0` | `0xB59D1F0` |
| 294 AddMaxRate | `0xC7CCD60` | `0xB787130` | `0xB8CB210` | `0xB74A480` | `0xB59ECF0` |
| 295 AddMinFlat | `0x17AE880` | `0x18E0EB0` | `0x18E2110` | `0x18E2CE0` | `0x18E5DF0` |
| 296 RaiseOvercapAndFill | `0x17B0230` | `0x18E2850` | `0x18E3AB0` | `0x18E4680` | `0x18E7790` |
| 297 AdjustRegenHold | `0xC7BBCF0` | `0xB776830` | `0xB8ACE40` | `0xB73C9B0` | `0xB589AE0` |
| 298 RefreshRegenDeadline | `0x17B3F20` | `0x18E6900` | `0x18E7B60` | `0x18E8730` | `0x18EB840` |
| 298 body | `0xC7EAC70` | `0xB79F160` | `0xB8DDFA0` | `0xB764330` | `0xB5B26B0` |
| 299 RateDivisor | `0x6D016C0` | `0x7142AA0` | `0x71448E0` | `0x71478D0` | `0x714BB30` |
| 10 ApplyStatDelta | `0x17AE080` | `0x18E06D0` | `0x18E1930` | `0x18E2500` | `0x18E5610` |
| 47 GetStatEntry | `0x17ADCC0` | `0x18E0320` | `0x18E1580` | `0x18E2150` | `0x18E5260` |
| 77 ApplyStaminaNet | `0x17B3300` | `0x18E5C70` | `0x18E6ED0` | `0x18E7AA0` | `0x18EABB0` |
| 79 SetCurrent thunk | `0x17B41B0` | `0x18E6BA0` | `0x18E7E00` | `0x18E89D0` | `0x18EBAE0` |
| 79 body | `0xC7EFDE0` | `0xB7A2880` | `0xB8E0190` | `0xB764900` | `0xB5B3350` |
| 157 GetValueAt | `0x17B4040` | `0x18E6A30` | `0x18E7C90` | `0x18E8860` | `0x18EB970` |
| 223 ApplyDelta | `0xC7E7960` | `0xB79BBF0` | `0xB8DBDD0` | `0xB763F80` | `0xB5B0C60` |
| Row parser | `0x1513C80` | `0x171B640` | `0x171C770` | `0x171D320` | `0x1720430` |
| Known-name initializer | `0x25C6C00` | `0x27EA220` | `0x27EB4D0` | `0x27EC680` | `0x27EFC50` |
| Internal bounds rebuild | `0x17AF170` | `0x18E17C0` | `0x18E2A20` | `0x18E35F0` | `0x18E6700` |
| Reset loop | `0x17b2e40` | `0x18e5790` | `0x18e69f0` | `0x18e75c0` | `0x18ea6d0` |
| Snapshot body | `0xc7ddf70` | `0xb792af0` | `0xb8d8160` | `0xb756ff0` | `0xb5aa380` |

## Client stat request follow-up

**Outcome:** retain `game.stats.add`'s exact refusal. A client request exists, but a controlled-player heal/stamina contract callable from FRAME is not established. No new ID is assigned from 490-509, no packet is fabricated, and no server function is called by Lua. The [Ctrl+F8 example](../../bsx/lua/examples/heal_hotkey/main.lua) checks approval only.

**Checked offline on 1 November 2026:** fresh disassembly of 2976/3392 memory images and 3424/3446/3460 executables, following protected entry jumps and validating direct references from exception-table function boundaries. The permitted 3392 EXE is absent; its CDDUMP is used. SHA-256 hashes match the five exact inputs (`bsx/STAT_CHANGE.md`). No process inspection or live call was performed. Every address below is an RVA, for research only.

### The accumulated-input route is reached from movement

**Checked on all five:** RTTI identifies `pa::NormalMovementMethod`; its primary vtable's zero-based slot 1 calls the routine that reaches builder 415. This adds a concrete caller identity to the earlier [builder map](REQUEST_PIPELINE.md#accumulated-input-builder-415).

| Build | Primary vtable | Slot 1 entry | CALL to input routine | Input routine | CALL 415 / multiply by 1000 |
|---|---|---|---|---|---|
| 2976 | `55CAB28` | `AB8BF0` | `AB8C14` | `AB96F0` | `ABA182` / `ABA150` |
| 3392 | `5949B98` | `BC3E00` | `BC3E24` | `BC4930` | `BC5382` / `BC534C` |
| 3424 | `594BB48` | `BC4600` | `BC4624` | `BC5130` | `BC5B82` / `BC5B4C` |
| 3446 | `594DC00` | `BC46C0` | `BC46E4` | `BC51F0` | `BC5C42` / `BC5C0C` |
| 3460 | `5951BF8` | `BC5650` | `BC5674` | `BC6180` | `BC6BD2` / `BC6B9C` |

**Checked ABI, all five:** `void builder(Actor* RCX, uint32 reserved EDX, const uint32* actor_key R8, const uint32* external_stat_key R9, const int64* input [entry RSP+0x28])`. The builder copies pointer inputs synchronously, obtains the routing byte from actor vfunc `+0x168`, refuses routing `0xFF`, tests framework `+0x112`, and calls sender 335. Its temporary queue result is discarded. EDX is homed, not serialized. The builder is not the eleven-argument ID-10 mutator or ID 77's snapshot-writing function.

**Checked packet layout, all five:** five-byte header, sixteen-byte payload (21 bytes total), little endian. Packet kind is `0x885` on 2976 and `0xA05` on 3392/3424/3446/3460. Header `+2` is routing, not the full target key; header `+3` is u16 payload length.

| Packet offset | Field | What is established |
|---|---|---|
| `+5` | u32 actor key | Receiver 348 uses it in keyed reference lookup 339. |
| `+9` | u32 external stat key | Receiver maps it to a compact u16 row; it is not the Lua ordinal. |
| `+0xD` | signed i64 input | Native caller multiplies its input by 1000; no general heal-unit conversion follows from that. |

**Checked target distinction:** the caller acquires the controlled routing actor, but obtains the payload key from its own `+0x20` object, then that object's `+0x60` key. For example, on 3460 these reads are `BC6BAB/BC6BAF`; the routing actor is passed separately at `BC6BCF`. The equivalent key reads are `ABA15D/ABA161`, `BC535B/BC535F`, `BC5B5B/BC5B5F`, `BC5C1B/BC5C1F`. **Inferred/unresolved:** when the two identities coincide, what movement/configuration selects the stat, whether input means a consumable delta in each relevant state, and whether the caller's thread/phase/scopes match BSX FRAME. A movement class name is not thread evidence; the equipment MAIN-thread trace does not establish this path.

### Dispatcher context and the STAT_CHANGE gap

**Checked on all five:** the initialized accumulated-input descriptor has route mode 0 at `+0x1C`. Dispatcher 340 branches to immediate execution for that mode. It does not unconditionally transfer this request to the queue drained by 349. Actual thread ID, TLS realm and session ownership remain **unresolved live properties**.

| Build | Accumulated-input descriptor | Dispatcher mode comparison | Receiver 348 | CALL lookup 339 | CALL ordinary mutator -> target | ID 10 CALLs same target |
|---|---|---|---|---|---|---|
| 2976 | `6A6F8D0` | `2774033` | `2972720` | `2972889` | `2972969 -> 17AE4B0` | `17AE15F` |
| 3392 | `6E9CF70` | `29A2376` | `2BDA870` | `2BDA9DF` | `2BDAABB -> 18E0AE0` | `18E07AF` |
| 3424 | `6E9EF70` | `29A3606` | `2BDC000` | `2BDC16F` | `2BDC24B -> 18E1D40` | `18E1A0F` |
| 3446 | `6EA1F70` | `29A47D6` | `2BDD950` | `2BDDABF` | `2BDDB9B -> 18E2910` | `18E25DF` |
| 3460 | `6EA5F70` | `29A7D86` | `2BE1220` | `2BE138F` | `2BE146B -> 18E5A20` | `18E56EF` |

**Checked, all five:** receiver 348 acquires the keyed actor reference, maps the external key, follows actor `+0x68 -> components+0x20 -> status+0x18`, obtains realm-adjusted native time, and supplies the scalar input and a null fifth argument to the ordinary mutator. It does not enter ID 10. The same target is ID 10's ordinary branch, separate from its HP-specific callee. The mutator has native eligibility, scope and notification paths; its direct call list does not call ID 10 either.

**Consequence:** this request does not pass through the entry observed by `STAT_CHANGE` (16). Indirect callbacks could generate other observations, so absence of event 16 is not proof that nothing changed; an unrelated event is not request confirmation. Even on an eventual ID-10-based path, event 16 is before-call evidence, not proof of the applied amount. Enabling a generic heal by substituting 415 would bypass the checked HP entry path and leave the requested confirmation contract unresolved.

### The cheat route still lacks a client contract

**Checked on all five:** receiver 347 parses widths `4,4,1,4,1,1`: target u32 key, external u32 stat key, operation byte, signed i32 amount, two mode bytes. Packet kinds are `0xA8F` on 2976 and `0x916` later. Its descriptor route mode is 1. The handler tests a native capability component's vfunc `+0x140` with selector 3 before keyed lookup. The gate is not Changes approval.

| Build | Cheat descriptor | Handler | Capability CALL | Conditional ID-10 CALLs |
|---|---|---|---|---|
| 2976 | `6A720C0` | `2C3FBF0` | `2C3FCE2` | `2C40819` |
| 3392 | `6E9FA30` | `2ED7470` | `2ED7561` | `2ED80DF`, `2ED81A7` |
| 3424 | `6EA1A30` | `2ED8C40` | `2ED8D31` | `2ED98AF`, `2ED9977` |
| 3446 | `6EA4A30` | `2EDA590` | `2EDA681` | `2EDB1FF`, `2EDB2C7` |
| 3460 | `6EA8A30` | `2EDE0E0` | `2EDE1D1` | `2EDED4F`, `2EDEE17` |

**Bounded negative result:** fresh direct-CALL/JMP references to 335, packet-immediate searches and matching scalar serializer shapes did not establish a client cheat builder on any of the five images. Protected constants and indirect callers limit this search. This does not prove that a builder or another heal request is absent. Client builder arguments, full operation/mode meanings, capability semantics and thread context remain **unresolved**. Existing use-item/reset/buff leads remain separate native operations; this follow-up does not establish an arbitrary stat-delta request through them.

### Exact next live probes

These are steps for a separately authorized run, **not yet performed**. Start on 3460; repeat the native observations on each older build before making a five-build calling-context claim. Keep the direct Lua mutation disabled throughout discovery.

1. First test the [heal_hotkey example](../../bsx/lua/examples/heal_hotkey/main.lua). With approval, Ctrl+F8 must log `changes approved; no request sent` with either value of `ServerCommands`. Without approval or with a stale digest it must remain read-only. This tests the host boundary, not a native stat request.
2. Use a separately reviewed **native observation plugin**, hooking through CDAL with all arguments/results forwarded unchanged. Observe 415, 335, 337, 340, 348 and 10; add 347/341/349 only for a naturally reached cheat route. For event comparison, set `[BSX] StatChange=1` and `StatChangePlayerOnly=0` before launch so the client-container filter cannot hide server targets. No new tracer is implemented here. The existing self-test samples ID 10 and cannot supply this request trace. Record every selected stat packet within a bounded capture, with dropped-record counts; sampled absence is inconclusive.
3. On FRAME and each selected native entry, copy thread ID, monotonic trace sequence, save/actor generation, native TLS realm identity, full target key, routing key, packet kind/length and session epoch. At 415 also copy all three pointed inputs and the routing actor's identity while its native scope is valid. Do not retain raw actor/packet pointers or invoke Lua on a transport/simulation thread.
4. In a loaded save, record short labeled intervals of standing idle, walking, sprinting/draining stamina, resting/regenerating, taking damage and consuming one ordinary healing item. Do not invoke a cheat, inject a packet, call a receiver or alter a capability/TLS byte to force coverage. Record which actions actually reach 415. At 348 correlate the received key, mapped row, referenced server actor and ordinary-mutator arguments with the sender. If no request appears, report that bounded absence and retain the refusal.
5. Under existing native ownership/read scopes, copy loaded StatusInfo ordinal, serialized external key, internal name and the HP/Stamina runtime-name selections. Preserve the 2976 pointer-argument versus later scalar lookup ABI; prefer already cached rows. Correlate UI changes and before/after native values, bounds, times and replication for those exact identities. Do not assume ordinal 0/17/18 is the packet key or multiply/divide Lua units by 1000 without measured evidence.
6. Repeat through a character switch, save reload and a natural respawn. Determine session/key replacement, stale-queue rejection, actual dispatcher/receiver threads and whether the native movement call holds scopes or TLS that a FRAME call lacks. A shared OS thread alone does not establish phase/reentrancy safety. For a naturally available cheat action, capture the legitimate builder's complete stack/payload and native capability result before considering that route.
7. Only after the missing contract is established on all five builds may implementation follow the equip guards: API-3 manifest plus folder/hash approval, declared IDs, exact build, FRAME, controlled target, bounded known stats/amount, and a sender-335 token returning true only for exactly one expected packet/status zero. Pair any ID-10 observation with target/generation and guarded post-application state; do not use source actor as target or call event 16 completion. For a route bypassing ID 10, first establish a suitable observation contract. Cancel on actor/save replacement; never retry an uncertain send automatically. Persistence checks belong to that later mutation acceptance run.

The reproduction scripts ran outside the repository. They evaluate the protected RIP-constant arithmetic as well as immediate widths; the first two 2976 serializer widths are disguised constants, both resolving to 4. The tables above keep the reviewable evidence. The fake-host `bsx_lua_stat_requests` and `bsx_lua_heal_hotkey` tests cover default refusal and approval reporting, including zero guarded reads/native calls/sender installation and queued-key cancellation on reload.

## Native stat definitions and mutation contracts

IDs 290–299 are checked offline on game builds 2976, 3392, 3424, 3446 and 3460. Read the [stat-system map](STAT_SYSTEM.md) before casting a function pointer or reading a definition row. The definition lookup ABI and row layout change after 2976; stored current can differ from the value at the current game time. Numeric HP/stamina/spirit keys still need live confirmation.

| ID | Name | Purpose |
|---:|---|---|
| 290 | `StatusInfo::LookupByKey` | Lazy definition lookup; build-dependent ABI |
| 291 | `StatusInfo::sTable` | Pointer slot for the definition table/cache |
| 292 | `StatusComponent::CanChangeStat` | Native eligibility predicate, not a lifetime check |
| 293 | `StatusComponent::AddMaxFlat` | Add a pointed flat maximum contribution |
| 294 | `StatusComponent::AddMaxRate` | Add a scalar proportional maximum contribution |
| 295 | `StatusComponent::AddMinFlat` | Add a pointed lower-bound contribution |
| 296 | `StatusComponent::RaiseOvercapAndFill` | Raise excess capacity and apply a cap-sized delta |
| 297 | `StatusComponent::AdjustRegenHold` | Balanced signed-byte regeneration hold counter |
| 298 | `StatEntry::RefreshRegenDeadline` | Internal deadline maintenance thunk |
| 299 | `StatEntry::RateDivisor` | Read-only scalar used by time-dependent values |

Use `require()` for every ID a feature needs, bounded inputs and guarded reads. Function resolution is not permission to call from an arbitrary thread. The map also records ID 77's required writable snapshot argument and the live checks needed before implementing a script change helper. No BSX/Lua API changes accompany these IDs.
