"""Offline BSX event requirements for the patch-day report.

Kept in the Python package so SDK tools do not need the native sources at run time.
test_bsx_event_requirements_match_native checks this list against bsx/src and bsx.h.
This is an ID availability check, not a hook installation or gameplay test.
"""

from .sourcedb import SourceDB


COMPLETION_IDS = (
    "Game::Update",
    "WorldSystem::sInstance",
    "LoadingManager::QueueRequest",
    "LoadingManager::Update",
    "SaveGame::LoadSlot_AfterQueueCall",
    "ClientTransformSyncActorComponent::EnterFieldSuccess",
    "UIGamePlayControl::AfterInitPhase",
    "UIGamePlayControl::AfterClosePhase",
    "ClientInputActorComponent::ControlGateBranch",
    "PlayerCameraComponent::AfterApply",
    "ClientUserActor::ControlledActorOffset",
    "CommonEquipSlotActorComponent::StorageOffset",
    "UIGamePlayControl::Phase", "UIObject::Script", "UIObjectData::Parent",
    "ClientInputActorComponent::BlockFlags", "ClientInputActorComponent::PlayerInputMode",
    "LoadingManager::Progress", "LoadingManager::BlockingActorCount",
    "LoadingManager::ActorManager", "LoadingManager::TerminalState", "PlayerCameraComponent::Script",
    "pa::ClientUserActor::vftable",
    "pa::ClientEquipSlotActorComponent::vftable",
    "pa::uiCommonScript::UIGamePlayControlRootLoading::vftable",
    "pa::uiCommonScript::UIGamePlayControlRootDataLoading::vftable",
)

COMBAT_IDS = ("Actor::Key", "ReadLockScope::Acquire", "Game::Update", "SaveGame::LoadSlot",
              "LoadingManager::QueueRequest", "RootTitle::Tick", "LoadingRequest::Stage", "LoadingManager::Stage")
COMBAT_TRANSITION_IDS = ("ClientStatusActorComponent::HandleDeadNotification",) + COMBAT_IDS + (
    "CommonStatusActorComponent::DeadFlag", "ClientStatusActorComponent::Revive")

EVENT_IDS = {
    "PLUGINS_LOADED": (),
    "FRAME": ("Game::Update",),
    "SAVE_LOAD": ("SaveGame::LoadSlot",),
    "EQUIP": ("ClientEquipment::Equip", "pa::ClientEquipSlotActorComponent::vftable"),
    "UNEQUIP": ("ClientEquipment::Unequip", "pa::ClientEquipSlotActorComponent::vftable"),
    "SAVE_LOADED": COMPLETION_IDS,
    "EQUIP_APPLIED": COMPLETION_IDS + ("CommonEquipSlotActorComponent::InsertSlot",),
    "UNEQUIP_APPLIED": COMPLETION_IDS + ("ClientEquipSlotActorComponent::RemoveSlot",),
    "WORLD_READY": COMPLETION_IDS + ("LoadingRequest::Stage", "LoadingManager::CompletionProperty",
                                     "LoadingManager::CompletionPropertyValue"),
    "TITLE_SCREEN": ("RootTitle::Tick",),
    "LOAD_REQUEST": ("LoadingManager::QueueRequest", "LoadingRequest::Stage", "LoadingManager::Stage"),
    "WEAPON_SWAP": ("ClientEquipment::Swap", "pa::ClientEquipSlotActorComponent::vftable"),
    "QUICK_SLOT_USE": ("UsableItem::Use",),
    "MOVIE": ("Movie::Open",),
    "BATTLE_STATE": ("Hud::SetBattleStateClass",),
    "STAT_CHANGE": ("StatusComponent::ApplyStatDelta", "pa::ClientChildOnlyInGameActor::vftable",
                    "pa::ClientUserActor::vftable", "pa::ServerUserActor::vftable",
                    "pa::ServerChildOnlyInGameActor::vftable"),
    "SAVE_LOAD_AFTER": ("SaveGame::LoadSlot",),
    "EQUIP_AFTER": ("ClientEquipment::Equip", "pa::ClientEquipSlotActorComponent::vftable"),
    "UNEQUIP_AFTER": ("ClientEquipment::Unequip", "pa::ClientEquipSlotActorComponent::vftable"),
    "LOAD_REQUEST_AFTER": ("LoadingManager::QueueRequest", "LoadingRequest::Stage", "LoadingManager::Stage"),
    "WEAPON_SWAP_AFTER": ("ClientEquipment::Swap", "pa::ClientEquipSlotActorComponent::vftable"),
    "QUICK_SLOT_USE_AFTER": ("UsableItem::Use",),
    "MOVIE_AFTER": ("Movie::Open",),
    "BATTLE_STATE_AFTER": ("Hud::SetBattleStateClass",),
    "KEY": ("Game::Update",),
    "HIT": ("ClientAttackActorComponent::HandleTargetResult",) + COMBAT_IDS,
    "DEATH": COMBAT_TRANSITION_IDS,
    "REVIVE": COMBAT_TRANSITION_IDS,
}

