# PF-829: Companion reads stayed off after a game update

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-22 by the in-game check of the clean install, and by kilroy-abstergo's roster test on 1.0.0.4090 in [CDAL issue 26](https://github.com/cdal-dev/CDAL/issues/26).
- **Builds:** 1.0.0.4090
- **IDs:** 63, 304, 305, 319, 732, 738, 739, 3470, 3474, 3477, 3478, 3633, 3634, 3636, 4098, 4810, 5450, 5451, 6206, 6285, 6286, 6288
- **What broke:** `game.companions` and `BSX.Companions` answered `companion layout not checked for this build` on 1.0.0.4090, although every ID they need has a value there.
- **Root cause:** The clan, hire and party fields have no IDs, so the code only runs on builds it names: 1.0.0.3999 and 1.0.0.4014 for the roster, 1.0.0.4014 for the client AI state. Nobody compared the layout when 1.0.0.4090 came, and nothing on patch day said that a feature was waiting for it.
- **Fix or workaround:** The fields were [compared on 1.0.0.4090](../../research/BUILD_EVIDENCE.md#builds-4014-to-4090-companion-reads): none moved, and the AI states kept their names. Both lists, now in `bsx/lua/companion_reader.hpp`, have the build. The call trace and the private walking trial still refuse it.
- **Check that catches it now:** Patch day's build pull request lists every line in the BSX sources that names game builds without the new one (`named_build_gates` in `python/cdal_tools/patch_day.py`). `companion_build_tests` in `bsx_lua_companions` checks which builds the reads accept.
- **Lessons:** A feature that names its builds is safe after an update, but it goes off without anyone noticing. List such features on patch day, and compare the code behind their fields. A resolved ID says nothing about them.
