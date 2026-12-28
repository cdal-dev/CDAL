# PF-856: Approval was offered for scripts too big to load, and a linked settings.ini passed the checks

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-28, in the BSX release checklist.
- **Builds:** independent of game build.
- **IDs:** none
- **What broke:** `Approve BSX scripts.cmd`, the Linux tool, `bsx-approve` and Companion offered approval for a script with a Lua source over 256 KiB. The game then refused to load it. Companion's Check skipped a `settings.ini` that was a link, a junction or a folder. `lua-check` skipped folders, junctions and links to missing files, and `bsx-doctor` skipped links to missing files.
- **Root cause:** The approval tools only applied the 8 MiB limit for the whole folder. The checks asked "is this a regular file?" and took no as "there is no such file".
- **Fix or workaround:** All approval tools check the size of `main.lua`, each module and `settings.ini` before they ask, and name the file, its size and the [maximum](../../../bsx/lua/README.md#lua-source-files-and-modules). In the checks only a missing `settings.ini` passes unseen.
- **Check that catches it now:** `test_bsx_approve_ps.py` runs the Python, Linux and PowerShell tools at the limit and one byte above it. `oversized_scripts_are_not_approved` covers Companion. `test_studio_parity.py` compares Companion, `lua-check` and `bsx-doctor` on folders, links and junctions.
- **Lessons:** Two differences remain. The game treats a folder named `settings.ini` as missing in an approved script, and Companion doesn't detect a hard-linked one. Behaviour on Wine and Proton is untested.
