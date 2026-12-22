# PF-820: Pull requests clashed in shared lists

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-12-22, when checks and merges took most of a day.
- **Builds:** none; this is about the repository.
- **IDs:** none
- **What broke:** Of 107 pairs of neighbouring changes merged since 2026-12-15, 45 could not have been open side by side without a clash: 33 in `CHANGELOG.md`, 13 in the pitfalls register and about 10 in the generated ID lists. GitHub starts no checks on a pull request that clashes and tells nobody. Each fix by hand sent the pull request to the back of the queue for another full run.
- **Root cause:** Every pull request added lines at the same place of `CHANGELOG.md` and took the next `PF-` number, which the tests wanted without gaps. Two pull requests with new IDs wrote the same generated lists.
- **Fix or workaround:** A changelog entry is a file in `changes/`, and a new pitfall is a file in `docs/pitfalls/entries/` with its pull request's number. `python -m cdal_tools sync-main` merges `main` and writes the generated lists again.
- **Check that catches it now:** `test_pitfalls.py` refuses new entries on the register's page. The **Docs** check asks for an entry in `changes/`, `test_changes.py` checks that a release can collect every file, and `test_sync_main.py` covers the merge.
- **Lessons:** Give each pull request its own file wherever everyone adds to one list, and take its number from something that is already unique. A generated file is never merged by hand.
