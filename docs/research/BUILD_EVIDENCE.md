# Per-build evidence for BSX gates and older-build repairs

This page keeps the offline evidence behind two maintainer steps: the fixed native contracts that BSX's data gates were converted from, compared build by build, and a repair of values on older builds. The procedures that use it are in [MAINTAINING.md](../maintainers/MAINTAINING.md): [Enabling BSX gates on a new build](../maintainers/MAINTAINING.md#enabling-bsx-gates-on-a-new-build) and [Adding a symbol](../maintainers/MAINTAINING.md#adding-a-symbol). Each table names the builds it was checked on; newer builds are compared on patch day by `audit --write-bsx-checks`, not by hand here.

## Constant-to-ID conversion

**Checked offline on all six read-only images:** each successful signature alternative agrees with the stored value, and every new ID has at least one successful signature on every image. Offsets and immediates are extracted from their native users; the two packet descriptors use native RIP-relative references with a kind-byte witness and RTTI constructor cross-check. No new game process was read or launched.

| ID | Name | 2976 value | Later five values |
|---|---|---|---|
| 760 | `UIGamePlayControl::Phase` | `0x26F` | `0x281` |
| 761 | `UIObject::Script` | `0xD8` | `0xE0` |
| 762 | `UIObjectData::Parent` | `0x58` | `0x70` |
| 763 | `ClientInputActorComponent::BlockFlags` | `0x168` | `0x178` |
| 764 | `ClientInputActorComponent::PlayerInputMode` | `0x5` | `0x8` |
| 765 | `ClientRequest::EquipPacketKind` | `0x86D` | `0x87B` |
| 766 | `ClientRequest::UnequipPacketKind` | `0x848` | `0x92F` |
| 767 | `ClientRequest::UseItemPacketKind` | `0xB27` | `0xBF4` |
| 768 | `ClientRequest::StatInputPacketKind` | `0x885` | `0xA05` |
| 769 | `TrocTrVaryStatCheatReq::Descriptor` | `0x6A720C0 (kind 0xa8f at +0xC)` | `per-build descriptor RVA (kind 0x916 at +0xC)` |
| 770 | `TrocTrUseItemReserveSlotReq::Descriptor` | `0x6A78DE0 (kind 0xad8 at +0xC)` | `per-build descriptor RVA (kind 0x847 at +0xC)` |
| 771 | `ClientRequest::UseByInfoPacketKind` | `0x8DD` | `0x9FF` |
| 772 | `TimeWrap::CooldownSeconds` | `0x1A8` | `0x1F8` |
| 773 | `TimeWrap::RequesterReturn` | `0x50B0ED` | `0x5BF80D / 0x5C009D / 0x5C010D / 0x5C0AED / 0x5C0AED` |
| 774 | `TimeWrap::ReceiverReturn` | `0x29CFE3B` | `0x2C47333 / 0x2C48AC3 / 0x2C4A413 / 0x2C4DD53 / 0x2C4E083` |

The existing IDs remain authoritative: 317 supplies the combat dead flag; 331/332 supply precipitation context members; 450-457, 195, 395 and 604 retain their existing offset contracts. No duplicate IDs are allocated. Sleep uses existing 582 plus 773/774 for its three caller return sites and verifies their preceding calls target 580. IDs 775-799 remain unused by this change.

## Instruction witnesses

All numbers below are RVAs. For 769/770 the site is the descriptor-reference instruction, not the descriptor itself; its value and kind are stored in the evidence. For 773/774 it is the post-call return site. Each instruction was decoded on each image.

| ID | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 | 3527 | 3576 |
|---|---|---|---|---|---|---|---|---|---|
| 760 | `0x3D3CD39` | `0x402C93A` | `0x402E1FA` | `0x402FAFA` | `0x403362A` | `0x4033C0A` | `0x4033B3A` | `0x403959A` | `0x403A4CA` |
| 761 | `0x3D3CD8B` | `0x402C979` | `0x402E239` | `0x402FB39` | `0x4033669` | `0x4033C49` | `0x4033B79` | `0x40395D9` | `0x403A509` |
| 762 | `0x3D3CD9C` | `0x402C991` | `0x402E251` | `0x402FB51` | `0x4033681` | `0x4033C61` | `0x4033B91` | `0x40395F1` | `0x403A521` |
| 763 | `0xA64573` | `0xB6ACB4` | `0xB6B4B4` | `0xB6B574` | `0xB6C504` | `0xB6C504` | `0xB6C4D4` | `0xB6D554` | `0xB6D974` |
| 764 | `0xA645AF` | `0xB6ACF9` | `0xB6B4F9` | `0xB6B5B9` | `0xB6C549` | `0xB6C549` | `0xB6C519` | `0xB6D599` | `0xB6D9B9` |
| 765 | `0xA44C59E` | `0x9FA8080` | `0xA11B554` | `0x9EA3E0F` | `0x9E41D75` | `0x9E7418F` | `0x9F8229F` | `0x9DD3601` | `0x9E2F97E` |
| 766 | `0xA44CD95` | `0x9FA820C` | `0xA11BF4D` | `0x9EA4B6B` | `0x9E422F5` | `0x9E743F5` | `0x9F85725` | `0x9DD3AD5` | `0x9E30325` |
| 767 | `0xA44E31D` | `0x9FAD811` | `0xA12101D` | `0x9EA65F0` | `0x9E42D40` | `0x9E76E21` | `0x9F85D99` | `0x9DD411D` | `0x9E336AF` |
| 768 | `0xA38C3A7` | `0x9F228AF` | `0xA085745` | `0x9E1ED68` | `0x9DC2334` | `0x9DD7218` | `0x9EE5635` | `0x9D5BA78` | `0x9DB1443` |
| 769 | `0x4D518E0` | `0x50C25D0` | `0x50C4260` | `0x50C5E90` | `0x50CA190` | `0x50CA7F0` | `0x50CA700` | `0x50D0EC0` | `0x50D2120` |
| 770 | `0x4D56B90` | `0x50CA8D0` | `0x50CC560` | `0x50CE190` | `0x50D2570` | `0x50D2BD0` | `0x50D2AE0` | `0x50D92A0` | `0x50DA500` |
| 771 | `0xBB7E81` | `0xCD9C91` | `0xCDA491` | `0xCDA551` | `0xCDB991` | `0xCDB991` | `0xCDB961` | `0xCDCA01` | `0xCDCE21` |
| 772 | `0x17E6AF2` | `0x191D022` | `0x191E282` | `0x191EE52` | `0x1921F62` | `0x1921F62` | `0x1921F12` | `0x19236C2` | `0x1924302` |
| 773 | `0x50B0ED` | `0x5BF80D` | `0x5C009D` | `0x5C010D` | `0x5C0AED` | `0x5C0AED` | `0x5C0AED` | `0x5C141D` | `0x5C1A7D` |
| 774 | `0x29CFE3B` | `0x2C47333` | `0x2C48AC3` | `0x2C4A413` | `0x2C4DD53` | `0x2C4E083` | `0x2C4E033` | `0x2C53823` | `0x2C54493` |

