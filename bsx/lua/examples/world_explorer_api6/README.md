# World Explorer (API 6)

Demonstrates BSX Lua API 6 definition tables, live world readers, and composable hooks inside one tabbed `bsx.ui.panel` overlay window:

- **Tables** tab: paginated search across `game.items`, `game.characters`, `game.skills`, `game.buffs`, `game.quests`, `game.stores`, and `game.craft_tools`.
- **Player & World** tab: reads `game.buffs.active()`, `game.quests.active()`, `game.skills.sublevels()`, `game.factions.agreement()`, `game.appearance.equipped_dyes()`, and `game.appearance.visual_items()`.
- **API 6 Hooks** tab: optional composable `on_item_cooldown` and `on_loot_drop` priority hooks (`game.hooks.add`) that cleanly detach when toggled off or unloaded. The panel reports rejected edits and retries a refused removal while its toggle stays off.

See [BSX Lua Examples](../../EXAMPLES.md#example-scripts).
