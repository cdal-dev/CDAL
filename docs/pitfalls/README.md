# Pitfalls register

Every problem a report, a mod author, a game patch or our own checks turned up, with what broke, why, what fixed it, and what is still open. It is the first thing to read when something new comes in, and the place where what we learned is written down, so the same mistake isn't made twice.

It is for everyone who handles a report or a patch: the maintainer, AI agents working on CDAL, and mod authors who want to know what has gone wrong before. Each entry has a fixed shape, so the register can later be split into one page per entry for a wiki.

## When to use it

1. **A report or a finding comes in** (a bug report, an author's message, an issue, a finding from patch day, the audit, the ID check or the mod lab). Search this page for the IDs, the game build and the symptom first. If an entry matches, follow its fix or workaround, and add what is new to that entry.
2. **Nothing matches:** add a new entry at the end (the next `PF-` number) and a row in the index, with the status `investigating`. Do it in the same pull request as the fix, or in its own pull request when there is no fix yet.
3. **A game patch lands:** patch day's pull request lists this step ([MAINTAINING.md](../maintainers/MAINTAINING.md#logging-the-patch-in-the-pitfalls-register)). Read every entry that isn't `fixed` and check it against the new build. Then add an entry for anything the patch broke that was not caught by a check, and for every new kind of change the patch made (a layout, a calling convention, a renumbering), even when the fix was easy.
4. **When an entry changes state** (fixed, a workaround found, found to be not fixable yet), update its status, the index row and the **Fix or workaround** line in the same pull request.
5. **Lessons** that change how mods or CDAL must work also go into the guide for them (for example [MOD_AUTHORS.md](../guides/MOD_AUTHORS.md) or [PORTING.md](../agents/PORTING.md)). The entry links that guide.

`python/tests/test_pitfalls.py` checks the shape: every entry has every field, a known status and a matching index row, and every ID it names exists.

## Statuses

| Status | Means |
|---|---|
| `fixed` | Fixed in CDAL, and a check or a rule keeps it from coming back. |
| `workaround` | Players and authors have a way around it; the cause (often in the game or another mod) stays. |
| `investigating` | We know about it and are working out the cause or the fix. |
| `open` | Known and not being worked on yet. |
| `not fixable yet` | Can't be fixed with what CDAL has now; the entry says what would be needed. |

## Index

| Entry | Title | Kind | Status |
|---|---|---|---|
| [PF-001](#pf-001-an-address-was-right-and-the-layout-behind-it-had-moved) | An address was right, and the layout behind it had moved | layout | fixed |
| [PF-002](#pf-002-the-audit-flagged-a-wrong-value-and-it-shipped-anyway) | The audit flagged a wrong value, and it shipped anyway | process | fixed |
| [PF-003](#pf-003-table-manager-descriptions-still-give-the-pre-205-layout) | Table manager descriptions still give the pre-2.05 layout | layout | fixed |
| [PF-004](#pf-004-a-signature-followed-a-jump-the-new-build-no-longer-has) | A signature followed a jump the new build no longer has | value | fixed |
| [PF-005](#pf-005-movement-controller-fields-moved-by-0x10-on-205) | Movement controller fields moved by 0x10 on 2.05 | layout | fixed |
| [PF-006](#pf-006-table-lookups-changed-their-calling-convention) | Table lookups changed their calling convention | contract | workaround |
| [PF-007](#pf-007-a-signature-anchored-on-a-message-number-found-another-sender) | A signature anchored on a message number found another sender | value | fixed |
| [PF-008](#pf-008-a-global-resolved-into-code-and-nothing-was-reported-broken) | A global resolved into code, and nothing was reported broken | value | fixed |
| [PF-009](#pf-009-two-ids-resolved-to-the-same-address) | Two IDs resolved to the same address | value | fixed |
| [PF-010](#pf-010-a-prologue-only-signature-matched-an-unrelated-function) | A prologue-only signature matched an unrelated function | value | fixed |
| [PF-011](#pf-011-ids-that-named-the-wrong-thing) | IDs that named the wrong thing | contract | fixed |
| [PF-012](#pf-012-vtable-slots-shifted-by-one) | Vtable slots shifted by one | layout | fixed |
| [PF-013](#pf-013-bsx-held-its-checked-contracts-after-an-item-row-grew) | BSX held its checked contracts after an item row grew | layout | fixed |
| [PF-014](#pf-014-bsx-stays-off-on-205) | BSX stays off on 2.05 | contract | investigating |
| [PF-015](#pf-015-the-game-hung-at-start-after-a-windows-update) | The game hung at start after a Windows update | hook | fixed |
| [PF-016](#pf-016-two-mods-hook-the-frame-timer-without-cdal) | Two mods hook the frame timer without CDAL | other mod | workaround |
| [PF-017](#pf-017-a-hang-blamed-on-fastload-came-from-another-mod) | A hang blamed on FastLoad came from another mod | other mod | not fixable yet |
| [PF-018](#pf-018-cdal-hooks-on-a-function-another-mod-already-detours) | CDAL hooks on a function another mod already detours | hook | workaround |
| [PF-019](#pf-019-the-sdks-studio-command-line-closed-at-once-when-double-clicked) | The SDK's Studio command line closed at once when double-clicked | tool | fixed |
| [PF-020](#pf-020-patch-day-didnt-run-or-ran-twice) | Patch day didn't run, or ran twice | process | fixed |
| [PF-021](#pf-021-turning-cdal-off-in-dmm-deletes-it) | Turning CDAL off in DMM deletes it | other mod | workaround |
| [PF-022](#pf-022-the-report-tool-counted-the-updaters-backup-as-mods) | The report tool counted the updater's backup as mods | tool | fixed |
| [PF-023](#pf-023-a-crashed-run-was-gone-after-two-restarts) | A crashed run was gone after two restarts | tool | fixed |
| [PF-024](#pf-024-the-games-own-exit-skips-dll-shutdown-so-a-normal-quit-counts-as-failed) | The game's own Exit skips DLL shutdown, so a normal quit counts as failed | tool | fixed |
| [PF-025](#pf-025-a-second-game-start-filed-the-running-session-as-ended) | A second game start filed the running session as ended | tool | fixed |
| [PF-026](#pf-026-hang-notes-on-every-start-of-a-slow-pc) | Hang notes on every start of a slow PC | tool | fixed |
| [PF-027](#pf-027-outside-hook-notes-name-win32udll) | Outside-hook notes name win32u.dll | hook | fixed |
| [PF-028](#pf-028-a-mod-crashes-the-games-crash-reporter-because-it-runs-there-too) | A mod crashes the game's crash reporter because it runs there too | other mod | open |
| [PF-029](#pf-029-a-mod-makes-its-own-folder-in-bin64-and-the-lab-left-it-behind) | A mod makes its own folder in bin64, and the lab left it behind | tool | open |
| [PF-030](#pf-030-four-205-values-were-a-neighbouring-function-and-one-repair-left-a-mods-site) | Four 2.05 values were a neighbouring function, and one repair left a mod's site | value | fixed |
| [PF-031](#pf-031-game-build-1003732-broke-29-signatures-one-landed-on-a-shared-stub-and-one-function-changed-meaning) | Game build 1.0.0.3732 broke 29 signatures, one landed on a shared stub, and one function changed meaning | value | fixed |
| [PF-032](#pf-032-three-authors-asked-to-be-left-out-of-cdal) | Three authors asked to be left out of CDAL | process | fixed |
| [PF-033](#pf-033-a-mod-hidden-on-nexus-stayed-on-the-status-page) | A mod hidden on Nexus stayed on the status page | tool | fixed |
| [PF-034](#pf-034-a-port-called-done-left-the-program-the-mod-carries-unported) | A port called done left the program the mod carries unported | tool | fixed |
| [PF-035](#pf-035-two-item-fields-were-a-neighbouring-field-for-several-builds) | Two item fields were a neighbouring field for several builds | value | fixed |
| [PF-036](#pf-036-a-bsx-hold-did-not-carry-over-to-the-next-game-build) | A BSX hold did not carry over to the next game build | process | fixed |
| [PF-037](#pf-037-a-sublevel-lookup-took-its-ordinal-by-pointer-again-on-205) | A sublevel lookup took its ordinal by pointer again on 2.05 | contract | fixed |
| [PF-038](#pf-038-the-lua-byte-check-failed-scripts-that-had-a-working-alternative) | The Lua byte check failed scripts that had a working alternative | tool | fixed |
| [PF-039](#pf-039-equip-writes-to-the-stack-slot-after-its-fifth-argument) | Equip writes to the stack slot after its fifth argument | contract | fixed |
| [PF-040](#pf-040-code-ids-that-point-inside-an-instruction) | Code IDs that point inside an instruction | value | workaround |
| [PF-041](#pf-041-descriptions-that-name-another-instruction-than-the-address) | Descriptions that name another instruction than the address | contract | fixed |
| [PF-042](#pf-042-credits-written-in-a-form-the-credit-parser-cant-read) | Credits written in a form the credit parser can't read | tool | fixed |
| [PF-043](#pf-043-a-hook-site-moved-inside-a-block-whose-instructions-were-reordered) | A hook site moved inside a block whose instructions were reordered | value | fixed |
| [PF-044](#pf-044-function-ids-that-are-one-function-under-two-names) | Function IDs that are one function under two names | value | fixed |
| [PF-045](#pf-045-blind-runs-that-land-next-to-the-stored-address) | Blind runs that land next to the stored address | process | fixed |
| [PF-046](#pf-046-hook-records-that-are-no-place-in-the-game) | Hook records that are no place in the game | other mod | fixed |
| [PF-047](#pf-047-credit-history-that-the-records-dont-say-in-a-readable-form) | Credit history that the records don't say in a readable form | process | fixed |
| [PF-048](#pf-048-a-blind-run-disagreed-with-29-stored-values) | A blind run disagreed with 29 stored values | value | fixed |
| [PF-049](#pf-049-status-page-texts-that-didnt-follow-the-data) | Status page texts that didn't follow the data | tool | fixed |
| [PF-050](#pf-050-an-id-run-used-plain-ghidra-instead-of-the-rea-mcp) | An ID run used plain Ghidra instead of the REA MCP | process | fixed |
| [PF-051](#pf-051-a-function-named-as-a-settext-callee-reads-text) | A function named as a SetText callee reads text | contract | fixed |
| [PF-052](#pf-052-lab-runs-on-the-newest-build-that-the-works-on-column-ignored) | Lab runs on the newest build that the Works on column ignored | tool | fixed |
| [PF-053](#pf-053-no-game-addresses-for-mods-that-use-the-games-code) | "No game addresses" for mods that use the game's code | tool | fixed |
| [PF-054](#pf-054-other-game-versions-patterns-made-working-mods-look-broken) | Other game versions' patterns made working mods look broken | tool | fixed |
| [PF-055](#pf-055-what-the-mods-own-logs-said-was-thrown-away) | What the mods' own logs said was thrown away | tool | fixed |
| [PF-056](#pf-056-an-old-builds-addresses-were-matched-against-the-new-builds-ids) | An old build's addresses were matched against the new build's IDs | tool | fixed |
| [PF-057](#pf-057-two-rescans-in-one-clock-tick-counted-as-one) | Two rescans in one clock tick counted as one | tool | fixed |
| [PF-058](#pf-058-addresses-from-older-lab-runs-counted-as-the-new-builds) | Addresses from older lab runs counted as the new build's | tool | fixed |
| [PF-059](#pf-059-finished-work-waited-for-hours-with-nothing-to-wake-it) | Finished work waited for hours with nothing to wake it | process | workaround |
| [PF-060](#pf-060-a-mod-was-credited-with-another-mods-places) | A mod was credited with another mod's places | tool | fixed |
| [PF-061](#pf-061-a-pattern-that-matches-several-times-read-as-missing) | A pattern that matches several times read as missing | tool | fixed |
| [PF-062](#pf-062-a-pattern-scan-that-found-nothing-outranked-a-reading-of-the-mods-code) | A pattern scan that found nothing outranked a reading of the mod's code | tool | fixed |
| [PF-063](#pf-063-a-mod-file-gone-from-the-pc-wiped-its-scan) | A mod file gone from the PC wiped its scan | tool | fixed |
| [PF-064](#pf-064-a-busy-pc-turned-a-test-script-off) | A busy PC turned a test script off | process | fixed |
| [PF-065](#pf-065-studio-said-sign-in-to-github-for-every-sign-in-problem) | Studio said "sign in to GitHub" for every sign-in problem | tool | fixed |
| [PF-066](#pf-066-the-port-scan-missed-new-patterns-and-counted-code-the-cdal-build-leaves-out) | The port scan missed new patterns and counted code the CDAL build leaves out | tool | fixed |
| [PF-067](#pf-067-two-readings-agreed-on-an-address-the-mod-doesnt-use) | Two readings agreed on an address the mod doesn't use | tool | fixed |
| [PF-068](#pf-068-co-save-load-slot-wiped-when-roottitletick-ran-after-savegameloadslot) | Co-save load slot wiped when RootTitle::Tick ran after SaveGame::LoadSlot | contract | fixed |
| [PF-069](#pf-069-after-call-thunks-clobbered-ltcg-caller-reused-volatile-registers) | After-call thunks clobbered LTCG caller-reused volatile registers | hook | fixed |
| [PF-070](#pf-070-co-save-opened-the-native-save-pair-after-partition-1-on-a-brand-new-empty-slot) | Co-save opened the native save pair after Partition 1 on a brand-new empty slot | contract | fixed |
| [PF-071](#pf-071-manual-inventory-equip-and-unequip-did-not-emit-equip-events-on-1003732) | Manual inventory equip and unequip did not emit equip events on 1.0.0.3732 | hook | investigating |
| [PF-072](#pf-072-game-build-1003840-broke-869-signatures-and-grew-vtables-under-slot-signatures) | Game build 1.0.0.3840 broke 869 signatures and grew vtables under slot signatures | layout | fixed |
| [PF-073](#pf-073-patch-day-took-hours-showed-nothing-and-lost-a-stopped-runs-files) | Patch day took hours, showed nothing, and lost a stopped run's files | tool | fixed |
| [PF-074](#pf-074-game-build-1003840-changed-the-definition-table-and-row-layout) | Game build 1.0.0.3840 changed the definition table and row layout | layout | fixed |
| [PF-075](#pf-075-offset-signatures-that-read-without-checking-the-instruction) | Offset signatures that read without checking the instruction | value | fixed |
| [PF-076](#pf-076-a-call-through-a-tail-jump-helper-was-marked-changed-meaning) | A call through a tail-jump helper was marked changed meaning | process | fixed |
| [PF-077](#pf-077-an-id-labelled-changed-meaning-while-its-signature-still-worked) | An ID labelled changed meaning while its signature still worked | process | fixed |
| [PF-078](#pf-078-sceneobject-and-stringinfomanager-offsets-shifted-on-1003840) | SceneObject and StringInfoManager offsets shifted on 1.0.0.3840 | layout | fixed |
| [PF-079](#pf-079-cdal-gen-rewrote-unchanged-generated-files-with-lf-on-crlf-windows-checkouts) | cdal gen rewrote unchanged generated files with LF on CRLF Windows checkouts | tool | fixed |
| [PF-080](#pf-080-bufferedlog-dual-handle-writes-dropped-lines-after-seh-flushes-and-bsx-lab-missed-dated-lines) | BufferedLog dual-handle writes dropped lines after SEH flushes and bsx-lab missed dated lines | tool | fixed |
| [PF-081](#pf-081-bsx-overlay-clipped-right-side-labels-on-dropdowns-and-full-width-controls) | BSX Overlay clipped right-side labels on dropdowns and full-width controls | tool | fixed |
| [PF-082](#pf-082-sceneobject-untiled-local-transforms-and-child-scene-nodes-broke-attached-vfx-gizmos) | SceneObject untiled local transforms and child scene nodes broke attached VFX gizmos | layout | fixed |
| [PF-083](#pf-083-player-toolkit-truncated-the-item-catalog-at-1500-items-and-used-a-25-ms-capped-search) | Player Toolkit truncated the item catalog at 1500 items and used a 25 ms-capped search | tool | fixed |
| [PF-084](#pf-084-game-build-1003850-dropped-held-quarantines-and-hid-a-constant-store) | Game build 1.0.0.3850 dropped held quarantines and hid a constant store | tool | fixed |
| [PF-085](#pf-085-weapon-vfx-presets-used-y-ignored-equipped-mesh-parts-and-shared-drawnsheathed-sockets) | Weapon VFX presets used +Y, ignored equipped mesh parts, and shared Drawn/Sheathed sockets | tool | fixed |
| [PF-086](#pf-086-pausing-or-disabling-mods-leaked-gameplay-overrides-and-weapon-anim-speed) | Pausing or disabling mods leaked gameplay overrides and weapon anim speed | tool | fixed |
| [PF-087](#pf-087-weatherstate-override-flag-froze-clouds-bsx-cosave-ini-mismatch-re-prompted-approval-and-watchdogfilesystem-stalls-hit-live-mods) | WeatherState override flag froze clouds, BSX CoSave INI mismatch re-prompted approval, and watchdog/filesystem stalls hit live mods | contract | fixed |
| [PF-088](#pf-088-clear-skies-under-rainsnow-weather-overrides-and-rockprop-clipping-in-resume-anywhere) | Clear skies under rain/snow weather overrides and rock/prop clipping in Resume Anywhere | contract | fixed |
| [PF-089](#pf-089-weathercompose-overwrote-atmosphereconst2-cloud-overrides-and-dps-meter-hid-hostile-soldiers) | Weather::Compose overwrote AtmosphereConst2 cloud overrides and DPS Meter hid hostile soldiers | contract | fixed |
| [PF-090](#pf-090-port-scanner-false-positives-and-empty-known-limits-blocked-clean-studio-ports) | Port scanner false positives and empty Known limits blocked clean Studio ports | tool | fixed |
| [PF-091](#pf-091-ghidra-imports-ignored-the-heap-setting-and-were-killed-by-a-small-wsl-limit) | Ghidra imports ignored the heap setting and were killed by a small WSL limit | tool | fixed |
| [PF-092](#pf-092-an-offset-string-signature-pinned-the-old-byte-so-a-stale-fallback-kept-the-old-offset) | An offset string signature pinned the old byte, so a stale fallback kept the old offset | value | fixed |
| [PF-093](#pf-093-request-ids-failed-on-utf-8-bom-descriptions-written-by-windows-powershell) | Request IDs failed on UTF-8 BOM descriptions written by Windows PowerShell | tool | fixed |

Kinds: **layout** (struct offsets, row sizes, slots), **value** (an ID got the wrong address), **contract** (registers, arguments or meaning), **hook** (the hook manager), **tool** (CDAL's own tools), **process** (how we work), **other mod** (a clash with, or a bug in, another mod or loader).

## Entries

### PF-001: An address was right, and the layout behind it had moved

- **Status:** fixed
- **Kind:** layout
- **Reported:** 2026-11-16, by a mod author porting a flight mod, after their character lookup on 2.05 stopped recognising characters.
- **Builds:** 1.0.0.3663 (2.05). Earlier builds keep the old layout.
- **IDs:** 52, 53, 96
- **What broke:** `CharacterInfoManager::sInstance` (52) resolved to the right global on 2.05, but its description still said the row count is at +0x08 and the row directory at +0x28. On 2.05 the count is the u32 at +0x28, the rows are 0x18-byte entries at +0x20 with the row pointer at entry +0x08, and the key-to-row hash map moved from +0x6C/+0x68 to +0x54/+0x50. A mod that read the fields as described read the wrong data.
- **Root cause:** Every check on patch day proves *where* an ID is (its signature matches once, the audit finds it in the right kind of place, the matcher agrees). None of them read the description, so struct offsets written only in prose were never compared between builds. The sibling `ItemInfoManager` (92, 95) got the same change and its 2.05 note, but only because its signature broke and was repaired by hand; ID 52's signatures kept matching, so nobody looked at it. Nothing carried "this family of tables changed" over to the other tables (see [PF-003](#pf-003-table-manager-descriptions-still-give-the-pre-205-layout)).
- **Fix or workaround:** 52's description now gives the layout per build, with lifetime and threading notes; 53 describes its 2.05 body (2026-11-16). For mods: call `CharacterInfo::GetByRow` (53) instead of reading the table, or pick the offsets by build and switch the feature off on a build you don't know ([MOD_AUTHORS.md](../guides/MOD_AUTHORS.md#hooking), [PORTING.md](../agents/PORTING.md) recipe 5).
- **Check that catches it now:** the audit's layout check ([The value audit](../maintainers/MAINTAINING.md#the-value-audit), "Layout to re-read"): for every ID whose description gives struct offsets, it compares the offsets the code using the ID reads on both builds. It flags 52 on 2.05 against 2.04.08 (+0x08 is no longer read after loading the global, and the most-read fields moved from +0x6C, +0x68, +0x78 to +0x54, +0x50, +0x60), and flags nothing on 2.04.08 against 1.0.0.3527. It holds back `-AutoMerge` until the description names the new build.
- **Lessons:** A resolved address is not a checked layout. When one table, class or system turns out to have changed, check every ID of the same family on that build, not just the one that broke. Put layouts mods depend on into `offset` IDs where possible: those are compared on every patch ([PF-005](#pf-005-movement-controller-fields-moved-by-0x10-on-205)).

### PF-002: The audit flagged a wrong value, and it shipped anyway

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-16, found while checking PF-001.
- **Builds:** 1.0.0.3663 (2.05), 1.0.0.3732
- **IDs:** 3050, 6, 11, 65, 81, 87, 88, 89, 93, 104, 105, 108, 114, 203, 249, 307, 308, 414, 630, 683, 714, 766, 771, 807, 808, 1522, 1898, 1904, 2034
- **What broke:** `CharacterInfo::GetByKey` (3050) got a 2.05 value in the middle of an unrelated constructor ([PF-004](#pf-004-a-signature-followed-a-jump-the-new-build-no-longer-has)). The value audit flagged it on patch day ("the instruction here changed"), but 2.05's data was merged by hand after the repairs, and the flag was never followed up.
- **Root cause:** 2.05 changed so much that the audit flagged 68 values. Most of them were repaired on the branch, so the list read as "already handled", and nothing recorded which flags had been checked. Re-run on 2026-11-16, 29 of the 68 still had no sign that anyone had looked at them on 2.05: 3050, ten table-manager vtables that lost a slot (0xF to 0xE), actor and UI vtables that grew, and changed offsets and packet numbers (630, 249, 766, 771, 105).
- **Fix or workaround:** 3050 is "none: changed meaning" on 2.05 (2026-11-16). The audit now marks each flagged ID as re-checked or not, and lists the ones nobody re-checked first. An ID counts as re-checked when its description, or the source of one of its signatures, names the new build, so signing one off means writing down what was found; "not re-checked on <build>" doesn't count. The other 28 were re-checked offline against 1.0.0.3576 on 2026-11-16, and each description now says what 2.05 changed. 27 are right: the ten table-manager vtables lost their shared slot 9 (+0x48), so slots 10 to 14 moved down by one; the four actor vtables gained a slot at index 118 (+0x3B0), so later slots are one further on (334's slot moved from index 141 to 142); the UI and control-component vtables gained a slot at the end; 807, 808 and 414 only changed the run of code pointers around them; 11 indexes with RDX again; 105, 766 and 771 are new numbers read from the same instructions; 249 and 630 are fields that moved (+0x288 and +0x2D0). One is doubtful: on 2.05 the table that 1898's signature finds no longer holds `FirearmAnimation::Update` (1897) at +0xB8, and the only pointer to 1897 sits in another run of code pointers. On 2026-11-20 the table was found: a constructor installs another table at object offset zero (`lea rax,[table]; mov [rcx],rax` at 0x3186534 on 1.0.0.3663 and 0x318AA64 on 1.0.0.3732), and 1897 is its +0x18 entry. 1898 is now "none: changed meaning" on 1.0.0.3663 and 1.0.0.3732, and its signatures for 3392 to 3576 were removed so they can't find the old table again; a mod that replaces the slot needs a new ID.
- **Check that catches it now:** the **Re-checked** column of the audit's first table, and `not_rechecked` in its JSON ([When the audit flags a value](../maintainers/MAINTAINING.md#the-value-audit)).
- **Lessons:** A flag that nobody signs off is the same as no flag. Sign off every flagged ID on the branch, in its description, before merging by hand. A vtable whose slot count changed needs its slots compared one by one, because a slot an ID names may have moved. Two independent offline runs on 2026-11-18 agreed with this: the table 1898 finds is still the one the same initializer installs, its +0xB8 slot holds another function on 2.05, and the only pointer to 1897 is outside that table, which doesn't say which object owns it.

### PF-003: Table manager descriptions still give the pre-2.05 layout

- **Status:** fixed
- **Kind:** layout
- **Reported:** 2026-11-16, by the audit's first layout check on 2.05.
- **Builds:** 1.0.0.3663 (2.05), 1.0.0.3840, 1.0.0.3850
- **IDs:** 107, 111, 291, 682, 1225, 1226, 1572, 1720, 1894, 3161, 642, 1954, 1955, 106, 226, 334, 625, 735, 801, 1044, 1053, 1081, 1099, 1150, 1155, 3165
- **What broke:** The same change as PF-001, on the other info tables. Their descriptions said the count is at +0x08 and the row cache at +0x58; on 2.05 the code that loads these globals reads neither, and the hash-map fields moved the way 52's did (for example `StatusInfo::sTable` 291, `SkillInfo::sTable` 1572, `InteractionInfoManager::sInstance` 1720). The table loaders 642, 1954 and 1955 changed too, and 2.06 (`1.0.0.3840`/`1.0.0.3850`) shifted the definition-table entries to `+0x18` (count `+0x20`, stride `0x30`, row pointer `entry+0x20`, hash fields `+0x48/+0x4C/+0x58/+0x60`, [PF-074](#pf-074-game-build-1003840-changed-the-definition-table-and-row-layout)).
- **Root cause:** Layouts in prose were not compared between builds when 2.05 and 2.06 changed table-manager and row structures.
- **Fix or workaround:** Initial 2.05 offline checks updated pre-2.05 prose on 2026-11-16, and a full Ghidra/disassembly pass over `1.0.0.3850` on 2026-12-04 verified and closed every remaining open item across all 26 IDs (no `"not re-checked"` notices remain): all ten table managers follow the `2.06` layout (`+0x20` count, `+0x18` `0x30`-byte entries, `+0x20` row ptr) and have current row/lookup contracts recorded (`107` row `+0x0A`/`+0x0E`/`+0x60/+0x68` via `ReserveSlotInfo::ReadBinary`; `111` `0x18`-byte row name at `[[row+0x10]]`; `682` node stride `0xC0`; `1572` and `1894` lookups take `u16` by value in `EDX`; `1720` `0xD0`-byte row localized string at `+0x30`; `1894` row u16 list at `+0x60/+0x68`; `3161` stale pre-2.05 note removed); `642`/`1954` read `[rcx+0x10]` into the `0x30`-byte entry reallocator; `1955` is marked `changed meaning` on `2.06` (slot 10 `ret` stub, slot 11 protector jump); and all 13 functions reflect `1.0.0.3850` (`226` radius `+0x30`, `735` logout reason `0x59`, `106`/`1044`/`1053`/`1081`/`1099`/`1150` lookups passing `u16` by value in `EDX`, `1155` `+0x58/+0x60` unchanged, `3165` hash map `+0x28/+0x2C`).
- **Check that catches it now:** the layout check in `audit` flags any description whose named struct offsets vanish from the code on a new build; every `PF-003` description now records `1.0.0.3850`.
- **Lessons:** Check `LoadRow` / `ReadBinary` deserializers alongside lookups so moved row fields (like `107`, `111`, `1720`, `1894`) do not stay unmarked behind a checked manager pointer.

### PF-004: A signature followed a jump the new build no longer has

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-16, found while checking PF-001.
- **Builds:** 1.0.0.3663 (2.05)
- **IDs:** 3050, 53
- **What broke:** 3050's second signature found ID 53's small adapter and followed its `jmp` to the worker. On 2.05 the adapter and the worker are one function, so the jump it followed was another one, and 3050 resolved to `0x1F4C27C`, inside a constructor.
- **Root cause:** The recipe followed a jump without checking that the bytes before it were still the adapter.
- **Fix or workaround:** The signature now has `expect 0F B7 11 E9` before the jump, so it gives no value instead of a wrong one, and 3050 is "none: changed meaning" on 2.05 (2026-11-16).
- **Check that catches it now:** the value audit flags the instruction change ("the instruction here changed"); see PF-002 for why that wasn't enough on its own.
- **Lessons:** A recipe that follows a `call`, `jmp`, `rip` or `ptr` out of the matched bytes needs an `expect` on the bytes it relies on ([Adding a symbol](../maintainers/MAINTAINING.md#adding-a-symbol), the ops table).

### PF-005: Movement controller fields moved by 0x10 on 2.05

- **Status:** fixed
- **Kind:** layout
- **Reported:** 2026-11-13, by patch day on 2.05.
- **Builds:** 1.0.0.3663 (2.05)
- **IDs:** 630, 634, 1249, 2123, 2189
- **What broke:** The movement controller's fields moved by 0x10: the physics body from +0x2C0 to +0x2D0, the dispatch mode byte from +0x2EE to +0x2FE. Mods that hardcode those offsets read the wrong field on 2.05.
- **Root cause:** A game change. CDAL caught it, because 630 and 634 are `offset` IDs (the audit compares their values) and the code sites' signatures held the old displacement as fixed bytes, so they broke instead of matching.
- **Fix or workaround:** New values and signatures on 2.05, with a note naming 1.0.0.3663 in each description. Mods read the offsets from IDs 630 and 634 instead of hardcoding them.
- **Check that catches it now:** the value audit (`value: 0x2C0 -> 0x2D0`) and the signatures themselves.
- **Lessons:** This is what PF-001 should have looked like: a layout kept in an `offset` ID, or in a signature's fixed bytes, is checked on every patch.

### PF-006: Table lookups changed their calling convention

- **Status:** workaround
- **Kind:** contract
- **Reported:** 2026-10-29 (the DLC update) and 2026-11-14 (an author's character editor on 2.05).
- **Builds:** 1.0.0.3392 (DLC) and later; 1.0.0.3663 (2.05)
- **IDs:** 95, 109, 112, 115, 751, 2035, 3027, 106, 1044, 1099, 1150
- **What broke:** The game's `<Table>::GetByRow` lookups changed shape twice. On the DLC build the worker takes the row by value in EDX behind a small adapter that loads it from a `const u16*` in RCX (115 was retired for 751). On 2.05 the adapter and the worker are one function again, taking the `const u16*` in RCX, so the by-value workers some mods hook are gone: 2035 and 3027 are "none: changed meaning" there, and 13 `GetByRowValue` IDs have values on 1.0.0.3576 only. Their callers changed with them: on 2.05, 106, 1044, 1099 and 1150 pass a pointer to the row u16 (`add rcx,<field>` before the call) instead of the value in EDX.
- **Root cause:** A game change in every info table.
- **Fix or workaround:** Separate IDs for each shape (IDs 3363-3414 hold `GetByRow` and `GetByRowValue` for 13 tables). A mod that hooks a lookup must check which shape the running build has (`require()` the right ID) and switch the feature off on the other.
- **Check that catches it now:** signatures of the old shape stop matching; changed meanings are recorded in the build's `unavailable` map ([When a signature fails](../maintainers/MAINTAINING.md#when-a-signature-fails)).
- **Lessons:** When one table's lookup changes, all of them did. Never move an ID to code with a different calling shape; give the new shape a new ID.

### PF-007: A signature anchored on a message number found another sender

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-10-29, while repairing the DLC update.
- **Builds:** 1.0.0.3392 (DLC)
- **IDs:** 104, 105
- **What broke:** `ClientEquipment::SwapMessage_Send` and `_Id` resolved on the DLC build, to a different sender. The game had renumbered its messages (0xB14 to 0x84D), and the old signature, which held the message number, matched another function that used the old number for something else.
- **Root cause:** The signature was anchored on a constant the game is free to renumber.
- **Fix or workaround:** New signatures anchored on the caller.
- **Check that catches it now:** the value audit flags a changed `offset`-kind value (`105`: `value: 0x84D -> 0xC1A` on 2.05) and a changed instruction at a code site.
- **Lessons:** Anchor signatures on code shape and callers, not on message numbers, packet kinds or other constants.

### PF-008: A global resolved into code, and nothing was reported broken

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-10-30, after the DLC hotfix.
- **Builds:** 1.0.0.3424
- **IDs:** 96
- **What broke:** `CharacterInfoManager::sEmptyRow` (96) resolved into code on 1.0.0.3424, patch day said 0 IDs broken, and `-AutoMerge` would have published it.
- **Root cause:** Patch day only checked that each signature matched once.
- **Fix or workaround:** The value audit, which compares every value with the previous build's, and `resolve` refusing a data ID inside a function.
- **Check that catches it now:** the value audit's first table, and `resolve`'s refusal ([The value audit](../maintainers/MAINTAINING.md#the-value-audit)).
- **Lessons:** A signature that matches once can still find the wrong place; compare with the previous build.

### PF-009: Two IDs resolved to the same address

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-13, on patch day for 2.05.
- **Builds:** 1.0.0.3663 (2.05)
- **IDs:** 97, 98
- **What broke:** `EquipGroupInfoManager::sInstance` (97) and `sEmptyRow` (98) both resolved to one address, although they were different globals on 1.0.0.3576.
- **Root cause:** One signature found its neighbour's global.
- **Fix or workaround:** 97's signature was fixed. `resolve` prints a `WARN` and `validate` refuses a build where two address IDs that differed before share a value.
- **Check that catches it now:** **Same address** in the resolve report, and `validate` ([The value audit](../maintainers/MAINTAINING.md#the-value-audit)).
- **Lessons:** Globals next to each other are easy to swap; check the neighbours when one moves.

### PF-010: A prologue-only signature matched an unrelated function

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-14, by the audit's second opinion on 2.05.
- **Builds:** 1.0.0.3663 (2.05)
- **IDs:** 3020
- **What broke:** `Unclassified::CallsReleaseFromBountyTeleportation` (3020) matched an unrelated function 25 MB away.
- **Root cause:** Its signature was only a function prologue, which many functions share.
- **Fix or workaround:** A new signature, and the second opinion (matching the two builds' functions without the signatures) in every audit.
- **Check that catches it now:** the audit's **Second opinion** table; a high-confidence disagreement holds back `-AutoMerge`.
- **Lessons:** A signature needs bytes that belong to that function, not just its prologue.

### PF-011: IDs that named the wrong thing

- **Status:** fixed
- **Kind:** contract
- **Reported:** found while re-checking contracts by disassembly on 1.0.0.2976, 3392 and 3424.
- **Builds:** 1.0.0.2976 (2.03.02) and later
- **IDs:** 135, 164, 178, 179
- **What broke:** `TodEngine::sInstance` (135) was an inline lock object, not the engine, and `Appearance::BatchEquip` (164) was a straight-path helper, not the batch equip.
- **Root cause:** The IDs were named from how published mod sources used the addresses, and the code there wasn't checked.
- **Fix or workaround:** Both are retired; use `Engine::sInstance` (178) and `Appearance::ApplyEquipmentBatch` (179) ([Retired and replaced IDs](../guides/MOD_AUTHORS.md#retired-and-replaced-ids)).
- **Check that catches it now:** the in-game ID check (`tools/id-check.ps1`) reads each global's class from RTTI and reports a `sInstance` that holds another class ([Checking every ID in game](../maintainers/MAINTAINING.md#checking-every-id-in-game)).
- **Lessons:** Read the code before naming an ID; never rename or reuse a released ID, retire it and add a new one.

### PF-012: Vtable slots shifted by one

- **Status:** fixed
- **Kind:** layout
- **Reported:** 2026-10-29, while repairing the DLC update.
- **Builds:** 1.0.0.3392 (DLC); again on 1.0.0.3663 (2.05) and 1.0.0.3840 (2.06)
- **IDs:** 65, 87, 88, 89, 93, 108, 114
- **What broke:** Classes gained or lost virtual functions, so slot-based addresses moved by one (the title screen's slots 35 and 113 became 36 and 115 on the DLC build). A site pack had 8 of 438 such sites wrong. On 2.05 every info-table manager's vtable lost a slot (0xF to 0xE), and on 2.06 another (0xE to 0xD: the last slot, 13, went; slots 0 to 12 kept their places, [PF-074](#pf-074-game-build-1003840-changed-the-definition-table-and-row-layout)).
- **Root cause:** A game change; slot numbers are not stable across builds.
- **Fix or workaround:** Slot-based IDs are re-checked per build; packs mark slot sites they can't check as unresolved.
- **Check that catches it now:** the value audit flags a vtable whose slot count or class changed (`slots: 0xF -> 0xE`). The 2.05 sign-off of these was completed under PF-002. Since Patch Day v2 part 2, repair suggestions and the function matcher align a grown or shrunk vtable slot by slot (`match.align_vtable_slots`), and `cdal patch-analyze --apply-safe` moves a slot signature to the aligned slot: on 1.0.0.3840 against 1.0.0.3732 (checked 2026-11-27, starting from what main's signatures resolve), it took about 20 minutes: 869 broken and 581 blocking IDs got 1,223 suggestions with a signature, 201 safe; 83 were kept and 118 reverted by the second audit (88 for a layout to re-read). Every kept value is the one the manual repair found, or, for 1077 `ResourceLoader::FindMatchingChildIndex`, the near copy the manual repair left without a value; none of the 286 suggestions the manual repair rejected was applied, and 5168 (slot 245 -> 249) and 1015 (slot 14 -> 15) were repaired with their slot signatures moved. The run also showed what keeps auto-repair safe: a high-confidence match placed five functions the manual repair had rejected, so a match now also needs the old and new code at least 90% alike; and a lone signature through a caller or a slot needs an `expect` of the target's bytes, or the audit rightly calls it unchecked.
- **Lessons:** When a vtable's size changes, every slot ID of that class needs a look. A matcher's confidence says where a function went, not that it still does the same thing: compare the code before taking a repair without a person.

### PF-013: BSX held its checked contracts after an item row grew

- **Status:** fixed
- **Kind:** layout
- **Reported:** 2026-11-07, while looking for BSX gaps.
- **Builds:** 1.0.0.3527, 1.0.0.3576
- **IDs:** 34, 41, 381, 387
- **What broke:** The build files for 3527 and 3576 lacked these IDs in `checked_ids`, so BSX's after-call and combat events, and Lua's hit, death and revive, refused on the live game.
- **Root cause:** `ItemInfo` rows grew 8 bytes on 3527 (ID 34 reads +8 inside a row); the other three changed only by protector noise the audit couldn't tell apart yet.
- **Fix or workaround:** Checked offline from 3479 to 3576 and added to `checked_ids`; the audit's protector filter learned the noise patterns ([Per-build evidence](../research/BUILD_EVIDENCE.md)).
- **Check that catches it now:** `audit --write-bsx-checks` carries forward only contracts it can prove unchanged; the rest are listed for review.
- **Lessons:** A contract BSX depends on has to be re-proved on each build; missing proof turns features off rather than on.

### PF-014: BSX stays off on 2.05

- **Status:** investigating
- **Kind:** contract
- **Reported:** 2026-11-13, on patch day for 2.05.
- **Builds:** 1.0.0.3663 (2.05), 1.0.0.3732
- **IDs:** 180, 246, 247, 248, 450, 451, 765, 767, 768, 770, 775, 776, 777, 5689, 5690
- **What broke:** BSX's contracts on 2.05 are not checked yet (Lua definition tables also changed shape), so 13 BSX-required IDs are held without a value and BSX's game features stay off. CDAL itself works.
- **Root cause:** A game change, and the rule that BSX only runs on contracts checked for that build.
- **Fix or workaround:** CDAL's data first shipped with these IDs held off. On 2026-11-20 every value was stored on 1.0.0.3663 (from the two runs of 2026-11-18 below) and on 1.0.0.3732 (two more agreeing runs, with new signatures for 180, 246, 247, 767, 768 and 770 that also give the 3576 values), and the hold was replaced by a per-build gate: BSX turns on no game event on a build whose file lacks `bsx_checked` ([BSX on a new build](../maintainers/MAINTAINING.md#bsx-on-a-new-build), [PF-036](#pf-036-a-bsx-hold-did-not-carry-over-to-the-next-game-build)). 451 is `changed-meaning` on both 2.05 builds; the new IDs 5689 `DefinitionTable::RowEntries` (+0x20) and 5690 `DefinitionEntry::Row` (+0x08) describe the 2.05 tables, and BSX Lua's reader uses them when 451 has no value, so scripts that list 451 keep working. Still needed: the in-game session per `bsx/STATUS.md`, then `bsx_checked` in each 2.05 build file. Earlier record: on 2026-11-18 two independent offline runs compared all 13 on 1.0.0.3663 with 1.0.0.3576 and gave the same result for each: 180 is at 0x8825B0, 246 at 0x71C37F0 and 247 at 0x8830BB; the offsets moved (248 to +0x24C, 776 to +0x1A8, 777 to +0x370, 450 to +0x28); the constants were renumbered (775 is 0x19, 765 is 0xB40, 767 is 0xB80, 768 is 0x8EC); 770 is at 0x6F3E1C0 with kind 0x838. A second pair of runs on the tables' readers gave the 2.05 reader the same shape twice: the u32 count at manager +0x28 bounds the ordinal, the directory pointer is at manager +0x20, an entry is 0x18 bytes, the row pointer is at entry +0x08, and the ordinal still indexes the directory directly. The row offsets 452 to 457 keep their values. On 1.0.0.3732 (2026-11-20) 180 is at 0x882CD0, 246 at 0x71C9930, 247 at 0x8837DB and 770 at 0x6F441C0 (proved by the `TrocTrUseItemReserveSlotReq` vtable its static initializer stores there); the offsets and constants are as on 3663.
- **Check that catches it now:** the BSX gate (`bsx_checked`, flags bit 3 in the compiled data), `test_build_gates.py`, and the `### BSX` section of the patch-day report, which runs `lua-bytes` on every Lua example.
- **Lessons:** Ship the data, hold the feature: never let one part's unchecked contract hold back everyone's addresses.

### PF-015: The game hung at start after a Windows update

- **Status:** fixed
- **Kind:** hook
- **Reported:** 2026-11-12, by beta testers using Crimson FastLoad with CDAL 0.7.3.
- **Builds:** every game build; Windows 11 26100.9974 (KB5132061)
- **IDs:** none
- **What broke:** The game hung before its window. The Windows update put `Sleep` on the same memory page as `VirtualProtect`'s code; FastLoad hooks `Sleep` through CDAL, and SafetyHook made that page non-executable while the hooking thread was still running on it.
- **Root cause:** SafetyHook's thread trapping on system DLL pages.
- **Fix or workaround:** CDAL 0.7.4 patches SafetyHook to keep system DLL pages executable while it hooks. Players: install CDAL 0.7.4 or later.
- **Check that catches it now:** `test_system_function_hooks` in `tests/cpp/test_hooks.cpp`; the build stops if SafetyHook's code moves, so a SafetyHook update has to re-check the patch ([maintainer notes](../agents/MAINTAINER_NOTES.md)).
- **Lessons:** Windows updates can break hooks on system functions without any game change; test a hook library update against a hook on `Sleep`.

### PF-016: Two mods hook the frame timer without CDAL

- **Status:** workaround
- **Kind:** other mod
- **Reported:** 2026-11-07, by a mod author whose time-slow feature stopped working with FastLoad installed.
- **Builds:** 1.0.0.3576
- **IDs:** 140, 326
- **What broke:** The author's pause hooks `FrameTimer::Update` (140) with its own hook library and refuses to run if anything else owns the function. Instant Menu Pause hooks the same function, so the two clash. FastLoad, which was blamed, touches neither.
- **Root cause:** Two mods detour one function outside a shared hook chain.
- **Fix or workaround:** Run only one of the two. The real fix is both mods hooking through CDAL, so they share one ordered chain.
- **Check that catches it now:** none automatic; `CDAL/hooks.log` names a foreign hook when a CDAL hook goes onto an already-hooked function.
- **Lessons:** Find which mods share a hook site before blaming one; the per-mod pages in [compat](../reference/compat/README.md) list each mod's sites.

### PF-017: A hang blamed on FastLoad came from another mod

- **Status:** not fixable yet
- **Kind:** other mod
- **Reported:** 2026-11-07, as a FastLoad clash with Ambient Sounds Control.
- **Builds:** 1.0.0.3576
- **IDs:** none
- **What broke:** The game hung at the splash with Ambient Sounds Control 1.0.38 or later and FastLoad. It hangs the same way with a FastLoad that does nothing, and without FastLoad: the newer versions' D3D12 panel spins in a start-up present loop.
- **Root cause:** In the other mod, not in CDAL or FastLoad.
- **Fix or workaround:** Use version 1.0.34 of that mod until its author fixes it. CDAL can't fix it.
- **Check that catches it now:** the lesson is a test order. A hang note (`CDAL\hang-*.txt`, from the hang watchdog) should name the mod on the stuck thread's stack and say whether it spins; not yet checked in game for this case, which is one of the in-game steps in [Testing hang notes in game](../maintainers/MAINTAINING.md#testing-hang-notes-in-game).
- **Lessons:** Before blaming a mod, test with a build of it that does nothing, then without it, and read the splash window as a splash, not a title screen.

### PF-018: CDAL hooks on a function another mod already detours

- **Status:** workaround
- **Kind:** hook
- **Reported:** 2026-11-16, by a mod author whose mod wraps functions that Combat Evolved and another mod detour themselves.
- **Builds:** every build
- **IDs:** none
- **What broke:** Nothing yet; the question was which detour runs first. When a CDAL hook goes in after the other mod's detour, CDAL chains on top of it; when the other mod hooks later, it usually stacks on top of CDAL. So the order depends on load order and timing.
- **Root cause:** Mods that hook outside CDAL aren't in CDAL's ordered chain.
- **Fix or workaround:** Make each detour correct whether it runs first or second, call `original()` once, and don't unhook at run time. `CDAL/hooks.log` says "was already hooked outside CDAL by <module>; chaining on top of it". The real fix is the other mods moving to CDAL hooks.
- **Check that catches it now:** the `hooks.log` line above.
- **Lessons:** CDAL's priority only orders hooks placed through CDAL.

### PF-019: The SDK's Studio command line closed at once when double-clicked

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-14, by a beta author who said Studio wouldn't open.
- **Builds:** CDAL 0.7.4
- **IDs:** none
- **What broke:** The author double-clicked the SDK's `tools\cdal-studio.exe`, which is Studio's command line: with no arguments it printed its help and closed. The app is the separate `CDAL-Studio-<version>-setup.exe`.
- **Root cause:** Two programs with one name, and a command line that didn't explain itself.
- **Fix or workaround:** From CDAL 0.7.5, the command line opens the installed app when double-clicked, or explains and waits; the SDK's `tools\README.txt` says which is which ([STUDIO.md](../guides/STUDIO.md)).
- **Check that catches it now:** Studio's own tests.
- **Lessons:** When an author says a tool "won't open", ask which file they started.

### PF-020: Patch day didn't run, or ran twice

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-01 (1.0.0.3462) and 2026-11-13 (2.05).
- **Builds:** 1.0.0.3462, 1.0.0.3663
- **IDs:** none
- **What broke:** On 1.0.0.3462 the patch watch asked before running, the question was closed, and patch day never ran. On 2.05 two patch-day runs overlapped, the second recreated the first one's work folder, and both failed; the report was also longer than a pull request description allows.
- **Root cause:** A prompt that could be dismissed, and no lock between runs.
- **Fix or workaround:** The patch watch runs patch day after every patch without asking and only tells the maintainer; patch day holds a lock (a second run exits with code 4) and cuts a long report with a note ([After a game patch](../maintainers/MAINTAINING.md#after-a-game-patch-one-command)).
- **Check that catches it now:** the lock, and the patch-day tests.
- **Lessons:** Patch day must never wait on a person to start.

### PF-021: Turning CDAL off in DMM deletes it

- **Status:** workaround
- **Kind:** other mod
- **Reported:** before the closed beta, while testing installs.
- **Builds:** every build
- **IDs:** none
- **What broke:** Disabling CDAL in DMM deletes `bin64\CDAL`, with the data and the logs.
- **Root cause:** How DMM removes a mod it installed.
- **Fix or workaround:** Install CDAL by hand, as [the quickstart](../guides/QUICKSTART.md#players) says, not through DMM.
- **Check that catches it now:** none.
- **Lessons:** Keep CDAL's install steps manual until loaders treat shared libraries differently.

### PF-022: The report tool counted the updater's backup as mods

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-17, in the review of the diagnostics plan.
- **Builds:** CDAL 0.7.5 and 0.7.6 (report tool 1.0; fixed in report tool 1.1)
- **IDs:** none
- **What broke:** After `Update CDAL.cmd` installed a new release, the report listed `CDAL\backup\<version>\BSX.asi` among the player's mods, and could list the backup's `cdal.dll` as an extra copy of CDAL.
- **Root cause:** `update-data.ps1` keeps the release before in `CDAL\backup\<version>\`, and the report tool treated every `.asi` under `bin64` as a mod.
- **Fix or workaround:** The report tool lists `CDAL\backup` as the updater's backup and leaves it out of the mods, the ASI loaders, the extra `cdal.dll` copies and the copied text files ([REPORTING.md](../guides/REPORTING.md#what-the-zip-contains)).
- **Check that catches it now:** the report-tool step in `.github/workflows/scripts.yml` puts a backup with `BSX.asi` and `cdal.dll` in its fake game folder.
- **Lessons:** Any folder a CDAL tool writes into `bin64` needs a rule in the report tool.

### PF-023: A crashed run was gone after two restarts

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-17, in the review of the diagnostics plan.
- **Builds:** CDAL with the session record (C API 6, before a release)
- **IDs:** none
- **What broke:** A player whose game crashed and who then started it twice more before reporting had only the two clean runs in `session.json` and `session-prev.json`. The crash run's session was gone, `hooks.log` could have rotated, `bsx.log` had been started again, and the report tool built its summary from whatever was newest.
- **Root cause:** The session record kept one run back, and the report tool had no way to choose a run.
- **Fix or workaround:** `cdal.dll` keeps each run in `CDAL\runs\<start>-<pid>\` at the next start, with its notes, its part of `hooks.log`, its `bsx.log` and the hashes of the code it ran: the 5 newest and the 3 newest that went wrong ([FORMAT.md](../reference/FORMAT.md#run-history-cdalruns)). The report tool builds the report from one run, by default the newest that went wrong ([REPORTING.md](../guides/REPORTING.md)).
- **Check that catches it now:** `test_run_history` in `tests/cpp/test_hooks.cpp` (a crash, then two normal starts), and the report-tool step in `.github/workflows/scripts.yml`.
- **Lessons:** Diagnostics that only exist for the last run are lost by the restart that usually comes before a report.

### PF-024: The game's own Exit skips DLL shutdown, so a normal quit counts as failed

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-17, by the Laptop lab testing the diagnostics build (#398, #399, #400).
- **Builds:** 1.0.0.3663; CDAL with the session record and run history (C API 6, before a release)
- **IDs:** none
- **What broke:** After a quit from the game's menu (Esc, Others, Exit, Exit), `CDAL\session.json` stays at `"state": "running"`, `hooks.log` has no line after the quit, and no exit note is written. The next start logs "the previous session ... ended without a clean exit and without a note: it was closed from outside" and run history files the run as `unclean exit (still running at the next start)`, `failed: true`. Every normal quit counts as failed, and the report tool picks the newest such run over a real crash. A close request at the title menu ends the same way. Two lab runs where the game closed by itself about 20 s after the start (intermittent, CrimsonDesertTelemetry + Crimson Desert Trade Route Planner + Camp Happens + Horseback Weapon Placement) left no note either, and Windows logged no crash.
- **Root cause:** The game ends its own process without the normal shutdown that calls `DllMain` with `DLL_PROCESS_DETACH`, where `cdal.dll` wrote `exited` and the exit note: `TerminateProcess` on itself (seen in game on 1.0.0.3663 on 2026-11-18: "session end: the game closed itself through TerminateProcess, exit code 0"). A mod that calls `ExitProcess` was caught (CrashTest `Mode=exit` wrote "Closed by: CDAL.CrashTest.asi").
- **Fix or workaround:** `cdal.dll` hooks `kernelbase!TerminateProcess` and `ntdll!NtTerminateProcess` at session start, through its own hook manager and first in the chain, and records the end when the process ends itself: `exited` and `session end: the game closed itself through ...` in `hooks.log`, or an exit note when a mod is the nearest caller. It never overwrites `crashed` or `hung`, leaves an exit code from `0xC0000000` up (a crash handler's) as `running`, and a kill from another process stays unclean ([MAINTAINER_NOTES.md](../agents/MAINTAINER_NOTES.md#exit-notes-and-the-end-of-a-session)). The report tool also prefers a run with a crash, hang or note over a newer unclean one. Still to confirm in game: that the menu quit and the title close now end with `exited` and which function the `session end:` line names; then this entry becomes `fixed`.
- **Check that catches it now:** `test_exit_notes` in `tests/cpp/test_hooks.cpp`: a child ending itself with `TerminateProcess` (pseudo-handle and real handle), `NtTerminateProcess`, and with another mod hooking `TerminateProcess` through CDAL, must leave `exited` and no note; one killed from outside must stay `running`; one ending with `0xC0000005` must stay `running`; `cdal_exit_helper.dll` calling `TerminateProcess` must get an exit note naming it. In game: [Testing silent exits in game](../maintainers/MAINTAINING.md#testing-silent-exits-in-game), step 4, and the lab's play harness, which quits from the menu and reads `session.json`.
- **Lessons:** Test the normal way out in game before building on it; a clean exit can't be assumed from Windows' documented shutdown.

### PF-025: A second game start filed the running session as ended

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-17, by the Laptop lab.
- **Builds:** 1.0.0.3663; CDAL with the session record and run history (C API 6, before a release)
- **IDs:** none
- **What broke:** A second `CrimsonDesert.exe` started while one was in the world. Its `cdal.dll` rotated `session.json`, logged "the previous session (pid 23868, ...) ended without a clean exit", and filed the live session in `CDAL\runs\` as `unclean exit (still running at the next start)`. The live game then crashed, and its crash note was not in that folder until the next start refiled it.
- **Root cause:** The start-up check did not test whether the previous session's process was still alive.
- **Fix or workaround:** Before it moves anything, the session start checks the pid in a `session.json` that still says `running` or `hung`: alive, the same exe, and created no later than that session's `started` (a reused pid belongs to a newer process). Then the second copy logs `session start skipped: the game is already running as pid ...`, keeps no session record and leaves `session.json`, the notes and `runs\` as they are.
- **Check that catches it now:** `test_exit_notes` in `tests/cpp/test_hooks.cpp` starts a second child while the first one's session runs, and checks the skipped line, that `session.json` still has the first child's pid and `running`, and that no `session-prev.json` or `runs\` folder was made.
- **Lessons:** A launcher, a double-click or a Steam relaunch can start the game twice; session files are shared by every copy.

### PF-026: Hang notes on every start of a slow PC

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-17, by the Laptop lab testing hang notes (#398).
- **Builds:** 1.0.0.3663; hang notes from the diagnostics build (not released)
- **IDs:** none
- **What broke:** On the lab laptop, a slow PC, every game start wrote a hang note about 30 s in: the game's own main thread busy at `exe+0x422F723` with no mod on its stack, then "hang: the game answers again after 28 s". `longest_window_stall_s` on clean runs was 28 to 33 s. Of 41 such stalls in the lab's runs that night, 38 lasted 26 to 39 s, two 44 and 46 s (30 mods at once) and one 82 s (a set that never reached the world). It is the laptop being slow, not a mod: the stuck thread is the game's, and the same start is to be measured on a faster PC.
- **Root cause:** The 25 s trip time (`kTripMsDefault` 20 s after Windows' 5 s) was below a normal start's stall on a slow PC. It was a guess, made before any measurement.
- **Fix or workaround:** The trip time is now 60 s (`kTripMsDefault` 55 s): almost twice the usual stall, above the 44 and 46 s ones, for PCs slower than the laptop. The real hangs the lab saw lasted minutes, and a note that comes late is better than one on every start. `CDAL\hang-notes.off` still switches the notes off. The mod lab waits up to 75 s for a note (`tools/lab-world.ps1`).
- **Check that catches it now:** the measurement in [Testing hang notes in game](../maintainers/MAINTAINING.md#testing-hang-notes-in-game), repeated on a new game build or lab PC, and the lab's count of `(recovered after N s)` notes; the reasoning is in the comment on `kTripMsDefault` in `src/cdal_watchdog.cpp`.
- **Lessons:** Set a watchdog threshold from measured normal runs on a slow PC with the mods players actually use, not from a guess.

### PF-027: Outside-hook notes name win32u.dll

- **Status:** fixed
- **Kind:** hook
- **Reported:** 2026-11-18, by the Laptop lab (report tool 1.1).
- **Builds:** 1.0.0.3663
- **IDs:** none
- **What broke:** When Crimson FastLoad hooks three `user32.dll` exports through CDAL (`USER32.dll+0x74040`, `+0x74100`, `+0x74110` in the lab's hang notes), `hooks.log` says "note: 0x7FF939664100 was already hooked outside CDAL by win32u.dll; chaining on top of it" (also ...110 and ...040). The report tool turns that into "Outside hooks: another mod hooked or patched game code without CDAL (win32u.dll)" on every run, and with `-Run` adds "Since that run, win32u.dll is not in bin64 any more".
- **Root cause:** Those `user32.dll` exports are one instruction, `jmp [__imp_NtUser...]` into `win32u.dll`: Windows forwarding its own export. The outside-hook check counted a jump into any other module as another mod's hook; it only let a jump inside the same module pass.
- **Fix or workaround:** A jump from a Windows DLL straight into another Windows DLL is not an outside hook any more (`foreign_hook_at` in `src/cdal_hooks.cpp`), and the `rex.w jmp [...]` stubs kernel32.dll uses are read too. `binaries.json` leaves Windows' DLLs out. The report tool 1.2 never counts a Windows DLL as a mod, an outside hook or a file that left `bin64`, also for runs an older `cdal.dll` recorded.
- **Check that catches it now:** `test_windows_forwarding_not_foreign` in `tests/cpp/test_hooks.cpp` hooks `user32!GetDoubleClickTime` (a jump into `win32u.dll`) and `kernel32!IsDebuggerPresent` through CDAL and fails on an outside-hook report; the `report-tool` job in `.github/workflows/scripts.yml` has a `win32u.dll` outside-hook line and `binaries.json` row and fails if the summary names it.
- **Lessons:** An outside-hook check needs a test on Windows' own stubs.

### PF-028: A mod crashes the game's crash reporter because it runs there too

- **Status:** open
- **Kind:** other mod
- **Reported:** 2026-11-17, by the Laptop lab (Windows Error Reporting).
- **Builds:** 1.0.0.3663
- **IDs:** none
- **What broke:** `crashpad_handler.exe` crashed with an access violation in `SuperAxiomForce.asi` (0xc0000005 at offset 0x2253) while a 30-mod lab batch ran. The game kept running.
- **Root cause:** In the other mod: the ASI loader also loads every `.asi` into `crashpad_handler.exe`, and this mod doesn't check which process it is in.
- **Fix or workaround:** The game is not affected, but its crash reports may be lost while it happens. The mod's author needs a process check ([PORTING.md](../agents/PORTING.md) step 3).
- **Check that catches it now:** none in CDAL; crashpad isn't the game, so CDAL can't see it.
- **Lessons:** AGENTS.md rule 2 matters for third-party mods too; check Windows' error log for crashpad in lab runs.

### PF-029: A mod makes its own folder in bin64, and the lab left it behind

- **Status:** open
- **Kind:** tool
- **Reported:** 2026-11-18, by the Laptop lab (report tool 1.1).
- **Builds:** 1.0.0.3663
- **IDs:** none
- **What broke:** KC- Gilded Compass 1.2.2 creates `bin64\KC - Gilded Compass\` at run time and loads its `Gilded Compass Core.asi` from there itself (its log: "Gilded Compass core loaded from the KC - Gilded Compass folder"). After the lab run the folder stayed in bin64, and the report tool listed the core as a mod.
- **Root cause:** `request-ids.ps1` undoes only the files it placed (its journal), not folders a mod creates during the run.
- **Fix or workaround:** Remove the folder by hand. The lab should list bin64's folders before a run and set new ones aside after it.
- **Check that catches it now:** none.
- **Lessons:** A lab run must leave bin64 as it found it, including what the mod itself wrote.

### PF-030: Four 2.05 values were a neighbouring function, and one repair left a mod's site

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-18, by an offline audit of the 2.05 values against 1.0.0.3576, run twice independently.
- **Builds:** 1.0.0.3663 (2.05)
- **IDs:** 1955, 1974, 1975, 2306, 2451
- **What broke:** Four IDs had a 2.05 value that resolved, looked plausible and was wrong. `QuestInfoManager::SweepCachedRows` (1955) was vtable slot 11, but 2.05 moved the sweep to slot 10 and put another function in slot 11. `SkillPointDataList::Send` (1974) and `RefreshSkillPoint::Send` (1975) were two other packet senders (messages 0x959 and 0x906 instead of 0xBD3 and 0xA0A). The same review also "repaired" `InventoryTransfer::ApplyType2Branch_Read2` (2451), and that repair was the mistake: 2451 is an address-only ID for the place Bulk Sell And Donate patches, the mod's own 2.05 byte pattern lands on the stored value 0x2E59E62, and the review moved it 7 bytes on to the instruction that fits the ID's name better. The next Nexus rescan showed the mod's address without an ID, a few hours after the merge. `ReserveSlot::FindItem` (2306) was a sibling function with the same start that first tests a byte at [R9+0xD]. A mod hooking any of them on 2.05 would have hooked the wrong place.
- **Root cause:** Signatures that still matched exactly once after the game changed around them: an RTTI slot with no check on the code it leads to (1955), a call followed by a stack store that another call site also had on 2.05 (1974, 1975), and a pattern written for 2.05 from a look-alike function, which then matched that look-alike on every build (2306). A unique match was taken as proof of the same place.
- **Fix or workaround:** The four have the right 2.05 value and new signatures (2026-11-18). 1955 reads slot 10 on 2.05 and slot 11 before it, each guarded with `expect` on the sweep's first instructions. 1974 and 1975 go through the call sites in `KnowledgeChange::ApplyValidatedChange` (1971); the new signatures give every stored value from 1.0.0.3392 to 1.0.0.3576 and the right sender on 2.05. 2451 is back at 0x2E59E62 with its earlier signature, and its description says what the instruction is on each build. 2306 is found from the code after its read lock, which the sibling doesn't have, and the new signatures give every stored value from 2976 on, including the address where the lab saw Boss Ammo hook it. Both runs gave the same addresses, and 1955 and 2306 were also checked by hand in the disassembly.
- **Check that catches it now:** the `expect` guards on the signatures: if the code at the place changes again, the ID fails instead of pointing somewhere else. For other IDs there is no general check yet; the audit flags a changed instruction, but only a second reading of the code told these apart.
- **Lessons:** An address-only ID that exists for a mod means "where that mod patches", not what its name suggests: before moving one, look at where the mod's current byte pattern lands (the Nexus scan record), and re-run the offline scan (`cdal nexus sync --offline`) before merging a change to IDs that mods use. "Matched exactly once" is not "the same place". A slot signature needs an `expect` on the function it reaches, and a call-site signature needs something that names the callee (the message number it sends, the caller it sits in). After a large patch, re-read address-only IDs against the previous build even when they resolve.

### PF-031: Game build 1.0.0.3732 broke 29 signatures, one landed on a shared stub, and one function changed meaning

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-19, by patch day on the automation host.
- **Builds:** 1.0.0.3732 (Steam build 26776744, PE timestamp 0x6AFDC0CF)
- **IDs:** 43, 111, 128, 170, 171, 1202, 1206, 1264, 1278, 1291, 1327, 1629, 2001, 2446, 2447, 2456, 2890, 3055, 3674, 3712, 4240, 4883, 4884, 4968, 5109, 5265, 5307, 5449, 5516, 5517, 5518, 5559, 2287, 5629, 5630, 2185, 2367, 2404, 2419, 2434, 2442, 2453, 2454, 2527, 2586, 2692, 2702, 2709, 3081, 3087, 3102, 3114, 3140, 3147, 3402, 5665, 5666, 5667, 5668, 5669, 5670, 5671, 5672, 5673, 5674, 5675, 5676, 5677, 5678, 5679, 5680, 5681, 5682, 5683, 5684, 5685, 5686, 5687, 5688, 5691, 5692, 5693, 5694, 5695, 5696, 5697, 5698, 5699, 5700, 5701, 5702, 5703, 5704, 5705, 5706, 5707, 5708, 5709, 5710, 5711
- **What broke:** Patch day resolved 4389 of 4479 IDs. 29 IDs that had a 1.0.0.3663 value found none, among them `SaveGame::LoadSlot_QueueCall` (43), a required address for Crimson FastLoad, which then refuses the build. Validate then stopped patch day: `Unclassified::PlaystationButtonsIconsFunctionA` (5559) resolved to 0x3AD930, the same value as `icu_78::CollationKeys::LevelCallback::Slot1` (5282), although the two differed on 1.0.0.3663. 0x3AD930 is a shared `mov al,1; ret` stub. 5282 is right (every ID around it moved by the same 0x410), and 5559 is really at 0x31439B0, which is 0x4530 on, like its neighbours.
- **Root cause:** Code changes around the matched bytes. In the protected code 1.0.0.3732 computes the stack offset before ID 43's call with `xor ecx` instead of `sub ecx`. Elsewhere the frames, registers and branches changed. 5559's signature went through vtable slot +0x1C8 of a class whose slot now points to the shared stub, and it had no `expect` on the function it reached. `ItemDetailModalMessage::Prepare` (1291) still exists (0x101BC80), but it no longer destroys the item it is given, and the message keeps its item copy at +0x210 instead of +0x1C0, so a hook written for 1.0.0.3663 would misbehave there.
- **Fix or workaround:** 28 IDs have new signatures, written from the game's code. Two independent research runs gave the same 1.0.0.3732 address for each, and each new signature was checked to be unique on 1.0.0.3663 and 1.0.0.3732 (exe and dump) and to land on both builds' values. The new signature goes ahead of the older ones. 5559 has a signature on its own code instead of the vtable slot. 1291 gets no 1.0.0.3732 value; its build file marks it `changed-meaning`. `Unclassified::SpouseOverhaulFunctionF` (3055) lost the signature taken from Spouse Overhaul's byte pattern: on 1.0.0.3732 that pattern matches another function (0x741FC0), so the mod itself will patch the wrong place until it is updated, while the function the ID names is at 0xEC29A0. One proposed signature for `InventoryUi::PrepareItemDialog` (1206) was unique on 1.0.0.3663 and 1.0.0.3732 but landed one byte off on 1.0.0.3576; the one used gives the stored value on all three. Follow-up on 2026-11-19: every ID still without a 1.0.0.3732 value was looked at again, with two independent research runs per list, and only results both runs gave were kept. `ItemDetailModalMessage::PrepareBorrowed` (5629) is the new ID for 1291's function on 1.0.0.3732, with the contract above (the item is borrowed, the copy is at +0x210). The place Horseback Weapon Placement hooked through `FrameLoop::Update_AfterCall` (2287) is a single join again from 1.0.0.3663 on, after the vtable restore, and has the new ID `FrameLoop::Update_ScopeReleaseJoin` (5630). `Friendly::SetNpcRecord` and `SetPetRecord` (170, 171), which Trinity still asks for, are marked `changed-meaning` on 1.0.0.3663 and 1.0.0.3732: they describe the 0x68-byte trust record the game dropped in 1.0.0.3392, and 752 and 753 cover the 0x78-byte records. 23 older changed-meaning IDs now name the existing ID that does their job (for example the `*Info::GetByRowValue` family points to the pointer-taking `GetByRow` IDs), four got new successor IDs (5631 to 5634), and 30 game addresses mods use on 1.0.0.3732 got address-only IDs (5635 to 5664). Left without an ID: addresses in padding between functions (Broomy, Speeder Bike, Enhanced Pets), places that no longer exist (Random Boss Encounters, Wyvern and Blackstar Boost), and two addresses the runs did not agree on (Press Play, Spouse Overhaul 0x741FC0). Follow-up on 2026-11-20: Ghidra's analysis of 1.0.0.3732 was added to the research ([GHIDRA.md](../maintainers/GHIDRA.md)), again with two independent runs per list. The 19 code IDs 2185, 2367, 2404, 2419, 2434, 2442, 2453, 2454, 2527, 2586, 2692, 2702, 2709, 3081, 3087, 3102, 3114, 3140 and 3147 changed meaning on 1.0.0.3663, mostly because a key the game passed by value is now passed by pointer in RCX; each has a successor (5665 to 5683), with the same address from both runs on 1.0.0.3663 and 1.0.0.3732. For 3081, 3087, 3102 and 3114 the new instruction reads a neighbouring global, which their descriptions say. `StringInfo::GetByRow_Body` (5684) is the function behind 112's jump and the successor of 3402. Four functions are new IDs: 5685 to 5688. Results only one run gave, or that the runs disagreed on, were left out. Later that day the leads only one run had given were run again by two blind runs with REA, Ghidra through its MCP server; six agreed and are new IDs (5691 to 5696), among them the `_isWild` read in `RegionInfo::ReadBinary` that Wyvern's pattern used. The runs disagreed on 5638's description, so it stays as it is. On 2026-11-21 the status page still showed the mods whose IDs changed meaning (170, 171, 1291, 2287) as "waiting for a CDAL update", though their successors (752, 753, 5629, 5630) have values; it now counts those addresses as "moved to a new CDAL ID". The same night two REA runs gave the 13 addresses Outfit Manager, Clear the Road and Loot Aura used without an ID (5697 to 5708, and 5711 at 3045 + 0x1D4). Still open: Wyvern's 1.0.0.2976 site (the runs disagreed), and three old addresses that are not instruction starts (Press Play and Random Boss inside an instruction, Enhanced Pets in padding).
- **Check that catches it now:** validate's same-address check, which stopped patch day before anything was committed. A slot signature that can reach a shared stub needs an `expect` on the function it reaches (see [PF-030](#pf-030-four-205-values-were-a-neighbouring-function-and-one-repair-left-a-mods-site)).
- **Lessons:** Check a new signature on every build with stored values (here 1.0.0.3576 too), not only the two it was written for. When two IDs share a value, compare each with its neighbours' moves: the one whose move matches theirs is right. A patch-day failure at validate leaves the build file in the worktree and needs a signature fix on main before a rerun, because patch day starts from origin/main.

### PF-032: Three authors asked to be left out of CDAL

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-19, at the authors' request.
- **Builds:** 1.0.0.3663, 1.0.0.3732
- **IDs:** 140, 147, 222, 592, 635, 722, 723, 724, 813, 815, 816, 818, 819, 820, 1003, 1004, 1005, 1018, 1019, 1021, 1022, 1023, 1025, 1028, 1070, 1071, 1072, 1074, 1075, 1078, 1088, 1100, 1121, 1122, 1123, 1132, 1157, 1213, 1217, 1236, 1238, 1239, 1249, 1250, 1253, 1262, 1263, 1292, 1541, 1542, 1543, 1544, 1545, 1546, 1547, 1548, 1549, 1550, 1551, 1552, 1603, 1604, 1620, 1621, 1622, 1623, 1624, 1629, 1630, 1631, 1632, 1633, 1634, 1635, 1664, 1892, 1893, 1894, 1895, 1901, 1919, 2234, 2245, 3156, 3373, 3415, 3416, 3417, 3418, 3449
- **What broke:** Three authors asked for their mods to be left out. CDAL had kept their downloaded files, scans and lab runs, a record and status row for each of their mods, their names in other mods' records, BSX recipes and examples built on their mods, and ID descriptions, signatures and address choices that came from their mods. Some IDs had no other evidence.
- **Root cause:** The opt-out only removed a mod's pages. Nothing removed what CDAL had learned from the mod, and the scan, lab and review kept using its files.
- **Fix or workaround:** `db/compat-opt-out.json` authors can carry `"scrub": true` (internal procedure in `docs/maintainers/NEXUS.md`). The sync then deletes their files and never downloads, scans or reviews their mods, the export leaves them out of every record, and no public page names them (the status page's **Excluded Authors by Request** box was removed on 2026-11-27). IDs that only their mods used were retired and searched for again from the game's code alone (English and Korean strings, two to four independent runs per ID): 47 are back on 1.0.0.3663 and 1.0.0.3732 (2222 and 2223 as the server-side twin of two look-alike functions), 31 stay retired (2161 repeats 1005). The IDs listed here were re-checked the same way: 86 agree with their stored values (1074 has a look-alike twin, now named in its description), 2234 keeps the value another mod uses, 1549 is retired, and 1631 and 1634 moved 0xA bytes to the site the runs found (their earlier-build values withdrawn).
- **Check that catches it now:** `validate` fails while any file in `db/compat` or `db/symbols` names an author with `scrub` set; `python/tests/test_tools.py` checks the prune and the record scrub; `python/tests/test_site.py` checks that no site page or `status.json` names them.
- **Lessons:** Keep what CDAL learns from a mod traceable to that mod, so it can be removed on request. Prefer evidence from the game's own code ([ID_FINDING.md](../agents/ID_FINDING.md)).

### PF-033: A mod hidden on Nexus stayed on the status page

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-19, by a user: Kaehotic Creations - Chromatic Character (Nexus 3810), an old version its author hid on 1 November 2026, was still on the status page. The same day the status site build failed on Camp Happens Enhanced (Nexus 4093), which is under moderation.
- **Builds:** every build
- **IDs:** none
- **What broke:** A mod hidden on Nexus, removed by Nexus or under moderation kept its status row. Separately, the site's date refresh stopped the whole build when Nexus answered 403 "File currently not available" for a mod under moderation.
- **Root cause:** Nexus's mod list leaves such mods out without saying so, and the mod watch only read the mods the list had, so their library entries and records never changed. The date refresh only knew Nexus's "Mod not available" answer.
- **Fix or workaround:** After a complete list, the mod watch asks Nexus for the status of each library mod the list didn't have and stores it; the export marks the `db/compat` record with `nexus_status`, and the status page leaves those mods out while keeping the record ([Mods Nexus no longer shows](../maintainers/STATUS_SITE.md#mods-nexus-no-longer-shows)). 3810 is marked by hand. The date refresh treats both 403 "not available" answers as an unavailable mod.
- **Check that catches it now:** `python/tests/test_tools.py` (`test_nexus_mods_hidden_or_removed_on_nexus_get_their_status`, `test_compat_export_marks_mods_nexus_no_longer_shows`) and `python/tests/test_site.py` (`test_mods_nexus_no_longer_shows_leave_the_status_page`, the moderated case in the date refresh test); `validate` rejects a malformed `nexus_status`.
- **Lessons:** A list from Nexus says what is published, not what was removed: check what went missing before trusting a record.

### PF-034: A port called done left the program the mod carries unported

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-19, from a mod author's port of a UI mod that ships a prebuilt core `.asi` from another project and loads it at start.
- **Builds:** every build
- **IDs:** none
- **What broke:** The agent ported the UI part and reported the mod as done. The core it carries still found its game addresses by its own patterns and pinned the game exe by hash, so it broke on the next game patch; the UI part fed it addresses, and its `DllMain` still loaded the core and did file work. Studio's Check passed, because it only read the UI part's source and only looked for the process check in `DllMain`.
- **Root cause:** The port scan and Check had no idea a mod can be two programs. Nothing listed a carried or loaded `.asi`/DLL, exe hash or version checks, or what `DllMain` actually calls, and nothing compared the agent's own "done" with what was left.
- **Fix or workaround:** The port scan (Python and Studio) lists carried and loaded programs, embedded binaries, exe hash and version pins and writes into another mod, under "Other programs and game-version checks". Studio's Map asks for each program's source and copies it into the work copy under `parts/`, so both are ported in one job ([PORTING.md, recipe 12](../agents/PORTING.md#recipe-12-a-mod-that-carries-or-loads-another-program)). Check reads `DllMain` and the functions it calls and names each forbidden call, fails on a loaded unported program or an exe pin, and shows **Fully ported** or **Partly ported** with what's left, including what the agent wrote in `cdal-port-handover.md`. Ship needs a tick before a partly ported mod is sent.
- **Check that catches it now:** `python/tests/test_tools.py` (`test_port_scan_finds_other_programs_and_exe_pins`), `python/tests/test_studio_parity.py` (the two-part fixture), and `cargo test -p cdal-studio-core` (`startup` tests, `the_verdict_and_whats_left`, `a_part_with_source_is_ported_in_the_same_job`, `a_parts_source_goes_into_parts`).
- **Lessons:** A port is only done when every program the mod runs is on CDAL. Read what `DllMain` calls, not only whether it checks the process, and don't take an agent's "done" without checking it.

### PF-035: Two item fields were a neighbouring field for several builds

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-20, by the game-code proof run: a blind run and an Opus review both found another offset than the stored one, and the game's own failure strings settled it.
- **Builds:** 1.0.0.3527, 1.0.0.3576, 1.0.0.3663, 1.0.0.3732
- **IDs:** 271, 272
- **What broke:** `ItemInfo::PriceList` (271) was stored as 0x190 on 1.0.0.3527 to 1.0.0.3732, but the game reads `_priceList` at 0x198 there; 0x190 is the field before it. `ItemInfo::ItemType` (272) was stored as 0x37 on 1.0.0.3732, but `_itemType` moved to 0x38 there; 0x37 is `_useDropSetTarget`. A mod or BSX script reading these fields got the wrong data on those builds.
- **Root cause:** Both signatures matched the shape of a field read (`lea rdx,[rsi+imm]` followed by the reader call), not the field itself. ItemInfo::ReadDefinition reads dozens of fields with the same instructions, so after a field was added, the pattern matched the neighbour.
- **Fix or workaround:** The stored values are fixed. Each ID now has a string signature ([String signatures](../reference/FORMAT.md#string-signatures)) that starts from the `lea` of its own failure message ("ItemInfo의 _priceList를 읽어들이는데 실패했다.", "ItemInfo의 _itemType를 읽어들이는데 실패했다."), steps back to the read just before it and checks its opcode with `expect`. It gives the right offset on every build from 1.0.0.3392 to 1.0.0.3732, the 3732 shift included, and replaces the signatures that only matched the shape of the read. Both IDs have a `game_code` record pointing at it.
- **Check that catches it now:** the game-code proof ([Proving an ID from game code](../agents/ID_FINDING.md#proving-an-id-from-game-code)): a blind run that finds another address than the stored one is reviewed instead of recorded.
- **Lessons:** A signature for a field in a long run of identical reads must tie to something unique to that field, such as its failure string. A pattern that only matches the shape of the read finds the neighbour after the layout grows.

### PF-036: A BSX hold did not carry over to the next game build

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-20, while checking BSX on 1.0.0.3732.
- **Builds:** 1.0.0.3663 (2.05), 1.0.0.3732
- **IDs:** 248, 765, 775, 776, 777
- **What broke:** 1.0.0.3663 held 13 BSX IDs without a value (`bsx_held`) because BSX was not checked on 2.05. Patch day for 1.0.0.3732 started a new build file, so the hold did not apply there: these five got values from their signatures and only eight stayed held. BSX turns a feature on when its IDs have values, so a feature that needed only these five could have run on contracts nobody had checked. The other held IDs happened to keep every BSX feature off.
- **Root cause:** The hold lived in one build file and depended on IDs staying without a value. Nothing made "BSX is checked here" a property of the build.
- **Fix or workaround:** The hold was replaced by a gate. A build file says `bsx_checked` once a game session or comparison checked BSX there; it is compiled as flags bit 3, `cdal_build_flags()` (C API 7) returns it, and BSX turns on no game event without it, unless `[BSX] UncheckedBuild=1` is set for a test. Every value is stored as for any other mod. See [BSX on a new build](../maintainers/MAINTAINING.md#bsx-on-a-new-build).
- **Check that catches it now:** a build without `bsx_checked` compiles without the flag (`test_bsx_checked_flag_follows_the_build_file` in `python/tests/test_build_gates.py`), `validate` refuses an empty `bsx_checked`, and the patch-day report's `### BSX` section says BSX stays off on the new build.
- **Lessons:** A safety switch must belong to the build, and default to off on a new one. Don't make it depend on data staying absent.

### PF-037: A sublevel lookup took its ordinal by pointer again on 2.05

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-11-20, while fixing the Lua definition-table reader for 2.05.
- **Builds:** 1.0.0.3663 (2.05), 1.0.0.3732
- **IDs:** 1625, 1628
- **What broke:** `SubLevelDefinition::GetByOrdinal` (1625) took a u32 in EDX from 1.0.0.3392 to 1.0.0.3576. On 2.05 it takes a pointer to a u16 in RCX again (as on 2976) and reads the 2.05 table layout. Its description still said EDX and listed only builds up to 3479, and 1628's description did not say what its caller passes on 2.05. A Lua `cdal.call` with the old contract would pass a number where the game reads a pointer.
- **Root cause:** The same change as [PF-006](#pf-006-table-lookups-changed-their-calling-convention), on a lookup PF-006 did not list. The signatures kept matching, so nothing flagged the description.
- **Fix or workaround:** Both descriptions give each build's contract, checked offline on 1.0.0.3576 and 1.0.0.3732 on 2026-11-20. The example `skill_cap_rule` reads the ordinal from EBX, which still holds it on 3732, and got a 3732 form ([PF-038](#pf-038-the-lua-byte-check-failed-scripts-that-had-a-working-alternative)).
- **Check that catches it now:** none automatic yet. The layout check (PF-001) compares offsets in prose, not calling registers; a check that compares the registers a description names with the code is still to do.
- **Lessons:** When one table lookup changes how it takes its key, check every lookup on that table manager, and every description that names a register.

### PF-038: The Lua byte check failed scripts that had a working alternative

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-20, running `lua-bytes` on 1.0.0.3732.
- **Builds:** 1.0.0.3732
- **IDs:** none
- **What broke:** `horse_display_limit` and `skill_cap_rule` failed `lua-bytes` on 1.0.0.3732, because the bytes at their IDs changed. After each got a 3732 form, the check still failed them: it treats a pattern that matched the previous build and misses now as broken, even when the script's new form matches at the same ID.
- **Root cause:** The check judged each pattern alone, not each ID a script patches.
- **Fix or workaround:** Both scripts try their forms in turn, and `lua-bytes` counts a missing pattern as broken only when no other pattern of the script matches at that ID. All 61 examples pass on 1.0.0.3732. Patch day now runs `lua-bytes` and lists failing scripts in its report.
- **Check that catches it now:** `lua-bytes` in the patch-day report's `### BSX` section.
- **Lessons:** Check a script the way it runs: by what it ends up installing, not by every alternative it carries.

### PF-039: Equip writes to the stack slot after its fifth argument

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-11-20, by the two-run prototype comparison of 1.0.0.3576 and 1.0.0.3732.
- **Builds:** 1.0.0.2976, 1.0.0.3392, 1.0.0.3460, 1.0.0.3479, 1.0.0.3504, 1.0.0.3551, 1.0.0.3576, 1.0.0.3663, 1.0.0.3732, 1.0.0.3840, 1.0.0.3850
- **IDs:** 34
- **What broke:** Nothing seen yet. `ClientEquipment::Equip` (34) was declared with five arguments, the fifth on the stack at entry `+0x28`. The game code also passes the address of entry `+0x30` (`[rbp+0x7F]` on post-2.06 builds) to a callee as a local scratch `int32_t*` out-value and reads it back across every tracked build (`0xA8E1EC` on 3576; `0xAC43CD` on 3732; `0xB0AE7B` on 3850). A hook that calls the original with five arguments may reserve only `0x28` bytes of outgoing stack, so the game can overwrite one of the hook's own locals. BSX's `EQUIP_AFTER` hook did exactly that kind of call; it ran in game on 3460 and 3576 without a visible fault.
- **Root cause:** The compiler reuses the caller's incoming 6th stack slot (`entry RSP+0x30`) for an uninitialized scratch `int32_t` local passed to a helper; neither game caller (`35`, `280`) populates `+0x30` before the call, though both allocate `0x30` bytes of outgoing stack space.
- **Fix or workaround:** Fixed on 2026-12-04: checked ID 34 across all 13 builds in `db/builds/` and updated `db/symbols/items.json` so ID 34 declares 6 arguments (`stack_argument_count: 2`, with sixth argument `reserved_scratch: u64` reserving entry `RSP+0x30`), all 13 `checked_builds`, and an explicit warning in its description. BSX calls the original with 6 arguments (`dummy_reserved = 0`), and hooks in C/C++ mods must do the same.
- **Check that catches it now:** `audit.overrun_stack_slots` and `audit.stack_slot_findings` inspect every `prototype.stack_argument_count` function whose body changed and flag entry-RSP stack slot accesses past `0x28 + 8 * stack_argument_count` (covered by `python/tests/test_prototypes.py`).
- **Lessons:** Compare every entry-RSP stack slot a function touches in its body with `prototype.stack_argument_count`, not only entry register reads and writes.
### PF-040: Code IDs that point inside an instruction

- **Status:** workaround
- **Kind:** value
- **Reported:** 2026-11-20, by the game-code proof run (anchor workers and an Opus review), then by the value audit's new check.
- **Builds:** 1.0.0.3663, 1.0.0.3732, 1.0.0.3840, 1.0.0.3850 (and earlier mod-sourced builds)
- **IDs:** 2135, 2196, 2259, 2297, 2411, 2412, 2433, 2562, 2563, 2578, 2720, 2726, 2751, 2759, 2777, 2778, 2782, 5098, 5612
- **What broke:** These `code` IDs land one or more bytes inside an instruction (for example the opcode byte after a REX prefix or an immediate/rel32 operand byte). Most came from a mod's byte pattern that patches an operand byte, so the mod works, but a CDAL mid hook at such an address cuts the instruction in two.
- **Root cause:** Address-only IDs taken from a mod's pattern kept the exact byte offset the mod patches. The value audit originally compared each code ID's instruction only when its masked body changed, so stable mid-instruction IDs never showed up until the `Inside an instruction` check was added.
- **Fix or workaround:** Workaround finalized on 2026-12-04: these 19 legacy IDs keep their exact operand addresses for existing byte-patch mods and cannot be safely used with CDAL `MidHook`. Re-audited all `code` IDs on `1.0.0.3850.exe` via `audit._View`: found all 18 original IDs plus `2777` (`pa::TrocTrMoveFieldAck::Slot2_Callee_Read` at `0xB802A6`, 1 byte inside `mov r9d, dword ptr [rip+disp32]`). Added the `"inside an instruction on purpose"` notice to `2777` so all 19 carry it verbatim.
- **Check that catches it now:** the value audit's **Inside an instruction** list (`inside_instruction`, covered by `python/tests/test_tools.py`), plus `test_mid_instruction_code_ids_document_purpose` in `python/tests/test_signature_guards.py` locking all 19 intentional mid-instruction IDs.
- **Lessons:** A code ID names an instruction start unless a legacy patch requires an internal operand byte, in which case the description must explicitly mark `"inside an instruction on purpose"` and warn against `MidHook`.

### PF-041: Descriptions that name another instruction than the address

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-11-20, by the game-code proof run: blind runs found another address for 83 IDs, an Opus review read both, and anchor workers flagged descriptions the code contradicts.
- **Builds:** 1.0.0.3663, 1.0.0.3732, 1.0.0.3840, 1.0.0.3850
- **IDs:** 33, 112, 125, 1040, 1049, 1080, 1330, 1331, 1994, 2122, 2124, 2226, 2227, 2258, 2267, 2269, 2279, 2280, 2475, 2538, 2539, 2560, 2566, 2699, 2781, 2919
- **What broke:** The value is the place mods use, but the description named another instruction or offset, so a reader (or an agent re-finding the ID) picked another address.
- **Root cause:** Address-only IDs from mods' patterns originally got generated descriptions from surrounding code, and build updates shifted frame offsets or thunk structures (for example `112` becoming a 41-byte wrapper on 2.06 and `2566` shifting from `[rbp+0x68]` to `[rbp+0x58]`).
- **Fix or workaround:** Fixed on 2026-12-04: after the 2026-11-21 rewrite (55 descriptions anchored) and 2026-11-24 resolution of `1994` and `2699` ([PF-048](#pf-048-a-blind-run-disagreed-with-29-stored-values)), disassembled all 26 listed IDs on `1.0.0.3850.exe` and updated the remaining drifted descriptions (`112` wrapper vs pre-2.06 thunk, `2566` `lea rcx, [rbp+0x58]` vs `[rbp+0x68]`, and `2699` `1.0.0.3850` compare context) so every description matches its stored instruction and function.
- **Check that catches it now:** the game-code proof ([Proving an ID from game code](../agents/ID_FINDING.md#proving-an-id-from-game-code)): a blind run that lands elsewhere stops the record, and the case is reviewed.
- **Lessons:** A description must name the exact instruction or wrapper at the stored address and be updated when a patch changes a local stack displacement or inlines/wraps a thunk.

### PF-042: Credits written in a form the credit parser can't read

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-21, by an outside read-only review of the `game_code` coverage (a report the maintainer shared).
- **Builds:** all
- **IDs:** 137, 138, 1338
- **What broke:** The references page listed three IDs as "not recorded yet" although their sources name the work they were checked with. 137 and 138 named `tkhquang/CrimsonDesertTools (MIT)` without a commit, and the parser only reads GitHub references that carry one. 1338 said "Offline Trinity pattern review", which no credit form matches.
- **Root cause:** The credit forms in [Who found an ID](../agents/ID_FINDING.md) are read by regular expressions in `sourcedb.helped_by()`. A source written in another form is read as no credit, silently.
- **Fix or workaround:** 137 and 138 now cite the commit 9964525 of tkhquang/CrimsonDesertTools with the file and line of the pattern (checked against that commit on 2026-11-21: `VisualEquipChange_P1_FullPrologue` at `CrimsonDesertCore/include/cdcore/anchors.hpp:336`, `DyeCopier_P1_FullPrologue` at `CrimsonDesertLiveTransmog/src/aob_resolver.hpp:1482`). 1338 says "Trinity (XeTrinityz) pattern on Nexus and its source, reviewed offline".
- **Check that catches it now:** `validate` refuses a signature source that names `owner/repo (licence)` without a commit (`test_a_github_source_with_a_licence_but_no_commit_is_refused`).
- **Lessons:** Write a credit in one of the forms ID_FINDING.md lists, and check the ID's credit on ids.md after adding it. A source that names a project without a form the parser reads shows as "not recorded yet".

### PF-043: A hook site moved inside a block whose instructions were reordered

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-21, by the status-page gap research: two runs disagreed on Wyvern and Blackstar Boost's 1.0.0.2976 hook 0x1517039.
- **Builds:** 1.0.0.2976 against 1.0.0.3576, 1.0.0.3663 and 1.0.0.3732
- **IDs:** 5696
- **What broke:** The mod hooked `mov rax,[rbx]` at the start of RegionInfo's one-byte `_isWild` read on 2976. On later builds the same read block starts with `lea rdx,[rdi+0x0D]`, and `mov rax,[rbx]` comes 4 bytes later. One run matched the same instruction (block start + 4), the other the same place in the block (its start, ID 5696), so the 2976 address stayed without an ID.
- **Root cause:** A site can be defined by its instruction or by its role. When the compiler reorders a block, the two give different addresses, and a hook placed at the old instruction would now run after the `lea`, with RDX already set.
- **Fix or workaround:** A third run on 2026-11-21 read all three builds. 0x1517039 is the jne target that starts the block on 2976, so 5696 now has 2976 value 0x1517039, and its description says what moved. A hook there runs before the whole read block on every build. No new ID was added.
- **Check that catches it now:** none automatic. Two runs that disagree record nothing, so the case comes back for review, as it did here.
- **Lessons:** Map an old hook site by its role (the block's start, the read, the call), not by the bytes of the instruction there. When the order of instructions changed, say in the description which one the ID is on each build.

### PF-044: Function IDs that are one function under two names

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-21, by the game-code backfill: an address list showed four pairs of IDs with the same stored address, two more turned up when the new check ran.
- **Builds:** 1.0.0.2976 to 1.0.0.3732
- **IDs:** 129, 459, 668, 720, 3123, 3127, 3168, 3362, 3782, 3786, 3798, 3799
- **What broke:** Nothing resolved wrongly, but six pairs of IDs pointed at one function each, and neither description said so: `UsableItem::ItemBank` (129) and `Inventory::GetBucketForItemRow` (459), `InteractionOwnership::CheckTakeOrSteal` (668) and `Wanted::CheckCrimeTarget` (720), `UIClassList::Remove` (3362) and the Outfit Manager site 3127, `Actor::IsInBattle` (3168) and the Outfit Manager site 3123, `ClientSelfQuestDialogActorComponent::HasSpeakingActor` (3782) and `IsSpeakingForActor` (3798), `QuestDialog::GetActorCategory` (3786) and `CommonQuestDialogActorComponent::GetEffectiveCategory` (3799). A mod author reading one name can't tell that a hook on the other hooks the same function, and two research areas named one function twice.
- **Root cause:** Research areas named functions on their own, and nothing compared the values of different IDs on the same build unless they had just moved together on patch day ("When two IDs got the same address" in MAINTAINING.md).
- **Fix or workaround:** A blind REA run on 1.0.0.3732 read all four reported pairs on 2026-11-21: each is one function, its start, and every stored value is right; 3123 and 3127 are `code` IDs on the first instruction. Each of the 12 descriptions now ends with "Same function as <name> (<id>)". No value changed. For mods: hook one of the two, never both.
- **Check that catches it now:** the tests (`sourcedb.unnamed_twins`, run on `db/` by `python/tests/test_found_by.py`, in CI) refuse a `function` ID whose address another active `function` or `code` ID has on any build, unless each description names the other's ID in parentheses ([FORMAT.md](../reference/FORMAT.md)).
- **Lessons:** Before naming a function, look for an ID that already has its address. When two names fit one function, keep both, say so in each, and prefer the description that gives the fuller contract (3798 over 3782, 3799 over 3786).

### PF-045: Blind runs that land next to the stored address

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-21, by the game-code backfill: 13 of 670 blind REA runs gave another address than the stored one.
- **Builds:** 1.0.0.3663 and 1.0.0.3732
- **IDs:** 1338, 3510, 3513, 3517, 3555, 3592, 3593, 3594, 3595, 3602, 3628, 3867, 4368
- **What broke:** Nothing in the database: each stored value is right. The blind runs, which get only an ID's name, kind and contract, answered with a neighbouring place, in three ways.
  - **An entry that is one jump into protected code.** The stored values of 1338 (`ClientEquipSlotActorComponent::RefreshEquippedItems`, vtable slot 22), 3517, 3555, 3592, 3593, 3594, 3595, 3602 and 3867 are each a single `jmp` into the game's protected code (on 1.0.0.3732, for example, 1338's 0xAB8FF0 jumps to 0x96949A0). The blind runs followed the jump and gave its target. Hooks and calls go through the entry, so CDAL stores the entry.
  - **The other way round.** For `SaveCatalogue::ChooseAutoSlot` (3510) and `AutoSave::QueueEligibleActors` (3513) CDAL stores the body in protected code, and the blind runs gave the stub that jumps to it (0x1A1AE60 to 0xB6B0EA0, 0x2F4B300 to 0xE5A06D0 on 1.0.0.3732).
  - **A caller instead of the function.** For `StatChangeRangeDataList::ReadBinary` (4368) the blind run gave 0x17A72F0 on 1.0.0.3732, an outer keyed container that reads a u32 key per entry and then calls the stored 0x17A74E0. The stored function reads the dword count and then each 0x30-byte record (`_rangeName`, `_maxStatRate` and the two passive-skill lists), as its description says. For `Actor::AcquireRiderBySeat` (3628) the blind run gave 0x19A4F40, a stub whose body calls the stored 0x19951A0. The stored function reads the rider key at component+0x48+4×seat after testing +0xEB, as its description says.
- **Root cause:** A blind run reads the decompiled body, and a protected function's body sits behind its entry jump. A name such as `...List::ReadBinary` doesn't say whether it is the container or the list inside it.
- **Fix or workaround:** The jump cases get their record from the stored address, with a `how` that names the jump and its other end. 3628 and 4368 get no record from these runs.
- **Check that catches it now:** the blind-run comparison asks `cdal_tools.disasm.entry_jump` whether one address is a single `jmp` to the other, in either direction, and reports such a run as "same function (entry jump)" instead of a disagreement. The caller case still shows as a disagreement and needs a disassembler, as rule 3 of [Proving an ID from game code](../agents/ID_FINDING.md#proving-an-id-from-game-code) says.
- **Lessons:** Tell blind runs that CDAL's address for a protected function is the one its callers reach, and say which side of the jump it is. For a `...List::ReadBinary` or a helper with a wrapper, check whether the function found is the one that does the work or one that calls it.

### PF-046: Hook records that are no place in the game

- **Status:** fixed
- **Kind:** other mod
- **Reported:** 2026-11-21, by the status-page gap research: the last addresses without an ID in three mods.
- **Builds:** 1.0.0.2976, 1.0.0.3576 and 1.0.0.3663 (the lab runs), checked against 1.0.0.3663 and 1.0.0.3732
- **IDs:** 1173
- **What broke:** Three in-game hook records count as "addresses without a CDAL ID" on the status page, but none of them is a place a mod needs. Two runs per mod read each mod's own file and the game code; one of them had only the mod's files.
  - **Press Play** (Nexus 834) hooks a fixed module offset, 0xBB07C0, with no pattern. On 1.0.0.2976 that is the imm32 inside `test dword ptr [rbx+0xC], 0x40000000`, so the 5-byte jump cut that instruction and the next one. The offset belongs to another game build.
  - **Random Boss Encounters - Endless Battles** (Nexus 2968) tries a fixed offset, 0x30E620, before it scans for its function. On 1.0.0.3576 it wrote its jump there, in the middle of `sub byte ptr [rcx], al`. The function it means is `ReferencedLockScope::AcquireMode0` (1173), which both runs found from the mod's prologue check and which has an ID on every build.
  - **Enhanced Pets - Hunting and Looting** (Nexus 3735) puts a 14-byte `jmp [rip]` relay at 0x24620, in the int3 padding after a function: a code cave, where any free bytes would do.
- **Root cause:** The lab records every jump a mod writes into the game. A fixed offset from another build, or a relay in free padding, is recorded like a real hook site, and the coverage count can't tell them apart.
- **Fix or workaround:** No ID was added. `db/compat-site-reviews.json` records the three: Press Play's offset and Enhanced Pets' relay are marked as no place in the game and left out of their address counts, and Random Boss Encounters' record counts as 1173. Mods: find places by pattern or through CDAL, never by a fixed offset, and keep relays in your own memory.
- **Check that catches it now:** none finds such a record by itself; the gap research reads each remaining address in the mod's own code. Once reviewed, the Nexus export applies `db/compat-site-reviews.json`, and `validate` refuses an entry that names an ID that isn't active or gives no reason ([FORMAT.md](../reference/FORMAT.md)).
- **Lessons:** Before an address without an ID becomes a request, check what the mod meant to hook there. A jump in the middle of an instruction, or in padding, is not a site.

### PF-047: Credit history that the records don't say in a readable form

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-21, by the history check of the 742 IDs whose credit showed as "not recorded yet" on the references page.
- **Builds:** none (the records in `db/symbols` and their git history)
- **IDs:** 139, 225, 1888, 3387, 5630, 5684
- **What broke:** An outside run read the git history and research docs of the 742 IDs and gave a verdict for each; CDAL then checked every verdict against the commit that added the ID. Three kinds of record kept the credit from being read:
  - **A mod named in free text.** `blizz3010/CrimsonDesertCoop STATS_ACCESS_PRIMARY` (139, no commit after the project name), `Trinity/Longer Days field-time pattern` (225), `Used by Shiryu Tatoo.` (no `(byte pattern ...)`): the mod is there, but the credit parser only reads the forms in [ID_FINDING.md](../agents/ID_FINDING.md#recording-who-found-an-id), so 146 such IDs showed as not recorded.
  - **A mod named in passing.** The run called some IDs "found from game code only" because their sources say so, while the description names a mod: "the place Horseback Weapon Placement hooked moved here" (5630), "the inspected Flight Freedom ASI" (1888), "the by-value worker KC - Live Character Editor calls" (3387). Marking those `found_by: cdal` would have hidden the mod.
  - **A repair under a new ID.** 19 IDs found with Ghidra on 1.0.0.3663 (5665-5684) are successors of IDs a mod helped find (5684 succeeds 3402). A repair keeps the credit, so they are not CDAL's alone either.
- **Root cause:** `found_by: cdal` is set by hand, and `validate` only refused it when the credit parser itself found a mod. Free-text names and predecessors were not looked at.
- **Fix or workaround:** 433 IDs whose history shows game code only got `found_by: cdal`. 145 got their mods in the `Used by <mod> (byte pattern ...)` form, with the commit that shows it. 64 were held back (the cases above, and IDs added for mods in #191, #198, #211, #356 and #436), and 100 stay not recorded: their sites came from the excluded authors' mods (PF-032), whose names stay out. `validate` now refuses `found_by: cdal` when the record names a mod from `db/compat` or a credited GitHub project (except "ID N (a site X uses)"), or when the ID is the successor of a mod-credited ID.
- **Check that catches it now:** `validate` (`names_known_mod` and the successor check in `python/cdal_tools/sourcedb.py`); tests in `python/tests/test_found_by.py`.
- **Lessons:** Write every credit in one of the readable forms when the ID is added. Before marking an older ID `found_by: cdal`, read the commit that added it, not only its sources: an ID added for a mod's port or recipe usually had its site named by that mod.

### PF-048: A blind run disagreed with 29 stored values

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-21, by the game-code backfill: an outside blind run (Gemini, with only each ID's name, kind and contract) gave another address than the stored one for 29 of 512 IDs on 1.0.0.3663 and 1.0.0.3732.
- **Builds:** 1.0.0.3663 and 1.0.0.3732, with 1.0.0.3527 and 1.0.0.3576 for comparison
- **IDs:** 1907, 1913, 1914, 1963, 1971, 1990, 1994, 2100, 2125, 2130, 2131, 2177, 2178, 2239, 2240, 2456, 2686, 2687, 2699, 2705, 2722, 2870, 2906, 2949, 3386, 3712, 4073, 4076, 5636, 5660
- **What broke:** Both addresses of each were read in a disassembler on 1.0.0.3732. Every stored address is an instruction start.
  - **Same function across a single jump** ([PF-045](#pf-045-blind-runs-that-land-next-to-the-stored-address)), 4: 3712 (the run gave the stub that jumps to the stored body), 4073, 4076 and 5636 (the run gave the body the stored entry jumps to).
  - **The stored value is right**, 10: 1913 is exactly `NormalMovementMethod` 1276 + 14 inside 1125, as its description says, and 1914 is that call's target; 2131, 2177, 2178, 2239 and 2240 sit at the same offset in their parent ID's function as on 1.0.0.3576; 2100 and 2130 are the mod's patch site in their parent function, where the run picked the next instruction; 1971 has the same size (0xEFE) on every build.
  - **The stored value is the mod's site, and the contract is too thin to pick one place**, 12: 1907, 2125, 2456, 2686, 2687, 2705, 2722, 2870, 2906, 2949, 3386 and 5660. The run found another place that fits the words (for 2906 and 2949, another callee of the same vtable slot; for 3386, a second copy of the same routine outside the protected code).
  - **The stored value looked wrong**, 2 (answered below): `DonationRecord::SendToCampList` (1963) writes message 0xB36 on 1.0.0.3527 and 1.0.0.3576, but its stored function on 1.0.0.3663 and 1.0.0.3732 never does; the run's function (0x2CE7B20 on 1.0.0.3732) writes it twice. `CurrentTargetChangedAck::SerializeAndSubmit` (1994, already in [PF-041](#pf-041-descriptions-that-name-another-instruction-than-the-address)) likewise never writes 0xA31, and the run's 0x2CF57C0 does.
  - **Found later**, 1: two blind REA runs on 2026-11-23 both gave another address than the stored one for 1990 (`ServerNormalInGameActor::DetachDependentReferences`). Read in the code on 1.0.0.3663 and 1.0.0.3732: theirs is the wrapper in vtable slot 9, whose first call is the stored function, the helper the description names. The stored value is right.
  - **Still open**, 1: 2699, the PF-041 case whose twin function the description names.
  - **Answered 2026-11-24**: message numbers change between game builds. A packet class's descriptor (the object its static initialiser stores the vtable in) holds its number at +0xC. On 1.0.0.3576 they are 0xB36 (1963) and 0xA31 (1994); on 1.0.0.3663 and 1.0.0.3732 they are 0xA4F and 0xB2B, and 0xB36 and 0xA31 belong to other messages there. The runs that searched for the old numbers found those. So 1963's stored value is right (it is the one function that writes 0xA4F), and 1994's was wrong: the one function that writes 0xB2B is another, at the offset the description gives. 1994 is repaired on both builds, and its old signature, which found the wrong function, is gone. The 12 thin contracts now name their exact instruction, from runs that agreed on it, and have anchor records. 2699 has no twin: the stored address is inside the function at 0xE99FC0 on 1.0.0.3576, at +0x13C, and the code before it grew by 12 bytes on 1.0.0.3663, so it is at +0x148 there and on 1.0.0.3732.
- **Root cause:** For most, a contract that names a role ("the threshold compare", "a function with three callers") instead of the exact instruction or a code anchor, so a blind run can't tell the place from its neighbours. For 1963, the 1.0.0.3663 value was taken without checking the message number it serializes.
- **Fix or workaround:** At first none of the 29 got a game-code record and no value changed. On 2026-11-24 1994 was repaired on 1.0.0.3663 and 1.0.0.3732, and the descriptions of the thin code IDs name their exact instruction. 2699 is settled too: its stored values were right.
- **Check that catches it now:** rule 3 of [Proving an ID from game code](../agents/ID_FINDING.md#proving-an-id-from-game-code): a blind run that finds another address records nothing, so these come back for review; `cdal_tools.disasm.entry_jump` sorts out the jump cases.
- **Lessons:** For a packet or message function, the contract should name its message number, and a repair should check it. A code ID's contract should name its exact instruction. A message number belongs to one build: read it from the class's descriptor on the build at hand, never carry it over from another.

### PF-049: Status page texts that didn't follow the data

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-22, by the maintainer, from the "Unknown: no byte patterns" hover on the status page.
- **Builds:** 1.0.0.3663 and 1.0.0.3732 (the page's lab and scan data)
- **IDs:** none
- **What broke:** Some page texts said the same thing for every mod, or carried numbers typed into the text, so they were wrong for part of the rows:
  - "the mod does not look for places in the game's code" on all 228 mods without byte patterns, while the mod lab saw 69 of them hook or patch the game's code, and 28 had never run in the lab.
  - "Not updated" gave both possible reasons for every such mod instead of the one recorded.
  - The legend said every mod not built on CDAL finds the game's code with byte patterns; CDAL reads byte patterns for 112 of 347 on 1.0.0.3732.
  - "often with up to 30 other mods ... 30 seconds": the lab's largest start on 1.0.0.3663 had 29 other mods.
  - The Game builds search example named ID 1009 next to WorldSystem's address, which is ID 1.
- **Root cause:** Texts were written from what was true when they were written, not filled from the records the page is built from.
- **Fix or workaround:** The hovers pick their variant from each mod's own records (lab runs, coverage, the recorded "not updated" reason). Every number in a page text is a placeholder filled at site build: lab numbers from the lab's runs on the newest build it ran on, the date colours from one constant the page script also uses, the search example from the newest build's data.
- **Check that catches it now:** `test_status_page_texts_follow_the_data` in `python/tests/test_site.py` refuses a digit typed into an English page text (only filter names and "1" singular forms are allowed), and checks each variant against the data.
- **Lessons:** A status page text says only what the data shows for that row. When a sentence would need a number or a claim that can change, fill it from the records, or split it into variants the records choose between.
### PF-050: An ID run used plain Ghidra instead of the REA MCP

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-21, while porting KC - UI EDITION: the behaviour spec of its compass core, which gave the first 1.0.0.3732 value of the minimap icon list, was written with Ghidra's headless scripts only.
- **Builds:** 1.0.0.3663, 1.0.0.3732
- **IDs:** 5712
- **What broke:** Nothing in the data. The project's rule is that ID research uses the REA MCP (its decompiler, reference and value-flow tools on the analysed build), with Ghidra scripts and `cdal_tools disasm` as helpers. The first run for `MiniMap::IconScratchList` (5712) used plain Ghidra, and an earlier batch had done the same (`tools\ghidra\query.ps1` only). The second run used REA, but it had read the first run's notes, so it was not blind to the values.
- **Root cause:** Nothing checked which tools a run used: a `game_code` record said how many runs agreed, not with what. The spec was written as a description of a mod's compiled file, and the address it found on the side was then treated as an ID run.
- **Fix or workaround:** The second run for 5712 was made with REA 6.9.0 (decompile, incoming references on all three fields, procedure references of the push helper) and found the same address on 1.0.0.3576, 1.0.0.3663 and 1.0.0.3732, with a signature that resolves to it alone on each. A third run, made blind with REA (given only the name, kind and contract, before any result was shared), found the same data, count and capacity on 1.0.0.3663 and 1.0.0.3732 from other instructions in the same helper; it is the second independent run in the record. `game_code` records now list `tools`, and `validate` requires a non-empty `game_code.tools` list from `TOOLS_REQUIRED_FROM` (5712) on so every ID names the tools used (maintainer AI research batches still use REA and list `rea`, while external contributors can list their own tools such as IDA, Ghidra, or x64dbg) ([Proving an ID from game code](../agents/ID_FINDING.md#proving-an-id-from-game-code)).
- **Check that catches it now:** `validate` (`_validate_game_code` in `python/cdal_tools/sourcedb.py`; `python/tests/test_game_code.py`, `test_new_ids_list_their_tools`).
- **Lessons:** Say which tools a run used, in the record, not only in the pull request. A run that has read another run's notes or values is a check of that run, not an independent one: give the second run only the name, kind and contract, as ID_FINDING.md rule 3 says, and start it before anyone shares the first run's results with it.

### PF-051: A function named as a SetText callee reads text

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-11-21, while porting KC - UI EDITION: its compass core calls ID 2510 to read a control's text.
- **Builds:** 1.0.0.3479, 1.0.0.3504, 1.0.0.3551, 1.0.0.3576, 1.0.0.3663, 1.0.0.3732, 1.0.0.3840, 1.0.0.3850
- **IDs:** 2510, 177, 6170
- **What broke:** `UiControl::SetText_Callee` (2510) got its name from its caller, `UiControl::SetText` (177). KC - UI EDITION's compass core, compiled for 1.0.0.3576, calls it as `fn(control, char* buf, int size)` and reads the text back from `buf` (its quest log diagnostics), so it behaves as a text getter/formatter. An author who trusts the name would call it to set text.
- **Root cause:** Address-only IDs from mods' patterns got generated names from the code around them ([PF-011](#pf-011-ids-that-named-the-wrong-thing), [PF-041](#pf-041-descriptions-that-name-another-instruction-than-the-address)), and 2510 had no prototype or disassembly check.
- **Fix or workaround:** Fixed on 2026-12-04: disassembled and inspected ID 2510 in Ghidra (`1.0.0.3850`, matching identically back through `1.0.0.3479`). Confirmed it is a `0x15B`-byte UI control helper `void __fastcall(void* control, char* out_buffer, uint32_t max_chars)` that appends UTF-8 control text via `api-ms-win-crt-string-l1-1-0.dll!strncat` into `out_buffer` and returns `void`. Added the full Win64 `prototype` and accurate description to ID 2510, and added accurately named sibling `UiControl::AppendTextUtf8` (`6170`, same address, RTTI + prologue signatures verified on `1.0.0.3479` through `1.0.0.3850`). Kept 2510's identifier unchanged for mod compatibility and cross-linked both IDs.
- **Check that catches it now:** Both 2510 and 6170 carry validated Win64 `prototype` metadata (`out-pointer out_buffer, u32 max_chars -> void`), which `cdal-tools` port scan checks against call sites.
- **Lessons:** Disassemble callee IDs imported from mod patterns before naming or typing them, and record `prototype` metadata when adding an accurately named replacement ID.

### PF-052: Lab runs on the newest build that the Works on column ignored

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-22, by the maintainer: after the mod lab ran 325 mods on 1.0.0.3732 overnight, the status page still showed "Unknown" for most of them, and "No game addresses" for mods the lab had never run.
- **Builds:** 1.0.0.3732 (the page's lab and scan data, checked 2026-11-22)
- **IDs:** none
- **What broke:** Two columns said less, or more, than the page's records knew:
  - **Works on** came only from byte patterns and CDAL IDs. 235 mods had nothing in their files to predict from (no byte patterns, or none matching a CDAL ID), so they stayed "Unknown", although the lab had started 212 of them on that build and each reached the world and kept running.
  - **CDAL ID coverage** said "No game addresses" and **Can use CDAL for** said "Hook manager, crash notes" for 11 mods the lab had never run, as if someone had looked.
- **Root cause:** The page treated "no address found" as "no address used" without asking whether anyone had looked, and kept the lab's result out of **Works on** on purpose, even for mods where it was the only evidence.
- **Fix or workaround:** First (#486) a mod with nothing to predict from (`site.NO_FORECAST`) showed **Ran in game** (status `ran`) on a build where the lab's deciding run reached the world. The maintainer then asked (2026-11-22) that **Works on** come from CDAL's data alone, so mods don't have to be run in game after every update: `ran` and the lab mark after the name are gone, and such a mod shows **Likely works** when every game place it was seen using on the build has a CDAL ID with an address there (`site.same_places`, check `same_places`), or a review says it uses no game code (check `no_code`). How a start went never changes the column. A mod whose every place has a CDAL ID with an address on the build but that wasn't seen using them there stays **Unknown**: on 1.0.0.3732 every place of those 30 mods had moved since they were seen, 19 of them two game versions back, so a mod with fixed addresses would now point at the wrong code. It turns **Likely works** (check `searches`) only when a review of its code says it finds its places itself, and the mod watch reviews such mods too. A mod with no address found and no lab result on any build shows **Not run yet** / **Not known yet** (coverage `unrun`, use `unknown`). Still open: the laptop's audit of why the lab saw no address for the other mods (the collector wrote nothing in 49 runs on 1.0.0.3732, byte patches the collector may not see, pattern forms the reader can't read, fixed addresses).
- **Check that catches it now:** `python/tests/test_site.py::test_no_byte_patterns_is_its_own_mark_and_filter` (places that all match CDAL's data make "Likely works"; a place without an ID, an ID without an address or a run with no places doesn't; no run makes "unrun") and `test_coverage_use_and_lab_columns_tooltips_status_json_and_counts` (how a start went moves no status).
- **Lessons:** "Nothing found" and "not looked yet" are different results; give each its own state, and let every source of evidence the page has reach the column a reader looks at.



### PF-053: "No game addresses" for mods that use the game's code

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-22, by the maintainer: the status page said "No game addresses / Hook manager, crash notes" for 132 mods, and he didn't believe it.
- **Builds:** 1.0.0.3732 (the page's data and the mod library, checked 2026-11-22)
- **IDs:** none
- **What broke:** An audit of the 132 mods (their files and every lab run, read-only) found 28 that work through DirectX, input, Windows or game files only, 6 that edit game data they find in memory, 7 with no code file to judge, and 91 that do use the game's code, which the page couldn't see:
  - Most mods had no forecast because the mod scan read byte patterns only in spaced text (`48 8B 05 ?? ??`). Patterns kept as hex with no spaces, as backslash-x escapes or as a byte array with a mask string (`xxx????xx`) were not read at all. 16 of the 132 keep their patterns in such a form; the new reader reads and matches 4 of them against the game's code, and the rest keep raw arrays with a mask of x only, or patterns the reader can't tell from other bytes.
  - 10 mods have byte patterns, none of which finds its place on 1.0.0.3732. Coverage counted only addresses found, so they showed "No game addresses", and the lab left them out of its batches as not updated.
  - 17 mods got a new file after the lab batch picked its mods. The library pruned the old file and the export read only the current file's runs, so the addresses their earlier runs recorded (Easy Parry and Evade, Gilded Compass, Focused Shot Auto Marking, Fast Smooth Flight) went to 0.
  - 4 mods whose code is a DLL with a loader's name (an ESP's `dxgi.dll`, a console enabler's `xinput1_4.dll`, `winmm.dll`, `version.dll`) were never run: the library marked them as the mod's own code, but the lab left out every loader-named DLL.
  - 25 mods check the exe's hash or version and refuse other builds, at fixed addresses; 8 find functions through class tables, 6 patch bytes (in a batch the collector can't tell whose a changed byte is), 3 build their patterns while running, and 10 act only after a key press or another way.
- **Root cause:** "No game address found" was shown as "uses no game address". The reader knew one pattern form, coverage ignored patterns that missed, and lab results were tied to one file id and one file kind.
- **Fix or workaround:** The mod scan and Studio's `inspect` read hex with no spaces (10+ tokens of which a quarter are common x64 opcode bytes, or with a `??`; no run of 7 equal bytes, not a hash), backslash-x escapes and byte arrays with a mask string, all with at least 6 tokens and 4 fixed bytes of 4 values. On the whole library the no-space form went from 81% of its patterns matching no game build to unmatched ones left almost only in tables that hold patterns for several builds. A mod whose patterns all miss shows **Places not found** / **Not known yet** (coverage `unfound`). A new file keeps the places the newest run of an older file saw (`older_file`) until it has run in the world. The lab runs a mod's own loader-named DLL (alone, as it replaces a file). A mod with no byte patterns is **Not updated** for fixed addresses only when the lab saw it hook at least 2 places on an older build whose addresses its file holds, the CDAL IDs there moved since, and a run of its current file on the new build reached the world and hooked nothing. Numbers in a file that equal some CDAL address are not used on their own: that test matched 77 of 123 ordinary Windows and DirectX DLLs. `cdal request` dropped a mod's byte patch made before the collector's first scan as the game's own ("early"), so the export now reads the collector's own file for runs of a mod alone: an unowned patch that solo runs of other mods on the build never held, outside the protector's section, counts as the mod's (`compat.raw_patches`, `compat.common_patches`). Run alone on 1.0.0.3732, Sailing Tweaks patches 1 byte and I Ain't No Blacksmith 4; Always Blinding Flash Vision, Healthbar always on, InstantInteract and Super Axiom Force changed nothing in 30 seconds in the world. Byte patches in group runs stay unattributed: such a mod needs a run alone. What the audit found by reading each mod's code is recorded in `db/compat-code-reviews.json`, one entry per mod with the file it was read on, whether it uses the game's code and how: the page then shows **Uses game code** (hover: how, for example fixed addresses for one game version) or **No game code** (hover: what it does instead) instead of **No game addresses**. A new upload drops the entry until the new file is read ([FORMAT.md](../reference/FORMAT.md)). For a mod the review says holds fixed addresses (22 on 1.0.0.3732, checked 2026-11-22), the export now matches those numbers to CDAL IDs only when they are version-specific and cluster on one build (`compat.pinned_sites`: at least 5, 3 times as many as on any other build, and one per 100 KB of code), so chance matches in big files, which made the plain number test useless, don't count. Measured against 126 Windows, DirectX and bundled game DLLs on the laptop: at 3 places 7 of them passed (ntdll with 15 in 2.4 MB), at these thresholds none does, and 5 of the 25 mods reviewed as fixed are pinned. Later the same day the maintainer asked that the list show only mods CDAL can help with: a mod with no address found and no review now says **Not checked yet** / **Not known yet**, not **No game addresses** / **Hook manager, crash notes**; a mod that reads or changes game values in memory shows **Uses game data** with **Works on** unknown (those values can move in an update), not **Likely works**; and only **No game code** mods are hidden behind **Show mods without game code**, while mods without CDAL IDs that CDAL can help (site pack, IDs to request, not judged yet) show by default.
- **Check that catches it now:** `validate` refuses a code review with an unknown `how`, a `how` that doesn't match `uses_game_code`, two entries for one mod, or an address or byte pattern in its evidence, and `python/tests/test_site.py::test_code_review_splits_no_game_addresses` checks that a review shows on the page and drops after a new upload. `python/tests/test_pattern_forms.py` (the shared fixture `studio/tests/pattern_forms.json`, which `studio/core/src/inspect.rs::binary_patterns_match_the_python_reader` reads too; patterns that all miss make `unfound`; a new file keeps an older file's places; fixed addresses need the mod's own hook sites and a clean run on the build; a solo run owns the byte patches other solo runs don't have).
- **Lessons:** Say what was found and how, never more. Before a heuristic gives a verdict, run it on files that can't match (ordinary DLLs) and measure how often it fires.

### PF-054: Other game versions' patterns made working mods look broken

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-22, by the laptop's re-export after PF-053: the library rescanned with the new pattern reader would have published "Likely broken" or "Not updated" for mods the mod lab had just run on 1.0.0.3732, which reached the world.
- **Builds:** 1.0.0.3732 (the mod library, rescanned 2026-11-22)
- **IDs:** none
- **What broke:** The reader from PF-053 also reads hex with no spaces, backslash-x escapes and byte arrays with a mask. Mods keep tables of those for several game versions, and every other version's entry found nothing on 1.0.0.3732 and counted as a pattern not found. CD Friendly HUD went from Likely works to Likely broken (150 of 184 not found), and Horseback Weapon Placement, InstantInteract and Locked Items Only in the Radial Menu went to Not updated, while the lab ran each on that build to the world.
- **Root cause:** A pattern that finds nothing was taken as a broken pattern in every form. For spaced text, the form mods keep for the version they run on, that holds; for the other forms it doesn't.
- **Fix or workaround:** `request.pattern_sites` counts a pattern in the other forms only when it finds its place on the scanned build (`request.spaced_patterns` names the spaced ones, which count either way). The export that caught it was not published.
- **Check that catches it now:** `python/tests/test_pattern_forms.py::test_other_forms_count_only_when_they_find_their_place`. The mod watch also no longer merges a Nexus mod list update by itself when, with no new game build, it turns more than 3 mods broken, not updated or places not found, or any mod the lab ran to the world on that build (`cdal site-flips`, `python/tests/test_status_flips.py`): run on the export that published this (#489), it holds it, naming 18 mods.
- **Lessons:** Rescan and compare the page's counts against the last export before publishing a reader change: a mod the lab just ran that turns broken is a reader bug until shown otherwise.

### PF-055: What the mods' own logs said was thrown away

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-22, by the maintainer: "so many mods has nothing still" (100 of 349 mods not built on CDAL showed No game addresses on 1.0.0.3732 after PF-053 and PF-054).
- **Builds:** 1.0.0.3732 (lab runs and the logs the mods left in the game folder, checked 2026-11-22)
- **IDs:** none
- **What broke:** Many of those mods do use the game, and say so in their own logs, which the lab left in `bin64` and never read. Classic HUD Continued logs the six game addresses it writes zoom values to (`PLAN[0] RVA0x7187998 ...`): game data, which the collector doesn't compare. CrimsonSHARP logs the import it redirects. Mods pinned to one game build log why they did nothing ("Unsupported game build", "executable hash differs", "fingerprint mismatch"), so the lab saw no hook and the page said No game addresses, not Not updated.
- **Root cause:** The lab kept only the collector's file, `cdal.dll`'s `hooks.log` and message boxes; a mod's own log was nobody's evidence.
- **Fix or workaround:** `mod-lab.ps1` copies the `.log` and `.txt` files changed under `bin64` during a run (not `CDAL\`) into the run's `modlogs\`. The export reads those named after the mod's own files: a line refusing the build makes the mod Not updated when the run saw it place nothing (`compat.mod_log_said`, reported as "it said so"), and otherwise the addresses the log names with an `RVA`, `rva=` or `exe+` label count as its addresses (`compat.mod_log_sites`, `how` `log`). Runs from before this need a lab rerun to have logs.
- **Check that catches it now:** `python/tests/test_pattern_forms.py::test_the_addresses_a_mods_own_log_names_count` and `test_a_mod_whose_own_log_refuses_the_build_is_not_updated`.
- **Lessons:** Before a page says a mod does nothing, read everything the mod itself wrote during the run.

### PF-056: An old build's addresses were matched against the new build's IDs

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-23, found while adding the places read from mods' code.
- **Builds:** 1.0.0.3732 (checked 2026-11-23)
- **IDs:** none
- **What broke:** Quick Catch keeps fixed addresses for 1.0.0.3663. The export matched them to IDs on 1.0.0.3663, but its refresh then looked the same numbers up among the 1.0.0.3732 addresses, where they can name an unrelated ID. The same tool checks had a second trap: a byte check whose reader returned no bytes passed on every mod, because comparing nothing with anything succeeds.
- **Root cause:** `compat.refresh_ids` used the scan's build for every address in a mod's record. An address read from a mod's code belongs to the build the mod was written for.
- **Fix or workaround:** Such a site carries its `build`, and `refresh_ids` matches it there.
- **Check that catches it now:** `python/tests/test_site.py::test_reviewed_places_decide_works_on`.
- **Lessons:** Keep the build with every address. A check must fail on an empty read and pass on a known match: run it once on a place you know before you trust it.

### PF-057: Two rescans in one clock tick counted as one

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-23, by a full local test run: `test_nexus_library` failed once (`assert 0 == 1`), then passed alone and in CI.
- **Builds:** none (the mod scan)
- **IDs:** none
- **What broke:** A forced rescan sometimes scanned nothing. Under load the test failed once in 60 runs.
- **Root cause:** A rescan marks each file it scanned with the time it started, taken as unique. The Windows clock steps by up to 16 ms, so a rescan started within one step of the previous one had the same marker and skipped every file as already scanned.
- **Fix or workaround:** The marker has a random part after the time.
- **Check that catches it now:** `python/tests/test_tools.py::test_nexus_library` runs two rescans with a stopped clock.
- **Lessons:** A time is not a unique ID. When a test fails once, run it many times under load before calling it a fluke.

### PF-058: Addresses from older lab runs counted as the new build's

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-23, while applying an ID round: two blind runs said 12 places were existing IDs, but the address matched the ID's 1.0.0.3663 value instead of its 1.0.0.3732 value.
- **Builds:** 1.0.0.3732 (checked 2026-11-23)
- **IDs:** 5864, 5887
- **What broke:** A mod whose new file the lab hasn't run keeps the places an older file was seen using. Those came from runs on 1.0.0.3663 (73 of 125) and 1.0.0.2976 (12), but the export and the open-place lists took them as 1.0.0.3732 addresses. They showed as places without an ID (71 of 222 open places; only 151 are real), and an ID round searched for them: 5864 and 5887 exist because of it. Both are real places in the game with signatures that resolve alone on both builds, but no mod is known to use them, and their descriptions said otherwise. 3 site reviews rejected such addresses on 1.0.0.3732.
- **Root cause:** The same as [PF-056](#pf-056-an-old-builds-addresses-were-matched-against-the-new-builds-ids): an address was stored without its build. That fix covered fixed and reviewed addresses, not the ones kept from an older file's run.
- **Fix or workaround:** Those addresses carry the run's build, and are matched against that build's IDs. The two descriptions say what happened; the 3 reviews are gone.
- **Check that catches it now:** `python/tests/test_pattern_forms.py::test_a_new_file_keeps_the_places_an_older_file_was_seen_using`.
- **Lessons:** When a fix says "keep the build with every address", look for every place that stores one. Before a research round, compare its addresses with the stored values of other builds: an exact match is an old address.

### PF-059: Finished work waited for hours with nothing to wake it

- **Status:** workaround
- **Kind:** process
- **Reported:** 2026-11-23, by the maintainer asking "status?": two research rounds had been done for hours.
- **Builds:** none
- **IDs:** none
- **What broke:** Research jobs run detached and survive a restart of the agent session that started them; the background watcher that would have woken the session does not. Two rounds were finished at 16:21 and 17:56 and nobody processed them until 20:36. The second was also almost worthless: its search tool pointed at a folder that no longer existed, and it was chained without one test. On the same day the Nexus mod list pull request conflicted with main and the mod watch tried to merge it every half hour without rebuilding it.
- **Root cause:** Work that needs another step afterwards had only a process tied to one session to start that step, and a state that can't clear by itself (a conflict) was only retried.
- **Fix or workaround:** A round's scheduler writes `ALL_DONE.txt` in its folder, and every session checks the round folders when it starts or is woken. A search tool is run on one known ID before a round starts. The mod watch rebuilds its pull request on a conflict, and closes it when main already has its pages.
- **Check that catches it now:** none automatic for the rounds; the mod watch logs "conflicts with main; rebuilding it".
- **Lessons:** Don't rely on a watcher that dies with the session. Retry only what can change by itself.

### PF-060: A mod was credited with another mod's places

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-24, when four readings of Super Axiom Force's code contradicted the lab record the page showed.
- **Builds:** 1.0.0.3732 (checked 2026-11-24)
- **IDs:** none
- **What broke:** The page said Super Axiom Force likely works because it uses 8 places with CDAL IDs. Its own runs on 1.0.0.3732 recorded none. The 8 came from a run of another mod whose `with` named it, and the places of a run belong to that run's mod. Of 350 mods this changed one mark.
- **Root cause:** `site.lab_runs` adds the runs that name a mod in `with`, which is right for whether a start went well; `same_places` then read the places in them as the mod's own.
- **Fix or workaround:** `same_places` gets the mod's own runs only.
- **Check that catches it now:** `python/tests/test_site.py::test_a_companion_run_gives_no_places`.
- **Lessons:** A record gathered for one question (did the start go well) can't answer another (which places does the mod use) without checking whose it is. When two kinds of evidence disagree, find out why before picking one.

### PF-061: A pattern that matches several times read as missing

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-24, by the maintainer asking whether the mods with no known places can be solved.
- **Builds:** 1.0.0.3732 (checked 2026-11-24)
- **IDs:** 1
- **What broke:** The scan takes a pattern as found only when it matches once. Mods keep patterns that match many times because every match loads the same global: one of Boss Reinforcements and Greymanes Assemble matches 15 times, and all 15 load `WorldSystem::sInstance` (1). Both were uploaded on 2026-11-23 for the newest game, and the page said Not updated, because "none of its byte patterns finds its place". Over the library 48 such patterns in 17 mods read as not found; 33 of them lead to a CDAL ID.
- **Root cause:** "Not unique" was counted like "not there".
- **Fix or workaround:** A pattern with one RIP-relative load whose matches all load the same address has found that address (`request.same_target`). A mod is Not updated for its patterns only when none of them matches anything; one that matches several times, at different addresses, says nothing (`several` in the scan).
- **Check that catches it now:** `python/tests/test_pattern_forms.py::test_matches_that_all_load_one_address_found_it`.
- **Lessons:** Zero matches and many matches are different facts; count them apart.

### PF-062: A pattern scan that found nothing outranked a reading of the mod's code

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-24, by the maintainer asking whether the mods with no known places can be solved.
- **Builds:** 1.0.0.3732 (checked 2026-11-24)
- **IDs:** none
- **What broke:** The page said Not updated for a mod whose stored patterns the scan could not find, even where two readings of its code had followed the places it really uses on that build. The scan sees some of a mod's patterns (Pywel Wardrobe keeps most of its signatures in a form the scan does not read), so a stale fallback among them spoke for the whole mod.
- **Root cause:** `site.py` asked the review only when the scan gave no forecast, and "none found" counts as a forecast.
- **Fix or workaround:** On a build where the scan found none or less than half of the patterns and a review of the same file followed the places, the review decides.
- **Check that catches it now:** `python/tests/test_site.py::test_reviewed_places_decide_works_on`.
- **Lessons:** Failing to see something is weaker evidence than having followed it.

### PF-063: A mod file gone from the PC wiped its scan

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-24, by the export after a rescan of the library.
- **Builds:** 1.0.0.3732 (checked 2026-11-24)
- **IDs:** none
- **What broke:** Two current mod files were listed as downloaded but no longer on the PC. The rescan replaced their scans with an error, and the export then dropped one mod's IDs and addresses. It was seen before the export was published.
- **Root cause:** `scan_library` stored every failed read over the scan it had, although the file had not changed.
- **Fix or workaround:** A missing file keeps the scan of the same files; the problem is still reported.
- **Check that catches it now:** the missing-file step in `python/tests/test_tools.py::test_nexus_library`.
- **Lessons:** Not being able to look is not a result. After a rescan, compare each record with the one before: nothing a record knew may disappear without a reason.

### PF-064: A busy PC turned a test script off

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-24, by CI on a pull request that changed only data (`bsx_lua_integration` failed, then passed on a rerun).
- **Builds:** none
- **IDs:** none
- **What broke:** The test checks that a Lua script got its three key events, and the script had gone off. The same run on an idle PC passes. With 3 busy processes per core it failed in 13 and 33 of 40 runs in two tries, and every failed run's log says `callback time limit exceeded`; of 15 runs on an idle PC none failed.
- **Root cause:** The test gave all its scripts `TimeBudgetMs=20`, so that its endless script stops soon. The limit is wall time, so a callback that only waits for the processor runs into it too. The CI runner shares a PC with other work.
- **Fix or workaround:** The test uses the largest limit (2000 ms), which its endless script still hits; 40 of 40 runs with the same load pass. On a failure it prints the log, which was lost with the runner's next build.
- **Check that catches it now:** `bsx_lua_integration` itself: its first key callback now stalls for 100 ms, which fails every time under the old limit.
- **Lessons:** A test that isn't about a time limit must not run near one. A script's `TimeBudgetMs` is wall time: on a slow PC a small value turns off scripts that are fine.

### PF-065: Studio said "sign in to GitHub" for every sign-in problem

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-24, by a beta tester whose **Settings > Update from GitHub** kept saying to install the GitHub CLI and run `gh auth login`, after they had done both (in an MSYS2 shell first, then the Windows CLI in PowerShell).
- **Builds:** none
- **IDs:** none
- **What broke:** Studio showed the same message whenever it had no token, whatever the reason, so the tester couldn't tell what was still wrong. They sorted it out themselves.
- **Root cause:** `ids_update::token()` ran `gh` from the PATH Studio started with and dropped why it failed. A CLI installed while Studio is open isn't on that PATH until Studio restarts, a `gh` that runs only inside MSYS2, WSL or Git Bash never is, and a CLI that isn't signed in gave the same answer as no CLI.
- **Fix or workaround:** Studio looks for `gh.exe` on its own PATH, on the PATH Windows has now (from the registry) and in the CLI's install folders, and the error names the cause: no CLI found, the CLI at a given path not signed in (with gh's own words), a sign-in GitHub didn't accept, or the account by name that wasn't invited, with the invitations link. The **GitHub CLI** check on **Set up** uses the same search. From CDAL 0.8.0 (Public Preview), catalog updates work anonymously without an invite and only suggest `gh auth login` when GitHub rate-limits requests.
- **Check that catches it now:** `ids_update::tests::a_refusal_names_its_real_cause` and the two tests beside it in `studio/core/src/ids_update.rs`.
- **Lessons:** An error that tells the reader what to do must come from the cause, not from the step that noticed it. A program that finds tools on the PATH should know the PATH it has may be older than the PC's.

### PF-066: The port scan missed new patterns and counted code the CDAL build leaves out

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-24, by a beta author whose CDAL build of KC - UI EDITION showed addresses "not in CDAL yet" and twice the hook calls in CDAL Studio.
- **Builds:** 1.0.0.3732 (checked 2026-11-24)
- **IDs:** 381, 5845, 6068
- **What broke:** One source tree builds the mod with and without CDAL (`/DKC_CDAL`). Studio's Port page and `port-scan` counted the patterns and MinHook calls of the `#ifndef KC_CDAL` code as still to port, while missing the three game places added after the port: the patterns were in `.inc` files (`tracker.inc`, `dmgdir.inc`), written as hex without spaces (`"48895C2410...????????"`), and the hit handler (381) was hooked with MinHook. The author had scanned a folder that held the source twice, so every hook call counted twice (254 instead of 127).
- **Root cause:** The scan read a fixed list of file types without `.inc`, took a pattern only with spaces between the bytes, read every line whatever `#if` block it was in, and read each copy of a file as more of the mod.
- **Fix or workaround:** The scan reads `.inc` (and `.ixx`, `.cppm`, `.tpp`) files, and hex without spaces when it has a `??` wildcard or CDAL has its bytes (so hashes and keys stay out). In C, C++ and C# files it leaves out `#if 0` blocks and the blocks a CDAL build switch (`KC_CDAL`, `USE_CDAL`, `WITH_CDAL`, `CDAL`: a name ending in `_CDAL`) leaves out, and reads a file that is an exact copy of another once. The report's **Code the scan left out** lists both, and Studio's Port page says how many. CDAL's own macros (`CDAL_SHARED`, `CDAL_HAS_HOOKS`) are not switches, and an `#ifndef` followed by its `#define` is an include guard.
- **Check that catches it now:** `python/tests/test_tools.py::test_port_scan_reads_the_cdal_build` and `test_port_scan_condition`, Studio's `scan::tests` with the same table, and `python/tests/test_studio_parity.py`, which scans the same mod with both tools.
- **Lessons:** A mod that builds both ways is ported when its CDAL build is: read the code that build compiles. A count that doubles when the folder does is counting files, not the mod. ID 5845's description ("distance-key helper") differs from what the mod uses it for (a world-to-screen projection): check the description before the author moves to it.

### PF-067: Two readings agreed on an address the mod doesn't use

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-25, by checking readings of 27 mods against the lab's records.
- **Builds:** 1.0.0.3479, 1.0.0.3663, 1.0.0.3732 (checked 2026-11-25)
- **IDs:** 6048, 6049
- **What broke:** Two blind readings of Summon Your Horse agreed on an RVA; the lab had seen its hook at exactly four times that. Earlier readings of Companion Abyss Gear Unlock had the same: four places were recorded, two of them a quarter of the real ones. Both landed in the middle of an instruction, and two IDs (6048, 6049) were made for what stood there.
- **Root cause:** The decompiler showed the module base as an `int` pointer, so `base + n` means `4 * n` bytes. Both readers used the same decompiler and copied `n`: they were blind to each other, but not independent of the tool.
- **Fix or workaround:** The two places are gone and the two IDs are retired. The export drops a place of a fixed-address mod when the mod's files don't hold its number but hold two, four or eight times it (`compat.scaled_rvas`).
- **Check that catches it now:** `python/tests/test_site.py::test_a_number_the_decompiler_scaled_is_no_place_of_the_mod`.
- **Lessons:** Agreement says two readers saw the same thing, not that it is right. Check each number a reading gives against the file's bytes and, where there is one, the lab's record. A fixed address in the middle of an instruction is a sign of a misreading first.

### PF-068: Co-save load slot wiped when RootTitle::Tick ran after SaveGame::LoadSlot

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-11-24, while testing BSX CoSave live on 1.0.0.3732 after `1.0.0.3576` logs showed loads queueing cleanly and then vanishing before `SAVE_LOADED`.
- **Builds:** 1.0.0.3576, 1.0.0.3732 (checked 2026-11-24)
- **IDs:** 37, 41
- **What broke:** During auto-load / initial load, `CoSave` witnessed `SaveGame::LoadSlot` (41) and logged `CoSave: queued local load slot100`, then received `BSX_EVENT_TITLE_SCREEN` from `RootTitle::Tick` (37) about 8 ms later. CoSave's title handler unconditionally cleared `queued_`, discarding the load token before `ReadFiles` and `SAVE_LOADED` arrived.
- **Root cause:** `RootTitle::Tick` (37) continues ticking for at least one frame after `SaveGame::LoadSlot` (41) begins tearing down the title menu to start the load, so `BSX_EVENT_TITLE_SCREEN` overlaps an in-flight initial load rather than only firing when returning to the title screen from a loaded world.
- **Fix or workaround:** `CoSave` now treats `BSX_EVENT_TITLE_SCREEN` as a reset only when a session or slot is already established (`active_`, `world_`, or `saved_generation_`); a queued cold load is preserved (`bsx/src/cosave.cpp`). Live runs on 1.0.0.3732 now complete `queued local load slot100` -> `read slot100` and restore Fight Tally's per-save counts.
- **Check that catches it now:** `bsx_cosave_tests` (`bsx/tests/test_cosave.cpp`: `BSX_EVENT_TITLE_SCREEN` while a load is queued) and live `tools/bsx-lab.ps1 -LogDriven` runs on 1.0.0.3732.
- **Lessons:** Title-screen ticks can trail the load call they triggered. Distinguish returning from an established world from cold-boot title ticks overlapping a freshly queued load.

### PF-069: After-call thunks clobbered LTCG caller-reused volatile registers

- **Status:** fixed
- **Kind:** hook
- **Reported:** 2026-11-24, during the first in-game test of `wind_result` (`after = true` `cdal.rule`) on 1.0.0.3732: the game crashed within 0.2 s at `exe+0x41471B0` (`Weather::GetRainIntensity`) reading `0xFFFFFFFFFFFFFFFF`.
- **Builds:** 1.0.0.3732 (checked 2026-11-24; applies to all builds)
- **IDs:** 141, 142, 143
- **What broke:** Installing `wind_result` on `Weather::GetDustIntensity` (143), even paused (`enabled = false`), crashed immediately on the `FRAME` thread at the entry of `Weather::GetRainIntensity` (141, `mov rdx, [rcx+0x60]`).
- **Root cause:** `CrimsonDesert.exe` is built with MSVC LTCG: at caller `exe+0x004E5800..0x004E5822`, the compiler kept `WeatherState*` in `r11` and `rcx`, called `Weather::GetDustIntensity` (143) (a small leaf getter that never writes `rcx` or `r11`) and then immediately called `Weather::GetRainIntensity` (141) without reloading `rcx` and `Weather::GetSnowIntensity` (142) after `mov rcx, r11`. `build_after_thunk` (`bsx/lua/rules.cpp`) saved `rax`/`xmm0` across `bsx_rules_after_return` and `rcx..r9`/`xmm0..3` for `after_entry`, but left `bsx_rules_copy_stack`, `bsx_rules_after_entry`, and `bsx_rules_after_return` free to clobber caller-reused volatile registers (`rax`, `rcx`, `rdx`, `r8`–`r11`, `xmm1`–`xmm5`, `rflags`).
- **Fix or workaround:** `build_after_thunk` now preserves `rax`, `r10`, `r11`, `xmm4`, `xmm5` across `bsx_rules_copy_stack`/`bsx_rules_after_entry`, invokes `*next_slot` indirectly via `[rsp+ex_target]`, and preserves post-call `rcx`, `rdx`, `r8`–`r11`, `xmm1`–`xmm5`, and `rflags` around `bsx_rules_after_return` (`after_thunk_size = 768`, `after_marker_ready = 165`). Verified live on 1.0.0.3732 both paused and active (`matching returns > 0`).
- **Check that catches it now:** `bsx_lua_tests` (`bsx/lua/tests/rules_tests.inc` LTCG volatile-register and flag preservation probe) and live `cdal.rule` `after = true` runs on 1.0.0.3732.
- **Lessons:** Never assume a Windows x64 callee obeys standard caller-clobber ABI under whole-program LTCG; any wrapper/after-thunk that calls C++ helpers after a game callee returns must preserve every volatile register and flag the callee itself may have left intact.

### PF-070: Co-save opened the native save pair after Partition 1 on a brand-new empty slot

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-11-25, during manual playtesting on 1.0.0.3732 when saving to a previously empty slot (`CoSave: native observation refused: native save pair unavailable or busy`).
- **Builds:** 1.0.0.3732 (applies to all multi-partition builds)
- **IDs:** 365, 368, 379
- **What broke:** While writing Partition 1 of a save (`SaveDataFileHandler::WriteSlot`, 368) inside `SaveCatalogue::WriteSlot` (365), `SaveDataFileHandler::WriteSlot_AfterPublishMove` (379) called `CoSave::publish()`, which immediately tried to open both native files (`lobby.save` and `save.save`) via `cosave::Pair::open()`. On a brand-new empty slot Partition 2 had not written the second file yet, so `Pair::open` threw and marked `transaction->failed = true` for the whole save.
- **Root cause:** Opening and fingerprinting the `lobby.save` / `save.save` pair inside `publish()` assumes both files already exist after Partition 1, which only holds when overwriting an existing slot, and also holds read handles open while Partition 2 publishes.
- **Fix or workaround:** `CoSave::publish()` now only captures/reuses the plugin snapshot blobs and defers `cosave::Pair::open()` until `CoSave::finish()`, once `SaveCatalogue::WriteSlot` has finished both partitions cleanly (`bsx/src/cosave.cpp`).
- **Check that catches it now:** `bsx_cosave_tests` (`bsx/tests/test_cosave.cpp` two-partition brand-new empty-slot regression test).
- **Lessons:** Multi-partition transactions do not have a complete file pair until the outer catalogue write finishes; capture state at publish time and verify the file pair only on transaction commit.

### PF-071: Manual inventory equip and unequip did not emit equip events on 1.0.0.3732

- **Status:** investigating
- **Kind:** hook
- **Reported:** 2026-11-25, during a manual playtest on 1.0.0.3732 with `BSX` + `BSX.Lua` active.
- **Builds:** 1.0.0.3732, 1.0.0.3840 (worked on 1.0.0.3460)
- **IDs:** 34, 35, 187, 188, 5760, 6139
- **What broke:** Manually unequipping and re-equipping gear from the in-game inventory screen succeeded in-game, and `game.equipment_snapshot()` + `game.equipment.unequip` / `equip` worked on 1.0.0.3732, yet all four event streams (`EQUIP`, `UNEQUIP`, `EQUIP_APPLIED`, `UNEQUIP_APPLIED`) stayed at 0 events in Lua callbacks.
- **Root cause:** Offline disassembly on 1.0.0.3840 confirmed that `TrocTrEquipItemAck::Receive` (`5760`) calls `ClientEquipSlotActorComponent::EquipAck` (`6139`), which reconciles `[component+0xA0]` slot storage directly via the slot-copy helper (`AckSlotCopy`) instead of calling `CommonEquipSlotActorComponent::InsertSlot` (`187`), whose sole direct caller is slot 13's helper (`0x23C3750`).
- **Fix or workaround:** `bsx/src/completion.cpp` now also hooks `ClientEquipSlotActorComponent::EquipAck` (`6139`) and runs `CompletionState::apply_slot_diff` across `[storage]` before/after the ack (skipping tags already handled by `187`/`188` inside the same call). Automated lab testing on `1.0.0.3840` (`2026-11-28`) verified clean hook installation (`exe+0xB0D000`) with `0` crashes and `0` errors; a manual UI inventory equip/unequip trace on `1.0.0.3840` remains pending before marking fixed. Meanwhile polling `game.equipment_snapshot()` remains a safe fallback on older builds without `6139`.
- **Check that catches it now:** `bsx_completion_tests` (`bsx/tests/test_completion.cpp` `apply_slot_diff` batch reconciliation test) plus pending live `1.0.0.3840` inventory trace.
- **Lessons:** Confirming that programmatic `game.equipment` calls work does not prove manual UI interactions still hit the same hooked request/slot paths across 2.05 patches.

### PF-072: Game build 1.0.0.3840 broke 869 signatures and grew vtables under slot signatures

- **Status:** fixed
- **Kind:** layout
- **Reported:** 2026-11-26, by patch day for game 2.06.00 (Steam build 26949954).
- **Builds:** 1.0.0.3840, 1.0.0.3850 (worked on 1.0.0.3732)
- **IDs:** 1015, 1077, 3358, 3365, 4981, 4982, 5039, 5168, 5259, 5260, 5282
- **What broke:** 869 of the 4,899 values 1.0.0.3732 had found nothing on 1.0.0.3840, and 630 more resolved only because a second signature still matched. Many classes gained virtual functions, so their vtables grew (pa::CommonGimmickActorComponent from 282 to 330 slots, pa::ClientGimmickActorComponent from 278 to 287), and every later slot moved. Slot signatures (`rtti ... ptr 0x..`) kept the old slot number: 5168's led onto the `mov al, 1; ret` stub at 0x3B8F80 that 5282 also uses, and 1015's, with an `expect` on its prologue, led onto a new near copy in slot 14 that returns an index instead of a bool. 3365, 4981, 4982, 5259 and 5260 each moved one or two slots, and 5039's virtual call went from +0x3C0 to +0x3C8. Struct fields moved too (5168's function reads +0x295 instead of +0x28D).
- **Root cause:** A slot signature names a position in the vtable, not the function, so it follows whatever the patch put there. An `expect` on a prologue that sibling functions share doesn't tell them apart.
- **Fix or workaround:** On the 1.0.0.3840 pull request and follow-up sweeps (`patch-analyze`, Auto-Repair AI, diff-query), 1.0.0.3840 reached 4,763 of 4,763 found (`0` under review), leaving the 6 shifted slot signatures (`3365, 4981, 4982, 5168, 5259, 5260`) multi-matching on 1.0.0.3732 and hundreds of active `rtti ... ptr` signatures unguarded or weakly guarded. Fixed on 2026-12-04: added distinctive masked `expect` guards to all 6 multi-match IDs plus `1077` and `3358` so every one resolves uniquely across `1.0.0.3663`, `1.0.0.3732`, `1.0.0.3840`, and `1.0.0.3850`; ran `cdal migrate-signatures` across all dumps (`11` moved, `1` fallback written); hardened every active `rtti ... ptr` signature (`469` unguarded, `122` weak/short expects, `40` shared stubs, `140` `E9` thunks, and `9` dual-prologue splits leaving `0` unguarded non-retired `rtti ... ptr` signatures in the database); and appended `392` unique slot-independent prologue/body fallback signatures verified across `1.0.0.3732`, `1.0.0.3840`, and `1.0.0.3850` using both Python `validate --image` and native `cdal-resolve`.
- **Check that catches it now:** validate's same-address check ([PF-009](#pf-009-two-ids-resolved-to-the-same-address)), the value audit's stub and corroboration checks ([The value audit](../maintainers/MAINTAINING.md#the-value-audit)), and `test_no_unguarded_rtti_slot_signatures` in `python/tests/test_signature_guards.py` refusing any unguarded `rtti ... ptr` signature.
- **Lessons:** When a class's vtable changes size, check every slot ID of that class: line the old and new slot lists up by their code, as [PF-012](#pf-012-vtable-slots-shifted-by-one) did for one slot. Always pair `rtti ... ptr` with a distinctive masked `expect` (or `find_in_func`) that rejects sibling slots in the same vtable, and carry a unique slot-independent fallback signature when one exists.

### PF-073: Patch day took hours, showed nothing, and lost a stopped run's files

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-26, by the maintainer watching patch day for 1.0.0.3840.
- **Builds:** 1.0.0.3840
- **IDs:** none
- **What broke:** The resolve was on course for about 85 minutes and the repair suggestions ran for more than 45 minutes without a line of output, so patch day looked stuck. The game showed "not responding" for minutes on its first start after the patch. When validate stopped the run, the patch watch's hourly `-Check` an hour later reused patch day's worktree and removed the build file and report the run had kept.
- **Root cause:** Every byte pattern that no longer matched, every `str` signature and every `rtti` signature scanned the whole 327 MB exe again; on a patch that breaks hundreds of signatures that adds up. Python buffers its output when it goes to a pipe or a file. `-Check` and a full run shared one worktree. The game rebuilds its shaders on the first start after a patch.
- **Fix or workaround:** `cdal resolve` and `cdal suggest` index the code, the RTTI data and the strings once (1:40 and 6 minutes on 1.0.0.3840, with the same results); patch day (now `cdal patch-day`) runs Python unbuffered, opens a progress window with the whole patch's checklist and live output, watches the game window while it waits, gives `-Check` its own worktree, and keeps a failed run's worktree under its own name instead of leaving it where the next run removes it ([After a game patch](../maintainers/MAINTAINING.md#after-a-game-patch-one-command)).
- **Check that catches it now:** `python/tests/test_scan.py` compares the indexed, worker and plain resolves; `python/tests/test_patch_day.py` checks the hang watch, the lock and the progress files.
- **Lessons:** Time patch day on a big patch, not only on a quiet one. A long step must show progress where the maintainer looks, or it will be stopped as stuck.

### PF-074: Game build 1.0.0.3840 changed the definition table and row layout

- **Status:** fixed
- **Kind:** layout
- **Reported:** 2026-11-27, while repairing the Tier-0 IDs of game 2.06.00 by hand.
- **Builds:** 1.0.0.3840 (worked on 1.0.0.3732)
- **IDs:** 52, 65, 92, 94, 95, 96, 450, 452, 457, 3397, 3398, 3871, 3877, 5689, 5690, 6137
- **What broke:** Every definition table changed shape at once. The manager vtables shrank from 14 to 13 slots (the last slot, a row-to-string helper, went; slots 0 to 12 kept their places). The table's u32 row count moved from +0x28 to +0x20 and its entry array from +0x20 to +0x18, and each entry grew from 0x18 to 0x30 bytes, with the row pointer at entry +0x20 (was +0x08), an expiry at +0x28 and the internal name pointer at entry +0x08. Rows lost their 8-byte `_stringKey`: the u32 `_key` is now at row +0, a new u32 `_staticInfoIndex` at +4, and the fields after them moved down by 2 to 8 bytes (ItemInfo `_maxEndurance` +0xE to +0xA, StoreInfo by 2 to 8, SubLevelInfo `_maxLevel` +0x28 to +0x24, CraftToolGroupInfo `_ignoreReduceMaterialCountBuff` +0xB to +0x9; `MultiChangeInfo`, `DyeColorGroupInfo` and `PartPrefabDyeTexturePalleteInfo` shifted similarly). The u16* row lookups (ItemInfo, StoreInfo and BuffInfo `GetByRow`) are gone: callers pass the manager in RCX and the ordinal by value in EDX to a per-table lookup that returns null, and fall back to the empty row themselves. 870-odd signatures broke with it, and the repair queue's guesses were wrong for several offsets (3871 0xB0, 1627 0x48, 3826 0x48, 3834 0x37).
- **Root cause:** A game change to the shared definition-table template, so every table and every row type moved together.
- **Fix or workaround:** Added ID `6137` (`DefinitionEntry::InternalName` = `0x8` on `1.0.0.3840`), updated `5689`/`5690`/`452` (`0x18`/`0x20`/`0x0`) on `1.0.0.3840` with `0x30`-scaling `expect` guards, and updated BSX Lua (`RowShape` / `DefTableShape` across `read_helpers.inc`, `modules.cpp`, `host.cpp`, `cdal_adapter.cpp`, plus `bsx_events.missing_required` and `bsx_lua_tools.missing_ids`) to handle all three definition-table shapes and the shifted `2.06` row layouts. `cdal_adapter.cpp` also resolves loaded `ItemInfo` rows directly through `ItemInfoManager` (optional `95` fallback) and uses `1078` + `816` when `260` is absent. Automated live verification passed on `1.0.0.3840` (`2026-11-28`); hand-played checks remain tracked in `bsx/STATUS.md`.
- **Check that catches it now:** DefinitionTable::RowEntries (5689) and DefinitionEntry::Row (5690) pin the 0x18-byte entry size in their signature, so they stopped resolving instead of giving a value BSX would misuse; the audit's vtable slot count and layout checks flagged the managers and readers. Since Patch Day v2.2, `cdal suggest` places a function whose `str` signature's `_stringKey` string is gone through another string only that function used (`str-sibling`), and a code site whose struct offsets moved through its instructions with the displacements masked (`masked`), both only when exactly one place fits. On 1.0.0.3840 that placed 38 readers whose rows lost `_stringKey` (they read `_staticInfoIndex` in its place); their descriptions say which field offsets the new code no longer reads, and `BankInfo::ReadBinary` (4166), which a Nexus mod uses, stays quarantined until its new offsets are checked.
- **Lessons:** When one row type's offsets move by the same amount, read every reader: the field failure messages (`<Class>의 _<field>를 읽어들이는데 실패했다.`) give each offset directly on both builds. A value that is right can still be wrong for a consumer that hardcodes a size next to it: hold it until the consumer reads that size too.

### PF-075: Offset signatures that read without checking the instruction

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-11-27, while repairing the Tier-0 IDs of game 2.06.00.
- **Builds:** 1.0.0.3840; 1046 also on 1.0.0.3392 to 1.0.0.3576
- **IDs:** 740, 1046, 1627, 3871
- **What broke:** Signatures that walk a fixed byte distance and then read or call with no check in between kept matching after the code moved, and gave garbage: 3871's string signature read 0xB0 and 1627's byte signature read 0x48 on 1.0.0.3840, and 740's and 1046's function signatures landed off the function. Each disagreed with the ID's other signatures, so the ID failed instead of resolving; 1046's would also have failed a fresh resolve of 1.0.0.3392 to 1.0.0.3576.
- **Root cause:** `add N; read` and `add N; call` trust that the code at that distance is still the instruction it was; nothing in the signature says so.
- **Fix or workaround:** The four signatures now `expect` the instruction (or the entry) they read from, checked on every dump that has a build file. `python/tests/test_signature_guards.py` refuses a new signature whose `read` follows an `add`, `call` or `func_start` without an `expect` or `find_in_func`; the 55 older ones it lists can only leave that list.
- **Check that catches it now:** `python/tests/test_signature_guards.py`.
- **Lessons:** Every `read` after a byte distance needs an `expect` of the instruction it reads ([ID_FINDING.md](../agents/ID_FINDING.md#from-a-candidate-to-an-id)). A repair suggestion's offset is only as good as the instruction it read: check it against the reader's own failure message.

### PF-076: A call through a tail-jump helper was marked changed meaning

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-27, by the maintainer: the status page showed Crimson FastLoad as broken on 1.0.0.3840 while FastLoad 1.1.9 ran fine there.
- **Builds:** 1.0.0.3840 (worked on 1.0.0.3732)
- **IDs:** 74, 461, 1255
- **What broke:** On 1.0.0.3840 the stage transfer at 74 (`Travel::QueueCall6`) calls a helper (0xC28BA0) that restores its frame and tail-jumps to `LoadingManager::QueueRequest` (39), instead of calling QueueRequest directly. The repair marked 74 "changed meaning", so FastLoad's core feature, which lists 74, counted as broken. QueueRequest still sees 74 + 5 as its return address, which is all the ID promises; FastLoad 1.1.9 carried its own signature for it (and for 461 and 1255, whose register or neighbouring code changed) and worked in game.
- **Root cause:** The check for "changed meaning" asked whether the call's own target is still QueueRequest. A tail jump keeps the caller's return address, so the target the code ends up in, and the return address it sees, are what matter for a return-address ID.
- **Fix or workaround:** 74, 461 and 1255 have values on 1.0.0.3840 again (0xC2EC37, 0x735B8C8, 0x730A144), each from new CDAL signatures written from the game's code, checked to match once on 1.0.0.3840 and to match nothing else (or the stored value) on 1.0.0.3663 and 1.0.0.3732. 74's description says the call goes through the helper.
- **Check that catches it now:** A rule in [ID_FINDING.md](../agents/ID_FINDING.md#repairing-an-id-a-patch-broke): follow a helper's tail jump before calling a call site changed. The repair tools don't follow a call target's tail jump, but since Patch Day v2.2 the Auto-Repair AI's gate and `cdal validate --image` refuse a changed-meaning or removed label while one of the ID's signatures still resolves ([PF-077](#pf-077-an-id-labelled-changed-meaning-while-its-signature-still-worked)).
- **Lessons:** When an enrolled mod turns broken on a new build, compare with the mod's own update before classifying its IDs: the author may already have found the new site. A helper the game added between a caller and a function can have other callers too (0x713AAF here), which no existing ID covers.

### PF-077: An ID labelled changed meaning while its signature still worked

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-11-27, by the maintainer, while FastLoad showed as broken on game 2.06.00.
- **Builds:** 1.0.0.3840
- **IDs:** 74
- **What broke:** 74 `Travel::QueueCall6` was labelled "changed meaning on 1.0.0.3840" (the call now goes through a tail-calling helper), so it counted as gone, while FastLoad's own signature still found 0xC2EC37 and worked through the tail jump. A label is a judgement nothing checked, and an unattended Auto-Repair AI worker could write one too.
- **Root cause:** A "changed meaning" or "removed" reason in `quarantined` was taken as it was written, by a person or by Claude, without checking that the ID's signatures really stopped working on that build.
- **Fix or workaround:** The Auto-Repair AI's gate refuses a changed-meaning or removed label on a batch ID while one of its signatures still resolves on the new image, and `cdal validate --image <exe> [--build <build>]` does the same for a whole build. Claude is told to check every signature with `test-sig` and follow tail jumps before it labels an ID, and to propose the label instead when it isn't sure (`propose-classify`: changed-meaning, removed, held or needs-in-game-check, with a candidate and the disassembly evidence): the ID then stays quarantined and the run's summary lists it in a **Proposed classifications** table.
- **Check that catches it now:** `cdal validate --image`, the Auto-Repair AI gate (`labelled_but_resolving`), `python/tests/test_auto_repair_ai.py` and `python/tests/test_patch_day_v22.py`.
- **Lessons:** Before labelling an ID changed meaning or removed, run every signature it has on the new build, including tail jumps and helpers it now goes through; a label nothing checked can hide a working ID.

### PF-078: SceneObject and StringInfoManager offsets shifted on 1.0.0.3840

- **Status:** fixed
- **Kind:** layout
- **Reported:** 2026-11-28, while validating Native VFX (`bsx/lua/vfx_runtime.cpp`) against game build 1.0.0.3840 after patch-day ID resolution.
- **Builds:** 1.0.0.3840 (worked on 1.0.0.3732)
- **IDs:** 111, 112, 450, 3386, 5689, 5690
- **What broke:** Every Native VFX, 3D raycast, and `weapon_draw` CDAL ID resolved on 1.0.0.3840, yet two hardcoded struct layouts inside `vfx_runtime.cpp` silently shifted: (1) `SceneObject` fields after `+0x110` moved down by `-0x10` bytes (`inherit_pos/rot/scale` `+0x1A4..+0x1A6` -> `+0x194..+0x196`, `world_pos` `+0x1C4..+0x1CC` -> `+0x1B4..+0x1BC`, `_childSceneObjects` ptr/count `+0x230/+0x238` -> `+0x220/+0x228`), causing inheritance writes to corrupt `quat[0]` at `+0x1A4`, world-pos readback to read local transform fields, and socket traversal to miss child nodes; (2) `StringInfoManager` (`ID 111`) adopted the 0x30-byte entry layout (`entries` `+0x20` -> `+0x18`, `count` `+0x28` -> `+0x20`, entry stride `0x18` -> `0x30`, `row_ptr` `entry + 0x08` -> `entry + 0x20`), breaking `game.vfx.catalog()`.
- **Root cause:** `vfx_runtime.cpp` hardcoded 1.0.0.3732 `SceneObject` and `StringInfoManager` member offsets instead of deriving them from verified function IDs or CDAL offset IDs.
- **Fix or workaround:** Added `SceneObjectLayoutPod` (`parse_scene_local_xf_body` / `parse_scene_inherit_helper` from `ID 3386` and its parent-transform helper, plus `_childSceneObjects` owner self-pointer check) and `StringTableLayoutPod` (`parse_string_get_by_row_wrapper` / `parse_string_table_body` from `ID 112`, falling back to `450`/`5689`/`5690` or failing closed) in `bsx/lua/vfx_runtime.{hpp,cpp}`.
- **Check that catches it now:** `bsx_lua_tests` (`m2_vfx_runtime_native_unit` in `bsx/lua/tests/api4_tests.inc`, testing exact 1.0.0.3840 and 1.0.0.3732 byte sequences plus fail-closed rejection).
- **Lessons:** Never hardcode post-header struct member offsets across game patches when a resolved function ID (`ID 3386`, `ID 112`) exposes them directly in machine code; validate derived container pointers with invariant checks such as the owner self-pointer before traversing child arrays.

### PF-079: cdal gen rewrote unchanged generated files with LF on CRLF Windows checkouts

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-29, after patch-day runs on Windows reported noisy whole-file rewrites in `include/cdal/ids.h`, `include/cdal/ids.hpp`, and `docs/reference/` when nothing changed.
- **Builds:** all builds (Windows checkouts with `core.autocrlf=true`)
- **IDs:** none
- **What broke:** Running `cdal gen` rewrote every generated file unconditionally using `\n` line endings even when its logical content matched what was already on disk (checked out with CRLF under `core.autocrlf=true`), creating spurious diffs while `validate --check-generated` passed due to universal-newline text reads.
- **Root cause:** `cmd_gen` in `python/cdal_tools/cli.py` always called `write_text(..., newline="\n")` without checking existing bytes, and `.gitattributes` had no `text eol=lf` rule for generated headers or catalogs.
- **Fix or workaround:** Updated `cmd_gen` to compare exact UTF-8 LF bytes before writing and skip unchanged files, and added `text eol=lf` attributes in `.gitattributes` for all generated headers, Lua ID tables, Studio API catalogs, and markdown/JSON reference files.
- **Check that catches it now:** `python/tests/test_tools.py` (`test_cmd_gen_is_idempotent`) running `cdal gen` twice and verifying unchanged files keep their modification timestamp and skip rewrites.
- **Lessons:** Generated artifacts checked into git need both byte-identical write guards in the generator and explicit `.gitattributes` line-ending rules so Windows and Linux checkouts stay identical byte for byte.

### PF-080: BufferedLog dual-handle writes dropped lines after SEH flushes and bsx-lab missed dated lines

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-30, during the live BSX Lua audit on game build 1.0.0.3840 (`bsx-lua-audit`).
- **Builds:** 1.0.0.3840 (and any Windows build under `BufferedLog`)
- **IDs:** none
- **What broke:** In `b3_mutators` on 1.0.0.3840, `bsx.log(...)` returned `true` for all 84 logged probe lines, yet 4 lines vanished from `bsx.log` whenever a handled SEH exception fired `try_flush()`. Separately, `bsx_lab.py` reported `bsx.log has no startup summary` and `plugin BSX.Lua.dll is not in the startup summary` on valid runs because `LINE` did not match `YYYY-MM-DD ` timestamps.
- **Root cause:** On Windows, `BufferedLog` opened both a non-append `std::ofstream file_` (`std::ios::trunc`) for normal flushes and a `FILE_APPEND_DATA` `raw_handle_` for `try_flush()`. When `flush_on_exception` triggered `try_flush()`, `raw_handle_` appended `pending_` at EOF and cleared `pending_` while `file_`'s internal write offset stayed behind, causing the next `flush_locked()` to overwrite earlier lines. In `python/cdal_tools/bsx_lab.py`, `LINE` required `HH:MM:SS.mmm` at column 0 and skipped `YYYY-MM-DD HH:MM:SS.mmm` lines.
- **Fix or workaround:** Updated `bsx/src/buffered_log.{hpp,cpp}` so all Windows writes (`flush_locked`, critical lines, and `try_flush`) share the single append-only `raw_handle_` (`FILE_APPEND_DATA` after `CREATE_ALWAYS` truncation), and updated `LINE` in `python/cdal_tools/bsx_lab.py` to accept the optional `YYYY-MM-DD ` prefix.
- **Check that catches it now:** `bsx_log` (`bsx/tests/test_log.cpp`, alternating `write` / `try_flush` / `flush` checks) and `python/tests/test_bsx_lab.py` (`test_dated_timestamps_from_buffered_log`).
- **Lessons:** Never mix a buffered `std::ofstream` with an independent OS `FILE_APPEND_DATA` handle on the same log file; route every write through one append-only handle, and keep log-parser regexes aligned with `BufferedLog`'s timestamp format.

### PF-081: BSX Overlay clipped right-side labels on dropdowns and full-width controls

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-30, from an in-game BSX Overlay screenshot showing mod menus clipping the right-side labels on `Search` and `Category` dropdowns down to `S` and `C`.
- **Builds:** all builds (BSX Overlay DX12 and ReShade paths)
- **IDs:** none
- **What broke:** In `BSX.Overlay.dll`, every mod panel using a searchable or categorized `listbox` clipped the `Search` input label and `Category` dropdown label at the right panel border, and any `combo`, `slider`, `drag_float`, `input_text`, `color`, or `multiline` with a long label or `set_next_width(-1)` could also clip its right-side label past the border.
- **Root cause:** `bsx/overlay/ui.cpp` called `set_next_item_width(-1.0f)` before `Search##lbf_*` and `Category##lbc_*` (and `renderer.cpp`/`reshade.cpp` passed `ImVec2(-1.0f, height)` to `InputTextMultiline`), which in Dear ImGui stretches the widget frame to `GetContentRegionAvail().x - 1` without reserving space for the right-side label. Neither renderer backend clamped right-labeled widget widths against `GetContentRegionAvail().x`.
- **Fix or workaround:** Removed the forced `-1.0f` widths on `ListBox`'s `Search` and `Category` controls in `bsx/overlay/ui.cpp`, switched `multiline` to `ImVec2(0.0f, height)`, and added `fit_labeled_width` (`bsx/overlay/item_width.hpp`) across the DX12 (`bsx/overlay/renderer.cpp`) and ReShade (`bsx/overlay/reshade.cpp`) widget tables while inside the main resizable `"BSX status"` window so right-side labels stay inside the available content width.
- **Check that catches it now:** `bsx_overlay_model` (`bsx/overlay/tests.cpp`, asserting `ListBox` emits no `-1.0f` width before `Search`/`Category`) and `bsx_overlay_interaction` (`bsx/overlay/interaction_tests.cpp`, unit checks on `fit_labeled_width` and headless ImGui rect assertions inside a narrow window).
- **Lessons:** In Dear ImGui, negative item widths (such as `-1.0f`) size only the control frame and never account for right-side labels; reserve `CalcTextSize(label).x + ItemInnerSpacing.x` inside resizable panels whenever a widget has a visible label.

### PF-082: SceneObject untiled local transforms and child scene nodes broke attached VFX gizmos

- **Status:** fixed
- **Kind:** layout
- **Reported:** 2026-11-30, after live testing `spellcraft_enchants`'s 3D Transform Gizmo on `1.0.0.3840`.
- **Builds:** all builds (`1.0.0.2976` through `1.0.0.3840`)
- **IDs:** 3386
- **What broke:** Three related issues surfaced in the `spellcraft_enchants` 3D Gizmo: (1) enabling an attached weapon enchant caused `rt.handle:info()` to report `(0, 0, 0)` and the gizmo vanished; (2) before enabling the layer, the gizmo appeared at a guessed chest height with world axes rather than on the selected socket, so dragging placed the spawned effect somewhere else; (3) closing the BSX Overlay left the gizmo rendered on screen; (4) `vfx_runtime.cpp`'s child `SceneObject` walk (`execute_spawn_native` / socket discovery) passed the `model_comp + 0x130` wrapper instead of the underlying `SceneObject*` and read a guessed `off_local_xf + 0x60` child container instead of `_childSceneObjects` at `+0x118/+0x120`.
- **Root cause:** `SceneObject + 0x198` (`1.0.0.3840`, `+0x1A8` on `1.0.0.3732`, identified via `ID 3386`) is the **untiled local** transform (`Transform44` local to the parent socket, which is `(0, 0, 0)` for attached effects), not the composed world transform. Meanwhile `_childSceneObjects` at `+0x118` holds `WeakRef*` pointers whose referents sit at `*(weak + 8) - 0x28` with parent back-references at `child + 0x80`. Additionally, `gizmo.lua` only gated mouse input (not rendering) on `overlay_open` and dragged offsets in world space without consulting the parent socket's rotation/scale or camera `proj_x`/`proj_y`.
- **Fix or workaround:** Derived `SceneObject::GetWorldTransform`, `GetParentSocketWorldTransform`, and `GetSocketWorldTransform` directly from `ID 3386` (verified on `1.0.0.2976` and `1.0.0.3840`, checked `2026-11-30`), fixed actor root/child `SceneObject` resolution (`+0x118/+0x120` `WeakRef*` traversal with reciprocal `*(child + 0x80)` parent validation), exposed Safe-tier `game.vfx.socket_transform()`, `VfxActiveInfo` `world_valid`/`local_*`/`parent_*` fields, and `game.camera.pose()` `proj_x`/`proj_y`, and updated `bsx/lua/cookbook/spellcraft_enchants/gizmo.lua` to hide when `overlay_open` is false and draw/drag strictly in the resolved socket's world-composed local frame.
- **Check that catches it now:** `bsx_lua_tests` (`m2_vfx_runtime_native_unit` in `bsx/lua/tests/api4_tests.inc` checking `ID 3386` -> `GetWorldTransform` -> `GetParentSocketWorldTransform` -> `GetSocketWorldTransform` byte derivations, plus `bsx/lua/tests/api8_tests.inc` testing `game.vfx.socket_transform`, `handle:info()` world/parent fields, `camera.pose()` `proj_x`/`proj_y`, and `gizmo.lua` closed-overlay & rotated-socket parity).
- **Lessons:** Attached `SceneObject` structs store untiled and tiled local transforms side by side (`+0x198` and `+0x1C0` on `1.0.0.3840`); always query world and parent poses through the derived `SceneObject` getters on the `FRAME` thread rather than reading struct transform fields directly, and keep `WeakRef*` elements distinct from raw `SceneObject*` pointers during hierarchy walks.

### PF-083: Player Toolkit truncated the item catalog at 1500 items and used a 25 ms-capped search

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-30, after searching `player_toolkit` in game for `"Small bag"` and `"Pouch"` returned nothing while the catalog stopped at `Catalog ready: 1500 item(s)`.
- **Builds:** all builds (`BSX.Lua.UI/5` with `player_toolkit`)
- **IDs:** 92, 93, 94, 267, 268, 269, 270, 272, 450, 452, 4699, 5689, 5690, 6137
- **What broke:** In `bsx/lua/examples/player_toolkit/main.lua`, the **Item Catalog** stopped indexing after 1,500 items (about 115 KiB), hiding every loaded item at higher row ordinals and hiding categories that only appear past row 1,500. In addition, the built-in `listbox` `Search` / `Category` controls only filtered those 1,500 items, while the separate `Search Item` box ran `game.items.search()` (whose C++ scan stops after 25 ms and matches only a single contiguous substring) across multiple frames without multi-token matching.
- **Root cause:** `player_toolkit` stored the catalog directly in the UI `listbox` payload and applied `BSX.Lua.UI/5`'s per-widget transport limits (`BSX_LUA_UI_V5_MAX_LIST_ITEMS = 2048` / `BSX_LUA_UI_V5_MAX_LIST_BYTES = 128 KiB`) as a cap on catalog indexing itself, instead of indexing the full table in Lua and paginating the displayed listbox slice.
- **Fix or workaround:** Updated `bsx/lua/examples/player_toolkit/main.lua` to index all loaded `ItemInfoManager` rows across frames into compact Lua parallel arrays with no 1,500-item cutoff, paginate the `Item Catalog` listbox in 200-item pages (`< Prev` / `Next >`), replace the duplicate built-in listbox search/category filter with one live multi-token `Search Item` filter (`Clear`) and a full-catalog `Browse Categories` picker (`< Cat` / `Cat >` / `All Cats` + `Categories` listbox), and raise `My Bag` reads from 512 to 4096 slots.
- **Check that catches it now:** `bsx_lua_examples` (`toolkit-large-catalog` in `bsx/lua/tests/examples_more_tests.inc`), indexing a 2,600-item catalog and verifying pagination, multi-token search (`"small bag"`, `"pouch"`) past row 2048, and full-catalog category filtering.
- **Lessons:** Keep UI widget transport caps (2048 items / 128 KiB per `BSX.Lua.UI/5` listbox) separate from in-memory catalog indexing: store the complete definition catalog in compact Lua arrays, filter across the whole dataset, and paginate only the visible listbox slice.

### PF-084: Game build 1.0.0.3850 dropped held quarantines and hid a constant store

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-30, while checking the Wave 2 repairs of 1.0.0.3850 and the BSX Lua byte check on its build pull request.
- **Builds:** 1.0.0.3850 (the holds were made on 1.0.0.3840)
- **IDs:** 53, 1362, 3389, 3391, 3392, 3394, 5684
- **What broke:** Two things. (1) On 1.0.0.3840 a maintainer held six `GetByRow` IDs in `quarantined` ("held: ... a maintainer must pick which shape this ID keeps"; the `const u16*` lookups became by-value workers, [PF-006](#pf-006-table-lookups-changed-their-calling-convention), [PF-074](#pf-074-game-build-1003840-changed-the-definition-table-and-row-layout)). The 1.0.0.3850 build file had no value and no record for any of them, so they counted as "not found", `cdal.dll` would scan for them again, and neither the repair queue nor the Auto-Repair AI saw them. (2) The BSX Lua example `infinite_items_exact` stopped matching: `ItemValue::AdjustAmountStore` (1362) still lands on `mov [rbx+0x10],rdx` (0xDED9B00), but the `mov dword [r11],0` two instructions on is now the protector's `mov ebx,0xCEB2DBE4; add ebx,[rip+disp32]; mov [r11],ebx`, which still writes zero (the data word is 0x314D241C), and the example's `expect` covered those bytes. Patch day's own repair of 1362 stored a signature with that hidden constant unmasked (`... BB E4 DB B2 CE`).
- **Root cause:** `_write_build` carried forward only the quarantines labelled changed meaning or removed (`sourcedb.carried_unavailable`), not those labelled held. The example checked 7 bytes more than its hook displaces and its `jump = 7` skips.
- **Fix or workaround:** `sourcedb.carried_held` carries a quarantine labelled held into the next build's `quarantined`, word for word, while the ID has no value there; the six holds are back on 1.0.0.3850. `infinite_items_exact`'s `expect` is now the 7 displaced bytes (unique on 1.0.0.3732, 1.0.0.3840 and 1.0.0.3850), and 1362's 1.0.0.3850 signature masks the hidden constant and its data address. Follow-up (2026-12-04): all six held IDs were resolved or classified on 1.0.0.3840 and 1.0.0.3850 (53, 3389, 3391 and 3394 resolve to their `const u16*` adapter wrappers; 3392 and 5684 are `changed-meaning`).
- **Check that catches it now:** `cdal validate` (`sourcedb.dropped_decisions`) fails a build that has no value and no record for an ID the build before it records as changed meaning, removed or held (`test_validate_refuses_a_build_that_drops_a_maintainers_decision`, `test_a_new_build_carries_a_held_quarantine_forward`); `cdal lua-bytes` on patch day flagged the example; `bsx_lua_tests` runs the example on the 1.0.0.3850 byte form (`protected_tail`).
- **Lessons:** A maintainer's label on a quarantine is a decision: carry it forward the same way whatever it says. An `expect` should cover only the bytes the rule depends on (what the hook displaces, up to the `jump`), since the protector rewrites constants in neighbouring instructions between builds. A signature must mask the protector's hidden constants (`mov r32, imm32` followed by `add`/`sub`/`xor r32, [rip+disp32]`).

### PF-085: Weapon VFX presets used +Y, ignored equipped mesh parts, and shared Drawn/Sheathed sockets

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-30, after live testing `spellcraft_enchants` showed `Mid Blade` / `Tip` missing the sword, equipped weapon sub-models absent from the socket picker, and sheathed weapon VFX staying attached to the character's empty hand (`Bip_Weapon_R`).
- **Builds:** all builds (`BSX.Lua` `game.vfx` v2 with `spellcraft_enchants`)
- **IDs:** 3386, 5433
- **What broke:** Three issues combined on weapon enchant attachments: (1) `spellcraft_enchants` stored only one socket/transform per layer and defaulted to the hand socket `Bip_Weapon_R`, so enabling `When Sheathed` left the effect attached to the empty hand while the weapon moved to the back/hip; (2) `Blade Base` / `Mid Blade` / `Tip` hardcoded `(0, +0.35, 0)` / `(0, +0.70, 0)` along `+Y`, whereas native weapon attachment (`MainWeapon_Sword_R_Socket` on `1.0.0.2976` and `1.0.0.3576`) runs along `-Z` and weapon length varies by weapon; (3) `vfx_runtime.cpp` capped hierarchy traversal at 64 nodes / 512 socket IDs and did not expose `MeshSet` equipped part `SceneObject`s (`model_comp + 0x130 -> *0 -> +0x08 -> +0xB0`, `node + 0x38` when `node + 0x93 == 0`).
- **Root cause:** `Bip_Weapon_R` is a character hand bone rather than the weapon mesh itself; additionally, `MeshSet` entries (`assembly + 0x58`) store a part slot key at `entry + 0` rather than an `IndexedStringA` ID (the real ASCII part name lives at `*(node + 0x40)` (`const char*` + length) alongside `requested_socket` (`+0x4C`), `bag_socket` (`+0x54`), and `primary` (`+0x88`)), so `seh_lookup_indexed_string_direct` / `IndexedStringA::Intern` on `entry.key` dropped `part:` entries in `vfx_runtime.cpp` and forced `spellcraft_enchants` to fall back to `Bip_Weapon_R`.
- **Fix or workaround:** Updated `bsx/lua/vfx_runtime.{hpp,cpp}` (`1.0.0.3840`, checked `2026-11-30`) to resolve `AppearanceComponent + 0xD8`/`0xA0` validated by `*(assembly + 0x50) == comp_weak`, read real part names from `*(node + 0x40)`, expose dynamic live weapon aliases (`MainWeapon`, `SubWeapon`, and `RangedWeapon` under the `part:` prefix, with primary melee names outscoring daggers on ties, plus concrete `part:<PartName>` and `/<SubSocket>` entries), attach via `part_weak_ref` (`bone_id == 0` in `ID 5433`), and auto-stop stale alias effects when equipped weapons swap; updated `bsx/lua/cookbook/spellcraft_enchants/` (`presets.lua`, `main.lua`, `gizmo.lua`, `ui_studio.lua`) to default `Separate Sheathed Slot` off (`false`, opt-in when different drawn/sheathed transforms are wanted) on the live `MainWeapon` mesh alias, scope `FX_Trail_*` auto-detection strictly to matching `part:` sub-sockets, add `Slow-Mo Edit` (`0.1x` while overlay open), and enlarge/filter/sort the Socket & Mesh Picker with hover tooltips trimmed above `54` chars in `bsx/overlay/ui.cpp`.
- **Check that catches it now:** `bsx_lua_tests` (`m2_vfx_runtime_native_unit` in `bsx/lua/tests/api4_tests.inc` testing `parse_part_socket_spec`, `parse_part_alias_name`, and `classify_weapon_part_alias`, plus `bsx/lua/tests/api8_tests.inc` verifying live `MainWeapon` mesh alias Drawn/Sheathed binding, isolated `FX_Trail_*` fallback, and `-Z` blade preset offsets).
- **Lessons:** Character hand bones (`Bip_Weapon_R`) do not move with the sword when sheathed and do not share every weapon's blade axis; always resolve equipped weapon `SceneObject`s through `*(node + 0x40)` (the live `MainWeapon` mesh alias or concrete `part:<PartName>`) so VFX stay attached to the actual weapon mesh whether drawn or sheathed.

### PF-086: Pausing or disabling mods leaked gameplay overrides and weapon anim speed

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-11-30, after live testing `BSX Overlay` **All Off** (`:pause-all`) showed attack speed, action speed, movement speed, and damage overrides staying active even after every Lua script was paused.
- **Builds:** all builds (`BSX.Lua` with `BSX Overlay` / `combat_overhaul_kit`)
- **IDs:** 293, 1602, 5915
- **What broke:** Four bugs combined when turning mods off or unloading them: (1) `:pause` / `:pause-all` in `bsx/lua/console.cpp` only toggled `s->paused` and left all `gameplay_tweaks`, `game_hooks`, `stat_bonus_tweaks`, data-table tweaks, `policies`, `clock_owner`, `vfx_handles`, `ui_draws`, `audio`, weather/DoF/part-visibility overrides, and `input_capture` active; (2) ~30 Lua setters in `bsx/lua/modules.cpp` (`set_speed`, `set_damage_dealt`, `set_time_scale`, `set_fov`, etc.) called native `requirements` directly and bypassed `Runtime::gameplay_tweaks` tracking; (3) `cleanup_gameplay_tweaks()` reverts keys alphabetically (`action_speed_scale` before `attack_speed_scale`), so `set_action_speed_scale(1.0)` saw `attack_speed_scale > 1.0` and skipped resetting player animation ease speed while `set_attack_speed_scale(1.0)` never cleared `last_player_attack_ms` or called `seh_write_player_anim_speed(1.0f, 0.05f)`; (4) `combat_overhaul_kit/main.lua` slider callbacks did not set `stats.applied_changes = true`, skipping `restore_vanilla()` in `on_unload()`.
- **Root cause:** Pausing a script was treated as only muting Lua callbacks instead of suspending every active game override owned by that script, while untracked direct setters and non-commutative anim-ease resets left modified native state behind.
- **Fix or workaround:** Added `Runtime::set_script_paused()` in `bsx/lua/host.cpp` (invoked by `:pause`, `:resume`, `:pause-all`, and `:resume-all` in `bsx/lua/console.cpp`) plus `PolicySlot::suspend()`/`resume()` in `bsx/lua/policies.hpp` so pausing reverts every override owned by paused scripts to vanilla (or the remaining highest-priority active script) while preserving `*_originals` for resume; routed all stateful Lua setters in `bsx/lua/modules.cpp` through per-script tracked helpers; fixed `set_attack_speed_scale(1.0f)` in `bsx/lua/cdal_adapter.cpp` to clear `last_player_attack_ms` and reset `seh_write_player_anim_speed(1.0f, 0.05f)` when `action_speed_scale == 1.0f`; updated `bsx/lua/examples/combat_overhaul_kit/main.lua` to mark `stats.applied_changes = true` on slider edits and restore vanilla unconditionally on unload.
- **Check that catches it now:** `bsx_lua_tests` (`pause_reverts_all_game_state` inside `console` in `bsx/lua/tests/console_tests.inc`), verifying single-script and `:pause-all` / `:resume-all` reversion across combat, movement, camera FOV/DoF, weather, stats, `tweaks.json`, hooks, VFX, HUD draws, and policies.
- **Lessons:** Every stateful Lua setter must register per-script ownership in a pause-aware reconciler, and multi-control cleanup order must never matter (`set_attack_speed_scale(1.0)` and `set_action_speed_scale(1.0)` must both complete the shared animation speed reset regardless of which reverts first).

### PF-087: WeatherState override flag froze clouds, BSX CoSave INI mismatch re-prompted approval, and watchdog/filesystem stalls hit live mods

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-11-30, after live in-game testing on `1.0.0.3850` across Weather presets, CoSave approval, slider saves, `dps_meter`, `resume_anywhere`, and `spellcraft_enchants`.
- **Builds:** all builds (`1.0.0.3850` verified live; `1.0.0.2976` through `1.0.0.3850`)
- **IDs:** none
- **What broke:** Five live defects surfaced during playtesting: (1) forcing `[ws + 0x31] = 1` on rain/storm weather overrides kept clear sunny skies and skipped overcast cloud updates; (2) scripts using `bsx.save` re-triggered startup consent every launch because `BSX.Lua` checked `BSX.Lua.dll.ini` (`api.config_int`) instead of `BSX/bsx.ini` (`[BSX] CoSave=1`) or live `BSX_COSAVE_SERVICE`; (3) dragging HUD sliders rapidly crashed `auto_potion_lifesaver` in `MoveFileExW` sharing violations / watchdog budget exhaustion inside `config.save`, while `dps_meter` tripped the 250 ms Lua watchdog inside native aggro/buff/faction reads (`poll_candidates`) and displayed red plates on passive sea turtles and opened chests; (4) `resume_anywhere` ignored saved disk coordinates whenever CoSave was empty for the active slot; (5) `spellcraft_enchants` Wwise `PostEvent` failed with returned `0` / no emitter object on arbitrary UI events.
- **Root cause:** Disassembly on `1.0.0.3850` (`WeatherController::Tick`, `WeatherState::Update`, GPU weather packer) showed `[ws + 0x31] != 0` bypasses `WeatherState::Update` and `WeatherSimulator`, freezing sky/cloud state while only `RainBase` updated, and showed extended `Climate` fields sitting at fixed negative offsets from `RainBase` (`0x170`) across both `base_clim` (`ws + 0x68 -> +0x70`) and active `clim`. Meanwhile `BSX.Lua`'s CoSave gate read the plugin's own INI (`api.config_int`) rather than `BSX/bsx.ini`, synchronous `config.save()` + native actor queries charged the Lua watchdog and raced `MoveFileExW` without backoff, `dps_meter` treated untargeted/non-allied wildlife and gimmick chests with valid HP structs as targets, and `resume_anywhere` short-circuited on empty CoSave instead of comparing timestamps / falling back to disk.
- **Fix or workaround:** Stopped setting `ws + 0x31` in `bsx/lua/cdal_adapter.cpp` and wrote extended `Climate` fields (`_precipitation`, `_humidity`, `_cloudiness`, `_windSpeed`, `_puddleRate`, `_snowPuddleRate`, `_snowAmount`, `_snowRate`, `_windDegree`, `_rainDropletAmount`, `_rainDropletRate`, `_snow`, `_rain`) on both `base_clim` and `clim` while preserving `[ws + 0x31]` (0) so `WeatherSimulator` renders overcast clouds; updated `bsx/lua/host.cpp` to accept `BSX_COSAVE_SERVICE` or `BSX/bsx.ini [BSX] CoSave=1`; added `MoveFileExW` sharing-violation retries in `bsx/lua/filesystem.cpp` and `Watchdog::HostPause` around `config.save`, `has_aggro`, `buffs.active`, and `factions.agreement` in `bsx/lua/modules.cpp`; debounced `config.save()` across sliders and tightened `dps_meter` wildlife/prop/internal-buff filters; fixed `resume_anywhere` to fall back to `data/last_location.json` whenever CoSave is empty or older; and added built-in synthesized PCM `.wav` sound effects (`bsx.audio.play`) plus `obj_id` emitter ordering in `spellcraft_enchants` and `cdal_adapter.cpp`.
- **Check that catches it now:** `bsx_lua_tests` (`cosave` verifying `BSX/bsx.ini [BSX] CoSave=1` and `BSX_COSAVE_SERVICE` clear `BSX_LUA_CAP_COSAVE`, plus `api8` exercising `spellcraft_enchants`, `combat_overhaul_kit`, and `godmode_sandbox`).
- **Lessons:** Never freeze `WeatherState::Update` via `ws + 0x31` when overriding climate parameters; keep `config.save()` debounced with sharing-violation retry semantics; pause the Lua watchdog around all native host C++ / I/O calls; and isolate CoSave ini lookup to `BSX/bsx.ini` rather than plugin-local INI files.

### PF-088: Clear skies under rain/snow weather overrides and rock/prop clipping in Resume Anywhere

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-11-30, after live follow-up testing on `1.0.0.3850` showed overcast/rain/storm presets keeping sunny clear skies and `resume_anywhere` teleporting inside large rocks before respawning at a normal save spot.
- **Builds:** all builds (`1.0.0.3850` verified live; `1.0.0.2976` through `1.0.0.3850`)
- **IDs:** 453, 454, 5588, 5599
- **What broke:** Two live regressions remained after the initial PF-087 pass: (1) setting `Climate` cloudiness (`[wr + 0x20] + 0x130`) still left the sky completely clear during Overcast, Rain, Storm, and Snow presets; (2) saving with `resume_anywhere` on top of a large boulder or static prop and reloading placed the player inside the boulder, after which the game's anti-stuck watchdog relocated the player back to a normal save point.
- **Root cause:** Disassembly of `WeatherCloudSimulatorScriptComponent::Slot7` (ID `5588`), `WeatherSimulatorScriptComponent::Slot7` (ID `5599`), and `WeatherResource::Blend` (`0x03CE5930` on `1.0.0.3850`, checked `2026-11-30`) proved that volumetric and cirrus cloud density (`_cloudBaseDensity` at `ptr + 0xAC`, `_cloudFadeRange` at `ptr + 0xC8`, `_cloudCirrusDensity` at `ptr + 0xD8`, `_cloudCirrusWeightR/G/B` at `+0xDC..+0xE4`, plus atmospheric haze/clarity/mist at `+0x88/+0x8C/+0x9C/+0xA0`) live in `AtmosphereConst2` at `[wr + 0x28]` (and base `p70 - 0x28 + 0x50`), NOT in `Climate`, and both simulator components continuously overwrite cloud fields on a 180-300 s lerp. Separately, `seh_query_ground_height` queries only the terrain heightmap (`GetHeight`), which lies meters below large rocks/props, so `snap_ground` teleports using `gy + 1.5f` dropped below `saved.y` before static colliders finished streaming.
- **Fix or workaround:** Extended `bsx/lua/cdal_adapter.cpp` to save, write, refresh, and restore `AtmosphereConst2` cloud/haze/mist fields alongside `Climate` on both base and active weather resources, hooked IDs `5588` and `5599` to pause native cloud/weather simulator overwrites while `weather_override_active` is true (keeping `[ws + 0x31] == 0`), and tuned `world_controller` preset cloudiness/humidity values; updated `seh_apply_tick_client_teleport` and `snap_active` landing in `cdal_adapter.cpp` to never drop below `snap_fallback_y` when a valid saved `wy` is provided (waiting `>= 900 ms` with 4 stable hits for props to stream), and added `game.world.raycast_segment` surface probing + a post-resume anti-clip watchdog in `bsx/lua/cookbook/resume_anywhere/main.lua`; removed spellbook/combo creation from `bsx/lua/cookbook/spellcraft_enchants` so only **Weapon Enchants** and **Assets & Diag** remain.
- **Check that catches it now:** `bsx_lua_tests` (`api8` verifying 2-panel Weapon Enchants UI and `resume_anywhere`, plus release build/lua-check across all 12 showcase mods).
- **Lessons:** `Climate._cloudiness` alone does not render volumetric or cirrus clouds without `AtmosphereConst2` (`[wr + 0x28]`) and pausing IDs `5588`/`5599`; and ground-heightmap snaps must always respect known rock/prop surface heights paired with 3D physics raycasts on the main frame thread.

### PF-089: Weather::Compose overwrote AtmosphereConst2 cloud overrides and DPS Meter hid hostile soldiers

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-11-30, after live testing on `1.0.0.3850` still showed blue clear skies during weather overrides and `dps_meter` showed `BuffLevel Av.. 2` / `BuffLevel Di..` plates on distant flying harpies while hiding nearby melee attackers.
- **Builds:** all builds (`1.0.0.3850` verified offline against disassembly)
- **IDs:** 144, 453, 454, 455, 456, 2245, 5588, 5599
- **What broke:** (1) Writing `AtmosphereConstant` fields (`[ws + 0x60]->+0x28`) in `FieldTime::Tick` and pausing IDs `5588`/`5599` still left sunny blue skies when applying Rain, Overcast, or Snow presets; (2) `dps_meter` hid attacking human soldiers while displaying plates on Shadow Harpies stacked with blue `BuffLevel Av.. 2` / `BuffLevel Di..` tags.
- **Root cause:** Disassembly on `1.0.0.3850` of `Weather::Update_AfterPrologue` (`0x42B64D2`), `Weather::Compose` (`ID 2245`), and `Weather::GetWindPack` (`ID 144`) proved `Weather::Compose` runs every frame when `[ws + 0x31] == 0` and overwrites `[ws + 0x60]`'s `Climate` (`+0x20`) and `AtmosphereConstant` (`+0x28`) tables right before `Weather::GetWindPack` packs `AtmosphereConstant` fields (`_cloudBaseDensity` `+0xAC` -> `out+0x06C`, `_cloudAlpha` `+0xB4` -> `out+0x078`, `_cloudThickness` `+0xC0` -> `out+0x090`, `_cloudFadeRange` `+0xC8` -> `out+0x09C`, `_cloudCirrusDensity` `+0xD8` -> `out+0x0B4`, `_heightFogDensity` `+0x9C` -> `out+0x05C`, `_directionalLightLuminanceScale` `+0x98` -> `out+0x054`) into the `0x120`-byte GPU parameter block. Separately, `dps_meter` used substring `lo:find(...)` checks for props (`"ore"` matched `"Armored"`), ran `Aggro` checks on unfiltered props/gimmicks before real enemies, omitted `e.attacker_key` on incoming hits, checked only `ag == 0` instead of `ag <= 1`, and did not include `"bufflevel"`, `"difficulty"`, or `"average"` in `INTERNAL_BUFF_TERMS`.
- **Fix or workaround:** Hooked `Weather::Compose` (`2245`) and `Weather::GetWindPack` (`144`) in `bsx/lua/cdal_adapter.cpp` to apply finalized climate, cloud, fog/haze, wetness, dust, and sun brightness overrides right after `Weather::Compose` blends and right after `GetWindPack` fills `out_pack`, added optional `fog`, `cloud_density`, `cloud_alpha`, `cloud_speed`, `cloud_thickness`, `sun_brightness`, `wetness`, and `dust` options to `game.world.set_weather` (`bsx/lua/host.hpp`, `bsx/lua/modules.cpp`, `world_controller`, `photo_studio`), switched `dps_meter` prop/wildlife filters to whole-word matching, tracked incoming `e.attacker_key` hits, pre-filtered friendlies/props before aggro checks, cached faction agreements, and filtered raw + tidied `BuffLevel` / `Difficulty` / `Average` tags; also set `bsx_checked` on `db/builds/1.0.0.3850.json`.
- **Check that catches it now:** `bsx_lua_tests` (`server_commands` verifying `queue_set_weather_ex` and expanded bounds), `cdal_tools lua-check`, and `bsx-lua-run --mock-world --fast` across `world_controller`, `photo_studio`, and `dps_meter`.
- **Lessons:** Overriding persistent weather structs in `FieldTime::Tick` alone loses every frame to `Weather::Compose`; finalize both `Weather::Compose` (`2245`) and the GPU `Weather::GetWindPack` (`144`) pack output, and use whole-word tokens rather than raw substrings when filtering actor names in Lua.

### PF-090: Port scanner false positives and empty Known limits blocked clean Studio ports

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-02, by a mod author porting an ASI start-menu mod with CDAL Studio on `1.0.0.3850`.
- **Builds:** all builds (`1.0.0.3850` observed in Studio)
- **IDs:** 157
- **What broke:** Four scanner and Studio UI bugs combined during a clean ASI port: (1) `SYSTEM_DLLS` omitted `mfreadwrite` (Media Foundation), flagging `LoadLibrary("mfreadwrite.dll")` as an unported third-party program; (2) `.rc` resource scanning matched `\bRCDATA\b` unconditionally, flagging every `.mp4`/image/shader/text asset resource as an unnamed embedded binary; (3) `overlap()` matched generic x64 function prologues (`48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20`) inside `StatEntry::GetValueAt` (`157`) and other unrelated signatures, mis-mapping UI functions in the to-do list; (4) `check.rs` routed `## I could not do` notes from `cdal-port-handover.md` into `left`, marking clean ports **Partly ported** and rendering an empty `Known limits in this version:` block on Ship/Enroll because none of those notes carried a `feature` name.
- **Root cause:** `SYSTEM_DLLS` missed several Windows multimedia/graphics DLLs, `EMBED_RES` and `FindResource` extraction checks did not exclude non-executable asset extensions or `RT_*` standard resource types, `overlap()` lacked a generic-prologue filter and `best_id()` picked `pool.first()` on multi-address partial overlaps, and `check.rs` mixed non-blocking agent notes with blocking feature-off items.
- **Fix or workaround:** Expanded `SYSTEM_DLLS` (and handled `TEXT()`/`_T()` `LoadLibrary` calls), ignored quoted non-executable asset `RCDATA` lines and `RT_*` / distant / multi-line asset-only `FindResource` + write pairs, and rejected generic x64 prologue-only partial overlaps identically in `studio/core/src/scan.rs` and `python/cdal_tools/port_scan.py`; stopped `best_id()` from auto-picking ambiguous multi-address partial overlaps in `studio/core/src/plan.rs`; routed `## I could not do` into non-blocking `Report::notes` and recognized MinGW `libcdal*.a` in `studio/core/src/check.rs`, gated the Ship/Enroll mod-page box on actual disabled-feature lines in `studio/app/src/lib/WhatsLeft.svelte`, handled NTFS reparse-point files/dirs and surfaced copy skips cleanly in `studio/core/src/workcopy.rs` and `PortNext.svelte`, cleaned folder-derived mod names in `studio/app/src/lib/store.svelte.ts`, and clarified `PORTING.md`, `API.md`, and `STUDIO.md`.
- **Check that catches it now:** Unit tests in `studio/core/src/scan.rs`, `studio/core/src/plan.rs`, `studio/core/src/check.rs`, `studio/core/src/workcopy.rs`, `python/tests/test_tools.py`, and `python/tests/test_studio_parity.py`.
- **Lessons:** Never treat generic compiler prologues or non-executable `.rc` `RCDATA` assets as unique code/binary identities, and keep informational handover notes separate from blocking disabled-feature items that gate enrollment.

### PF-091: Ghidra imports ignored the heap setting and were killed by a small WSL limit

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-02, when the maintainer laptop had no Ghidra project for `1.0.0.3840` or `1.0.0.3850` before an ID request batch.
- **Builds:** none (the Ghidra tools)
- **IDs:** none
- **What broke:** Both imports on 2026-11-27 ended after 82 seconds with exit code 137 (the Java process was killed), and `setup-ghidra.ps1 -Check` showed the projects as not finished. Earlier imports had run on 2 GB of Java heap although the script asked for 14 GB.
- **Root cause:** `tools/ghidra/cdal-ghidra.sh` passed the heap as `MAXMEM=`, which Ghidra 12.1.4's `analyzeHeadless` ignores (it reads `GHIDRA_HEADLESS_MAXMEM` or `GHIDRA_MAXMEM` and defaults to 2 GB). Separately, the laptop's `%USERPROFILE%\.wslconfig` limited WSL to `memory=2GB`, so the analysis ran out of memory, and `CDAL_GHIDRA_*` variables set in PowerShell never reached WSL.
- **Fix or workaround:** The script now passes `GHIDRA_HEADLESS_MAXMEM` for imports, queries and Version Tracking, and `ghidra-common.ps1` forwards the `CDAL_GHIDRA_*` tuning variables through `WSLENV`. On the laptop WSL was raised to `memory=16GB` and `1.0.0.3840` re-imported with `CDAL_GHIDRA_MAXMEM=12G`.
- **Check that catches it now:** `setup-ghidra.ps1 -Check` shows a project as not finished, and `~/rea-logs/import-<build>.time` records `rc=137`; `ps` inside WSL shows the `-Xmx` value Ghidra actually got.
- **Lessons:** Check that a memory setting reaches the program (the `-Xmx` on the running Java process), and size WSL's `memory=` for the heap plus about 4 GB for the native decompiler before a multi-hour import.

### PF-092: An offset string signature pinned the old byte, so a stale fallback kept the old offset

- **Status:** fixed
- **Kind:** value
- **Reported:** 2026-12-02, by a contributor on GitHub issue #6 cross-checking offset IDs against struct layouts on `1.0.0.3840` and `1.0.0.3850`.
- **Builds:** 1.0.0.3840, 1.0.0.3850 (worked on 1.0.0.3576 to 1.0.0.3732)
- **IDs:** 4036, 4037
- **What broke:** `CharacterAppearanceIndexInfo::CharacterScale` (4036) stored `0x18` (`resolved`) on `1.0.0.3840` and `1.0.0.3850`, while `CharacterAppearanceIndexInfo::ReadDefinition` (4037) reads the 4-byte `_characterScale` field into `rdi+0x14` just before loading the `_characterScale` failure string (`+0x18` is now the next field, `_characterInfo`). `BSX.Lua` (`read_character_scale` and `write_character_scale`) reads and writes using ID 4036.
- **Root cause:** When definition rows dropped `_stringKey` and added `_staticInfoIndex` in 2.06 ([PF-074](#pf-074-game-build-1003840-changed-the-definition-table-and-row-layout)), `CharacterAppearanceIndexInfo` fields after `_key` shifted down by 4 bytes (`_characterScale` moved from `+0x18` to `+0x14`). ID 4036's string signature (`sig[1]`) pinned the old offset inside its instruction check (`expect 48 8D 57 18` before `read u8 3`), so `sig[1]` failed on `1.0.0.3840` and `1.0.0.3850`. Resolution then fell back to `sig[0]` (a generic byte pattern ending at `_characterInfo`), which had stopped matching `CharacterAppearanceIndexInfo::ReadDefinition` and matched `MaterialMatchInfo::ReadDefinition` instead (`_physicsMaterialName` at `+0x1C`, reading `_soundArmorKeyHash` at `+0x18`). Because `sig[0]` resolved to `0x18`, it masked the failure of `sig[1]` and produced no value change for the audit to flag.
- **Fix or workaround:** Removed the stale `MaterialMatchInfo`-colliding byte pattern (`sig[0]`) from ID 4036, widened the string signature's `expect` to wildcard the displacement byte (`expect 48 8D 57 ?? 48 8B 03 41 B8 04 00 00 00` before `read u8 3`), updated `db/builds/1.0.0.3840.json` and `db/builds/1.0.0.3850.json` to `0x14`, and documented the `1.0.0.3840`/`1.0.0.3850` row layout on ID 4037. Audited all 240 offset IDs on `1.0.0.3840` and `1.0.0.3850`: none of the other string-anchored offsets showed the same silent fallback drift.
- **Check that catches it now:** `python/tests/test_signature_guards.py::test_no_new_pinned_reads` forbids new signatures whose `expect` fixes every byte extracted by `read`.
- **Lessons:** Never hardcode the displacement byte inside an offset signature's `expect` (`48 8D 57 ??`, not `48 8D 57 18`): pinning the old value turns a layout shift into a signature failure that can fall back to an unrelated copy of the same instruction sequence in another struct's reader.

### PF-093: Request IDs failed on UTF-8 BOM descriptions written by Windows PowerShell

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-07, by a mod author in Porting-help running `tools/request-ids.ps1` from CDAL SDK 0.8.0.
- **Builds:** none (ID request tooling)
- **IDs:** none
- **What broke:** `tools/request-ids.ps1` stopped with `Stopped: cdal request failed (exit 1)` and `json.decoder.JSONDecodeError: Unexpected UTF-8 BOM (decode using utf-8-sig)` right after the author typed a description at the interactive "What is it?" prompt.
- **Root cause:** On Windows PowerShell 5.1, `Set-Content -Encoding UTF8` in `tools/request-ids.ps1` always prepends a UTF-8 BOM (`EF BB BF`) when writing `descriptions.json`, and `cmd_request` in `python/cdal_tools/cli.py` opened `--describe` (and `--render`) with `encoding="utf-8"` instead of `encoding="utf-8-sig"`. Automated runs passed `-NoQuestions`, skipping the `if ($notes.Count)` block and hiding the bug.
- **Fix or workaround:** Updated `cmd_request` (`--render` and `--describe`), `cmd_request_import` (`request.json`), and `request.load_collect` (`hooks-*.json`) to decode JSON with `encoding="utf-8-sig"`, and updated `tools/request-ids.ps1` to resolve `$Out` to a full path and write `descriptions.json` without a BOM via `[IO.File]::WriteAllText(..., (New-Object Text.UTF8Encoding $false))`.
- **Check that catches it now:** `python/tests/test_tools.py::test_request_accepts_utf8_bom_json` verifies `cdal request` (`--collect`, `--render`, `--describe`) and `cdal request-import` with UTF-8 BOM-prefixed JSON files, and `python/tests/test_tools.py::test_request_ids_ps1_writes_descriptions_without_bom` checks `tools/request-ids.ps1`.
- **Lessons:** Never use Windows PowerShell 5.1's `Set-Content -Encoding UTF8` for JSON passed to Python, and always decode user- or PowerShell-produced JSON inputs in `cdal_tools` with `encoding="utf-8-sig"`.
