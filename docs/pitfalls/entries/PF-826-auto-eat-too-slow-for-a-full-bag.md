# PF-826: Auto-Eat was too slow for a full bag

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-23, in the log of a play session on the clean install.
- **Builds:** 1.0.0.4090
- **IDs:** none
- **What broke:** BSX Lua switched off the cookbook script `auto_potion_lifesaver` right after a save loaded: it used 58 ms of processor time in one callback, and the limit is 50 ms. It stayed off for the rest of the session. Unlike [PF-824](PF-824-a-frozen-game-switched-scripts-off.md), the script itself was slow.
- **Root cause:** To find food, the script searched three texts per item for each of 31 words, with a pattern search each time. For 512 items that is about 33,000 searches, 39 ms on a test machine before any other work. A small bag stayed under the limit, so it went unnoticed.
- **Fix or workaround:** The script splits each text into words and looks each word up in a table: 1 ms for the same 512 items, with the same result on 200,000 made-up names. With the old script, a higher `[Lua] TimeBudgetMs` keeps it on.
- **Check that catches it now:** `bsx_lua_action_examples` fills the bag with 512 items and fails when the script needs more than 8 text searches per item.
- **Lessons:** Try a script that reads the whole bag with 512 items, the most `game.inventory.list` is asked for here. Look words up in a table instead of searching a text once per word.
