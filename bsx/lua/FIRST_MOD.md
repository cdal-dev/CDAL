# Write your first Lua mod

This walks you through a small BSX Lua mod from an empty folder to a script that reacts to a hotkey, reads the player, keeps settings and remembers data between game sessions. The finished script is [examples/first_mod](examples/first_mod). Every function used here is described in full in the [BSX Lua reference](README.md).

BSX Lua is in Public Alpha. Start here or try the shipped examples in [examples/](examples).

## 1. Install what the mod runs on

A player of your mod needs three things in the game's `bin64` folder. You need them too, to test:

1. **CDAL**: `cdal.dll`, and an ASI loader that loads `.asi` files.
2. **BSX**: `BSX.asi`, and the `BSX` folder next to it.
3. **BSX Lua**: `BSX/plugins/BSX.Lua.dll`.

[Installing](../README.md#installing) in the BSX guide has the steps. Start the game once and open `bin64/BSX/bsx.log`. You should see BSX start and `BSX.Lua` load. If the log isn't there, BSX didn't load, so check the ASI loader first.

On game builds that do not yet have BSX gate approval in the CDAL database, BSX leaves game events (`FRAME`, `KEY`, and saves) off by default and Lua scripts do not start. For a test session on an unchecked build, set `[BSX] UncheckedBuild=1` in `bin64/BSX/bsx.ini`.

## 2. Make the script folder

From the CDAL SDK or source checkout's `python` folder, run:

```text
python -m cdal_tools lua-new first_mod --template hello --name "First Mod"
```

This creates a `first_mod` folder in the current directory. It will not replace an existing folder. `hello` is a small starting script; the others are `hotkey` (a key from `settings.ini`), `status` (reads the player), `panel` (`lua_api: 4` with `uses`, cancellable handles, `bsx.bus`, and an overlay `bsx.ui.panel`), `native` (FFI and memory access) and `rule` (a [hook rule](HOOK_RULES.md#hook-rules-native-tier) that changes a value in the game's code, the way most popular mods do). `native` and `rule` scripts need a separate player approval for their exact files; choose `hello` for this guide. The steps below write `script.json` and `main.lua` by hand, so replace the generated ones as you go.

Every script is one folder in `bin64/BSX/scripts/`. The folder name is the script's name in the log and in settings, so keep it short, lower case and without spaces:

```text
bin64/BSX/scripts/first_mod/
  script.json     what the script is and what it needs
  main.lua        the code
  settings.ini    optional: values a player can change
  data/           created for you: the script's own files
```

## 3. Say what the script needs: `script.json`

```json
{
  "name": "First Mod",
  "version": "1.0.0",
  "lua_api": 3,
  "native": false,
  "needs_ids": ["WorldSystem::sInstance", "WorldSystem::ActorManager", "ClientActorManager::ControlledActor",
    "Actor::Components", "ActorComponents::Status", "CommonStatusActorComponent::StatContainer"],
  "needs_plugins": [],
  "packs": []
}
```

- `lua_api: 3` asks for the basic script set. Hosts go up to `lua_api: 10`; each level adds functions, and the [guide](README.md) says which level a function needs. Raise it only for a function you use, since players then need a newer BSX Lua (1 to 8 run from CDAL 0.8.0, 9 from 0.8.2, 10 from 0.10.0).
- `needs_ids` lists every game address the script uses, by CDAL name. Each `game.*` helper in the reference says which names it needs, and `lua-check --fix-ids` (step 13) adds them for you. When a game patch moves something CDAL can't find yet, your script shows `off: needs <name>` in the log and doesn't run, instead of failing halfway. You never write an address yourself.
- Leave `native` false. A safe script can only read the game, and can't crash it by writing to the wrong place.

## 4. Write the first line of code

Put this in `main.lua`:

```lua
bsx.log("hello from my first mod")
```

Start the game and look in `bin64/BSX/bsx.log` for `[first_mod] hello from my first mod`. That's your first working mod.

If the script has a mistake, the log says which file and line, and the script switches off. The game keeps running.

> **Prefer no Lua code?** In CDAL Companion's **Lua scripter**, you can also start a zero-code **Tweak Pack** (`tweaks.json` with `"data_only": true`, such as [zero_code_balance_pack](examples/zero_code_balance_pack/tweaks.json)) or build rules visually in the **Visual Flow Builder** (`flow.json` -> clean generated `main.lua`, such as [smart_town_sprint](examples/smart_town_sprint/flow.json)). Larger multi-file and API 6–8 starters include [multi_file_kit](examples/multi_file_kit/main.lua), [world_explorer_api6](examples/world_explorer_api6/main.lua), [api7_showcase](examples/api7_showcase/main.lua), and [combat_overhaul_kit](examples/combat_overhaul_kit/main.lua).

## 5. React to the game: events

Scripts don't run in a loop. They register functions that BSX calls when something happens:

```lua
bsx.on("save_loaded", function(e)
    bsx.log("a save finished loading")
end)
```

The useful events for a first mod are `frame` (every frame; keep it cheap), `save_loaded` (a save finished loading), `equip_applied` and `unequip_applied`. All events run on the game's main thread, one at a time, and each callback has 50 ms. The full list is in [Available Lua functions](README.md#available-lua-functions).

`bsx.after(ms, fn)` runs a function later, for example `bsx.after(5000, function() bsx.log("5 seconds later") end)`.

## 6. Read the player

`game.player()` returns the character the player controls. Like every `game` helper, it returns `nil` and a reason when it can't answer, for example `no world yet` on the title screen. Always handle that:

```lua
local function describe_player()
    local actor, why = game.player()
    if not actor then return "no player yet (" .. why .. ")" end
    local stats = game.stats(actor)
    return string.format("player actor 0x%X, stat container %s", actor,
        stats and string.format("0x%X", stats) or "not found")
end

bsx.on("save_loaded", function() bsx.log(describe_player()) end)
```

The numbers are addresses inside the game. A safe script can pass them to other read helpers and to `mem.read_*`, but it can't write through them. More read helpers (inventory counts, item and stat names, game time, weather) are in [Lua API 3 read snapshots](GAME_READS.md#lua-api-3-read-snapshots).

## 7. Add a hotkey

```lua
local ok, why = pcall(bsx.hotkey, "ctrl+f6", function()
    bsx.log("Ctrl+F6: " .. describe_player())
end)
if not ok then bsx.log("no hotkey: " .. tostring(why)) end
```

Chords are written like `ctrl+f6`, `alt+k` or `f7`, and the modifiers must match exactly. The `pcall` keeps the script running if keys are switched off (`[BSX] Keys=0`). Pick keys the game doesn't use, and check the log for a conflict with another script. See [Key events and hotkeys](README.md#key-events-and-hotkeys).

## 8. Let players change settings: `settings.ini`

```ini
[FirstMod]
Hotkey=ctrl+f6
Greet=true
```

```lua
local chord = config.string("FirstMod", "Hotkey", "ctrl+f6")
local greet = config.bool("FirstMod", "Greet", true)
```

The last argument is the default, used when the file or the key is missing, or the value isn't valid.

## 9. Remember things: the `data/` folder

Each script can read and write small files in its own `data/` folder and nowhere else:

```lua
local ok, text = pcall(bsx.fs.read, "loads.txt") -- reading a missing file raises an error
local loads = ok and tonumber(text) or 0
bsx.on("save_loaded", function()
    loads = loads + 1
    bsx.fs.write("loads.txt", tostring(loads))
end)
```

This data belongs to the script, not to a save: it's the same whichever save you load. For data that follows each save slot, use `bsx.save.set` and `bsx.save.get` ([Per-save data](README.md#per-save-data-api-3)). They need `[BSX] CoSave=1` in `BSX/bsx.ini`, which is off by default while it's still being tested.

## 10. Change code without restarting

Hot reload is on by default: save `main.lua` and the script restarts at the next frame, with a fresh state. Use `on_unload()` to save anything you'd lose:

```lua
function on_unload() bsx.fs.write("loads.txt", tostring(loads)) end
```

A script with an error stays off until you save the file again. See [Host options, status and hot reload](README.md#host-options-status-and-hot-reload).

## 11. The whole script

[examples/first_mod/main.lua](examples/first_mod/main.lua) puts steps 6 to 9 together. The test suite runs it unchanged against a fake game, so it keeps working as BSX Lua changes. To try it, copy the folder to `bin64/BSX/scripts/first_mod`, load a save and press Ctrl+F6. The log should show:

```text
[first_mod] ready: press ctrl+f6 in game
[first_mod] save loaded (1 so far): player actor 0x..., stat container 0x...
[first_mod] ctrl+f6 pressed: player actor 0x..., stat container 0x...
```

## 12. Changing the game

Reading is safe for everyone. Changing the game needs the player's permission, given once per script version:

1. In `script.json`, set `"changes": true` (with `"lua_api": 3` or higher).
2. The player double-clicks `bin64/BSX/Approve BSX scripts.cmd`. It shows each script that needs approval (name, author, files, SHA-256), asks, and writes the lines into `bin64/BSX/plugins/BSX.Lua.dll.ini`. The next game start uses them.

Until then, the script runs read-only. Any edit to the script's files needs a new approval. Approved scripts can queue equip, unequip, and item-use requests (`game.request.equip`, `unequip`, `use_item`), enable weather policies, spawn native VFX (`game.vfx.spawn`, `lua_api: 7+`), and use `game.tweaks`, `game.hooks`, `game.stats.add`, `game.inventory`, `game.world`, `game.gameplay`, and `game.combat` (`ServerCommands=1` / `lua_api: 4+`). Follow [Changing the game](README.md#changing-the-game) and examples such as [equip_toggle](examples/equip_toggle) or [combat_overhaul_kit](examples/combat_overhaul_kit).

## 13. When something doesn't work

Before copying the folder into the game, check it from the SDK or source checkout's `python` folder:

```text
python -m cdal_tools lua-check first_mod
```

The check explains problems and how to fix them. It reads the manifest, looks for declared CDAL names, helper requirements, example hotkey conflicts, callback pitfalls (`bsx.i18n.load` inside `language_changed` or heavy OS/filesystem calls inside `bsx.on("frame", ...)`), and `string.dump`, which scripts do not have, and checks the Lua text without running it. Warnings alone do not make the command fail. Add `--fix-ids` to write every ID the script's `game.*` and `cdal.*` calls need into `needs_ids` for you. For a machine-readable result, add `--json`; the exit code is 0 if there are no errors and 1 if there are errors. Use `--db <folder>` if the CDAL source database is somewhere else.

To see the script start, get its events and log without the game, run it offline with the real BSX Lua host from the SDK's `bsx/bin` folder:

```text
bsx-lua-run first_mod --mock-world --seconds 3
```

It prints every log line, then each script's state, and works on a copy, so your folder and its `data/` stay as they are. `--mock-world` stands in for the game with a simulated player and world. Without it every CDAL ID is unavailable, and a script with `needs_ids` ends `off: needs <name> (offline run: no game)`. Use the run to catch errors in start-up, frame, timer and save code. Details are in [Run a script offline](README.md#run-a-script-offline).

If `luac` is on PATH, the command uses `luac -p`. Its Lua version may differ from the host's LuaJIT. Otherwise it checks tokens, matching brackets and unfinished blocks; that is not a complete Lua parser. Computed names and aliases may need a manual check. Passing the offline check does not confirm player approval or that the script works in the game.

| In `bsx.log` | What to do |
|---|---|
| Nothing from your script | Check the folder is directly in `BSX/scripts/` and has both `script.json` and `main.lua`. |
| `off: needs X` | CDAL can't find X on this game build. Wait for a CDAL update, or remove what uses X. |
| `X not listed in script.json needs_ids` | Add X to `needs_ids`, or run `lua-check --fix-ids`. |
| An error with a file and line | Fix that line and save; hot reload restarts the script. |
| A Lua file exceeds 262144 bytes | [Split helpers into modules](README.md#lua-source-files-and-modules) and recheck each file. Older hosts allow only 64 KiB each. |
| `pattern too slow for this subject` | Shorten the text or use fewer `*`, `+`, `-` and `?` in the pattern, or use `string.find(text, part, 1, true)` ([limits](README.md#sandbox-policy-and-resource-limits)). |
| `callback time limit exceeded` | A callback used more than its 50 ms of processor time. Gate `frame` work on `world_ready`, use `os.clock()` instead of per-frame `bsx.system.info()`, and see [Avoiding callback timeouts and catalog limits](README.md#avoiding-callback-timeouts-and-catalog-limits). |
| `callbacks waited too long, 3 times in 10 seconds` | The script's callbacks were stuck for more than 500 ms three times in 10 seconds. One such wait only gives a warning: the game or the PC was held up. If other scripts have the same warnings, look at the PC first (memory, other programs). |
| `callback time limit exceeded in host calls` | One callback spent more than 3 seconds in `bsx` and `game` calls, usually in a loop. Call them once and keep the result. |
| `i18n catalog limit exceeded` | Move `bsx.i18n.load()` out of `language_changed` callbacks to module top level ([Avoiding callback timeouts and catalog limits](README.md#avoiding-callback-timeouts-and-catalog-limits)). |
| `read-only: changes not allowed` | The player hasn't approved the script yet (step 12). |
| `read-only: cannot be approved: rename or remove '...'` | A file name in the script's folder has a character other than letters, digits, space, `_`, `-` and `.`. Rename or remove that file. |
| Hotkey does nothing | Look for a conflict line, check `[BSX] Keys=1`, and try another chord. |

## 14. Share it

- Ship the script folder without `data/`.
- To translate your mod into any of Crimson Desert's 15 languages (including the sidebar name via `"_mod_name"`), put `locales/<CODE>.json` files in your folder and use `bsx.i18n.load()` on `lua_api: 4+`; see [Multi-language mods (`bsx.i18n`)](README.md#multi-language-mods-bsxi18n).
- Tell players which CDAL, BSX and BSX Lua versions it needs, and to install those first.
- If it changes the game, tell players to expect the approval step and why the script needs it.
- Enroll it, so its status after each game patch shows on the mod status board: `python -m cdal_tools enroll --source <your script folder>` ([ENROLLMENT.md](../../docs/reference/ENROLLMENT.md#enroll-a-bsx-lua-script)).
