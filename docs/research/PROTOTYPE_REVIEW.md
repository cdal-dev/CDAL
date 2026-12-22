# Reviewed function prototypes from Nexus usage

These are static Win64 calling-shape observations, not proof of a safe calling
context, synchronization, object lifetime or gameplay effect. Metadata never
authorizes a Lua call. Choose a prototype only when the running build is in its
`checked_builds`; otherwise treat the shape as unknown. Descriptions and the
linked research contracts retain the ownership and thread restrictions.

## How this review was made

1. Take the coverage report's functions without a prototype, in reported mod
   count order. Exclude the first 15 assigned to the other review.
2. For each selected ID, compare the supplied image's PE timestamp and image
   size with its database build file, then open the stored RVA. Follow entry
   jumps, chained `.pdata` ranges and direct tail calls. Inspect argument use,
   translated entry-stack slots, every return path and native callers.
3. The table below gives the stored entry RVA and one decoded native call RVA
   for each build, as `entry / caller`. A dash means no stored value on 2976;
   it is not an assertion that the function is absent from the game. The body of
   816 is reached through the listed 260 call's jump stub, detailed below.
4. Run `python -B -m cdal_tools gen` and
   `python -B -m cdal_tools validate --check-generated` with `PYTHONPATH=python`.
   Review the source object, generated `docs/reference/ids.json`, `docs/reference/ids.md` and
   `include/cdal/ids.hpp` comments together. Never infer approval for a new build
   from address resolution alone.

All inputs were read-only files: the two supplied cddumps, four supplied EXEs
and the supplied 3479 game executable. No game, mod or mod DLL was run.

## Entry and caller witnesses

| ID | Name | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---|---|---|---|---|---|---|---|---|
| 815 | `InventoryInfo::AcceptsItem` | - | `BD1A7D0` / `DA7668F` | `BE434C0` / `DBE9B3F` | `BCC2740` / `D937B0F` | `BB89CD0` / `D8C822A` | `BB9F470` / `D941B55` | `BBF49E0` / `D97D91F` |
| 816 | `InventoryBucket::WriteOrMergeItem` | `F48C770` / `212DF1E` | `DA76620` / `22ED1A1` | `DBE9AD0` / `22EE421` | `D937AA0` / `22EF5D1` | `D8C81B0` / `22F2B11` | `D941AE0` / `22F2E21` | `D97D8B0` / `22F2DD1` |
| 820 | `PartPrefabDyeSlotInfo::ReadSubMeshList` | - | `1738570` / `1719F90` | `17396A0` / `171B0C0` | `173A250` / `171BC70` | `173D360` / `171ED80` | `173D360` / `171ED80` | `173D310` / `171ED30` |
| 31 | `pa::HashMap::Lookup` | `35F37F0` / `36488F6` | `38BD4A0` / `3914176` | `38BEAB0` / `3915786` | `38C03B0` / `3917086` | `38C3EE0` / `391ABB6` | `38C42A0` / `391AF76` | `38C41D0` / `391AEA6` |
| 335 | `ClientRequest::SendPacket` | `35C670` / `35BDA2` | `3A5470` / `3A4B82` | `3A5570` / `3A4C82` | `3A55B0` / `3A4CC2` | `3A5A30` / `3A5142` | `3A5A30` / `3A5142` | `3A5A30` / `3A5142` |
| 385 | `StatusComponent::ApplyHpDelta` | `17AC040` / `17993C7` | `18DE710` / `18CAAB0` | `18DF970` / `18CBD10` | `18E0540` / `18CC8E0` | `18E3650` / `18CF9F0` | `18E3650` / `18CF9F0` | `18E3600` / `18CF9A0` |
| 1117 | `Appearance::ResolveVisualSlotForItemRow` | `996F10` / `995BC2` | `A98260` / `A96AC2` | `A98A60` / `A972C2` | `A98B20` / `A97382` | `A99670` / `A97ED2` | `A99670` / `A97ED2` | `A99640` / `A97EA2` |
| 333 | `GameClock::GetMilliseconds` | `1416B80` / `360DD8` | `15F3870` / `3A9CF8` | `15F49A0` / `3A9DF8` | `15F5550` / `3A9E38` | `15F8660` / `3AA2B8` | `15F8660` / `3AA2B8` | `15F8610` / `3AA2B8` |
| 340 | `ServerRequest::DispatchPacket` | `2773C20` / `27735D3` | `29A1F70` / `29A1915` | `29A3200` / `29A2BA5` | `29A43D0` / `29A3D75` | `29A7980` / `29A7325` | `29A7CB0` / `29A7655` | `29A7C60` / `29A7605` |
| 813 | `BinaryReader::ReadString` | - | `15FC6F0` / `DE29F0` | `15FD820` / `DE3210` | `15FE3D0` / `DE32B0` | `16014E0` / `DE4710` | `16014E0` / `DE4710` | `1601490` / `DE46C0` |
| 823 | `Equipment::FindItemRowBySlotTag` | `20C31C0` / `4B184E` | `227D030` / `55CCE8` | `227E270` / `55D578` | `227F420` / `55D5E8` | `22827E0` / `55DFA8` | `22827E0` / `55DFA8` | `2282790` / `55DFA8` |

All 11 stored entries begin at native bodies on their listed builds; none begins
with an entry jump. ID 31 has three linked `.pdata` ranges; ID 816 has three
linked ranges. All those ranges were included in the review. Their caller and
return witnesses must still be rechecked when adding a future build.

### What was checked

- **815:** RCX is the definition, RDX points to a u16 row; the writer supplies
  a stack row address. The predicate's return paths set AL to 0 or 1. The ID has
  no 2976 value, so its metadata starts at 3392.
- **816:** RCX is the bucket, RDX the writable four-byte status returned in
  RAX, R8 the item, R9W is sign-extended and compared as a signed slot, and
  entry `[RSP+0x28]` is the policy byte. The six pushes and `sub rsp,0x28`
  translate the body load `[rsp+0x80]` to that fifth entry argument. Both
  success and refusal return the status pointer. The ID-260 callers pass all
  five arguments through these jump stubs: 2976 `2407440 -> F48C770`, 3392
  `25F20C0 -> DA76620`, 3424 `25F3370 -> DBE9AD0`, 3446
  `25F4520 -> D937AA0`, 3460 `25F7CA0 -> D8C81B0`, 3462
  `25F7FB0 -> D941AE0`, 3479 `25F7F60 -> D97D8B0`. Signed use does not
  establish that negative slots are valid.
- **820:** RCX is the reader and RDX is the initialized destination vector;
  callers pass definition+0x10. The read and element-failure paths set AL to 0;
  the completed path sets it to 1. It has no stored value on 2976.
- **31:** RCX is the map and RDX points to a 32-bit interned key. Both empty
  and missing paths return zero; a match returns the record+8 address in RAX.
  The native caller tests that pointer before use. It is borrowed.
- **335:** RCX/RDX/R8D/R9 carry framework, four-byte output, session index and
  packet. Entry stack slots +0x28/+0x30/+0x38 are u16/u8/u16; seven pushes and
  a 0x20 allocation make the body loads +0x80/+0x88/+0x90. Every normal path
  returns the original RDX pointer in RAX. Queue acceptance is not completion.
  The body also writes a zero to entry +0x40 and no caller sets that slot, so the
  list has an eighth argument, `reserved_scratch` (PF-224, found on 2026-12-22).
- **385:** RCX/RDX/R8/R9 carry container, opaque 64-bit clock, signed delta and
  nullable actor. Six bytes occupy entry +0x28 through +0x50, followed by an
  eight-byte writable HP result pointer at +0x58. On 2976 RBP is entry RSP-0xF8;
  on later builds it is entry RSP-0x118. In particular, 2976 `[rbp+0x150]`
  and later `[rbp+0x170]` initially fetch the output pointer; the 2976 code
  subsequently reuses that stack slot for scratch. An early path returns AL=0;
  the other returns the saved native helper's AL. The output initially receives
  queried HP and may be replaced after an update. Native scope, actor and thread
  requirements remain unresolved for independent calls.
