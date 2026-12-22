# {{NAME}}

A BSX Lua script for Crimson Desert.

**Requires CDAL 0.6 or later, BSX and BSX Lua.** Players install them once from the CDAL releases page.

## Install

Copy this folder to the game's `bin64\BSX\scripts\{{KEY}}`. Start the game; `bin64\BSX\bsx.log` shows the
script's lines, prefixed `[{{KEY}}]`, or why it didn't start.

Add every CDAL ID the script reads to `needs_ids` in `script.json` (names as in the SDK's `docs/reference/ids.md`, or
copy them from CDAL Companion's ID browser).
