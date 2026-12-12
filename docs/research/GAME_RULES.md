# Game rules and state tests (IDs 3451-4056)

606 IDs found from the game's code alone, without any mod: the game's strings (Korean and English, in every encoding), RTTI, vtables, call graph and disassembly. They cover crime and bounty, companions, mounts, inventory, autosave and save files, stores and prices, time and weather, drops, levels, knowledge and stats, housing gimmick events, quests and dialogue, factions, crafting, fishing and hunting, equipment, travel and respawn, enemy AI, the world map, movement, combat, the camera, NPC schedules, world events, puzzles, minigames, buffs, appearance, regions and collections. Most are tests the game's scripts use, the `pa::ConditionData_*` Evaluates ([the condition map](CONDITIONS.md) describes that family); the others are the game's own functions, settings, struct offsets and hook sites behind them. Each ID's contract (what every register holds, what it returns, what is not established) is in its description in [ids.md](../reference/ids.md).

## How they were found

Report-only research workers searched twelve areas, each area twice and independently, following [ID_FINDING.md](../agents/ID_FINDING.md). An address became an ID only when two independent runs reported it with the same contract and its signature resolved once to the same value on 1.0.0.3576 and 1.0.0.3663; a Claude session re-ran every signature on both builds and read the two contracts against each other. Three IDs (3556, 3577, 3578) were found by three runs. All are marked **Found by: CDAL**. None is checked in game yet, none has a `prototype`, and none is a Lua API.

Left out for now, because the two runs disagreed: where the actor is on the stack for the expand-slot buff's change handler and for the weather-effect buff's handler (fifth or sixth argument). Addresses only one run found are not IDs; each needs a second, independent run first (the second batch below did this for many of them).

## Two families

- **Condition Evaluates** (`pa::ConditionData_*`, slot 21, +0xA8): RCX is the condition, RDX the evaluation context, the actor the pointer at context+0x828; AL 0 when the condition holds, 1 when not, 2 when it can't tell. Some of these never return 2 or don't null-check the actor; each description says so.
- **AI conditions** (`pa::AICondition_*`, slot 1, +0x8; and `pa::AIOperatorValue_InventoryWeightLevel`, 3504): RCX is the condition, RDX the AI's evaluation object, R8 a payload passed on. A byte of the condition (usually +8) selects which actor is tested. They return AL 0 when the test holds and 1 when not; a failed selection usually also gives 1, and only a few return 2.

Whether the game's own tests and getters may be called outside the scopes and locks their callers hold, and from which thread, is not established for any of them: hook them, or call them only where the game does. Struct offsets and table fields are layouts to read; that changing them is safe is not established.

## IDs

### Crime and bounty

The bounty lookup the script conditions use (3451), the wanted-boundary test with its three radius settings (30, 50 and 20 per count) and the instruction that decides inside or outside (3455-3459), and the price threshold 500 that the serious-crime and AI price tests share (3465, also read by ID 3177). 3452-3454, 3460 and 3579 are condition Evaluates; 3461-3464 are the AI's own versions.

| ID | Name | Kind |
|---|---|---|
| 3451 | `Actor::GetWantedPrice` | function |
| 3452 | `ConditionData_CheckWantedPrice::Evaluate` | function |
| 3453 | `ConditionData_WantedState::Evaluate` | function |
| 3454 | `ConditionData_IsInWantedBoundary::Evaluate` | function |
| 3455 | `Wanted::IsPositionInsideBoundary` | function |
| 3456 | `Wanted::BoundaryRadiusTypes1To3` | data |
| 3457 | `Wanted::BoundaryRadiusDefault` | data |
| 3458 | `Wanted::BoundaryRadiusPerCount` | data |
| 3459 | `Wanted::BoundaryDistanceCompare` | code |
| 3460 | `ConditionData_CheckDetectComplete::Evaluate` | function |
| 3461 | `AICondition_CheckEnoughCurrentWantedPrice::Evaluate` | function |
| 3462 | `AICondition_CheckEnoughWitnessedWantedPrice::Evaluate` | function |
| 3463 | `AICondition_CheckLastCrimeType::Evaluate` | function |
| 3464 | `AICondition_CheckWantedState::Evaluate` | function |
| 3465 | `Wanted::SeriousCrimeThreshold` | data |
| 3579 | `ConditionData_IsArresting::Evaluate` | function |

### Companions and mercenaries

The clan's main-mercenary lookups (3478, 3479) and its accompany-type read (3480), and the conditions built on them: mercenary type and group, deco mercenaries, main mercenary present, dead or summoned, accompany type, same party, owner tests and the call cooldown.

| ID | Name | Kind |
|---|---|---|
| 3466 | `ConditionData_CheckMercenaryType::Evaluate` | function |
| 3467 | `ConditionData_CheckMercenaryGroupKey::Evaluate` | function |
| 3468 | `ConditionData_IsDecoMercenary::Evaluate` | function |
| 3469 | `ConditionData_CheckHaveMainMercenary::Evaluate` | function |
| 3470 | `ConditionData_CheckAccompanyTypeFixed::Evaluate` | function |
| 3471 | `ConditionData_CheckMainMercenaryDead::Evaluate` | function |
| 3472 | `ConditionData_CheckMainMercenarySummoned::Evaluate` | function |
| 3473 | `ConditionData_CheckMainMercenarySummonedByInfo::Evaluate` | function |
| 3474 | `ConditionData_CheckAccompanyType::Evaluate` | function |
| 3475 | `ConditionData_CheckSameParty::Evaluate` | function |
| 3476 | `ConditionData_CheckOwnerMercenary::Evaluate` | function |
| 3477 | `ConditionData_CheckIsFocusActorOwnerMercenary::Evaluate` | function |
| 3478 | `MercenaryClan::FindMainByGroup` | function |
| 3479 | `MercenaryClan::FindMainByInfo` | function |
| 3480 | `MercenaryClan::GetAccompanyType` | function |
| 3584 | `ConditionData_CheckMercenaryCallCooltime::Evaluate` | function |

### Mounts and vehicles

An actor's own vehicle key (3494) and the riding tests. Most read the vehicle component at [[actor+0x68]+0x48] (active when its byte +0xEB is set) and its riding link at +0x18, whose dword +0x10 is the key of the actor being ridden and byte +0x14 the seat.

| ID | Name | Kind |
|---|---|---|
| 3481 | `ConditionData_CheckRider::Evaluate` | function |
| 3482 | `ConditionData_CheckRidingVehicleKeyList::Evaluate` | function |
| 3483 | `ConditionData_CheckRidingVehicleType::Evaluate` | function |
| 3484 | `ConditionData_CheckVehicleMercenaryKey::Evaluate` | function |
| 3485 | `ConditionData_CheckVehicleType::Evaluate` | function |
| 3486 | `ConditionData_CheckWildVehicle::Evaluate` | function |
| 3487 | `ConditionData_DockingToCurrentVehicle::Evaluate` | function |
| 3488 | `ConditionData_IsRidingVehicle::Evaluate` | function |
| 3489 | `ConditionData_IsSpawnByLinkedVehicle::Evaluate` | function |
| 3490 | `ConditionData_IsVehicleLinked::Evaluate` | function |
| 3491 | `AICondition_CheckExistRider::Evaluate` | function |
| 3492 | `AICondition_CheckIsDrivableRider::Evaluate` | function |
| 3493 | `AICondition_CheckMountedVehicleReady::Evaluate` | function |
| 3494 | `Actor::GetVehicleKey` | function |

### Inventory

