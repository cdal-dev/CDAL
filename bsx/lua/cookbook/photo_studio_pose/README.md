# Photo Studio Pose (BSX Lua API 9)

A pure BSX Lua Photo Studio suite built on Lua API 9 (`game.photo.*`, `"photo"` capability bundle) across four consolidated overlay tabs using collapsible sections (up to 128 widgets per panel) and full 15-language localization via `bsx.i18n` (`locales/*.json` and live `language_changed` UI rebuilds). No external C++ bridge plugin or custom site pack is required: all posing, skeleton gizmo, IK, cloth/wind, local time scale, and studio light hooks run directly inside `BSX.Lua.dll` against official CDAL symbols (`6291`-`6321` and `2028`).

## Features

- **General & Camera tab**: Collapsible sections for `Camera & World Speed` (Free Cam toggle and `f9` hotkey, camera speed, FOV, roll tilt, local `World Speed` `0.00..3.00` + `Freeze World (0x)` / `0.25x` / `1.0x` via `game.photo.set_world_speed`, camera/crosshair teleports, and live `game.ui.state()` readout), `Depth of Field` (DOF override sliders and `Portrait` / `Landscape` / `Native DOF` presets), `Framing: Letterbox & Grid` (DX12 letterbox/pillarbox aspect bars plus customizable `bsx.draw` Composition Grid overlay with `Enable Grid`, `Fit Letterbox`, 6 styles, `Grid Size` `2..16`, `Square Cells`, opacity, line thickness, and color picker), and `Camera Shots & Defaults` (3 bookmarks in `data/bookmarks.json` and `Save INI` under `[PhotoStudio]`).
- **Character & Pose tab**: Collapsible sections for `Pose & Timeline` (searchable `Pose Catalog` + Pose Pack switching, independent `Pose Speed` `0.00..2.00` + `0.0x`/`0.5x`/`1.0x`, `Timeline` scrub slider + `Time:` readout + `-1f`/`+1f` frame steps, `Freeze Pose` / `Stop Pose`, `Hide Idle Props` defaulting to off / `Clear Props` / `Reset Pose`, and clip status readout via `game.photo.play_pose` / `set_pose_control` / `stop_pose`), `Expression, Look-At & Position` (23 native emotions from `emotiontable.xml`, Look-At mode & strength `0..100%`, `Char Yaw` `-180..180`, X/Z nudge buttons), and `Bone Gizmo & Free-Hand IK` (19-bone hierarchy `Pelvis` .. `R Foot`, `Show 3D Gizmo` on `f6` + `Mouse Drag`, `3D Rotate Gizmo` and `Free-Hand Grab (IK)` modes, `Anatomical Limits`, `Axis Lock`, Pitch/Yaw/Roll sliders, `Root X`/`Root Lift`/`Root Z` offsets, `Reset Bone` / `Mirror L/R` / `Reset All` / `Clear IK`, and interactive 3D overlay in `gizmo_math.lua` backed by `game.photo.bones()` and `set_bone_gizmo`).
- **Lights & World tab**: Collapsible sections for `Studio Lights` (3 independent movable lights `Light 1..3` with `Point Light`, `Softbox Rect`, `Softbox Disk`, `Tube Light`, and `Sphere Light`, color picker, Kelvin `1800..12000K`, intensity/range/softness/dimensions/yaw/pitch, `Disable Lantern Light`, `Show 3D Light Gizmo` handles with 3D viewport drag, `At Camera`/`At Kliff`/`Aim Kliff`/`3-Point Rig`, and mood presets in `studio_lights.lua` via `game.photo.set_light` and `set_lantern_suppressed`), `Time & Weather` (time-of-day and weather overrides), and `Wind & Cloth` (cloak/cloth freeze, cloth wind direction/speed/lift, world wind scale via `game.world.set_wind_scale`, cloth gravity override, quick presets, `Reset Cloth`, and `Reset Wind & Cloth` via `game.photo.set_cloth` and `reset_cloth`).
- **Presets tab**: Full-scene JSON presets spanning every tab (`camera`, `dof`, `env`, `pose`, `bones`, `ik_rel`, `cloth`, `lights`, `grid`) stored in `data/presets/<name>.json` with searchable list, `Save Preset` / `Load Preset` / `Delete` / `Refresh`, `Export Clipboard` / `Import Clipboard` JSON sharing, collapsible `Load Scope` (`Cam & DOF`, `Pose & Bones`, `Wind & Lights`, `Grid & Bars`, `Apply Cam Pos & Env`), and `Quick Slots (1-5)` backed by `data/custom_poses.json` (`studio_presets.lua`).

## Install

1. Copy `photo_studio_pose/` into `<Game>/bin64/BSX/scripts/photo_studio_pose/`.
2. Native `game.photo.*` posing, bone gizmo/IK, cloth/wind, local time scale, and studio lights require `changes: true` and `uses: ["photo"]` (already declared in `script.json`) and work with `[Lua] ServerCommands=0`. Enable `[Lua] ServerCommands=1` in `BSX/plugins/BSX.Lua.dll.ini` if using `game.world.teleport`, `game.input.set_capture`, Free Cam, or DOF/Time/Weather overrides.
3. Approve the script's `changes` prompt in the BSX Overlay (`F10` -> Mods tab).

## Offline Checks

```powershell
$env:PYTHONPATH='python'
python -B -m cdal_tools lua-check bsx\lua\cookbook\photo_studio_pose
python -B -m cdal_tools.lua_locale_check bsx\lua\cookbook\photo_studio_pose
.\build\bsx\lua\Release\bsx-lua-run.exe bsx\lua\cookbook\photo_studio_pose --mock-world --fast --seconds 2 --language ENG
```
