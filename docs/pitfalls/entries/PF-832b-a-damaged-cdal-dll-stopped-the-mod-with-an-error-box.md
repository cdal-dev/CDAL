# PF-832b: A damaged cdal.dll could stop a mod behind a Windows error box

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-23 by the trial packaging of CDAL 0.11.0: the C++ tests hung at `loader_damaged`, and in the next run at `bsx_combat_report`, on GitHub's Windows machine.
- **Builds:** all, no game address is involved
- **IDs:** none
- **What broke:** `cdal::loader::load()` promises one sentence for the player when `cdal.dll` is damaged. Windows can show its own "Bad Image" box first, and the thread that called `load()` waits until someone clicks it. In a full-screen game that box can stay unseen. The hot reload code in the SDK did the same with a half-written logic DLL: its worker hung instead of reporting `rejected`. Neither was in a release with this mistake. BSX had the same gap in its releases: a damaged `cdal.dll` or plugin DLL could hold the game's start behind the box.
- **Root cause:** `load()` and `bsx/include/bsx/reload/host.cpp`, and BSX's own loading of `cdal.dll` and plugins, called `LoadLibraryExW` without switching off Windows' error boxes for the thread. The test passed on the maintainer's PC, where the CI run shows no such box.
- **Fix or workaround:** All of them set `SEM_FAILCRITICALERRORS` for their own thread while Windows loads the DLL and put the old mode back. In BSX that is `load_library_quiet()` in `bsx/src/quiet_load.hpp`; `bsx.log` then names the file and the error.
- **Check that catches it now:** `loader_new` reads the thread's error mode while the DLL loads and after it, and `bsx_combat_report` replaces a logic DLL with a broken one. `bsx_cdal_preflight` does the same check for BSX with a damaged `cdal.dll`. The loader tests stop after 60 seconds, and CI and the Release workflow stop any other C++ test after 5 minutes.
- **Lessons:** A test that loads a broken DLL can pass on one machine and hang on another. Check the error mode itself, and give every test a time limit: CTest has none here by default.
