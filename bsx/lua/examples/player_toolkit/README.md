# Player Toolkit (Lua API 4)

Themed `BSX.Lua.UI/5` BSX Overlay control suite (**Player Toolkit** with **Items & Currency** and **Stats** tabs):

- **Items & Currency** tab: Money (`2075`, `100 copper = 1 silver` display + **+100 Silver (10k)** / **+10k Silver (1M)**), full-catalog indexing across all loaded items in `ItemInfoManager` (no 1,500-item cap), live multi-word **Search Item** with **Clear**, full-catalog **Browse Categories** (`< Cat` / `Cat >` / `All Cats` + searchable `Categories` list), 200-item **Item Catalog** pagination (`< Prev` / `Next >`), 4096-slot **My Bag** view with a separate entry for each stack, **Refresh Catalog**, item-row `game.item_info` lookup, quantity slider + **Grant Item**, and **Remove 1** / **Remove Stack**.
  - Pick a stack in **My Bag** to target its slot and instance ID. If the stack moved or no ID is available, the request stops. Opening or refreshing the catalog and typing a row all clear the selected stack. The row can then target only a single matching stack in a complete snapshot. Invalid rows disable grants and removals.
- **Stats** tab: live player stats (`HP [id:0]`, `Stamina [id:25]`, `MP [id:26]`, HP progress bar, `+1000` / `+10000` / **Full Heal**). Infinite HP / Stamina / MP survival toggles live in the standalone [God Mode & Sandbox](../../cookbook/godmode_sandbox/README.md) mod to avoid overlapping hooks.

## Requirements

- Approve this script in the **Changes** tier (`"changes": true`) by double-clicking `BSX/Approve BSX scripts.cmd` (or `python -m cdal_tools bsx-approve`)
- In `BSX/plugins/BSX.Lua.dll.ini`:
  - `[Lua] SnapshotProvider=1` for `game.stats.read` and `game.player_state()`
  - `[Lua] ServerCommands=1` for `game.stats.add` and `game.inventory.add`/`.remove`
- In `BSX/plugins/BSX.Overlay.dll.ini`: `[Overlay] Enabled=1` for `BSX.Overlay.dll`