# Additional requirements only when [BSX] StatChangePlayerOnly=1 is selected.
STAT_PLAYER_IDS = ("WorldSystem::sInstance", "WorldSystem::ActorManager", "ClientActorManager::ControlledActor",
                   "Actor::Components", "ActorComponents::Status", "CommonStatusActorComponent::StatContainer")

# Reserved events this BSX never sends, whatever the IDs say.
RESERVED = set()

# Prototype admission is separate from ordinary ID availability. These are the
# typed entries invoked by the after/combat adapters, including native read scope acquisition.
PROTOTYPE_IDS = ("ClientEquipment::Equip", "ClientEquipment::Unequip", "LoadingManager::QueueRequest",
                 "LoadingManager::QueueRequestOut",
                 "SaveGame::LoadSlot", "Movie::Open", "Hud::SetBattleStateClass", "ClientEquipment::Swap",
                 "UsableItem::Use", "ReadLockScope::Acquire", "ClientAttackActorComponent::HandleTargetResult",
                 "ClientStatusActorComponent::HandleDeadNotification", "ClientStatusActorComponent::Revive")

LAYOUT_IDS = ("UIGamePlayControl::Phase", "UIObject::Script", "UIObjectData::Parent",
              "ClientInputActorComponent::BlockFlags", "ClientInputActorComponent::PlayerInputMode",
              "CommonStatusActorComponent::DeadFlag", "WorldSystem::RenderManager", "RenderManager::WeatherState",
              "ClientRequest::EquipPacketKind", "ClientRequest::UnequipPacketKind", "ClientRequest::UseItemPacketKind",
              "ClientRequest::StatInputPacketKind", "TrocTrVaryStatCheatReq::Descriptor",
              "TrocTrUseItemReserveSlotReq::Descriptor", "ClientRequest::UseByInfoPacketKind",
              "TimeWrap::CooldownSeconds", "TimeWrap::RequesterReturn", "TimeWrap::ReceiverReturn",
              "LoadingManager::ActorManager", "LoadingManager::TerminalState", "PlayerCameraComponent::Script")


