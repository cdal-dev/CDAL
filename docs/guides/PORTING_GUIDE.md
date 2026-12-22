# Moving your .asi mod onto CDAL, step by step

This guide takes one Crimson Desert `.asi` mod from "it keeps its own byte patterns and breaks on every patch" to "it is on CDAL, tested, enrolled and survives game updates". You choose how to do the porting itself; the steps before and after it are the same for every way. BSX plugins and BSX Lua scripts have their own guides ([BSX](../../bsx/README.md), [BSX Lua](../../bsx/lua/README.md)).

The screenshots show CDAL Companion in basic mode, porting a small example mod called Lantern Tweaks. Orange numbers in a picture match those in the text.

## What changes for you

Today your mod probably finds the game's code with byte patterns (`48 8B 05 ?? ?? ?? ??`) and hooks it with MinHook, SafetyHook or Detours. When the game patches, a pattern stops matching and you ship a new version.

On CDAL:

1. Every place your mod uses in `CrimsonDesert.exe` has a permanent **ID**, such as `StatusComponent::ApplyStatDelta`. Your mod asks CDAL for the ID and gets the address for whatever game version is running.
2. When the game patches, CDAL's data is updated once, and every mod that uses the ID keeps working. **You don't rebuild or re-upload your mod for a game update.**
3. If CDAL can't find an ID, your mod switches off only the feature that needs it, with a line in its log. Nothing crashes.
4. Your hooks go through CDAL's shared hook manager, so two mods that hook the same function both keep working.

## Choose how to port

| Way | What you do | Pick it if |
|---|---|---|
| **A. CDAL Companion** | Studio scans the mod, sets up CDAL in a copy of it, gives you the code to paste for each hook, checks, builds and installs it. | You want to see every change and don't use an AI agent. The screenshots follow this way. |
| **B. Your AI coding agent** | Claude Code, Codex, Cursor or Copilot does the code changes, following CDAL's rules for agents. You answer its questions and review. | You already use an AI agent. |
| **C. By hand** | You follow the porting procedure and its recipes yourself. | You'd rather not install Studio, or the build is unusual. |
| **D. The CDAL maintainer** | You share the source; the maintainer ports, builds and tests it. | You'd rather not port it yourself. |

You can mix them: for example, scan with Studio, let an agent port, then use Studio's Check and Build.

## Before you start

You need:

