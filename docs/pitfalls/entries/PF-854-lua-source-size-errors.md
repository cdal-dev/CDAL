# PF-854: A large Lua module looked missing and load errors pointed to main.lua

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-28, during a check of BSX Lua source limits and load diagnostics.
- **Builds:** independent of game build. Reproduced with the 64 KiB source limit in BSX Lua 0.9.0.
- **IDs:** none
- **What broke:** A script could pass the size check and then fail when it required a large module. A direct read could report the module missing. Even an oversized `settings.ini` could appear to fail at `main.lua:0`.
- **Root cause:** The loader reused the string limit for Lua text. The direct module reader treated read failures as missing files, the tools only checked the entry size, and the error fallback invented a location when no Lua frame was available.
- **Fix or workaround:** The host and tools allow 262,144 bytes per Lua source file. Size errors give the path, byte count and limit. Keep each file at or below 65,536 bytes on older hosts. [Split helpers into modules](../../../bsx/lua/README.md#lua-source-files-and-modules) and review changed source before approving it again.
- **Check that catches it now:** `bsx_lua_source_sizes` exercises direct and approved reads on startup and reload. The Rust, Python and CLI parity tests cover eligible nested modules and files outside the module rules. They also check that the CLI reports oversized settings and manifests as file-specific failures in JSON at 65,537 bytes and accepts 65,536.
- **Lessons:** Measure raw bytes for every loadable file. Preserve the read error and only report a source line when Lua supplies one.
