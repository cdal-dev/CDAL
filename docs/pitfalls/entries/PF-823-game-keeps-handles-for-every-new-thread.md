# PF-823: The game keeps handles open for every thread a mod starts

- **Status:** fixed
- **Kind:** other mod
- **Reported:** 2026-12-23, during the long session on the clean install.
- **Builds:** 1.0.0.4090
- **IDs:** none
- **What broke:** Every save load left 105 to 140 Windows handles open with FastLoad's movie background. Without mods it was about 4. Nothing visible went wrong in five loads.
- **Root cause:** For every new thread in the process, the game ended up with four more registry keys and one more section open: 25, 21 and 21 new threads gave 98, 84 and 84 keys. Where the game does this was not looked up. FastLoad's own code closes what it opens. Its loading movie started 21 to 25 threads per load, 16 of them in Windows' H.264 decoder, which takes one per logical processor.
- **Fix or workaround:** FastLoad's movie decodes with two threads (Crimson-FastLoad pull request 59, not in a release yet). A load now starts 8 to 10 threads and leaves 41 to 62 handles open.
- **Check that catches it now:** none. To check by hand, compare the game's handle count (Task Manager, Details, column Handles) before and after a few save loads, with and without the mod.
- **Lessons:** Keep one worker thread for as long as the game runs, rather than a new one for each job. Windows components such as Media Foundation start threads too. When handles climb, count them by type and count the new threads before looking for a missing `CloseHandle`.
