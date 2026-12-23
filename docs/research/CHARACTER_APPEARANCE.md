# Character customization and appearance data: IDs 800-812

These IDs cover what the DLC-updated character mods use: the barber's customization controller (decorations and mesh parts), the appearance table, two skinned-mesh tables, three float settings, and two engine hash-map functions. Khione95's Character Creator 9.1.21 (Nexus 837) named most of the sites. tkhquang's CrimsonDesertTools (Gear Hider) and Character Creator led to the hash-map pair. Every signature here was written from the game images, not copied from a mod.

**Checked** below means read in the disassembly of the named build images, offline. Nothing here was run in game, and no ID in this guide has an in-game validation. **Not established** means the code was looked at but the meaning was not proved; such details are left out of the IDs' contracts.

## Builds and images

| Build | Image read | Notes |
|---|---|---|
| 1.0.0.2976 | `dumps\2976.cddump` | Before the DLC. The barber code differs, and IDs 800-803, 808 and 812 have no value here |
| 1.0.0.3392 | `dumps\1.0.0.3392.cddump` | |
| 1.0.0.3424 | `dumps\1.0.0.3424.exe` | |
| 1.0.0.3446 | `dumps\1.0.0.3446.exe` | |
| 1.0.0.3460 | `dumps\1.0.0.3460.exe` | |
| 1.0.0.3462 | `dumps\1.0.0.3462.exe` | |

Addresses are RVAs. Add the module base at run time; better still, ask CDAL for the ID.

## Values

| ID | Name | Kind | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 |
|---:|---|---|---|---|---|---|---|---|
| 800 | `CharacterCustomizationController::SetDecoration` | function | none | 0x8028E0 | 0x803110 | 0x803140 | 0x803AE0 | 0x803AE0 |
| 801 | `CharacterCustomizationController::NormalizeDecoration` | function (thunk) | none | 0x8027B0 | 0x802FE0 | 0x803010 | 0x8039B0 | 0x8039B0 |
| 802 | `CharacterCustomizationController::QueueMeshChange` | function (thunk) | none | 0x803F20 | 0x804750 | 0x804780 | 0x805120 | 0x805120 |
| 803 | `CharacterCustomizationController::Rebuild` | function | none | 0x7FCFC0 | 0x7FD7F0 | 0x7FD820 | 0x7FE1C0 | 0x7FE1C0 |
| 804 | `ByteArray::Reserve` | function | 0x3D2BE0 | 0x4419F0 | 0x441AF0 | 0x441B30 | 0x441FB0 | 0x441FB0 |
| 805 | `AppearanceTable::ParseAppearance` | function | 0x2438A40 | 0x2624390 | 0x2625640 | 0x26267F0 | 0x2629DC0 | 0x262A0D0 |
| 806 | `Appearance::AttachPart` | function | 0x2C7C300 | 0x2F151A0 | 0x2F16B20 | 0x2F18470 | 0x2F1BFC0 | 0x2F1C300 |
| 807 | `SkinnedMeshComponentCustomGameData::vftable` | vtable | 0x5B4C6C0 | 0x5F04698 | 0x5F066F0 | 0x5F087A8 | 0x5F0C970 | 0x5F0D908 |
| 808 | `SkinnedMeshObjectInfoContext::vftable` | vtable | none | 0x5F05E78 | 0x5F07E88 | 0x5F09F40 | 0x5F0E158 | 0x5F0F0E8 |
| 809 | `pa::AppearanceTableData::vftable` | vtable | 0x59C2320 | 0x5D72180 | 0x5D73E50 | 0x5D76218 | 0x5D7A6C8 | 0x5D7B678 |
| 810 | `CameraSettings::sFloatValues` | data | 0x6D20E78 | 0x7162D28 | 0x7164BB8 | 0x7167BA8 | 0x716BE08 | 0x716CDB8 |
| 811 | `pa::HashMap::LookupCommon` | function | 0x4743A0 | 0x518FA0 | 0x5192A0 | 0x519310 | 0x519CD0 | 0x519CD0 |
| 812 | `pa::HashMap::InsertU16Key` | function | none | 0x3F5B30 | 0x3F5C30 | 0x3F5C70 | 0x3F60F0 | 0x3F60F0 |

Every value comes from the ID's signature matching exactly once on that image. "none" means the signature does not match there; the reasons are under each ID.

## The customization controller (800-803)

