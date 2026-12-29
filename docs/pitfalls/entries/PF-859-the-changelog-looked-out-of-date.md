# PF-859: The changelog looked out of date between releases

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-12-29, when nothing merged since 0.11.0 showed in `CHANGELOG.md`.
- **Builds:** none; this is about the repository.
- **IDs:** 47
- **What broke:** **Unreleased** was empty while 20 entries waited in `changes/`. Readers look in `CHANGELOG.md`, so finished work looked forgotten.
- **Root cause:** Since [PF-820](PF-820-pull-requests-clashed-in-shared-lists.md), entries are files of their own, and only the release moved them into `CHANGELOG.md`.
- **Fix or workaround:** The Publish workflow collects the entries on `main` after every merge (`python -m cdal_tools changelog --push-main`). Pull requests still add a file, so they don't clash.
- **Check that catches it now:** `test_changes.py` covers the collection, a merge at the same moment and a refused push. `test_publish.py` covers the copy to the clean repository. The Release workflow warns about entries still under Unreleased.
- **Lessons:** When entries move to a new place, check that the page people read still shows them.
