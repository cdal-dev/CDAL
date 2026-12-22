# Which mod makes my game slow?

CDAL can measure how often each mod's hooks run and how long they take. A **hook** is a place where a mod's code runs inside the game. Measuring is off unless you switch it on, and costs nothing while it is off. It needs CDAL 0.11 or later.

## Measure

1. Close the game.
2. Open the game's `bin64\CDAL` folder (in Steam, right-click **Crimson Desert** → **Manage** → **Browse local files**, then open `bin64` and `CDAL`).
3. Make a new text file there, write the word `all` in it and save it as `hook-timing.on`. Windows may add `.txt` to the name: switch on **View** → **Show** → **File name extensions** in File Explorer and remove it.
4. Start the game and play the part that is slow for at least 20 seconds.
5. Open `bin64\CDAL\hook-times.txt`. CDAL writes it again every 10 seconds.
6. **Delete `hook-timing.on` when you are done** and restart the game.

Without the word `all` (an empty file), CDAL counts every call but times only mid hooks, the kind that runs in the middle of a game function. Use that when a mod behaves differently while you measure (see [below](#while-you-measure)).

## Read the result

The file has one table for whole mods and one for single hooks, the most expensive first. The numbers are for the last 10 seconds, except the last column.

| Column | What it says |
|---|---|
| **ms per frame** | the mod's share of each frame. At 60 frames per second a frame has 16.7 ms for everything. `-` when CDAL can't count frames on this game build |
| **ms per second** | the same per second, on all threads together |
| **calls per second** | how often its hooks run |
| **longest ms** | the slowest single call since the game started. A high number here with a low one in the first column is a stutter, not a low frame rate |

A `-` in a time column means that hook was only counted.

What the numbers leave out:

- Work a mod does outside its hooks: its own threads, drawing, changed game files. A mod can be slow and not show up here.
- Game work a mod causes. If a mod makes the game draw twice as much, the game's own code takes the time.
- Mods that don't hook through CDAL.
- Names of BSX plugins and Lua scripts: their time is counted for the BSX hook that runs them.

## While you measure

- Each timed call takes a little longer, so the frame rate can drop when a mod's hooks run very often. The table counts a small part of that for the mod, well under a thousandth of a millisecond per call.
- With `all`, a mod that checks which part of the game called it sees CDAL instead. It may then leave a feature off or behave differently until you delete the file. Don't report such a problem as a bug of the mod.

## For mod authors

`cdal_hook_stats_set` and `cdal_hook_stats_read` give the same numbers to code: [API.md](../agents/API.md#hook-call-counts-and-timing). Never switch measuring on in a released mod, because it applies to every mod in the game.
