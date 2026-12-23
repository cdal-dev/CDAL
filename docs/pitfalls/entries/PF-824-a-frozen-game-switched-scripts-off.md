# PF-824: A frozen game switched scripts off

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-23, during the long session on the clean install.
- **Builds:** 1.0.0.4090
- **IDs:** none
- **What broke:** In 3 of 31 game starts, BSX Lua switched off scripts that had done nothing wrong, seven times in all: `dps_meter` (three times), `companion_inspector` (twice), `player_toolkit` and `auto_potion_lifesaver`. The log said `callback time limit exceeded (wall=1074ms ... cpu=0.000000ms ... cap=500ms)`. They stayed off until a reload.
- **Root cause:** Since [PF-113](../README.md#pf-113-unpaused-win32-systemmemorymousei18n-bindings-and-wall-clock-preemption-tripped-the-50-ms-watchdog-during-loading) the limit counts processor time, but a second limit of 500 ms counted time on the clock. All seven callbacks had used 0 ms of processor time. Three times the log shows the whole game frozen or stuttering at that moment, once in a frame of more than 4 seconds. In five of the seven the PC had 3 GB of free memory or less. What held the game up in each case is not proven. The three starts all had a new `BSX.Lua.dll`, but the limit's code was the same in the old one, and the changed code wasn't called by these scripts.
- **Fix or workaround:** Only processor time switches a script off at once. A wait over 500 ms gives a warning, and the third within 10 seconds switches the script off, because then the script itself may be holding the game. Without a processor time from Windows the old limit applies.
- **Check that catches it now:** `bsx_lua_timeout_interpreted` and `bsx_lua_timeout_jit` run a callback that waits 700 ms and 520 ms and stays on, and goes off at the third wait. The endless loops in the same tests still stop.
- **Lessons:** A limit on clock time blames whoever was running when the PC stalled. Measure what the script did itself, and look at processor time first when a time limit fires.
