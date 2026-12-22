# Inventory definitions, bucket writes, dye and visual equipment

The original IDs 813-823 cover inventory, item and dye code that Kaehotic Creations mods use. A static review of mods' byte patterns proposed those sites and names. The [visual equipment follow-up](#visual-equipment-overrides) traces two more functions from native callers. All checks here are offline. These IDs supply no Lua mutation API.

What was dropped from the candidate list, and why:

- 0x230C870 is already ID 732 (`OwnedMercenaryMap::FindByMercenaryNo`).
- A key/flag queue (0x54E310) and an actor stack-policy byte helper (0xCC88A70) could not be named with confidence.
- 0xCC8DE10 is the protector body behind `Inventory::RemoveAtSlot` (ID 261), which already points at the stable entry.
- A placement-vector cleanup (0x8989EA0) lives in mutated protector code. Its bytes differ on every build, which is why a signature matched only on 3462; that is not evidence of new code.

## Builds and values

Images: `dumps\2976.cddump`, `dumps\1.0.0.3392.cddump`, and the 3424/3446/3460/3462 exes in `dumps\`. Values are unique signature results; "none" means no stored value, not necessarily that the function is absent.

| ID | Name | Kind | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 |
|---:|---|---|---|---|---|---|---|---|
| 813 | `BinaryReader::ReadString` | function | 0x141F4C0 | 0x15FC6F0 | 0x15FD820 | 0x15FE3D0 | 0x16014E0 | 0x16014E0 |
| 814 | `InventoryInfo::ReadDefinition` | function | 0x1508740 | 0x170C5F0 | 0x170D720 | 0x170E2D0 | 0x17113E0 | 0x17113E0 |
| 815 | `InventoryInfo::AcceptsItem` | function | 0xCF41370 | 0xBD1A7D0 | 0xBE434C0 | 0xBCC2740 | 0xBB89CD0 | 0xBB9F470 |
| 816 | `InventoryBucket::WriteOrMergeItem` | function | 0xF48C770 | 0xDA76620 | 0xDBE9AD0 | 0xD937AA0 | 0xD8C81B0 | 0xD941AE0 |
| 817 | `pa::ServerInventoryActorComponent::vftable` | vtable | 0x5B2B760 | 0x5EE3830 | 0x5EE5848 | 0x5EE7948 | 0x5EEBB40 | 0x5EECA98 |
| 818 | `ServerInventoryActorComponent::Slot13` | function | 0x2B3E460 | 0x2DCB2C0 | 0x2DCC8F0 | 0x2DCE240 | 0x2DD1D90 | 0x2DD20C0 |
| 819 | `PartPrefabDyeSlotInfo::ReadDefinition` | function | 0x1512220 | 0x1719F00 | 0x171B030 | 0x171BBE0 | 0x171ECF0 | 0x171ECF0 |
| 820 | `PartPrefabDyeSlotInfo::ReadSubMeshList` | function | 0x152FA00 | 0x1738570 | 0x17396A0 | 0x173A250 | 0x173D360 | 0x173D360 |
| 821 | `ItemDye::ApplyDyeListByEquipSlot` | function | 0x9911F0 | 0xA921B0 | 0xA929B0 | 0xA92A70 | 0xA935C0 | 0xA935C0 |
| 822 | `Appearance::SetVisualEquipItem` | function | 0x995B80 | 0xA96A80 | 0xA97280 | 0xA97340 | 0xA97E90 | 0xA97E90 |
| 823 | `Equipment::FindItemRowBySlotTag` | function | 0x20C31C0 | 0x227D030 | 0x227E270 | 0x227F420 | 0x22827E0 | 0x22827E0 |

On 2976, the reader at `0x1508740` references the InventoryInfo `_defaultSlotCount` and `_maxSlotCount` diagnostics and stores the key at output+0 instead of +8. The dye reader at `0x1512220` references its `_subMeshList` and `_meshFileName` diagnostics, uses output+0x18/+0x28 instead of +0x10/+0x20, and calls the 0x38-byte submesh-list reader at `0x152FA00`. ID 816 calls through thunk `0x1AAFD70` to the matching inventory acceptance body at `0xCF41370`; the older row's key and skip flag are +0 and +0x9C, versus +8 and +0x0C later. The added 2976 alternatives and retained later signatures resolve these four entries without disagreement on all seven supplied images. The [gap-review table](BUILD_EVIDENCE.md#older-build-gap-review) includes 3479, the guarded recipes and their limits. Do not reuse later layouts on 2976.

## Definition readers (813, 814, 819, 820)

The game reads its definition tables from binary data through a reader object whose `Read(buffer, size)` vtable slot is +0x08 on 2976 and +0x28 on later builds; it returns AL. When a field fails to read, it logs a Korean message naming the field ("failed to read _x of Class"). Those messages, referenced from each reader, give the class and field names used here.

1. **BinaryReader::ReadString (813)**: RCX = reader, RDX = destination string slot. It reads a u32 length, then that many bytes, and stores a new reference-counted string object in [RDX]. AL = 0 when a read fails. On 2976 it uses a native allocation; later versions use a stack buffer for lengths below 0x800. A shared caller identifies the reader uniquely on all seven supplied builds, including 3479. It has more than 400 call sites: definition readers, the `.paloc` string tables and the game-version map.
2. **InventoryInfo::ReadDefinition (814)**: RCX = reader, RDX = the InventoryInfo row being filled. The messages name `_defaultSlotCount` and `_maxSlotCount`; the u16 `_key` lands at row+0 on 2976, or +0x08 later. Mods patch its field stores to change slot counts as rows load.
3. **PartPrefabDyeSlotInfo::ReadDefinition (819)** reads a dye slot of a part prefab: `_stringKey`, `_key`, `_subMeshList` (into +0x18 on 2976 or +0x10 later, through 820) and `_meshFileName` (a string into +0x28 on 2976 or +0x20 later, through 813).
4. **PartPrefabDyeSlotInfo::ReadSubMeshList (820)** reads a u32 count and that many 0x38-byte sub-mesh records into the vector at RDX. Its signature goes through 819's call, guarded by an `expect`.

## Bucket writes (815, 816)

1. **InventoryBucket::WriteOrMergeItem (816)** places one 0xC8-byte item value into a slot of a bucket:
   - RCX = bucket: item values at +0x00, u16 slot capacity at +0x08, u16 InventoryInfo index at +0x10, u16 used count at +0x12.
   - RDX = int32 status, returned in RAX.
   - R8 = item value: row at +0x08, amount at +0x10.
   - R9W = signed 16-bit slot.
   - Entry RSP+0x28 = an actor-dependent byte.

   It grows the bucket when the slot is past its capacity, then asks 815 whether the bucket's inventory accepts the item, and refuses (a status code) when not. It then merges into an occupied slot (adding the amount, with the value at +0x18 averaged by amount) or copies into an empty one, and updates the used count. `Inventory::ApplyPlannedItem` (ID 260) calls it through a 5-byte stub. The body sits in the protector's `.text` region, so its first signature follows that call and the stub's jump. **Call ID 260, not this**: ownership, thread and rollback are not established for a direct call.
2. **InventoryInfo::AcceptsItem (815)**: RCX = InventoryInfo row, RDX = pointer to the item's u16 row; AL = 1 to accept. The checks run in order: unless the row's skip byte is set, the item's own inventory key (ItemInfo +0x428 on 2976 or +0x240 later) or its alternative key (+0x270 / +0x1B0) must equal the row's key; a match in the excluded list then rejects the item; and it accepts when the allowed list is empty or has a matching element (category byte ItemInfo +0xA3 / +0x37, or an additional item/type test). Patching it to accept everything is a policy override, not a native API.

For either prototype, first check the running build against the catalog's `checked_builds`, then read the [seven-build calling-shape review](PROTOTYPE_REVIEW.md). The new metadata does not establish ownership, thread safety or rollback and does not change the direct-call restrictions above.

## Server inventory component (817, 818)

`pa::ServerInventoryActorComponent` is found by RTTI on all six builds (817). Slot 13 (818) plans and applies item placements with `Inventory::InsertIntoHolder` (ID 146) and `Inventory::ApplyPlannedItem` (ID 260) under actor read scopes, and has the same callees on 2976. It keeps a slot name because the phase it serves (initial fill, migration or another reconciliation) is not established. Its first signature reads the vtable slot through RTTI (`ptr 0x68`).

## Dye and visual equipment (821, 822, 823)

1. **Equipment::FindItemRowBySlotTag (823)** writes to [RDX] the item row equipped in a slot, or 0xFFFF; RAX = RDX.
   - RCX = a component whose equipped-item list is at **+0xA0 on the DLC builds and +0x90 on 2976**. Its records are 0xD0 bytes: an item value followed by a u16 slot tag at +0xC8.
   - R8W = slot tag. R9B = extra checks (not established).

   The signature wildcards the list offset. It has 51 call sites, including IDs 601 and 147.
2. **ItemDye::ApplyDyeListByEquipSlot (821)** is the body that slot 2 of `pa::TrocTrDyeItemListByEquipSlotAck` calls. For each slot in the server's acknowledgement it finds the equipped item in that list and writes the dye records with `TrItemValue::UpsertDye` (ID 160). RCX = component, RDX = status (returned), R8 = the acknowledgement. Calling it without a real acknowledgement is not established as safe.
3. **Appearance::SetVisualEquipItem (822)** can append a descriptor for one slot. Callers include `ClientFrameEventSetVisualEquipItem` slot 1 (3434) and `TrocTrAddVisualEquipItemAck` slot 2 (5765). RCX is the equipment component, RDX points to the descriptor and R8 is a native item pointer forwarded to `Appearance::VisualEquipChange` (138) in R9.

## Visual equipment overrides

**A row match cannot prove ownership.** A second request for the same row can leave the original entry in place. A later remove can then delete somebody else's look. No supported callback guarantees a private override across gear changes or before the first loading-screen model.

The following RVAs identify the offline evidence. Resolve by name in a mod.

| Build | `Appearance::RemoveVisualEquipItem` (6679) | `Equipment::FindEquippableSlotForItem` (6680) |
|---|---|---|
| 1.0.0.3840 | `0xB16D30` | `0x23C37D0` |
| 1.0.0.3850 | `0xB16D30` | `0x23C36C0` |
| 1.0.0.3999 | `0xB35730` | `0x23DF220` |
| 1.0.0.4014 | `0xB35800` | `0x23DF2F0` |
| 1.0.0.4084 | `0xB35F40` | `0x23E1AB0` |
| 1.0.0.4090 | `0xB35F40` | `0x23E1AB0` |

### Slot selection and removal

1. On 3850, 3434 converts the item key, then tests byte `+0x10` of the event subrecord. It calls 822 at `0x80EADA` or 6679 at `0x80EAF5` with the same component in RCX and a stack descriptor in RDX. Its status cannot tell the caller whether a descriptor changed.
2. For a row other than `0xFFFF` both paths first call `Appearance::ResolveVisualSlotForItemRow` (1117). It constructs an item with 145, calls **6680** at `0xB181F5` with RCX = component and RDX = item, saves AX, destroys the item with 122 and tries alternatives only on `0xFFFF`. To observe the result before fallback, use the low word returned by 6680. A later fallback can select a slot that failed the first test.
3. **6680** uses the row at item `+8` and the character's equipment group. It tests candidate slots under read scope 319 and returns the first whose native status is zero, or `0xFFFF`. The call at `0x23C37EB` targets `0x23C4510` on 3850. Its body can use item `+0x90` before `+8` and checks character compatibility via 1143. A row alone cannot substitute for a constructed item. ID 280 also calls 6680 when its requested slot is unspecified. No equip request is needed to observe the lookup.
4. If 1117 fails for a supplied row, even an explicit slot cannot rescue it. Otherwise descriptor `+0xC` selects the slot when different from `0xFFFF`. On set, 822 also checks an explicit slot through 823. Slot selection and the actual equipped row are separate.

The component's `+0x208` pointer and `+0x210` u32 count describe 24-byte slots. Each has a u16 tag at `+0`, descriptor pointer at `+8` and u32 count at `+0x10`. Each 16-byte descriptor starts with a u16 row. These are observations on the listed images. Both lists can move.

Under native scope 1173, **6679** finds the first matching row in the selected slot. It copies the last descriptor over the match if necessary, decrements the **inner** count (`0xB16E43` on 3850), then calls 138 (`0xB16E5F`) with a fresh empty item. A miss skips that refresh. The checked callers discard the return value.

The separate stack descriptor matters. On 3850, 6679 rereads the input row at `0xB16E55` after the swap. A pointer into the list could now supply the replacement row to 138.

**When the list becomes empty**, 138 searches the equipped records by slot tag and copies the live item or the empty value. This explains how the game can reveal a newly equipped item without restoring an old inventory snapshot. With entries left, the empty temporary leads to construction from the first remaining descriptor. Swap removal can change which one that is.

### Collisions and dye

822 skips insertion and refresh on an equal row in the slot. On 3999, 4014, 4084 and 4090 it can also clear the existing byte `+0xE` when the incoming byte is zero. On 4090, 3434 supplies one, 5765 supplies zero and another native pass tests that byte before collecting entries for removal. **Never use it as a mod tag.** The removal comparison ignores it, dye, the descriptor address and the other fields.

For an experiment, skip occupied visual slots. Track the actor, component generation, slot and row, confirm a new insertion and abandon removal on any intervening writer or gap in observation. Even an identical readback cannot distinguish replacement by another writer. If removing only your own entry is mandatory, this pair alone cannot provide that guarantee.

The three checked callers of 822 on 3850 and 4090 use `119 → 822 → 122` with a default temporary. For a copied source the native lifetime is as follows.

1. Construct fresh, aligned native item storage with 119 in the game's allocator context. The checked item value spans `0xC8` bytes.
2. Assign with 121 (body 1006), RCX = constructed destination, RDX = valid borrowed source. This copies the whole item, including the dye vector at `+0x78` with count at `+0x80`. ID 137 is a separate copy constructor for fresh storage. Never shallow-copy owned members.
3. Keep the temporary alive for the synchronous call. Destroy only the temporary once with 122 on every exit after construction, including early exits. Do not retain native pointers or destroy the borrowed item.

138 can copy a supplied nonempty item during a refresh. Only the descriptor is stored in this list. The native caller sequence does not prove that supplying a dyed copy to 822 is safe or that dye survives a subsequent rebuild.

### Keys, remounts and load timing

Persist the serialized u32 ItemInfo key. Stage that key at `SaveGame::LoadSlot` (41) if observed. [SAVE_LOAD can replay late](../../bsx/EVENTS.md#a-save-load-no-plugin-misses-api-2). Discard ordinals and pointers on every table reload, remount or change of world. Equal counts and reused pointers cannot identify a table generation.

- **3049** (`Unclassified::SpouseOverhaulSiteA`) is a code ID at the jump to the native key conversion on these builds. 3434 and 4058 pass a writable u16 output in RCX and the full u32 key in EDX. The body looks in the manager's key index, stores the ordinal or `0xFFFF`, and sets AL for a non-sentinel result. The manager must already be valid. This evidence establishes neither publication timing nor permission to invoke the site.
- **6341** (`ItemInfo::Lookup`) takes the manager from 92 in RCX and the zero-extended ordinal in EDX. It can materialize a row and update cache timing. A passive reader should instead bound the ordinal by 450 (manager `+0x20`), use 5689 (manager `+0x18`) with `0x30`-byte entries and check 5690 (entry `+0x20`). Reject null, the empty row (94), sentinel ordinals and mismatches against 452 (row `+0`, u32). Treat an unloaded row as unknown.
- **642** builds the index. On 3850 and 4090 its loop also stores the u32 key at entry `+0` before incrementing the count. ID 452 applies only to the materialized row. 641 reads individual definitions. Neither callback certifies that the table, actor or model is ready.

[BSX FRAME and defer](../../bsx/README.md#game-events) schedule game-thread work. They do not prove a safe mutation phase for 822 or 6679. [WORLD_READY](../../bsx/EVENTS.md#world-readiness-api-3) follows SAVE_LOADED for saves. Reacquire the controlled actor and table there for observation. Recheck actual gear on equipment completion. A live trace still needs to establish the first model build, thread, held scopes, concurrent writers and dye retention.

## Reproducing

Copy `db/` to a scratch folder, then run `python -m cdal_tools --db <copy> resolve <image> --build <build>` with `PYTHONPATH=python`. Compare the results with the table and check each alternative as described in the [gap review](BUILD_EVIDENCE.md#older-build-gap-review). Resolve clears checked-ID approvals in the copy; carry back only independently checked missing values.
