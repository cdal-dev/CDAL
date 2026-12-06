# Royal supply and trade exchange (IDs 6147-6150, 6171-6178)

**Checked offline** on 1.0.0.3840 and 1.0.0.3850: the functions, the price multiplier, their callers and their argument contracts. Each ID was found a second time by a blind run from its name and contract alone.
**Not established:** in-game hooks of these functions and reads of the multiplier in a running game, the threads they run on, and whether a mod may call them outside the game's own paths. This change adds database entries and research only; it adds no BSX or Lua helper.

## Evidence and address convention

All addresses are **RVAs**, checked against the images below (preferred base `0x140000000`; add the loaded module base at run time). Every function here is instruction-identical on both builds once call targets and RIP-relative displacements are masked. **Checked** means read in the instructions, **inferred** means interpretation.

| Build | Image | SHA-256 |
|---|---|---|
| 1.0.0.3840 | `CrimsonDesert.exe` | `ea2d84d947521332b002359818960ffd97765f37b447503d8a1efad4040269c8` |
| 1.0.0.3850 | `CrimsonDesert.exe` | `08d72c2b1a7c938c50ff17b328b7f6719ccf84cefd58c67ae8d0e68676a4f954` |

Both hashes equal the `exe_sha256` of the build files. Only the executables on disk were read: no process was opened, no game file changed.

## The IDs

| ID | Name | 1.0.0.3840 | 1.0.0.3850 | What it is |
|---|---|---|---|---|
| 6147 | `RoyalSupply::RefreshOrders` | `0x2CD25A0` | `0x2CD24B0` | Rewrites every royal supply order in place |
| 6148 | `ServerContentsMiscActorComponent::HandleGameEvent` | `0x2CB7640` | `0x2CB7550` | The component's game-event callback; rebuilds the royal open list |
| 6149 | `RoyalSupply::Deliver` | `0x2CD22F0` | `0x2CD2200` | One royal delivery: checks, subtraction, client update |
| 6150 | `Inventory::ExchangeTradeItem` | `0x2F914C0` | `0x2F913D0` | The general trade action behind stores and royal deliveries |
| 6171 | `UIGamePlayControlWorldmapFactionNodeTooltip::FillRoyalSupplyList` | `0x1190B30` | `0x1190B30` | Fills the royal tab of the world-map node tooltip for one post |
| 6172 | `UIGamePlayControlWorldmapFactionNodeTooltip::SyncListRows` | `0x11921D0` | `0x11921D0` | Sets a tooltip list's row count, creating or pooling rows |
| 6173 | `TrocTrRoyalSupplyDataListAck::Execute` | `0xD85100` | `0xD85100` | The client's handler of the royal update message; stores the records |
| 6174 | `ServerSequencerStage_StageChartProcessor::ExchangeTradeItem` | `0x2D4E5D0` | `0x2D4E4E0` | The stage-chart command that builds the goods list and calls 6150 |
| 6175 | `TrocTrRoyalSupplyDataListAck::Send` | `0x2E2A990` | `0x2E2A8A0` | The server's sender of royal records (message 0x0B6E) |
| 6176 | `pa::ServerContentsMiscActorComponent::Slot26` | `0x2CB1530` | `0x2CB1440` | The component's save writer, royal elements among its parts |
| 6177 | `Inventory::ExchangeTradeItemPriceMultiplier` | `0x7362B78` | `0x7362AF8` | Data: the signed 32-bit store-less price multiplier (default 8) |
| 6178 | `Inventory::ExchangeTradeItem_PriceMultiplierRead` | `0x2F9245C` | `0x2F9236C` | Code: 6150's read of 6177, for a payout-only change |

Full register and stack contracts are in [ids.md](../reference/ids.md). Each ID has a `game_code` signature from a game-code anchor (an RTTI vtable slot, the call chain below, or, for 6177, its registration with the name hash) and at least one signature without function ops for cdal.dll versions before 0.8: the same anchor with fixed distances, or a short wildcarded byte pattern.

## How they connect

```
pa::ServerContentsMiscActorComponent slot 19 (+0x98)
  registers, through a jmp stub, for event types 0x0C 0x0D 0x0F 0x32 0x57:
    6148 HandleGameEvent(component, event)
      types 0x0C/0x0D/0x0F -> 6147 RefreshOrders(component, lists, R8B = 1)

global game event start (protected code section)
      -> 6147 RefreshOrders(component, the event's own post list, R8B = 0)   the weekly pick

pa::ServerSequencerStage_StageChartProcessor slot 79 (+0x278)   stage command set_exchangeTradeItem
  = 6174 ExchangeTradeItem(processor, context, command)   builds the goods list from the target's inventory
pa::TrocTrExchangeTradeItemReq slot 2 -> worker                  the client's trade request
      -> 6150 ExchangeTradeItem(holder, &status, actor, InventoryType, currency, npc|null, post|0xFFFF, items)
           npc == null    -> price list entry x 6177 (read at 6178)
           post != 0xFFFF -> 6149 Deliver(component, &status, post, item, amount)   after the payment
                               -> 6175 Send(actor, recipients, records)   message 0x0B6E
6147 RefreshOrders (when a change is queued) -> 6175 Send

client: pa::TrocTrRoyalSupplyDataListAck slot 2 (+0x10)
  = 6173 Execute(message, &result, context)   stores the records into the map at [[actor+0x68]+0x168]+0x18
pa::uiCommonScript::UIGamePlayControlWorldmapFactionNodeTooltip slot 168 (+0x540) -> royal tab refresh
      -> 6171 FillRoyalSupplyList(tooltip, actor, post)   reads that map; price = list entry x 6177
           -> 6172 SyncListRows(tooltip, list, pool, ..., count 0 or 1, ...)

save: pa::ServerContentsMiscActorComponent slot 26 (+0xD0)
  = 6176 Slot26(component, &status, sinks)   one RoyalSupplyElementSaveData per royal map node
```

