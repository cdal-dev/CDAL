# PF-821c: Hiding the whole HUD did nothing

- **Status:** investigating
- **Kind:** contract
- **Reported:** 2026-12-22, during the in-game check of the HUD lease.
- **Builds:** 1.0.0.4090
- **IDs:** 221, 323
- **What broke:** `game.ui.set_hud_element("HudView", false)` returned `true`, and the HUD stayed on screen: the minimap, the quest text and the clock.
- **Root cause:** Not known. The call only queues the change. When the game has no control with that name, nothing happens and nothing is logged, so `true` doesn't mean that the element was found. Whether the game has a control named `HudView` has not been checked, and two other scripts that change the HUD were loaded during the test.
- **Fix or workaround:** none yet. `game.ui.hud_elements()` lists the names that were found in the running game.
- **Check that catches it now:** none. The mock world accepts every name.
- **Lessons:** A call that queues work must be able to say later that the work failed, at least in the log.
