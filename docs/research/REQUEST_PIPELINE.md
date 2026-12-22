# Native client-to-server requests (IDs 335-349)

This map was **checked offline** on 1.0.0.2976, 3392, 3424, 3446 and 3460. Every new ID has one unique signature resolution on each image, checked against its callers, body or RTTI primary-vtable slot. Stored status is `resolved`. The descriptive names for framework/queue functions are analysis labels. These are game-function contracts, not additions to the CDAL/BSX C ABI or Lua API.

**Inferred, requiring live checks:** which native worker handles a particular request during gameplay, controlled-client/server actor correspondence during possession changes, safe plugin calling points, successful mutation and acknowledgement timing. Finding an address does not establish permission to call it from FRAME. The supplied 3460 live report observed stat mutation on a separate server thread; this offline work did not reproduce or extend that run.

## Request path and ownership

The following operations and branches are **checked on all five builds**:

1. Native client actions validate their state and invoke typed builders. `UsableItem::Use` (126), equipment equip/unequip (34/35), swap (101/104/105), and the discard builder (346) reach the same `ClientRequest::SendPacket` (335).
2. Builders serialize a stack packet: little-endian `u16 packet_id` at +0, actor-derived routing byte at +2, `u16 payload_length` at +3, payload at +5. Actor vfunc +0x168 supplies the routing byte; 0xFF prevents sending. This byte is not the full actor key. The native static `TrocTr*Req` object is a **receiver descriptor**, not the packet object supplied to 335.
3. The builder reads `ClientRequest::Framework` (336) once, tests framework +0x112 and calls 335 with session index 4, outer flag 0 and selector 0x10. `SendPacket` copies the packet into a native allocation and appends its pointer to the framework queue. Return status 0 means acceptance into that queue.
4. `ClientRequest::DrainSendQueue` (337) pops the queue, rejects stale session epochs and calls session vfunc +0x30. `NwVirtualSyncSession` slot 6 forwards the same allocation pointer into its peer queue. The virtual asynchronous session has a separate enqueue method; these are not interchangeable ownership contracts.
5. A native server transport loop pops dispatcher +0x20, strips the outer framing and calls `ServerRequest::DispatchPacket` (340). It returns the consumed transport allocation to dispatcher +0x78 for recycling. Pairing the active client peer queue with this server queue is a **live probe**; the existence of these native paths alone does not establish the currently selected session implementation.
6. Descriptor +0x1C controls execution. Mode 1 normally copies packet bytes into an owned native event and posts it to the keyed queue at dispatcher +0x38. **The allocation-failure branch falls through to immediate execution.** Mode 0 also executes directly in dispatcher context. Do not treat a descriptor mode as an unconditional thread guarantee.
7. `ServerRequest::DrainSimulationQueue` (349) pops keyed events and calls `ServerRequest::ExecuteQueuedEvent` (341). The executor reacquires native references, checks session generation, builds a temporary execution context and calls existing `Troc::Execute` (176), which invokes receiver vtable slot 2. The loop destroys owned event data after execution. Existing `Troc::DispatchEvent` (219) also selects immediate or queued execution; it is not a plugin callback scheduler.

**Checked descriptor fields:** +8 session index 4, +0xC packet ID, +0x16 selector 0x10, +0x18 minimum packet length 5, +0x1A maximum 0x7FC6, +0x1C route mode, +0x21 disabled byte. Receivers compare the header's payload length with the supplied packet length and parser consumption. Context +0x38 affects checking; it must not be fabricated to bypass validation.

**Checked transport allocation:** 0x8030 bytes, alignment 16; incoming packet copied at +3. +0x8000 is the buffer pointer; +0x8008/+0x800A lengths, +0x800C capacity, +0x800E internal-event flag, +0x8010 session index, +0x8014 selector, +0x8018/+0x8020 session epoch snapshots, +0x8028 self/ownership pointer. The input copy precedes the downstream capacity error path. This is not a safe arbitrary-buffer send API: bound the input before entering native code and never fabricate session indices. The native allocator consults thread-local state.

The sender, dispatcher and receiver statuses are different observations. A receiver can report parsing success after a handler declines the action. Later equipment/storage events may also come from restoration or other requests. There is no proven universal request token or completion future in this map.

The [storage UI map](STORAGE_UI.md) checks a separate native phase/stage-event path on all five builds (IDs 620-628). It does not establish an ordinary `open_storage` action, controlled-player ownership or FRAME affinity; do not substitute sender 335, a synthetic warehouse event or a forced visibility result.

## Register and stack contracts

All signatures below are **checked on all five builds**. They describe native argument positions, not complete C++ game types. Windows x64 uses RCX/RDX/R8/R9, then entry RSP+0x28, +0x30, +0x38 and so on. Preserve all registers/stack arguments and native returns when hooking. Treat `void` entries as having no meaningful application result.