**The royal supply object** is the qword at `[[actor+0x68]+0x168]`. 6147, 6149 and `RoyalSupply::CheckCanSupply` (3241) take it as RCX. 6148 receives it as the component its registration stored. So it is the server's `pa::ServerContentsMiscActorComponent` (inferred from that chain); its element map is at `+0x18`.

## Checked behaviour that matters for mods

- **One element per post.** 6147 rewrites existing elements only; it neither adds nor removes one. Posts outside the list it searches (one list: `[rdx]` when non-null, else `[rdx+8]`) are cleared when they still have an amount: item `0xFFFF`, quest -1, amount 0, mission kept.
- **Which entry a listed post gets.** 6147 fills a post in the list from the first of three 16-byte entries that applies (item `+6`, amount `+8`):
  - an active mission entry from the post record's list at `+0x30`: quest -1 (`0xFFFFFFFF`), mission = the entry's u16 at `+4`;
  - else the entry of a quest in progress from the list at `+0x10`: quest = the entry's u32 at `+0`, mission `0xFFFF`;
  - else a random entry of the record's table at `+0x50` (u32 count `+0x58`): quest -1, mission `0xFFFF`.
- **The open list comes from the group's first event only.** For event types 0x0C, 0x0D and 0x0F, 6148 reads the royal event group's first event and that event's execute data, the qword at `event+0x48`. When the execute data's type byte at `+8` is 1 (OpenRoyalSupply), it copies the post list held there (u16 entries at execute data `+0x50`, u32 count at `+0x58`). It then calls 6147 with R8B = 1, with an empty list when the type is not 1. A post that another royal event of the group opened is therefore cleared at the next such event. Which game events these types are is inferred (quest and mission state changes).
- **Delivery rules.** 6149 fails on post handle `0xFFFF`, a post with no element, a different item, or a remainder below the amount. The amount is compared signed, so zero or a negative amount is not refused. On success it subtracts and sends one 24-byte record (message 0x0B6E, `TrocTrRoyalSupplyDataListAck`).
- **Royal pricing.** 6150's store-less branch (stack argument `+0x30` null) prices the goods from the item's own price list (24-byte entries at item row `+0x198`, count `+0x1A0`, matched by the currency's u16 item handle) times 6177, the signed 32-bit engine variable with name hash `0x2EC7DE7A` (default 8). The store branch runs the merchant check on the trader's Store component `[[actor+0x68]+0xD0]`.
- **One multiplier, two readers.** 6177 has exactly two code reads, both at the moment of use: 6150's payout (the instruction 6178) and the price the royal tab shows (in 6171). Writing 6177 changes both; changing what 6178 loads changes the payout alone. The store-less branch serves every exchange without a store NPC, not only royal deliveries. Writes through the variable manager by hash were not looked for.
- **The stage command's goods list.** 6174 reads the post from the acting actor's royal object and the goods from the first target actor's inventory whose InventoryType is the command's u16 at `+0x32`. It walks as many slots as a u16 global gives and takes stacks of the post's item until the post's remainder is covered. With no such inventory it still calls 6150, with an empty list. Its game event 0x46 carries the sum of that list, not a figure from the exchange.
- **Client side.** 6175 sends 22 of each record's 24 bytes (royal supply key, item key, remaining amount, quest key, mission key); 6173 reads them back into 24-byte entries and stores them into the map the tab reads. An unknown key stops the store and later records are ignored; 6173's result is 0 either way. 6171 shows one element at most (the first match), priced from the item's own list, not from the element.
- **What the save keeps.** Per royal map node, 6176 writes the royal supply key of the node's post row, the quest, item and mission keys and the remaining amount. If the map changes during the walk, it stops and saves the elements it already has.
- **Locks.** 6150 takes a field attach scope at entry. 6147 holds the actor's lock only while swapping the element map out and back, and changes the elements in the local copy under another lock. 6149 holds the actor's lock for the lookup and the subtraction, not for the send. The map's other readers and writers lock differently: 6171 reads it under ReadLockScope::Acquire (319) on `[actor+8]`, 6176 acquires that read lock right before its save-part loop and holds it to the end of the loop, 6173 writes it under ReferencedLockScope::AcquireMode0 (1173) on `[[royal object+8]+8]` (`[actor+8]` on the server), and 6174 takes 319 on the target's `+8` only while collecting slots. A mod that hooks across these should not assume that one lock covers the map.

## Seen in play (saves, not hooks)

On 1.0.0.3840 and 1.0.0.3850, comparing saves:
- the weekly pick opened a post at the computed time;
- quest and mission events cleared open posts outside the first event's list;
- a delivery reduced the post by the delivered amount, and the last one left it at 0 with its item kept;
- royal deliveries paid exactly the camp-funds price-list entry times 8 per unit, and ignored price events.

These are effects of the functions above. The functions themselves have not been hooked in game.

## Not established

- The meaning of the game error numbers written to the status.
- The common part of 6148 after the royal path, and the 0x32 and 0x57 paths.
- What the protected-section caller of 6147 is, beyond being the event start that passes the event's own list.
- 6175's recipient object and what its two send paths stand for; 6173's context object beyond the offsets read.
- Whether the client's royal object (6173, 6171) is the same class as the server's (6147 to 6150); the offsets agree.
- 6176's sink types and the layouts of its non-royal save parts.
- Threads, re-entrancy, and whether calling any of these from a mod is safe.
