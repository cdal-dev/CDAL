# PF-832: ID 5845's description had two arguments swapped

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-23, while checking a mod's use of CDAL against the game's own code.
- **Builds:** 1.0.0.3999, 1.0.0.4014
- **IDs:** 5845
- **What broke:** The description of `Slot36_DistanceKey` called R8 a pair of floats that the function scales, and R9 the world position. A mod written from it would have passed its position where the function writes. One enrolled mod, N.O.V.A's HUD, uses the ID; whether it follows the old text is not known here.
- **Root cause:** The function does two things: it projects a world position to the screen and makes a distance key. The text covered the key only and seems to have taken the screen position for an input. [PF-066](../README.md#pf-066-the-port-scan-missed-new-patterns-and-counted-code-the-cdal-build-leaves-out) had already noted that a mod used it as a projection, but nobody read the function again.
- **Fix or workaround:** The description now says that R8 is the world position, only read, and R9 the screen position, written by the function, and that AL is 1 when the point is in front of the camera. On 1.0.0.4014 the function keeps R8 in RDI and only reads it, and scales and stores the two floats at R9. The argument count, the types and the contract number were right and stay.
- **Check that catches it now:** None. The argument check compares how many arguments there are, not what each one means.
- **Lessons:** When a mod uses an ID for something else than its description says, read the function again before closing the report. For each pointer argument, note whether the function reads or writes it.
