# Contract adapters design (mechanical ABI and register shifts)

> [!NOTE]
> Implemented architecture and maintenance reference for contract adapters. Covers the closed set of 6 declarative adapter kinds, source and `.cdal` binary layout, C ABI 10 and shared hook-chain semantics, Wave 1 carry-forward, Wave 2 review-only AI proposals, and historical coverage.

## 1. Problem and goal

CDAL promises mod authors that when `CrimsonDesert.exe` updates, CDAL updates its database once and mods keep working without a new mod release. That holds when code moves or a function's prologue shifts slightly, because the same CDAL ID keeps resolving to the new address.

It fails when a game update keeps the underlying operation intact but makes a mechanical change to the contract: adding an output pointer argument, shifting later registers right, renaming a register at a mid-hook instruction site, or shifting registers at a call site. Today CDAL labels the old ID `changed-meaning`, withholds its address, and adds a new ID with the new contract ([PF-120](../pitfalls/README.md#pf-120-queuerequest-took-a-result-pointer-and-frame-event-vtables-lost-their-rtti-names-on-1003999)). Every mod using the old ID switches its feature off and waits for its author to publish an update ([PF-121](../pitfalls/README.md#pf-121-an-enrolled-mod-that-needed-its-authors-update-looked-like-it-only-waited-for-cdal)).

Real cases from game build `1.0.0.3999` (2026-12-10; see [the builds list](../reference/builds.md)):

| Old ID | What changed on `1.0.0.3999` | New ID | Affected consumers |
|---|---|---|---|
| `39` `LoadingManager::QueueRequest` | Was `void fn(manager RCX, request RDX)`. Now `u32* fn(manager RCX, u32* result_out RDX, const Request* R8)`, returning `result_out`. Same body, extra out-pointer inserted at position 1. | `6322` `LoadingManager::QueueRequestOut` | Crimson FastLoad (function hook + entry mid hook), BSX (`LOAD_REQUEST`, `LOAD_REQUEST_AFTER`, `SAVE_LOADED`) |
| `43` `SaveGame::LoadSlot_QueueCall` | Call site of `39` inside `LoadSlot`: passes `result_out` in `RDX` and `request` in `R8`. Callers check return address `ID + 5` to recognize save loads. | `6323` `SaveGame::LoadSlot_QueueRequestOutCall` | Crimson FastLoad |
| `5665` `LoadingManager::Finish_StateWrite_Store` | Code ID at the terminal store: manager register moved from `RDI` to `RBX` (`mov byte [rbx+0x254], 0x19`). | `6325` `LoadingManager::Finish_StateWrite_StoreRbx` | Mid hooks reading the manager register |
| `334` `ClientActor::GetCutsceneHandle` | Removed with actor vtable slots 139-142; caller now acquires the owner's read scope and calls a new getter on the owner. | `6324` `ClientSequencerStageManager::GetCutsceneHandle` | Parley, Havok Physics (fixed in BSX Lua services, not adapters) |

**Goal:** Keep old IDs working through declarative, runtime-generated contract adapters inside `cdal.dll` whenever a change is purely mechanical (`39`, `43`, `5665`), so an ID-clean mod built against the old ID keeps working after a CDAL update without a mod release. Semantic changes and removals (`334`) stay `changed-meaning` and are handled in BSX or BSX Lua services.

## 2. Caller scope and real-world limits

Contract adapters target **ID-clean callers**:

- Lookups via `cdal_address(id)`, `cdal_address_by_name(name)`, `cdal_lookup(id, &info)` (reading `info.address`), `cdal::address(id)`, or `cdal::ptr<T>(id)`.
- Hooks via `cdal_hook_function_id`, `cdal_hook_mid_id`, `cdal::hooks::FunctionHook::install`, or `cdal::hooks::MidHook::create`.
- Address-based hook calls (`cdal_hook_function`, `cdal_hook_mid`) when passed the exact thunk address previously returned by `cdal_address(id)` for a function adapter: `cdal.dll` recognizes its own thunk address and routes the hook onto the underlying target site automatically.

### Why already-shipped mods can still require one cleanup release

Adapters cannot rescue mods that bypass CDAL's abstractions:

1. **Computing `module + info.value` as an in-image RVA.** An adapted function call thunk lives in allocated executable memory outside `CrimsonDesert.exe`, so it has no in-image RVA (`info.value` is `0`). A mod that treats `info.value` as an RVA inside `SizeOfImage` and calls `cdal_hook_function(base + info.value, ...)` skips the adapter contract. Auditing `Crimson-FastLoad` (`src/addresses.cpp`, `src/hooks.cpp`) showed that it resolves `info.value`, bounds-checks `info.value + adjust < image_size`, and hooks `base + rva` instead of calling `cdal_address(id)` and `cdal_hook_*_id`.
2. **Private byte witnesses inside game functions.** `Crimson-FastLoad` (`src/addresses.cpp` `loading_layout3663` and `shared/fast_start.cpp` `loading_layout_witness`) checks hardcoded byte sequences inside `QueueRequest` (`0x1c`, `0xa6`, `0xc7`, `0x4aa`) and `LoadingManager::Finish` (`0x16`, `0x24`), including `[rdi+0x24c]` and `mov r9, rcx`. Any register rename, argument insertion, or struct offset shift inside those functions fails the mod's private witness even when CDAL adapts the entry contract.
3. **Hardcoded struct offsets instead of `offset` IDs.** `Crimson-FastLoad` hardcodes `LoadingManager::Progress = +0x24C`, which moved to `+0x254` on `1.0.0.3999` (tracked by CDAL offset ID `248`).

Once a mod cleans up those three patterns (hooks by ID or `cdal_address`, removes private in-body witnesses in favor of CDAL signatures/`expect` checks, and reads moved fields via `cdal_value` on `offset` IDs), future mechanical contract changes stay transparent with zero mod release. Guidance for mod authors is in [MOD_AUTHORS.md](../guides/MOD_AUTHORS.md#hooking).

## 3. Historical coverage across past patches

Searching all `db/builds/*.json` files and `docs/pitfalls/README.md` through build `1.0.0.3999` finds **158** unique IDs ever labelled `changed-meaning` (**155** still marked `changed-meaning` on `1.0.0.3999`, plus **3** earlier-only IDs `3043`, `3140`, `3143`), alongside **30** `removed` IDs on `1.0.0.3999`:

| Kind (on `1.0.0.3999`) | Total `changed-meaning` | Mechanical adapter candidate | `GetByRow` / `GetByRowValue` refactor | Layout / semantic / removal / unclassified |
|---|---|---|---|---|
| `function` | 55 | **4** (`39`, `177`, `601`, `681`) | 35 (`PF-006`, `PF-074`) | 16 (9 layout/semantic/removed, 7 address-only unclassified) |
| `code` | 94 | **1** `return_address_map` (`43`) + **1** confirmed `reg_alias` (`5665`) + small subset of reg-only shifts (e.g. `5952`) | 52 (`GetByRow` call sites) | 40 (branch inversions like `2975`, inlined bodies like `2450`, stride/frame rewrites, unclassified) |
| `offset` | 4 | 0 | 0 | 4 (`451`, `457`, `3704`, `3706`) |
| `data` | 1 | 0 | 0 | 1 (`4708`) |
| `vtable` | 1 | 0 | 0 | 1 (`1898`) |

Notes on the `function` breakdown:

- **`insert_arg` candidates (`4`):**
  - `39` `LoadingManager::QueueRequest` -> `6322` (inserted `u32* result_out` at position 1, returned `result_out`).
  - `177` `UiControl::SetText` (gained 4th byte arg `R9B = 6` on `1.0.0.3840`).
  - `681` `Travel::CheckSceneNodeAvailability` (gained 4th `u32` arg `R9D = 0` on `1.0.0.3663`).
  - `601` `Appearance::BuildPartInOut` (gained `R8B` flag, shifting `R8` -> `R9` and stack arg; combinable with `insert_arg` at `pos = 2`).
- **`GetByRow` / `GetByRowValue` (`35` functions, `52` code sites):** On `1.0.0.3392`, `1.0.0.3663`, and `1.0.0.3840`, table lookups alternated between `const u16*` adapters and `(manager_ptr, u16_val)` workers that also moved the global manager load to callers and replaced `sEmptyRow` fallback with `NULL`. None of the enrolled mods in `db/mods/` depend on those 35 IDs directly (BSX Lua uses `6137`, `5689`, and `5690` instead). Handling global pointer loads plus null-to-empty-row fallbacks is non-mechanical and stays out of scope for v1.
- **Non-adaptable functions (`16`):** Record layout growth (`170`, `171`: `0x68 -> 0x78` bytes), deleted/inlined functions (`227`, `260`, `334`), changed return semantics (`3638` now returns count instead of bool), changed container/args (`173`, `1291`, `3413`), and 7 `Unclassified::*` / slot functions (`4895`-`4897`, `4900`, `4902`, `5490`, `6107`) with no verified prototype.

**Assessment:** Even though raw historical totals are dominated by the one-time `2.05`/`2.06` `GetByRow` refactor, the mechanical cases (`39`, `43`, `5665`) directly broke Crimson FastLoad's core feature and BSX's loading/save-load hooks on `1.0.0.3999`. Keeping v1 focused on the 6 small mechanical adapter kinds covers those critical breaks with minimal runtime complexity.

## 4. Closed set of adapter kinds and non-goals

Adapter machine code lives exclusively in `cdal.dll`, never in `.cdal` or JSON data. Data selects one kind from a closed enum and supplies validated parameters. Chained adapters (an adapter targeting another adapted ID) are forbidden.

| Kind | Applies to | Parameters | Runtime behavior |
|---|---|---|---|
| `insert_arg` | `function` | `pos` (`0..7`), `source` (`out_ptr` or `const`), `out_size` (`1\|2\|4\|8`), `default_out` (`u64`), `returns_out_ptr` (`bool`), `const_size` (`1\|2\|4\|8`), `const_value` (`u64`), `old_arity` (`0..8`) | Call / `original()`: inserts synthesized `&tmp` (zero/default-initialized) or constant at `pos`, shifts old args `[pos..old_arity-1]` right by 1. Inbound detour: extracts old args skipping `pos`, saves caller's `out_ptr` in TLS frame, returns `saved_out_ptr` in `RAX` if `returns_out_ptr` (writing `default_out` to `*saved_out_ptr` if detour skipped `original()`). |
| `move_arg` | `function` | `old_arity` (`1..8`), `perm` (bijection mapping each old arg index `0..old_arity-1` to new arg index) | Permutes argument registers/stack slots cleanly across Win64 ABI boundaries for calls, `original()`, and inbound detours. |
| `drop_arg` | `function` | `pos` (`0..7`), `old_arity` (`1..8`), `default_value` (`u64`) | Call / `original()`: drops arg at `pos` and shifts later args left by 1. Inbound detour: inserts `default_value` at `pos` and shifts new args right so old detours receive `old_arity` arguments. |
| `return_ptr_to_value` | `function` | `out_pos` (`0..3`), `out_size` (`1\|2\|4\|8`), `direction` (`out_ptr_to_scalar` or `scalar_to_out_ptr`), `old_arity` (`0..8`) | Converts between a hidden `out_ptr` parameter and a direct scalar return in `RAX`/`EAX`/`AL` (for `out_ptr_to_scalar`: call allocates stack temp, calls target, returns loaded value; inbound detour takes caller's `out_ptr`, calls old detour, stores scalar result to `*out_ptr`, returns `out_ptr` in `RAX`). |
| `reg_alias` | `code` | `aliases`: non-empty list of `{old_reg, new_reg}` (`RAX`..`R15`, `XMM0`..`XMM15`, `RFLAGS`) with distinct `old_reg` and distinct `new_reg` | For `cdal_hook_mid_id`: snapshots incoming `cdal_context`, populates every `old_reg` from the corresponding `new_reg` before calling callback, writes modified `old_reg` values back to `new_reg` on return (handling swaps/cycles without clobbering), and every other register the callback changed to itself. `cdal_address` returns `0`. |
| `return_address_map` | `code` | `insn_len` (`1..15`, e.g. `5` for `E8 rel32`), optional `reg_aliases` (same shape as `reg_alias`) | Verifies target instruction length equals `insn_len` (when disassemblable, else fails closed). `cdal_address` returns real target call-site address so `addr + insn_len` matches the stack return address. `cdal_hook_mid_id` projects `reg_aliases`; `cdal_patch_id` fails closed. |

A function adapter that moves an argument between a register and the stack (`601` at `pos = 2`, `old_arity = 4`: old argument 3 goes from `R9` to the fifth slot) must say which old arguments are floats in `float_args`, next to `params`, `[]` for none. The thunk moves the integer register there and can't see that a caller passed `XMM3`, so `validate` refuses a float at such a position.

### Explicitly out of scope (non-goals)

The following changes must remain `changed-meaning` or `removed` and must never receive an adapter:

- Deleted functions or vtable slots (`334`), or functions where callers must acquire locks or resolve a different object (`6324`).
- Struct layout or field-type shifts (`170`, `171`, `451`, `457`, `3704`, `3706`).
- Global-singleton-load + null-fallback refactors (`GetByRow` / `GetByRowValue`).
- Inlined bodies (`260`), semantic polarity/condition inversions (`2975`, `3638`), or unknown/unverified prototypes (`Unclassified::*`).
- Byte patches. `Patch::create` checks the ID before applying any offset. `cdal_patch_id` refuses an adapted ID and `cdal_patch` refuses the thunk address itself.

## 5. C ABI, lookup behavior, and runtime hook design

### C ABI (`include/cdal/cdal.h`, `CDAL_API_VERSION` raised from `9u` to `10u`)

All additions are append-only:

1. Append `CDAL_STATUS_ADAPTED = 4` to `enum cdal_status`.
2. Append `#define CDAL_BUILD_HAS_ADAPTERS 0x10u` alongside `CDAL_BUILD_BSX_CHECKED`.
3. Append an inspection struct and lookup function for diagnostics, Studio, and tools:
   ```c
   typedef enum cdal_adapter_kind {
       CDAL_ADAPTER_NONE = 0,
       CDAL_ADAPTER_INSERT_ARG = 1,
       CDAL_ADAPTER_MOVE_ARG = 2,
       CDAL_ADAPTER_DROP_ARG = 3,
       CDAL_ADAPTER_RETURN_PTR_TO_VALUE = 4,
       CDAL_ADAPTER_REG_ALIAS = 5,
       CDAL_ADAPTER_RETURN_ADDRESS_MAP = 6
   } cdal_adapter_kind;

   typedef struct cdal_adapter_info {
       uint32_t struct_size;
       uint32_t id;
       uint32_t target_id;
       cdal_adapter_kind kind;
       int checked;
   } cdal_adapter_info;

   CDAL_API cdal_result cdal_lookup_adapter(uint32_t id, cdal_adapter_info* out);
   ```
4. `CDAL_HOOKS_API_VERSION` stayed `2u` for adapters (no new hook exports needed because existing `cdal_hook_*` and `cdal_hook_*_id` functions handle adapted IDs and registered thunk addresses).

### Lookup, calls, and header-only behavior

- **Function adapters (`39 -> 6322`):**
  - `cdal_lookup(39, &info)` sets `info.ok = 1`, `info.status = CDAL_STATUS_ADAPTED`, `info.kind = CDAL_KIND_FUNCTION`, `info.value = 0` (never a fake RVA), and `info.address = <call_thunk>`.
  - `cdal_address(39)` returns `<call_thunk>`.
  - `<call_thunk>` is lazily allocated once per adapted ID (process lifetime, same executable allocator pool as `Stub` in `src/cdal_hooks.cpp`). Calling `<call_thunk>` invokes `target_addr` (`6322`), so if any mod hooks `6322` (or `39`), the direct call automatically flows through `Site(6322)`'s hook chain.
  - For `39 -> 6322` (`insert_arg` at `pos = 1`, `out_ptr`, `out_size = 4`, `default_out = 0`, `returns_out_ptr = true`): the call thunk reserves aligned stack space + 32-byte shadow space, stores `u32 tmp = 0`, moves `R8 = RDX` (old `request`), sets `RDX = &tmp` (`result_out`), calls `target_addr`, cleans up stack, and returns cleanly (`void` old contract).
- **`reg_alias` code adapters (`5665 -> 6325`):**
  - `cdal_require({5665}, 1, ...)` succeeds (`CDAL_OK`).
  - `cdal_lookup(5665, &info)` sets `info.ok = 1`, `info.status = CDAL_STATUS_ADAPTED`, `info.kind = CDAL_KIND_CODE`, `info.value = 0`, `info.address = 0`.
  - `cdal_address(5665)` returns `0` and sets `cdal_last_error()` to explain that `reg_alias` requires `cdal_hook_mid_id` (raw-address hooks, patches, and `read_original` fail closed).
- **`return_address_map` code adapters (`43 -> 6323`):**
  - At load/resolve time, `cdal.dll` verifies the instruction at `target_addr` decodes with length `insn_len` (using Zydis, already linked by `cdal_hooks.cpp`). If decoding fails or length mismatches, the adapter fails closed (`CDAL_E_UNRESOLVED`).
  - `cdal_lookup(43, &info)` sets `info.ok = 1`, `info.status = CDAL_STATUS_ADAPTED`, `info.kind = CDAL_KIND_CODE`, `info.value = rva(6323)`, `info.address = target_addr`.
  - `cdal_address(43)` returns `target_addr`, so `cdal_address(43) + 5` equals the live return address on the stack inside `QueueRequestOut` (`6323 + 5`).
  - `cdal_patch_id(43, ...)` is refused (`CDAL_E_HOOK_FAILED`).
- **`cdal_build_supports(id, require_checked)`:**
  - Exact database match (`exact_ == true`): returns `1` when `require_checked == 0` and the adapter is active and its target resolved/verified. When `require_checked != 0`, returns `1` only if the adapter entry itself is marked `checked: true` (and its target is checked). Never scans (`allow_scan` path has no adapters).
- **Header-only `cdal.hpp` (without `cdal.dll`):**
  - Has no executable thunk allocator or hook manager, so adapted entries remain `Status::Missing` / `ok = false` in header-only mode (`"requires cdal.dll for contract adapter"`).

### Shared hook chain, re-entrancy, and mid hooks (`src/cdal_hooks.cpp`)

1. **Single chain at the target site:**
   - `cdal_hook_function_id(39, detour, &original, &opt, &handle)` resolves `39 -> 6322` and installs onto `Site(6322)`. If a caller passes `cdal_address(39)` (the call thunk) to `cdal_hook_function(addr, ...)`, a lookup in the adapter thunk table maps it back to ID `39` -> `Site(6322)` in the same way.
   - Hooks on `39` and hooks on `6322` live in the exact same `Site(6322)::chain`, sorted by `(priority, seq)`.
2. **Inbound and outbound wrappers per adapted `Entry`:**
   - Each adapted `FunctionHook` entry allocates two process-lifetime machine-code wrappers:
     - **Inbound wrapper (`Entry::detour` in `Site(6322)`'s chain):** converts new ABI -> old ABI, pushes an on-stack `AdapterCallFrame` (`entry_tag`, `saved_out_ptr`, `called_original = 0`) onto a lock-free `thread_local` intrusive stack (`t_adapter_head`), invokes the mod's old-shape `detour`, pops the frame, and converts return/out-pointer back to the new ABI.
     - **Outbound wrapper (`*original` returned to the mod):** when called from inside the detour on the same thread (top matching frame for `entry_tag`), pops/uses `saved_out_ptr` (on first call; if a detour calls `original()` a second time, allocates a fresh stack temp `u32` initialized to `default_out`), sets `called_original = 1`, converts old ABI -> new ABI, and tail-calls/calls `Entry::next` down the rest of `Site(6322)`'s chain. When called outside the detour, allocates a stack temp `u32` initialized to `default_out`.
   - **Early return (when detour skips `original()`):** if `called_original == 0` when the inbound wrapper regains control from the mod's detour, the wrapper writes `default_out` (for `39`, `(u32)0`) to `*saved_out_ptr` (when non-null) and returns `saved_out_ptr` in `RAX` when `returns_out_ptr == true`. Callers like `SaveGame::LoadSlot` (`test eax, eax` on `*result_out` after `call QueueRequestOut`) never read uninitialized stack memory.
3. **Exception unwind, stack alignment, `LastError`, and volatile preservation:**
   - Each inbound wrapper registers `RUNTIME_FUNCTION` + `UNWIND_INFO` (`UNW_FLAG_UHANDLER`) via `RtlAddFunctionTable` (the same proven pattern used in `bsx/lua/rules.cpp` for `after_thunk`), whose handler pops any `AdapterCallFrame` entries at or below the unwinding stack pointer so SEH/C++ exceptions never leave dangling pointers in `t_adapter_head`.
   - Every thunk preserves 16-byte stack alignment before `call` + 32-byte Win64 shadow space, makes zero Win32 API calls on the hot path (preserving `GetLastError()` across wrapper entry/exit, critical for Crimson FastLoad's `GetLastError()` save/restore around `original_queue`), and saves/restores non-argument volatiles where LTCG callers rely on them ([PF-069](../pitfalls/README.md#pf-069-after-call-thunks-clobbered-ltcg-caller-reused-volatile-registers)).
4. **`MidHook` on adapted `function` entries (`39 -> 6322`):**
   - Supported automatically when the function adapter only permutes/shifts register arguments (`insert_arg`/`move_arg`/`drop_arg` affecting only `RCX`/`RDX`/`R8`/`R9` with no stack shifts or pointer dereferences).
   - The mid-hook entry attaches to `Site(6322)`'s mid-hook gate (`Entry::adapter_id = 39`, `Site(6322)`). Inside `run_mid_calls`, before invoking that callback, `cdal_hooks.cpp` applies the `reg_alias` projection (`ctx.rdx <-> real r8` for `39 -> 6322`) on a scratch copy of `cdal_context`, keeping `ctx.rsp` untouched so `[ctx.rsp]` still yields the real game caller's return address (preserving BSX's `LOAD_REQUEST` / `SAVE_LOADED` hooks and FastLoad's `queue_entry_hook`). On return, modified projected registers write back to the live `cdal_context`.
   - Function adapters that shift stack arguments or dereference pointers refuse `cdal_hook_mid_id` with `CDAL_E_HOOK_FAILED`.
5. **Logging, `cdal_hook_at`, and crash notes:**
   - `hooks.log` records: `hook function exe+0x8D8FB0 (LoadingManager::QueueRequest -> LoadingManager::QueueRequestOut, insert_arg) owner=... priority=...`.
   - `cdal_hook_info` reports `id = 39` (the requested ID), `name = "LoadingManager::QueueRequest"`, and `target = address(6322)` so conflict checks and chain indices reflect the real shared site.
   - Crash-note symbolication registers adapter thunks alongside game symbols so a fault inside an adapted call/detour names the ID and owner instead of `(not in any module)`.

## 6. Source database format, validation, and `.cdal` binary layout

### Source JSON (`db/builds/<build>.json`)

Build files add an optional top-level `"adapters"` object, keyed by numeric old ID string in numeric order:

```json
"adapters": {
  "39": {
    "target": 6322,
    "kind": "insert_arg",
    "params": {
      "pos": 1,
      "source": "out_ptr",
      "out_size": 4,
      "default_out": 0,
      "returns_out_ptr": true,
      "old_arity": 2
    },
    "checked": false
  },
  "43": {
    "target": 6323,
    "kind": "return_address_map",
    "params": {
      "insn_len": 5,
      "reg_aliases": [
        {"old": "rdx", "new": "r8"}
      ]
    },
    "checked": false
  },
  "5665": {
    "target": 6325,
    "kind": "reg_alias",
    "params": {
      "aliases": [
        {"old": "rdi", "new": "rbx"}
      ]
    },
    "checked": false
  }
}
```

### `cdal validate` invariants

1. An adapted old ID must be active in `db/symbols/*.json` and must **not** appear in `values`, `unavailable`, `quarantined`, or `bsx_held` on the same build.
2. `target` must be an active ID of the same `kind` (`function -> function`, `code -> code`), must have a `resolved` or `verified` entry in `values` on the same build, and must not itself appear in `adapters` (no chaining/cycles).
3. The target symbol must have a valid `game_code` record with `agreed_runs >= 2` and an `expect`-guarded (or body-verified) signature for the build, proving the contract of the target address.
4. `kind` must be one of the 6 closed kinds and `params` must pass strict per-kind schema validation (valid register tokens, bijective aliases/permutations, `out_size`/`const_size` in `{1, 2, 4, 8}`, `1 <= insn_len <= 15`).
5. `checked: true` is allowed only if `target` is also in the build's `checked_ids` (or explicitly signed off by audit).

### Binary `.cdal` layout and old-`cdal.dll` backwards compatibility

Inspection of `include/cdal/cdal.hpp` (`Database::from_bytes`) established a hard compatibility constraint: existing `cdal.dll` builds (0.7 to 0.8.3) assert that the optional `CHKD` trailer ends at exact EOF (`at + 12 + count * 4 == n`). Appending an adapter chunk after `CHKD` would cause older `cdal.dll` runtimes to reject the entire `.cdal` database with `"checked-ID count"`.

In contrast, `Database::from_bytes` reads `entries_offset`, `sigs_offset`, and `strings_offset` independently and ignores unknown header `flags` bits. Placing the optional `ADPT` chunk **between `Signatures` and `Strings`** preserves exact `CHKD` EOF alignment for all existing `cdal.dll` runtimes:

```
Header (64 bytes): format = 1; flags bit 4 (0x10) = has_adapters
  [Entries: entry_count * 24 bytes]
    (Adapted old IDs are stored with status = 0 Missing, sig_count = 0, value = 0)
  [Signatures: sig_count * 16 bytes]
  [ADPT chunk, present iff flags & 0x10]
    0   char[4] magic "ADPT"
    4   u32     version = 1
    8   u32     count (strictly increasing by old_id)
    12  u32     reserved = 0
    16  AdapterRecord[count] (32 bytes each, little-endian)
  [Strings: strings_offset .. strings_offset + strings_size]
  [Optional CHKD trailer at strings_offset + strings_size .. EOF, iff flags & 0x04]
```

Each 32-byte `AdapterRecord` is fixed-width and requires zero string allocations:

- `+0` `u32 id` (old ID), `+4` `u32 target_id` (new ID), `+8` `u8 kind` (`1..6`), `+9` `u8 flags` (bit 0 = `checked`, bit 1 = `returns_out_ptr`, bit 2 = `source_is_const`, bit 3 = `scalar_to_out_ptr`), `+10` `u8 old_arity`, `+11` `u8 param_a` (`pos` / `out_pos` / `insn_len` / `alias_count`), `+12` `u8 param_b` (`out_size` / `const_size` / `reg_alias_count`), `+13..+15` reserved (`0`), `+16..+31` `u8 payload[16]` (`u64` immediate/default in bytes `0..7` with zero padding for `insert_arg`/`drop_arg`; permutation bytes `0..old_arity-1` for `move_arg`; up to 8 `(old_reg, new_reg)` byte pairs where `0..15` = GPR, `16..31` = XMM, `32` = `RFLAGS` for `reg_alias`/`return_address_map`).

**How old `cdal.dll` behaves:** Every `cdal.dll` from `0.1` to `0.8.3` opens the new `.cdal` file cleanly, ignores `flags & 0x10` and the gap between `Signatures` and `Strings`, validates `CHKD` at EOF, and sees every adapted old ID as `status = 0 (Missing), sig_count = 0`. It fails closed on those IDs exactly as today. Both `python/cdal_tools/binfmt.py` and `include/cdal/cdal.hpp` implement the exact same `ADPT` parser/validator and are tested in `python/tests/test_adapters.py` and `tests/cpp/test_core.cpp` (`test_adapters`).

## 7. Statuses, Hub, and patch-day workflow

### Catalogs and Hub (`docs/reference/ids.*`, `mods.*`, Hub)

- `ids.md`: renders adapted IDs on that build as `**adapted** -> \`<TargetName>\` (<target_id>)`.
- `ids.json`: sets `"status": "adapted"`, `"value": "0x0"`, and adds `"adapter": {"target_id": ..., "target_name": ..., "kind": ..., "checked": ...}` (`"why_none"` is omitted).
- `mods.json` and Hub (`python/cdal_tools/mods.py`, `python/cdal_tools/site_hub.py`):
  - Adapted IDs count as **available** in `mods.status`, clearing the `Needs a mod update` (`PF-121`) state when a mod's missing IDs are served by adapters.
  - `mods.json` records an informational `"adapted": [{"id": ..., "target": ..., "kind": ...}]` list per build, and the Hub adds a short note ("Works via CDAL adapter; requires updated `cdal.dll`").

### Patch-day automation and safety gates

1. **Players (100% automatic):** Players never approve adapters, toggle INI options, or see prompts. Once `cdal.dll` supports adapters, running `Update CDAL.cmd` (or `Keep CDAL updated.cmd`) updates the `.cdal` database and keeps ID-clean mods working automatically.
2. **Future game patches for existing adapters (Wave 1, 100% automatic):** When `cdal resolve` writes a new build file before analysis, previous `"adapters"` entries are provisionally quarantined (`adapter target <id> awaiting audit`) so validation passes without emitting unaudited adapters. When `patch-analyze` then processes the build, existing `"adapters"` entries from the previous build carry forward automatically into the new build file if and only if:
   - the target ID resolved cleanly on the new build,
   - the value audit reports zero findings, doubt, or layout/prototype drift on the target ID, and
   - `expect`-guarded signatures pass (`same-code`, protector-only rewrite, or clean similarity audit).
   If any check fails, Wave 1 drops the adapter and quarantines the old ID alongside the target ID so `-AutoMerge` never ships an unverified adapter.
3. **Brand-new contract breaks (Wave 2, one maintainer review):** Wave 1 never creates brand-new adapters. When `patch-analyze` or the Auto-Repair AI (see `tools/auto-repair-ai.py`) diagnoses a new `changed-meaning` ID that matches one of the 6 mechanical kinds, it proposes the new target ID (with `game_code`, `agreed_runs >= 2`, and `expect`-guarded signature) plus the candidate `"adapters"` entry in the Wave 2 draft pull request for one maintainer merge. A wrong signature fails closed, whereas a wrong adapter runs live code with rewritten registers or stack slots, so brand-new adapters require explicit review before shipping. (Once a deterministic Capstone disassembly verifier and live mod-lab smoke gate are built, simple provable cases such as `reg_alias` and `return_address_map` can opt into automated Wave 2 confirmation in a later update.)

## 8. Staged implementation plan

1. **PR 1 (merged):** Design document (`docs/maintainers/CONTRACT_ADAPTERS.md`), index/agent links, mod-author ID hygiene guidance in [MOD_AUTHORS.md](../guides/MOD_AUTHORS.md#hooking), [PF-122](../pitfalls/README.md#pf-122-mechanical-contract-changes-still-forced-a-separate-mod-update-even-with-cdal), and `CHANGELOG.md`.
2. **PR 2 (merged):** `"adapters"` validation in `python/cdal_tools/sourcedb.py`, `ADPT` chunk read/write in `python/cdal_tools/binfmt.py` and `include/cdal/cdal.hpp`, `ids.*`/`mods.*`/Hub rendering, and Wave 1 carry-forward in `python/cdal_tools/repair.py` / `cli.py`.
3. **PR 3 (merged):** Raise `CDAL_API_VERSION` to `10u` (`CDAL_STATUS_ADAPTED`, `CDAL_BUILD_HAS_ADAPTERS`, `cdal_lookup_adapter`), implement `insert_arg` call thunks, `FunctionHook` inbound/outbound wrappers with TLS re-entrancy frames and `UNW_FLAG_UHANDLER` unwind tables, and register-projected `MidHook`, proven with 12 C++ tests mimicking `39 -> 6322`.
4. **PR 4 (merged):** Implement `reg_alias` (`5665 -> 6325`) and `return_address_map` (`43 -> 6323`) with Zydis length verification and C++ tests, enable adapters for `39 -> 6322`, `43 -> 6323`, and `5665 -> 6325` in `db/builds/1.0.0.3999.json`, and update `PORTING.md` and `MOD_AUTHORS.md`.
5. **PR 5 (implemented):** Implement `move_arg`, `drop_arg`, and `return_ptr_to_value` in `cdal.dll` plus C++ tests, add Wave 2 candidate adapter proposals (`proposed-adapters.json` / `"adapter"` field) to `tools/auto-repair-ai.py` and carried/dropped adapter reporting in `python/cdal_tools/repair.py`, and close [PF-122](../pitfalls/README.md#pf-122-mechanical-contract-changes-still-forced-a-separate-mod-update-even-with-cdal).
