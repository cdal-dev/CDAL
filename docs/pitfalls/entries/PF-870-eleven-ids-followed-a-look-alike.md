# PF-870: Eleven IDs followed a look-alike function to a new build

- **Status:** fixed
- **Kind:** value
- **Reported:** 2027-01-02, by our own check: a script paired all functions of neighbouring game builds and compared the stored values with the pairs.
- **Builds:** 1.0.0.3999 to 1.0.0.4090 for all eleven; 1.0.0.3840 and 1.0.0.3850 as well for 2405, 2543, 2596 and 2949.
- **IDs:** 1122, 1994, 2405, 2543, 2596, 2757, 2949, 5033, 5039, 5067, 5864
- **What broke:** The stored value was another function, or an instruction in another function. Nothing was reported broken, because the old signature still found exactly one place. BSX and the enrolled mods use none of these IDs.
  - **Same entry bytes**, 2: 1122 and 2543 moved to a function that starts with the same instructions ([PF-010](../README.md#pf-010-a-prologue-only-signature-matched-an-unrelated-function)).
  - **Message numbers**, 2: 1994 and 5864 hold a message number in the signature, and the game renumbered its messages between 1.0.0.3850 and 1.0.0.3999 ([PF-007](../README.md#pf-007-a-signature-anchored-on-a-message-number-found-another-sender), [PF-048](../README.md#pf-048-a-blind-run-disagreed-with-29-stored-values)). The old number of 1994 (0xAD3 on 1.0.0.3850) is 0x99E from 1.0.0.3999 on, and its value was the sender of another message. 5864's number went from 0xB5B to 0xBDE, and its value was the sender of the message that has 0xB95 there.
  - **Type tags**, 2: 5033 and 5067 belong to the gimmick event `EffectSwitch`. Its type tag went from 0x38 to 0x37, and the signatures followed 0x38 to `ConstraintControl`.
  - **The same few instructions elsewhere**, 5: 2405, 2596, 2757, 2949 and 5039 are single reads and calls inside a function. The same read or call exists in similar functions, and the one the signature found was not in the function the ID names.
- **Root cause:** Each signature described a place by something that several functions share or that the game is free to change. When the right place stopped matching, one other place matched, and a single match counted as found.
- **Fix or workaround:** All eleven have the right value again, and signatures that describe the code around the place without tags or message numbers. They were run on eleven game images and find no wrong place on any. 1.0.0.3840 and 1.0.0.4084 have no image here: their values come from the neighbouring builds, where the stored IDs around each place moved by the same amount.
- **Check that catches it now:** None in the repository. The [value audit](../../maintainers/MAINTAINING.md#the-value-audit) checks that signatures agree, and these had only one left or several with the same fault. The pairing script needs two game images and was run by hand; run such a comparison again after a build that moves much code.
- **Lessons:** One match is no proof that it is the same place. For a site inside a function, check that the function is still the one the ID names: its callers, its size and the named functions it calls. Give a second signature another kind of anchor than the first, so the two can't fail in the same way.
