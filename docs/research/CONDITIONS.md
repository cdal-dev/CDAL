# Condition functions (IDs 3167-3285)

The game's scripts, sequencer stages and interactions test the world through about 500 condition classes, `pa::ConditionData_*`. About 420 of them carry a UTF-16 description in Korean that names the test the way the game's editor shows it, for example `[전투중인지 체크] CheckBattle()` ("checks whether in battle"). No mod used them; they were found from the game's code alone with `python -m cdal_tools discover` ([ID_FINDING.md](../agents/ID_FINDING.md)).

## The family

- Every condition class derives from `pa::ConditionData` (21 vtable slots, itself a `pa::ContentsLogicFunctionBase`). A class that tests something adds **Evaluate** as vtable slot 21 (+0xA8). On 1.0.0.3663, 453 classes have it.
- `Evaluate(condition, context)`: RCX is the condition, RDX the evaluation context. The actor being tested is the pointer at context+0x828 (several classes check the context's kind byte at +8 first and use the pointer at +0x830 as well). It returns AL **0 when the condition holds**, 1 when it doesn't, and 2 when it can't tell (no actor, or not the kind of context the class needs). ID 1012 `ConditionData_Weather::Evaluate` has the same contract.
- Most Evaluates take the actor's read-lock scope (ID 319), call the game's own test and release the scope. That test is what a mod usually wants: `discover` lists it as the condition's **own calls**, the functions no more than one other condition calls (203 of the 453).
- 67 Evaluates start with a jump into the protector's code; read those in a `.cddump`.
- The getter in slot 20 (+0xA0) usually returns the description text.

To list every condition on a build with its Evaluate and own calls:

```
python -m cdal_tools discover <CrimsonDesert.exe> -o discover.md --json discover.json
```

The `conditions` array in the JSON has the name, arguments, Korean description and available class evidence. [Reading a discovery result](../agents/ID_FINDING.md#finding-new-ids-no-mod-uses-yet) explains how to distinguish a getter, an Evaluate ID and an unconfirmed candidate.

## IDs

All use RTTI signatures (the class name and slot), checked by disassembly on 1.0.0.3576 and 1.0.0.3663. For 3171-3219, two independent research runs per condition agreed on the address and contract. Where they disagreed about a helper, the original description recorded its address. Some of those helpers have since received IDs. 3226-3243 are a fourth batch the same way (items, inventory, equipment, knowledge, experience, mercenaries, stealing, selling, royal supply, hacking), 3244-3264 a fifth (weapon drawn, town, party, marriage, gimmicks, reserve slots, fish, gifts, vehicles, time wrap, arrows, meditation, hired mercenaries), and 3265-3285 a sixth (playable state, sun direction, friendliness, magnets, bag docking, acquired items, faction nodes, operations, management facilities, festivals, battle orders, attack impulse, exclusive stages, aiming, attached gimmicks). 3220-3225 are game tests both runs found but read differently or only by the condition's name; an Opus second look read them in full and settled their contracts (3220's error numbers come from the game's own registered names, such as `eErrNoCantLootingItem`). None is checked in game yet, and none has a `prototype`. All of them are marked **Found by: CDAL** in [ids.md](../reference/ids.md): no mod's patterns, source, hooks or names led to any of them.

| ID | Name | What it is |
|---|---|---|
| 3167 | `ConditionData_CheckBattle::Evaluate` | `CheckBattle()`: 0 when the actor is in battle |
| 3168 | `Actor::IsInBattle` | The in-battle test 3167 calls: RCX the actor, AL nonzero in battle |
| 3169 | `ConditionData_IsInSafeZone::Evaluate` | `IsInSafeZone()`: 0 when the actor is in a safe-zone region |
| 3170 | `Actor::IsInSafeZone` | The safe-zone test 3169 calls: RCX the actor, AL 1 in a safe zone |
| 3171 | `ConditionData_CheckAggroToPlayer::Evaluate` | `CheckAggroToPlayer()`: 0 when the actor has aggro toward the player |
| 3172 | `Actor::HasAggroToTarget` | The aggro test 3171 calls: RCX the actor, RDX the target object, AL 1 when found |
| 3173 | `ConditionData_IsLootable::Evaluate` | `isLootable()`: needs context kind 5; 0 when the game's loot test writes 0 |
| 3174 | `ConditionData_WantedLevel::Evaluate` | `WantedLevel() <op> n`: level byte +0x18, operator byte +0x19 |
| 3175 | `Actor::GetWantedLevel` | The wanted-level lookup 3174 calls: AL 0 to 5; 18 callers |
| 3176 | `Actor::GetWantedCrimeType` | The crime-type test ID 1033 (WantedCrime's Evaluate) calls: AL 0 to 6, 7 for none |
| 3177 | `ConditionData_CheckSeriousCrime::Evaluate` | `CheckSeriousCrime()`: 0 when the value from 3178 reaches the game's threshold |
| 3178 | `Actor::GetSeriousCrimeValue` | The serious-crime value 3177 calls: RAX a signed 64-bit value |
| 3179 | `ConditionData_GetMaxWantedLevel::Evaluate` | `CheckWantedLevel()`: the highest wanted level of all regions, compared like 3174 |
| 3180 | `ConditionData_GetInventoryWeightLevel::Evaluate` | `GetInventoryWeightLevel() <op> n`: compares 3181's level |
| 3181 | `Inventory::GetWeightLevel` | The weight level 3180 calls: RCX the holder from ID 45, AL 0 to 3 |
| 3182 | `ConditionData_CheckInventorySlotFreeCount::Evaluate` | `CheckInventorySlotFreeCount(...) <op> n`: free slots of one bucket, all inline |
| 3183 | `ConditionData_CheckEquipType::Evaluate` | `CheckEquipType(slot, type0, type1)`: calls ID 1039 |
| 3184 | `ConditionData_IsInRegion::Evaluate` | `IsInRegion(keys)`: 0 at the first key 3185 finds |
| 3185 | `Actor::IsInRegion` | RCX the actor, DX a region key: AL 1 when in that region |
| 3186 | `ConditionData_IsInRegionType::Evaluate` | `IsInRegionType(type)`: 0 when 3187 finds the type |
| 3187 | `Actor::IsInRegionType` | RCX the actor, DL a region type: AL 1 when in a region of that type |
| 3188 | `ConditionData_IsInRegionTag::Evaluate` | `IsInRegionTag(tag)`: translates the tag key, then calls 3189 |
| 3189 | `Actor::IsInRegionTag` | RCX the actor, DX a tag id: AL 1 when a current region has the tag |
| 3190 | `ConditionData_GetFriendly::Evaluate` | `getFriendly(key or <Me>) <op> n`: NPC friendliness, a signed 64-bit compare |
| 3191 | `ConditionData_CheckWaterVoxel::Evaluate` | `CheckWaterVoxel()`: 0 when the voxel at the actor's position has water |
| 3192 | `ConditionData_CheckBossBattle::Evaluate` | `CheckBossBattle()`: 0 when in battle with an opponent whose CharacterInfo+0x26 is 1 |
| 3193 | `ConditionData_CheckFocusActorMountedVehicleType::Evaluate` | `CheckFocusActorMountedVheicle(type)`: 0 when the mount's vehicle type matches |
| 3194 | `ConditionData_HasUnknownKnowledge::Evaluate` | `HasUnknownKnowledge()`: 0 when 3195 finds unknown knowledge |
| 3195 | `Actor::HasUnknownKnowledge` | RCX a player actor, RDX the subject: AL 1 when a listed knowledge is unknown |
| 3196 | `ConditionData_CheckCCTime::Evaluate` | `CheckCCTime()`: 0 when the actor is crowd-controlled or being thrown |
| 3197 | `ConditionData_CheckInStealthStage::Evaluate` | `CheckInStealthStage()`: inline test; never returns 2 |
| 3198 | `ConditionData_IsInGrassField::Evaluate` | `IsInGrassField()`: 0 when the actor stands in grass |
| 3199 | `ConditionData_CheckRide::Evaluate` | `CheckRide(TargetName)`: 0 when the actor rides the named target |
| 3200 | `ConditionData_CheckRidingVehicleKey::Evaluate` | `CheckVehicleKey(type)`: the ridden vehicle's key; calls ID 732 |
| 3201 | `ConditionData_CheckDistanceHorizontalToTarget::Evaluate` | `CheckDistanceHorizontalToTarget() <op> d`: compares 3202's float |
| 3202 | `Actor::GetHorizontalGap` | RCX and RDX two actors: XMM0 the horizontal distance minus each actor's extent, at least 0 |
| 3203 | `ConditionData_IsVisibleToTarget::Evaluate` | `IsVisibleToTarget()`: its test is protected code |
| 3204 | `ConditionData_CheckFactionWantedLevel::Evaluate` | `CheckFactionWantedLevel() <op> n`: calls 3205 |
| 3205 | `WantedContainer::GetLevelById` | RCX the wanted container, EDX an id: AL level 0 to 5; 3175 calls it too |
| 3206 | `ConditionData_CheckWantedNPC::Evaluate` | `CheckWantedNPC()`: whether the NPC has a bounty |
| 3207 | `ConditionData_CheckMoneyForBuyingStock::Evaluate` | `CheckMoneyForBuyItem()` gets the price from 3528 or 3529 and compares it with the available amount at 3759 |
| 3208 | `ConditionData_CheckFriendlyLevel::Evaluate` | `CheckFriendlyLevel(key) <op> n`: friendliness level, through 3209, 3222, 3223 |
| 3209 | `Friendly::GetLevelFromValue` | RCX a friendliness value: AL a signed level -2 to 2; 13 callers |
| 3210 | `ConditionData_CheckAffinityLevel::Evaluate` | `CheckAffinityLevel(key) <op> n`: affinity level, inline mapping |
| 3211 | `ConditionData_IsTargetFriendlyWithOperator::Evaluate` | `IsTargetFriendlyWithOperator()`: calls 3212 |
| 3212 | `CharacterRelation::IsFriend` | RCX a relation object, DX and R8W two character keys: AL 1 when friends |
| 3213 | `ConditionData_CheckFactionRelation::Evaluate` | `CheckFactionAgreement(f1, f2, type)` calls `CommonFactionManager::GetAgreementType` (3867) |
| 3214 | `ConditionData_CheckPositionOwnerFaction::Evaluate` | `CheckPositionOwnerFaction(faction)`: the faction that owns the actor's position |
| 3215 | `ConditionData_CheckFactionCategory::Evaluate` | `CheckFactionCategory(type)`: never returns 2 |
| 3216 | `ConditionData_CheckPlayerHouse::Evaluate` | `CheckPlayerHouse(trigger, house)`: calls 3217 |
| 3217 | `PlayerHouse::HasHouseEntry` | EDX a dword key, R8W a word key: AL 1 when the player owns that house entry |
| 3218 | `ConditionData_SkillTreeNodeLearnable::Evaluate` | `SkillTreeNodeLearnable(tree, node)`: whether a skill-tree node can be learned |
| 3219 | `ConditionData_IsInTargetZone::Evaluate` | `IsInTargetZone()`: inline; never returns 2 |
| 3220 | `Looting::CheckCanLoot` | The loot test 3173 calls: writes 0 or a game error number to [RDX], returns RDX |
| 3221 | `WantedContainer::GetMaxLevel` | The highest wanted level 3179 calls: AL 0 to 5 |
| 3222 | `Actor::GetFriendlyByCharacterKey` | RCX the actor, DX a character key: RAX the friendliness, 0 if none |
| 3223 | `Actor::GetFriendlyToActor` | RCX the actor, RDX another actor: RAX the friendliness; 20 callers |
| 3224 | `Actor::TestVoxelAtPosition` | The voxel test 3191 calls: AL from the voxel flags at a position (water only by the condition's name) |
| 3225 | `Actor::IsInCCState` | The crowd-control test 3196 and CheckCCType call: EDX 0 any CC state, else a CC type name hash |
| 3226 | `ConditionData_CheckKnowledge::Evaluate` | `checkKnowledge(key, level)`: its test is ID 1052 `IndexedValueTable::IsAtLeast` |
| 3227 | `ConditionData_CheckMyExperienceLevel::Evaluate` | `CheckMyExperienceLevel <op> n`: inline compare, six operators |
| 3228 | `ConditionData_CheckHaveItem::Evaluate` | `checkhaveitem(item, count)`: inline count; part of it is protected code |
| 3229 | `ConditionData_DockingGetItemCount::Evaluate` | `getItemCount(item) <op> n`: inline count; one signature per build |
| 3230 | `ConditionData_CheckHaveItemGroup::Evaluate` | `CheckHaveItemGroup(group)`: uses ID 1054 `IndexedEntries::GroupByKey` |
| 3231 | `ConditionData_IsHiredMercenary::Evaluate` | `IsHiredMercenary()`: inline, three argument forms |
| 3232 | `ConditionData_CheckDeadOrRetreat::Evaluate` | `checkDeadOrRetreat()`: inline flag test; never returns 2 |
| 3233 | `ConditionData_CheckHasImportantItem::Evaluate` | `isImportantItem()`: context kind 5; which result means "important" is not established |
| 3234 | `ConditionData_IsEquipableItem::Evaluate` | `IsEquipableItem()`: context kind 5, the item at context+0x830; its tests are protected code |
| 3235 | `ConditionData_CheckAmmoItemKey::Evaluate` | `CheckAmmoItemKey(item)`: the item in the ammo slot; never returns 2 |
| 3236 | `ConditionData_CheckEquipItemGroup::Evaluate` | `checkequipitemgroup(slot, group)`: inline; never reads the slot argument |
| 3237 | `ConditionData_CheckInteractionTargetUsableItem::Evaluate` | `CheckInteractionTargetUsableItem()`: context kind 5, inline |
| 3238 | `ConditionData_CheckExistStealItem::Evaluate` | `CheckExistStealItem()`: its test is protected code; never returns 2 |
| 3239 | `ConditionData_IsExistStoreItemToSell::Evaluate` | `IsExistStoreItemToSell()`: no lock; one signature per build |
| 3240 | `ConditionData_CheckCanSupplyToRoyal::Evaluate` | `CheckCanSupplyToRoyal(InventoryType)`: context kind 1; calls 3241 |
| 3241 | `RoyalSupply::CheckCanSupply` | The royal supply test 3240 calls: writes 0 or a game error number to [RDX], returns RDX |
| 3242 | `ConditionData_IsHackable::Evaluate` | `IsHackable()`: no lock, no null check; its list test is protected code |
| 3243 | `ConditionData_CheckReserveItemSlotOut::Evaluate` | `CheckReserveItemSlotOut()`: its slot lookup is protected code |
| 3244 | `ConditionData_WeaponOut::Evaluate` | `WeaponOut()`: calls 3245 inside the actor's read-lock scope |
| 3245 | `CommonEquipSlotActorComponent::IsWeaponOut` | The weapon-drawn test 3244 calls: RCX = [[actor+0x68]+0x38], AL 1 or 0 |
| 3246 | `ConditionData_IsInTown::Evaluate` | `IsInTown()`: calls 3247, then an inline flag; never returns 2 |
| 3247 | `Actor::IsInTown` | The town test 3246 calls: RCX the actor, AL 1 or 0; takes the read-lock scope itself |
| 3248 | `ConditionData_IsInParty::Evaluate` | `IsInParty()` calls `Actor::AcquirePartyScope` (3636) and never returns 2 |
| 3249 | `ConditionData_CheckMaritalState::Evaluate` | `CheckMaritalState(CharacterKey, MaritalState)`: inline table lookups |
| 3250 | `ConditionData_IsMarriageable::Evaluate` | `IsMarriageable()`: calls 3251 |
| 3251 | `Character::IsMarriageable` | The marriage test 3250 calls: RCX = [[actor+0x68]+0x20], AL 1 or 0; two callers |
| 3252 | `ConditionData_HasLivingTogether::Evaluate` | On 3663 the lookup address matches code ID 5215. Its calling contract remains unverified. |
| 3253 | `ConditionData_CheckGimmickTargetHackable::Evaluate` | `CheckGimmickTargetHackable(GimmickTargetType)`: inline; uses ID 823 |
| 3254 | `ConditionData_CheckTargetGimmickUnlockable::Evaluate` | `CheckTargetGimmickUnlockable()`: context kind 5 or 2; inline |
| 3255 | `ConditionData_ReserveSlotItemCount::Evaluate` | `ReserveSlotItemCount(slot) <op> n`: its slot lookup is protected code |
| 3256 | `ConditionData_GetInventoryFishCount::Evaluate` | `GetInventoryFishCount() <op> n`: calls 3257 |
| 3257 | `Inventory::GetFishCount` | The fish count 3256 calls: RCX the holder from ID 45, RAX the total of items whose ItemInfo+0x37 is 0x10 |
| 3258 | `ConditionData_ExistGiftableItemToTarget::Evaluate` | Shares a gift-item collector with 3693. Code ID 5965 marks an instruction inside it. |
| 3259 | `ConditionData_IsVehicleAllowedInEnteredRegion::Evaluate` | `IsVehicleAllowedInEnteredRegion(key)`: returns ID 1084's result; never returns 2 |
| 3260 | `ConditionData_CheckVehicleAllowableHeight::Evaluate` | `CheckVehicleAllowableHeight()`: inline height compare |
| 3261 | `ConditionData_CheckCanTimeWrap::Evaluate` | `CheckCanTimeWrap()`: calls ID 580 |
| 3262 | `ConditionData_CheckLoadedArrow::Evaluate` | `CheckLoadedArrow()`: uses IDs 118 and 124; never returns 2 |
| 3263 | `ConditionData_CheckUnknownMeditationKnowledge::Evaluate` | `CheckUnknownMeditationKnowledge()`: an extra check on 3576 only |
| 3264 | `ConditionData_GetMercenaryHiredCount::Evaluate` | `GetMercenaryHiredCount(CharacterKey) <op> n`: inline count |
| 3265 | `ConditionData_CheckNotPlayableState::Evaluate` | `CheckNotPlayableState()`: inline flag byte; never returns 2 |
| 3266 | `ConditionData_CheckLookAtSunDirection::Evaluate` | `CheckLookAtSunDirection()`: its test is a virtual call that takes the angle between the camera's forward direction and `SceneConstants::SunDirection` (6685), or the moon's (6686) when the moon is the main light |
| 3267 | `ConditionData_IsEnableFriendly::Evaluate` | `IsEnableFriendly()`: inline, a CharacterInfo byte |
| 3268 | `ConditionData_IsMagnetEnabled::Evaluate` | `IsMagnetEnabled()`: inline flag bits; never returns 2 |
| 3269 | `ConditionData_HasBagDocking::Evaluate` | `HasBagDocking()`: inline list scan; never returns 2 |
| 3270 | `ConditionData_IsAcquiredItem::Evaluate` | `IsAcquiredItem()`: the item at context+0x830; its lookup has 49 callers |
| 3271 | `ConditionData_GetCurrentFactionNodeState::Evaluate` | `GetCurrentFactionNodeState() <op> n`: inline |
| 3272 | `ConditionData_GetCurrentOperationProgress::Evaluate` | `GetCurrentOperationProgress(op) <op> n`: inline |
| 3273 | `ConditionData_GetManagementTier::Evaluate` | `GetManagementTier() <op> n`: its first lookup is protected code |
| 3274 | `ConditionData_IsEnteredManagementOpened::Evaluate` | `IsEnteredManagementOpened()`: calls 3275; one signature per build |
| 3275 | `Management::IsFacilityOpened` | The facility test 3274 calls: RCX a holder, DX an index, R8W a key; AL the record byte at +0xB0 |
| 3276 | `ConditionData_IsFestivalGuest::Evaluate` | `IsFestivalGuest()`: inline; one signature per build |
| 3277 | `ConditionData_CheckDockingWeaponOut::Evaluate` | `CheckDockingWeaponOut()`: the docking parent's weapon state |
| 3278 | `ConditionData_CheckBattleOrderType::Evaluate` | `CheckBattleOrderType(type)`: inline byte compare |
| 3279 | `ConditionData_CheckBreakableAttackImpulseLevel::Evaluate` | `CheckBreakableAttackImpulseLevel(level)`: calls 3280 |
| 3280 | `AttackImpulse::IsLevelBreakable` | The level test 3279 calls: RCX a record, DL the level, AL out |
| 3281 | `ConditionData_BlockByExclusiveStage::Evaluate` | `BlockByExclusiveStage()`: context kind 5; calls 3282; no lock |
| 3282 | `ExclusiveStage::IsInteractionBlocked` | The test 3281 and `AICondition_BlockByExclusiveStage` call: RDX the actor, AL 1 or 0 |
| 3283 | `ConditionData_IsAimingHitLimitAttackRegion::Evaluate` | `IsAimingHitLimitAttackRegion()`: its test is a virtual call on the actor |
| 3284 | `ConditionData_CheckAttachedGimmickCount::Evaluate` | `CheckAttachedGimmickCount() <op> n`: inline count |
| 3285 | `ConditionData_CheckGimmickItemKey::Evaluate` | `CheckGimmickItemKey(item)`: inline key compare |

3168 replaces nothing: the old `CombatState::bInCombat` (ID 4) was retired, and this is the game's own test, not a field. Whether the game tests (3168, 3170, 3172, 3175, 3176, 3178, 3181, 3185, 3187, 3189, 3195, 3202, 3205, 3209, 3212, 3217, 3220-3225, 3241, 3245, 3247, 3251, 3257, 3275, 3280, 3282) may be called without the actor's read-lock scope, and from which thread, is not established; hook them, or call them only where the game does.

Two things differ from the usual contract. Some Evaluates (3184, 3186, 3196, 3197, 3215, 3219) never return 2 and don't check for a null actor. 3173, 3233, 3234 and 3237 need a context of kind 5 instead of 1. 3232, 3235, 3238, 3239, 3246, 3248, 3259, 3262, 3265, 3268 and 3269 never return 2 either; 3281 needs a context of kind 5; 3259 returns ID 1084's result as it is, so which value means "allowed" is not established. For a few tests the call sits at another offset in the two builds (3175, 3176, 3205, 3221, 3241), or the Evaluate's own start differs (3229, 3239, 3252, 3263, 3274, 3276), so the ID has one signature per build, each pinned with `expect` so it fails on the other; 3189 is reached through `pa::AICondition_IsInRegionTag`, the other class that calls it.

More condition Evaluates, and the `pa::AICondition_*` versions the AI uses (slot 1), are among IDs 3451-4056, listed with the game functions behind them in [GAME_RULES.md](GAME_RULES.md).

## Adding more

Check the [condition catalog](../reference/ids.md#condition_logic) for `ConditionData_<Name>::Evaluate` before following a `discover` lead. Later batches covered `CheckQuestDialogCategory` (3770), `CheckGimmickLinkSignalOn` (4008), `CheckAIReadyToNextTimeline` (4756), `CheckForceFieldTargetType` (4786), `CheckMiseensceneScheduleIndex` (4802), `IsManagementNeedsTarget` (4857) and `IsManagementNeedsAttached` (4859). `CheckSkillLevel` (4727) checks only for a component. It returns 0 when present and 2 when absent, without comparing skill levels.

Both runs found the gift-item collector called by 3258 and 3693, but only one established what it does. Its contract needs independent confirmation before it gets a function ID.

Other leads involve protected or widely shared code. These include the target lookup in 3199, visibility test in 3203, item-amount helper in 3207, affinity lookups in 3210, item tests in 3234, 3235 and 3238, reserve-slot lookups in 3243 and 3255, meditation collector in 3263, item lookup in 3270 and management lookup in 3273. The tests in 3266 and 3283 use virtual calls with no fixed target.

Read both the Evaluate and its own calls with `disasm`. Follow [ID_FINDING.md](../agents/ID_FINDING.md#from-a-candidate-to-an-id) to check each candidate. Prefer RTTI slot 21 (`ptr 0xA8`) where available.

### Candidates on builds without condition RTTI

For 480 existing IDs, a separate check on 1.0.0.3999 and 1.0.0.4014 follows the unique table pointer to the UTF-16 description getter in slot 20 and verifies the target entry bytes. It reaches 313 Evaluate methods in slot 21 and 166 Parse methods in slot 14. ID 1922 is an exception. Its recorded Evaluate entry is in slot 1. Verify the individual contract before using a neighboring slot.

On 1.0.0.3999 and 1.0.0.4014, the description getter and adjacent table check identified 274 candidate entries per build. 269 already had an ID at that entry. The other five got theirs on 2026-12-23, after a check on 1.0.0.4090 too. Each signature follows the UTF-16 description to its getter in slot 20 and takes slot 21 next to it. The calling thread, object lifetimes and in-game behavior remain unverified.

| ID | Description name | 3999 RVA | 4014 RVA | 4090 RVA | Evidence in the function |
|---|---|---|---|---|---|
| 7048 | `CanPackTradeItem` | `0x25FFEB0` | `0x25FFF80` | `0x2602730` | Reads the actor at context +0x828. A missing actor or invalid initial scope gives AL 2. Checks item records and a flag before returning 0 or 1. The flag's meaning is unresolved. |
| 7049 | `CheckSameFormationGroup` | `0x25FFD50` | `0x25FFE20` | `0x26025D0` | Requires context kind 5 and two valid actors. Under the second actor's read lock, checks the first actor's key (+0x60) for membership and inverts the Boolean result. |
| 7046 | `CheckTargetToPushInventory_SummonedVehicle` | `0x25AEC10` | `0x25AECE0` | `0x25B1490` | Requires kind 5, reads the actor pair at +0x828 and +0x830 and a condition word at +0x18. Tests eligibility and returns 0 for a zero helper result. |
| 7045 | `IsFrontVisible` | `0x25A34D0` | `0x25A35A0` | `0x25A5D50` | Uses kind 5 and both actors' transforms. Reads a direction byte at condition +0x18 and a view angle in degrees at +0x1C. |
| 7047 | `IsInCollisionWorldFilterLayer` | `0x2600250` | `0x2600320` | `0x2602AD0` | Requires a valid actor at context +0x828. The mask at condition +0x18 has one bit for each collision world (Root, Channel_1 to Channel_7), not for a physics layer. Returns AL 0 on a match. |

`CheckLevelLoadingComplete` ends at slot 20 on both builds. Its next pointer belongs to the following class's deleting destructor ([PF-129](../pitfalls/README.md#pf-129-a-condition-description-can-end-a-table)).
