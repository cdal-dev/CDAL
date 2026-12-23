# PF-828: The in-game ID check left out most IDs

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-23, when the check was planned for 1.0.0.4090.
- **Builds:** every build with more than 2,000 IDs to check
- **IDs:** none
- **What broke:** `idcheck plan` covered 2,000 IDs of 1.0.0.4090 and left out 2,796. The guide still said that the limit was enough for every ID.
- **Root cause:** The default limit was a fixed number, chosen when CDAL had about 1,800 such IDs. The plan logs what it leaves out, but nothing fails.
- **Fix or workaround:** `idcheck plan` and `tools\id-check.ps1` have no limit by default. On an older copy, pass `-Limit 100000`.
- **Check that catches it now:** `test_plan_limit_and_unknown_build` plans without a limit and expects no ID left out.
- **Lessons:** A default that has to cover everything can't be a number, because the list grows.
