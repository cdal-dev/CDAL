# Live Look

Changes your character's head, hair and beard from a panel, without the barber, and can color one material. It uses Lua API 10's `game.appearance.state()`, `apply()`, `part_materials()`, `set_material_color()` and the `appearance_ready` event ([how they work](../../GAME_READS.md#the-live-look-gameappearance-and-appearance_ready)).

1. Copy the folder to `bin64\BSX\scripts\live_look`, set `ServerCommands=1` under `[Lua]` in `BSX.Lua.dll.ini`, and approve the script.
2. Open the **Live Look** panel and press **Next hair** or another button. The choice is saved in `data/look.json` and put on again after a load.
3. For a color, press **List colors**, pick a line from the log, and write its part, material number and name into `settings.ini`.

**Back to my own look** or switching the script off puts back what your character wore before.

See [BSX Lua Examples](../../EXAMPLES.md#example-scripts).
