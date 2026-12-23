# PF-831: Checking a service's whole size refuses an older BSX

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-23, while two functions were added to `BSX.World/1`.
- **Builds:** all
- **IDs:** none
- **What broke:** Nothing in a release. World HUD, the capsule sweep probe, Companion's HUD template and the guide's example refused `BSX.World/1` when `struct_size < sizeof(bsx_world_service_v1)`. The table grew, so a mod built with the new header would have treated every older BSX as if it had no service at all.
- **Root cause:** `sizeof` is the size in the header the mod was built with, not the size the mod needs. The header itself told authors to check it that way.
- **Fix or workaround:** `BSX_WORLD_HAS(service, function)` in `bsx/world.h` asks for one function. The examples, the template and the guides use it.
- **Check that catches it now:** `bsx_lua_world_service` and `bsx_world` answer with a table of the first version's size and expect its functions to work and the new ones to be missing.
- **Lessons:** A service that grows at its end needs a check per function from the first version on. When a service gets a function, search the examples, templates and guides for `sizeof(` of its struct.
