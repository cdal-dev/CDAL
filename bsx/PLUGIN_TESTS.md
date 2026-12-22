# Test a C or C++ BSX plugin without the game

`bsx-plugin-run.exe` loads your built plugin and plays the game's part: it sends events, presses keys, changes settings and loads saves. It is in the CDAL SDK, in `bsx\bin`. It needs no game, no admin rights and no code in your plugin.

It is BSX's own loader with the game left out, not an imitation of it. Load order, version rules, settings, hotkeys, services, per-save data and `bsx.log` work the way they do for players, because it is the same code. For Lua scripts, use [`bsx-lua-run`](lua/FIRST_MOD.md) instead.

## Try it

1. Build the sample [Fight Tally](examples/fight_tally) ([first plugin guide](FIRST_PLUGIN.md#2-build-the-sample)).
2. In its folder, run the plugin once:

   ```text
   C:\CDAL-SDK\bsx\bin\bsx-plugin-run.exe build\Release\fight_tally.dll
   ```

   You see the log BSX would write. The tool loads a save, sends frames for 3 seconds and ends with `fight_tally.dll: loaded`.
3. Run its tests:

   ```text
   C:\CDAL-SDK\bsx\bin\bsx-plugin-run.exe build\Release\fight_tally.dll fight_tally.test fight_tally_cosave.test
   ```

   Each case prints `ok` or `FAIL` with the line that failed and the log up to there. The last line counts them.

The exit code is 0 when everything passed, 1 when something failed and 2 for a mistake in the command or a test file, so it can run in a build script.

## Write a test file

A test file is plain text. Here is a whole one:

```text
case a hit is counted
send HIT target_key=7
press Ctrl+Alt+T
expect log "tally: 1 hits"

case it still works when hits are not available
off HIT
start
expect log "combat tally off"
```

- Each `case` starts your plugin afresh in its own process. A crash fails that case only.
- `#` starts a comment. Put text with spaces in quotes. Inside quotes, write `\"` for a quote and `\\` for a backslash.
- A case also fails when your plugin doesn't load, or when BSX logs an error that no `expect log` asked for.

### Before the plugin loads

These go at the start of a case. Before the first `case` they count for every case in the file.

| Command | What it does |
|---|---|
| `set Section/Key=value` | A value in the plugin's INI file. With several plugins it is the first one's, by file name. |
| `off HIT DEATH` | These events are unavailable, as on a game build where BSX hasn't checked them. Test this: your plugin should log it and go on. |
| `on CoSave` | Switches per-save data on, like `[BSX] CoSave=1`. Windows only. |
| `assume_ids` | Loads a plugin that lists CDAL IDs. Every address is still 0, so `cdal_require` fails and the features that need one should switch off. |

### While it runs

| Command | What it does |
|---|---|
| `start` | Loads the plugin and nothing more. The first other command does this too. |
| `frames 60` | Sends that many `FRAME` events. |
| `wait 500` | Sends frames for that many milliseconds. |
| `press F8` | Presses and releases a key, with modifiers as in `Ctrl+Shift+K`. |
| `send HIT target_key=7` | Sends an event. Fields you leave out are 0; `generation` and `sequence` are filled in. |
| `load_game 100` | Loads a save: `SAVE_LOAD`, `SAVE_LOAD_AFTER`, `SAVE_LOADED` and `WORLD_READY`, with frames between them. Without a number it is slot 100. |
| `save_game 100` | Saves the game, so BSX stores the per-save data. Needs `on CoSave`. |
| `change Section/Key=value` | The player changes one of [the settings you describe](README.md#settings-for-c-and-c-plugins). |
| `plugin other.dll` | The next `change`, `expect status`, `expect state` and `expect setting` are about this plugin. |

`bsx-plugin-run --list-events` prints every event and its fields. [BSX events](EVENTS.md) says what each one means in the game.

### Checks

| Command | Passes when |
|---|---|
| `expect log "text"` | a log line has this text, after the line the last `expect log` found |
| `expect no log "text"` | no log line after that one has it |
| `expect status "text"` | the plugin's status text has it |
| `expect setting Section/Key=value` | a described setting has this value now |
| `expect service Name/1` | a service with this name exists (`expect no service` for the opposite) |
| `expect state disabled "reason"` | the plugin is `loaded`, `disabled` or `failed`; the reason is optional |

## Several plugins

Name several DLLs, or a folder such as `BSX\plugins`. This is how to test a plugin that [requires or conflicts with another](../docs/guides/INTEROP.md#versions-optional-mods-and-known-conflicts):

```text
bsx-plugin-run.exe my_plugin.dll my_library.dll versions.test
```

The tool copies the DLLs to a temporary folder. It never writes next to yours. In a run without test files it copies `<your dll name>.ini` too; a test starts without one, so use `set`.

## Options

| Option | What it does |
|---|---|
| `--set Section/Key=value`, `--off EVENT`, `--cosave`, `--assume-ids` | the same as the commands above, for the whole run |
| `--seconds 10` | how long a run without test files lasts |
| `--no-load` | no save load in a run without test files |
| `--verbose` | the whole log of every case |

## What it can't show

- **No game memory.** Every CDAL address is 0, and pointers in events are 0 unless you give a number. Don't give one your plugin follows: it would crash.
- **No hooks.** Code you hook through CDAL doesn't run. Keep the decision in a function of its own and test that ([test_fight_tally.c](examples/fight_tally/test_fight_tally.c) shows a test in C).
- **No game to control.** When your plugin asks [`BSX.Control/1`](README.md#one-owner-at-a-time-bsxcontrol1) to change speed, pause, input or the HUD, the answer is "unavailable" with a reason, as on a game build where BSX can't do it. Your plugin should cope with that.
- **No game files.** [`BSX.ResourceProvider/1`](../docs/guides/BSX_RESOURCE_PROVIDER.md) isn't there, so `get_service` returns `NULL` and the log says so.
- **No overlay, world or Lua services**, unless you load the plugin that provides them. Your plugin should cope without them, and this is a good place to see that it does.
- **Not when the game sends an event.** A test sends what you tell it to. What each event proves is in [BSX events](EVENTS.md).

A passing test doesn't replace a run in the game. It finds the mistakes that don't need one.
