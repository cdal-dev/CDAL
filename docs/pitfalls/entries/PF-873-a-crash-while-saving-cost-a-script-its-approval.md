# PF-873: A crash while a script saved its settings cost it its approval

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2027-01-02, by the bug hunt before CDAL 0.12.0. No player or author reported it.
- **Builds:** doesn't depend on the game build.
- **IDs:** none
- **What broke:** BSX Lua writes `settings.ini` and the files in `data/` to a temporary file first. When the game crashed in that moment, the file stayed. `.bsx_settings_tmp_<process ID>` in the script's folder changed the approval hash, so a script with `"changes": true` was off until the player approved it again. `.bsx_tmp_<process ID>` in `data/` counted towards the 4 MiB that a script may fill, and no later start took it away.
- **Root cause:** Confirmed in `bsx/lua/filesystem.cpp`: only the write that made the file also removed it, and the name holds the process ID, so a later run never used the same name again.
- **Fix or workaround:** BSX Lua deletes these files when it loads the script, before it looks at the approval and the space. It leaves a file alone when its name belongs to a process that still runs. When someone runs an approval tool between the crash and the next start, the tool still counts the file, and the player is asked once more.
- **Check that catches it now:** `bsx_lua_data_files` puts such files next to files with similar names and checks which ones are gone after the load.
- **Lessons:** Whoever writes through a temporary file also needs the step that finds it after a crash, and it has to run before anything counts or hashes the folder.