The barber UI gets a per-character controller object and changes it through these functions. The controller is the class of ID 84, `pa::CharacterCustomizationController::vftable`. That vtable's slots 0, 1 and 83 sit in the same code block as these functions, and two of its slots use the decoration table at +0x130 too.

1. **NormalizeDecoration (801)** turns a requested decoration value into the value to store. RCX = controller, EDX = decoration index, R8B = requested value (0xFF = use the default). It returns the value in AL, or 0xFF when the controller has no decoration table (+0x130) or the table is flagged unavailable (byte +0x15 is 1). Decoration records are 0x98 bytes at [[controller+0x130]+0x48] on the builds above (0xB0 bytes on 1.0.0.4014 and 1.0.0.4090, with the range at +0x7C and +0x7D and the default at +0x7E). A request of 0xFF takes the record's default (+0x82), or an override from the table at +0x110. The value is clamped to the record's +0x80..+0x81 range and may be lowered further through the table at +0x128.
2. **SetDecoration (800)** stores it. RCX = controller, EDX = index, R8B = value (the barber UI passes 801's AL), R9B = a flag. It returns early when a readiness check fails, then sets the dirty byte controller+0xC0 to 1. It ignores an index at or above the table's count ([controller+0x130]+0x50) or 0xFA.
3. **QueueMeshChange (802)** appends one pending mesh change. RCX = the growable array at controller+0xF8: {data +0x00, u32 count +0x08, u32 capacity +0x0C} of 3-byte records. RDX = pointer to one record {u8 part, u8 previous value, u8 new value}. It grows the array by half when full (at least to 1) and appends the record. The member that calls it then writes the new value into the per-part byte array at [controller+0xA0] and skips part 7.
4. **Rebuild (803)** applies the pending changes. RCX = controller. RDX = a second pointer that the barber UI reads from the character (through +0xB8 and +0x10 on 3462); on 1.0.0.4014 and 1.0.0.4090 that is the character's appearance table data. It returns at once when all three pending lists (counts at +0x98, +0xA8, +0xB8) are empty. Slot 20 of `pa::uiCommonScript::UIGamePlayControlRootBarberShop` (ID 85) and five other barber functions call it.

So a mod changes a decoration with 801 then 800, queues mesh-part changes through the caller of 802 (or 802 itself), and then calls 803. BSX Lua doesn't do this: it uses the call for [a whole look](#the-look-without-the-barber), which the game itself makes outside the barber.

### The look without the barber

Read in the code of 1.0.0.4014 and 1.0.0.4090, offline, with the Capstone disassembler; the functions named here have the same instructions on both. The REA tool was not available. Checked in game on 1.0.0.4090 through BSX Lua on 23 December 2026: hair, head, beard, sliders and material colors change and go back. `bsx/lua/appearance_live.hpp` holds the offsets as constants, and `verify_look` and `verify_materials` compare the code they came from in the running game before anything is used.

**The controller.** `pa::ClientChildOnlyInGameActor::Slot85` (5176) reaches it from the actor:

| Step | Offset |
|---|---|
| actor to its components, then the character control | `Actor::Components`, `ActorComponents::CharacterControl` |
| character control to a wrapper | +0xB8 |
| wrapper to `pa::CharacterCustomizationController` | +0x20 (the appearance table data, 803's second argument, is at +0x10) |

| Controller field | Meaning | Read in |
|---|---|---|
| +0x60 | reference to the scene object; its payload is at +8 and the payload's byte +0x15 is set while it is deleted | `SetMeshPart` (1098) |
| +0xA0, +0xB0 | mesh part bytes and parameter bytes, each with a count 8 bytes further | 1098, `SetDecoration` (800) |
| +0x128 | mesh part definitions: rows at +0x48 (0xC0 bytes each), count at +0x50, number of choices at row+0xB8 | 1098 |
| +0x130 | parameter definitions: rows at +0x48 (0xB0 bytes each), count at +0x50; row+0x7C, +0x7D, +0x7E are minimum, maximum and default, +0x7F and +0xA4 the list a value picks from, row+0x80 the version | 800, and the setter that 5176 calls at +0x61 |

**A whole look.** The game applies one through `pa::CommonStatusActorComponent::ApplyCharacterCustomization` (4076), which for the player's actors ends in 5176. It builds the argument with `CharacterCustomizationData::Construct` (3370) and `AssignFromRecord` (3371), and frees it with 3364. The record is 0x10F bytes: u32 version, u8 flag, 16 mesh bytes at +5 and 250 parameter bytes at +0x15. The function sets the parts and parameters, rebuilds, clears the pending lists and stores the look at status component +0x3B0. It takes and drops the actor's lock itself, so the caller must not hold it. For an owned mercenary it also updates the client's mercenary record.

**Values that got lost.** The parameter setter compares the look's version with the row's version (+0x80). When the row is newer, it takes the row's default instead of the value in the record. A record built with an old version therefore loses every parameter that was added later. BSX Lua sends the highest version of any row, or the stored look's own version when that is higher.

**Sliders that pick from a list.** The function that limits a value (called by 800 at +0xEB) reads row+0xA4. For 1 and 2 the value is a choice from list number row+0x7F, and the highest one is the list's length minus 1, whatever row+0x7D says. A higher value becomes the row's default. The lists hang off the global that 800 loads at +0x51: +8, then rows of 16 bytes {data, u32 count} at +0x50 (count +0x58) for kind 1 and at +0x40 (count +0x48) for kind 2. In game, 19 sliders whose row says 254 showed this. BSX Lua reports the real maximum in `param_max`.

**Parts and materials.** `CharacterCustomizationController::ApplyPendingPartChanges` (1144) calls the walker at +0x45E:

- character control +0x130, twice dereferenced, then a reference: its payload +0xB0 is the part set, with 16-byte rows {u32 name, entry pointer} at +0x58 and a count at +0x60.
- An entry counts when its +0x78 is null. Its +0x28 is a reference to the skinned mesh, which starts 0x28 before the payload (vtable 807).
- mesh +0xB8 is its material slots: base materials +0x40, replacements +0x50 (count +0x58), the character's own values +0x60, number of materials +0xA0.
- `Unclassified::MaterialSlotSet_SetParamRaw` (3376) writes a value into this character's own values only. `MaterialSlotSet_RefreshSlot` (3378) then rebuilds one slot, and reads the values in this order: the material's list (+0x78, count +0x80), its parent (+0x98), the shared base (+0x140, then +0x38).
- A color parameter (vtable 6521) has its name key at +0x28 and four bytes at +0x30, packed as 0xAARRGGBB. The game's text form is `#RRGGBBAA`.

**Not established:** what mesh part 4 is, whether a save keeps a look that was set this way, and how the game's network code treats it.

### Thunks: 801 and 802

On the DLC builds the protector moved the bodies of 801 and 802 into the large `.text` region and mutated their bytes. Their old addresses in `.xtext` now hold only a 5-byte `jmp rel32`, which the exception table does not list as a function:

| ID | 3392 body | 3424 body | 3446 body | 3460 body | 3462 body |
|---:|---|---|---|---|---|
| 801 | 0x922F2E0 | 0x9354300 | 0x91731E0 | 0x90B9FF0 | 0x91E1440 |
| 802 | 0x9239A00 | 0x935EE80 | 0x917BA00 | 0x90C0BE0 | 0x91F2740 |

The IDs point at the thunks, because the callers in `.xtext` call the thunks and the thunk addresses stay put on 3460 and 3462 while the bodies move. The bodies' mutated bytes are not a stable signature, so each ID finds its thunk through the `call` in a known caller (ops `add N`, `call`).

1. A `FunctionHook` on 801 or 802 hooks the 5-byte jump. That is enough for calls that go through the thunk.
2. The 802 body also has direct callers inside `.text`. A hook on the thunk does not see those.
3. To patch the body, follow the `E9 rel32` at the ID's address.

### ByteArray::Reserve (804)

Character Creator calls this GrowBytes, but it is a generic helper with more than 400 call sites. RCX = {u8* data +0x00, u32 count +0x08, u32 capacity +0x0C}, EDX = requested capacity. It returns AL = 0 without changes when EDX is not above the capacity. Otherwise it allocates, copies `count` bytes, frees the old block, stores the new pointer and capacity and returns AL = 1. The function is instruction-for-instruction the same on 3392/3424/3446/3460/3462. On 2976 it has the same logic with other registers and its allocator flag at TLS +0x1FD, so it has a second signature there. It carries prototype metadata (`bool(ptr array, u32 capacity)`) for all six builds.

## Appearance data (805-809)

1. **ParseAppearance (805)** parses one `Appearance` element of the character appearance table. It reads Customization and CustomizationFile (`character/binary/customization`, `character/descriptors/customization`, `.paccd`, `.paccd_xml`), MeshParamFile, `character/descriptors/customizationmeta`, DecorationParamFile, CharacterScale, HeadScale, Name and Preview, with the same strings on all six builds. Its only caller is the table loader that calls `XmlLoader::Load` (ID 49). Its argument types are not established.
2. **AttachPart (806)** attaches parts and prefab bindings to a skinned mesh. All four register arguments are pointers, and it returns at once when both [R8] and [R9] (two u32 counts) are zero. **It has a twin** with the same first 0x74 bytes, and they first differ at +0x74 (`mov r10,r9` here, `mov r15,rcx` in the twin). The twins are at 0x33FEEC0 (2976), 0x36BFB10 (3392), 0x36C10D0 (3424), 0x36C29D0 (3446), 0x36C6500 (3460) and 0x36C68C0 (3462). The signature runs past +0x74, so do not shorten it, and do not trust a shorter pattern of your own that stops before +0x74.
3. **807 and 808** are vtables of classes with no RTTI locator: the slot before each table holds another code pointer, so `find_vtable` and RTTI signatures cannot find them. Their constructors store them with `lea rax,[rip+…]; mov [rcx],rax`, and the signatures read that `lea`. The names come from strings their constructors use: `_skinnedMeshComponentCustomGameData` (807; a second table is stored at +0x28) and `SkinnedMeshObjectInfoContext` (808). Character Creator calls them its scale component and scale object tables. 808's signature does not match on 2976.
4. **809** is the primary vtable of `pa::AppearanceTableData`, found by RTTI. Its only code reference on 3462 is in the protector region and is not unique as a pattern, so the ID has the RTTI signature only.

## Three float settings (810)

810 is the address of a float, not a pointer: do not dereference it. Each of the three floats is the value field (+0x38) of a `pa::GlobalVariableFloat` that a static initializer registers by a 32-bit name hash:

| Address | Name hash | Initial value |
|---|---|---|
| ID 810 | 0xBC3C4857 | 1.0 |
| ID 810 + 0xA0 | 0x9324B708 | 1.0 |
| ID 810 + 0xF0 | 0xA37E58E1 | 1.0 |

The +0xA0 and +0xF0 distances were checked on all six builds through the three initializers. One function, with no strings or known IDs, reads all three with `vmovss` (0x1392450 on 3462). Character Creator treats them as camera distance, vertical and horizontal settings. **That meaning was not checked**: the initial values of 1.0 look like multipliers, so check in game before relying on it.

## Hash maps (811, 812) and changes to 31, 32, 11 and 20

1. **LookupCommon (811)** is the IndexedStringA lookup most of the game calls. ID 31 (`pa::HashMap::Lookup`) does the same work but has one caller function; 811 has more than 400 call sites in 161 functions (71 on 2976). RCX = map, RDX = pointer to the u32 key; RAX = entry+8, or 0 when the key is absent. It is identical on all six builds and carries prototype metadata. Hook 811, not 31, to see general lookups.
2. **InsertU16Key (812)** is a 16-bit-key twin of ID 32 (`pa::HashMap::Insert`) with the same prologue. It exists from 3392 on. On those builds ID 32's second and third signatures match both functions and fail as not unique; ID 32 now also has a signature that runs to its u32 compare, so it resolves on all six builds even if the first signature breaks.
3. **ID 11** (`StatusComponent::GetStatEntry_Hook`): the stat index register in the computation before it is RDX on 2976 and RCX on every DLC build. The ID itself did not move. The computation's start is ID 139 on 2976 and ID 750 from 3392.
4. **ID 20** (`AbyssGearDurability::ApplyDelta_Hook`): the ID is unchanged, but on every DLC build the maximum durability is read as `word [rax+0xE]` from a record that a different helper returns (that helper also takes `movzx edx,word [rbx]`). This applies both in the early-out just before the ID and in the clamp after it; 2976 read `word [rax+0x400]`. Mods that hooked or patched the old clamp must move.

## Reproducing

The research scripts are not in the repository. To check a value yourself:

1. Run `python -m cdal_tools resolve dumps\<image> --build <build>` with `PYTHONPATH=python`.
2. Each ID above must print `ok` with one match, except where the table says none.
