# PF-867: A passive spawn crashed the game because a hook forwarded too few arguments

- **Status:** fixed
- **Kind:** hook
- **Reported:** 2027-01-01, by a mod author on BSX 0.9.0, who also named the cause.
- **Builds:** reported on 1.0.0.4090. The same arguments were read on 1.0.0.3999 and 1.0.0.4014.
- **IDs:** 1044, 3673
- **What broke:** `game.world.spawn_actor` in the `passive` mode, which is the default, crashed the game a few seconds later at `0x255BB09`. `mode = "friendly"` worked.
- **Root cause:** The pacify hook on `CommonTargetActorComponent::UpdateTargetKey` (1044) called the original with five arguments. The function reads seven: the crash is its read through the seventh, a pointer at `[RSP+0x38]`, when a target is cleared. The hook stays on for every actor once a passive spawn or a pacify call installs it. The hook behind `loot_pickup` for automatic pickups (3673) had the same mistake: it dropped the fifth argument, the event record, and read `interaction_key` and `target_key` from the third.
- **Fix or workaround:** Both hooks pass on every argument, and `loot_pickup` reads the event record. On BSX 0.9.0, spawn with `mode = "friendly"` or `"enemy"`, and don't use `set_actor_pacified` or `set_pacify_enemies`. A mod author who had the crash then kept a passive spawn for 96 seconds on a test build without one (reported 2027-01-01); `loot_pickup` is not tested in the game yet.
- **Check that catches it now:** `python/tests/test_hook_arguments.py` compares the two hooks, and the one on `Detection::EvaluateTarget` (721), with the number of arguments the game's code reads. The 55 hook and ID pairs that a one-time scan of the Lua adapter could match were compared with the 1.0.0.4090 code; only these two were short.
- **Lessons:** Count the stack slots a function reads above its return address before you declare a hook on it. An ID description that lists stack arguments is a contract for the hook too.
