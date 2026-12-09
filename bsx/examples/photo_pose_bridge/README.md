# Photo Pose Bridge (Native BSX Plugin)

A C++ BSX API 3 plugin (`PhotoPoseBridge.dll`) that extends Crimson Desert's native Photo Mode and pairs with the [Photo Studio Pose](../../lua/cookbook/photo_studio_pose/README.md) Lua script for archive `.paa` pose playback, timeline freeze/scrubbing, facial expressions, LookAt control, 19-bone gizmo and IK overrides, world speed/freeze control, wind/cloth physics overrides, and up to three movable Studio Lights.

## Key Capabilities

- **Native Photo Mode Page Toggle & Controls**: Hooks `PhotoMode` via `cdal::hooks` (`Q`/`E` page switch) and creates a localized `"Photo Pose Bridge"` panel in `BSX.Overlay` using `"BSX.Locale/1"` across all 15 canonical languages (`ENG`..`ARA`) with live rebuild on language change.
- **Locale-Agnostic Live Sync (`BSX.Lua.Bus/1` + `BSX.Lua.UI/5` + INI fallback)**: Subscribes to `"photo_pose:ram.*"` topics over `"BSX.Lua.Bus/1"` so pose commands, timeline scrubbing, bone/IK gizmo edits, world speed, cloth overrides, lantern suppression, and Studio Light slots sync seamlessly regardless of active UI language, with legacy `BSX.Lua.UI/5` snapshot and `data/*.ini` fallbacks.
- **Public Service (`PhotoPose.Bridge/1`)**: Exposes `get_state`, `set_selection`, `set_transform`, `reset_pose`, `read_tick_stats`, and `set_pose_control` via [photo_pose_service.h](photo_pose_service.h).

## Building & Deploying

1. Configure and build CDAL with tools, hooks, and BSX enabled (`photo_pose_bridge` builds `PhotoPoseBridge.dll` and `photo_pose_bridge_test` runs offline unit tests).
2. Copy `PhotoPoseBridge.dll` and [PhotoPoseBridge.dll.ini](PhotoPoseBridge.dll.ini) into `<Game>/bin64/BSX/plugins/`.
3. Copy `pack/dist/photo-pose-bridge/*.cdal` into `<Game>/bin64/CDAL/packs/photo-pose-bridge/`.
4. Pair with [bsx/lua/cookbook/photo_studio_pose](../../lua/cookbook/photo_studio_pose/README.md) in `<Game>/bin64/BSX/scripts/photo_studio_pose/`.