The 3460 ID-766 witness is `mov ecx,288E1C; xor ecx,dword[10F35F54]`, producing `92F`; the terminal `read xor32` recipe checks this instruction pair and reads both operands. On 1.0.0.3479 some typed builders load the kind as `mov ecx,[rip+disp32]; sub ecx,imm32` instead (ID 768: `mov ecx,[0xB86B088]` = 0x48082CC5, `sub ecx,0x480822C0`, giving 0xA05); the terminal `read sub32` recipe checks that pair the same way. When a packet-kind ID breaks on a new build, disassemble the header store's `ecx` source: a plain `B9 imm32` takes `read u32 1`, the xor pair `read xor32`, the sub pair `read sub32`. Any other form needs a new terminal op, not a guessed value. Other builds use the plain immediate before the packet header store. Descriptor IDs 769/770 are data IDs because the observed cheat/reserve kinds are descriptor fields rather than the ordinary typed-builder immediates. The trace copies only their checked u16 field.

Shape witnesses at existing ID sites (2976 versus later layouts) are checked with `cdal_read_original`, preserving compatibility with CDAL-owned patches:

- Camera ID 186 + 1: `4C 89 65 F0 48 8D 4D F0` versus `4C 89 74 24 50 48 8D 4C 24 50` (frame-pointer versus stack local).
- Co-save ID 368 + 0x24: `00 4C 8B FA 4C 8B E9` versus `4C 8B E2 4C 8B E9` (record R15 versus R12, handler R13). The leading old byte is the final stack-allocation operand byte.
- WORLD_READY trace ID 247: `48 8B 87 D0 00 00 00` versus `49 8B 85 D0 00 00 00` (manager RDI versus R13). On 1.0.0.3663 the field moved: `49 8B 85 C0 01 00 00` (still R13).

| Shape ID | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 | 3527 | 3576 |
|---|---|---|---|---|---|---|---|---|---|
| 186 | `0xc2740f` | `0xd566a0` | `0xd56ea0` | `0xd56f60` | `0xd583a0` | `0xd583a0` | `0xd58370` | `0xd59360` | `0xd59780` |
| 368 | `0x23571f4` | `0x2540704` | `0x2541994` | `0x2542b44` | `0x25462c4` | `0x25465d4` | `0x2546584` | `0x254a2b4` | `0x254b084` |
| 247 | `0x77a17a` | `0x85440f` | `0x854c3f` | `0x854c6f` | `0x85560f` | `0x85560f` | `0x85560f` | `0x8563df` | `0x85662f` |

Unknown bytes refuse the feature. These witnesses establish the observed register/operand shape, not ownership, calling-thread safety or game/provider compatibility. The checked source signatures, values and generated catalog are shipped; local disassembly and per-alternative results are in `.work/research/d12-datagates/`.

## Build 3479 comparison

**Checked offline** against 1.0.0.3462, both EXEs read only: 3462 SHA-256 `2c98b00e8922f14ac1937b5ac996956c7b9ca2d0fbcb0049dc0436321a09dd77`; 3479 SHA-256 `df531a585bf84ceb47779304cc8b3caaf976aea88424c32605885623cd4519c7`, PE timestamp / image size `6AE6E3E8 / 14073000` as in `db/builds`.

