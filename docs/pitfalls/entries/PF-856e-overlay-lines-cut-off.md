# PF-856e: Approval line and buttons cut off in a narrow overlay window

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-28, seen in the game during the BSX release checklist, at 175% UI scale in a narrow window.
- **Builds:** independent of game build.
- **IDs:** none
- **What broke:** The yellow line that asks for approval ran out of the window, so the script's folder name was missing. **Approve Changes & Reload** and **Revoke approval** were cut off at the right edge, and so were the tips at the end of **Settings**.
- **Root cause:** Only the answers after a click used wrapped text. The request itself used one-line coloured text, and plain buttons on a shared row never checked the room that was left.
- **Fix or workaround:** These lines use `colored_wrapped`, and the buttons use `player_button` with the tag `text`, which starts a new row when the button doesn't fit.
- **Check that catches it now:** `bsx-overlay-snap --self-test` measures both pages in English, French, Japanese and Arabic, wide and narrow, at 175%.
- **Lessons:** Use `colored_wrapped` for any text that holds a name or a translation. Check the page at 175% in the narrowest window, not only the message under test.
