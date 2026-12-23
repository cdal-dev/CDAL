# What happens when the game updates

**Players update CDAL's data; mod authors on CDAL do nothing.**

Mods ask CDAL for permanent IDs such as `WorldSystem::sInstance`. A single data update can restore features across many mods. Some fixes arrive later.

## For players

1. Install CDAL once ([Install CDAL](QUICKSTART.md#install-cdal)); never per mod.
2. Right after a patch, mods still load: missing features switch off safely while the rest keep working.
3. Close the game and run `bin64\CDAL\Update CDAL.cmd` ([details](QUICKSTART.md#after-a-game-patch)).
4. If the [updater](QUICKSTART.md#when-theres-no-data-for-your-game-version-yet) reports that checks or publication are in progress, verification failed or the status is unknown, try again later. Follow `#updates` on Discord for release news.
5. No mod or CDAL reinstall needed.

For hands-free checks every two hours, run `bin64\CDAL\Keep CDAL updated.cmd` once ([automatic updates](QUICKSTART.md#automatic-updates)).

CDAL ships exact data for the newest three builds and scans older ones at startup (slightly slower, some extra features off). If you stay on an older version, the [Older game versions](https://github.com/cdal-dev/CDAL/releases/tag/old-versions) release has exact data for it. From CDAL 0.11, `Update CDAL.cmd` installs it by itself, and CDAL Companion can add data for any version under **Settings**. Only upgrade CDAL itself when a mod page requires it (`Update CDAL.cmd` prompts before installing, [how](QUICKSTART.md#installing-a-newer-cdal-release)).

The [CDAL & BSX Hub](https://cdal-dev.github.io/status/) shows download status separately from feature compatibility. Check compatibility under **Enrolled Mods**, in Discord’s `#mod-status` or in [mods.md](../reference/mods.md).

## What to expect on Patch Day

Patch Day prioritizes safety over speed, so updates often arrive in stages:

1. **Initial update.** CDAL matches IDs automatically. The Hub marks the data as available once CDAL downloads and verifies both the player ZIP and the Studio catalog.
2. **Quarantined (`none`) IDs take longer:** If a patch rewrites a function, shifts struct layouts, changes calling conventions, or alters protected code, broken IDs stay quarantined (`none`) instead of being guessed, keeping mods stable while disabling only that feature.
3. **Follow-up updates & BSX checks:** Remaining IDs return as maintainers and contributors verify them, and BSX events stay gated until checked on the new build. Re-run `Update CDAL.cmd` (or use `Keep CDAL updated.cmd`) for follow-ups.
4. **Retired IDs:** Rarely, removed or repurposed sites (`changed meaning`) are retired and given a replacement.

Want to help? See [Helping on Patch Day](../../CONTRIBUTING.md#helping-on-patch-day).

## For mod authors

### What you do: nothing

If your mod resolves game addresses through CDAL IDs:

1. Do not rebuild, re-upload, or edit code. IDs stay constant; CDAL's database provides the new addresses.
2. Immediately after a patch, CDAL signature-scans most addresses at startup and cleanly disables only unfound features, logging why.
3. Players install the verified data with `Update CDAL.cmd`. A feature can return once CDAL finds all its required IDs and any BSX checks pass.
4. The status board tracks compatibility for [enrolled](ENROLL.md) mods. If you provided your Discord user ID, the bot mentions you when your mod’s status changes. Enrollment has no effect on how your mod runs.

### When you do have something to do

| Case | What you do |
|---|---|
| Your mod uses a [site pack](PACKS.md) | Re-run the pack tool on the new build and ship updated pack files ([step 6](PACKS.md#6-after-every-game-update)); CDAL scans them in the meantime. |
| The game removed a feature's code | Rare: CDAL retires that ID and names the replacement. Update that feature (CDAL Companion's Check step shows how). |
| Custom data files or unindexed struct offsets | Not covered by CDAL; verify manually as before. |
| Adopting newer CDAL features | Bump "Requires CDAL" on your mod page ([What to ship](MOD_AUTHORS.md#what-to-ship)). |

### Not on CDAL yet?

Follow [Moving your .asi mod onto CDAL](PORTING_GUIDE.md):

- **AI coding agent:** [Using an AI coding agent](MOD_AUTHORS.md#using-an-ai-coding-agent) or [CDAL Companion](STUDIO.md).
- **Maintainer port:** [We can port it for you](MOD_AUTHORS.md#we-can-port-it-for-you).
- **Manual port:** [docs/agents/PORTING.md](../agents/PORTING.md) plus CDAL Companion setup.

Then [enroll it](ENROLL.md).