- **1117:** RCX is an appearance component and DX is the row. The body saves
  the word, builds/destroys the native item and returns a word in EAX; both
  callers compare AX with 0xFFFF. A slot interpretation is inferred. See [6680 before fallback](INVENTORY_DYE.md#slot-selection-and-removal) for later images.
- **333:** no caller arguments or stack slots are consumed; one path computes
  the clock in RAX and the other tail-jumps to ID 250. Its target was opened
  and checked on each image. The `u64` type records the returned 64-bit value;
  the fallback's signed arithmetic does not establish a universal clock range.
- **340:** RCX/RDX/R8/R9 carry dispatcher, writable four-byte result, session
  and packet; entry +0x28/+0x30 carry u16 length/u8 flag. The frame's
  `[rbp+0x77]` and `[rbp+0x7F]` access those slots. All normal returns use the
  original RDX as RAX. A return is dispatch status, not gameplay completion.
- **813:** RCX is a reader and RDX an initialized writable string slot. Native
  callers test AL; failure returns 0 and completed paths return 1. Existing
  string ownership/refcount rules still apply. There is no 2976 stored value.
- **823:** RCX is the component, RDX a writable two-byte result returned in
  RAX, R8W the tag and R9B an extra-check byte. The body writes either the row
  or 0xFFFF; a caller reads the output word. The list member is +0x90 on 2976
  and +0xA0 on later builds, without changing the call shape.

## Entries left without a prototype

Higher-priority entries can remain useful for address resolution and hooking,
but a complete shape was not established in this review:

- **720:** the fourth argument is forwarded into a prerequisite chain; its
  complete pointer/value and semantic contract was not established across all
  paths. The broad crime predicate is not a theft-only policy.
- **1058, 1050 and 1077:** their bodies and table entries were inspected, but a
  sufficiently identified native indirect caller and forwarded-argument
  contract were not established on every build. For 1077 the query is opaque.
- **1059, 138, 216, 1049, 1087, 803 and 822:** a usable return contract was
  not established. IDs 216, 803 and 822 have a list read from the code since
  2026-12-22 (`from_code`): it proves the number of arguments, not the result. ID 803's second pointer's role is also unclear. A return
  that happens to contain a register value is not evidence of `void`.
- **1000:** inputs beyond the controller and data pointer, and the return,
  remain unclassified. **173:** the forwarded first argument and its use in
  the initial helper were not fully classified on every path.
- **805 and 806:** the complete incoming/stack arguments and return were not
  classified. ID 806 also has the documented near-identical twin.
- **1063:** the remaining stack-input meanings and returned value were not
  completely classified. **1101:** the two insertion/selection inputs in R8D
  and R9D and the full result contract remain unclassified.
- **290** has the documented 2976/later ABI split. **701** retains
  unclassified origin/stack arguments and return.

These omissions do not change the existing refusal of Lua actor scope reads,
stat mutation, storage opening, theft/detection policy or other unavailable
operations. Prototype metadata does not change BSX checked-ID approval.

## Top-ranked IDs (second review)


This review covers ten existing function IDs selected in the order of the
number of mods in the supplied 1.0.0.3479 coverage report. The numbers below
are **RVAs for offline review**, not addresses for mod code. Each input's PE
timestamp and image size matched its `db/builds/1.0.0.<build>.json` record.
The inputs were the supplied 2976 and 3392 memory images and the 3424, 3446,
3460, 3462 and 3479 disk images, read without running or loading them.

For each listed build, the review started at the stored entry, followed entry
jumps, checked the reachable function ranges and native callers, translated
stack accesses back to entry RSP, and checked the return paths. For split
functions it included the chained `.pdata` ranges. The 1078 indirect switch
table was also read: on each build its seven entries target instructions inside
the recorded function. `checked_builds` contains exactly the stored builds
reviewed here. ID 815 has no stored 2976 value; that build is not approved.

This is calling-shape evidence, not in-game validation, ownership or thread
approval. In particular, a prototype does not make a function callable from
Lua, turn a request into a completion signal, or relax any existing refusal.

### Calling shapes and limits

Argument order below is Win64 order. `out` means writable storage, not an
allocation or lifetime guarantee. A fifth argument is at entry `RSP+0x28`.

| ID | Checked argument and return shape | Important limit |
|---|---|---|
| 821 `ItemDye::ApplyDyeListByEquipSlot` | component pointer; four-byte status out; acknowledgement pointer. Returns the status pointer in RAX. | The handler takes native actor scopes and uses the acknowledged payload; its full layout, ownership and calling thread remain unknown. |
| 147 `Inventory::CommitTransaction` | holder; four-byte status out; u16 selector; i16 slot; u16 extra selector. Returns the status pointer in RAX. | The historical name does not mean general placement commit. The signed slot is forwarded to the signed item lookup; the fifth selector's meaning and extraction side effects remain incomplete. |
| 1173 `ReferencedLockScope::AcquireMode0` | scope out; lock-object pointer; u8 retain flag. Returns the scope in RAX. | Stores a pointer at scope+0 and a byte at +8. A value of 1 follows a reference path; other byte values are not promised to be Boolean. Native release and scope lifetime are still required. |
| 122 `UsableItem::Destroy` | constructed writable item pointer; no usable result. | Each entry jumps to the destructor body, which tail-jumps to the final cleanup helper below. That helper clears EAX while clearing storage; callers do not receive a meaningful destructor result. The 0xC8-byte value must be owned and constructed, and its allocator scope and cleanup remain required. |
| 339 `ServerActorManager::FindCharacterScope` | manager; 0x20-byte scope out; u32 full actor key. Returns the scope in RAX. | Even an invalid scope needs native release. A returned reference does not replace the separate actor read lock; controlled identity and calling thread remain unproved. |
| 1078 `Inventory::GetHolderActorPolicyByte` | holder; raw u8 in AL. | The returned byte and actor-policy interpretation are not a proven Boolean or permission to mutate. |
| 1100 `Inventory::RemoveAtSlotBody` | holder; four-byte status out; u16 bucket tag; i16 slot; i64 amount. Returns the status pointer in RAX. | ID 261 is a separate jump entry into this body. Positive-amount validation, ownership, synchronization and rollback remain the restrictions in ID 261's description. |
| 1103 `ItemValue::AdjustAmount` | item; four-byte status out; i64 delta. Returns the status pointer in RAX. | Signed tests and negation establish the delta's width and signed use, not a safe mutation or a complete limit contract. |
| 815 `InventoryInfo::AcceptsItem` | inventory-definition pointer; pointer to a u16 item row. Returns logical 0/1 in AL. | No 2976 value. The predicate is not permission to bypass inventory policy; row lifetime and calling thread are unproved. |
| 816 `InventoryBucket::WriteOrMergeItem` | bucket; four-byte status out; item pointer; i16 slot; raw u8 policy byte. Returns the status pointer in RAX. | ID 260 calls a jump entry into this body. It is not a complete inventory transaction; ownership, thread, publication and rollback remain unproved. |

The status pointers above are written on success and refusal paths. For 821,
the early missing-dependency path and the scoped cleanup paths return the
original status address as well. For 339, both invalid-key and lookup paths
return the supplied scope. The 815 body explicitly sets AL to zero or one;
1078 instead returns a loaded byte or zero, so its result is recorded as `u8`.

### Entry and caller witnesses

Entries are the stored ID RVAs. The caller table gives one instruction RVA per
build; an arrow names the intermediate native jump entry. These are examples
of callers checked, not a claim that all calls originate there.

| ID | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 821 | `9911F0` | `A921B0` | `A929B0` | `A92A70` | `A935C0` | `A935C0` | `A93590` |
| 147 | `2B699D0` | `2DFB120` | `2DFC750` | `2DFE0A0` | `2E01BF0` | `2E01F20` | `2E01ED0` |
| 1173 | `393650` | `3E2D70` | `3E2E70` | `3E2EB0` | `3E3330` | `3E3330` | `3E3330` |
| 122 | `240AF60` | `25F5B50` | `25F6E00` | `25F7FB0` | `25FB730` | `25FBA40` | `25FB9F0` |
| 339 | `2A827B0` | `2D04C80` | `2D062B0` | `2D07C00` | `2D0B750` | `2D0BA80` | `2D0BA30` |
| 1078 | `E429410` | `CE569C0` | `CF36510` | `CD4AD30` | `CC8C320` | `CC88A70` | `CD0F290` |
| 1100 | `E442030` | `CE5A300` | `CF42E20` | `CD54A40` | `CC98190` | `CC8DE10` | `CD1A9C0` |
| 1103 | `F4A03C0` | `DA87260` | `DC07E70` | `D95C540` | `D8F2BA0` | `D950D30` | `D99C1C0` |
| 815 | none | `BD1A7D0` | `BE434C0` | `BCC2740` | `BB89CD0` | `BB9F470` | `BBF49E0` |
| 816 | `F48C770` | `DA76620` | `DBE9AD0` | `D937AA0` | `D8C81B0` | `D941AE0` | `D97D8B0` |

| ID / caller | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 821 acknowledgement handler | `BC8475` | `CEB4EB` | `CEBCEB` | `CEBDAB` | `CED1EB` | `CED1EB` | `CED1BB` |
| 147 extraction request | `2A114FA` | `2C8DC08` | `2C8F398` | `2C90CE8` | `2C94828` | `2C94B58` | `2C94B08` |
| 1173 scope construction | `3864E4` | `3D2843` | `3D2943` | `3D2983` | `3D2E03` | `3D2E03` | `3D2E03` |
| 122 destruction call | `367FA1` | `3B1019` | `3B1119` | `3B1159` | `3B15D9` | `3B15D9` | `3B15D9` |
| 339 scope lookup | `2787913` | `29B6283` | `29B7513` | `29B86E3` | `29BBC93` | `29BBFC3` | `29BBF73` |
| 1078 from 1100 | `E442092` → `212A350` | `CE5A35A` | `CF42E7A` | `CD54A9A` | `CC981EA` | `CC8DE6A` | `CD1AA1A` |
| 1100 via ID 261 | `20C5F60` → `212DF30` | `22802D0` → `22ED1B0` | `2281545` → `22EE430` | `22826F5` → `22EF5E0` | `2285B6C` → `22F2B20` | `2285B6C` → `22F2E30` | `2285B1C` → `22F2DE0` |
| 1103 from 1100 | `E44214B` → `240C3F0` | `CE5A414` | `CF42F44` | `CD54B5A` | `CC982B6` | `CC8DF31` | `CD1AAE2` |
| 815 from 816 | none | `DA7668F` | `DBE9B3F` | `D937B0F` | `D8C822A` | `D941B55` | `D97D91F` |
| 816 from ID 260 | `212DF1E` → `2407440` | `22ED1A1` → `25F20C0` | `22EE421` → `25F3370` | `22EF5D1` → `25F4520` | `22F2B11` → `25F7CA0` | `22F2E21` → `25F7FB0` | `22F2DD1` → `25F7F60` |

ID 122's entry jumps to the first row and the body's cleanup tail jumps to the
second row. The bytes after an entry jump were not treated as instructions.

| ID 122 path | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Destructor body | `F493F00` | `DA7D5D0` | `DBF5480` | `D944640` | `D8DDE70` | `D94A6B0` | `D98FB30` |
| Final cleanup tail | `3858C0` | `3D1D00` | `3D1E00` | `3D1E40` | `3D22C0` | `3D22C0` | `3D22C0` |
| First member-cleanup helper | inline | `3A7120` | `3A7220` | `3A7260` | `3A76E0` | `3A76E0` | `3A76E0` |

On 2976 the first members are released inline with allocator arguments set by
the body. On later builds the first member-cleanup helper consumes the RCX
member pointer and overwrites RDX before using it. On 3424 and 3460 the
protector expresses the final member offset as an immediate plus a RIP-relative
dword; evaluating the checked operands gives `0x60` on both builds.

The fifth-argument loads below make the frame translation independently
reviewable. In 147, seven pushes and `lea rbp,[rsp-0x330]` make `rbp+0x390`
equal entry `RSP+0x28`. In 1100, three pushes and a `0x30` allocation make
current `RSP+0x70` equal entry `RSP+0x28`. In 816, six pushes and a `0x28`
allocation make current `RSP+0x80` equal entry `RSP+0x28`.

| Fifth-argument load | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 147 word | `2B69B76` | `2DFB2C0` | `2DFC8F0` | `2DFE240` | `2E01D90` | `2E020C0` | `2E02070` |
| 1100 qword | `E4420ED` | `CE5A3B6` | `CF42EE6` | `CD54AFC` | `CC98258` | `CC8DED3` | `CD1AA84` |
| 816 byte | `F48C855` | `DA766FE` | `DBE9BAE` | `D937B7E` | `D8C82A3` | `D941BC4` | `D97D98E` |

### Higher-ranked omissions

The coverage report is a static pattern scan, not a count of all hooks. These
more-used unannotated entries were inspected before the ten above and remain
without a prototype:

| ID | Missing evidence |
|---|---|
| 48 `PhysicsBody::IntegratePosition` | Native callers supply at least seven positions, but the large split body's complete output and return contract was not established. |
| 1061 `ResourceLoader::LoadAndDispatch` | The body forwards two opaque register values and two stack dwords to an indirect virtual target, and a third stack dword to the loader. A typed native caller and downstream argument contracts were not established, so the forwarded arguments are not classified. |
| 167 `WarehouseUi::HandleEvent` | RDX/R8 pass into a base call and the complete positional and return contracts were not established. |
| 624 `UiStage::RequestClose` | The incoming first position and usable result were not fully classified through every path. |
| 625 `UiInputContext::SetStageBlock` | The key and byte are observed, but cleanup/refresh paths leave the return contract unclassified. |
| 628 `UiStage::PostControlCommand` | Six positions are observed, but the native wrapper/payload contract and usable return across both dispatch paths remain incomplete. |
| 668 `InteractionOwnership::CheckTakeOrSteal`, 720 `Wanted::CheckCrimeTarget` | These IDs resolve to the same body on the supplied builds. R9 is forwarded into a prerequisite and its complete type and meaning were not established. The broad predicate is not a theft-only verdict. |

Do not use these partial observations as a prototype, or to enable the
existing storage, theft, actor-scope or stat-change refusals. Recheck the
missing native caller, entry/tail paths and every listed build before adding
one later.

## Top-ranked IDs (third review)

This review takes the next unannotated function IDs in the supplied
1.0.0.3479 Nexus coverage report, excluding the explicitly deferred IDs and
functions already carrying a prototype. The report counts pattern matches,
not necessarily hooks. The eight completed two-mod entries precede the two
one-mod entries in report order. ID 78, which also has one mod, was examined
before the latter two and remains unannotated below.

The supplied 2976/3392 memory images and 3424/3446/3460/3462/3479 disk images
were read only. Each image's PE timestamp and image size matched its build
record. The table gives stored **RVAs**, followed by a native call witness in
the second table; these are for offline review, not mod addresses. Each
stored entry starts at the body shown, with no entry jump. The distinct ID 121
and the 1080 jump entries in the third table were followed into their bodies.
Review included their native callers, all ordinary return paths, the chained
`.pdata` ranges for 1127 and the frames around stack inputs. No game or mod
was run. Matching an address or a prototype does not change BSX's checked-ID
approval, permit a Lua call, establish thread affinity or establish gameplay
completion.

### Entries and callers

Build columns are 2976 / 3392 / 3424 / 3446 / 3460 / 3462 / 3479. For 1006
on 2976 and for 1080, the caller reaches the recorded body through the jump
entry in the next table. Other caller RVAs directly call the recorded body.

| ID | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1006 | `F4947F0` | `DA7F5C0` | `DBF6B80` | `D944930` | `D8E0EA0` | `D94ACF0` | `D995020` |
| 1014 | `12C68B0` | `149F7E0` | `14A0910` | `14A1420` | `14A4530` | `14A4530` | `14A44E0` |
| 1026 | `13A7BD0` | `15866F0` | `1587820` | `15883D0` | `158B4E0` | `158B4E0` | `158B490` |
| 1064 | `2130D70` | `22F0270` | `22F14F0` | `22F26A0` | `22F5BE0` | `22F5EF0` | `22F5EA0` |
| 1076 | `12C6A80` | `149F9C0` | `14A0AF0` | `14A1600` | `14A4710` | `14A4710` | `14A46C0` |
| 1080 | `E4283B0` | `CE55C60` | `CF345F0` | `CD4A620` | `CC8BFE0` | `CC88130` | `CD0E9D0` |
| 1127 | `394E60` | `3E4F00` | `3E5000` | `3E5040` | `3E54C0` | `3E54C0` | `3E54C0` |
| 1132 | `12D1340` | `14A9980` | `14AAAB0` | `14AB5C0` | `14AE6D0` | `14AE6D0` | `14AE680` |
| 321 | `20D3460` | `228DD50` | `228EFD0` | `2290180` | `2293600` | `2293600` | `22935B0` |
| 323 | `35CD990` | `3893470` | `3894A20` | `3896320` | `3899E50` | `389A210` | `389A140` |

| ID / caller | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1006 | `367E35` | `98E9DE7` | `9A6719B` | `97D4308` | `97CF89E` | `98138AD` | `98BFB1D` |
| 1014 | `3CA2F8` | `432A37` | `432B37` | `432B77` | `432FF7` | `432FF7` | `432FF7` |
| 1026 | `3CA30C` | `432A4B` | `432B4B` | `432B8B` | `43300B` | `43300B` | `43300B` |
| 1064 | `9C7802` | `ACB2C2` | `ACBAC2` | `ACBB82` | `ACC592` | `ACC592` | `ACC562` |
| 1076 | `3DF764` | `42D17B` | `42D27B` | `42D2BB` | `42D73B` | `42D73B` | `42D73B` |
| 1080 | `180D208` | `19457B9` | `1946A19` | `19475E9` | `194A789` | `194A789` | `194A739` |
| 1127 | `102BE03` | `11D12C9` | `11D23B9` | `11D2C09` | `11D4419` | `11D4419` | `11D43C9` |
| 1132 | `12D3A82` | `14AD232` | `14AE362` | `14AEE72` | `14B1F82` | `14B1F82` | `14B1F32` |
| 321 | `50A11B` | `5BE79B` | `5BF02B` | `5BF09B` | `5BFA7B` | `5BFA7B` | `5BFA7B` |
| 323 | `AD143C` | `BDBBEC` | `BDC3EC` | `BDC4AC` | `BDD7DC` | `BDD7DC` | `BDD7AC` |

| Jump entry | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---|---:|---:|---:|---:|---:|---:|---:|
| ID 121 -> 1006 | `240B070` | `25F5C30` | `25F6EE0` | `25F8090` | `25FB810` | `25FBB20` | `25FBAD0` |
| Native thunk -> 1080 | `212A1F0` | `22E8D10` | `22E9F90` | `22EB140` | `22EE5E0` | `22EE5E0` | `22EE590` |

### Calling shapes and boundaries

All arguments below use their positional Win64 registers; the only stack
arguments among these ten belong to 1064. `out-pointer` identifies writable
storage, not a promise that an arbitrary buffer is a valid native object.

- **1006 `UsableItem::CopyBody`:** RCX is a constructed writable destination,
  RDX is a source, and RAX returns the destination even for self-copy. The
  checked item prefix is 0xC8 bytes. The first reset helper was followed:
  2976 reaches it through `240B480 -> F496B60`; later builds reach native
  reset bodies. They consume the destination and release/reset members before
  copying. Preserve construction, ownership and native cleanup; ID 121 and
  the body remain separate hook locations.
- **1014 `EnginePath::ConstructNormalized`:** RCX points to the writable
  one-pointer output, RDX to nullable NUL-terminated bytes, and R8B supplies
  flags. Every normal path returns RCX in RAX. The string's encoding,
  ownership, cleanup and calling thread remain native requirements.
- **1026 `ResourceReferencePath_Prefab::Construct`:** RCX is writable native
  destination storage, RDX is a source wrapper, and RAX returns the
  destination. The first base-constructor call uses those two inputs and
  retains the wrapper reference; the destination has writes through +0x68.
  Its complete size, cleanup and thread contract are not established.
- **1064 `InventoryOperation::ProcessItemValue`:** RCX/RDX/R8W/R9 carry the
  operation, four-byte writable status, u16 selector and item pointer. Entry
  stack +0x28 is a copied u16, +0x30 is a 16-bit value used by a signed
  comparison, +0x38 points to a writable native list descriptor, and +0x40
  to a 16-byte input descriptor. The list can acquire a 0x28-byte record;
  its ownership and the words' meanings remain unknown. RAX returns the
  supplied status pointer on the normal status paths. This is not a complete
  inventory transaction or permission to mutate from Lua.
- **1076 `String::ConstructNormalizedPath`:** RCX is writable one-pointer
  output and RDX is a source wrapper; both the retained-source and normalized
  paths return the output in RAX. Native string ownership and cleanup still
  apply, and the path interpretation is inferred.
- **1080 `ActorProperty::RollScaledValue`:** RCX is an actor or null, RDX a
  nullable second actor, and R8D a u32 key. The null path returns 1; the
  other paths compute a 32-bit EAX value. Native callers use that result as an
  unsigned loop bound. Signed intermediate arithmetic does not establish a
  nonnegative mathematical result for every input. Actor ownership, locks,
  thread and gameplay meaning are not established for an independent call.
- **1127 `StringStorage::FromNulTerminated`:** RCX is nullable text and RAX
  is a native string-storage pointer. A nonempty input goes through the
  allocator/copy path; null or empty returns the shared sentinel. Its three
  chained ranges include both returns on every build. The pointer's lifetime
  and release rules remain native contracts.
- **1132 `HandlerChain::TryHandlers`:** RCX is the context and AL returns a
  raw status byte. The body sets the saved return byte to 1, 2 or 3 on the
  checked paths; its native wrapper reads AL. The context must already own
  the writable status-byte pointer, handler list and referenced native
  objects. Their lifetime, status meanings and execution thread are unknown.
- **321 `FieldTime::EncodeProgressMilliseconds`:** RCX points to the five
  readable u32 calendar fields and RAX returns the u64 encoded progress.
  Both branches are leaf returns. This is not linear calendar milliseconds.
- **323 `UiControlManager::GetMenuTimeScale`:** RCX is a live UI list owner;
  XMM0 returns an f32 from the neutral constant, a descriptor or a native
  script virtual call. The first and second script calls may both run. The
  function is not pure or null-safe, and the UI/list/script lifetimes and
  calling thread must still be respected. No script policy is enabled.

For 1064, seven pushes followed by `lea rbp,[rsp-0xC40]` make RBP equal
entry RSP minus 0xC78 on every build. The four loads below therefore read
entry +0x28/+0x30/+0x38/+0x40, respectively. The +0x30 load is compared
as a **signed word**; this does not establish which negative values are valid.

| 1064 load | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---|---:|---:|---:|---:|---:|---:|---:|
| word `rbp+CA0` | `2130E63` | `22F0344` | `22F15C4` | `22F2774` | `22F5CB4` | `22F5FC4` | `22F5F74` |
| signed word `rbp+CA8` | `2130E1C` | `22F0300` | `22F1580` | `22F2730` | `22F5C70` | `22F5F80` | `22F5F30` |
| list `rbp+CB0` | `2130E6E` | `22F034F` | `22F15CF` | `22F277F` | `22F5CBF` | `22F5FCF` | `22F5F7F` |
| input `rbp+CB8` | `2130FC5` | `22F0492` | `22F1712` | `22F28C2` | `22F5E02` | `22F6112` | `22F60C2` |

For 323, the checked main-menu and world-map vtables (IDs 713/714) both
point at the following complete `movss`/`ret` leaf in their time slot. The
slot is +0x168 on 2976 and +0x178 later. Other script implementations and
their gameplay effects are not claimed by this witness.

| 323 script virtual | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---|---:|---:|---:|---:|---:|---:|---:|
| sampled leaf | `63DA70` | `6FE700` | `6FEE40` | `6FEE30` | `6FF970` | `6FF970` | `6FF970` |

### Entries left without a prototype

The explicitly deferred IDs from the two prior reviews were not reassessed.
The following otherwise higher-ranked entries remain without metadata:

| ID | Evidence still missing |
|---|---|
| 1009 `TimeWrap::SetCooldownDeadline` | The two direct callers ignore RAX, while different exit paths leave values from different operations there. A usable result contract is not established. |
| 1015 `BasicsResourceLoader::HasMatchingChild` | No identified native indirect caller was verified here; the loop forwards the query and unchanged argument registers into child virtual calls. Their complete positional contract remains unclassified. |
| 1016 `EngineBuffer::ReleaseStorage` | EAX is cleared on the inspected exits, but a meaningful result contract was not established from the cleanup and callers. |
| 1060 `TrocTrRotateActorReq::Handle` | The vtable entry and body are present, but an identified indirect dispatcher and its complete forwarded argument contract were not verified across all builds. |
| 1097 `AppearanceTableDataAsyncLoadingTask::LoadTable` | The large body and its wrapper were inspected, but the complete forwarded-register and return-path contract was not established across all paths. |
| 1102 `ItemDye::ProcessEquippedItem` | The complete stack-input and return contract of the large processing body remains unclassified. |
| 1104 `RecordQueue::EnqueueTypeZero` | The middle positional argument and a usable return are not established; callers shown do not initialize a distinct second input. |
| 1105 challenge UI `InitializeBindings` | Its status output is observed, but an identified native indirect caller and complete forwarded contract were not verified on every build. |
| 1116 `InventoryOperation::RunCheckedSequence` | Additional stack words/bytes and their complete downstream contract remain unclassified. |
| 1126 `ServerMercenaryClan::ProcessHireTarget` | Mode bytes, the full downstream positional contract and all result paths were not classified. |
| 1129 `ObjectState::SetFlagAndNotify` | Normal paths can tail-call a helper or return with different incidental register contents; a usable result contract was not established. |
| 1130 `ActorUpdateBatch::DispatchRecords` | A lock-interface virtual call receives unchanged registers; its complete target/forwarded-argument contract was not established. |
| 1131 `FilteredRecordCollector::StoreLowest` | No identified indirect caller and no usable return contract were established; its initial filter call also needs a complete forwarded-input check. |
| 78 `Appearance::NaturalPipeline` | The documented 2976/later R9B difference and the complete return contract remain unresolved. |

These partial observations do not relax actor-scope, stat-change, storage,
theft/detection, policy or any other Lua refusal. They do not provide a new
native callable API or change any existing Lua implementation.

## Top-ranked IDs (fourth review)

This review continues in the supplied 1.0.0.3479 coverage report's order,
excluding existing prototypes and the omissions from the three reviews above.
All remaining candidates in this portion of the report have one mod match;
the count is a pattern-scan observation, not a count of confirmed hooks. Ten
complete shapes are recorded below; intervening incomplete candidates remain
without prototypes. No IDs or build values were added.

The supplied 2976/3392 memory images and 3424/3446/3460/3462/3479 disk images
were read only. Each PE timestamp and image size matched its database record.
For every stored value, the review opened the entry, followed direct entry
jumps, included chained `.pdata` ranges and checked native callers, forwarded
inputs, stack positions and normal returns. The table gives the stored entry
and a decoded native call RVA (`entry / call`); for 1010 the call reaches the
entry through the jump in the next table. A dash means no stored value on
2976, not that the function is absent there. RVAs are review witnesses, not
addresses to embed in mods.

| ID | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 801 | - | `8027B0 / 11308A9` | `802FE0 / 1131999` | `803010 / 1132279` | `8039B0 / 1133989` | `8039B0 / 1133989` | `8039B0 / 1133939` |
| 1002 | `17AE4B0 / 17AE15F` | `18E0AE0 / 18E07AF` | `18E1D40 / 18E1A0F` | `18E2910 / 18E25DF` | `18E5A20 / 18E56EF` | `18E5A20 / 18E56EF` | `18E59D0 / 18E569F` |
| 1003 | `2404810 / 150076A` | `25EEE30 / 1703FAF` | `25F00E0 / 17050DF` | `25F1290 / 1705C8F` | `25F4A10 / 1708D9F` | `25F4D20 / 1708D9F` | `25F4CD0 / 1708D4F` |
| 1005 | `2408860 / 9C5C35` | `25F3440 / AC94D5` | `25F46F0 / AC9CD5` | `25F58A0 / AC9D95` | `25F9020 / ACA8E5` | `25F9330 / ACA8E5` | `25F92E0 / ACA8B5` |
| 1007 | `27B0B70 / 27805A8` | `29E2E70 / 29AEF18` | `29E4100 / 29B01A8` | `29E52D0 / 29B1378` | `29E88F0 / 29B4928` | `29E8C20 / 29B4C58` | `29E8BD0 / 29B4C08` |
| 1008 | `1ADA190 / 17521F2` | `1C4D620 / 187A84A` | `1C4E880 / 187B8EA` | `1C4F8B0 / 187C49A` | `1C52990 / 187F5AA` | `1C52990 / 187F5AA` | `1C52940 / 187F55A` |
| 1010 | `103BE8E0 / 287A456` | `E6CA410 / 2AC9987` | `E8707D0 / 2ACAC17` | `E5F1B90 / 2ACC3A7` | `E4EAE00 / 2ACF967` | `E50B440 / 2ACFC97` | `E545F00 / 2ACFC47` |
| 1017 | `14203F0 / 882A7` | `15FD760 / 8A267` | `15FE890 / 8A267` | `15FF440 / 8A267` | `1602550 / 8A267` | `1602550 / 8A267` | `1602500 / 8A267` |
| 1018 | `28F23F0 / 2A82D06` | `2B4FF10 / 2D051DB` | `2B51690 / 2D0680B` | `2B52E20 / 2D0815B` | `2B563E0 / 2D0BCAB` | `2B56710 / 2D0BFDB` | `2B566C0 / 2D0BF8B` |
| 1020 | `1364780 / 1E44B4` | `1540810 / 211CF4` | `1541940 / 211CF4` | `1542450 / 211D34` | `1545560 / 2121B4` | `1545560 / 2121B4` | `1545510 / 2121B4` |

### Calling shapes and limits

Arguments are in positional Win64 order. Writable outputs are native objects
or storage, not a promise that an arbitrary buffer is valid. Except for 1002's
fifth input, none of these shapes consumes an entry-stack argument.

- **801 `CharacterCustomizationController::NormalizeDecoration`:** RCX is
  the controller, EDX the unsigned index and R8B the requested byte. The
  protected body overwrites R9 before use. It returns either `0xFF` or the
  selected/clamped byte in AL; the UI caller passes AL to 800. A valid
  controller and table/index remain native preconditions. The 2976 value is
  missing and is not in `checked_builds`.
- **1002 `StatusComponent::ApplyKeyedDelta`:** RCX is the container, DX the
  ordinal, R8 an opaque 64-bit native time, R9 the signed delta and entry
  `[RSP+0x28]` a nullable source-context pointer. The two native branches
  return a status byte in AL; the status's full meaning is not claimed. The
  original R8 is saved in R15 and forwarded on the regenerating branch. On the
  other branch R15 is overwritten with an entry-array address before that
  address is dereferenced; those dereferences do not make the time a pointer.
  Scope, actor identity and calling thread remain unestablished.
- **1003 `BinaryReader::ReadThreeQwordsAndDword`:** RCX is the reader and RDX
  is an output of at least `0x1C` bytes. Four reader virtual calls write 8,
  8, 8 and 4 bytes; failure returns AL=0 and complete success AL=1. The
  reader slot is `+8` on 2976 and `+0x28` later. A failure can leave partial
  output; the record's semantics and lifetime are unknown.
- **1005 `InventoryBucket::AdjustExpansion`:** RCX is the bucket, RDX a
  writable four-byte result, and R8W is sign-extended as an i16 adjustment.
  Every ordinary path writes the result and returns its pointer in RAX.
  Definition fields differ on 2976; the input shape does not. The adjustment's
  gameplay semantics, ownership and safe mutation context remain unproven.
- **1007 `InventoryOperation::RemoveSlotRecords`:** RCX is the native
  operation and RDX the writable four-byte result returned in RAX. The body
  writes zero on its empty/absent-holder path or the first nonzero native
  removal status. A normal return does not establish atomic removal or a safe
  independent transaction; the operation and its records need native lifetime.
- **1008 `KeyedPointerMap::Find`:** RCX is the map and EDX an unsigned key;
  RAX is a stored pointer or zero. The native caller consumes the pointer.
  The pointee is borrowed and its ownership and synchronization remain unknown.
- **1010 `SaveRequest::WriteSlotGuarded`:** RCX is the actor, RDX a writable
  four-byte result, R8D the slot and R9 a native options pointer. All ordinary
  returns put the original result pointer in RAX. A caller constructs the
  options on its stack. Zero can be written without invoking the writer, so it
  does not prove a completed or durable save. Do not invent actor/options
  objects, bypass the native busy guard or call this from Lua.
- **1017 `StringStorage::Allocate`:** ECX is an unsigned 32-bit length and
  RAX the allocated native string-storage record. On 2976 it selects the
  allocator through TLS directly; later entries first call the TLS initializer,
  whose reachable body was followed. That helper does not consume incoming
  arguments. Allocation failure behavior, length limits, ownership and release
  must follow the native contract.
- **1018 `ServerActor::Construct`:** RCX is writable destination storage,
  RDX an opaque pointer passed to the base constructor, and RAX the
  destination. The first base entry is a jump; its body forwards RDX to the
  second base, which stores it at destination `+8`. The lock constructor was
  also followed and overwrites RDX before using it. The complete object size,
  allocator, meaning/lifetime of the second pointer and calling thread remain
  native requirements.
- **1020 `Hash::Bytes32`:** RCX points to input bytes, RDX is the unsigned
  64-bit length and EAX the 32-bit hash. The three alignment paths each use a
  13-entry tail switch; all table targets were checked within the body. An
  aligned three-byte tail reads four bytes and masks the high byte, so three
  readable bytes alone are insufficient. Buffer validity and portability are
  not established by the calling shape.

For 1002, five pushes followed by `lea rbp,[rsp-0x2F]` make RBP equal entry
RSP minus `0x57` on every build. Therefore `[rbp+0x7F]` is the fifth entry
argument. These are the two pointer loads in the two branches:

| Build | First load | Second load |
|---|---:|---:|
| 2976 | `17AE699` | `17AE7D1` |
| 3392 | `18E0CB8` | `18E0DF0` |
| 3424 | `18E1F18` | `18E2050` |
| 3446 | `18E2AE8` | `18E2C20` |
| 3460 | `18E5BF8` | `18E5D30` |
| 3462 | `18E5BF8` | `18E5D30` |
| 3479 | `18E5BA8` | `18E5CE0` |

### Jump, downstream and switch witnesses

The 801 stored entry is itself a direct jump to the listed body. The 1010
stored entry is a body; the listed native call reaches it through a separate
padded jump. Other stored entries in the first table begin at their bodies.

| Build | 801 body | 1010 caller's jump entry |
|---|---:|---:|
| 2976 | - | `28FC9F0` |
| 3392 | `922F2E0` | `2B5AF60` |
| 3424 | `9354300` | `2B5C6E0` |
| 3446 | `91731E0` | `2B5DE70` |
| 3460 | `90B9FF0` | `2B61430` |
| 3462 | `91E1440` | `2B61760` |
| 3479 | `9235820` | `2B61710` |

The following table gives 1018's first base entry and body, then its second
base; 1002's regenerating helper entry and body, then its inner scalar/time
helper. The latter tests the delta's sign, passes the saved time to the
time-aware reader and returns AL; the wrapper propagates that byte. On 2976
the inner helper itself starts with a jump. The 1020 columns are the three
13-entry tail-switch tables, whose entries target decoded instructions before
the tables within the same function.

| Build | 1018 first base entry -> body / second base | 1002 helper entry -> body / inner entry -> body | 1020 switch tables |
|---|---|---|---|
| 2976 | `2067DD0 -> E0BA930 / 1434920` | `17B3230 -> C7E0860 / 17B3E10 -> C7E7960` | `1364C68 / 1364C9C / 1364CD0` |
| 3392 | `221C3F0 -> CB59EF0 / 1611C30` | `18E5BB0 -> B7945B0 / B79BBF0` | `1540CF8 / 1540D2C / 1540D60` |
| 3424 | `221D630 -> CC0E6A0 / 1612D60` | `18E6E10 -> B8D8310 / B8DBDD0` | `1541E28 / 1541E5C / 1541E90` |
| 3446 | `221E7E0 -> CA86370 / 1613910` | `18E79E0 -> B75F300 / B763F80` | `1542938 / 154296C / 15429A0` |
| 3460 | `2221BA0 -> C9C8BE0 / 1616A20` | `18EAAF0 -> B5AB4C0 / B5B0C60` | `1545A48 / 1545A7C / 1545AB0` |
| 3462 | `2221BA0 -> C9AFF00 / 1616A20` | `18EAAF0 -> B5D5B40 / B5D7FC0` | `1545A48 / 1545A7C / 1545AB0` |
| 3479 | `2221B50 -> CA04FF0 / 16169D0` | `18EAAA0 -> B6BC590 / B6C1840` | `15459F8 / 1545A2C / 1545A60` |

The 1018 base-lock constructors are `1371960 / 154DC40 / 154ED70 / 154F880 /
1552990 / 1552990 / 1552940`, in build order. The 1017 pre-allocation TLS
helpers on 3392 through 3479 are `154FAF0 / 1550C20 / 1551730 / 1554840 /
1554840 / 15547F0`; 2976 performs that TLS selection inline. The TLS helper
sets its own inputs before calling initialization routines.

On 3479, 1010's protected comparison computes zero from the immediate and
dword at `E545FED / 12D3BB3A`; its epilogue computes the original `0x60` stack
allocation from the operands at `E54605D / DA9A050`. The original result
pointer remains in RAX across that epilogue.

For 1005, the first definition lookup consumes a pointer to the bucket's key
on 2976 and the copied key in EDX on later builds; it does not consume the
saved result pointer as an additional input. For 1007, the holder lookup
consumes the actor, and the removal call supplies its own result, selector,
signed slot and stack amount. The removal entries below jump to the listed
split bodies. These helper checks do not extend the separately published
`checked_builds` of IDs 45 or 261.

| Build | 1005 definition lookup | 1007 holder lookup (45) | 1007 removal entry -> body (261) |
|---|---:|---:|---|
| 2976 | `4A2500` | `212A150` | `212DF30 -> E442030` |
| 3392 | `553EA0` | `22E8C70` | `22ED1B0 -> CE5A300` |
| 3424 | `554730` | `22E9EF0` | `22EE430 -> CF42E20` |
| 3446 | `5547A0` | `22EB0A0` | `22EF5E0 -> CD54A40` |
| 3460 | `555160` | `22EE540` | `22F2B20 -> CC98190` |
| 3462 | `555160` | `22EE540` | `22F2E30 -> CC8DE10` |
| 3479 | `555160` | `22EE4F0` | `22F2DE0 -> CD1A9C0` |

### Entries left without a prototype

These intervening entries were not complete enough to annotate in this
review. The stated gaps are limitations of this review, not assertions that
the functions cannot be analyzed later.

| ID | Evidence still missing |
|---|---|
| 606 `Appearance::EvaluatePostfixRule` | The body has two observed inputs and a predicate-like return, but an identified native indirect caller and its complete forwarded-input contract were not verified on all builds. |
| 721 `Detection::EvaluateTarget` | The complete stack inputs and forwarded native-scope/callback contract were not classified. The broad predicate is not a theft-only verdict. |
| 730 `PetUi::HandleSummon` | Different cleanup paths leave incidental results; a usable return contract was not established. |
| 734 `CommonMercenaryClan::UnsummonMember` | The two mode bytes are visible, but the usable return after native scope cleanup remains unclassified. |
| 735 `ServerMercenaryClan::Unsummon` | The indirect vtable route and scope cleanup were observed, but its complete caller and return contract were not established on every build. |
| 741 `ServerSubLevelActorComponent::ProcessExperienceDelta` | The complete register/stack inputs and return of the large native propagation path were not classified. |
| 753 `Friendly::SetPetRecord78` | The key and record inputs are observed; the several copy/lookup paths do not establish a usable return. There is no stored 2976 value. |
| 800 `CharacterCustomizationController::SetDecoration` | The fourth byte is passed by address into another helper; the complete forwarded contract and usable return on every path remain unclassified. |
| 802 `CharacterCustomizationController::QueueMeshChange` | Its entry jump and split copy/growth body were followed, but the usable return and allocation-failure contract remain unclassified. |
| 1001 `StatEntry::SetCurrentBody` | The inputs are visible, but native callers and all split return paths do not establish a usable return contract. |
| 1004 `WindowsRWLockBase::Acquire` | The shared branch tail-calls the OS lock and the exclusive branch performs other work; the complete indirect-caller and return contract was not established. |
| 1013 `ConditionData_IsAboveRoad::Evaluate` | An identified native indirect caller and the complete forwarded/result contract were not verified across all builds. |
| 1019 `SceneObjectServer::ReflectionCreate` | The reflection vtable entry is identified, but the indirect caller and complete incoming positions were not verified on all builds. |

None of these observations changes BSX checked-ID approval, grants Lua native
calls or relaxes the actor-scope, stat-change, storage, theft/detection or
policy refusals. The images, mods and game were not executed.


## Top-ranked IDs (fifth review)

The 3479 coverage report orders these functions by its scanned mod matches;
each remaining entry in this portion has one match. This count is not proof
that the mod hooks the function, or a complete count of users. The four
previous reviews' existing prototypes and all of their explicit omissions were
excluded. Ten calling shapes are added here; the intervening incomplete
entries below remain unclassified. No IDs, build values or BSX checked-ID
approvals were added.

The two supplied cddumps and five supplied EXEs were opened read-only. Each
PE timestamp and image size matched its build record. For every table cell,
the stored entry was decoded and its native caller was decoded from its
`.pdata` range. These entries are direct bodies, not entry jumps. The review
included every chained range, the direct and indirect branch paths, the
entry-stack translations below, and ordinary return paths. For the indexed
switches in 1038 and 1043, all 12 and 47 reachable table edges, respectively,
were checked on **each** build against decoded instruction starts. Targeting
the same address by an indirect dispatch does not establish lifetime or
permission to call it. RVAs below are review witnesses, not mod constants.

| ID | Name | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---:|---|---|---|---|---|---|---|---|
| 1025 | `hknpHeightFieldShape::Construct` | `42B2EF0 / 430B814` | `45A9420 / 4601D44` | `45AADE0 / 4603704` | `45AC6E0 / 4605004` | `45B0210 / 4608B34` | `45B07F0 / 4609114` | `45B0720 / 4609044` |
| 1028 | `NativeByteBuffer::AllocateOrReuseTerminated` | `1326400 / AA9239` | `15001E0 / BB39EA` | `1501310 / BB41EA` | `1501E20 / BB42AA` | `1504F30 / BB523A` | `1504F30 / BB523A` | `1504EE0 / BB520A` |
| 1038 | `DisplayText::BuildTextWithFractionSuffix` | `1F293A0 / E5A864` | `2108410 / E061E7` | `2109670 / E06A07` | `210A6A0 / E06AA7` | `210DA70 / E07F07` | `210DA70 / E07F07` | `210DA20 / E07EB7` |
| 1039 | `EquipmentSelection::CheckSlotRequirements` | `20C6CA0 / 373355` | `2281360 / 3BE0C5` | `22825E0 / 3BE1C5` | `2283790 / 3BE205` | `2286C10 / 3BE685` | `2286C10 / 3BE685` | `2286BC0 / 3BE685` |
| 1043 | `CommonTargetActorComponent::CheckActorCondition` | `22147A0 / 7475F4` | `23DF360 / 820E64` | `23E05F0 / 821694` | `23E17A0 / 8216C4` | `23E4F20 / 822064` | `23E5230 / 822064` | `23E51E0 / 822064` |
| 1045 | `FrameTimer::AdvanceScaleCurve` | `9514A0 / AD181A` | `A3FC50 / BDBFCD` | `A40480 / BDC7CD` | `A40540 / BDC88D` | `A41090 / BDDBBD` | `A41090 / BDDBBD` | `A41060 / BDDB8D` |
| 1052 | `IndexedValueTable::IsAtLeast` | `213EFA0 / 4FB5FB` | `22FF8D0 / 5AE36F` | `2300B50 / 5AEBFF` | `2301D00 / 5AEC6F` | `23053F0 / 5AF64F` | `23056A0 / 5AF64F` | `2305650 / 5AF64F` |
| 1053 | `Appearance::BuildEquipmentParts` | `981290 / 980F0B` | `A81F00 / A81B14` | `A82700 / A82314` | `A827C0 / A823D4` | `A83310 / A82F24` | `A83310 / A82F24` | `A832E0 / A82EF4` |
| 1054 | `IndexedEntries::GroupByKey` | `212ECC0 / 42D806` | `22EE180 / 4CD4EA` | `22EF400 / 4CD7EA` | `22F05B0 / 4CD85A` | `22F3AF0 / 4CE21A` | `22F3E00 / 4CE21A` | `22F3DB0 / 4CE21A` |
| 1067 | `Detection::CheckSpatialCandidate` | `20B74D0 / 20B34C1` | `226FB30 / 226BA69` | `2270D70 / 226CCA9` | `2271F20 / 226DE59` | `22752E0 / 2271219` | `22752E0 / 2271219` | `2275290 / 22711C9` |

Each cell is `stored entry / native call`. All seven builds have a stored
resolved or verified value for these ten IDs; the table is not evidence of an
in-game result.

### Arguments, returns and boundaries

Argument positions below follow Win64; `S` is RSP on entry. Pointers marked
writable refer to the native storage used by the caller, not arbitrary host
buffers. No thread, object lifetime, lock, allocation-failure or independent
call safety is inferred from the calling shape.

- **1025:** RCX is the writable shape, RDX a native input object, R8 points
  to a 16-byte vector input, and R9B is a stored byte. The fifth pointer is
  `[S+0x28]`, loaded at `[RBP+0x50]` after five pushes. The single normal
  return moves the destination to RAX. All five chained ranges have the same
  decoded instruction shape across the seven inputs. Shape ownership and
  physics-world lifetime are unknown.
- **1028:** RCX points to the modified buffer, EDX is the 32-bit requested
  length, and R8 is a pointer whose nullness selects an allocation path; the
  caller supplies an address. No entry-stack argument is read. RAX is the
  data pointer or zero on the checked invalid-existing-buffer path. The body
  writes terminators at `length` and `length+1`; allocation failure and the
  wrapping `length+2` computation are not established as safe.
- **1038:** RCX is the source, RDX a writable four-byte status, R8B the mode,
  and R9D the first formatted scalar. Four further inputs at `S+0x28`,
  `+0x30`, `+0x38`, `+0x40` are respectively a signed dword, text
  destination, writable four-byte classification output and pointer to a
  classification byte. Seven pushes and the frame setup make RBP `S-0x308`:
  body offsets `+0x330/+0x338/+0x340/+0x348` are those four inputs, while
  `+0x328` is the saved fourth register argument. The formatter's semantic
  labels and ownership remain unknown. Every normal return puts the original
  status pointer in RAX.
- **1039:** RCX is the equipment-related component, RDX a writable four-byte
  status, R8D a selector, and R9 a key-list descriptor. No entry-stack input is
  consumed. The early failure and cleanup exits return the original RDX in
  RAX. The list and component must remain valid; the exact native status and
  safe thread are unknown.
- **1043:** RCX is the target component, RDX an actor, R8D the category and
  R9B a mode; no entry-stack argument is consumed. The ordinary return is AL.
  Although many branches return zero or one, a switch case returns the byte
  read from actor status directly (`movzx eax,dil`), so the metadata is `u8`,
  not `bool`. The actor and nested scope must obey native lifetime and locking;
  this is not a theft-only verdict.
- **1045:** RCX is the timer, DL selects an array and the third position,
  XMM2, is the float increment. No stack input is consumed. The five linked
  ranges return a scalar in XMM0 on every normal path; the timer caller stores
  or divides that value. Its timing and scaling interpretation is inferred.
- **1052:** RCX is the table owner, RDX points to a u16 index and R8D is a
  signed threshold. The body compares a signed table dword and uses `setge`,
  returning a 0/1 result in AL. It acquires and releases a native read scope;
  its unchecked index and unbounded lock behavior are not safe Lua reads.
- **1053:** RCX is the appearance context, RDX writable four-byte status,
  R8 the first list wrapper, R9B an option, and `[S+0x28]` another list
  pointer. Seven pushes and frame setup make RBP `S-0x15A8`, so
  `[RBP+0x15D0]` is that fifth argument. Cleanup exits return the original
  status pointer in RAX. Both lists and their native records need their own
  lifetime/ownership contract; the appearance effect is not confirmed live.
- **1054:** RCX is a context, RDX writable four-byte status, R8 an object and
  R9 a list of 0x28-byte records. `[S+0x28/+0x30/+0x38]` carry an opaque
  pointer and two byte options, forwarded to the group helper. Eight pushes
  and frame setup make RBP `S-0x88`, so loads at `+0xB0/+0xB8/+0xC0`
  identify those slots. Normal success and error cleanup paths return the
  original RDX in RAX. Record meaning, helper side effects, ownership and
  thread remain unestablished.
- **1067:** RCX is context, RDX an object, R8 a candidate and R9B a selector.
  Four entry-stack arguments are a byte, two writable byte outputs and an
  in/out distance record. Five pushes plus the allocation translate body
  `[RSP+0xD0/+0xD8/+0xE0/+0xE8]` to `S+0x28/+0x30/+0x38/+0x40`.
  The distance-record pointer is saved before its incoming stack slot is
  reused for a local byte. Acceptance writes the two byte outputs and returns
  1; refusal returns 0 in AL. A distance is written even on later refusal.
  Detection and coordinate roles are inferred; this is not permission to
  bypass crime, detection, actor ownership or native scopes.

### Entries left without a prototype

| ID | Evidence still missing |
|---|---|
| 1021 `WeatherEffectScriptComponent::Update` | The identified virtual slot has no independently identified native caller here, and the normal result is not classified across all paths. |
| 1022 and 1023 `EngineConsoleCommandHandler::SetTimeOfDayLowerLimit` / `SetTimeOfDayUpperLimit` | These registered indirect callbacks have an early exit and a path that leaves the imported conversion's incidental register values; a usable return and fully identified native dispatcher are not established. |
| 1029 `Equipment::DispatchOccupiedSlot` | The no-match path and downstream-call path leave different incidental returns, and the forwarded record's complete native contract remains unclassified. |
| 1035 `TrBufferPoolValue::Allocate` | EDX carries the size, but the unused first positional input is not classified across the 2976 constructor delegation and later inlined path. |
| 1042 `Targeting::UpdateKeyBuckets` | Its final indirect virtual tail call leaves the full downstream result contract unknown. |
| 1044 `CommonTargetActorComponent::UpdateTargetKey` | Representative callers also prepare a trailing eighth byte while the inspected body does not read that slot; the native source signature and complete forwarded contract are not established. |
| 1047 `Appearance::ProcessFlaggedPart` | Its conditional native work and cleanup leave a usable return unclassified. |
| 1051 `ClientCharacterControlActorComponent::CheckConditionExtend` | The identified virtual entry forwards several inputs to a selected indirect callback; the callback's complete argument contract and an identified dispatcher were not verified on every build. |
| 1065 `ClientGimmickActorComponent::UpdateStateFromInput` | A byte output is visible, but the native return and forwarded helper contract remain unclassified. |

These omissions preserve all existing Lua scope-read, stat-change, storage,
theft/detection and policy refusals. Prototypes do not authorize Lua calls,
raw writes, FFI or gameplay changes. They also do not change exact-database
gates, guarded reads or BSX checked-ID approvals. No game or mod was run.

## Independent review

A separate review checked 39 of these prototypes on 2976, 3460 and 3479 (and any build where a review noted a difference): 38 hold. The prototype for ID 1132 was removed: on its empty-handler path an unidentified virtual target receives the incoming registers unchanged, so the complete input shape is not established. That doesn't prove extra arguments exist.

A second independent review checked the fifth review's ten prototypes on every stored build: eight hold as written. ID 1038's `first_scalar` is now `i32` (it reaches signed decimal formatting), and ID 1054's fifth argument is now an `out-pointer` (a vector is appended through it).

## Top-ranked IDs (sixth review)

The 3479 coverage report gives each remaining function here one scanned mod
match. A match is not proof of a hook or a complete census. Existing
prototypes and every earlier review's explicit omissions were excluded.
Nine shapes were complete; the intervening candidates below remain
unannotated. No ID, address value, BSX checked-ID approval or Lua capability
was added.

The two supplied cddumps and five supplied executables were read only. Each
image's PE timestamp and image size matched its build record. At each stored
entry, the body and all .pdata ranges were decoded; incoming registers,
entry-stack slots, normal returns and decoded native callers were checked.
All nine stored entries are bodies with one .pdata range. The caller of 1172
reaches its body through the jump stub shown below; bytes after that jump were
not decoded as part of the stub. RVAs here are review witnesses, not mod
constants. No game, mod or mod DLL was run.

### Stored entries and native caller witnesses

Each cell is entry / call. For 1172 it is body / call -> jump entry.
All cells are stored resolved or verified values checked for the calling shape.

| ID | 2976 | 3392 | 3424 | 3446 | 3460 | 3462 | 3479 |
|---:|---|---|---|---|---|---|---|
| 1072 | 1851010 / 375394 | 198B860 / 3C01A4 | 198CAC0 / 3C02A4 | 198D690 / 3C02E4 | 1990830 / 3C0764 | 1990830 / 3C0764 | 19907E0 / 3C0764 |
| 1081 | 2408140 / 212EFC1 | 25F2DC0 / 22EE491 | 25F4070 / 22EF711 | 25F5220 / 22F08C1 | 25F89A0 / 22F3E01 | 25F8CB0 / 22F4111 | 25F8C60 / 22F40C1 |
| 1082 | 3ED6790 / 641FE1 | 41CDF10 / 706531 | 41CF8D0 / 706C71 | 41D11D0 / 706C61 | 41D4D00 / 7077A1 | 41D52E0 / 7077A1 | 41D5210 / 7077A1 |
| 1085 | 214AB90 / 9DD512 | 230BF60 / AE139B | 230D1E0 / AE1B9B | 230E390 / AE1C5B | 2311A80 / AE266B | 2311D90 / AE266B | 2311D40 / AE263B |
| 1086 | 2AF0140 / 292F951 | 2D78BC0 / 2B91271 | 2D7A1F0 / 2B929F1 | 2D7BB40 / 2B94181 | 2D7F690 / 2B97741 | 2D7F9C0 / 2B97A71 | 2D7F970 / 2B97A21 |
| 1140 | 9918A0 / AA7FE6 | A927C0 / BB26C6 | A92FC0 / BB2EC6 | A93080 / BB2F86 | A93BD0 / BB3F16 | A93BD0 / BB3F16 | A93BA0 / BB3EE6 |
| 1150 | 21E9280 / 36B353 | 23B2730 / 3B41A3 | 23B39C0 / 3B42A3 | 23B4B70 / 3B42E3 | 23B82A0 / 3B4763 | 23B85B0 / 3B4763 | 23B8560 / 3B4763 |
| 1164 | 28FD6E0 / 104B9586 | 2B5BC70 / 2C9EE70 | 2B5D3F0 / 2CA0600 | 2B5EB80 / 2CA1F50 | 2B62140 / 2CA5A90 | 2B62470 / 2CA5DC0 | 2B62420 / 2CA5D70 |
| 1172 | 1042AAF0 / 2C3E4AD -> 2940EE0 | E739C00 / 2ED5910 -> 2BA4B30 | E8C3D70 / 2ED7110 -> 2BA62B0 | E638070 / 2ED8A60 -> 2BA7C00 | E542B40 / 2EDC5B0 -> 2BAB160 | E561AA0 / 2EDC8F0 -> 2BAB490 | E5B9D10 / 2EDC8A0 -> 2BAB440 |

### Arguments, returns and limits

Positions are Win64 order; S is RSP on entry. An output pointer identifies
native storage touched by the function, not permission to supply arbitrary
storage. Calling shape and address resolution do not establish lifetime,
ownership, thread, lock, rollback or gameplay behavior.

- **1072 Key128Registry::FindScope:** RCX is the registry, RDX an output
  0x20-byte scope and R8 points to a 16-byte key. The locked lookup helper
  initializes the scope; the wrapper returns RDX in RAX. Successful and failed
  scopes require native cleanup. Contention retries are unbounded; key and
  owner identities are unknown.
- **1081 InventoryBucket::ProcessItemEntries:** RCX is the bucket, RDX the
  writable four-byte status, R8 an actor-context pointer, and R9 an array
  descriptor for 0x28-byte entries. A downstream helper checks R8 for null on
  some paths; this does not promise null is valid throughout. S+0x28 points to a writable native
  collected-record array; S+0x30 and S+0x38 are byte options. The first
  affects a count check; the second checks item state. Normal success and
  refusal exits return RDX in RAX. The actor interpretation follows a
  downstream pointer walk; operation semantics, ownership and rollback are
  unresolved.
- **1082 UI::FindFirstClassMatch:** RCX is the search context, RDX a
  NUL-terminated narrow name, and RAX the first result or zero. A UI class
  selector is inferred from the dot-prefixed string and caller. Ownership,
  lifetime, selector scope and thread remain unproved.
- **1085 MercenaryClan::CheckMemberTimedStatus:** RCX is a clan-like context,
  RDX a writable four-byte status, and R8 a 64-bit member key. The lookup
  compares the full key; all normal exits return RDX in RAX. The status
  meanings and clan/member interpretation remain incomplete.
- **1086 ReserveSlot::UpdateItemByKey:** RCX is the context, RDX a writable
  four-byte status, R8D an unsigned 32-bit key, R9 an input record, and
  S+0x28 a pointer to a byte option. Normal failure and completion paths
  return RDX in RAX. Record format, side effects and transaction safety remain
  unproved.
- **1140 Appearance::BuildPartsForEquipmentSlots:** RCX is an appearance
  context and RDX a writable four-byte status returned in RAX. It walks native
  equipment and temporary items; the 2976 item-list offset differs from later
  builds. Eligibility, cleanup, ownership and thread remain native
  requirements.
- **1150 BuffRecord::ResolveDataEntry:** RCX is the record and RAX a selected
  pointer or zero. On 2976 the two definition helpers take pointers to
  selector words; later builds pass copied selectors. That difference does not
  change this wrapper's input. The first path has indexed access; no general
  null, bounds or lifetime guarantee is implied. The buff role is inferred.
- **1164 SaveRequest::ValidateCurrentPlayerSlot:** RCX is the actor-like
  receiver, RDX a writable four-byte status, R8 points to a 32-bit slot number,
  and R9 points to NUL-terminated 16-bit text. Normal exits return RDX in RAX.
  Native validation and the guarded writer do not prove a durable save.
- **1172 SaveLoad::LoadSlotDataWithEntryCheck:** RCX is the wrapper, RDX a
  writable four-byte status, R8 a pointer to an eight-byte comparison key, and
  R9D the 32-bit slot. It forwards that slot to 1073, whose checked
  comparisons use unsigned ranges, and returns RDX in RAX on normal paths.
  Key identity, context and load completion remain unproved. The body is
  protected and can move or be rewritten; static evidence does not prove live
  hook coverage.

For 1081, seven pushes and frame setup make RBP = S-0x308:
[RBP+0x330/+0x338/+0x340] are the fifth, sixth and seventh inputs. For 1086,
five pushes and frame setup make RBP = S-0x4A8; the fifth pointer is loaded at
[RBP+0x4D0] before its byte is read.

| Build | 1081 fifth / sixth / seventh input load | 1086 fifth pointer load |
|---|---|---|
| 2976 | 2408362 / 24085FA / 2408199 | 2AF0225 |
| 3392 | 25F2FF6 / 25F3398 / 25F2E1F | 2D78C8A |
| 3424 | 25F42A6 / 25F4648 / 25F40CF | 2D7A2BA |
| 3446 | 25F5456 / 25F57F8 / 25F527F | 2D7BC0A |
| 3460 | 25F8BD6 / 25F8F78 / 25F89FF | 2D7F75A |
| 3462 | 25F8EE6 / 25F9288 / 25F8D0F | 2D7FA8A |
| 3479 | 25F8E96 / 25F9238 / 25F8CBF | 2D7FA3A |

### Downstream witnesses

These are helper targets, not additional approved prototypes. The 1072 helper
initializes both successful and failed scopes. The 1081 helper dereferences
the forwarded actor context on its applicable path. The 1082 append helper
gets its own string and length inputs. The 1085 lookup compares a qword key.
Both 1150 definition helpers were checked because selector argument form
differs on 2976.

| Build | 1072 scope helper | 1081 actor helper | 1082 append helper | 1085 key lookup | 1150 definition helpers |
|---|---:|---:|---:|---:|---|
| 2976 | 18510F0 | 240CF90 | 393F50 | 2146170 | 66F680 / 3880A0 |
| 3392 | 198B940 | 25F7D30 | 3E3720 | 2306AA0 | 73E420 / 3DD520 |
| 3424 | 198CBA0 | 25F8FE0 | 3E3820 | 2307D20 | 73EB60 / 3DD620 |
| 3446 | 198D770 | 25FA190 | 3E3860 | 2308ED0 | 73EB50 / 3DD660 |
| 3460 | 1990910 | 25FD910 | 3E3CE0 | 230C5C0 | 73F4F0 / 3DDAE0 |
| 3462 | 1990910 | 25FDC20 | 3E3CE0 | 230C870 | 73F4F0 / 3DDAE0 |
| 3479 | 19908C0 | 25FDBD0 | 3E3CE0 | 230C820 | 73F4F0 / 3DDAE0 |

### Entries left without a prototype

These candidates occur between the added IDs in coverage order. The gaps
describe this review's evidence, not proof that the contracts cannot be
established later.

| ID | Evidence still missing |
|---|---|
| 1068 Detection::DispatchTimedDescriptors | The final helper and indirect callback do not establish a usable return. |
| 1069 Targeting::PropagateTargetRecords | Scope and callback paths leave different incidental register values; no usable return was established. |
| 1074 StringHandleArray::AppendMove | The final sentinel address remains in RAX, but the callers do not establish it as a usable result. |
| 1075 Memory::AllocateAligned | The body ignores RCX while native callers prepare R9 and extra stack positions; their complete types and source contract remain unclassified. |
| 1084 VehicleRegion::ContainsRelatedKey | The first helper reaches a virtual slot with incoming R8/R9 still live; the complete indirect target contract was not established. |
| 1088 KeyedInstanceMap::ForwardFloat | Split empty, miss and helper paths leave different incidental results; no usable return was established. |
| 1090 SceneObjectManager::CreateObjectFrom | The large branch tree reuses entry stack storage and forwards registers to an indirect virtual target; the full inputs and return paths were not classified. |
| 1095 AK::SoundEngine::PostEventByName | The exported body and stack inputs were inspected, but no independently identified native caller was found. |
| 1137 Inventory::GroupAndProcessItemEntries | A caller supplies an eighth word while positions six and seven are not read as inputs in the inspected body; their source types are not established. |
| 1160 PhysicsQuery::HasHitAtOrBelowThreshold | The first incoming position is unused; its source type was not established despite subsequent pointer arguments. |
| 1161 GameDataLoadUi::PrepareSelectedRecordModal | Modal/UI cleanup leaves the complete usable return unclassified. |
| 1162 GameDataLoadUi::PopulateListEntry | A null-control path returns without setting a result and other paths leave cleanup values. |
| 1163 GameDataLoadUi::RenderRecord | The complete stack inputs and normal result were not classified across all paths. |
| 1165 GameDataLoadUi::DispatchListEvent | Multiple tail dispatches leave the complete indirect-caller and return contract unclassified. |

Existing Lua scope-read, stat mutation, storage, theft/detection and policy
refusals remain in force. These observations do not authorize native Lua calls,
raw writes, FFI, game changes or an in-game validation claim.
