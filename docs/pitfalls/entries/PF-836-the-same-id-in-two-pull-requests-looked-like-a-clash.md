# PF-836: The same ID in two pull requests looked like a clash

- **Status:** fixed
- **Kind:** tool
- **Reported:** 2026-12-23 by the maintainer, while CDAL 0.11.0 was prepared.
- **Builds:** all, no game address is involved
- **IDs:** none
- **What broke:** The Command Center showed 363 red lines such as "ID 6687 is claimed by pull requests #832 and #835 for different names; the second to merge must renumber". Nothing had to be renumbered.
- **Root cause:** `clashes` in `command-center/agent/src/github.rs` reported every number that two open pull requests add, and never compared the names. The release pull request had taken in the one with the new IDs, so both added the same 363 IDs under the same names.
- **Fix or workaround:** A number is a clash only when the names differ. On a PC with the older agent, compare the two branches' `db/ids.lock.json`; the lines go away when one of the pull requests is merged or closed.
- **Check that catches it now:** `one_pull_request_inside_another_is_no_clash` and `finds_clashes` in `command-center/agent/src/github.rs`.
- **Lessons:** Compare what a warning claims before showing it. A long list of false alarms hides the real one.
