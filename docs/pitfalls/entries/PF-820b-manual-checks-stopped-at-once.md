# PF-820b: Checks started by hand stopped at once

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-22, when a draft pull request's Windows checks were started by hand.
- **Builds:** none; this is about the repository.
- **IDs:** none
- **What broke:** A manual run of the **CI** workflow failed after a few seconds at **What changed** with `argument --base: expected one argument`. It should build and test everything.
- **Root cause:** A manual run has no commit to compare with, so `BASE` is empty. Windows PowerShell leaves an empty argument out when it starts a program, so `--base ""` arrives as `--base` alone.
- **Fix or workaround:** `ci_scope.py` reads `--base` without a value as an empty one, which means build.
- **Check that catches it now:** `test_ci_scope.py` calls it that way.
- **Lessons:** A program that Windows PowerShell starts can't count on getting an empty argument. Give the option a meaning without a value, or read the environment variable in the program.
