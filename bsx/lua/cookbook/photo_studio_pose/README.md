# Photo Studio Pose

Pose Kliff, light the scene and frame a screenshot in the BSX overlay. The script runs on BSX Lua API 9. It uses the game's own animations. No separate bridge DLL or site pack is needed.

## Install

1. Install CDAL, BSX, BSX Lua and BSX Overlay in the game's `bin64` folder. Use CDAL 0.9.1 with BSX 0.7.1 or later. The overlay is experimental and ships disabled.
2. Extract the standalone ZIP into `bin64`. Check that you have `bin64/BSX/scripts/photo_studio_pose/script.json`. If installing from source, copy the whole `photo_studio_pose` folder into `bin64/BSX/scripts/` once.
3. Run `bin64/BSX/Approve BSX scripts.cmd`. Approve **Changes** for Photo Studio Pose and enable the overlay. Keep `[Lua] SnapshotProvider=1`. If you want all the camera and world controls, also enable `[Lua] ServerCommands=1`. You can approve the script again in **F10 → Mods** after an update.
4. Launch the game and load a save as Kliff. Press **F10** and select **Photo Studio Pose**. If the panel is missing, check `[Overlay] Enabled=1` in `BSX/plugins/BSX.Overlay.dll.ini` and review `BSX/bsx.log`.

| Setup | Available controls |
|---|---|
| Changes approved | Poses and timeline, expressions, look direction, bone sliders, character position, studio lights, cloth, world freeze, framing and local presets |
| Also enable ServerCommands | Free Cam, camera speed, field of view, roll, depth of field, mouse capture for dragging, teleport, time, weather and world wind scale |

Set ServerCommands in `BSX/plugins/BSX.Lua.dll.ini` and restart the game if changing it manually. Features also depend on the IDs available for your build. A checked BSX build can lack posing support. If controls are unavailable, check your CDAL database and BSX version.

## Take your first photo

1. Stand in an open area. Open **Presets**, choose **[Studio] Golden Hour Portrait** and select **Load Preset**. The pose starts paused. The lights are placed relative to Kliff. For a jumping pose, try **Frozen in Motion**.
2. In **Character & Pose**, drag **Timeline** or use **-1f** and **+1f** to pick the frame. Choose an expression. **F6** toggles the bone gizmo. For hand placement, select **Free-Hand Grab (IK)**.
3. If camera controls are enabled, press **F9** to detach the camera. Close the overlay with **F10**. Use **WASD** to move, **E/Q** to rise or descend, **Shift** for fast travel and **Alt** for fine adjustment. For the portrait, start about three metres away and adjust focus under **General & Camera**.
4. In **Lights & World**, adjust the three lights. **Override Wind** affects cloth. If you also applied Studio weather, wind changes preserve the rain, snow and clouds.
5. Turn off the grid and gizmos, close the overlay and take a screenshot using your usual capture key.
6. Reopen **General & Camera** and choose **Reset Everything & Return to Gameplay**. This clears active posing, lights, camera and environment effects, world freeze and framing. It keeps saved files and hotkey preferences. Teleports move the player and are not undone.

Photo overrides are shared. Resetting also clears photo overrides from other Lua scripts. After a reset or a world change, pausing or stopping the last script that used the photo controls again restores the defaults.

**Reset Pose** affects the character. **Stop Pose** stops the clip. **Reset Env** requests the time captured before the first change in this session on the same game day and releases the weather override. Switching saves discards that time even when Studio is paused. Loading a scene with the environment turned off also resets the clock and weather if **Apply Cam Pos & Env** is selected.

## Save and share a scene

- **Save Preset** stores a new file under `data/presets/`. Duplicate names get a suffix. International labels are encoded into portable filenames. Select a saved row to delete it. The six built-in scenes are read-only.
- **Load Scope** chooses which parts to restore. **Apply Cam Pos & Env** starts off. Enable it before loading if you want to move Free Cam back to a saved position or apply the scene's time and weather. **Cam & DOF** controls lens settings independently. No built-in scene moves the camera to a fixed world location.
- **Export Clipboard** copies the current scene as JSON. **Import Clipboard** applies the selected parts of a shared scene and saves a local copy only after the requests succeed. If a pose or speed change fails, earlier changes may already be visible. Use **Reset Everything & Return to Gameplay** before retrying. **Quick Slots** store five scenes in `data/custom_poses.json`.
- **Save Shot** and **Load Shot** use three bookmarks in `data/bookmarks.json`. Updated hosts restore viewing direction as well as position. Older bookmarks and BSX 0.7.1 restore position without changing aim.
- **Save INI** stores preferences in `settings.ini`. Freeze lasts for the session. A saved scene can still deliberately restore a frozen world.

## Explore the catalog

The searchable picker includes 66 curated favorites and 14 archive packs. Its 4,806 entries reference 4,758 distinct clip paths. Some clips depend on the original scene, mount, prop or equipment. A clip appearing in the archive does not guarantee a good result in every situation. Use **Stop Pose** or **Reset Pose** if a clip looks wrong.

The overlay supports all 15 BSX languages. The curated poses have translated names. In other languages the archive uses localized descriptions and numbered variants. The underlying clip paths stay the same when you change languages.

## Update or remove

Back up `settings.ini`, `data/bookmarks.json`, `data/custom_poses.json` and `data/presets/` before updating. Keep the new `data/catalogs/` files. Approve the updated script. To uninstall, reset the studio, exit the game and remove only `BSX/scripts/photo_studio_pose/`.