| ID | Native contract |
|---|---|
| 335 | `int32_t* (Framework*, int32_t* out, uint32_t session_index, const byte* packet, uint16_t bytes, uint8_t outer_flag, uint16_t selector, uint64_t reserved_scratch)`; writes a zero to the last slot, so a caller must leave room for it ([PF-224](../pitfalls/README.md#pf-224-two-functions-write-to-a-stack-slot-their-callers-did-not-reserve)); returns `out`, transfers only its own allocation. Input packet/out storage can expire after return. |
| 336 | Global `Framework*` slot; dereference once. Borrowed, lifecycle-bound. |
| 337 | `void (Framework*, uint8_t transfer_packet_ownership)`; native drain, not a plugin entry point. |
| 338 | Global wrapper pointer; dereference twice to the keyed server-character manager. Borrowed. |
| 339 | `Scope* (Manager*, Scope* uninitialized_out, uint32_t full_actor_key)`; returns the 0x20-byte, 8-aligned output. |
| 340 | `int32_t* (Dispatcher*, int32_t* out, Session*, const byte* packet, uint16_t bytes, uint8_t outer_flag)`; native server context required. |
| 341 | `void (opaque_reserved, NativeEvent*, uint8_t reserved, uint8_t* continue_loop)`; RCX/R8B are homed but not consumed as inputs in the checked body. Writes 0 for a stop event with no descriptor, otherwise 1. Caller retains event-destruction responsibility. |
| 342-345, 347-348 | `int32_t* (Descriptor*, int32_t* out, ExecutionContext*)`; returns `out`. Receiver and borrowed context are native-owned, not client-callable objects. |
| 346 | `void (Actor*, uint32_t reserved, const uint16_t* external_bucket, const uint16_t* inventory_index, const int64_t* amount, const NativeDiscardDescriptor*)`; builds/sends synchronously, exposes no useful send result. |
| 349 | `void (opaque_reserved, const uint32_t* thread_id, KeyedQueue*, int32_t* pending_count, int32_t* active_count)`; internal loop until a native stop event, not a per-frame function or callback-post interface. |

**Checked execution structures:** event +0x48 session, +0x50 actor/context key, +0x54 session generation, +0x58 queue routing key, +0x60 descriptor, +0x68 packet length, +0x70 payload pointer and +0x78 owned-allocation flag. The executor builds context +0 native referenced context object, +8 session, +0x10 packet length, +0x18 packet pointer and initialized auxiliary fields through +0x39. Context +0 must not be assumed to be the controlled `ServerNormalInGameActor`: a request can obtain a different context actor/object and then resolve its actual target separately.

## Client key to server character

**Checked:** the stat-cheat and accumulated-input receivers read the global at ID 338, dereference its wrapper and call 339 with a full u32 key. On 3460 the global is **0x71B61A8**; the earlier note naming 0x71B61C8 is not the target of the instruction at 0x2EDE1E7.

Existing `CharacterManager::sInstance` (175) is a distinct global, 0x20 bytes above 338 on every checked build. Its 3460 value is 0x71B61C8. Neither the two wrapper pointers nor their runtime pointees have been shown to be interchangeable; 175 is unchanged by this mapping.

The lookup rejects invalid key classes, takes the manager's embedded +0x68 read lock and uses the low 20 bits to index the table. It then checks a character predicate and passes the **original full key**, with selectors 4 and 0x10, to actor vfunc +0xB8 to acquire a reference. Low-bit equality alone is insufficient. Its output is vptr +0, actor +8, valid byte +0x10, mode +0x11 and state +0x18. A nonnull actor with valid=0 is unusable. The manager lock is released before returning; the reference does not lock actor fields.

**Helper sketch, not implemented:** a future `game.player.server_stats()` could copy the current controlled client's `Actor::Key` (306) under the existing client read contract, enqueue the key with a host generation token, then perform 338/339 at an observed safe server callback. Require both valid scope and expected server type; acquire `ReadLockScope::Acquire` (319) on the actor's lock, copy bounded values from actor components +0x68 -> status +0x20 -> container +0x18, release the read lock, and always release the constructed actor scope through `ClientActorScope::Release` (305). The native release body is shared by these server callers despite its existing client-prefixed name. Return only copied POD data to the Lua/FRAME thread. No borrowed pointers or scopes cross the queue or script callback.

**Inferred/unresolved:** whether a controlled client key always identifies the desired server character across saves, respawns and possession switches; which server callback is safe; which stat reads require additional native synchronization. Guarded memory reads cannot replace reference ownership, locking or correct TLS. This map does not authorize cross-thread lookup or direct stat mutation from FRAME.

## Concrete requests

Packet IDs and payload widths below are **checked on each of the five builds**. “Later” means exactly 3392, 3424, 3446 and 3460. The receiving class is `pa::TrocTr<Name>Req`; `Receive` is the catalog's label for its primary-vtable slot 2.

| Name | 2976 | Later | Route | Payload / native action |
|---|---|---|---|---|
| UseItem (342) | 0xB27 | 0xBF4 | 1 | Widths 4,8,4,2,2,8,4,1,4,1: full actor key, instance identity, native item/inventory/use selectors. Total payload 38 bytes. Use the existing validated ID 126 action once its calling context is proven. |
| EquipItem (343) | 0x86D | 0x87B | 1 | `u16 external_bucket, u16 inventory_index, u16 tag`; session-selected actor. ID 280 requires `InventoryItemView`, whose row is +8 and index +0xCA, then uses ID 34. |
| UnequipItem (344) | 0x848 | 0x92F | 1 | `u16 tag`; session-selected actor; client ID 35. |
| SwapEquipSlotToOtherSlot | 0xB14 | 0x84D | 1 | Two u16 tags; client 101/104/105. This mapping does not establish the combat weapon-switch semantics. |
| DiscardItem (345/346) | 0xAA5 | 0xA42 | 1 | `u16 external_bucket, u16 index, i64 amount`, then a native structured descriptor. No explicit actor key in those scalar fields. |
| VaryStatCheat (347) | 0xA8F | 0x916 | 1 | `u32 actor_key, u32 external_stat_key, u8 operation, i32 amount, u8 mode_a, u8 mode_b`. Client builder not identified. |
| VaryStatByAccInput (348) | 0x885 | 0xA05 | 0 | `u32 actor_key, u32 external_stat_key, i64 accumulated_input`. Calls a different native stat mutator with a scalar value, realm time and a null fifth argument. |
| UseItemReserveSlot | 0xAD8 | 0x847 | 1 | Receiver identified; client builder and complete helper ABI not established. |
| UseItemByItemInfo | 0x8DD | 0x9FF | 1 | Separate item-definition route; receiver/builder identified. It is not interchangeable with instance-based UseItem. |

**Checked use-item builder ABI:** actor RCX; reserved u32 EDX; actor-key pointer R8; u64 instance-ID pointer R9; stack pointers to u32 item external key, u16 index, u16 external bucket, u64 opaque use parameter, u32 opaque parameter, u8 flag, u32 secondary external key and u8 flag. This is twelve arguments, all payload arguments by pointer. Some flag/selector meanings remain **unresolved**. Native ID 126 does item/state/effect selection before this builder; a future `game.inventory.use(instance_id)` should preserve that validation and report “requested” until a matching effect/inventory observation is established.

The existing ID 126 contract is eight arguments: inventory holder RCX, writable i32 result RDX, actor R8, u16 storage selector R9W, then u16 slot index, u64 quantity-like value, u16 use parameter and writable auxiliary-result pointer. The quantity meaning and complete auxiliary layout remain unresolved; callers initialize/read at least byte +0 and u16 +2. This map checks its direct edge to the typed UseItem builder on all five images and preserves the existing argument contract. Do not replace it with a one-argument or bool-returning helper.

**Checked equip/unequip builder ABIs:** equip takes actor, reserved u32, pointers to u16 external bucket, u16 index and u16 tag (fifth argument on stack). Unequip takes actor, reserved u32 and a u16-tag pointer. Swap takes actor, reserved u32 and two u16-tag pointers. A future equip helper should resolve the current owned indexed item view, use the native wrapper, and correlate a later equipment result. Request return alone does not establish completion. Do not reuse a session for another actor or retain an item view across mutation.

**Checked discard limitation:** the descriptor layout changes across builds. The 2976 serializer reads byte +0xE0 (at least 0xE1 readable source bytes); 3392/3424/3446/3460 read byte +0xDD (at least 0xDE), with different nested transform/state fields. These are observed lower bounds, not complete object sizes. A common layout or valid construction contract is not established. It is not a float position buffer, and ID 134's 0x28-byte output is insufficient. A future `game.inventory.drop(instance_id, count)` must first recover the validating native caller's full descriptor setup and ownership, then prove removal/world-item acknowledgement. ID 346 is an observation anchor until then.

**Checked stat-cheat limitation:** the handler rejects a zero key, consults a capability component reached through the native context, calls its vfunc +0x140 with selector 3, then performs keyed lookup and external-key-to-row mapping. It contains signed-amount *1000 and percentage branches, plus conditional calls to ID 10 with all eleven arguments. The exact capability meaning, full operation/mode enumeration, client builder and HP/stamina external keys remain **unresolved**. Its source pointer is taken from native execution context; this path does not justify substituting a guessed actor/source object. Do not bypass the gate or implement `set_hp` from this receiver.

**Checked accumulated-input limitation:** mode 0 can execute immediately in the transport dispatcher, so the observed thread used by one sampled ID 10 path cannot be generalized to this mutator. A future stat helper needs independent live timing/TLS and scaling evidence. No dedicated rest/heal request was established. Consumable requests may cause HP/stamina changes, but the particular item's server effect, costs and replicated outcome require a trace; do not infer them from a packet name.

## Posting work and required live probes

**Checked:** native typed-event queues exist, including the keyed queue drained by 349. **Not established:** any `post(callback, void*)` API suitable for plugins. This is a bounded negative finding, not proof that no scheduler exists elsewhere. Creating a fake Troc descriptor/event or copying server TLS into a FRAME callback has no supported construction, shutdown or ownership contract here.

A possible host-owned queue of copied, permission-checked requests, drained from a proven server callback through CDAL hooks, is **a design sketch only**. It would require generation cancellation, bounded work, unload synchronization, reentrancy rules and completion delivery back to FRAME. Lua must remain on its owning thread. BSX `defer` targets FRAME and is not evidence of server-thread scheduling.

Before implementing a helper, trace these facts with ordinary native actions:

1. At 335, 337, 340, 341, 349 and the selected receiver, log thread ID, TLS realm/storage identity, request packet ID, actor/context key and session generation. Compare with FRAME and ID 10; record whether multiple workers participate. Observe the mode-1 allocation-failure/immediate branch separately if it occurs naturally.
2. Copy controlled client key and vptr under its native scope; on the observed server callback use 338/339 and 319, log scope validity, server key/vptr and status/container identity, then release both scopes. Repeat across save load, character switch and respawn.
3. For use/equip/unequip/drop, correlate sender acceptance, receiver status, any native rejection/ack and later inventory/equipment/effect state. Include an invalid/stale native request if naturally encountered; never identify completion solely by a zero return.
4. For HP/stamina, trace a known consumable and rest action without injecting packets. Identify external stat keys and scale, source identity, final mutator/thread, bounds and replication. Only observe naturally permitted cheat/input requests; capability and mode semantics remain prerequisites.
5. If a host-owned server work queue is considered later, first establish a hook point outside native locks, its concurrency and shutdown order. No scheduler or mutation implementation is supplied by this map.

## Lua request helper investigation

Day-6 stat follow-up: [fresh five-build disassembly](STAT_SYSTEM.md#client-stat-request-follow-up) ties builder 415 to `NormalMovementMethod`, checks its mode-0 descriptor and traces receiver 348 directly to ID 10's ordinary callee. This bypasses the HP-specific entry branch and `STAT_CHANGE` hook; event 16 cannot be required as confirmation for that route. The caller's FRAME context and controlled-target/stat semantics remain unresolved. No new stat request helper or IDs 490-509 are enabled. See [the exact native probes](STAT_SYSTEM.md#exact-next-live-probes); equipment's existing sender-token contract is preserved.

**Historical investigation:** the equipment-only outcome and thread prerequisite below are superseded by [Lua equipment requests](#lua-equipment-requests). Use-item and stat limitations still apply.

Follow-up, 2026-10-31. **Checked** below means fresh offline disassembly of all five authorized images, not a live call. 3392 used the permitted memory image because its EXE was absent. **Inferred/unresolved:** native UI thread equality with BSX FRAME, current actor/session ownership, live input validity and successful application. No game process was inspected or changed.

**Outcome:** `game.request` is not exposed. The equip/unequip/use-item stubs and refusal-only toggle example have been removed; no sender hook is installed. The further UI trace below does not establish the required FRAME calling context. `game.stats.add` retains `stat request semantics and FRAME calling context are not verified`. New observation ID 415 identifies the accumulated-input builder. IDs 416-424 remain unassigned.

### Queue status is discarded by the client wrappers

**Checked on all five:** after its typed builder returns, ID 34 writes zero to the caller's result independently of `SendPacket`'s output. The ordinary ID-35 branch does the same. The builder itself can skip sending when actor routing is 0xFF or framework +0x112 is clear. If it calls 335, the output lives in a temporary stack slot and is discarded. Thus zero from 34/35 proves neither queued nor applied. A preflight read of the framework flag cannot fix this: the sender has its own failure paths and the state can change.

All addresses in this section are **RVAs**.

| Witness | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| Equip wrapper CALL -> zero result store | `98B0A9 -> 98B0AE` | `A8BDAE -> A8BDB3` | `A8C5AE -> A8C5B3` | `A8C66E -> A8C673` | `A8D1BE -> A8D1C3` |
| Equip builder entry -> reachable body | `BB70A0 -> A44C480` | `CD8EB0 -> 9FA7F60` | `CD96B0 -> A11B430` | `CD9770 -> 9EA3CF0` | `CDABB0 -> 9E41C50` |
| Equip builder CALL 335 | `A44C5E4` | `9FA80C6` | `A11B59A` | `9EA3E5C` | `9E41DBB` |
| Unequip wrapper CALL -> zero result store | `98E55E -> 98E563` | `A8F4B4 -> A8F4B9` | `A8FCB4 -> A8FCB9` | `A8FD74 -> A8FD79` | `A908C4 -> A908C9` |
| Unequip builder entry -> reachable body | `BB7490 -> A44CCE0` | `CD92A0 -> 9FA8150` | `CD9AA0 -> A11BE90` | `CD9B60 -> 9EA4AB0` | `CDAFA0 -> 9E42240` |
| Unequip builder CALL 335 | `A44CDE9` | `9FA8259` | `A11BF93` | `9EA4BBE` | `9E4234B` |

**Checked 3460 detail:** equip checks routing at `9E41D71`, framework +0x112 at `9E41D90`, sends at `9E41DBB` and cleans up without reading that output. Unequip's packet number is protected by an XOR at `9E422FA`; a literal packet-ID search alone misses this builder. Its identity is checked through ID 35's direct call and the reachable serializer, not by treating a missing literal as absence.

**Checked:** native calls into 280 and 126 exist, and 280 reaches 34; their direct callers and bodies were disassembled on each image. **Not established:** a complete synchronous call chain from `Game::Update` to the ordinary inventory UI handler, including virtual/event dispatch and phase/lock rules. A function address and a client class name cannot establish thread equality. BSX FRAME's own source hook identifies the Lua thread, not every native caller's thread. No live thread identity has been measured.

**Checked:** ID 126 retains its eight-argument ABI and reaches its typed UseItem builder; that builder also discards 335's result. The sixth quantity-like argument, seventh use parameter and full writable auxiliary-result contract are not established as safe defaults for `use_item(bucket, index)`. No zeroed auxiliary buffer or guessed quantity was introduced.

| UseItem witness | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| ID 126 entry | `9C1FE0` | `AC5570` | `AC5D70` | `AC5E30` | `AC6980` |
| Typed builder entry -> body | `BB79F0 -> A44E0A0` | `CD9800 -> 9FAD590` | `CDA000 -> A120DA0` | `CDA0C0 -> 9EA6370` | `CDB500 -> 9E42AC0` |
| Typed builder CALL 335 | `A44E363` | `9FAD857` | `A121063` | `9EA6636` | `9E42D86` |

### Inventory UI callers and the FRAME prerequisite

**Checked on all five images:** the vtables below belong to `pa::uiCommonScript::UIGamePlayControlRootInventoryEquipment`. Reading their actual function pointers and disassembling the target functions identifies a callback at slot 113 on 2976, 115 later, with direct paths to both equip and unequip. Slot numbers are zero-based. These are native UI entry points, not thread-identity evidence.

| Witness (RVA) | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| `Game::Update` (33), BSX FRAME hook | `3DCCAF0` | `40BE0D0` | `40BFA90` | `40C1390` | `40C4EC0` |
| Inventory-equipment UI vtable | `56602C0` | `59EA0D8` | `59EBB30` | `59EDBA8` | `59F1BC0` |
| UI callback entry, slot 113/115 | `D52F80` | `EE9800` | `EEA930` | `EEA9D0` | `EEBF00` |
| Equip CALL from that callback -> UI action | `D53A41 -> D5B210` | `EEA1A4 -> EF1C20` | `EEB2D4 -> EF2D50` | `EEB374 -> EF2DF0` | `EEC8A4 -> EF4320` |
| UI action CALL -> actor equip (280) | `D5B63C -> 507D20` | `EF2032 -> 5BC610` | `EF3162 -> 5BCEA0` | `EF3202 -> 5BCF10` | `EF4732 -> 5BD8F0` |
| Unequip CALL from that callback -> UI action | `D53C86 -> D4F3D0` | `EEA3E3 -> EE52E0` | `EEB513 -> EE6410` | `EEB5B3 -> EE64B0` | `EECAE3 -> EE79E0` |
| UI action CALL -> actor unequip entry | `D4F58A -> 508090` | `EE547F -> 5BC990` | `EE65AF -> 5BD220` | `EE664F -> 5BD290` | `EE7B7F -> 5BDC70` |
| Actor entry JMP -> reachable body | `508090 -> 8CAD4F0` | `5BC990 -> 8D3A8E0` | `5BD220 -> 8EA4810` | `5BD290 -> 8CF5470` | `5BDC70 -> 8BEEAD0` |
| Actor body CALL -> component unequip (35) | `8CAD522 -> 98E1A0` | `8D3A912 -> A8F0F0` | `8EA4842 -> A8F8F0` | `8CF54A2 -> A8F9B0` | `8BEEB02 -> A90500` |

**Bounded negative finding:** reverse direct-CALL/JMP inspection reaches these virtual UI callbacks; disassembly of 33 and its direct call edges does not establish a synchronous dispatch chain to them. The indirect dispatch owner, event delivery phase, held native scopes and thread equality remain **unresolved**, rather than proven different. BSX source emits FRAME from its before-call hook on 33; being in the same client subsystem is insufficient to extend that contract to a UI callback.

**Proposed queue observer, not implemented:** a typed CDAL `FunctionHook` on 335, owner `BSX.Lua`, would forward all arguments and return the native result pointer unchanged. A same-thread in-flight token around a builder could capture its packet ID and the written queue status. Install once, lazily after an approved helper is used; leave the idle path at one TLS-token check. Report true only for exactly one expected packet with status zero (equip 0x86D/0x87B, unequip 0x848/0x92F for 2976/later); no send, rejection, multiple or unexpected packets must fail. This addresses the lost queue result, but does not prove that the builder may be called from FRAME. The required thread prerequisite was not established, so implementation stops before this hook and exposes no request API. A later implementation also needs guarded packet/result observation, nested-call/token cleanup, native fault containment and live input validation.

### Accumulated-input builder (415)

**Checked on all five:** `ClientRequest::SendVaryStatByAccInput` has this native ABI:

```cpp
void builder(Actor* routing_actor, uint32_t reserved,
             const uint32_t* actor_key, const uint32_t* external_stat_key,
             const int64_t* accumulated_input); // fifth pointer at entry RSP+0x28
```

EDX is homed but not used as a payload input. The builder copies 4, 4 and 8 bytes, obtains routing through actor vfunc +0x168, and calls 335 with session 4, flag 0 and selector 0x10. It returns no meaningful status, and can skip sending through the same routing/framework gates. Existing receiver 348 is the mode-0 route; it is not an unconditional simulation-queue transfer.

| Witness | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| New ID 415 entry | `B56E70` | `C60F10` | `C61710` | `C617D0` | `C62B00` |
| Reachable builder body | `A38C270` | `9F22790` | `A085620` | `9E1EC50` | `9DC2210` |
| Caller multiply by 1000 | `ABA150` | `BC534C` | `BC5B4C` | `BC5C0C` | `BC6B9C` |
| Caller CALL builder | `ABA182` | `BC5382` | `BC5B82` | `BC5C42` | `BC6BD2` |
| Builder CALL 335 | `A38C3ED` | `9F228F5` | `A08578B` | `9E1EDAE` | `9DC2381` |

The catalog signature anchors the checked caller's fifth-argument store and pointer setup, then follows its direct CALL to the stable entry. It resolves **once** on each supplied image to the table above; protected bodies are followed separately for semantic checks. No game RVA is embedded in Lua code.

**Checked caller evidence:** the sender uses a reference-acquired controlled routing actor, but obtains the payload actor key through a separate caller-owned object at +0x20. The callsite multiplies its accumulated value by 1000. **Unresolved:** whether those two actors always coincide, which external key denotes HP, signed delta versus accumulated-input behavior, native capability/state restrictions, overflow/clamping and safe calling thread. This cannot replace `stats.add(0, delta)` merely because its payload contains a signed integer.

**Bounded negative finding:** searches for the VaryStatCheat packet immediate and matching scalar serializer shape among direct callers of 335 did not establish a client cheat builder on any image. Protection can disguise constants, as the unequip example demonstrates; this is not proof that no builder exists. Receiver 347 remains a server-side observation point, not a substitute client call.

### Required next checks

1. In a separately authorized run, observe ordinary inventory equip, unequip and item use at 280/34/35/126 and 335. Record thread IDs and call stacks alongside FRAME, including their phase and held native scopes. Repeat on each build a callable contract will claim.
2. Only after the UI/FRAME prerequisite is proven, implement the typed sender observer described above. Test a fake builder and sender for exact arguments and unchanged native returns, successful queue acceptance, skipped/refused/unexpected/multiple packets, cross-thread isolation, nested calls, hook-install failure and native fault cleanup. Do not change `true` to mean merely validated or attempted.
3. Recover the complete use-item auxiliary construction and argument meanings from ordinary callers, and prove actor/session lifetime through load and possession changes. Before any dispatch, guarded live inventory/slot validation and the existing native poisoning guard are required.
4. Trace naturally occurring accumulated-input requests through 415 and 348; identify source/target actors, external keys, scale, semantics, TLS and thread. Do not inject cheat packets or bypass the capability gate to obtain evidence.
5. Only after these contracts are met, enable a fake-builder success path and test every exact argument, queue refusal and native fault. A real `equip_toggle` must correlate the controlled slot/instance with UNEQUIP_APPLIED, reacquire its new inventory coordinates, then request equip and confirm EQUIP_APPLIED or later state. Cancel on save/actor changes, refusal and timeout; unrelated completion events do not identify this request.

When this investigation was written there was no `equip_toggle` example and no request binding. The checks above were then done for equip and unequip, and for item use: see [Lua equipment requests](#lua-equipment-requests) and [Lua item-use requests](#lua-item-use-requests) below, and the [equip_toggle](../../bsx/lua/examples/equip_toggle/main.lua) and [quick_potion](../../bsx/lua/examples/quick_potion/main.lua) examples. Stat changes (step 4) are still refused.

## Lua equipment requests

Follow-up, 2026-10-31. **Supplied live evidence:** the user reports an attended 1.0.0.3460 trace in which inventory equip/unequip (280/34/35), EQUIP_APPLIED/UNEQUIP_APPLIED and BSX FRAME/Lua all ran on MAIN. No new game run was performed here. This settles the stated equipment-thread blocker for that trace; it does not validate stat mutation or item use. **Inferred:** the equivalent client paths on 2976/3392/3424/3446 have the same calling-thread contract. Those four builds, and the new helpers on every build, still need live acceptance.

**Implemented:** `game.request.equip(bucket,index,slot_tag)` and `unequip(slot_tag)` in Lua API 3 only under current Changes approval. Native approval alone, old Lua APIs and the console do not expose them. See [arguments, declarations and setup](../../bsx/lua/README.md#equipment-requests-lua-api-3). A lazy process-lifetime CDAL FunctionHook on 335, owner `BSX.Lua`, priority zero, forwards all eight arguments (the last is the reserved slot) and returns the native result pointer unchanged. The idle path tests one TLS pointer. Only the same-thread builder has a token; it copies packet ID before forwarding and queue result after forwarding, guarded at both points. No send, unreadable observations, wrong/multiple packets or nonzero queue status fail. Nested helper calls refuse; `__finally` clears TLS on native/C++ exceptions, before cleanup or Lua return.

True means **one expected packet queued**: equip 0x86D/0x87B and unequip 0x848/0x92F (2976/later). It never means application. A nil result after a send can be uncertain, including native fallback equip during unequip; scripts must inspect later state instead of blindly retrying. Wrapper result zero remains unused as queue evidence. No packet construction, server receiver, stat call or use-item binding was added.

### New IDs and offline witnesses

**Checked fresh against all five authorized binaries:** each new signature resolves uniquely through the native caller CALL to the exact entry below. Entry jumps were followed and argument/result handling disassembled. Addresses are RVAs. 3392 uses the permitted memory image because its EXE is absent.

| Witness | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| 458 `ActorEquipment::RequestUnequipItem` entry | `508090` | `5BC990` | `5BD220` | `5BD290` | `5BDC70` |
| 458 reachable body | `8CAD4F0` | `8D3A8E0` | `8EA4810` | `8CF5470` | `8BEEAD0` |
| 458 CALL 35 | `8CAD522` | `8D3A912` | `8EA4842` | `8CF54A2` | `8BEEB02` |
| 459 `Inventory::GetBucketForItemRow` entry | `2135FB0` | `22F6080` | `22F7300` | `22F84B0` | `22FB9F0` |
| 459 reachable body | `E465140` | `CE667D0` | `CF4CCF0` | `CD6A500` | `CCA5750` |
| 280 CALL 459 | `507E92` | `5BC78D` | `5BD01D` | `5BD08D` | `5BDA6D` |
| 280 explicit-tag index read (+0xCA) | `507E65` | `5BC760` | `5BCFF0` | `5BD060` | `5BDA40` |
| Existing native item constructor (119) | `24097A0` | `25F44C0` | `25F5770` | `25F6920` | `25FA0A0` |
| Existing native deep-copy entry (121) | `240B070` | `25F5C30` | `25F6EE0` | `25F8090` | `25FB810` |
| Existing item destructor entry (122) | `240AF60` | `25F5B50` | `25F6E00` | `25F7FB0` | `25FB730` |

**Checked ABI 458:** `int32_t* (Actor*, int32_t* out, uint16_t tag)`. RCX/RDX/R8W; no stack arguments, returns out. On its client branch it reads actor+0x68 -> components+0x38 and calls 35. The selector is byte +1 of the object at actor+0x88; it must be 1. Lua refuses other actor types instead of following the companion branch.

**Checked ABI 459:** `uint16_t* (Holder*, uint16_t* out, uint16_t row, uint8_t selector)`. RCX/RDX/R8W/R9B; no stack arguments, returns out. The UI equip wrapper passes selector zero. It enters/leaves an owner-actor native scope, checks a special-bucket path and otherwise reads ItemInfo's external-bucket member (+0x428 on 2976, +0x240 later, indexed by selector*2 with a zero-selector fallback for 0xFFFF). Lua uses only the witnessed zero selector and refuses a bucket different from the requested external tag.

**Checked native construction boundary:** 119 constructs the 0xC8 item prefix; 121 deep-assigns it and 122 destroys it. The explicit-tag client branch of 280 consumes only prefix row +8 and the indexed-view suffix +0xCA before invoking 34. The helper constructs/deep-copies native-owned prefix data, checks copied row/first word/amount against its guarded snapshot, sets only its own index suffix and passes an explicit tag. It never treats a bare inventory record as a view, shallow-copies ownership, fabricates row data or enables the automatic-slot branch. Destruction runs after the request, including caught faults; partial native failures remain an unvalidated recovery case in game.

**Checked input boundary:** inventory lookup compares external bucket +0x10, not bucket-array ordinal. Helper reads are bounded and guarded; native GetHolder must equal the controlled actor's own checked holder, and native GetItem must equal the current selected record. Native helpers keep their validation and ownership/scoping behavior. Player vtable, type branch, component vtables/owner links and current controlled-pointer identity are checked before dispatch. Native faults poison the script and close it after the protected Lua boundary; no rollback or interruption of stuck native code is promised.

The sender callsites/packet numbers in the earlier table were freshly checked. The 3460 unequip immediate is `0x288E1C` at `9E422F5`, XORed with the image dword addressed by `9E422FA`, giving `0x92F`; a literal search would miss it. The seven-argument sender and unchanged-return contract are preserved by the typed hook.

### Validation and remaining live checks

Fake builder/sender tests exercise native argument and return preservation, all five packet choices, normal queue acceptance, skipped/refused/wrong/multiple/nested/cross-thread sends, unreadable packet/results, hook conflicts, no permission, wrong thread, absent/invalid player/items, exception poisoning and TLS cleanup. The real-loader integration still uses synthetic data. `equip_toggle` is tested with synthetic queue/APPLIED success, unapproved/unavailable cases, timeout, player/save replacement, unrelated events and refusal.

The example starts after SAVE_LOADED, waits for a controlled, generation/tag/row/word-matched removal, reacquires unique inventory coordinates, queues re-equip and confirms an APPLIED event plus slot readback. New saves/loading requests, player/key changes, unexpected replacement gear and timeout cancel pending work. Its opaque first-word correlation must still be verified for the chosen live instance; it is not a universal request or persistence token.

In a separately authorized game run, choose/review a slot and approve the example digest; record the queued and APPLIED lines separately, verify original item properties visually, and check invalid/empty slots, normal inventory input, another sender-hook owner, approval invalidation/reload and cancellation across saves/possession. Do not intentionally reproduce faults. Use-item argument recovery and stat probes from the historical investigation remain open.

The reproduction scripts ran outside the repository; they recorded five image hashes, unique resolutions and packet witnesses.

## Lua item-use requests

Follow-up, 2026-11-01. This supersedes the unresolved use/auxiliary argument and absent-helper statements above. **Checked offline on all five images:** ID 126's eight arguments, native UI construction, four-byte auxiliary diagnostic and client packet builder. **Implemented:** approved Lua API 3 `game.request.use_item(bucket, index)` requests one default use through 126. No new ID is necessary; IDs 470-489 remain unused. **Inferred, not live checked:** this item-use path is callable from FRAME. The inventory action handler also calls the equipment builders covered by the supplied 3460 MAIN/FRAME trace, but that trace did not exercise this helper or establish item-use phase, reentrancy or lifetime safety. Gameplay acceptance remains required on every build.

### Checked native arguments and UI path

All addresses below are RVAs, checked against the supplied 2976 and 3392 memory images and 3424/3446/3460 executables. Protected entry jumps were followed to their reachable bodies. ID 126's existing signature resolves uniquely to the listed entry on every image.

```cpp
int32_t* Use(Holder* holder, int32_t* result, Actor* actor,
             uint16_t external_bucket, uint16_t index, uint64_t amount,
             uint16_t action_selector, uint32_t* condition_diagnostic);
// RCX, RDX, R8, R9W, entry RSP+28, +30, +38, +40 respectively.
// Returns result, not the sender's queue status.
```

**Checked:** the ordinary inventory UI handler obtains the actor's holder through ID 45, maps the selected item's compact row through ID 459 with selector zero, and reads the indexed view's index at +0xCA. It passes the selected use-action selector from its UI action list. Amount starts at one; a particular action-type branch instead passes the item's full amount. The nearby simple native UI caller (anchored by ID 130) supplies exactly amount 1, selector 0xFFFF, auxiliary byte +0 = 0 and u16 +2 = 0xFFFF. The helper implements only this witnessed default-one tuple; it cannot select another action or quantity.

| Witness | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| ID 126 entry | `9C1FE0` | `AC5570` | `AC5D70` | `AC5E30` | `AC6980` |
| Ordinary UI action entry | `D5B210` | `EF1C20` | `EF2D50` | `EF2DF0` | `EF4320` |
| Ordinary UI CALL 126 | `D5BA5D` | `EF2455` | `EF3585` | `EF3625` | `EF4B55` |
| Simple UI CALL 126 | `D602D1` | `EF6A19` | `EF7B49` | `EF7BE9` | `EF9119` |
| Simple UI amount-one store (130) | `D602B1` | `EF69F9` | `EF7B29` | `EF7BC9` | `EF90F9` |
| Simple UI auxiliary byte initialization | `D601A0` | `EF68F5` | `EF7A25` | `EF7AC5` | `EF8FF5` |
| CALL validation (127) | `9C210E` | `AC568E` | `AC5E8E` | `AC5F4E` | `AC6A9E` |
| Validation entry | `9C40B0` | `22F76A0` | `22F8920` | `22F9AD0` | `22FD010` |
| CALL typed builder (128) | `9C226B` | `AC57F4` | `AC5FF4` | `AC60B4` | `AC6C04` |
| Typed builder entry | `BB79F0` | `CD9800` | `CDA000` | `CDA0C0` | `CDB500` |
| Reachable builder body | `A44E0A0` | `9FAD590` | `A120DA0` | `9EA6370` | `9E42AC0` |
| Packet-kind immediate | `A44E31D` | `9FAD811` | `A12101D` | `9EA65F0` | `9E42D40` |
| Packet kind | `0xB27` | `0xBF4` | `0xBF4` | `0xBF4` | `0xBF4` |
| Builder CALL sender 335 | `A44E363` | `9FAD857` | `A121063` | `9EA6636` | `9E42D86` |

**Checked auxiliary lifetime and size:** 126 passes argument eight through validation 127, the ItemInfo use-action collector and ItemUseData virtual slot 5 to a common condition checker. All 26 primary ItemUseData vtables found in each image share that slot-5 implementation; RTTI names, vtable bytes and targets were checked against each image. The checker holds the auxiliary pointer in R15 and, on condition failure, copies the dword at condition-record +2 into `[R15]`. It does not pass the pointer to the condition's virtual call, retain it or destroy it. Thus the auxiliary is a four-byte output diagnostic, not an owned object. Byte +1 is padding in the witnessed UI consumers; the host initializes all four bytes to `0xFFFF0000`. The UI's u16 +2 read selects a failure-message value; the complete meaning of every diagnostic code is not claimed or exposed.

**Checked selector behavior:** the native collector obtains action selectors from use-data +0x1C. The default 0xFFFF input selects the first available native selector; the shared validator compares the use-data selector before checking its conditions. The host preserves that native selection and all native item/amount/condition checks. It does not infer a universal potion action from a row number.

| Auxiliary/selector witness | 2976 | 3392 | 3424 | 3446 | 3460 |
|---|---|---|---|---|---|
| ItemInfo use collector entry | `2416640` | `2601400` | `26026B0` | `2603860` | `2606FE0` |
| Collector loop | `2416740` | `2601500` | `26027B0` | `2603960` | `26070E0` |
| CALL virtual slot 5 | `24168CA` | `260168D` | `260293D` | `2603AED` | `260726D` |
| Selector-list entry | `2415B80` | `2600A70` | `2601D20` | `2602ED0` | `2606650` |
| Shared slot-5 entry | `241F610` | `260A730` | `260B9E0` | `260CB90` | `2610310` |
| Shared slot-5 reachable body | `F500D80` | `DAC7AC0` | `DC4CE20` | `D99ACE0` | `D92C210` |
| Condition checker | `241F6C0` | `260A7E0` | `260BA90` | `260CC40` | `26103C0` |
| Auxiliary dword write | `241F7B1` | `260A8D4` | `260BB84` | `260CD34` | `26104B4` |
| UI diagnostic u16 +2 read | `D5B940` | `EF233C` | `EF346C` | `EF350C` | `EF4A3C` |

**Checked packet path:** the builder reached through 128 serializes the native use request, obtains the route through actor vfunc +0x168 and requires a route other than 0xFF and an available framework. It calls 335 with session 4, flag 0 and selector 0x10, using the packet kinds above, and discards the queue status. ID 126 can write result zero even without a send. The existing sender observer is therefore mandatory: true requires exactly one expected packet and a readable zero queue result while the calling thread's token is active. Wrong/multiple/cross-thread/skipped/refused sends return nil and a reason. Nil after a send can be uncertain and must not cause an automatic retry.

### Host and event boundaries

The helper shares equip's current changes/folder/static-SHA-256 approval, FRAME identity, exact-build gate, declared-ID checks, controlled client actor and component vtables/owners, bounded guarded inventory lookup, native holder/item/bucket agreement, identity/row/amount recheck, controlled-pointer recheck, sender installation and poisoning fault boundary. Its two arguments are an external bucket tag and zero-based index. It passes a stack-owned four-byte diagnostic to 126; its plain item snapshot is never passed as an owned native view. No constructor, copy or destructor is needed for use. The console, older Lua APIs and native approval alone still expose no request table.

Lua API 3 now copies native after-event 22 as `quick_slot_use_after`, with `storage`, `index`, `use_parameter`, decimal-string `amount` and signed `result`. It omits all pointers and reaches script callbacks through the existing bounded FRAME queue. **Checked in the adapter source:** event 22 reports normal return from 126, including failure and no-send returns; it has no actor key or request token. It confirms only the return observation, never consumption. No mapped item-consumed completion event exists in the current BSX event API. Compare a later inventory count and the visible effect separately; an unrelated use with the same coordinates can produce the same event fields.

### Item-use live check

Use the step-by-step [quick_potion procedure](../../bsx/lua/README.md#item-use-requests-lua-api-3) on a disposable save with a reviewed consumable row. Record native 126/128/335 and FRAME thread IDs/call stacks for both normal inventory use and one Ctrl+Shift+F6 request. Check all eight arguments (especially `1`, `0xFFFF`, a writable four-byte auxiliary), one `0xB27`/`0xBF4` packet and queue status zero; confirm 22 is only the wrapper return, then separately check a one-item decrease and the intended effect. This settles the remaining item-use FRAME phase/lifetime inference only for the tested build and scenario. Repeat for each claimed build, load/possession changes, refusal, stale approval and ordinary UI use. Do not inject faults or retry an uncertain send automatically.

The reproduction scripts ran outside the repository and recorded each image's size and SHA-256. No gameplay run was performed.