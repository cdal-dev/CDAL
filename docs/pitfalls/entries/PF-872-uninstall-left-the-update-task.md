# PF-872: PowerShell kept opening after CDAL was removed

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2027-01-02, by a player whose install failed and who then tried to uninstall. They didn't say which download it was or name the task, so that it was CDAL's is likely, not confirmed.
- **Builds:** none; this is about the updater and CDAL Companion.
- **IDs:** none
- **What broke:** After an attempt to uninstall, a Windows task opened powershell.exe every two hours.
- **Root cause:** Uninstalling never creates the task **CDAL data update**. Two other ways lead there. `bin64\CDAL` had no file to uninstall with, and `Keep CDAL updated.cmd` turned automatic updates on without a question that could be answered with no: up to 0.10.0 by a double-click alone, in 0.11.0 after two questions where Enter also turned them on. And deleting CDAL's files by hand, or uninstalling only the CDAL Companion app, left the task behind.
- **Fix or workaround:** `Keep CDAL updated.cmd` asks first, and only `Y` turns automatic updates on. `Uninstall CDAL.cmd` removes CDAL, BSX and the task. Companion's uninstaller asks whether to delete the task. A player who still has it deletes **CDAL data update** in Windows Task Scheduler ([automatic updates](../../guides/QUICKSTART.md#automatic-updates)).
- **Check that catches it now:** `tests/powershell/updater.Tests.ps1` answers the new question with Enter, `n` and `Y`, and runs `Uninstall CDAL.cmd` with a real task. `python/tests/test_companion_uninstaller.py` checks that Companion's uninstaller names the same task and asks in every language of the installer.
- **Lessons:** A file that turns on something that runs by itself asks first, and Enter means no. Whatever a tool sets up outside its own folder needs a visible way to remove it, next to the one that made it.
