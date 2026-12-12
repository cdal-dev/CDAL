# God Mode & Sandbox (`godmode_sandbox`)

Simple, overlap-free trainer panel for BSX Lua API 8 (`changes: true`, `[Lua] ServerCommands=1`):

- **Survival & Cheats:** God Mode (`damage_taken = 0.0`), Infinite Stamina (`stamina_cost_scale = 0.0`), Infinite MP (`mp_cost_scale = 0.0`), No Fall Damage, Unbreakable Gear, Infinite Ammo, Infinite Consumables (`Off` / `Keep > 1` / `Never Consume`), and No Time-Wrap Cooldown.
- **Movement & Free Fly:** Free Fly toggle with configurable overlay hotkey (default `F7`, plus `WASD`/`Space`/`Ctrl`/`Shift`), Fly Speed (`5..150`), Movement Speed Scale (`0.5..4.0`), Jump Height Scale (`0.5..4.0`), and Mount Flight Freedom.
- **Stealth, Crime & Economy:** Stealth, No Bounty/Wanted, Craft Cost Scale (`0..1`), Shop Price Scale (`0..2`), Skill XP Multiplier (`0.5..20`), and 1-click **Reset All to Vanilla**.

Turning off toggles or clicking **Reset All to Vanilla** (or pausing/unloading in BSX Overlay) cleanly restores vanilla values.

After you reload the script in a running world, the panel stays available. Loading another save pauses changes until that world is ready.