Per-bucket reads of an actor's inventory: the bucket's slot count, free slots and whether it exists (3497-3499; a bucket keeps its row at +0x10, used slots at +0x12 and slot count at +0x14), the expansion change the expand-slot buff makes (3501), the weight-level thresholds 60 and 30 (3502, 3503), the gimmick-item test (3578) and the conditions that use them.

| ID | Name | Kind |
|---|---|---|
| 3495 | `ConditionData_CheckInventoryMaxSlotCount::Evaluate` | function |
| 3496 | `ConditionData_GetInventorySlotFillPercent::Evaluate` | function |
| 3497 | `Inventory::GetSlotCountForActor` | function |
| 3498 | `Inventory::GetFreeSlotCountForActor` | function |
| 3499 | `Inventory::HasBucketForActor` | function |
| 3500 | `CommonVaryMaxExpandInventorySlotBuffProcessor::CanApply` | function |
| 3501 | `Inventory::AdjustBucketExpansion` | function |
| 3502 | `Inventory::WeightLevel3Threshold` | data |
| 3503 | `Inventory::WeightLevel2Threshold` | data |
| 3504 | `AIOperatorValue_InventoryWeightLevel::Evaluate` | function |
| 3505 | `AICondition_CheckInventorySlotFreeCount::Evaluate` | function |
| 3577 | `ConditionData_CheckHaveGimmick::Evaluate` | function |
| 3578 | `Inventory::HasGimmickKey` | function |
| 3585 | `ConditionData_CheckHaveItemPrice::Evaluate` | function |

### Autosave, save files and loading

The autosave path from the timers to the slot write: queueing (3506), the timer handlers (3507, 3511, 3514), the run (3508), the slot choice among slots 0 to 2 (3510) and the write (3509), the periodic sweep and its countdown (3512, 3513), the pending-file reads and deletes (3515, 3516) and the Steam storage check (3517). FieldInfo's save-enabled byte (3522) and the field-loading-complete byte (3519, 3520) gate it. 3521 shows the next loading-screen tip.

| ID | Name | Kind |
|---|---|---|
| 3506 | `AutoSave::Queue` | function |
| 3507 | `TrocTrSaveGameDataAutoTimer::Dispatch` | function |
| 3508 | `AutoSave::Process` | function |
| 3509 | `SaveCatalogue::WriteAutoSlot` | function |
| 3510 | `SaveCatalogue::ChooseAutoSlot` | function |
| 3511 | `TrocTrGamePlaySaveDataRepeatTimer::Dispatch` | function |
| 3512 | `AutoSave::RepeatCountdown` | data |
| 3513 | `AutoSave::QueueEligibleActors` | function |
| 3514 | `TrocTrFlushPendingSaveDataOnceTimer::Dispatch` | function |
| 3515 | `SaveDataFileHandler::ReadPendingFiles` | function |
| 3516 | `SaveDataFileHandler::DeletePendingFiles` | function |
| 3517 | `SaveDataFileHandler_Steam::CheckStorage` | function |
| 3518 | `ConditionData_CheckHaveLoadingTargetStage::Evaluate` | function |
| 3519 | `ConditionData_IsEnterToFieldLoadingComplete::Evaluate` | function |
| 3520 | `ConditionData_IsEnterToFieldLoadingComplete::ReadCompleteByte` | code |
| 3521 | `LoadingScreen::AdvanceTip` | function |
| 3522 | `FieldInfo::IsSaveEnabled` | offset |

### Stores and prices

A character's price list and its price in a store's currency (3527, 3528; the two price functions ID 3207 calls are 3528 and 3529), the wanted-level surcharge (3530) and whether a store serves a customer with a bounty (3531), the StoreInfo row fields (3532-3538), and the store conditions.

| ID | Name | Kind |
|---|---|---|
| 3523 | `ConditionData_CheckExistPrice::Evaluate` | function |
| 3524 | `ConditionData_CheckStoreType::Evaluate` | function |
| 3525 | `ConditionData_CheckUsableStore::Evaluate` | function |
| 3526 | `ConditionData_IsExistSoldItemToStore::Evaluate` | function |
| 3527 | `CharacterInfo::GetPriceList` | function |
| 3528 | `CharacterInfo::FindCurrencyPrice` | function |
| 3529 | `CharacterPrice::GetWantedAdjustedPrice` | function |
| 3530 | `Price::ApplyWantedLevelSurcharge` | function |
| 3531 | `CommonStoreActorComponent::AllowsWantedPrice` | function |
| 3532 | `StoreInfo::FixedPrice` | offset |
| 3533 | `StoreInfo::ResetDay` | offset |
| 3534 | `StoreInfo::ResetHour` | offset |
| 3535 | `StoreInfo::SellableStockCount` | offset |
| 3536 | `StoreInfo::BuyableStockCount` | offset |
| 3537 | `StoreInfo::SellPercents` | offset |
| 3538 | `StoreInfo::PriceIncreasePercentList` | offset |

### Time and weather

