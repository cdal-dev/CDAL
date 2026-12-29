# PF-857: minigame_record stayed silent after two minigames

- **Status:** workaround
- **Kind:** contract
- **Reported:** 2026-12-28, by a mod author from a session on BSX 0.9.0.
- **Builds:** reported without a game build. The code paths were read on 1.0.0.4014.
- **IDs:** 4048, 4053
- **What broke:** A script waited for `minigame_record` to notice minigames. The author played the betting game and archery and got no event.
- **Root cause:** The event was named after the function it hooks and its fields had no explanation. `MiniGameRecordState::ApplyGreaterRecord` (4048) is called by a record list acknowledgement (4053) and by the loot component, not by those minigames. The looting path needs a value above zero, and its key is a KnowledgeInfo key.
- **Fix or workaround:** The Lua types and [the guide](../../../bsx/lua/GAME_READS.md#fish-size-records) say what the event reports: the size of a fish in centimetres. The same record can arrive for close to a minute, so act once for each key and value. To notice that a minigame starts, use `interaction_result` with the `do_step` stage and `accepted`. No event reports a minigame's result yet.
- **Check that catches it now:** none. The looting path is seen in game: the same author caught one fish and got `minigame_record` with key 2006 (`Knowledge_Bass`), and a missed fish sent none. A later catch sent 42.9157 while the game showed 42.9cm and a new size record. See [the call path](../../research/LOOTING.md#native-client-path-and-identity).
- **Lessons:** Follow every caller of a hooked function before describing its event. A name taken from a class does not say when the game calls it.