FEATURE_IDS = {
    'Co-save': (
        'SaveCatalogue::WriteSlot',
        'SaveDataFileHandler::DeleteSlot',
        'SaveDataFileHandler::ReadFiles',
        'SaveDataFileHandler::RootPath',
        'SaveDataFileHandler::WriteSlot',
        'SaveDataFileHandler::WriteSlot_AfterPublishMove',
        'SaveGame::EffectiveSlot',
        'SaveGame::LoadSlot',
        'SaveGame::LoadSlot_AfterQueueCall',
        'SaveGame::LocalMode',
        'SaveRecord::PendingWriteCount',
        'SaveRecord::SlotName',
        'pa::GamePlaySaveDataFileHandler_Steam::vftable',
    ),
    'Lua reads, requests and precipitation': (
        'Actor::Components',
        'Actor::Key',
        'ActorComponents::Equipment',
        'ActorComponents::Inventory',
        'ActorComponents::Status',
        'ActorComponents::TransformSync',
        'ActorEquipment::RequestEquipItem',
        'ActorEquipment::RequestUnequipItem',
        'ClientActor::GetCutsceneHandle',
        'ClientActorManager::ControlledActor',
        'ClientActorManager::FindActorScope',
        'ClientActorScope::Release',
        'ClientRequest::EquipPacketKind',
        'ClientRequest::SendPacket',
        'ClientRequest::UnequipPacketKind',
        'ClientRequest::UseItemPacketKind',
        'ClientTransformSyncActorComponent::Owner',
        'Climate::RainBase',
        'Climate::SnowBase',
        'CommonEquipSlotActorComponent::StorageOffset',
        'CommonStatusActorComponent::StatContainer',
        'CommonTransformSyncActorComponent::TransformSnapshot',
        'DefinitionRow::InternalName',
        'DefinitionRow::Key',
        'DefinitionTable::CachedRows',
        'DefinitionTable::Capacity',
        'EquipmentSlotRecord::SlotTag',
        'EquipmentSlotRecord::Stride',
        'FieldTime::sClientTime',
        'Inventory::GetBucketForItemRow',
        'Inventory::GetHolder',
        'Inventory::GetItem',
        'InventoryBucket::SlotCount',
        'InventoryBucket::Tag',
        'InventoryHolder::BucketCount',
        'InventoryHolder::Buckets',
        'InventoryItem::Amount',
        'InventoryItem::ItemNo',
        'InventoryItem::Row',
        'InventoryItem::Stride',
        'ItemInfo::CategoryRow',
        'ItemInfo::ItemType',
        'ItemInfo::MaxDurability',
        'ItemInfo::MaxStackCount',
        'ItemInfoManager::sEmptyRow',
        'ItemInfoManager::sInstance',
        'ReadLockScope::Acquire',
        'RenderManager::WeatherState',
        'StatusInfo::sTable',
        'TransformSnapshot::RelativeFrame',
        'UsableItem::Construct',
        'UsableItem::Copy',
        'UsableItem::Destroy',
        'UsableItem::Use',
        'ViewRenderer::ActiveCameraReference',
        'ViewRenderer::CameraPosition',
        'ViewRenderer::sInstance',
        'Weather::GetRainIntensity',
        'Weather::GetSnowIntensity',
        'WeatherResource::Climate',
        'WeatherState::Resource',
        'WorldSystem::ActorManager',
        'WorldSystem::RenderManager',
        'WorldSystem::sInstance',
        'pa::ClientActorManager::vftable',
        'pa::ClientChildOnlyInGameActor::vftable',
        'pa::ClientEquipSlotActorComponent::vftable',
        'pa::ClientInventoryActorComponent::vftable',
        'pa::ClientNormalInGameActor::vftable',
        'pa::ClientTransformSyncActorComponent::vftable',
        'pa::ItemInfoManager::vftable',
    ),
    'Overlay frame generation': (
        'FrameGeneration::Configure_Call',
    ),
    'Self-test traces': (
        'Actor::Key',
        'ClientRequest::SendPacket',
        'ClientRequest::SendVaryStatByAccInput',
        'ClientRequest::StatInputPacketKind',
        'ClientRequest::UseByInfoPacketKind',
        'ClientRequest::UseItemPacketKind',
        'LoadingManager::AfterCompletionBroadcast',
        'LoadingManager::BlockingActorCount',
        'LoadingManager::CompletionProperty',
        'LoadingManager::CompletionPropertyValue',
        'LoadingManager::Finish',
        'LoadingManager::Progress',
        'LoadingManager::QueueRequest',
        'LoadingManager::Stage',
        'LoadingManager::TerminalState',
        'LoadingManager::Update',
        'LoadingRequest::Stage',
        'ServerRequest::DispatchPacket',
        'StatusComponent::ApplyStatDelta',
        'TimeWrap::CheckCanTimeWrapCore',
        'TimeWrap::ConditionCheckReturn',
        'TimeWrap::CooldownDecision',
        'TimeWrap::CooldownSeconds',
        'TimeWrap::ReceiverReturn',
        'TimeWrap::RequesterReturn',
        'TrocTrUseItemReserveSlotReq::Descriptor',
        'TrocTrVaryStatByAccInputReq::Receive',
        'TrocTrVaryStatCheatReq::Descriptor',
        'TrocTrVaryStatCheatReq::Receive',
        'UsableItem::Use',
    ),
}


def required_names() -> set[str]:
    required = set(LAYOUT_IDS) | set(STAT_PLAYER_IDS) | set(PROTOTYPE_IDS)
    required.update(n for ids in EVENT_IDS.values() for n in ids)
    required.update(n for ids in FEATURE_IDS.values() for n in ids)
    return required


