# PF-833: The automatic update check opened a window over other games

- **Status:** workaround
- **Kind:** tool
- **Reported:** 2026-12-23, by a player who saw a PowerShell window while playing another game.
- **Builds:** none; this is about the updater.
- **IDs:** none
- **What broke:** With automatic updates on, a PowerShell window opened for a moment every two hours. It took the focus and minimized some games.
- **Root cause:** The Windows task ran `powershell.exe -WindowStyle Hidden`. PowerShell applies that option only after Windows has opened its console window.
- **Fix or workaround:** The player can hide the window or have it check less often, in CDAL Companion's **Settings** or with `Keep CDAL updated.cmd`. The task then runs `conhost.exe --headless powershell`, which opens no window. It isn't the default, because some antivirus programs get suspicious of a script that runs hidden, and one that blocks it would stop the updates without a word.
- **Check that catches it now:** `tests/powershell/updater.Tests.ps1` makes the task each way, runs the hidden one's command and answers the questions of `Keep CDAL updated.cmd`. It can't see whether a window opens: look at that once on a real PC after changing the command.
- **Lessons:** `-WindowStyle Hidden` hides a window, it doesn't prevent one. Something that runs by itself on a player's PC should say how it shows itself and let the player choose.
