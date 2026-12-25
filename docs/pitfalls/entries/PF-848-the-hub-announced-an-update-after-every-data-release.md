# PF-848: The Hub announced an update after every data release

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-25 by the maintainer.
- **Builds:** all, no game address is involved
- **IDs:** none
- **What broke:** The Hub showed "CDAL data update for game version 1.0.0.4090 is publishing" with **Updating Now** while nothing was being published. It appeared after each of the seven data releases from 2026-12-23 to 2026-12-25 and stayed until the next site build. `Update CDAL.cmd` and the Companion were not affected: they read `delivery.json`, which was right.
- **Root cause:** **Mod status site** runs seconds after **Data release** and compares the public files with the verified receipts. GitHub's first answer didn't match them, for every build, and `delivery.apply_to_site` took that one answer as final and gave the builds the state `unknown`. The same question matched a few seconds later, in the publish step, but that step only corrects `delivery.json`, not the pages. `site_hub._pending_notice` then worded `unknown` as "is publishing". That GitHub returned a stored older answer is likely, but was not proven.
- **Fix or workaround:** `apply_to_site` asks again after 10, 30 and 60 seconds before it gives up on a verified build. The banner for `unknown` says that the page can't confirm the data and points to `Update CDAL.cmd`. With an older site build, run **Mod status site** again by hand.
- **Check that catches it now:** `test_hub_asks_again_when_github_still_describes_the_replaced_files` and `test_hub_pending_notice_never_shows_unknown_or_failed_delivery_text` in `python/tests/test_delivery.py`.
- **Lessons:** Right after an upload, one answer from GitHub that doesn't match is no proof. A text for "we don't know" must not claim that something is happening.