def held_names(db: SourceDB, build) -> list[str]:
    """BSX-required IDs the maintainer held off on purpose for this build (its `bsx_held` list).

    BSX fails closed on them like on any missing ID; the list only records that it is known."""
    by_id = db.by_id()
    return sorted(by_id[i].name for i in build.meta.get("bsx_held", []) if i in by_id)


# BSX Lua reads definition tables in three shapes (bsx/lua/read_helpers.inc, RowShape):
# flat row array (<=3576), 0x18-byte entries (2.05), or 0x30-byte entries with
# DefinitionEntry::InternalName on the entry (2.06+).
DEFINITION_ROWS = "DefinitionTable::CachedRows"
DEFINITION_ROWS_205 = ("DefinitionTable::RowEntries", "DefinitionEntry::Row")
DEFINITION_NAME = "DefinitionRow::InternalName"
DEFINITION_NAME_206 = "DefinitionEntry::InternalName"
QUEUE_REQUEST = "LoadingManager::QueueRequest"
QUEUE_REQUEST_OUT = "LoadingManager::QueueRequestOut"
# From 1.0.0.3999 ClientActor::GetCutsceneHandle (334) is changed-meaning; BSX Lua and
# bsx_selftest follow the stage-reference path (bsx/lua/cutscene_handle.hpp, host.cpp).
CUTSCENE_HANDLE = "ClientActor::GetCutsceneHandle"
CUTSCENE_OWNER_PATH = (
    "ClientSequencerStageManager::GetCutsceneHandle",
    "ReadLockScope::Acquire",
    "Actor::CallTransformSyncSlot40",
    "ClientTransformSyncActorComponent::StageRef_Release",
)
# From 1.0.0.3999 LoadingManager::AfterCompletionBroadcast (247) moved into LoadingManager::Finish
# (6431), and world_ready_trace.h skips the 247 hook when absent.
AFTER_COMPLETION_BROADCAST = "LoadingManager::AfterCompletionBroadcast"
FINISH_AFTER_COMPLETION_BROADCAST = "LoadingManager::Finish_AfterCompletionBroadcast"


def missing_required(db: SourceDB, values) -> list[str]:
    symbols = db.by_name()
    required = required_names()

    def has(n):
        return n in symbols and not symbols[n].retired and symbols[n].id in values
    missing = sorted(n for n in required if not has(n))
    if DEFINITION_ROWS in missing and all(has(n) for n in DEFINITION_ROWS_205):
        missing.remove(DEFINITION_ROWS)
    if DEFINITION_NAME in missing and has(DEFINITION_NAME_206):
        missing.remove(DEFINITION_NAME)
    if QUEUE_REQUEST in missing and has(QUEUE_REQUEST_OUT):
        missing.remove(QUEUE_REQUEST)
    if QUEUE_REQUEST_OUT in missing and has(QUEUE_REQUEST):
        missing.remove(QUEUE_REQUEST_OUT)
    if CUTSCENE_HANDLE in missing and all(has(n) for n in CUTSCENE_OWNER_PATH):
        missing.remove(CUTSCENE_HANDLE)
    if AFTER_COMPLETION_BROADCAST in missing and has(FINISH_AFTER_COMPLETION_BROADCAST):
        missing.remove(AFTER_COMPLETION_BROADCAST)
    return missing


def checked_after_audit(db: SourceDB, values, previous, result) -> list[int]:
    """Carry checked contracts forward only after comparison without per-ID findings.

    Changed bodies are also held for review even though the general audit treats
    them as informational; a protector-only rewrite (audit.py `rewritten`, see
    protector.py) is not a change. A missing reference, incomplete audit or security change grants nothing.
    """
    if not previous or not result.compared or result.incomplete or result.security_changes:
        return []
    # a finding the second opinion backs up (audit.corroborate()) is still a change for a checked contract
    groups = (result.findings, result.changed_code, result.relaxed, result.strong_doubts, result.layout)
    blocked = {item.id for group in groups for item in group}
    known = set(previous.meta.get("checked_ids", []))
    names = db.by_name()
    return sorted(names[n].id for n in PROTOTYPE_IDS if n in names and not names[n].retired
                  and names[n].id in values and names[n].id in previous.values
                  and names[n].id in known and names[n].id not in blocked)