The game-time conditions (time window, day of week, night, a gimmick's on-time), the field's gameplay weather mask (3547: bit 0 rainy, 1 snowy, 2 windy, 3 fog, 4 cloudy, 5 sunny, 6 storm), how a weather sample sets it (3546) and how an actor reads it (3545), the weather trigger areas' enter and exit (3548, 3549) and the change-weather buff (3550).

| ID | Name | Kind |
|---|---|---|
| 3539 | `ConditionData_CheckTime::Evaluate` | function |
| 3540 | `ConditionData_DayOfWeek::Evaluate` | function |
| 3541 | `ConditionData_IsNightTime::Evaluate` | function |
| 3542 | `ConditionData_CheckGimmickOnTime::Evaluate` | function |
| 3543 | `ConditionData_CheckUseGimmickOnTime::Evaluate` | function |
| 3544 | `AICondition_CheckWeather::Evaluate` | function |
| 3545 | `ActorWeather::GetStateMask` | function |
| 3546 | `FieldWeather::UpdateStateMask` | function |
| 3547 | `FieldWeather::StateMask` | offset |
| 3548 | `TriggerEventHandler_GameWeather::Enter` | function |
| 3549 | `TriggerEventHandler_GameWeather::Exit` | function |
| 3550 | `ClientChangeWeatherBuffProcessor::ApplyTransition` | function |

### Drops and gathering

The DropSetInfo row reader and its roll and rate fields (3558-3561), the gimmick event that sets an extra gathering drop rate and its store (3556, 3557), the seal-drop test (3555) and the loot conditions.

| ID | Name | Kind |
|---|---|---|
| 3551 | `ConditionData_CheckExistDropItem::Evaluate` | function |
| 3552 | `ConditionData_HasLootItem::Evaluate` | function |
| 3553 | `ConditionData_HasRewardTargetTypeItem::Evaluate` | function |
| 3554 | `ConditionData_HasSealDropableItem::Evaluate` | function |
| 3555 | `GimmickDrop::HasSealDropableItem` | function |
| 3556 | `GimmickEventHandlerData_SetAdditionalCollectDropRate::Execute` | function |
| 3557 | `GimmickEventHandlerData_SetAdditionalCollectDropRate::StoreRate` | code |
| 3558 | `DropSetInfo::ReadDefinition` | function |
| 3559 | `DropSetInfo::DropRollCount` | offset |
| 3560 | `DropSetInfo::TotalDropRate` | offset |
| 3561 | `DropSetInfo::RollDiceSkipRate` | offset |

### Levels, knowledge and stats

The level and sublevel conditions, a sublevel definition's minimum level and experience record (3567, 3568), a gimmick's growth level, the knowledge conditions, a stat's base maximum (3571), the stat entry's regeneration fields (3572-3575) and the stat-percent and docking-parent HP conditions.

| ID | Name | Kind |
|---|---|---|
| 3562 | `ConditionData_GetLevel::Evaluate` | function |
| 3563 | `ConditionData_GetCurrentSubLevel::Evaluate` | function |
| 3564 | `ConditionData_CheckGrowthLevel::Evaluate` | function |
| 3565 | `ConditionData_CheckGimmickNeedKnowledge::Evaluate` | function |
| 3566 | `ConditionData_CheckGimmickknowledgeLearned::Evaluate` | function |
| 3567 | `SubLevelDefinition::MinimumLevel` | offset |
| 3568 | `SubLevelDefinition::Experience` | offset |
| 3569 | `ConditionData_GetDataDefinedRegenerateStatPercent::Evaluate` | function |
| 3570 | `ConditionData_DockingParentHpRate::Evaluate` | function |
| 3571 | `StatusComponent::GetBaseMaximumByKey` | function |
| 3572 | `StatEntry::RegenRate` | offset |
| 3573 | `StatEntry::RegenHoldCount` | offset |
| 3574 | `StatEntry::Floor` | offset |
| 3575 | `StatEntry::RegenDelayDeadline` | offset |

### Other condition tests

Action, targeting, crowd-control, contactable-state and quest-dialogue tests.

| ID | Name | Kind |
|---|---|---|
| 3576 | `ConditionData_CheckAction::Evaluate` | function |
| 3580 | `ConditionData_CheckTargetToPlayer::Evaluate` | function |
| 3581 | `ConditionData_CheckCCType::Evaluate` | function |
| 3582 | `ConditionData_CheckContactableState::Evaluate` | function |
| 3583 | `ConditionData_IsSpeakingQuestDialog::Evaluate` | function |

## Second batch (IDs 3586-3860)

275 more IDs from the same search. For areas already above, a second run was given only the names one first run had proposed (no addresses, signatures or contracts) and had to find each one itself; an address became an ID when it reported the same address and contract. Quests, factions, crafting, fishing and hunting, and equipment were new areas, searched twice independently. The same checks apply: every signature was re-run on 1.0.0.3576 and 1.0.0.3663, and three names that already belong to other CDAL IDs were left out. Housing gimmick events (`pa::GimmickEventHandlerData_*`) are slot 4 (+0x20) of their class: RCX is the handler data, RDX the result buffer (returned in RAX), R9 the target actor and the stack argument at +0x28 the event context; a result of 0 does not prove the event did anything.


### Stamina, HP and stats (17)

| ID | Name | Kind |
|---|---|---|
| 3586 | `AICondition_CheckStat_DataDefinedRegenerate::Evaluate` | function |
| 3587 | `ConditionData_CheckBreaked::Evaluate` | function |
| 3588 | `ConditionData_DockingParentHpRate::RatioReady` | code |
| 3589 | `ConditionData_GetDataDefinedRegenerateStat::Evaluate` | function |
| 3590 | `ConditionData_GetHpPercent::Evaluate` | function |
| 3591 | `ConditionData_GetHpPercent::RatioReady` | code |
| 3592 | `CommonBlockRegenerateStatBuffProcessor::ApplyDifference` | function |
| 3593 | `CommonBlockRegenerateStatBuffProcessor::CanApply` | function |
| 3594 | `CommonVaryDataDefinedRegenerateValueBuffProcessor::ApplyDifference` | function |
| 3595 | `CommonVaryRegenerateValueBuffProcessor::ApplyDifference` | function |
| 3596 | `StatEntry::LastUpdateTime` | offset |
| 3597 | `StatusComponent::ApplyStaminaNet_RateAdd` | code |
| 3598 | `StatusComponent::HasMappedStat` | function |
| 3599 | `StatusComponent::MaterializeRegeneration` | function |
| 3600 | `StatusInfo::RegenerateType` | offset |
| 3601 | `TrocTrUpdateDataDefinedRegenerateOnceTimer::Execute` | function |
| 3602 | `TrocTrUpdateRegenerateServerStatRepeatTimer::Execute` | function |

### Inventory (14)

| ID | Name | Kind |
|---|---|---|
| 3603 | `ConditionData_CheckInventoryMaxSlotCount::CapacityCompare` | code |
| 3604 | `ConditionData_GetInventorySlotFillPercent::RatioDivide` | code |
| 3605 | `Inventory::AdjustBucketExpansionUnscoped` | function |
| 3606 | `Inventory::GetWeightLevel_AverageCompare` | code |
| 3607 | `Inventory::GetWeightLevel_AverageDivide` | code |
| 3608 | `InventoryBucket::Capacity` | offset |
| 3609 | `InventoryBucket::UsedSlotCount` | offset |
| 3610 | `InventoryInfo::IsBlocked` | offset |
| 3611 | `InventoryInfo::IsMoveableInventory` | offset |
| 3612 | `InventoryInfo::IsPushableItemOnlyOne` | offset |
| 3613 | `InventoryInfo::NeedSaveSlotCount` | offset |
| 3614 | `InventoryInfo::PushableCheckType` | offset |
| 3615 | `TrocTrVaryExpandedInventorySlotAck::Execute` | function |
| 3616 | `TrocTrVaryExpandedNoSaveInventorySlotAck::Execute` | function |

The five adjacent `InventoryInfo` fields (3610–3614) each have a separate loader diagnostic. Follow the named diagnostic and verify the one-byte read when the row changes. Two former positions now name different fields ([PF-133](../pitfalls/README.md#pf-133-two-inventory-flags-resolved-to-neighboring-fields)).

### Mounts and vehicles (13)

| ID | Name | Kind |
|---|---|---|
| 3617 | `AICondition_CheckCallVehicleSpawnVoxelType::Evaluate` | function |
| 3618 | `AICondition_CheckExistChildVehicle::Evaluate` | function |
| 3619 | `AICondition_CheckExistChildVehicleAll::Evaluate` | function |
| 3620 | `AICondition_CheckExistParentVehicle::Evaluate` | function |
| 3621 | `AICondition_CheckIsRideLimit::Evaluate` | function |
| 3622 | `AICondition_CheckReadyVehicleRoamingEndBehavior::Evaluate` | function |
| 3623 | `AICondition_CheckVehicleRiding::Evaluate` | function |
| 3624 | `ConditionData_CheckRider::SeatLimitCheck` | code |
| 3625 | `ConditionData_CheckRidingVehicleKeyList::CompareKey` | code |
| 3626 | `AIOperatorValue_CurrentSeatedRiderCount::EvaluateValue` | function |
| 3627 | `AIOperatorValue_RiderCount::EvaluateValue` | function |
| 3628 | `Actor::AcquireRiderBySeat` | function |
| 3629 | `Actor::GetRiderCount` | function |

### Companions and mercenaries (10)

| ID | Name | Kind |
|---|---|---|
| 3630 | `ConditionData_CheckAccompanyTypeFixed::FixedFlagRead` | code |
| 3631 | `ConditionData_CheckMainMercenaryBlockedAbility::Evaluate` | function |
| 3632 | `ConditionData_CheckMercenaryCallCooltime::DeadlineCompare` | code |
| 3633 | `ConditionData_CheckMercenaryOccupationState::Evaluate` | function |
| 3634 | `ConditionData_IsHyosiMercenary::Evaluate` | function |
| 3635 | `ConditionData_IsMercenaryHiredCountExceeded::Evaluate` | function |
| 3636 | `Actor::AcquirePartyScope` | function |
| 3637 | `MercenaryClan::ComputeHireLimit` | function |
| 3638 | `MercenaryClan::IsHiredCountExceeded` | function |
| 3639 | `MercenaryClan::TryGetAccompanyType_ValueRead` | code |

### Crime and bounty (12)

| ID | Name | Kind |
|---|---|---|
| 3640 | `AICondition_CheckCrimeType::Evaluate` | function |
| 3641 | `AICondition_CheckDetectReaction::Evaluate` | function |
| 3642 | `AICondition_CheckInStealthStage::Evaluate` | function |
| 3643 | `AICondition_CheckWantedArrestTarget::Evaluate` | function |
| 3644 | `AICondition_CheckWitness::Evaluate` | function |
| 3645 | `ConditionData_CheckStealthReported::Evaluate` | function |
| 3646 | `ConditionData_IsCrimeTarget::Evaluate` | function |
| 3647 | `DetectInfoManager::sInstance` | data |
| 3648 | `DetectReactionInfoManager::sInstance` | data |
| 3649 | `Wanted::CurrentState` | offset |
| 3650 | `Wanted::SelectPriceInfoRow` | function |
| 3651 | `WantedInfoManager::sInstance` | data |

### Housing and gimmick events (40)

| ID | Name | Kind |
|---|---|---|
| 3652 | `ConditionData_CheckCatcheeGimmickTag::Evaluate` | function |
| 3653 | `ConditionData_CheckCatcherGimmickTag::Evaluate` | function |
| 3654 | `ConditionData_CheckCompleteStageGimmick::Evaluate` | function |
| 3655 | `ConditionData_CheckGimmickEventSenderName::Evaluate` | function |
| 3656 | `ConditionData_CheckGimmickGroupKey::Evaluate` | function |
| 3657 | `ConditionData_CheckGimmickLookAtComplete::Evaluate` | function |
| 3658 | `ConditionData_CheckGimmickRemoteCatchType::Evaluate` | function |
| 3659 | `ConditionData_CheckGimmickRemoteCatchType::TypeCompare` | code |
| 3660 | `ConditionData_CheckPipeGimmickHaveExit::Evaluate` | function |
| 3661 | `ConditionData_HasAttachableGimmick::Evaluate` | function |
| 3662 | `ConditionData_IsFullGimmickAttachment::Evaluate` | function |
| 3663 | `ConditionData_IsFullGimmickTriggerEnteredTarget::Evaluate` | function |
| 3664 | `ConditionData_IsGimmick::Evaluate` | function |
| 3665 | `ConditionData_IsGimmickHousingMode::Evaluate` | function |
| 3666 | `ConditionData_IsGimmickHousingMode::HousingFlagRead` | code |
| 3667 | `ConditionData_IsGimmickPlacedByHousing::Evaluate` | function |
| 3668 | `ConditionData_IsGimmickSealComplete::Evaluate` | function |
| 3669 | `CatchActorComponent::AcquireCatchee` | function |
| 3670 | `ClientGimmickActorComponent::HasAttachableGimmick` | function |
| 3671 | `GimmickActor::HasPipeExit` | function |
| 3672 | `GimmickEventHandlerData_AccelerateGrowth::Execute` | function |
| 3673 | `GimmickEventHandlerData_AutoPickUpItemToTarget::Execute` | function |
| 3674 | `GimmickEventHandlerData_ChangeBreakableInfo::Execute` | function |
| 3675 | `GimmickEventHandlerData_ChangeBreakingHeight::Execute` | function |
| 3676 | `GimmickEventHandlerData_ChangeBreakingHeight::ThresholdReady` | code |
| 3677 | `GimmickEventHandlerData_ChangeLockState::Execute` | function |
| 3678 | `GimmickEventHandlerData_ChargeFertilizerAmount::Execute` | function |
| 3679 | `GimmickEventHandlerData_DeleteUnlockableItem::Execute` | function |
| 3680 | `GimmickEventHandlerData_EnableDetectMode::Execute` | function |
| 3681 | `GimmickEventHandlerData_EnableInspect::Execute` | function |
| 3682 | `GimmickEventHandlerData_EnablePushToInventoryOnBreak::Execute` | function |
| 3683 | `GimmickEventHandlerData_GetKnowledgeFromItem::Execute` | function |
| 3684 | `GimmickEventHandlerData_ManualAttach::Execute` | function |
| 3685 | `GimmickEventHandlerData_RecoverEquipItemCoolTime::Execute` | function |
| 3686 | `GimmickEventHandlerData_SavePuzzleGimmick::Execute` | function |
| 3687 | `GimmickEventHandlerData_SetGrowable::Execute` | function |
| 3688 | `GimmickEventHandlerData_SetHousingVisible::Execute` | function |
| 3689 | `GimmickEventHandlerData_SetItemEndurance::Execute` | function |
| 3690 | `GimmickEventHandlerData_SetPullOutByRemoteCatch::Execute` | function |
| 3691 | `GimmickEventHandlerData_SetTargetable::Execute` | function |

### Drops and gathering (18)

| ID | Name | Kind |
|---|---|---|
| 3692 | `ConditionData_CheckDropSetDropable::Evaluate` | function |
| 3693 | `ConditionData_CheckFriendlyItemReward::Evaluate` | function |
| 3694 | `ConditionData_CheckTargetDropListToPushInventory::Evaluate` | function |
| 3695 | `ConditionData_CheckThreatReward::Evaluate` | function |
| 3696 | `ConditionData_GetLevelGimmickLeftDropRollCount::Evaluate` | function |
| 3697 | `CommonGimmickActorComponent::AdditionalCollectDropRate` | offset |
| 3698 | `CommonVaryCollectDropRateBuffProcessor::AccumulateExistingRate` | code |
| 3699 | `CommonVaryCollectDropRateBuffProcessor::ApplyDelta` | function |
| 3700 | `DropInfoData::DropResultType` | offset |
| 3701 | `DropInfoData::EnchantLevel` | offset |
| 3702 | `DropInfoData::MaxValue` | offset |
| 3703 | `DropInfoData::MinValue` | offset |
| 3704 | `DropInfoData::OwnerConditionInfo` | offset |
| 3705 | `DropInfoData::Percent` | offset |
| 3706 | `DropInfoData::PlayerConditionInfo` | offset |
| 3707 | `DropInfoData::ReadDefinition` | function |
| 3708 | `DropSetInfoManager::sInstance` | data |
| 3709 | `LevelGimmickDrop::ReadRemainingRollCount` | code |

### Levels, skills and knowledge (26)

| ID | Name | Kind |
|---|---|---|
| 3710 | `ConditionData_CheckActionSkillKey::Evaluate` | function |
| 3711 | `ConditionData_GetLevel::LevelRead_Hook` | code |
| 3712 | `Actor::GetCurrentSubLevel` | function |
| 3713 | `CommonKnowledgeActorComponent::QueueRequestedLevel` | function |
| 3714 | `CommonSubLevelActorComponent::ExperienceThresholdCompare` | code |
| 3715 | `CommonSubLevelActorComponent::IsBelowMaximumLevel` | function |
| 3716 | `CommonSubLevelActorComponent::MinimumLevelGate` | code |
| 3717 | `KnowledgeComponent::HasUnrecordedFirstLevelLearnStyle` | function |
| 3718 | `KnowledgeComponent::LearnStyleRead` | code |
| 3719 | `KnowledgeInfo::LevelDataList` | offset |
| 3720 | `KnowledgeInfoManager::sInstance` | data |
| 3721 | `KnowledgeLearnableData::LearnStyle` | offset |
| 3722 | `KnowledgeLearnableData::LevelUpNeedItemList` | offset |
| 3723 | `KnowledgeLearnableData::ReadBinary` | function |
| 3724 | `KnowledgeLearnableData::RepeatCountForFollow` | offset |
| 3725 | `KnowledgeLearnableData::RequirementType` | offset |
| 3726 | `KnowledgeLevelData::LearnableDataList` | offset |
| 3727 | `SkillTreeInfo::IsNodeLearnable` | function |
| 3728 | `SkillTreeInfoManager::sInstance` | data |
| 3729 | `SubLevelDefinition::ExpDataList` | offset |
| 3730 | `SubLevelDefinition::ReadBinary` | function |
| 3731 | `SubLevelExpData::ExperienceAmount` | offset |
| 3732 | `SubLevelExpData::ReadBinary` | function |
| 3733 | `pa::KnowledgeInfoManager::vftable` | vtable |
| 3734 | `pa::SkillTreeInfoManager::vftable` | vtable |
| 3735 | `pa::SubLevelInfoManager::vftable` | vtable |

### Time and weather (14)

| ID | Name | Kind |
|---|---|---|
| 3736 | `AICondition_CheckCurrentGameTime::Evaluate` | function |
| 3737 | `AICondition_CheckNightActionPointSchedule::Evaluate` | function |
| 3738 | `AICondition_HasNightTimeSchedule::Evaluate` | function |
| 3739 | `ConditionData_IsNightTime::HourCheck` | code |
| 3740 | `ClientWeatherEffectState::AdjustReferenceCount` | function |
| 3741 | `CommonChangeWeatherBuffProcessor::AcceptsActorType1` | function |
| 3742 | `CommonChangeWeatherBuffProcessor::ValidateTransition` | function |
| 3743 | `FieldWeather::CloudyThreshold` | data |
| 3744 | `FieldWeather::FogThreshold` | data |
| 3745 | `FieldWeather::StoreBaseMask` | code |
| 3746 | `FieldWeather::StormCloudThreshold` | data |
| 3747 | `FieldWeather::StormRainThreshold` | data |
| 3748 | `FieldWeather::WindyDustThreshold` | data |
| 3749 | `GimmickOnTimeData::ContainsTime` | function |

### Saves and loading (8)

| ID | Name | Kind |
|---|---|---|
| 3750 | `LoadingUI::RebuildAdviceList` | function |
| 3751 | `SaveCatalogue::AutoSaveCooldownAdd` | code |
| 3752 | `SaveCatalogue::CheckSaveRules` | function |
| 3753 | `SaveCatalogue::StoreMinorAutoSaveDeadline` | code |
| 3754 | `SavePolicy::SkipMinorAutoSave` | data |
| 3755 | `TrocTrSaveAutoReq::Dispatch` | function |
| 3756 | `UIGamePlayControlRootDataLoading::EvaluateVisibility` | function |
| 3757 | `UIGamePlayControlRootLoading::EvaluateVisibility` | function |

### Stores and prices (9)

| ID | Name | Kind |
|---|---|---|
| 3758 | `ConditionData_CheckHaveItemGroupPrice::Evaluate` | function |
| 3759 | `ConditionData_CheckMoneyForBuyingStock::AmountPriceCompare` | code |
| 3760 | `CharacterPrice::AdjustedPriceOutput` | code |
| 3761 | `CharacterPrice::BasePriceRead` | code |
| 3762 | `StoreInfo::IsBlocked` | offset |
| 3763 | `StoreInfo::ReadBinary` | function |
| 3764 | `StoreInfo::ReducePriceByLootedDeadBody` | offset |
| 3765 | `StoreInfo::StoreType` | offset |
| 3766 | `StoreInfoManager::sInstance` | data |

### Other condition tests (22)

| ID | Name | Kind |
|---|---|---|
| 3767 | `ConditionData_CheckBurnable::Evaluate` | function |
| 3768 | `ConditionData_CheckCharacterHeightType::Evaluate` | function |
| 3769 | `ConditionData_CheckField::Evaluate` | function |
| 3770 | `ConditionData_CheckQuestDialogCategory::Evaluate` | function |
| 3771 | `ConditionData_CheckRemainTimer::Evaluate` | function |
| 3772 | `ConditionData_CheckRetreat::Evaluate` | function |
| 3773 | `ConditionData_CheckSpawnPositionRegion::Evaluate` | function |
| 3774 | `ConditionData_GetItemCount::Evaluate` | function |
| 3775 | `ConditionData_HasQuestDialog::Evaluate` | function |
| 3776 | `ConditionData_IsCrossHairTarget::Evaluate` | function |
| 3777 | `ConditionData_IsInGamePlayTrigger::Evaluate` | function |
| 3778 | `ConditionData_IsInGamePlayTriggerTag::Evaluate` | function |
| 3779 | `ConditionData_IsInteractable::Evaluate` | function |
| 3780 | `ConditionData_IsMercenaryInRegion::Evaluate` | function |
| 3781 | `Actor::IsSpawnPositionInRegion` | function |
| 3782 | `ClientSelfQuestDialogActorComponent::HasSpeakingActor` | function |
| 3783 | `ContactState::CheckPolicy` | function |
| 3784 | `Interaction::HasAvailableInteraction` | function |
| 3785 | `Inventory::CountConditionItem` | function |
| 3786 | `QuestDialog::GetActorCategory` | function |
| 3787 | `QuestDialog::HasDialog` | function |
| 3788 | `RegionTracker::AppendRegionKeys` | function |

### Quests and dialogue (16)

| ID | Name | Kind |
|---|---|---|
| 3789 | `ConditionData_CompleteMission::Evaluate` | function |
| 3790 | `ConditionData_CompleteMissionTime::Evaluate` | function |
| 3791 | `ConditionData_CompleteQuest::Evaluate` | function |
| 3792 | `ConditionData_CompleteQuestTime::Evaluate` | function |
| 3793 | `ConditionData_CompleteStage::Evaluate` | function |
| 3794 | `ConditionData_CompleteSubMission::Evaluate` | function |
| 3795 | `ConditionData_PlayingMission::Evaluate` | function |
| 3796 | `ConditionData_PlayingQuest::Evaluate` | function |
| 3797 | `ConditionData_StagePlaying::Evaluate` | function |
| 3798 | `ClientSelfQuestDialogActorComponent::IsSpeakingForActor` | function |
| 3799 | `CommonQuestDialogActorComponent::GetEffectiveCategory` | function |
| 3800 | `CommonQuestManager::GetQuestCompletionSeconds` | function |
| 3801 | `CommonQuestManager::HasStartedMission` | function |
| 3802 | `CommonQuestManager::HasStartedQuest` | function |
| 3803 | `CommonQuestManager::IsQuestComplete` | function |
| 3804 | `CommonQuestManager::IsStageComplete` | function |

### Factions and reputation (19)

| ID | Name | Kind |
|---|---|---|
| 3805 | `ConditionData_CheckConquerorFaction::Evaluate` | function |
| 3806 | `ConditionData_CheckFactionKey::Evaluate` | function |
| 3807 | `ConditionData_CheckFactionManagementOpen::Evaluate` | function |
| 3808 | `ConditionData_CheckFactionManagementRent::Evaluate` | function |
| 3809 | `ConditionData_CheckHasFactionManagementOrder::Evaluate` | function |
| 3810 | `ConditionData_CheckTribe::Evaluate` | function |
| 3811 | `ConditionData_CheckTribeMassLevel::Evaluate` | function |
| 3812 | `ConditionData_GetFactionNodeBlockSubType::Evaluate` | function |
| 3813 | `ConditionData_GetFactionNodeOperatorCombatPower::Evaluate` | function |
| 3814 | `ConditionData_GetFactionNodeState::Evaluate` | function |
| 3815 | `ConditionData_GetFactionfriendly::Evaluate` | function |
| 3816 | `ConditionData_IsCatcheeFriendlyItem::Evaluate` | function |
| 3817 | `ConditionData_IsFactionNodeKnockDown::Evaluate` | function |
| 3818 | `ConditionData_IsFactionNodeMissionGaugeEnable::Evaluate` | function |
| 3819 | `ConditionData_IsFriendlyItem::Evaluate` | function |
| 3820 | `ConditionData_IsVaryableFriendly::Evaluate` | function |
| 3821 | `FriendlyDailyCount::GetLimitForReason` | function |
| 3822 | `FriendlyDailyCount::LimitComparison` | code |
| 3823 | `FriendlyRecord::GetDailyCounterForReason` | function |

### Crafting and cooking (7)

| ID | Name | Kind |
|---|---|---|
| 3824 | `CraftToolGroupInfoManager::sInstance` | data |
| 3825 | `FixedMaterialData::Count` | offset |
| 3826 | `MultiChangeInfo::FixedMaterials` | offset |
| 3827 | `MultiChangeInfo::MatchMaterials` | function |
| 3828 | `MultiChangeInfo::ReadDefinition` | function |
| 3829 | `MultiChangeInfoManager::FindMatchingRecipe` | function |
| 3830 | `MultiChangeInfoManager::GetRecipeRowsForTool` | function |

### Fishing and hunting (15)

| ID | Name | Kind |
|---|---|---|
| 3831 | `AICondition_IsFishingLineTight::Evaluate` | function |
| 3832 | `ConditionData_IsFarmAnimal::Evaluate` | function |
| 3833 | `CharacterInfo::GetTrapFoodData` | function |
| 3834 | `CharacterInfo::IsFarmAnimal` | offset |
| 3835 | `ClientGimmickActorComponent::SelectTrapTarget` | function |
| 3836 | `ClientGimmickActorComponent::TrapChanceCompare` | code |
| 3837 | `FishingScript::CheckFishableGimmickFromCatch` | function |
| 3838 | `FishingScript::CheckFishingResult` | function |
| 3839 | `FishingScript::CheckFishingResultReason` | function |
| 3840 | `FishingScript::CheckSuccessCatchByFishing` | function |
| 3841 | `FishingScript::IsFishingInterrupted` | function |
| 3842 | `FishingScript::LastFishingResultReason` | function |
| 3843 | `TrapFoodData::DefaultChanceRate` | offset |
| 3844 | `TrapFoodData::LikeFoodAppendRate` | offset |
| 3845 | `TrocTrKillExceededFishInPondRepeatTimer::Execute` | function |

### Equipment and durability (15)

| ID | Name | Kind |
|---|---|---|
| 3846 | `ConditionData_CheckRepairableNpc::Evaluate` | function |
| 3847 | `ConditionData_CurrentStateEquipItemUseSuccess::Evaluate` | function |
| 3848 | `ClientEquipSlotActorComponent::ApplyRepair` | function |
| 3849 | `ClientEquipSlotActorComponent::RepairWriteCurrent` | code |
| 3850 | `ClientRepairItemActorComponent::ApplyInventoryRepairAck` | function |
| 3851 | `ClientRepairItemActorComponent::InventoryRepairWriteCurrent` | code |
| 3852 | `RepairData::ReadBinary` | function |
| 3853 | `RepairData::RepairStyle` | offset |
| 3854 | `RepairData::RepairValue` | offset |
| 3855 | `RepairData::ResourceItemCount` | offset |
| 3856 | `TrocTrRepairItemAllReq::Receive` | function |
| 3857 | `TrocTrRepairItemToEquipSlotAck::Receive` | function |
| 3858 | `TrocTrRepairItemToEquipSlotReq::Receive` | function |
| 3859 | `TrocTrRepairItemToInventoryAck::Receive` | function |
| 3860 | `TrocTrRepairItemToInventoryReq::Receive` | function |

## Third batch (IDs 3861-4056)

196 more IDs. Most come from runs of GPT-6.1-Sol: travel and respawn (one run of each model), enemy AI, the world map, movement, combat rules, camera, NPC schedules, bosses and world events, puzzles, minigames, buffs, appearance, regions, and collections, each searched twice independently; and name-only confirmation runs for single-run finds of the second batch's new areas. The same rules and checks apply. Three addresses found in two areas each are one ID each. AI schedule conditions (`pa::AICondition_*` on schedules) take the schedule state in R8; their descriptions define the letters they use.


### Quests and dialogue (4)

| ID | Name | Kind |
|---|---|---|
| 3861 | `ConditionData_CompleteQuestTime::ElapsedSecondsReady` | code |
| 3862 | `ConditionData_IsReservedNextExclusiveStage::Evaluate` | function |
| 3863 | `ConditionData_StagePlaying::KeyedPlayingFlagTest` | code |
| 3864 | `CommonSequencerStageManager::FindStageByKey` | function |

### Factions and reputation (4)

| ID | Name | Kind |
|---|---|---|
| 3865 | `ConditionData_GetFactionResearchProgress::Evaluate` | function |
| 3866 | `ConditionData_GetFactionResource::Evaluate` | function |
| 3867 | `CommonFactionManager::GetAgreementType` | function |
| 3868 | `Friendly::FindNpcRecordForActor` | function |

### Crafting and cooking (24)

| ID | Name | Kind |
|---|---|---|
| 3869 | `AICondition_CheckCraft::Evaluate` | function |
| 3870 | `CraftToolGroupInfo::IgnoreReduceMaterialCountBuff` | offset |
| 3871 | `CraftToolInfo::CraftToolGroupRow` | offset |
| 3872 | `CraftToolInfo::FailItemRow` | offset |
| 3873 | `CraftToolInfo::IngredientsItemGroupList` | offset |
| 3874 | `CraftToolInfo::IsBlocked` | offset |
| 3875 | `CraftToolInfo::ReadDefinition` | function |
| 3876 | `CraftToolInfoManager::sInstance` | data |
| 3877 | `Crafting::MaterialReductionBuffGate` | code |
| 3878 | `Crafting::SelectedMaterialLimit` | data |
| 3879 | `Crafting::SelectedMaterialLimitCompare` | code |
| 3880 | `EnchantData::ReadDefinition` | function |
| 3881 | `FixedMaterialData::EnchantLevel` | offset |
| 3882 | `FixedMaterialData::ReadDefinition` | function |
| 3883 | `MultiChangeInfo::ApplyEnchantLevel` | offset |
| 3884 | `MultiChangeInfo::ConditionList` | offset |
| 3885 | `MultiChangeInfo::CraftToolRow` | offset |
| 3886 | `MultiChangeInfo::FixedMaterialRemainingSubtract` | code |
| 3887 | `MultiChangeInfo::GroupMaterialRemainingSubtract` | code |
| 3888 | `MultiChangeInfo::ItemConsumeType` | offset |
| 3889 | `MultiChangeInfo::RequiredKnowledgeRow` | offset |
| 3890 | `MultiChangeInfoManager::PreferLowerRemainder` | code |
| 3891 | `MultiChangeInfoManager::sInstance` | data |
| 3892 | `UIGamePlayControlCommon_ItemEnchant::GetMaxEnchantLevel` | function |

### Fishing and hunting (11)

| ID | Name | Kind |
|---|---|---|
| 3893 | `AICondition_IsAbleToFeed::Evaluate` | function |
| 3894 | `ConditionData_IsAbleToFeed::Evaluate` | function |
| 3895 | `AIOperatorValue_FishingReelPowerLevelFromEvent::Evaluate` | function |
| 3896 | `CharacterInfo::TrapFoodData` | offset |
| 3897 | `ClientActor::TestFishingLineTight` | function |
| 3898 | `FishingScript::CheckHookFail` | function |
| 3899 | `FishingScript::ReasonSymbolTable` | data |
| 3900 | `Friendly::CheckFeedEligibility` | function |
| 3901 | `GimmickEventHandlerData_SelectTrapTarget::Execute` | function |
| 3902 | `TrapFoodData::ReadOptional` | function |
| 3903 | `TrapTargetSelection::SearchRadius` | data |

### Equipment and durability (12)

| ID | Name | Kind |
|---|---|---|
| 3904 | `ConditionData_CheckEquipSlotName::Evaluate` | function |
| 3905 | `ConditionData_IsEquipGimmickItemBroken::Evaluate` | function |
| 3906 | `ClientInventory::ApplySharedCooldowns` | function |
| 3907 | `CommonDecreaseEquipItemEnduranceByPercentBuffProcessor::ApplyDecrease` | function |
| 3908 | `CommonRestrictUseItemBuffProcessor::UpdateRestriction` | function |
| 3909 | `ItemInfo::FindRepairRecipe` | function |
| 3910 | `ItemInfo::GetRepairDataList` | function |
| 3911 | `ItemInfo::ReadRepairDataList` | function |
| 3912 | `ItemInfo::RepairDataList` | offset |
| 3913 | `RepairData::GetEffectiveResourceCount` | function |
| 3914 | `RepairData::ResourceCountRate` | data |
| 3915 | `ServerChangeEquipItemEnduranceBuffProcessor::ApplyChange` | function |

### Travel, death and respawn (14)

| ID | Name | Kind |
|---|---|---|
| 3916 | `AICondition_CheckCheckPoint::Evaluate` | function |
| 3917 | `AICondition_CheckDead::Evaluate` | function |
| 3918 | `AICondition_CheckDeadByFatal::Evaluate` | function |
| 3919 | `AICondition_CheckDeadOrBreak::Evaluate` | function |
| 3920 | `AICondition_CheckDeadReason::Evaluate` | function |
| 3921 | `AICondition_CheckTeleport::Evaluate` | function |
| 3922 | `AICondition_IsDeathByDrowning::Evaluate` | function |
| 3923 | `ConditionData_CheckDead::Evaluate` | function |
| 3924 | `ConditionData_CheckDeadPoseOK::Evaluate` | function |
| 3925 | `ConditionData_CheckDockingParentDead::Evaluate` | function |
| 3926 | `ConditionData_IsInstantlyDeadable::Evaluate` | function |
| 3927 | `AI::CheckCheckpointMembership` | function |
| 3928 | `Character::IsInstantlyDeadable` | function |
| 3929 | `FieldReviveInfoManager::sInstance` | data |

### Enemy AI and aggro (14)

| ID | Name | Kind |
|---|---|---|
| 3930 | `AICondition_CheckDetectRelationType::Evaluate` | function |
| 3931 | `AICondition_CheckExistPatrolPoint::Evaluate` | function |
| 3932 | `AICondition_CheckIsFactionPatrol::Evaluate` | function |
| 3933 | `AICondition_CheckPatrolPointType::Evaluate` | function |
| 3934 | `AICondition_CheckSpawnReason::Evaluate` | function |
| 3935 | `AICondition_CheckSpawnStyle::Evaluate` | function |
| 3936 | `AICondition_CheckWithinDetectFrontRange::Evaluate` | function |
| 3937 | `AICondition_ExistSpawnAIEvent::Evaluate` | function |
| 3938 | `AICondition_ExistTopAggro::Evaluate` | function |
| 3939 | `AICondition_InAggroList::Evaluate` | function |
| 3940 | `AICondition_IsKeepAggro::Evaluate` | function |
| 3941 | `AICondition_IsPatrolPointAction::Evaluate` | function |
| 3942 | `AICondition_IsSequencerPatrolState::Evaluate` | function |
| 3943 | `ActorTargetState::ContainsAggroKey` | function |

### World map and UI (4)

| ID | Name | Kind |
|---|---|---|
| 3944 | `UIMapTextureInfo::ReadBinary` | function |
| 3945 | `UIMapTextureInfo::isAlwayShowMinimap` | offset |
| 3946 | `UIMapTextureInfo::isShowTooltip` | offset |
| 3947 | `UIMapTextureInfoManager::sInstance` | data |

### Movement (8)

| ID | Name | Kind |
|---|---|---|
| 3948 | `AICondition_CheckEnableSprint::Evaluate` | function |
| 3949 | `AIFunction_ResetSprint::Execute` | function |
| 3950 | `CharacterProxyInfo::SwimEndHeightRatio` | offset |
| 3951 | `CharacterProxyInfo::SwimStartHeightRatio` | offset |
| 3952 | `FallDamageIgnoreState::AddTargetKey` | function |
| 3953 | `FallDamageIgnoreState::RemoveTargetKey` | function |
| 3954 | `SprintState::EnableThreshold` | data |
| 3955 | `TriggerCustomGamePlayEventHandler_IgnoreFallingDamageToTargetServer::Dispatch` | function |

### Combat rules (11)

| ID | Name | Kind |
|---|---|---|
| 3956 | `ConditionData_CheckBuffTag::Evaluate` | function |
| 3957 | `ConditionData_CheckGroggy::Evaluate` | function |
| 3958 | `Actor::TestGroggy` | function |
| 3959 | `CommonAddCritiacalRateByMaterialKeyBuffProcessor::Apply` | function |
| 3960 | `CommonAddDamageBonusFromComboBuffProcessor::Apply` | function |
| 3961 | `CommonStatusActorComponent::UpdateGroggyContribution` | function |
| 3962 | `CommonTribeAdditionalDamageRateBuffProcessor::Apply` | function |
| 3963 | `CommonUseGroggyBuffProcessor::Apply` | function |
| 3964 | `CommonVaryDefenceValueBuffProcessor::Apply` | function |
| 3965 | `StatusComponent::AddMaterialCriticalRate` | function |
| 3966 | `StatusComponent::ComboDamageBonus` | offset |

On 1.0.0.3999 and 1.0.0.4014 the removal and application paths of 3960 both update the dword at +0xE8. The contribution now comes from +0x98. Both signatures allow these displacements to move independently ([PF-133](../pitfalls/README.md#pf-133-two-inventory-flags-resolved-to-neighboring-fields)).

### Camera and photo mode (18)

| ID | Name | Kind |
|---|---|---|
| 3967 | `ICamera::FocusDistance` | offset |
| 3968 | `ICamera::GetComposedAxisX` | function |
| 3969 | `ICamera::GetComposedAxisY` | function |
| 3970 | `ICamera::GetComposedAxisZ` | function |
| 3971 | `ICamera::GetComposedPosition` | function |
| 3972 | `ICamera::GetLocalPositionRecord` | function |
| 3973 | `ICamera::GetLocalRotation` | function |
| 3974 | `ICamera::SetLocalPosition` | function |
| 3975 | `ICamera::SetLocalRotation` | function |
| 3976 | `PhotoCamera::Aperture` | offset |
| 3977 | `PhotoCamera::BokehKernelSize` | offset |
| 3978 | `PhotoCamera::FocalLength` | offset |
| 3979 | `PhotoCamera::FovDegree` | offset |
| 3980 | `PhotoCamera::RollRadians` | offset |
| 3981 | `PhotoCamera::UseDepthOfField` | offset |
| 3982 | `PhotoMode::SetControlValue` | function |
| 3983 | `pa::FreeCamCamera::vftable` | vtable |
| 3984 | `pa::PhotoCamera::vftable` | vtable |

### NPC daily life and schedules (10)

| ID | Name | Kind |
|---|---|---|
| 3985 | `AICondition_CheckAliasUsedSchedule::Evaluate` | function |
| 3986 | `AICondition_CheckCurrentNPCScheduleEquipItem::Evaluate` | function |
| 3987 | `AICondition_CheckCurrentNPCScheduleHasGimmickTag::Evaluate` | function |
| 3988 | `AICondition_CheckCurrentNPCScheduleLocationType::Evaluate` | function |
| 3989 | `AICondition_CheckEnableScheduleFormationMove::Evaluate` | function |
| 3990 | `AICondition_CheckExistDailyRoutine::Evaluate` | function |
| 3991 | `AICondition_CheckFixedActionPointSchedule::Evaluate` | function |
| 3992 | `AICondition_CheckNextNPCScheduleIndexSet::Evaluate` | function |
| 3993 | `AICondition_HasScheduleAction::Evaluate` | function |
| 3994 | `AICondition_IsRepeatActionSchedule::Evaluate` | function |

### Bosses and world events (13)

| ID | Name | Kind |
|---|---|---|
| 3995 | `ConditionData_CheckContentsPhaseEnabled::Evaluate` | function |
| 3996 | `ConditionData_CheckContentsPhaseSpecialModeEnabled::Evaluate` | function |
| 3997 | `ConditionData_CheckCurrentGlobalGameEvent::Evaluate` | function |
| 3998 | `ConditionData_CheckGlobalGameEvent::Evaluate` | function |
| 3999 | `ConditionData_CheckGlobalGameEventGroupPlaying::Evaluate` | function |
| 4000 | `ConditionData_IsInContentsPhaseArea::Evaluate` | function |
| 4001 | `ConditionData_IsInGlobalGameEventArea::Evaluate` | function |
| 4002 | `BossRushPlay::RoundLimitCompare` | code |
| 4003 | `MiniGamePhaseData_BossRush_Lose::HandleNamedEvent` | function |
| 4004 | `MiniGamePhaseData_BossRush_Play::HandleNamedEvent` | function |
| 4005 | `MiniGamePhaseData_BossRush_Ready::HandleEvent` | function |
| 4006 | `MiniGamePhaseData_BossRush_Ready::PollSpawnReadiness` | function |
| 4007 | `MiniGamePhaseData_BossRush_Reward::HandleEvent` | function |

### Puzzles and gimmick locks (6)

| ID | Name | Kind |
|---|---|---|
| 4008 | `ConditionData_CheckGimmickLinkSignalOn::Evaluate` | function |
| 4009 | `ConditionData_CheckGimmickState::Evaluate` | function |
| 4010 | `ConditionData_IsRootGimmickLocked::Evaluate` | function |
| 4011 | `ConditionData_PuzzleSavePresetApplied::Evaluate` | function |
| 4012 | `GimmickActor::IsRootLocked` | function |
| 4013 | `TrocTrRetrievalAbyssArtifactOnceTimer::Dispatch` | function |

### Minigames (14)

| ID | Name | Kind |
|---|---|---|
| 4014 | `ConditionData_CheckMiniGameEntranceFee::Evaluate` | function |
| 4015 | `ConditionData_GetMiniGameGaugeValue::Evaluate` | function |
| 4016 | `ConditionData_GetMinigameSeed::Evaluate` | function |
| 4017 | `ConditionData_IsMiniGameBanned::Evaluate` | function |
| 4018 | `ConditionData_IsMiniGamePlayable::Evaluate` | function |
| 4019 | `ConditionData_MiniGameRound::Evaluate` | function |
| 4020 | `ConditionData_MiniGameWin::Evaluate` | function |
| 4021 | `ConditionData_MiniGameWinningStreak::Evaluate` | function |
| 4022 | `CommonContentsMiscActorComponent::IsMiniGameBanned` | function |
| 4023 | `HorseRaceRules::MaximumDistanceToCoursePoint` | data |
| 4024 | `IScriptFunctions_MiniGameData_ArmWrestling::TickCountdown` | function |
| 4025 | `MiniGameBan::DurationDays` | data |
| 4026 | `MiniGamePhaseData_HorseRace_Ing::Tick` | function |
| 4027 | `MiniGamePhaseData_HorseRace_Ing::UpdateWinAndOffCourseProgress` | function |

### Buffs and effects (8)

| ID | Name | Kind |
|---|---|---|
| 4028 | `BuffInfo::MaxLevel` | offset |
| 4029 | `BuffInfo::MinLevel` | offset |
| 4030 | `BuffInfo::UseCountingByGlobalTimer` | offset |
| 4031 | `BuffRecord::Stride` | offset |
| 4032 | `BuffState::RecordCount` | offset |
| 4033 | `BuffState::Records` | offset |
| 4034 | `CommonVaryStatMaxValueBuffProcessor::ApplyDifference` | function |
| 4035 | `ItemUseData_InventoryBuff::ValidateItemRow` | function |

### Appearance and dye (7)

| ID | Name | Kind |
|---|---|---|
| 4036 | `CharacterAppearanceIndexInfo::CharacterScale` | offset |
| 4037 | `CharacterAppearanceIndexInfo::ReadDefinition` | function |
| 4038 | `DyeColorGroupInfo::ReadDefinition` | function |
| 4039 | `DyeColorGroupInfo::ReadDyeColorDataList` | function |
| 4040 | `ItemInfo::IsDyeable` | offset |
| 4041 | `PartPrefabDyeTexturePalleteInfo::ReadDefinition` | function |
| 4042 | `PartPrefabDyeTexturePalleteInfo::TextureSetIndex` | offset |

### Regions and zones (4)

| ID | Name | Kind |
|---|---|---|
| 4043 | `AICondition_IsInTriggerRegion::Evaluate` | function |
| 4044 | `ConditionData_CheckEnterTrigger::Evaluate` | function |
| 4045 | `ConditionData_CheckFrontEnterTrigger::Evaluate` | function |
| 4046 | `ConditionData_ExistTargetZone::Evaluate` | function |

### Collections, journals and achievements (10)

| ID | Name | Kind |
|---|---|---|
| 4047 | `ClientSelfJournalActorComponent::ApplyJournalDataList` | function |
| 4048 | `MiniGameRecordState::ApplyGreaterRecord` | function |
| 4049 | `PlatformAchievementInfo::ReadDefinition` | function |
| 4050 | `PlatformAchievementManager_Steam::SubmitAchievement` | function |
| 4051 | `ServerJournalActorComponent::PushJournal` | function |
| 4052 | `TrocTrJournalDataListAck::Execute` | function |
| 4053 | `TrocTrMiniGameRecordListAck::Execute` | function |
| 4054 | `pa::ClientSelfJournalActorComponent::vftable` | vtable |
| 4055 | `pa::PlatformAchievementInfoManager::vftable` | vtable |
| 4056 | `pa::ServerJournalActorComponent::vftable` | vtable |
