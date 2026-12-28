# PF-856d: Wrapped Arabic lines came in reverse order

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-28, in the BSX release checklist: long localized messages in the overlay.
- **Builds:** independent of game build.
- **IDs:** none
- **What broke:** An Arabic text that took more than one line in the overlay showed the end of the sentence on the first line and the start on the last.
- **Root cause:** The overlay put the whole paragraph in visual order and gave the result to ImGui, which wraps from the start of the string. In a right-to-left paragraph in visual order, that start is the end of the sentence.
- **Fix or workaround:** `wrap_arabic` in `bsx/overlay/bidi_arabic.hpp` cuts the logical text into lines that fit and then orders each line by itself, with the direction of its paragraph. All three renderers, tooltips, control labels and custom pages use it.
- **Check that catches it now:** the wrapped-line cases in the Arabic block of `bsx/overlay/tests.cpp`.
- **Lessons:** Break lines before reordering, and take the direction from the paragraph. A line that starts with a file name would otherwise turn left-to-right.
