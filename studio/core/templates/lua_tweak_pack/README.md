# {{NAME}}

Zero-code BSX data tweak pack (`data_only: true` in `script.json`).

## How it works

Edit `tweaks.json` using CDAL Companion's Visual Tweak Editor or any JSON editor:

- **items**: override `max_stack` and `max_durability` by ItemInfo row ID.
- **gameplay**: set scalar/toggle gameplay values (damage multipliers, stamina/MP cost scales, gather multiplier, parry window, movement speed, durability wear, flight freedom, etc.).
- **hooks**: add priority-ordered composable multipliers on shared channels so multiple balance mods stack cleanly instead of overwriting each other.

All overrides are tracked by BSX.Lua and automatically revert when this mod is disabled or removed.
