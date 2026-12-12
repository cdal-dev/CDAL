# Weapon Enchants & VFX Studio (`spellcraft_enchants`)

> **Experimental Test:** This mod and the underlying `game.vfx` v2 native `.effect` pipeline are an **Experimental Test**. Core pieces (equipped `MeshSet` part discovery, `part:@MainWeapon` aliases, 3D socket gizmo helpers, and weapon enchant layers) work in early tests, while multiple behaviors (including alignment on certain weapon/sheathed transforms, effect state/cleanup edge cases, and live parameter/FX behavior across weapons) do **not** work as intended yet. Treat it as a promising work-in-progress preview, not a finished showcase mod.

Multi-layer weapon VFX enchantments (`Lightning` default plus custom `.effect` layers), 3D blade socket gizmo, on-hit/on-kill procs, and spawn-time effect overrides (`lua_api: 8`).

## Requirements

- CDAL `0.8.0` and BSX / BSX Lua `0.4.0`
- `[Lua] ServerCommands=1`
- Script `changes` approval (via `Approve BSX scripts.cmd` or BSX Overlay `[Approve Changes & Reload]`)
- `[Overlay] Enabled=1` to open the **Weapon Enchants** panel (`F10`)

## Configure a layer

1. Approve the script and reload it to enable previews, layer hotkeys and combat effects. While approval is missing or out of date, the panels show a read-only notice and saved hotkeys stay inactive.
2. Select a layer and choose **Pick Any .effect** or filter the **Game .effect Catalog**. The pickers shorten long labels for display and save the complete path.
3. Enable **Only While Active** to apply the layer’s activation rules to both hits and kills. With **Only After Guard/Evade**, each layer uses its own **Guard/Evade Surge (s)** duration.
4. Set the on-hit chance and cooldown. Each eligible layer rolls once per `attack_hit`, even when the game also reports `combat_damage`.
