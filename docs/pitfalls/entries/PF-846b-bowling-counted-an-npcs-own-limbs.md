# PF-846b: A tripped NPC was knocked over again by its own arms and legs

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-25, from the log of the in-game test for [PF-846](PF-846-knockdowns-ran-on-the-wrong-thread.md).
- **Builds:** Seen on 1.0.0.4090. The code is the same in BSX 0.9.0, where no knockdown worked, so nobody could see it.
- **IDs:** 6243
- **What broke:** After the script's trip button knocked an NPC over, bowling knocked the same NPC over again about half a second later, twice out of two times. The NPC flew off once more instead of landing.
- **Root cause:** Bowling took every fast body within 1.15 m of an NPC for something that hit it. The arms and legs of a falling NPC are loose, move faster than the 8 m/s of Realistic Physics and are always that close.
- **Fix or workaround:** Bowling looks up whose ragdoll a fast body belongs to. The NPC's own bodies and the player's never count. Those of another living NPC count only when its hips fly that fast too. Debris and corpses count as before. An accepted fall from any cause also starts bowling's pause of 2.5 seconds for that NPC. Where BSX Lua can't look up owners, only debris counts. Players can set Bowling Trip Speed to 0 until they have the update. Tried in game on 1.0.0.4090 on 2026-12-25 with Realistic Physics on: the eight knockdowns that the log records are all trips (three NPCs in 17 seconds), and bowling started none of them. The maintainer liked how the falls look. The log has no line that shows bowling with another NPC's body.
- **Check that catches it now:** `bsx_lua_api9` checks which bodies may knock over whom.
- **Lessons:** A distance check around an actor finds the actor itself first, so ask whose body it is. Compare bodies by address: the game has two kinds of handle for the same body, one with the slot number in it and one that it looks up in a table. Ask `isBodyValid` before `getBody`, which reads outside its list for a handle that isn't valid any more.