def audit_lines(db: SourceDB, checked: list[int]) -> list[str]:
    names = db.by_name()
    pending = [n for n in PROTOTYPE_IDS if n not in names or names[n].id not in checked]
    return ["### BSX checked contracts", "",
            "The build's `checked_ids` list enables typed after/combat adapters only with an exact database and stored requirements. "
            "This is an offline comparison, not a gameplay test.", "",
            "Checked IDs: " + (", ".join(str(i) for i in checked) or "none") + ".", "",
            "Held for review: " + (", ".join(f"`{n}`" for n in pending) or "none") + ".", ""]


def report_lines(db: SourceDB, values) -> list[str]:
    """Report against this resolve's values, never a previous build's stored values."""
    symbols = db.by_name()

    def _has_direct(name: str) -> bool:
        return name in symbols and not symbols[name].retired and symbols[name].id in values

    def _satisfied(name: str) -> bool:
        if _has_direct(name):
            return True
        if name == DEFINITION_ROWS:
            return all(_has_direct(n) for n in DEFINITION_ROWS_205)
        if name == DEFINITION_NAME:
            return _has_direct(DEFINITION_NAME_206)
        if name == QUEUE_REQUEST:
            return _has_direct(QUEUE_REQUEST_OUT)
        if name == CUTSCENE_HANDLE:
            return all(_has_direct(n) for n in CUTSCENE_OWNER_PATH)
        if name == AFTER_COMPLETION_BROADCAST:
            return _has_direct(FINISH_AFTER_COMPLETION_BROADCAST)
        return False

    out = ["### BSX events (offline IDs)", "",
           "`event on` means every required CDAL ID resolved in this report; all other IDs in an off row "
           "resolved too. This does not test hook installation or event timing in game. Completion events "
           "also require an exact database with stored layout IDs and matching instruction witnesses; a scan-only "
           "layout stays unavailable even when its IDs resolve. PLUGINS_LOADED needs no game IDs. WORLD_READY, STAT_CHANGE "
           "and the combat events turn on when a plugin asks for them unless bsx.ini switches them off "
           "(WorldReady=0, StatChange=0, CombatEvents=0); the WORLD_READY result is not a live readiness check. "
           "StatChangePlayerOnly=1 additionally requires "
           + ", ".join(f"`{n}`" for n in STAT_PLAYER_IDS) + ".", "",
           "API-3 after-call and combat events also require their typed entries in the build's `checked_ids` audit list; "
           "resolved IDs alone do not enable them on a new build. "
           "KEY also requires [BSX] Keys=1 (default) and a process window; its ID result does not prove window attachment.", "",
           "| BSX event | Required CDAL IDs | Offline result |", "|---|---|---|"]
    for event, needed in EVENT_IDS.items():
        if event in RESERVED:
            out.append(f"| `{event}` | none | reserved: off in this BSX |")
            continue
        missing = [name for name in needed if not _satisfied(name)]
        status = "event off: needs " + ", ".join(f"`{n}`" for n in missing) if missing else "event on"
        if event == "STAT_CHANGE":
            status += "; runtime switch: StatChange (default on)"
        if event == "WORLD_READY":
            status += "; runtime switch: WorldReady (default on)"
        if event in {"HIT", "DEATH", "REVIVE"}:
            status += "; runtime switch: CombatEvents (default on)"
        if event == "KEY":
            status += "; runtime gate: Keys=1 (default on) and window attachment required"
        ids = ", ".join(f"`{n}`" for n in needed) or "none"
        out.append(f"| `{event}` | {ids} | {status} |")
    out += ["", "### BSX layouts and auxiliary features", "",
            "Every listed ID is required in stored build data; offset zero counts as available. "
            "Patch day refuses automatic merge if any required ID is absent, including an ID absent from the previous build.", "",
            "| Feature | Required CDAL IDs | Offline result |", "|---|---|---|"]
    for feature, needed in {"Layout values and trace sites": LAYOUT_IDS, **FEATURE_IDS}.items():
        missing = [n for n in needed if not _satisfied(n)]
        out.append(f"| {feature} | " + ", ".join(f"`{n}`" for n in needed) + " | " +
                   ("missing: " + ", ".join(f"`{n}`" for n in missing) if missing else "IDs available") + " |")
    return out + [""]
