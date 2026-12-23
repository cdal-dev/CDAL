# PF-840: The bus refused long lists without a reason

- **Status:** fixed
- **Kind:** contract
- **Reported:** 2026-12-23, by a mod author who sent 256 actor rows over the BSX bus: most of the messages were rejected, and the author had to find the limit of 64 entries without help from BSX.
- **Builds:** all builds with BSX 0.6.0 to 0.9.0.
- **IDs:** none
- **What broke:** `emit_json` of `BSX.Lua.Bus/1` returned `BSX_LUA_BUS_INVALID` for a list with more than 64 entries, the same code as for broken JSON. Nothing was logged. In a crowd the list is long and the message is refused, with few people around it goes through.
- **Root cause:** The bus copies a message into bounded tables: 64 entries in one array or object, 127 in all of them together, 6 levels, 4 KiB per string. The Lua guide named most of these limits, but the header of the native service only gave the 64 KiB for the whole text. In the other direction, a script's message over 64 KiB as JSON never reached the native plugins, and `out_dropped` didn't count it.
- **Fix or workaround:** BSX writes the topic and the limit to `BSX/bsx.log`, at most every ten seconds, and counts the lost message in `out_dropped`. The header lists the limits and has constants for them. On an older BSX, send a long list in parts or pack its rows into strings of up to 4 KiB, and check what `emit_json` returns.
- **Check that catches it now:** `bsx_lua_bus_limits` sends lists at each limit and one past it, and reads the log.
- **Lessons:** A refused call needs a reason that its caller can see. `snapshot_actors` gives up to 256 rows, so a list of actors never fits in one message as plain entries.
