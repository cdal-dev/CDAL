# PF-856c: The AI repair runner's daemon found its port taken

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-28, by one Windows test run that failed with WinError 10048 and passed unchanged afterwards.
- **Builds:** independent of game build.
- **IDs:** none
- **What broke:** `tools/auto-repair-ai.py` could stop because its `diff-query` daemon exited before it was ready. The one failure seen was in `test_every_id_refused_means_nothing_is_committed`.
- **Root cause:** The runner found a free port, released it and passed the number on. The daemon bound it only after loading both images, so another program could take it first. The program that took it in the failed run is unknown.
- **Fix or workaround:** The runner starts the daemon with `--port 0`. The daemon binds a free port itself and reports it, and the runner reads the number from that line.
- **Check that catches it now:** `test_the_daemon_picks_its_own_port` and `test_a_daemon_that_reports_no_port_is_refused`.
- **Lessons:** The process that listens has to choose the port. Any number passed to it can be taken on the way.
