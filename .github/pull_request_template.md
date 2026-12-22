## What changes

<!-- One or two sentences: what this pull request changes, for whom, and why. -->

## Guides

The **Docs** check fails if code changes without these. Tick what applies:

- [ ] A new file `changes/<topic>.md` says what changed (CONTRIBUTING.md, "The changelog entry"). `CHANGELOG.md` itself stays as it is.
- [ ] `README.md` is still true (its tools table, layout, status, roadmap and steps) and holds no release notes; those go in the changelog entry.
- [ ] The guides for the changed area are updated, in plain step-by-step words (for example `docs/guides/PACKS.md` for site packs, `docs/maintainers/MAINTAINING.md` for workflows and maintainer scripts, `docs/agents/API.md` for the headers).
- [ ] I searched for every doc that mentions what changed (feature, file, command, ID, version, game build, counts), here and in the other project repositories, and updated each one in this pull request or a linked one.
- [ ] No drafts, notes or leftover files.
- [ ] If this handles a report, an author's finding or a game patch: the pitfalls register has a new file `docs/pitfalls/entries/PF-<this pull request's number>-<short-title>.md`, or an updated entry (what broke, IDs and builds, cause, fix or workaround, status, lesson).

If a change really needs no guide or changelog line (a refactor, a typo, a test), keep one of these lines with the reason, and the check passes:

No guide change needed: <reason>
No changelog needed: <reason>

## Checked

<!-- The tests you ran, and for in-game changes what you saw in game. -->