1. **Required IDs:** every BSX layout, event and feature requirement has a stored 3479 value (`bsx_events.missing_required` is empty). Every signature alternative was resolved again on both images: each ID has exactly one successful alternative per image and it gives the stored value.
2. **Fixed contracts:** all 45 rows of the [3462 baseline table](#historical-3462-fixed-contract-baseline) were disassembled at their 3479 sites and are unchanged. Where bodies differ, the differences are protector junk or constants the protector loads from its own tables; each such constant was computed from the file and equals the 3462 value (for example `0x1B0`, `0x18`, `0x1FE` and the 768 packet kind `[0xB86B088] - 0x480822C0 = 0xA05`). Reason value 4 in the gameplay-component row is present at the matching sites, but its meaning is inferred, as on 3462.
3. **Shape witnesses:** camera 186 + 1, co-save 368 + 0x24 and WORLD_READY trace 247 carry the later-layout bytes listed above; the 3479 column of the shape table has the sites.
4. **IDs 760-774:** each stored 3479 value decodes from the witness instruction in the 3479 column above. The calls before return sites 773 (`0x5C0AED`) and 774 (`0x2C4E033`) and before condition return 582 (`0x2475288`) all target ID 580 at `0x1921E80`.
5. **Checked contracts 41 and 387:** patch day held both for review because their code changed. In both, the only differences are protector noise: in `SaveGame::LoadSlot` (entry thunk `0x9B1BB0`, body `0x9702540`) a dead `mov rdx, [rip+x]` became `and [rip+x], edx` into the code section, and the epilogue's `lea r11, [rsp+0x1B0]` became `mov ebx, [0x8CC8AA0]; xor ebx, 0x6024A53B; lea r11, [rsp+rbx]` (`0x6024A48B ^ 0x6024A53B = 0x1B0`). In `ClientStatusActorComponent::HandleDeadNotification` (`0x902D160`) a dead `xor ecx, [rip+x]` became `sub qword [rip+x], imm`, and `lea rbx, [rsi+0x18]` lost its hidden-constant form. Arguments, the stack inputs at entry RSP+0x28/+0x30/+0x38 and the result registers are unchanged. Both were added to the build's `checked_ids`. `cdal audit` recognises these rewrites itself from this change on ([The value audit](../maintainers/MAINTAINING.md#the-value-audit)).

No ID, signature or BSX source changed for 3479; the data gates admit it from the database alone. The self-test checker's historical packet-kind table gained 3479. Gameplay, thread and timing behaviour on 3479 remain **untested in game**.

## Builds 3527 and 3576 comparison

**Checked offline** in a chain, 3479 against 3527 and 3527 against 3576, all three EXEs read only: 3479 SHA-256 `df531a585bf84ceb47779304cc8b3caaf976aea88424c32605885623cd4519c7`; 3527 SHA-256 `dc4237f21d6ce1e49f8e5d6fa89bf803fbbe6549123078efdc393265c7bf6841`, PE timestamp / image size `6AEA07A6 / 13EB2000`; 3576 SHA-256 `c94ad6c3ea54970a6d2da7a2719753210a7728a91698ed3405dd9125470ed98f`, `6AED2E85 / 13CC4000`, both as in `db/builds`. No game process was read or launched.

Patch day had held `ClientEquipment::Equip` (34), `SaveGame::LoadSlot` (41), `ClientAttackActorComponent::HandleTargetResult` (381) and `ClientStatusActorComponent::HandleDeadNotification` (387) for review on 3527, because their masked code changed, and could not carry them to 3576 for the same reason. Without them in `checked_ids`, EQUIP_AFTER (18), SAVE_LOAD_AFTER (17), HIT (26), DEATH (27), REVIVE (28) and Lua `hit`/`death`/`revive` refused on both builds.

1. **Required IDs:** every BSX layout, event and feature requirement has a stored value on both builds (`bsx_events.missing_required` is empty).
2. **Changed code, compared instruction by instruction** with the protector's noise taken out ([The value audit](../maintainers/MAINTAINING.md#the-value-audit)). Of the 141 IDs BSX's sources and requirement lists name, 3527 changed only 34, 188, 458 and 459 beyond that noise, and 3576 changed none:
   - **41** (entry thunk `0x9B2930` / `0x9B2B80`, body `0x9598EB0` / `0x9648360`): a junk store through a pointer into the code section (`lea rdx, [rip+x]; sub word [rdx], 0x4C95` on 3527, `...; mov byte [rdx], 0x2F` on 3576), `cmp r9d, -1` encoded with a 32-bit immediate on 3527, and on 3576 the epilogue's `lea r11, [rsp+0x1B0]` hidden as `mov esi, 0x48241E39; sub esi, [0xB9B898D]; lea r11, [rsp+rsi]` (`0x48241E39 - 0x48241C89 = 0x1B0`).
   - **381** (`0x4F5E60` / `0x4F64C0`): only the switch on the result kind moved. The jump table after the function is indexed by its RVA, and its seven cases land at the same offsets from the function's start (`+0x8E` four times, `+0x85`, `+0x8E` twice) on 3479, 3527 and 3576.
   - **387** (`0x8EF2890` / `0x8F65BF0`): on 3527 `lea r8, [rbp+0x77]` is hidden as `mov ecx, 0xAF7A752A; add ecx, [0x11ED27E0]; lea r8, [rbp+rcx]` (`0xAF7A752A + 0x50858B4D = 0x77` in 32 bits), and 3576 has the plain form again.
   - **34** (`0xA8DC60` / `0xA8E070`): the entry, the four register arguments, the u16 fifth argument read at entry RSP+0x28 (`[rbp+0x77]`, `0xA8DFA6` on 3527), the result-pointer writes through R14 and the returns are unchanged. The one real difference is inside the function: after the ItemInfo row lookup it calls at `0xA8DD1A` (the lazy definition-table lookup that reads table +8 and +0x58, IDs 450/451), it reads the row's u16 list from +0x1F8 / +0x200 instead of +0x1F0 / +0x1F8. ItemInfo rows grew by 8 bytes before that member on 3527, as `ItemInfo::CooldownTripletStorage` (1544, `0x1D8 -> 0x1E0`) shows. BSX and Lua read no ItemInfo member past the key (452, +8) and name (457, +0), so the after-event contract is unchanged. 3527 to 3576 is protector noise only.
   - **188** (`ClientEquipSlotActorComponent::RemoveSlot`, the UNEQUIP_APPLIED site): the same ItemInfo shift (`cmp qword [rax+0x1A0], 0` became `+0x1A8`), plus dead loads. Its four arguments, the saved tag and bool and the 0xD0 record stride are unchanged; on 3576 the stride is `mov edx, [g]; xor edx, K; imul rdx, rax`, which computes `0xD0`.
   - **458** `ActorEquipment::RequestUnequipItem` (Lua `game.request.unequip`): `mov edx, 1` hidden as `mov edx, [0xB0FE190]; xor edx, 0x50F0001` before `lock cmpxchg`, nothing else. **459** `Inventory::GetBucketForItemRow`: the same ItemInfo shift (+0x1B0 to +0x1B8, +0x240 to +0x248) inside the native function Lua calls; its arguments and result are unchanged.
3. **Shape witnesses:** camera 186 + 1, co-save 368 + 0x24 and WORLD_READY trace 247 carry the later-layout bytes on both builds; the 3527 and 3576 columns of the shape table have the sites.
4. **IDs 760-774:** each stored value decodes from the witness instruction in the 3527 and 3576 columns above. Descriptors 769/770 still carry kinds `0x916` and `0x847` at +0xC. The calls before return sites 773, 774 and condition return 582 all target ID 580 (`0x1923630` on 3527, `0x1924270` on 3576).
5. **Vtables:** `pa::ClientNormalInGameActor`, `ClientChildOnlyInGameActor` and `ServerChildOnlyInGameActor` (307, 6, 203) gained one slot on 3527, inserted near slot 0x79 (byte offset 0x3C8). BSX and Lua use these vtables only for identity comparison, never a slot, so nothing changes for them.

All four contracts were added to the `checked_ids` of 3527 and 3576: 41, 381 and 387 by `audit --write-bsx-checks` once the audit recognised the forms above, 34 on 3527 by hand after the comparison in step 2 (then carried to 3576 by the audit). No ID, signature or BSX source changed. Gameplay, thread and timing behaviour on 3527 and 3576 remain **untested in game**.

## Build 3663: loading layout moved

Game update 2.05 (1.0.0.3663) moved the loading manager's fields and inserted a loading state, so BSX's completion code could not keep these as compiled constants. **Checked offline** by comparing 3576 and 3663 instruction pairs (a report-only Codex pass, then reviewed); no game was run. RVAs are relative to the image base.

| Contract | 3576 | 3663 | Where it is now |
|---|---|---|---|
| Loading progress byte | `+0x15C` (`0x8565ED mov byte [r13+0x15C],0x18`) | `+0x24C` (`0x883070 mov byte [r13+0x24C],0x19`) | ID 248 |
| Terminal progress value | `0x18` (Finish `0x859754`) | `0x19` (Finish `0x8865E4`); Update writes `0x18` at `0x883003` on the way and `0x19` at `0x883070` | new ID 775 |
| Blocking actor count | `+0x230` (`0x85C7E2`) | `+0x288` (`0x889682`) | ID 249 |
| Loading actor manager | `+0xB8` (`0x855C8E`) | `+0x1A8` (`0x8825EE`) | new ID 776 |
| Camera script | `+0x340` (`0xD590E8`) | `+0x370` (`0xD91F68`) | new ID 777 |
| Manager stage | `+0x1DD` (`0x854C07`) | `+0x18` (`0x88139B`) | ID 200 (data only) |
| Finish callbacks / auxiliary pointer | `+0x70 / +0xD0` | `+0x130 / +0x1C0` | ID 247 shape witness and descriptions |

Unchanged on both builds: queued progress `1` (`0x854C29` / `0x8813B7`), local actor `+0x50`, save receiver `+0x58`, key `+0xC90`, argument `+0xCA4`, save request `RSP+0x50` (on 3663 hidden as `mov ecx,0x3148CF81; sub ecx,[rip+x]; lea rdx,[rsp+rcx]`, which computes `0x50`), field result `RSP+0xE0`, UI callbacks `+0x128 / +0x130` with stride 16, UI object data `+0xA0`, camera actor guards `+0xC2 / +0xCF` and camera actor slot `RSP+0x58`.

IDs 775-777 store the constants BSX compiled in before they existed on every earlier build (`0x18`, `0xB8`, `0x340`), so nothing changes there. Their signatures, and the second signature of ID 248, are unique once on 3576 and 3663.

**Not yet compared** for 3663, so BSX stays off there until the rows are checked and every BSX-required ID is stored: the world, player and equipment paths, the reason array, the equipment record layout, the UI phase values and callback entry fields, the camera validity slot, the completion-property value offset (ID 395) and the other rows of the baseline table below. Gameplay on 3663 is **untested in game**.

## Build 3732 prototype comparison

**Checked offline on 2026-11-20** by two independent runs that compared 1.0.0.3576 (memory dump) with the 1.0.0.3732 executable: one run diffed the masked instructions of each function, the other tracked entry RSP through each prologue over the function's `.pdata` range. The patch-day audit had held 34, 35, 39, 126 and 391 because their code changed. Both runs found the same argument registers, stack arguments and return value on both builds, so the five are in 3732's `checked_ids`. 1.0.0.3663 is not compared yet (no image in that session), so its list stays as it was.

| ID | 3576 | 3732 | Entry and stack | Return |
|---|---|---|---|---|
| 34 `ClientEquipment::Equip` | `0xA8E070` | `0xAC4270` | RCX `0xAC429F`, RDX `0xAC429C`, R8W `0xAC4298`, R9W spilled `0xAC4275`; slot tag at entry `+0x28` read at `0xAC4563` | `mov rax,rsi` `0xAC47F6` (RDX) |
| 35 `ClientEquipment::Unequip` | `0xA91890` | `0xAC7C50` | RCX/RDX/R8W to home slots `0xAC7C50`..`0xAC7C5B`; no stack argument | `mov rax,r12` `0xAC80A0` (RDX, reloaded at `0xAC7ECF`) |
| 39 `LoadingManager::QueueRequest` | `0x854B40` | `0x881A10` | RDX `0x881A2C`, RCX `0x881A2F`; no stack argument | void |
| 126 `UsableItem::Use` | `0xAC8080` | `0xAFE6C0` | RCX `0xAFE6F1`, RDX `0xAFE6EE`, R8 `0xAFE6EB`, R9W `0xAFE6E7`; stack `+0x28` `0xAFE733`, `+0x30` `0xAFE7CA`, `+0x38` `0xAFE7B6`, `+0x40` `0xAFE7A4` | `mov rax,r15` `0xAFEA0A` (RDX) |
| 391 `ClientStatusActorComponent::Revive` | `0x6EF1C0` | `0x71AC30` | RDX `0x71AC52`, RCX `0x71AC55`; R8 overwritten before use (`0x71AC6A`); dead byte `+0x293` on both | `mov rax,r14` `0x71AF43` (RDX) |

Internal changes only: register allocation; table lookups inside 126 now pass the row u16 by pointer ([PF-006](../pitfalls/README.md#pf-006-table-lookups-changed-their-calling-convention)); 391 passes a zero second argument to one callee; 39 writes the manager stage at `+0x18` (ID 200's 2.05 value). Both runs also found that 34 uses entry `+0x30`, the slot after its fifth argument, as a scratch out-value on both builds ([PF-039](../pitfalls/README.md#pf-039-equip-writes-to-the-stack-slot-after-its-fifth-argument)).

## Historical 3462 fixed-contract baseline

Before the data-gate conversion, the 3462 update checked the following fixed native layouts. For **1.0.0.3462**, the following operands, call boundaries and data were **checked offline** against 1.0.0.3460. Both EXEs were read only; PE timestamps/image sizes match `db/builds`: `6AE58024 / 13EE0000` and `6AE5F627 / 13E7F000`. SHA-256: 3460 `4e38ce1d8fe98eee7be0e26026a1d24ea6a17e80aa88e906b5f3ed553af11f63`; 3462 `2c98b00e8922f14ac1937b5ac996956c7b9ca2d0fbcb0049dc0436321a09dd77`.

All 124 distinct catalog references in BSX production code, Lua includes and self-test observers have 3462 values. The 51 referenced offset signatures were resolved again on **both** images and equal the database, including available zero offsets 457/541. That earlier update made no ID or database entry changes. The fixed game contracts below are the remaining literals or expectations, including literals that duplicate an existing offset ID. Sizes, offsets and sites are hexadecimal unless explicitly decimal. The raw disassembly, ID/offset checks and helper probes are retained locally in `.work/research/d12-gates3462/`; they are review artifacts, not runtime dependencies. A site pair is **3460 -> 3462 RVA**; one site means the same RVA on both. Related constants share a row so that their native path is visible.

| Consumer / fixed contract | 3460 value | 3462 value | Checked native site / ID path |
|---|---|---|---|
| Completion world manager / user / actor components / equipment | `30 / 58 / 68 / 38` | same | IDs 193/191/195/196 instruction witnesses `3EB1EF / 99D77B / 5BD921 / 5BD936` |
| Component owner; actor input component | `8; 1B0` | same | ID 182 owner `9903766 -> 9941106`; actor-components path `3AF91D..3AF921`, with ID 185's input receiver |
| Gameplay component; reason array/count/stride; loading reasons | `1C0; 20/28/4; 4,B` | same | ID 412 `B6C183..B6C1D0`; reads the reason byte at `[array+index*4]` |
| Equipment array/count/capacity; record stride | `8/10/14; D0` | same | ID 101 `A8EAA2..A8EAAC`; ID 187 insertion callee `CB3CEE0 -> CB14650`, count/capacity at `CB3CF76 -> CB146E6` |
| Equipment tag / row / signed amount / opaque first word | `C8 / 8 / 10 / 0` | same | ID 101 traversal; ID 541 witness `A8E597` and equipment branch `A8E5A9..A8E5FC` |
| Loading progress / blocks; terminal progress / empty blocks | `15C / 230; 18 / 0` | same | ID 180 `854D14 / 8555CD`; IDs 248/249 instruction witnesses; terminal finish `8586A0` (245) |
| Loading actor manager / local actor | `B8 / 50` | same | ID 180 `854C6E / 854C75` |
| Loading queued state / completion-property true | `1 / 1` | same | ID 39 `853A89`; ID 245 `8586E8..8586F9` publishes true, including a zero finish result |
| Save receiver manager / key / argument | `58 / C90 / CA4` | same | ID 41 body `955F5A0 -> 96506E0`; queue setup `955F648..955F695 -> 9650788..96507DC` (181) |
| Save mid-site receiver / request stack; field-entry actor / result stack | `RBX / RSP+50; RDI / RSP+E0` | same | IDs 181/182 `955F695 -> 96507DC`, `9903860 -> 994120B`; field result test `990381C -> 99411C7` |
| UI phase offset / open, closed values / control register | `281 / 0,3 / RBX` | same | IDs 183/184 `4033782 -> 4033D62`, `4033CDD -> 40342BD` |
| UI callbacks pointer/count; entry stride/object/enabled | `128/130; 10/0/8` | same | ID 183 enclosing traversal `4033642 -> 4033C22`; increment `40336B9 -> 4033C99` |
| UI object data / script / data parent; legacy invalid-object branch | `A0 / E0 / 70; absent` | same | ID 183 calls script lookup `41D6620 -> 41D6C00`; native loop loads these three members |
| Input block / active mode / receiver registers | `178 / BL=8 / RDI` | same | ID 185 `B6C504 / B6C549 / B6C54C`; flags are cleared/tested natively |
| Camera script; actor guard bytes; actor/valid stack slots | `340; C2/CF; RSP+58/+60` | same | ID 186 enclosing body `D57D08..D57D60`, mid-site `D5839F`; camera receiver remains RDI |
| Completion insert/remove ABI and success | 187: 4 args (pointer/pointer/pointer/u16); 188: 4 args (pointer/pointer/u16/u8); returned i32 pointer, 0 success | same | ID 187 `CAF0900 -> CAC7FD0`; ID 188 `97CBCE0 -> 98127F0`, tag and bool saved at `97CBD03/97CBCFF -> 9812813/981280F` |
| After-event arities, IDs 41/34/35/39/101/126/58/80 | `4/5/3/2/4/8/2/2` | same | Entry pairs in [BSX after events](../../bsx/EVENTS.md#after-call-events-api-3); 41 body above, 58 `33FD4B0 -> 33FD850`, others unchanged |
| After-event stack and return contracts | 34: u16 `+28`; 126: u16/u64/u16/pointer `+28/+30/+38/+40`; result pointers, Movie AL, queue/battle no interpreted result | same | ID 34 stack read `A8D026`; ID 126 `AC69E8/AC6A7A/AC6A66/AC6A54`; native entry RSP, not hook-local scratch |
| Combat owner / actor lock / release slot and mode | `8 / 8 / 20, DL=1` | same | ID 381 owner `4F561D`; ID 319 acquisition `3E3B00`; native release in ID 186 `D57F40` |
| Combat copied result attacker/skill fields | u32 `0 / 20` | same | ID 381 `4F5621 / 4F56C9` |
| Combat offset expectations and hook arguments | key `60`, dead `293`; HIT 2 args, DEATH 7, REVIVE 3 | same | IDs 306/317 signatures; 387 `8E75470 -> 8FD9270` preserves entry stack `+28/+30/+38`; 391 `6EE230` |
| Co-save root/name external-string pointers; array count/stride | `108 / 88; 8 / 8` | same | ID 440 `2547162 -> 2547472`, `2546EF4 -> 2547204`, `2546E8A -> 254719A`, `254726A -> 254757A` |
| Co-save publish registers / queued-load receiver | `R13=handler, R12=record, AL=result; RBX` | same | ID 368 prologue `25462C4 -> 25465D4`; 379 `254699B -> 2546CAB`; 181 above |
| Co-save native ABI | 365: 5 args, options at entry `+28`, u32 result pointer; 368/370: 2 args, AL; 440: 3 args, AL | same | 365 `19ADE10`; 368 `25462A0 -> 25465B0`; 370 `2545EE0 -> 25461F0`; 440 `2546E60 -> 2547170` |
| Lua request actor type / kind / component owner | `88 / +1 == 1 / 8` | same | ID 280 `5BD921..5BD936`; ID 45 `22EE540`; component owner checked above |
| Inventory bucket slots / external tag / pointer-array stride | `0 / 10 / 8` | same | ID 46 `22F43B0 -> 22F46C0`; ID 540 comparison `22F43D3 -> 22F46E3` |
| Request inventory stride / row / amount / ItemNo / empty row | `C8 / 8 / 10 / 0 / FFFF` | same | IDs 46/119 and offset signatures 209/264/265/541; constructor `25FA0A0 -> 25FA3B0` |
| Native item prefix / allocated view / view inventory index | `C8 / D0 / CA` | same | IDs 119/121/122 constructors, copy and cleanup; ID 280 index read `5BDA40`; Lua owns only prefix construction and the checked index suffix |
| Lua equip / unequip / item-use packet kinds | `87B / 92F / BF4` | same | ID 34 -> builder `CDABB0` -> `9E41D75 -> 9E7418F`; ID 35 -> `CDAFA0` -> `9E422F5 -> 9E743F5`; ID 126 -> `CDB500` -> `9E42D40 -> 9E76E21` |
| Item-use arguments / auxiliary output | amount 1, selector `FFFF`, 4-byte diagnostic with byte 0 = 0 and u16 at +2 = `FFFF` (host also zeros padding) | same | ID 126's native caller `AC6E4B` and validator called at `AC6A9E` (`22FD010 -> 22FD320`); eight-argument contract above |
| Definition cache pointer stride / string-holder first pointer / vptr | `8 / 0 / 0` | same | ID 290 `3DD440`; ID 457 witness `1014227..101422A`; IDs 450/451 cached-row reads |
| Time copied buffer (host bound) / decoded day,hour,minute,second,ms,weekday | `20 / 0,4,8,C,10,14` | same | ID 320 `2293500..22935F4`; weekday modulo 7, decimal limits 24/60/60/1000 |
| Player copied buffer (host bound) / packed record | `78 / 2C` | same | ID 310 `5ABEF0..5ABFAD` consumes the two records, inline relative frame via ID 511; `78` is the guarded host copy span, not a claimed native sizeof |
| Packed scale / quaternion / XYZ / signed X,Z cells | float32 `0,4,8 / C,10,14,18 / 1C,20,24`; int16 `28,2A` | same | ID 310 copies; conversion `5C4520` and quaternion helper `592980`; no external parent pointer |
| Packed sector multiplier; camera copied XYZ size | decimal `1000.0`; 3 float32 = `C` bytes | same | Conversion operand `5C455F`, float64 data `6139040 -> 6139FA8`; ID 513 store `3BC5FD4 -> 3BC6394` |
| Precipitation context expectations / getter ABI | manager `E0`, weather `F70`; RCX input, XMM0 float, caller-live R11 | same | IDs 331/332; getters 141/142 `40BB7B0/40BB860 -> 40BBD90/40BBE40`; paired calls `4BA651/4BA662` and R11 use `4BA670` |
| Lua field-time extra fields / dust base | snapshot day-mod-seven `14`, u16 progress multiplier `16`; climate sum operands `138 / 1AC` | same | ID 225 and getter 136's multiplier/decoder path; IDs 1330/1331 from the two ID-143 operand instructions. Compare the client realm load, decoder/store and dust addition as well as the operands (`bsx/lua/READS_CONTRACT.md`). |
| Overlay indirect-call encoding / header / descriptor size | `FF 15 rel32`, 6 bytes; `10 / 90` bytes | same | ID 76 `4236737 -> 4236D17`, enclosing constructors `4236670 -> 4236C50` |
| Overlay type / pNext / present callback / callback context / enabled / flags / frameID | `20002 / +8=null / +18=null / +30=RCX / +38 bool / +70 / +88` | same | ID 76 constructor writes; 3462 `4236C7B..4236D17`. Pinned header checks agree; provider version/composition remain unknown |
| Request trace context byte-count/packet; descriptor mode | `10/18; 1C` | same | ID 347 `2C39870 -> 2C39BA0`, ID 348 `2BE1220 -> 2BE1550`; ID 340 mode compare `29A7D86 -> 29A80B6` |
| Request packet header kind/routing/payload length/payload | u16 `0`, u8 `2`, u16 `3`, bytes `5` | same | ID 415 builder `9DC2210 -> 9DD7100`; typed builders and receiver 347/348 parsers |
| Trace input/cheat/use payload lengths and copied fields | decimal `16/15/38` (total `21/20/43`); input `5:u32,9:u32,D:i64`; cheat `5:u32,9:u32,D:u8,E:i32,12:u8,13:u8`; use `5:u32,9:u64,11:u32,15:u16,17:u16,19:u64,21:u32,25:u8,26:u32,2A:u8` | same | IDs 348/347/342 receive/parser paths, builder 415 and ID-126 use builder; remaining two kinds stay header-only |
| Trace kinds input / cheat / use / reserve / by-info | `A05 / 916 / BF4 / 847 / 9FF` | same | Descriptor data (kind at `+C`) `6EA5F70/6EA8A30/6EAEA60/6EAFD80/6EAEAF0 -> 6EA6F70/6EA9A30/6EAFA60/6EB0D80/6EAFAF0`; RTTI constructor stores link receiver vtables, IDs 348/347/342 |
| Trace ABI forwarding / WORLD_READY broadcast register | 335: 7 args; 340: 6; 347/348: 3; 10: 11; 126: 8; ID 247 manager R13 | same | Required ID entries and stack reads; broadcast at `85560F`; no new return interpretation |
| Sleep core / decision / condition,requester,receiver return RVAs | `1921ED0 / 1921F69 / 2474FC8,5C0AED,2C4DD53` | `1921ED0 / 1921F69 / 24752D8,5C0AED,2C4E083` | IDs 580-582; all three preceding `E8 rel32` calls target 580 on both builds |
| Sleep owner / cooldown / sampled registers / decision bytes | `8 / 1F8 / RBX=component,CF,RDX / 48 8B 4C 24 50 B2 01 48 8B 01 73 10` | same | ID 581 minus 7: `48 3B 93 F8 01 00 00`; unlock virtual `20`, mode 1, native AL preserved |

The 3460 unequip kind is encoded as `288E1C XOR dword[10F35F54] = 92F`; the 3462 builder uses the immediate `92F`. Protector arithmetic, padding and relocated callees were inspected separately where complete instruction streams differ. Relative-address masking alone does not establish callee identity. The sleep caller table is the only fixed per-build table here needing new addresses; none of these features needs a 3462-specific exclusion.

Host limits (copy budgets, queue capacities, timeouts, numerical tolerance and validation bounds) are not game-layout constants and remain unchanged. WORLD_READY's title exclusion (stage 2 from the supplied 3460 trace, not a newly established 3462 title identity) and witness correlation, native thread/lifetime semantics, atomicity of copied reads and successful game actions remain **inferred or untested in game**. The existing default-off combat, WORLD_READY, co-save, precipitation and overlay switches remain required. `game.stats.add`, arbitrary-actor/scope queries, storage opening and unavailable policies still refuse.

## Older-build gap review

The stored values below were resolved offline from the supplied 2976 and 3392 memory images. They do not establish a new Lua call, prototype, runtime timing guarantee or in-game pass. The existing signatures were retained.

| ID | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---:|---|---|---|---|---|---|---|
| 226 | `0x17E23D0` | `0x1916000` | `0x1917260` | `0x1917E30` | `0x191AF40` | `0x191AF40` | `0x191AEF0` |
| 460 | `0x13FEA90` | `0x15DB420` | `0x15DC550` | `0x15DD100` | `0x15E0210` | `0x15E0210` | `0x15E01C0` |
| 461 | `0x6CD9C18` | `0x7119038` | `0x711AE78` | `0x711DE78` | `0x71220B8` | `0x7123078` | `0x7123078` |
| 813 | `0x141F4C0` | `0x15FC6F0` | `0x15FD820` | `0x15FE3D0` | `0x16014E0` | `0x16014E0` | `0x1601490` |
| 814 | `0x1508740` | `0x170C5F0` | `0x170D720` | `0x170E2D0` | `0x17113E0` | `0x17113E0` | `0x1711390` |
| 815 | `0xCF41370` | `0xBD1A7D0` | `0xBE434C0` | `0xBCC2740` | `0xBB89CD0` | `0xBB9F470` | `0xBBF49E0` |
| 819 | `0x1512220` | `0x1719F00` | `0x171B030` | `0x171BBE0` | `0x171ECF0` | `0x171ECF0` | `0x171ECA0` |
| 820 | `0x152FA00` | `0x1738570` | `0x17396A0` | `0x173A250` | `0x173D360` | `0x173D360` | `0x173D310` |

To review the repair:

1. Check each added signature against each image and compare every successful unique result with the table. The ID-226, 460, 461 and 813 signatures each resolve uniquely on all seven; step 4 describes the newer alternatives. For a resolve that writes build data, use a database copy and carry back only the missing entries; resolving clears checked-ID approvals in that copy.
2. For 460 and 461, follow the registration of global identifier `0xE45A4B78` to its value member and the reads in the task-pool initializer. On 2976 the value read is at `0x13FF3DA`; on 3392 it is at `0x15DBCF6`. Both paths test an override, compare the physical-core result with six, and choose the native sizing path. The initializer entry is the enclosing function, not the global read.
3. For 813, follow the unique common caller to the reader. On 2976 the reader takes RCX/RDX, reads through virtual slot +8 and uses a native allocation; later builds use slot +0x28 and a small stack buffer. See [the reader guide](INVENTORY_DYE.md#definition-readers-813-814-819-820) for the output and layout differences.
4. For 814/815/819/820, resolve **each alternative** on each of the seven images, and compare every successful result with the table. The added alternatives resolve uniquely on 2976; the existing alternatives resolve uniquely on each later image. The added 814 and 815 alternatives fail their `expect` guards or do not match on later images; the added 819 and 820 alternatives do not match there. No single new signature was found that resolves all seven. Together the retained and added alternatives resolve each ID on every image without disagreement. On 2976, 814's consecutive list reads at `0x15087F4` lead back to its guarded entry; 815's bucket-writer call at `0xF48C7DF` goes through the `0x1AAFD70` jump thunk to the body. The dye constructor at `0x7C3179` leads to 819; its guarded call at `0x151228B` leads to 820. The output members and reader vtable slot differ as described in [the inventory guide](INVENTORY_DYE.md#definition-readers-813-814-819-820). On 3479, the 815 comparison at `0xBBF4A60` subtracts the dword at `0x837E118` from its immediate to obtain zero before comparing the second list count; do not mistake those mutated instructions for a different list layout.
5. For 350, follow `pa::IngameStringLoadAsync` vtable slot +8 through the entry jump. The third return entry is `0x9E30D89` on 2976 and `0x9B0F7C9` on 3392, at `+0x19` in each bridge. In the protected data, its pointer appears at `0x1696ED48` and `0x13941CE0`, respectively, 14 bytes after the `0x3E8` constant; the four return pointers occur in the same order as on the live-traced 3462 bridge. Check the nearby bytecode as well as the imports: neither the image address of the Sleep IAT slot nor its resolved pointer appears in those local bytecode ranges on the two dumps. A later literal points to zero-filled image data (`0x6CFC6E8` / `0x713D7A8`); its opcode and role have not been decoded, so it does not identify a call target. The third return jumps into obfuscated code, and this review could neither establish nor rule out `Sleep`. Leave 350 absent on both builds until the target is traced. An existing signature can still produce a **scanned** candidate there; it does not prove the Sleep-return contract or make the candidate safe to use.
6. For 226, follow the shared caller into `ObjectRefList::FindOrNearby` and compare the same owner/id/key/output argument positions. The 2976 body reads table entries/count at +0x20/+0x28 with 0xD8-byte entries, key +0x38, radius +0x64 and positions +0x84/+0x88/+0x8C; later bodies use +0x58/+0x60, stride 0xD0, key +0x28, radius +0x34 and positions +0x74/+0x78/+0x7C. Do not transplant the later struct layout to 2976. The 2976 table getter at `0x4A2630` takes a pointer in RCX, so it does not satisfy the later by-value EDX contract of ID 227; 227 remains absent there.

The old 115/139/170/171 contracts are incompatible with their later replacements. Other unresolved values remain absent until their own identity and an unambiguous signature are established. The four added 2976 inventory/dye entries do not establish ownership, calling-thread safety or a Lua API.

## Build 1.0.0.3840 (2.06.00) offline comparison and PF-074 verification

**Checked offline on 2026-11-28** against `1.0.0.3576` and `1.0.0.3732` using the `1.0.0.3840` executable (`<game>\bin64\CrimsonDesert.exe`, read-only):

1. **Checked contracts (`checked_ids`):** Verified all 12 prototype IDs (`34, 35, 39, 41, 58, 80, 101, 126, 319, 381, 387, 391`) preserve the `1.0.0.3576` / `1.0.0.3732` argument registers, stack arguments and return values, and added all 8 previously held IDs (`34, 35, 39, 58, 80, 126, 381, 391`) to `1.0.0.3840`'s `checked_ids` (`bsx_checked` was later recorded from the 2026-11-28/30 runs in `bsx/STATUS.md`).
2. **2.06 definition-table layout ([PF-074](../pitfalls/README.md#pf-074-game-build-1003840-changed-the-definition-table-and-row-layout)):** Added ID `6137` (`DefinitionEntry::InternalName` = `0x8`) and resolved `452` (`0x0`), `5689` (`0x18`) and `5690` (`0x20`). `5689`, `5690` and `6137` pin the `lea + shl 4` `0x30`-byte stride in their `expect` checks. Verified in disassembly:
   - `MultiChangeInfo::ReadDefinition` (`0x17FFEB0`): `2.06` has vtable at `+0x00` and `_key` at `+0x08` (`_internalName` at entry `+0x08`).
   - `DyeColorGroupInfo::ReadDefinition` (`0x17E39A0`) and `PartPrefabDyeTexturePalleteInfo::ReadDefinition` (`0x18015F0`): `key` moved to `+0x00`, `is_blocked` to `+0x08`, `TextureSetIndex` remains at `+0x0C`, and vector count remains at `+0x18` (with `_internalName` in entry `+0x08`).
   - `StringInfo::ReadBinary` (`0x1808A60`): string holder remains at row `+0x10`.
3. **BSX / BSX Lua native witnesses and fallbacks:**
   - `world_ready_trace.h`: ID `247` reads `rdi+0x1C0` (`48 8B 87 C0 01 00 00`).
   - `BuffRecord::ResolveDataEntry` (`0x250B5F0`): uses `0F B7 91` for `off_buff_row = 0xEA` and `off_skill_row = 0xE8` alongside `0x134` / `0x144`.
   - `InventoryBucket::WriteOrMergeItem` (`816` @ `0xD6C4350`) + `Inventory::GetHolderActorPolicyByte` (`1078` @ `0xCA4AE90`) preserve the exact `Inventory::ApplyPlannedItem` (`260`) bucket-write arguments when `260` is absent.
   - Gameplay and Wave-21 `read_original` byte witnesses updated for `611`, `18` (`r15w`), `591` (`xmm8`), `3877` (`rcx`), `1046`, `3557`, `3836` (`rsi`), `3531` and `731`.
   - Checked all 81 BSX Lua example scripts with `cdal lua-bytes` against `1.0.0.3840` after updating `mounted_reload_predicate`, `menu_instant_smoothing` and `skill_cap_rule`; gameplay on `1.0.0.3840` remains **untested in game**.

## Build 1.0.0.3999 offline comparison

**Checked offline on 2026-12-10** against `1.0.0.3850` using the `1.0.0.3999` executable (`PE 0x6B196C20`, read-only):

1. **Checked contracts (`checked_ids`):** Compared the 4 held prototype IDs (`35, 41, 381, 391`) instruction by instruction after stripping protector noise:
   - **Added to `checked_ids` (`35, 381, 391`):**
     - `35` (`ClientEquipment::Unequip`, `0xB0EA50` -> `0xB2D240`): identical entry, arguments, `stack_argument_count=0`, and `RAX=RDX` return; only internal `[rcx+0x9c]` moved to `[rcx+0x9e]`.
     - `381` (`ClientAttackActorComponent::HandleTargetResult`, `0x552190` -> `0x568250`): identical entry, arguments, `stack_argument_count=0`, and epilogue; only local stack frame grew from `sub rsp, 0x270` (`lea rbp, [rsp-0x170]`) to `0x2A0` (`-0x1A0`).
     - `391` (`ClientStatusActorComponent::Revive`, `0x752EE0` -> `0x76D970`): identical entry, arguments, `stack_argument_count=0`, and `RAX=RDX` return; only internal byte store `[rdx+0xCB]` moved to `[rdx+0xD3]`.
   - **Excluded from `checked_ids` (`41` `SaveGame::LoadSlot`):** `0xA1ECB0` (`0x98EC5E0`) -> `0xA39750` (`0x94A1250`). Because `SaveGame::LoadSlot` now calls `LoadingManager::QueueRequestOut` (`6322` / `6323`), it allocates `uint32_t result_out` at `[rbp+0x100]` (`rbp = entry_RSP - 0xD8`), which is **`entry_RSP + 0x28`** (the fifth stack argument slot beyond `stack_argument_count=0`, matching the [PF-039](../pitfalls/README.md#pf-039-equip-writes-to-the-stack-slot-after-its-fifth-argument) pattern). Existing 4-argument callers (`AfterEvents::save` and `cosave_native`) must pass a dummy fifth argument before `41` can enter `checked_ids`. Both have done so since BSX 0.7.0; `41` was approved on 2026-12-22 ([below](#builds-3999-to-4090-loading-functions)).
2. **Quarantined BSX Tier-0 repairs (`60` repaired, `4` quarantined as `changed-meaning`):**
   - **Quarantined as `changed-meaning` (`247, 6138, 6319, 6320`):**
     - `247` (`LoadingManager::AfterCompletionBroadcast`): `LoadingManager::Update` (`0x8DA470`) now calls `LoadingManager::Finish(rdi, 1)` (`0x8DAE64`), and `LoadingManager::Finish` (`0x8DE220`, 6 callers) calls the `CompletionProperty` setter at `0x8DE285` with manager in `RBX` (`mov rax, [rbx+0x1C8]` at `0x8DE297`), breaking `247`'s `Update`/`RDI`/`R13` contract.
     - `6138` (`UiCommandQueue::EnqueueNamedPanel`, `0x783620`): reads a 5th stack argument `byte ptr [rsp+0x90]` (`entry_RSP + 0x28`; nonzero with `!open` writes command `0x12` instead of `0xD`), grew command nodes from `0x20` to `0x28` bytes, and moved `r9b` to `esi`; withheld from `1.0.0.3999` values so `BSX 0.6.0` (which passes 4 arguments after checking only the first 10 prologue bytes) fails closed, and replaced by `UiCommandQueue::EnqueueNamedPanel5` (`6392`).
     - `6319` (`LightRenderBuffers::PackBegin_Mid`, `0x3E89E8D`) and `6320` (`LightRenderBuffers::AltPackBegin_Mid`, `0x3E884DA`): `LightRenderBuffers*` moved from `RSI` to `RBX` (`6319`) and `RDI` (`6320`), a third light count at `[+0x60]` is added to `[+0x30] + [+0x40]`, and `6320` reads the array base at `[rdi+0xA8]`; withheld from `1.0.0.3999` values so `BSX 0.6.0` `photo_pose_runtime.cpp` (which reads `ctx.rsi` directly) fails closed, and replaced by `LightRenderBuffers::PackBeginRbx_Mid` (`6393`) and `LightRenderBuffers::AltPackBeginRdi_Mid` (`6394`).
   - `LoadingManager` / `SaveGame` / `Camera` layout shifts: `180` (`+0xB8->+0xC0`, `+0x1A8->+0x1B0`, `+0x24C->+0x254`), `181` (`0x94A13E0`, `mov rcx, rbx` on `*result_out == 0`), `186` (`0xE0C8AA` stores `r13` `4C 89 6C 24 50` instead of `r14`), `199`/`200` (`0x18` inside `6322`), `249` (`0x288 -> 0x290`), and `776` (`0x1A8 -> 0x1B0`).
   - Stripped-RTTI vtables (`65, 81, 83, 89, 91, 93, 372, 748, 1522, 6056, 6061, 6088`): `CharacterInfoManager`, `SkillInfoManager`, `ItemInfoManager`, and `InteractionInfoManager` vtables grew from 13 to 15 slots (slots 11/12 inserted).
   - Definition-table keyed hash fields (`111, 1572, 4673, 4699`) shifted `+0x10` to `+0x58/+0x5C/+0x68/+0x70` (`0x30`-byte entries at `+0x18`, count at `+0x20` unchanged), while `CommonQuestManager` (`3802, 3803`) hash fields shifted `-0x08` to `+0x20/+0x24/+0x30/+0x38`.
   - Other BSX/Lua layout and ABI shifts noted for follow-up runtime updates: `143` / `2245` (`[state+0x30]+0x29`, `state+0x38`, `+0xD8`), `3545` (`FieldWeather::StateMask` `+0x150 -> +0x160`), `1277` (`lea r14, [r13+0x208]`, `RSI -> R14`; `BSX 0.6.0` checks `49 8D B5` and fails closed), `3557` (`mov [rbx+0x1C0], rax`, `+0x1A8 -> +0x1C0`; `BSX 0.6.0` checks `0xA0`/`0xA8` and fails closed), `3673` (`vfunc +0x5A8`), and `5931` (`vfunc +0x220 -> +0x230`; BSX Lua 0.8.0 and older check `+0x220` and refuse, [PF-238](../pitfalls/README.md#pf-238-ground-height-and-snap-to-ground-stayed-off-after-a-virtual-call-moved)). `bsx_checked` remains unset on `1.0.0.3999` pending BSX C++ runtime updates and in-game verification.

## Builds 3999 to 4090: loading functions

**Checked offline on 2026-12-22** in the executables of `1.0.0.3999`, `1.0.0.4014`, `1.0.0.4084` and `1.0.0.4090`, by two readings of the disassembly that agree. Not seen in game.

1. **`41` (`SaveGame::LoadSlot`)** is a jump to a body at `0x94A1250`, `0x93E1840`, `0x9474C80` and `0x949CEE0`. On all four builds it takes `RCX`, `u32* RDX`, `const u64* R8` and `u32 R9D`, and returns `RDX`. It uses `entry_RSP + 0x28` as a scratch result: `6322` writes it before anything reads it, so no incoming value matters, but the caller must reserve the slot. Apart from the protector's constants the bodies are the same.
2. **One call goes straight to the body** on each build (`0x8E84C27`, `0x8E29807`, `0x8E66FA3`, `0x8EB61E7`) and skips the jump. A hook on `41` doesn't see it.
3. **`6322` (`LoadingManager::QueueRequestOut`)** takes `RCX`, `u32* RDX` and `const Request* R8`, has no stack argument, writes `*RDX` on both exits and returns `RDX`. Its 421 instructions are the same on all four builds once addresses are masked.
4. **Result:** `41` and `6322` are in the `checked_ids` of the four builds, which turns on `SAVE_LOAD_AFTER` and `LOAD_REQUEST_AFTER`.
5. **Camera service:** the camera instructions in `1209`, `2239`, `2242` and `3357` that BSX relies on are the same on the four builds.

## Builds 4014 to 4090: companion reads

**Checked offline on 2026-12-23** in the executables of `1.0.0.4014`, `1.0.0.4084` and `1.0.0.4090`, matched to the database by hash. The fields are those of the [companion map](COMPANIONS.md#what-identifies-a-hire), which had no IDs of their own then. They got them the same day (6995 to 7011, checked on `1.0.0.3999`, `1.0.0.4014` and `1.0.0.4090`), so from then on the values on each build are in the database.

1. **IDs:** every ID the companion reads require has a stored value on `1.0.0.4090`, and every stored offset is the same as on `1.0.0.4014`.
2. **Functions behind the fields:** `304`, `305`, `319`, `440`, `732`, `1107`, `2764`, `3470`, `3474`, `3477`, `3478`, `3479`, `3628`, `3633`, `3634`, `3636`, `4098`, `4246`, `4810`, `5437`, `5450`, `5451`, `6206`, `6214`, `6278` and `6288` have the same instructions on all three builds once addresses are masked. Of the 218 functions they call directly, 207 are the same too. The other 11 differ only in constants the protector rewrites on every build, or in switch table addresses.
3. **Class tables:** the client and server clan (`63`, `6062`), client AI (`6285`), client actor (`6`, `307`) and both party tables have the same number of slots. Every slot does the same thing once the protector's constants are worked out. The one real change below them is a thread-local offset in a function that slot 54 of `6285` calls (`0x4434` to `0x4430`), which no companion read uses.
4. **AI chart:** the game update changed `aichart.pai` (SHA-256 `c816b373...` on `1.0.0.4090`). Profile `0xa17a8f3e` is still there, and all ten package and state pairs that `companion_activity.hpp` labels exist in it with the names they had on `1.0.0.4014`. Program and node numbers moved, so a check that uses those numbers needs new ones. The companion reads use none of them.
5. **Result:** the roster, support, operation, formation and client AI reads accept `1.0.0.4090`. The call trace and the private walking trial were not reviewed for it and still refuse.
6. **In the game, 2026-12-23:** the roster, support registration, formation and `get` by number and actor key matched three saves, also after one was loaded over another. In the camp, client AI was read for 26 of 29 loaded hires, all with the expected profile, and the state keys changed as they went to sleep. The labelled states were not seen that night.
