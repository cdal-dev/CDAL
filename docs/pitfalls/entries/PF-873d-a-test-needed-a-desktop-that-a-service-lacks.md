# PF-873d: A test needed a desktop that a service doesn't have

- **Status:** fixed
- **Kind:** process
- **Reported:** 2027-01-02, by the first CI run that included the overlay's tests. Until then only the Release workflow ran them, on GitHub's machines.
- **Builds:** all, no game address is involved
- **IDs:** none
- **What broke:** `bsx_overlay_detached` failed on the build PC. It passes on a desktop and in the Release workflow. The overlay itself was fine.
- **Root cause:** The build PC's runner is a Windows service, so its programs run in session 0, where Windows offers no swap chains. The test simulates a failure of the step after the swap chain, and the real `CreateSwapChainForComposition` call failed before it got there.
- **Fix or workaround:** In session 0 the test accepts exactly that failure, checks that the overlay gives up cleanly, and reports the rest as skipped. Anywhere else a failing swap chain still fails the test.
- **Check that catches it now:** CTest shows the test as **Skipped** on a service and lists it under the tests that did not run. It prints the overlay's log, so a failure names the step.
- **Lessons:** An invisible desktop in your own session is not the same as a service: this test passes there. Before a test runs in CI for the first time, look for what it needs from Windows: a window, a swap chain, sound or a signed-in user. Skip only on the exact cause, and let CTest say so; a test that skips by passing hides that it didn't run.
