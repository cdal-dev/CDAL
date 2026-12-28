# PF-853: The overlay said an approved script was active when it wasn't

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-28, by a player with a screenshot of the French overlay.
- **Builds:** all (not tied to a game build)
- **IDs:** none
- **What broke:** After a click on **Approve & Enable**, the Mods tab said in green that the script was approved and active. The same page showed that script as off with a load error, `off: file size limit`. A refused approval was green too.
- **Root cause:** The overlay took `BSX_OK` from the approval service as proof that the script runs. It only means that the approval is saved and a reload is queued for the next `FRAME`. The text was written once, at the click, and never looked at again.
- **Fix or workaround:** The notice says that the reload is queued. Once the approved hash or capability has left the service's pending list, it follows the script's own state: active, or approved but not active, with the reason. Every result, also a refusal or a withdrawn approval, goes away when the script's state, waiting files or approval change, or the script is removed. A refusal is measured from the first snapshot after the click, because the page can be older than the host when the player clicks. The state comes from the row's `reason` when a long traceback has pushed it out of `status`. With a Lua host older than `Approval/3`, a click whose row is gone or has another hash is refused. The service itself is unchanged.
- **Check that catches it now:** `bsx_overlay_model` (each outcome and what ends it, every language, the colours and wrapping), `bsx_overlay_startup_approval` (the clicks through `FRAME`, also on a page older than the host), `bsx_overlay_snap_smoke` (a long reason stays inside the window) and `bsx_lua_changes_permissions` (what the Lua host reports before and after the reload). The overlay is off in a default build: configure with `CDAL_BUILD_BSX_OVERLAY=ON` to run the first three.
- **Lessons:** A queued request is not a result. Word it as queued, and take the result from the place that has it. Give every message about a state a rule for when it ends.
