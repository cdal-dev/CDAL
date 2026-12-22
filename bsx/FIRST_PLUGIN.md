# Write your first BSX plugin

This guide is for a mod author outside the CDAL project who wants to write a BSX plugin: a DLL that BSX loads and sends game events to. It builds the sample plugin [Fight Tally](examples/fight_tally) from the CDAL SDK, runs it, and then shows how to make it your own. Fight Tally counts hits, deaths and revives, keeps the counts with each save, and logs them on a hotkey. It never changes the game.

A BSX plugin fits a mod that needs to know when something happens in the game (a save loads, an item is equipped, someone is hit) without hooking the game itself. A mod that changes the game's code still hooks through CDAL; it can be a BSX plugin as well, or an ASI mod ([quickstart](../docs/guides/QUICKSTART.md#plugin-authors)). A mod with no compiled code can be a [Lua script](lua/FIRST_MOD.md).

BSX is a Public Alpha plugin host. Fight Tally demonstrates combat events, hotkeys and per-save co-save data; you can test it without the game before running it in game (step 5).

## 1. Get the tools

1. **The CDAL SDK.** Download `CDAL-SDK-<version>.zip` (0.7.0 or later) from the [releases](https://github.com/cdal-dev/CDAL/releases) and unzip it, for example to `C:\CDAL-SDK`. The sample is in `bsx\examples\fight_tally`.
2. **A C compiler for Windows x64.** Visual Studio 2022 or its free Build Tools, with the "Desktop development with C++" workload. Any compiler that makes a Windows x64 DLL with C exports works; the steps below use MSVC.
3. **CMake 3.20 or later.** Visual Studio includes it.
4. **A game to test in**, with CDAL and BSX installed in `bin64` (`cdal.dll`, Ultimate ASI Loader, `BSX.asi` and the `BSX` folder). [Installing BSX](README.md#installing) has the steps. Start the game once and check that `bin64\BSX\bsx.log` exists.

## 2. Build the sample

Open the "x64 Native Tools Command Prompt for VS 2022" and run:

```text
cd C:\CDAL-SDK\bsx\examples\fight_tally
cmake -S . -B build -A x64
cmake --build build --config Release
```

The DLL is `build\Release\fight_tally.dll`. Inside the SDK the build finds the headers and `lib\cdal.lib` by itself. If you copied the folder somewhere else, tell it where the SDK is: `cmake -S . -B build -A x64 -DCDAL_SDK=C:\CDAL-SDK`.

## 3. Install and run it

1. Copy `fight_tally.dll` to `<game>\bin64\BSX\plugins\`. It needs no INI file.
2. Open `<game>\bin64\BSX\bsx.ini` and switch on per-save data: under `[BSX]`, set `CoSave=1`. It is off by default while it's being tested, so your mod page must say when yours needs it. Combat events and WORLD_READY turn on by themselves when a plugin asks for them (`CombatEvents=0` or `WorldReady=0` keeps them off).
3. Start the game from Steam and load a save.
4. Open `bin64\BSX\bsx.log`. You should see:

   ```text
   [Fight Tally] Fight Tally 1.1.0 on BSX 0.8.0, game build <build>: combat tally on, hotkey report on, per-save data on
   ```

5. Fight something, then press **Ctrl+Alt+T**. Ctrl and Alt also start character actions in the game, so press it where that does no harm, or choose another key: in **CDAL Companion → Status → Mod settings** before you start the game, or on the plugin's page in the [overlay](overlay/README.md) while playing. That needs the BSX version after 0.8.0; on an older one the key is always Ctrl+Alt+T. The log gets a line such as `[Fight Tally] tally: 12 hits, 1 deaths, 0 revives since this save was started (kept with the save)`.
6. Save, quit to the menu and load the same save. When `[BSX] CoSave=1` is enabled and supported on the running build, the `save loaded:` line shows the same counts.

If a feature says `off`, the line before it says why. With the default `bsx.ini` you get:

```text
[Fight Tally] combat tally off (BSX result 4): bsx.log says why
[Fight Tally] per-save data off: set [BSX] CoSave=1 in BSX/bsx.ini; counts start again at each save load
```

The plugin keeps running with whatever works. That is the most important habit of a BSX plugin: **every feature switches off on its own, with one log line, and never takes the others down.**

## 4. Read the code

[fight_tally.c](examples/fight_tally/fight_tally.c) is about 270 lines. Read it top to bottom; these are the parts every plugin has.

1. **`bsx_plugin_info`** says who the plugin is and what it needs. `cdal_ids` lists every CDAL ID the plugin can't run without, so BSX only loads it when they resolve on the running game; Fight Tally needs none. `min_api_version` is 3 because hotkeys, combat events and co-save came with API 3; an older BSX refuses the plugin with a clear reason instead of loading it.
2. **`bsx_plugin_query`** returns that struct. **`bsx_plugin_load`** gets the `bsx_interface`, starts each feature and returns 1. Return 0 only when the plugin can do nothing useful at all.
3. **Events**: `bsx->subscribe(bsx->self, BSX_EVENT_HIT, on_hit, NULL)`. Check the result. `BSX_E_UNAVAILABLE` means the event is switched off in `bsx.ini` or not checked for this game build; `bsx.log` has the reason. When a feature needs several events, Fight Tally takes all of them or none, so its counts never mislead.
4. **Payloads** are valid only during the callback: copy the fields you need. Read a field only when the payload's `struct_size` covers it (see `on_death`), so your plugin keeps working when a later BSX adds fields.
5. **Services** are structs of function pointers from `bsx->get_service(name)`. Check for NULL and check `struct_size` before you call one. Fight Tally uses `BSX.Hotkeys/1` for its key and `BSX.CoSave/1` for per-save data. Co-save calls `load` only for a save it saw being loaded, so Fight Tally also watches SAVE_LOADED: when no `load` call follows within 600 frames, it starts its counts again and logs `save loaded without co-save data`, instead of carrying the old counts into another save.
6. **Settings** are described once with `BSX_PLUGIN_SETTINGS`. BSX makes the page, checks and saves the values in `<your dll name>.ini` next to the DLL, and `bsx->config_int` returns the newest one. `on_setting` runs when the player picks another hotkey. [Settings for C and C++ plugins](README.md#settings-for-c-and-c-plugins) has every item type.
7. **Threads**: BSX calls event, hotkey and co-save callbacks on the game's frame thread, one at a time, so Fight Tally needs no lock. Keep callbacks short: the game waits for them.
8. **Saved data from disk is not trusted.** `on_cosave_load` checks the status, the size and a version number before it uses the bytes, and starts from zero otherwise.

The [BSX guide](README.md) describes every event, what it proves and what it doesn't, and [API.md](../docs/agents/API.md#bsx-bsxbsxh-preview-api-version-4) has every function.

## 5. Test it without the game

The SDK has a tool that loads your DLL in the real BSX loader and plays the game's part. In the `fight_tally` folder:

```text
C:\CDAL-SDK\bsx\bin\bsx-plugin-run.exe build\Release\fight_tally.dll fight_tally.test fight_tally_cosave.test
```

[fight_tally.test](examples/fight_tally/fight_tally.test) is plain text: it sends hits, presses the hotkey, changes a setting, switches events off, and checks the log. [fight_tally_cosave.test](examples/fight_tally/fight_tally_cosave.test) saves and loads. The last line should be `9 of 9 cases passed`. Write one for your plugin: most mistakes show up here, in seconds, instead of after a game start. [Test a plugin without the game](PLUGIN_TESTS.md) has every command. The tool is in SDKs after 0.10.0.

You can also test functions of your own directly in C. [test_fight_tally.c](examples/fight_tally/test_fight_tally.c) compiles the plugin's own source with a fake BSX and checks each case: everything on, each feature missing, a refused event, a changed hotkey, a co-save round trip with good and bad data, and a load that co-save did not see. On Windows:

```text
cl /W4 /I C:\CDAL-SDK\include /I C:\CDAL-SDK\bsx\include test_fight_tally.c
test_fight_tally.exe
```

It prints `fight_tally: all checks passed`.

## 6. Make it your own

To edit C or C++ while playing, start with [Reload Starter](examples/reload_starter/README.md). [Combat Report](examples/combat_report/README.md) switches overlay controls and event handlers in the same session. [World HUD Live](examples/world_hud_live/README.md) adds settings and a low-HP warning while playing.

1. Copy the `fight_tally` folder, rename the `.c`, `.ini`, `.test` files and the target in `CMakeLists.txt`, and give the plugin its own `name` in `bsx_plugin_info`. The name must be unique among the player's plugins.
2. Pick the events you need from [Game events](README.md#game-events). Read what each one proves: request events see a call, they don't prove it succeeded.
3. If you read or hook game code, list the CDAL IDs in `cdal_ids`, call `cdal_require` for each feature before it touches the game, and hook through CDAL's hook manager with your plugin's name as owner. The [mod author guide](../docs/guides/MOD_AUTHORS.md) has the rules; [hello_bsx.c](examples/hello_bsx.c) reads a CDAL address.
4. Before each test run, `python -m cdal_tools bsx-doctor "<game>\bin64"` from the SDK's `python` folder checks the BSX install and its settings without changing anything ([checking a plugin](../docs/guides/MOD_AUTHORS.md#checking-a-bsx-plugin-or-lua-script)).

## 7. Share it

1. Ship your DLL, to go in `bin64\BSX\plugins`. Don't ship `cdal.dll`, `BSX.asi` or anything else from the SDK: players install CDAL and BSX once.
2. On your mod page, say which CDAL and BSX it needs (for Fight Tally: CDAL 0.7 and BSX 0.3, plugin API 3) and which `bsx.ini` switches to turn on. Add CDAL as a requirement on Nexus ([your Nexus page](../docs/guides/MOD_AUTHORS.md#on-your-nexus-mods-page)).
3. Include the CDAL licence notice when you copy or adapt CDAL or BSX material such as this sample ([LICENSE](../LICENSE)). You don't have to publish your source.
4. Enroll the mod so its status after each game patch is tracked ([ENROLL.md](../docs/guides/ENROLL.md)).
5. After a game update, players run `Update CDAL.cmd`. A plugin that only uses BSX events needs no change from you; BSX switches an event off on a build where it isn't checked, and your log line says so.
