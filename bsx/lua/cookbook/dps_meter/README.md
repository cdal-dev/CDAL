# Combat Meter, Floating Combat Text & Enemy Nameplates (`dps_meter`)

Safe-tier DPS meter, 3D floating combat text, and customizable high-Hz actor nameplates rendered through `BSX.Overlay` (`lua_api: 8`).

## Features

- DPS and the five-second rolling average start fresh with each fight, including fights that start with damage taken. Session totals survive world changes until you reset the meter.
- **4-Panel Overlay & Pinned HUD:** Pinned **Combat Meter** HUD, dedicated **Nameplates & Elements** panel, **Combat Text & Diagnostics** panel, and **Nameplate Colors & Themes** panel (`Clean Modern`, `Minimal Sleek`, `Crimson Tactical`, `RPG Classic`, `Arcane Frost`, `High Contrast`).
- **One-Click Element Presets & Individual Toggles:** Switch between **HP Bar Only (Minimal)**, **Compact (Name + HP)**, **Combat (Name + HP + Stance)**, and **Full (All Elements)**, or independently toggle **Show Name**, **Show HP Bar**, **Show HP Numbers / %**, **Show Stance / Groggy Bar**, **Show Buffs / Debuffs**, and **Show Distance**. Compact sizing down to `40x2` px lets a minimal HP bar sit cleanly above targets.
- **Full-Hz Fast-Motion Tracking:** Refreshes live actor positions via nearest-first `game.actors(128)` (with single `256` fallback in dense crowds) plus per-frame HP/stance reads and a single lock-free `game.camera.pose()` projection pass per frame, staggering secondary buff/groggy metadata off candidate-poll frames, with zero-lag lock by default (`SmoothMotion=0`) and cached text metrics / packed integer colors.
- **Combat / Aggro Filtering & Exclusions:** Supports **Nearby Non-Allied**, **Hostile / Aggro / Target**, **Combat / Aggro Only**, **All Living (Debug)**, and **Target Only**, plus persistent `[Nameplates] ExcludeNames` in `settings.ini` (`Exclusions` tab).
- **UI Suppression & Overlap Guard:** Automatically hides when World Map, menus, or cutscenes are open (`game.ui.state()`), and prevents `Above Bar` titles from overlapping `Above Right` HP text.

## Requirements

- CDAL `0.8.0` and BSX / BSX Lua `0.4.0`
- `[Overlay] Enabled=1` (`F10` opens settings panels)
- `[Lua] SnapshotProvider=1` (enabled by default in BSX)
