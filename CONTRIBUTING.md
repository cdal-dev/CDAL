# Contributing to CDAL

CDAL lives at [github.com/cdal-dev/CDAL](https://github.com/cdal-dev/CDAL). This page says what you can do there and how, step by step.

## What you can do

The public repository at `cdal-dev/CDAL` is open to everyone. Anyone with a GitHub account can inspect the code, open issues, and send pull requests from a fork:

| You can | You can't |
|---|---|
| Read the code and the guides, download releases | Push to `cdal-dev/CDAL`, not even to a new branch |
| Open issues: bug reports, ID requests, mod enrollments | Approve or merge pull requests, push tags or publish releases |
| Fork the repository and open pull requests from your fork | Change labels or close other people's issues |

Only the maintainer reviews, approves, and merges pull requests and publishes releases. This repository holds the finished commits on `main`, the releases and the issues. The day-to-day work (branches, checks and builds) happens in a private work repository, and each finished change is copied here. So a pull request you open here is read here, but its checks don't run here: the maintainer takes your change into the work repository, tests and merges it there, and it then appears on `main` here.

The [licence](LICENSE) allows source inspection, private builds and modifications, and contribution forks and test builds shared for review. Publishing an independent fork, modified release or repackaged distribution requires written permission. Repository access does not grant that permission. Contributions submitted after this licence change use its contribution terms: you keep ownership and allow the maintainer to incorporate and distribute them as part of CDAL/BSX. Identify separately licensed material.

Using AI or other automated tools to inspect the source or prepare a contribution does not expand the [licence](LICENSE) permissions or waive its written-permission requirements. The same contribution and redistribution terms apply.

## Report a problem

Double-click `bin64\CDAL\Collect report.cmd`. It collects the logs, leaves out personal data, and opens the **Bug report** form filled in. The steps are in [docs/guides/REPORTING.md](docs/guides/REPORTING.md).

## Ask for a new ID

Run the request tool from the SDK. It finds the addresses your mod uses and files the **Request an ID** issue. The steps are in [docs/guides/REQUEST_IDS.md](docs/guides/REQUEST_IDS.md). If you'd rather add the ID yourself, follow [Send a change](#send-a-change-with-a-pull-request) below with the steps in [Adding a symbol](docs/maintainers/MAINTAINING.md#adding-a-symbol).

## Helping on Patch Day

Patch Day cannot guarantee that every ID resolves immediately. When a game update rewrites functions, shifts struct layouts, or moves code behind protector changes, broken IDs are quarantined (`none`) rather than guessed, so mods stay stable while follow-up updates restore them once verified. Contributors can help speed up recovery in three ways:

1. **Resolve broken or quarantined IDs (pull request):** Open the **Missing / none only** view on [CDAL & BSX Hub (Game Builds & IDs)](https://cdal-dev.github.io/status/game-builds.html) or check [docs/reference/ids.md](docs/reference/ids.md). Use `cdal_tools` (`suggest`, `diff-query`, `disasm`, `xrefs`, `strings`, `rtti`) from the game's own code only (never other mods' patterns, and never commit game binaries or dumps), verify the register/offset contract and `game_code` record following [docs/agents/ID_FINDING.md](docs/agents/ID_FINDING.md), run `cdal_tools gen` + `validate --check-generated`, and submit a fork PR.
2. **Test in game and send reports:** Double-click `bin64\CDAL\Collect report.cmd` to attach `CDAL/hooks.log` and `BSX/bsx.log` if a feature fails or behaves unexpectedly on a new build.
3. **Verify BSX Lua & site packs:** Check shipped Lua byte expectations on new builds with `python -m cdal_tools lua-bytes`, update mod site packs, or open an ID request when a site changed meaning.

## Enroll your mod

Enroll it in CDAL Companion, which opens the **Enroll a mod** issue form filled in ([docs/guides/ENROLL.md](docs/guides/ENROLL.md)). You can also opt in (`public_ids: true`) so visitors on the Hub's **Game Builds & IDs** page who enable public mod tags see your mod listed next to its declared IDs.

## Have your mod ported for you

If you'd rather not port your mod yourself, open the **Port my mod** issue form (or ask on the [CDAL Discord server](https://discord.gg/Ucyp39ayUX)) and share its source. The maintainer ports it and sends it back to you: [We can port it for you](docs/guides/MOD_AUTHORS.md#we-can-port-it-for-you).

## Send a change with a pull request

Use this for a fix, a new ID, an enrollment, a BSX Lua example or cookbook recipe, a CDAL Companion fix, or a change to a guide. You work on your own copy of the repository (a **fork**) and ask for your change to be taken in (a **pull request**).

### In the browser only (small changes, such as a guide or one JSON file)

1. Open the file on [github.com/cdal-dev/CDAL](https://github.com/cdal-dev/CDAL) and click the pencil icon (**Edit this file**). GitHub says you need a fork to make changes: click **Fork this repository**.
2. Make the change. Click **Commit changes...**, write in one line what it does, and click **Propose changes**.
3. On the next page click **Create pull request**. Say what the change does and why, then click **Create pull request** again.

### With git and the GitHub CLI (anything bigger)

You need [Git](https://git-scm.com/downloads) and the [GitHub CLI](https://cli.github.com/) (`gh`), logged in with `gh auth login`.

1. **Fork and clone, once.** In a terminal, in the folder where you keep your projects:
   ```
   gh repo fork cdal-dev/CDAL --clone
   cd CDAL
   ```
   This makes your fork, `<your name>/CDAL`, clones it, and sets `origin` to your fork and `upstream` to `cdal-dev/CDAL`.
2. **Start each change from the latest main**, on a new branch with a short name:
   ```
   git fetch upstream
   git switch -c fix-something upstream/main
   ```
3. **Make the change and check it.** For a change to `db/`, run `python -m cdal_tools lock` first if you added an ID, then `python -m cdal_tools gen`, and then `python -m cdal_tools validate --check-generated` (with `PYTHONPATH=python`). The full test commands are in [AGENTS.md](AGENTS.md#working-on-cdal-itself).
4. **Commit and push to your fork:**
   ```
   git add <the files you changed>
   git commit -m "One line that says what the change does"
   git push -u origin fix-something
   ```
5. **Open the pull request:**
   ```
   gh pr create --repo cdal-dev/CDAL --base main --fill
   ```
   It prints the pull request's link. `--fill` uses your commit message as the description; open the link and fill in the template's checklist, or write the description with `--body`. Without `gh`, open your fork on GitHub and click **Compare & pull request**.

### What happens next

1. No checks run on the pull request itself. That is expected: the maintainer reads your change, takes it into the work repository and runs the checks there. You don't need to do anything.
2. If a check fails or the maintainer asks for changes, you get a comment on the pull request. Fix it on the same branch, commit, and `git push` again. The pull request updates by itself.
3. When the change is in, it shows up as a commit on `main` here, with you named as its author or co-author using your GitHub noreply identity (so GitHub still lists you as a contributor on `cdal-dev/CDAL`). The maintainer closes your pull request with a link to that commit; GitHub shows it as closed, not merged. Your branch can then be deleted.

### The changelog entry

Don't edit `CHANGELOG.md`. Your pull request adds its own file, so it never clashes with another one, and after the merge the entry moves under **Unreleased** by itself:

1. Make a file in `changes/` with a short name for your change, in small letters and dashes: `changes/faster-start.md`.
2. Write what changed for the people who use it, as bullets. Link to a guide from that folder, with `../` in front:
   ```
   - **The game starts faster** with many mods ([guide](../docs/guides/QUICKSTART.md)).
     - A detail goes on its own line, indented.
   ```
3. New or changed IDs go into one bullet that starts with `- **Database (<the ID numbers>)**:`.
4. Something only the maintainer notices (a workflow, a maintainer script) goes under a line `### For maintainers` in the same file. That part isn't copied to the public repository.

To see everything that is waiting for the next release, open `CHANGELOG.md`. `python -m cdal_tools changelog` (with `PYTHONPATH=python`) also shows the entries of your own branch.

### Rules for every change

- Guides change in the same pull request as the code: a change to a tool, a command, a file format or a behaviour also adds a [changelog entry](#the-changelog-entry) and updates every guide it affects, in plain step-by-step wording. Keep `README.md` true, but keep it an overview: change it when a component, command, tool script, guide or roadmap item changes, and never add release notes or per-feature status paragraphs to it (`test_readme_is_an_overview` checks this). The **Docs** check on the pull request fails when code changes without a changelog entry, or when a path it maps to a guide (`AREAS` in `python/cdal_tools/docs_check.py`) changes without that guide; its message names the guides. Before you push, search the repository (and the other project repositories, for a tool or text they share) for every name your change touches, and update every doc that mentions it in the same pull request; reviewers check this too. The check also fails on any guide that names a game build as the "current" or "latest" one, because that is wrong after the next game patch: say what it was checked on and when, or link [the builds list](docs/reference/builds.md). If your change really needs neither (a refactor, a typo, a test), add a line `No guide change needed: <reason>` or `No changelog needed: <reason>` to the pull request's description; the check runs again when you save it. Run it yourself before you push with `python -m cdal_tools docs-check` (with `PYTHONPATH=python`).
- Only finished work: no `TODO`, `FIXME`, `TBD` or `WIP` markers, no drafts or notes. CI checks this, that every link in a Markdown file points to a file and heading that exist, and that every guide is linked from another. If you rename a heading, fix the links to it; if a guide is obsolete, delete it rather than leaving it unlinked.
- Never edit the generated files (`include/cdal/ids.hpp`, `include/cdal/ids.h`, `include/cdal/game.hpp`, `bsx/lua/ids.lua`, `bsx/lua/game_layouts.lua`, `docs/reference/game_types.md`, `docs/reference/ids.*`, `docs/reference/mods.*`) by hand; `cdal_tools gen` writes them.
- No game files, memory dumps or other people's mod binaries in the repository.
- Using an AI coding agent? Point it at [AGENTS.md](AGENTS.md). It can't push to `cdal-dev/CDAL` either: tell it to push to your fork and open the pull request with `gh pr create --repo cdal-dev/CDAL`.
