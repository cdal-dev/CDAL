# PF-871: CDAL Companion named a CDAL version that was too low for a script

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2027-01-02, by the bug hunt before CDAL 0.12.0. No player or author reported it.
- **Builds:** doesn't depend on the game build.
- **IDs:** none
- **What broke:** The "Requires CDAL" line of Companion and `cdal-studio check` said 0.10 or 0.11 for some Lua scripts that need 0.12. An author who copied it would have sent players on CDAL 0.11 a script that doesn't work there. Of 20 small scripts that all need 0.12, 8 got a lower version.
- **Root cause:** Three causes, all confirmed in `studio/core/src/check.rs`. New functions were missing from its list, and new options of older functions had no place in it. A name only counted with the bracket after it, so `game.targeting.around{...}` and a function kept in a local were missed. And `optional`, `conflicts` or a version range in `script.json` set the version to 0.11 without looking at what was found before.
- **Fix or workaround:** The list has the new functions, a second list has the new options, and Lua files over 64 KiB ask for 0.12. The highest version wins. The check reads the script without running it, so it can miss a new option: a `lifetime` in an options table that the script fills in before the call, or an actor passed to `game.combat.action` through a local name or after a nested call. Check the version yourself then.
- **Check that catches it now:** `a_new_lua_function_counts_however_a_script_uses_it` and `new_lua_functions_ask_for_their_release_api_and_approval` in `check.rs`. Nothing notices a new function or option that nobody adds to the lists; the release steps in [MAINTAINING.md](../../maintainers/MAINTAINING.md) ask for it.
- **Lessons:** A new option of an old function needs a newer CDAL as much as a new function does. When two rules each give a lowest version, take the higher one.
