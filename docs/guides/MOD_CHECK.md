# Check your mod on GitHub

If your mod's source is on GitHub, a small workflow file checks it against CDAL on every push. It tells you what would stop working after a game update, before your players find out.

You turn it on by adding the file to your own repository, and off by deleting it. Nothing is sent to CDAL, and no one else's mod is scanned. The check only reads your source: it doesn't build or run it.

## Turn it on

1. In your repository, make the file `.github/workflows/cdal-check.yml` with this text:

   ```yaml
   name: CDAL check
   on: [push, pull_request, workflow_dispatch]
   permissions:
     contents: read
   jobs:
     cdal:
       runs-on: ubuntu-latest
       timeout-minutes: 20
       steps:
         - uses: actions/checkout@v5
         - uses: cdal-dev/CDAL/.github/actions/mod-check@main
           with:
             source: .
   ```

2. Push it. Open the repository's **Actions** tab and click the newest **CDAL check** run.
3. Read the run's summary. Each line says what was found, where, and what to do. Errors and warnings also show next to the line of code in a pull request.

The first run takes a few minutes, because it builds CDAL's checking tool. Later runs reuse it until CDAL changes. GitHub runs it for free in a public repository; in a private one it uses your account's Actions minutes.

## What it checks

| Check | Error | Warning |
|---|---|---|
| **Port**: the port scan and `cdal-studio check` ([the "Done means" list](../../AGENTS.md#done-means)) | A line of the list fails, such as a leftover pattern or a hook outside CDAL | The tool can't be sure, or an ID has no value on the newest build |
| **Game build**: code that compares with one exact build, such as `cdal::build() == "1.0.0.1234"` | Every such comparison. That feature goes off, or uses old values, on every other build | |
| **[Site pack](PACKS.md)** | `pack.json` is invalid, or the pack isn't signed | Addresses that weren't found on the newest build, or a pack you haven't run on it yet |
| **[Enrollment](ENROLL.md)** | The key you gave doesn't exist | The enrolled IDs differ from the ones your source uses, or a feature is off on the newest build |

An error is wrong in your source on any game build, and makes the check fail. A warning depends on the game build or needs your judgement, so a game update alone never turns the check red.

"The newest build" is the newest one CDAL has data for ([list](../reference/builds.md)). The check doesn't have the game, so it can't look for your addresses in it. For a site pack it reads the results that `pack.ps1` left in the pack's `db` folder: commit that folder.

## Settings

Put these under `with:`.

| Setting | Default | What it does |
|---|---|---|
| `source` | `.` | The folder with your mod's source. For a BSX Lua script, the folder with `script.json`. |
| `pack` | empty | The folder with your `pack.json`. Empty finds every pack below `source`. |
| `enrolled` | empty | Your mod's key: its file name in [db/mods](../../db/mods) without `.json`. |
| `fail-on` | `error` | `error`, `warning` (warnings fail too) or `never` (only show the results). |

- **Half-ported mod?** Use `fail-on: never` until the port is done.
- **Several mods in one repository?** Repeat the `mod-check` step with another `source` for each.
- **Want to hear after a game update too?** Add a weekly run: replace the `on:` line with `on: { push: , pull_request: , workflow_dispatch: , schedule: [{ cron: "0 6 * * 1" }] }`.

`@main` uses CDAL's newest ID data, which is what you want after a game update. These settings keep their names and meaning, so your file keeps working.

## The same check on your PC

You need the CDAL SDK and Python 3.10 or later. In the SDK's `python` folder, run:

```
python -B -m cdal_tools mod-check C:\src\MyMod --studio ..\tools\cdal-studio.exe
```

Add `--enrolled <key>`, `--pack <folder>` or `--fail-on never` as above, and `--json` for a result other programs can read. Without `--studio` it skips the "Done means" list.

## When something goes wrong

- **"No source to check"**: `source` is the wrong folder, or the `actions/checkout` step is missing.
- **A finding is wrong**: [report it](REPORTING.md) with the line it names. Until it is fixed, `fail-on: never` keeps the check green.
