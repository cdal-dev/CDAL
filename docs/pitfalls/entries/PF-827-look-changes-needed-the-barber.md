# PF-827: Look changes from Lua needed the barber, and a head change lost other values

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-23, by a mod author on 1.0.0.4090.
- **Builds:** 1.0.0.4014, 1.0.0.4090
- **IDs:** 800, 803, 1098, 3364, 3370, 3371, 3376, 3378, 4076, 5176
- **What broke:** `game.appearance.set_decoration()` and `rebuild()` always returned an error. In the author's own mod, which built the look itself, 11 slider values went back to their defaults after a head change, and a second change right after the first could crash.
- **Root cause:** Three things. (1) BSX Lua looked for the barber's controller, which a script never has. The same controller can be reached from the character. (2) The game compares the version of a look with the version of each slider's row, and takes the default when the row is newer. A look built with an old version loses every slider added later. (3) The game's functions follow pointers to the character's parts without checking them, and those change while parts load.
- **Fix or workaround:** BSX Lua reads the controller from the character and sends the whole look through the call the game uses itself (4076), with a version at least as high as every row's. It refuses a change while parts load, and `appearance_ready` says when the next one is possible. On 1.0.0.4090 in game, hair, beard and slider changes showed, no slider lost its value after a head change, and two changes in a row did not crash.
- **Check that catches it now:** `bsx_lua_appearance_live` tests the readers, the version rule, the refusal and putting the look back. `verify_look` and `verify_materials` in `bsx/lua/appearance_live.hpp` compare the code behind the offsets with the running game; both passed on the code of the two builds above. How it looks can only be checked in game.
- **Lessons:** A function that was only ever tested with a mock answer can fail for everyone. A slider's own maximum isn't always its real one: 19 sliders pick from a shorter list, and the game took the default for a value past its end. When the game has one call for a whole change, use that one and not the smaller steps inside it. Look for a version field in any record you build for the game.
