# Changing game files from several mods

`BSX.ResourceProvider/1` lets a native BSX plugin replace or add game files in memory, without touching the game's archives. Several plugins can do this at the same time. BSX decides which one supplies each file, and says in `bsx.log` which files lost.

It is **experimental and not tested in game yet**. It does nothing until a plugin registers files. BSX offers it only on game builds where the functions behind it were checked (`checked_ids` in the build's data).

BSX does not merge files. When two mods change the same file, one of them is used.

- [For players: which mod wins](#for-players-which-mod-wins)
- [For plugin authors](#for-plugin-authors)
- [Reading the order and the conflicts from code](#reading-the-order-and-the-conflicts-from-code)
- [How it works](#how-it-works)

## For players: which mod wins

The mod that loads last wins. After the early plugins have loaded, `BSX/bsx.log` lists the order, weakest first, and one line for each pair of mods that want the same files:

```
game files: Better Swords (11 of 12 files used), New Shop (3 of 3 files used). Where two change the same file, the later one in this list wins
game files: conflict: 1 file from Better Swords not used, because New Shop changes the same: ui/shop.css
```

To change the order, name the plugins in `BSX/bsx.ini`. The later name wins, and a named plugin beats every plugin you don't name:

```ini
[BSX]
ResourceOrder=New Shop, Better Swords
```

Use the names from the log line. Restart the game afterwards.

Some files only work together. BSX then uses all of a mod's set or none of it:

- **A group.** A mod can mark files as a group. If it loses one of them, the others aren't used either.
- **The two halves of a game table** (`.staticinfoheader` and `.staticinfobody`). The header says where each row of the body starts, so BSX never takes them from two mods.

The log says why each file wasn't used.

BSX refuses all these plugins when another mod, such as DMM's `DmmRuntime.asi`, already changes the functions that load game files.

## For plugin authors

The service is for early BSX plugins, because files must be in place before the game opens its archives. Headers: [`bsx/resource_provider.h`](../../bsx/include/bsx/resource_provider.h) and, for reports, [`bsx/resource_report.h`](../../bsx/include/bsx/resource_report.h).

1. Set `BSX_PLUGIN_EARLY` and build for BSX API 3.
2. Inside `bsx_plugin_load`, call `bsx->get_service(BSX_RESOURCE_PROVIDER_SERVICE_V1)`. It returns `NULL` at any other time.
3. Set `caps.struct_size` and call `query_caps`. On `BSX_RES_E_UNSUPPORTED_CAPS`, log `caps.layout_error` and leave your files off. Check that `capability_mask` has every bit you need.
4. Fill in a `bsx_resource_provider_v1` and call `register_provider` once, with all your files. Check the result.

```c
bsx_resource_provider_v1 p = {0};
p.struct_size = sizeof p;
p.api_version = BSX_RESOURCE_PROVIDER_API_VERSION;
p.provider_name = "Better Swords";
p.required_caps = BSX_RES_CAP_REPLACE_EXISTING | BSX_RES_CAP_ENUMERATE;
p.stat = my_stat;           /* size and flags of one file */
p.open = my_open;           /* the same again, plus a handle */
p.read_at = my_read_at;     /* bytes from any offset */
p.close = my_close;
p.enumerate = my_enumerate; /* the list of all your files */

bsx_resource_handle handle = 0;
if (host->register_provider(host->context, bsx->self, &p, &handle) != BSX_RES_HIT)
    bsx->log(bsx->self, BSX_LOG_WARN, "file changes are off, see the line above");
```

[`test_plugin_files.c`](https://github.com/cdal-dev/CDAL/blob/main/bsx/tests/plugins/test_plugin_files.c) is a complete plugin with one file.

### Rules for your files

- **Paths** are lower case, with `/` between folders and no leading slash, for example `ui/shop.css`. At most 1,024 bytes a path and 100,000 files.
- **Give the list.** BSX reads `enumerate` once, during registration, from an empty prefix and cursor 0, and checks each file with `stat`. The list, the sizes and the flags must stay the same afterwards. A plugin without `enumerate` can only register when no other plugin does, and can only replace files.
- **Each file** has either `BSX_RES_ENTRY_FLAG_REPLACE` (the game has it) or `BSX_RES_ENTRY_FLAG_ADD` (it doesn't). For a group, add `BSX_RES_ENTRY_FLAG_ATOMIC` and give its files the same `atomic_group_id`, not 0. Group numbers are your own; other plugins can use the same ones.
- **Give uncompressed bytes.** BSX passes the game the size from `stat`.
- **Callbacks** run on the game's loading threads, several at once. Don't call the service or wait for the game thread in them, and don't let an exception out.
- **A failed read is final.** After one, BSX fails every further read of your plugin's files until the game restarts, and never gives the game its own file instead: half of a mod's files is worse than an error. Other plugins' files go on working.
- `read_async` is optional. Call `on_done` exactly once, on any thread. The game's thread waits for it. `poll_inline` is only valid until `read_async` returns; later, look at `cancel_flag`.
- `accepted` tells you the game took the bytes. Don't report your files as working before the first call.
- `unregister_provider` waits for your running reads, then gives your files to the next plugin in the order. If your plugin fails to load or a callback of it crashes, BSX does this for you.

### What it doesn't cover

- Merging two mods' changes to one file.
- Files the game doesn't read through its package loader, and the first look at the archives when the game starts.

## Reading the order and the conflicts from code

`BSX.ResourceReport/1` is read only and works from any thread. BSX plugins get it with `bsx->get_service`, other `.asi` mods with [`bsx_get_service`](INTEROP.md#3-c--asi-plugins-calling-bsx-services).

```c
const bsx_resource_report_v1* r = bsx->get_service(BSX_RESOURCE_REPORT_SERVICE_V1);
for (uint32_t i = 0; r && i < r->conflict_count(); ++i) {
    bsx_resource_conflict_v1 c;
    c.struct_size = sizeof c;
    if (r->conflict_at(i, &c) == BSX_OK) show(c.path, c.loser, c.winner, c.reason);
}
```

`provider_at` lists the plugins, weakest first, with how many of their files are used. `revision` changes with every registration: read it before and after a pass, and start again if it moved.

## How it works

This part is for maintainers. The code is in `bsx/src/resource_order.cpp` (who wins), `resource_provider.cpp` (registration and reads) and `resource_package.cpp` (the game's side).

BSX hooks six game functions through CDAL's shared hook manager, when the first plugin registers. Another mod's hook that is already there makes BSX refuse; one that comes later joins the chain. The hooks stay after the last plugin leaves, and pass everything through.

| ID | What the service relies on |
|---|---|
| 3414 `FindEntryIndex` | Hooked. BSX answers only the calls that ask whether a file exists, with all three outputs null. |
| 5114, 5115 (map slots 5 and 6) | Hooked. They give a file's size and call 3414 at `+0x2F`. |
| 5116 `ReadInfo` | Hooked. RCX map, RDX name, R8 archive name, R9 the 20-byte descriptor: offset, stored size, decoded size, codec byte, three group bytes, hash. |
| 6681 `ReadRaw` | Hooked. RCX job or null, RDX file, R8 scratch buffer, R9 destination; capacity, size and offset on the stack. |
| 6683 `EnumeratePaths` | Hooked. Argument five is the sink; its slot 1 takes a full path. |
| 6682 `OpenPackageFile` | Read only. Calls 5116 at `+0x57`, keeps the name at `file+0x28` and the descriptor at `file+0x30`. |
| 5259, 5260, 6167 (worker) | Read only. 6167 calls 6681 at `+0x48` with no job, 5259 at `+0x280` with one. 5260 allocates the buffer. |
| 1127, 6113 | Make and release the game's strings. |

For a file from a plugin, `ReadInfo` returns offset `UINT32_MAX`, the plain codec, and a hash that names the plugin. `ReadRaw` sees that mark and asks that same plugin for the bytes, also when the order has changed in between. If the plugin is gone, the read fails. An added file borrows the archive name of `iteminfo.staticinfoheader`, because the game opens a real archive for each file. Without that file the added one can't be opened.

BSX compares the instructions it relies on with the running game before it offers the service. All twelve IDs must be in the build's `checked_ids`. Patch day carries them forward together or not at all; see [Enabling BSX gates on a new build](../maintainers/MAINTAINING.md#enabling-bsx-gates-on-a-new-build). They were compared offline on 1.0.0.4090.
