# PF-821c: Hiding the whole HUD did nothing

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-22, during the in-game check of the HUD lease.
- **Builds:** 1.0.0.4090
- **IDs:** 221, 323, 1198, 2899, 6136
- **What broke:** `game.ui.set_hud_element("HudView", false)` returned `true`, and the HUD stayed on screen. Hiding another view worked, but only until the map or the inventory was opened and closed.
- **Root cause:** The game has a view named `HudView`, but it draws nothing itself. The minimap, clock and quest text are in `MinimapView`, and the health bar and buffs in `StatusGaugeView`. The game hides and shows its views with the class `!cpp-none`, which BSX uses too, so closing a menu took away the class BSX had added.
- **Fix or workaround:** `HudView` now stands for the 11 views that make up the HUD (`bsx/lua/hud_views.hpp`). BSX checks about 20 times a second that a hidden view still has the class. It remembers which views it hid, so it doesn't show one that the game had hidden. The first version of the fix also hid the real `HudView`, and then no menu opened: BSX now never hides that one.
- **Check that catches it now:** `hud_views_tests` in `bsx_lua_api9` checks which views belong to the HUD, that `HudView` itself isn't one of them, and that a view hidden by its own name stays hidden. Only the running game shows whether the names are still right after a patch: hide the HUD, then open and close the map, the inventory and the pause menu.
- **Lessons:** A name in the game's UI doesn't say what the view draws, so look at the screen before writing that it is "the whole HUD". After hiding something, open every menu once. `true` from a call that queues work only means queued.
