# PF-832d: A run archive held another run's bsx.log

- **Status:** open
- **Kind:** tool
- **Reported:** 2026-12-23, found in the last test round of CDAL 0.11.0.
- **Builds:** all, no game address is involved
- **IDs:** none
- **What broke:** When the game runs once with BSX but without `cdal.dll`, that start writes a new `BSX\bsx.log`. The next start with `cdal.dll` stores that log in `CDAL\runs` under the earlier run, so a problem report about the earlier run holds the wrong log.
- **Root cause:** `cdal_session_keep_previous_run` in `src/cdal_runs.cpp` only checks that `bsx.log` isn't older than the run it stores. A start without `cdal.dll` leaves no session record, so nothing says that the log is newer than the run's end.
- **Fix or workaround:** Compare the time in the first line of `bsx.log` with the start of the run in `session.json`. Not fixed yet: the end of a run that crashed isn't known, and a wrong guess there would leave out the log of the crash itself.
- **Check that catches it now:** none
- **Lessons:** A log belongs to a run only when the log says so. A file time shows the last write, not who wrote it.