1. **The game, with Ultimate ASI Loader and CDAL installed** ([Install CDAL](QUICKSTART.md#install-cdal)).
2. **The CDAL SDK**: `CDAL-SDK-<version>.zip` from the [releases](https://github.com/cdal-dev/CDAL/releases), unzipped into its own folder outside the game, such as `C:\CDAL-SDK`, never into `bin64`. Its `tools` folder has `cdal-studio.exe`, Studio's command line ([STUDIO.md](STUDIO.md#the-command-line)).
3. **Your mod's source**, and Visual Studio 2022 or its Build Tools with "Desktop development with C++". Only have the built `.asi`? See [Only have the .asi?](STUDIO.md#only-have-the-asi).
4. **For way A (and B from Studio): CDAL Companion** (called Studio below), `CDAL-Companion-<version>-setup.exe` from the same releases page ([Install](STUDIO.md#install)).
5. **For way B: your AI agent**, installed and signed in.

Back up your source or commit it first. Studio works in a copy, but an agent or your own edits change your folder.

## Step 1. Scan your mod

The scan reads your source, changes nothing, and looks up every game address your mod uses in CDAL.

**With Studio:** start CDAL Companion and choose your mod's folder under **Port it with my AI agent** ① (way B) or **Port it myself, without AI** ② (way A), or drag the folder onto the window. If a box at the top says something needs fixing on this PC, click **Show me** first.

![CDAL Companion's Home page in basic mode, with the three ways onto CDAL](img/porting/studio-home.png)

**Without Studio:** run `tools\cdal-studio.exe scan <your mod's source> -o cdal-port-scan.md` from the SDK, or `python -B -m cdal_tools port-scan <your mod's source> -o cdal-port-scan.md` from its `python` folder.

![The Port page: 2 of 4 addresses are in CDAL, one is gone from the game, one isn't in CDAL yet](img/porting/studio-port.png)

The result has four parts:

1. **In CDAL:** ① addresses with a CDAL ID. These port straight across.
2. **Not in CDAL yet:** ② the game still has the code, but CDAL has no ID. Step 2 sorts these out.
3. **Gone from the game:** ③ your bytes match code the current game no longer has. That part of your mod already doesn't work, with or without CDAL; Step 3 shows what to use instead.
4. **Hook or patch calls:** ④ every MinHook, SafetyHook, Detours or `VirtualProtect` call that moves onto CDAL's hooks.

In Studio, also type your mod's name as players know it ⑤. It becomes the owner of every hook.

## Step 2. Sort out the addresses CDAL doesn't have

| The address is | Do this |
|---|---|
| Something other mods could use too: a well-known function, a singleton, a struct offset | **Request a CDAL ID** ([REQUEST_IDS.md](REQUEST_IDS.md)). In Studio: **Find and request IDs** under **Not in CDAL yet**. |
| Something only your mod needs: the exact instruction you patch, a long list of sites | **Put it in your mod's site pack** ([PACKS.md](PACKS.md)). |

While you wait for an ID, port everything else. The feature that needs it stays off with a log line; when the ID is added, you add it to that feature ([Getting a new ID](MOD_AUTHORS.md#getting-a-new-id)).

## Step 3. Port the code

Whichever way you choose, the result follows the same rules ([AGENTS.md](../../AGENTS.md#the-rules) has them with reasons):

- `DllMain` only checks that it runs in `CrimsonDesert.exe` and starts a thread. CDAL starts in that thread.
- Each feature calls `require()` once, with every ID it uses. When that fails, only that feature switches off, with a log line.
- No game address, RVA or byte pattern is left in the code.
- Every hook and patch on game code goes through CDAL's hooks, with your mod's name as owner.
- The build defines `CDAL_SHARED`, links `cdal.lib`, and never ships `cdal.dll`.

### Way A: with CDAL Companion

On the Port page, open **Without one** under **Next: port it** and click **Set it up for me**. Studio makes a copy, `<your folder>-cdal`, sets up CDAL's start-up and build in it, and opens **Check**. **Left to port** ① then lists each place in your code with the code to paste ②; save the file and the item ticks itself off ③. [Next: port it](STUDIO.md#next-port-it) has every detail.

![Check after Set it up for me: four places left to port, each with the code to paste](img/porting/studio-check-todo.png)

Name each feature in `cdal_port::require("Feature", …)` with words players know, such as `"Half damage"`: the name shows in your log and on the status board.

### Way B: with your AI agent

From Studio: on the Port page, open **With an AI agent** and click the button for your agent. Without Studio: unzip the SDK into your mod's folder as `third_party/cdal-sdk/` and ask the agent to port the mod following `third_party/cdal-sdk/AGENTS.md`. Check the table of features and IDs it shows before it changes code, and review the result as you would any pull request. [Using an AI coding agent](MOD_AUTHORS.md#using-an-ai-coding-agent) has the exact request.

From Studio, Claude Code and Codex port in their own **CDAL port** window: answer the agent there. Studio only watches ([Next: port it](STUDIO.md#next-port-it)).

### Way C: by hand

Follow [PORTING.md](../agents/PORTING.md), written for agents and people alike: add the SDK to the build, move start-up into a thread, map every address to an ID, one `require()` per feature, and replace each hook, patch and lookup with its recipe. [examples/hello_cdal](../../examples/hello_cdal/hello_cdal.cpp) and [examples/shared_hooks](../../examples/shared_hooks/shared_hooks.cpp) are complete mods to copy from.

### Way D: the CDAL maintainer ports it

In Studio, click **Open the form** under **Ask the CDAL maintainer to port it**, or use the **Port my mod** form on GitHub or ask on Discord. Share the source; you get it back tested, and nothing is published without your OK ([We can port it for you](MOD_AUTHORS.md#we-can-port-it-for-you)). Then continue at [Step 6](#step-6-test-it-in-the-game).

## Step 4. Check the port

**With Studio:** click **Check**. It checks CDAL's rules each time you save, so keep it open beside your editor. Fix every red line; when it says **Ready to publish** ①, the rules from Step 3 are met. **For your mod page and README** ② gives the "Requires CDAL x.y" line for Step 7.

![Check after the port: nothing left to port, all checks pass, the line for your mod page, and the Build button](img/porting/studio-check-done.png)

**Without Studio:** run `tools\cdal-studio.exe check <your port>`. With an agent, ask it to fill in the "Done means" list from [AGENTS.md](../../AGENTS.md#done-means) and to run this check.

## Step 5. Build it and put it in the game

**With Studio:** on **Check**, click **Build** ③, then **Put it in the game** ④. Studio copies the mod into `bin64` and first moves an old file of the same name to `bin64\CDAL\backup\mods`. Take an old version with another file name out yourself.

**Without Studio:** build as usual (Release, x64) and copy the `.asi` into `bin64`, or run `tools\cdal-studio.exe build <your port> --install`.

Never copy `cdal.dll` into your output or your mod's zip: players install CDAL once for all their mods.

## Step 6. Test it in the game

1. Make sure the old, unported version isn't in `bin64`.
2. Open the **Live log** in Studio (from Check), or `bin64\CDAL\hooks.log` after playing, or run `tools\cdal-studio.exe hooks --owner "Your Mod"`.
3. Start the game, load a save and use every feature once.
4. In the log, each of your hooks has a `hook` line with `owner=<your mod's name>` ①, and no `refused` line ② names your mod. A refusal says why: an ID with no address on this game version, or a conflict that names the other mod.

   ![The Live log following hooks.log: hooks with their owners and chains](img/porting/studio-livelog.png)

5. Your mod's own log (`<YourMod>.asi.cdal.log` for a port set up by Studio) starts with `CDAL <game version>`. An "off" line is expected only for a feature waiting on a new ID.
6. If another mod hooks the same function as yours, run both. `hooks.log` shows them in one chain, such as `chain: Other Mod(0) > Your Mod(0)`.
7. If you hit a snag or want feedback, post `CDAL\hooks.log` and your mod's log in #porting-help on Discord.

If the game crashes, attach `bin64\CDAL\crash-<date>-<time>-<number>.txt` to your report ([REPORTING.md](REPORTING.md)).

## Step 7. Publish it

1. **Ship only your mod** (`.asi`, and its settings file if it has one), never `cdal.dll` or the `CDAL\` folder.
2. **Say which CDAL it needs**: put the line from Step 4 in your description and changelog ([What to ship](MOD_AUTHORS.md#what-to-ship) without Studio).
3. **On Nexus Mods**, add CDAL as a requirement of the new file ([On your Nexus Mods page](MOD_AUTHORS.md#on-your-nexus-mods-page)).
4. If a feature waits on a new ID, say which CDAL data it needs.
5. Move your last file without CDAL to **Old versions**.

## Step 8. Enroll it

Enrolling puts your mod on the mod status board, so everyone sees whether it still works after each game patch. In Studio, click **Enroll**, check the names ① ②, and paste the code it copies ③ into the Discord form. Without Studio it is one command. [ENROLL.md](ENROLL.md) has both.

![Enroll: the features read from the source, their status on the current game, and the Enroll form button](img/porting/studio-enroll.png)

## After a game update

You do nothing, unless your mod has its own site pack or uses code the game deleted. Players run `Update CDAL.cmd` once the new data is out. [What happens when the game updates](GAME_UPDATES.md#for-mod-authors) has every case.

## Getting help

- **Porting questions:** #porting-help on Discord, with your scan or Studio's Check list and `CDAL\hooks.log`.
- **ID requests:** #porting-help with the ID request tag, or the **Request an ID** form on GitHub.
- **Have it ported for you:** the **Port my mod** form ([We can port it for you](MOD_AUTHORS.md#we-can-port-it-for-you)).
- **Something broke:** `Collect report.cmd` in `bin64\CDAL` ([REPORTING.md](REPORTING.md)); for Studio, **Settings**, **Make a report for a bug** ([STUDIO.md](STUDIO.md#when-something-goes-wrong)).

Going further: [MOD_AUTHORS.md](MOD_AUTHORS.md) explains the rules and the hook manager, [STUDIO.md](STUDIO.md) every Studio screen, and [docs/agents/API.md](../agents/API.md) every function.
