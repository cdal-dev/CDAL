# PF-829b: A hook that checks its caller refused every call behind BSX

- **Status:** workaround
- **Kind:** hook
- **Reported:** 2026-12-23, while the companion reads (PF-829) were checked in game.
- **Builds:** 1.0.0.4090. It doesn't depend on the build.
- **IDs:** 41
- **What broke:** Crimson FastLoad 1.2.8 with a fixed `SaveSlot=<number>` stopped at the title screen when BSX was installed. `SaveSlot=latest` loaded.
- **Root cause:** FastLoad redirects a load only when the game's own Continue asked for it, and checked that with `_ReturnAddress()` in its `SaveGame::LoadSlot` hook. BSX hooks the same function at priority 1000, so FastLoad's detour was called from BSX, and the return address was never the game's.
- **Fix or workaround:** Fixed in FastLoad 1.2.9. With 1.2.8, use `SaveSlot=latest`. The fix is a CDAL mid hook at the function's entry that keeps the game's return address, as in [Return addresses across chains and mid hooks](../../guides/MOD_AUTHORS.md) (Crimson-FastLoad pull request 60). With it, a fixed slot loaded in the game on 2026-12-23 with BSX 0.9.0.
- **Check that catches it now:** `tests/observation.cpp` in Crimson-FastLoad calls its hook the way another mod's hook does. Nothing in CDAL can see that a mod compares its return address.
- **Lessons:** Test a caller check with a second mod in the chain. FastLoad had solved this for the loading queue and missed the same check one function further. Log which condition refused: `stop_reason=12` stood for eight of them.
