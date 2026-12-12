# API 7 Showcase

Demonstrates BSX Lua API 7 and BSX Overlay UI/4 features inside one structured `bsx.ui.panel` window alongside a `tweaks.json` v4 override file:

- **Overview** tab: UI/4 colored headers & tooltips, `bsx.tween.to(...)` scalar easing animation, and `bsx.audio.master_volume()`.
- **Recipes & Wind** tab: UI/4 formatted recipe table (`begin_table` / `table_row` / `table_cell`), `game.recipes.find(...)`, `game.appearance.dye_palettes()`, `drag_float` wind tuning, and composable `game.hooks.add('on_wind', ...)`. If the host refuses to remove the wind hook, the panel warns you and retries while the toggle is off.
- **Events & Pets** tab: Lua API 7 passive event counters (`fishing_result`, `loot_pickup`, `pet_summoned`, `boss_rush_event`) and `game.pets.observed()`.
- **Data pack (`tweaks.json`)**: `schema_version` 4 overriding recipe row `1` (`material_count_scale`) and API 7 gameplay defaults.

See [BSX Lua Examples](../../EXAMPLES.md#example-scripts).
