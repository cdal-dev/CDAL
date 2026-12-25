# PF-847b: Two tests shared a plugin folder

- **Status:** fixed
- **Kind:** process
- **Reported:** 2026-12-25, by a failed Windows check on a pull request that didn't touch the test. The same test had ended without a word twice before in December 2026; those logs were not compared.
- **Builds:** all, no game address is involved
- **IDs:** none
- **What broke:** `bsx_client_events` sometimes failed in CI with no output at all.
- **Root cause:** `bsx_safety` and `bsx_client_events` loaded plugins from the same build folder, and CTest runs them side by side. `bsx_safety` puts a settings file with `ExitDuringLoad=1` next to one plugin for a moment, to test a start that ends halfway. When `bsx_client_events` loaded that folder in the same moment, the plugin ended the test's process with exit code 86. With `bsx_safety` looping beside it, 194 of 400 runs failed this way; with a separate folder none of 400 did.
- **Fix or workaround:** `bsx_client_events` copies the one plugin it needs into its own folder and loads it from there.
- **Check that catches it now:** none for the general case. The test itself no longer reads a folder that another test writes to.
- **Lessons:** A test must not read a folder that another test writes to. A test that fails with no output and no crash code has probably been ended on purpose: look at the exit code first, then at what ran at the same time.
