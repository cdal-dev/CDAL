# Items and equipment: call contracts

Native inventory, item-definition and equipment functions, with the arguments and results checked for each. These are research contracts for plugin authors, not Lua helpers.

## Equipment call contracts (IDs 280-285)

Lua follow-up: [approved equipment requests](../../bsx/lua/README.md#equipment-requests-lua-api-3) use 280 and the UI unequip wrapper 458, with native bucket lookup 459 and a sender observer. The supplied 3460 MAIN/FRAME trace closes that equipment thread prerequisite; older-build thread equivalence is inferred. The offline ID contracts below alone never authorize arbitrary native calls.

These additions are **checked by offline disassembly** on 2976, 3392, 3424, 3446 and 3460, with unique signatures and stored values on all five. They describe native game functions; they do not add callable Lua helpers or establish a safe calling thread.

| ID | Name | Checked input and result |
|---|---|---|
| 280 | `ActorEquipment::RequestEquipItem` | Actor, result pointer, existing inventory UI item view, tag. Reads row at view `+8` and inventory index at `+0xCA`; `0xFFFF` requests slot selection. Returns the result pointer. |
| 281 | `EquipmentSlots::GetDefinition` | Actor-selected definition group and signed 16-bit tag. Returns a borrowed `0x70`-byte definition or a shared default, not null on an invalid tag. |
| 282 | `CommonEquipSlotActorComponent::FindSlotByNameIndex` | Equipment component, pointer to a 32-bit name key, zero-based occurrence. Returns a tag or `0xFFFF`; can substitute a fallback tag. |
| 283 | `StatusComponent::GetValueByKey` | Stat container, signed 64-bit output pointer, status row, time. Reads the mapped static value or evaluates a regenerating entry; returns the output pointer. |
| 284 | `EquipmentSlotRecord::Stride` | Equipped-record stride `0xD0`; a constant rather than a member offset. |
| 285 | `EquipmentSlotRecord::SlotTag` | Unsigned 16-bit tag at equipped-record `+0xC8`. |

For a future "equip item into slot" helper, first resolve a current inventory instance into its bucket and index, then use `ClientEquipment::Equip` (34) with the equipment component, result pointer, bucket, index and tag. The fifth argument is at entry `RSP+0x28`. The inventory UI reaches this request through ID 280; its item-view pointer is neither a row number nor a bare inventory record. Do not fabricate an owned item view. A row alone can identify several instances with different properties.

`ClientEquipment::Unequip` (35) takes component, result pointer and tag; a default/fallback path can request replacement equipment. `ClientEquipment::Swap` (101) takes component, result pointer and two occupied tags. Its checked contract is a slot exchange; treating it as the combat drawn/active-weapon switch is **unproven**. All three request paths return a result pointer. Acceptance does not establish that the item, appearance or stats have finished changing.

`InsertSlot` (187) and `RemoveSlot` (188) are later storage mutation sites used by the BSX completion observers. They also serve restoration and other actors. They are not substitutes for the inventory request: record copying owns nested data, removal compacts the array, and appearance work runs through additional paths. `Appearance::BuildPartDescriptor` (218) and `Appearance::UnlinkByWrapper` (220) describe visual resources, not inventory ownership. Use their exact catalog names and full contracts before hooking.

Slot definitions and stored equipment are different tables. The definition group holds a pointer at `+0x18`, count at `+0x20`, and `0x70`-byte records with tag `+0x12`, name key `+0x30` and fallback tag `+0x64`. Equipment storage (ID 192) holds a pointer at `+8`, count at `+0x10` and capacity at `+0x14`; its `0xD0`-byte records have item row `+8`, signed 64-bit amount `+0x10` and tag `+0xC8`. Obtain layout values through IDs where available, guard reads and copy scalars before any mutation. The remaining item fields include owned data; their gameplay meanings are not established here. Numeric tags depend on the actor's definition group: no complete head/body/main-hand enum is proven.

The current BSX completion-layout allowlist still stops at 3446. These equipment checks do not enable applied events on 3460 or validate the separate loading, UI, input and camera gates needed to extend that allowlist.

For effective stats, ID 283 consumes a **status row**, not the physical HP/stamina array index. Static values come from cached, clamped `0x20`-byte entries; regenerating values use the existing time-aware reader. **Unresolved:** attack/defense row keys, display scaling and the complete gear-bonus update path. Do not expose named attack/defense helpers or sum item bonuses based only on this mapping. Require every ID used, keep borrowed objects within a valid game context, and validate request/completion timing in game before enabling mutations.

## Current weapon selection (IDs 3047-3048)

The equipment component keeps the character's current weapon or tool selection as a pair of `u32` members: a slot-name key at `CommonEquipSlotActorComponent::ActiveSlotNameKey` (3047) and a zero-based occurrence at `CommonEquipSlotActorComponent::ActiveSlotOccurrence` (3048). Both are `0xB0` and `0xB8` on 1.0.0.3479, 3527 and 3576, checked by offline disassembly only.

1. Game code tests the key for zero and, when it is set, calls `FindSlotByNameIndex` (282) with RDX = component + 3047 and R8D = [component + 3048], which returns the slot tag of the selected item. The signature of both IDs is one of those callers.
2. On 1.0.0.2976 the same pair is at `+0xA0` and `+0xA8`: the members moved by `0x10` together with the storage pointer (192). Crimson Live Edit reads the 2976 pair as the active, drawn selection, with key `0x4425304D` main weapon, `0x7AA1C455` secondary weapon, `0x54BF2C70` tool and `0x0BB2BA9B` ranged or special. The keys are data, not code constants.
3. A change in the pair is the player's own weapon switch. `ClientEquipment::Swap` (101), and so BSX WEAPON_SWAP, is a paired-slot exchange and saw no hand switch on 3576.
4. Not established in game: that zero always means sheathed, when during a switch animation the pair changes, and whether other actors (companions, mounts) use it the same way. The Lua example [weapon_watch](../../bsx/lua/examples/weapon_watch) logs the pair for that check.

## Item mapping contracts (IDs 260-275)

**Checked offline on 2976, 3392, 3424, 3446 and 3460:** the following IDs have unique instruction witnesses and stored values on all five builds. They expose native building blocks and guarded-read layouts. They do not establish a safe standalone scripted inventory transaction. No BSX or Lua mutation call is added.

| ID | Name | Contract |
|---|---|---|
| 260 | `Inventory::ApplyPlannedItem` | Four arguments: holder, result pointer, planned item pointer, signed 16-bit slot. Returns the result pointer. Ordinary entry, protected bucket writer. |
| 261 | `Inventory::RemoveAtSlot` | Five arguments: holder, result pointer, 16-bit storage, signed 16-bit slot, signed 64-bit amount. Last argument is at entry `RSP+0x28`. Require a positive amount no greater than the current stack. |
| 263 | `Inventory::FreePlannedItems` | Destroys a native heap vector of 0xE0-byte placements, frees its buffer, zeros pointer/count/capacity. No inline-buffer support. |
| 264 | `InventoryItem::Row` | 16-bit row ordinal, +8; `0xFFFF` is empty. |
| 265 | `InventoryItem::Amount` | Signed 64-bit quantity, +0x10. |
| 266 | `InventoryItem::Durability` | 16-bit current durability, +0x40. |
| 267 | `ItemInfo::MaxStackCount` | 64-bit serialized stack limit; native effective limits also depend on policy. |
| 268 | `ItemInfo::MaxDurability` | 16-bit `_maxEndurance`; `0xFFFF` disables base-item wear. |
| 269 | `ItemInfo::CategoryRow` | 16-bit resolved category reference, not a display string or stable enum. |
| 270 | `ItemInfo::DisplayName` | Embedded localization wrapper, not a `char*`. |
| 271 | `ItemInfo::PriceList` | Embedded vector of 0x18-byte price records; not a final vendor quote. |
| 272 | `ItemInfo::ItemType` | Byte `_itemType`; complete enum meanings remain unverified. |
| 273 | `InventoryPlacement::Stride` | Constant element size, 0xE0. |
| 274 | `InventoryPlacement::Slot` | 16-bit slot at +0xD8. |
| 275 | `InventoryItem::EnchantLevel` | 16-bit field at +0x0A, initialized from `_dropEnchantLevel`; UI scale/range and upgrade side effects still need checking. |

The destructor is already available as `UsableItem::Destroy` (122), with its clarified owned-item contract. No alias is added; 262 remains unassigned.

Read each full [catalog description](../reference/ids.md) before use. Require every function and offset a feature uses. Offsets are obtained with `cdal::value`, not `cdal::address`. For later tables, see [key conversion, row lookup and reloads](INVENTORY_DYE.md#keys-remounts-and-load-timing).

1. **Resolve the right identity.** `ItemInfo::GetByRow` (95) takes a pointer to a **16-bit row ordinal**. The definition's 32-bit `_key`, internal `_stringKey` such as `Money_Copper`, localized display name and inventory instance ID are different values. Do not assume a numeric external key is the same as its row ordinal. Compare lookup results with `[ItemInfoManager::sEmptyRow]` (94). A lookup may load a missing cached row; it is not proven safe on an arbitrary worker thread.
2. **Read definitions with the build's layout.** `ItemInfoManager::sInstance` (92), dereferenced once, has a row bound at +8 and cached row-pointer array at +0x58. The internal string handle is at row+8 on 2976 and row+0 on 3392/3424/3446/3460; `_key` moves in the opposite direction. The string handle points to backing storage whose first pointer addresses the narrow text. An inferred name-resolution helper can compare bounded copies from already loaded rows and return the matching ordinal; it must reject missing/ambiguous names and invalidate its cache when definitions change. Neither a complete native name-search contract nor off-thread loading is established. There is no demonstrated item-weight field.
3. **Construct, plan, then apply under native ownership.** Existing `TrItemValue::Construct` (145) takes writable uninitialized 0xC8-byte storage, a row-index pointer and an int64 amount; returns the item pointer. It initializes owned members, enchantment and durability, and sets instance ID to -1. It does not allocate a valid unique ID. The inspected mods arrange a native unique ID and coordinate client/server copies; reproducing that lifecycle needs a live check.
4. **Keep all nine planner arguments.** `InsertIntoHolder` (146) takes bucket, int32 result pointer, actor, input item vector, signed 16-bit extra-slot allowance, output placement vector, and three byte flags. At entry the five stack arguments occupy `RSP+0x28/+0x30/+0x38/+0x40/+0x48`. The flags respectively include equipment in an ownership-limit check, cap output at 40 placements, and select an expanded-capacity path. These are descriptive names inferred from checked branches, not official policy names. It clones item state and emits tentative placements. Failure can leave partial output; observing it is not proof of committed insertion.
5. **Use the correct application and cleanup.** Apply a successful plan through 260 with the placement's slot. Destroy the temporary constructed input through existing 122 and a native heap output vector through 263, in the owning allocator scope even on failure. Do not shallow-copy records, free with the mod's allocator, or pass stack/inline buffers to 263. This sequence is an inferred helper design; thread ownership, mirror synchronization, rollback, unique-ID allocation and save/reload behavior still require validation.
6. **Remove by stable slot, not a raw count write.** 261 selects storage/slot, subtracts through native helpers, clears empty records and adjusts occupancy. It does not provide atomic removal across several stacks. Revalidate the instance ID and quantity while holding the game's required ownership; never pass zero, negative or excessive amounts. The required synchronization and full transaction boundary are not established offline.

**Two legacy names need care.** ID 147 `Inventory::CommitTransaction` is called by `pa::TrocTrExtractEnchantedInventoryItemReq` on all five builds. It takes holder, result pointer, 16-bit selector, signed slot and a fifth 16-bit selector; the fifth selector's complete meaning is unresolved. It is not a four-argument placement application. ID 161 `Inventory::FreePlacements` walks **0xD8** records and recognizes inline storage at vector+0x10; it cannot free 146's **0xE0** records. Their existing identities, signatures and values remain available for compatibility, with corrected descriptions. Historical mod scan matches alone do not prove an ABI or these earlier role labels.

`Inventory::GetHolder` (45) and `GetItemCount` (168) take an actor, whereas `GetItem` (46) takes a holder, storage selector and signed slot. Native count groups definitions and selects storage. The Lua exact-row count keeps its distinct physical-stack semantics. Its current twelve-ID contract includes `InventoryItem::Row` and `InventoryItem::Amount`; add those to existing API-3 count manifests. See [read snapshots](../../bsx/lua/GAME_READS.md#lua-api-3-read-snapshots) for the separate cached-definition helpers.
