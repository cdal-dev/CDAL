# IDs from the mod port-readiness mapping (IDs 1900-1931)

These 32 IDs come from an offline review of the addresses that published Nexus mods use and that CDAL had no ID for. Each one was found in a mod's source or binary, checked against the game's own code, and then resolved again with `cdal resolve` on all eight builds CDAL knows: 2976, 3392, 3424, 3446, 3460, 3462, 3479 and 3527. Every signature is unique on every build and lands on the address the review recorded.

They are **address-only** IDs. None has a `prototype`, none is in a build's `checked_ids`, and none has been used in game. An ID gives you the address; it does not tell you the arguments, the owner of an object, the thread to call from or whether a write is safe. Read each ID's description in [ids.md](../reference/ids.md) before you use it, and keep the feature behind its own `require()`.

## Which mods they help

| IDs | What | Mods that use the address |
|---|---|---|
| 1900 | `GimmickInfoManager::sInstance` | Crimson Desert Enhanced (Inventory Editor) |
| 1901 | `UiPhaseManager::CurrentScreen` (0x2A on 2976, 0x32 later) | None in the mod list now |
| 1902, 1903 | `AppearanceBatchEntry::SlotTag` and `::Stride` (outer entry, +0xD8 and 0xF0) | Shiryu Tatoo, Gear Hider |
| 1904 | `UIGamePlayControlRootMiniMap` vtable | Waypoint Route |
| 1905 | `CameraPreset::ParseCharacterPivot` | Character Creator Anywhere |
| 1906 | `Unclassified::Copy64ByteBlocks` | Two Reasons (BodyPhysics), Instant Surgery |
| 1907 | `Unclassified::RiderBranchCheck` | Broomy, Speeder Bike |
| 1908 | `InventoryTransfer::ClientMoveItem` | Private Storage Master |
| 1909 | `ClientNet::OnRecvPacket` | Multiplayer Together |
| 1910 | `TrocTrNak::Slot2` | Character lock Bypass |
| 1911 | `GlobalVariableFloat` vtable | Fixed Zoom, Character Creator |
| 1912 | `GimmickEventHandlerData_SearchNearLevelGimmick` vtable | Pirate Hat HUD |
| 1913, 1914 | `NormalMovementMethod::UpdateMovementRecordCall` and the helper it calls | Broomy, Speeder Bike |
| 1915, 1925 | StageChartUIControl registration offset and owner slot | Private Storage Master |
| 1916-1918 | Client frame clock base, accumulator and `FieldTime::ClientClockBias` | Multiplayer Together, Waypoint Route, Longer Days |
| 1919 | `PhysicsQuery::WorldCastRay` | Telemetry |
| 1920 | `AK::SoundEngine::PostEventSharedDispatch` | Shared by the PostEvent IDs 1094 and 1095 |
| 1921-1923 | Difficulty-option condition vtable, its slot 1 and the dword it compares | A food-difficulty mod |
| 1924 | `Unclassified::CameraGuardTable` | CD Friendly HUD |

IDs 1926-1931 are not from a single mod. They map game systems that mods are likely to want next: the quest manager's published pointer slot (1926), the acknowledgement and request handlers for quest gauges, item transfers and skill-point refreshes (1927-1929), an animation frame event (1930) and the game's own audio-event wrapper (1931).

## Things to watch

- The client frame clock's accumulator sits at a different distance from its base on different builds (+8 on 2976, -8 on 3446, +16 elsewhere). Use ID 1917 for it; never compute it from ID 1916.
- `UiPhaseManager::CurrentScreen` is an offset: 0x2A on 2976 and 0x32 on later builds. Don't hardcode 0x32.
- `InventoryTransfer::ClientMoveItem` returns an error code, and zero means the request was sent, not that the item moved. `game.request.open_storage` stays unavailable.
- A name starting with `Unclassified::` means the review could not tie the function to a game class. The name may change before CDAL 1.0; use the C++ or C constant, which follows the rename.
- Six IDs are slots of RTTI vtables (1910, 1922 and 1927-1930), and 1926 is found through one. Their names say which slot; a vtable slot can point at a different method if the class changes.

## What the review did not add

The review also listed private hook sites (Live Transmog's record append, Pirate Hat's treasure and menu sites, Heroine of Pywel's skeleton rebuild, Broomy's blend update). Those belong in each mod's own [site pack](../guides/PACKS.md), not in CDAL. It also checked many mods' existing-ID choices. Those findings are notes for porting, not changes to existing IDs, except one: Trinity's source labels its two trust-setter patterns the wrong way round. Its SetNpc pattern finds ID 171 `Friendly::SetPetRecord` on 2976, and its SetPet pattern finds ID 170. The descriptions of 170 and 171 now say so.
