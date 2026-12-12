# Gameplay Tweaks (Lua API 4)

Three-panel BSX Overlay control suite (**Gameplay Tweaks**, **Combat & Exploration**, **Movement & World**) plus optional **Gameplay HUD** for safe host-owned gameplay modifiers and inventory slot management:

- **Gameplay Tweaks** (`game.gameplay.*`, reset automatically on save load / title screen):
  - **Instant Interact**: sets interaction hold duration override to `0.0s` (uses `KeyGuideButton::InteractionHoldStore` `610` and `InteractionUi::RefreshHoldStore` `611`).
  - **Unbreakable Gear**: scales negative item durability deltas to `0.0` (uses `ItemDurability::ApplyDelta_Hook` `18`; positive repairs are left untouched).
  - **Gather Multiplier**: scales loot-catch quantity (`1..10`, uses `Inventory::InsertIntoHolder` `146` and `ItemValue::AdjustAmount` `1103`).
  - **Damage Dealt / Damage Taken / God Mode** (`StatusComponent::ApplyStatDelta` `10`) and **Keep Breath (O2)** (scans `game.stats.list()` and tops up at 12 Hz via `game.stats.add` when `[Lua] ServerCommands=1` and `[Lua] SnapshotProvider=1` are enabled).
- **Combat & Exploration** (`panel2`): **Skill XP Mult**, **Infinite Stamina**, **Infinite MP**, **Ammo Saving**, **Infinite Items**, **Craft Cost Scale (0=Free)**, **Parry Window**, **Mount Flight Freedom (No-Fly)**, **No Rest Cooldown**, **Menu Full Pause**, **Camera FOV (deg)**, and **Map Zoom Scale**.
- **Movement & World** (`panel3`): **Free Fly** (with configurable hotkey), **Fly Speed**, **Move Speed**, **Jump Scale**, **Game Speed**, **Stealth**, **No Wanted**, **Shop Price Scale**, named presets, JSON profiles, and **Save Defaults to INI**.
- **Bag Manager & Loadouts**:
  - **Load Bag** and searchable **Bag Items** picker displaying localized item names (`game.item_display_name` with internal-name fallback).
  - **Equip Selected**, **Remove 1** and **Remove Stack** recheck the selected slot and stack identity before submitting a request. Reload and select the item again if it moved. Slots without an instance ID cannot be targeted.
  - **Save Bag Snapshot** / **Log Diff** backed by `bsx.save` (`[BSX] CoSave=1`).

## Requirements

- Approve this script in the **Changes** tier (`"changes": true`) by double-clicking `BSX/Approve BSX scripts.cmd` (or `python -m cdal_tools bsx-approve`)
- In `BSX/plugins/BSX.Lua.dll.ini`:
  - `[Lua] ServerCommands=1` for gameplay hooks, `game.stats.add`, and `game.inventory.remove`
  - `[Lua] SnapshotProvider=1` for **Keep Breath (O2)** live stat readback (`game.stats.read`)
- Optional `[BSX] CoSave=1` in `BSX/bsx.ini` for **Save Bag Snapshot** / **Log Diff** persistence
- In `BSX/plugins/BSX.Overlay.dll.ini`: `[Overlay] Enabled=1` for `BSX.Overlay.dll`
