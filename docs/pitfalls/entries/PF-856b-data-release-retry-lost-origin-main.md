# PF-856b: The data release retry lost origin/main when Git prunes on fetch

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-28, by the Windows test run for the BSX release checklist.
- **Builds:** independent of game build. Reproduced with Git 2.55 on Windows.
- **IDs:** none
- **What broke:** When the status site was published in between, the retry of a data release failed with `cannot lock ref 'refs/remotes/origin/main'`, or left no `origin/main`.
- **Root cause:** With `fetch.prune` on, `git fetch origin +main:refs/remotes/origin/main` deletes `origin/main`. `git fetch origin main` and the full name `+refs/heads/main:refs/remotes/origin/main` keep it.
- **Fix or workaround:** `delivery.py` fetches the full name. On an older checkout, run it with `fetch.prune` off.
- **Check that catches it now:** `test_data_release_tries_again_when_the_site_was_published_in_between` turns pruning on itself, whatever the user's Git settings are.
- **Lessons:** Write both sides of a fetch refspec in full. Tests that run Git should set the options they depend on.
