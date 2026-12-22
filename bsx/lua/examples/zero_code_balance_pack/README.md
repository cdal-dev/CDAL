# Zero-Code Balance Pack

A pure data mod (`"data_only": true` in `script.json`, no `main.lua`) configured through `tweaks.json` v2:

- Multiplies item stack cap (`1980` -> `999`) safely and restores original values on unload or removal.
- Tunes gameplay cost scales (`stamina_cost_scale`, `mp_cost_scale`, `craft_cost_scale`, `gather_multiplier`, `ammo_saving`).
- Participates cleanly in shared `game.hooks` composition (`on_parry_window` 1.35x, `on_durability_wear` 0.5x).
- Editable in **CDAL Companion -> Lua Scripter** (`Form` view + `Live Preview`) and resolves priority/mute conflicts in **Overlay -> Status -> Conflicts & Load Order**.

See [BSX Lua Examples](../../EXAMPLES.md#example-scripts).
