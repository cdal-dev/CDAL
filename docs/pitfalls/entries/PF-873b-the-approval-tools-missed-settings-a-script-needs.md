# PF-873b: The approval tools missed settings that a script needs

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2027-01-02, by the bug hunt before CDAL 0.12.0. No player or author reported it.
- **Builds:** doesn't depend on the game build.
- **IDs:** none
- **What broke:** `Approve BSX scripts.cmd`, the Linux tool and the SDK's `bsx-approve` knew 40 of the 83 names that need `[Lua] ServerCommands=1` and 27 of the 43 that need `SnapshotProvider=1`. They approved a script that uses only the others, such as `game.skills.learn` or `game.interaction.auto_pickup`, without asking for the setting. The script then loaded, and every change it asked for was refused. Companion missed 5 names for `SnapshotProvider=1`.
- **Root cause:** BSX Lua, the three approval tools and Companion each keep their own list. New functions went into the one in `bsx/lua/host.cpp` only.
- **Fix or workaround:** The lists are the same now. Older tools: set `ServerCommands=1` under `[Lua]` in `BSX/plugins/BSX.Lua.dll.ini` yourself when a script's log line says that it needs it.
- **Check that catches it now:** `test_the_tools_know_every_function_the_host_looks_for` in `python/tests/test_bsx_doctor.py` reads the names from `host.cpp` and compares `bsx-approve` and Companion with them. `test_bsx_approve_ps.py` compares the two tools for players with `bsx-approve`.
- **Lessons:** When the same list has to exist in three languages, a test that reads the first one and compares the others costs less than one missed name.
