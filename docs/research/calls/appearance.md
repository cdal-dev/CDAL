# Appearance and outfit call research

**Status: partial.** The item-request calling shapes are now checked on all
seven builds. The descriptor move and native caller-owned temporary items are
also witnessed on all seven. This does not establish a callable name resolver,
refresh, transmog, dye injection, or persistent outfit transaction. No host
service or gameplay test was added. Keep the existing session-only outfit
example and the existing Changes-tier gates.

**Checked** means the described instructions were inspected offline on the
specified images. **Inferred** is an interpretation or proposed behavior.
**Reported** is a statement in a retained mod's documentation, not a game
observation. A relative virtual address (RVA) is an offset in an image; use
CDAL IDs at runtime rather than copying these numbers into code.

The images were 2976, 3392, 3424, 3446, 3460, 3462 and 3479. Each matched
its stored timestamp and image size. The existing signatures for IDs 9, 51,
78, 218, 220, 280, 335, 458, 600, 822 and 1101 had at least one unique
alternative resolving to the stored value on each image; no unique alternative
disagreed. ID 78 uses its second listed alternative on 2976 and its first on
the later builds. This is address evidence, not game validation.

A call-site index (1.7 MB gzip CSV, kept outside the
repository) lists 240,154 decoded relative `call` instructions to
the selected entries, with build, target ID, call RVA and containing unwind range.
The scan covered file-backed executable sections and decoded forward from the
recorded unwind-range start. A decoded instruction is not necessarily
reachable. A range can be a split or protected fragment, not the enclosing
function's real entry. Indirect calls, tail jumps, runtime-generated code,
and unlisted callers through another entry or a thunk are not covered. The
index does **not** identify each caller's thread, lock, argument lifetime or
phase. Those questions remain open, especially for IDs 1101 and 335 with
thousands and hundreds of sites respectively.

## Existing entry witnesses

Each table cell below is **checked** at the named ID; the stored value is an
entry except ID 9, which is an instruction inside ID 600. The `sTable` value
is the address of a pointer, not the table itself. All values are RVAs.

| Build | 9 | 1101 | 51 | 78 | 218 | 220 | 822 |
|---|---|---|---|---|---|---|---|
| 2976 | `A5B435` | `12BECB0` | `6C8CCE8` | `2C7DC00` | `99A390` | `2C87370` | `995B80` |
| 3392 | `B62105` | `1499120` | `70C8E20` | `2F169B0` | `A9BC40` | `2F20C30` | `A96A80` |
| 3424 | `B62905` | `149A250` | `70CAC60` | `2F18330` | `A9C440` | `2F225B0` | `A97280` |
| 3446 | `B629C5` | `149AD60` | `70CDC60` | `2F19C80` | `A9C500` | `2F23F00` | `A97340` |
| 3460 | `B63955` | `149DE70` | `70D1D60` | `2F1D7D0` | `A9D050` | `2F27A50` | `A97E90` |
| 3462 | `B63955` | `149DE70` | `70D2D20` | `2F1DB10` | `A9D050` | `2F27D90` | `A97E90` |
| 3479 | `B63925` | `149DE20` | `70D2D20` | `2F1DAC0` | `A9D020` | `2F27D40` | `A97E60` |

| Build | 280 entry | 280 return of output pointer | 458 entry -> reachable body | Body call to 35 | Body return of output pointer | 335 entry |
|---|---|---|---|---|---|
| 2976 | `507D20` | `508062` | `508090` -> `8CAD4F0` | `8CAD522` | `8CAD6AB` | `35C670` |
| 3392 | `5BC610` | `5BC95D` | `5BC990` -> `8D3A8E0` | `8D3A912` | `8D3AA9E` | `3A5470` |
| 3424 | `5BCEA0` | `5BD1ED` | `5BD220` -> `8EA4810` | `8EA4842` | `8EA49CA` | `3A5570` |
| 3446 | `5BCF10` | `5BD25D` | `5BD290` -> `8CF5470` | `8CF54A2` | `8CF561D` | `3A55B0` |
| 3460 | `5BD8F0` | `5BDC3D` | `5BDC70` -> `8BEEAD0` | `8BEEB02` | `8BEEC84` | `3A5A30` |
| 3462 | `5BD8F0` | `5BDC3D` | `5BDC70` -> `8D24F60` | `8D24F92` | `8D2511B` | `3A5A30` |
| 3479 | `5BD8F0` | `5BDC3D` | `5BDC70` -> `8D61290` | `8D612C2` | `8D61443` | `3A5A30` |

The protected ID-458 entry jumps were followed before classifying the body.
On 3460/3462/3479 ID 280 saves R9W, R8, RDX and RCX, reads the item-view
row at `+8` and index at `+0xCA`, and returns the saved RDX in RAX through
its common exit. ID 458 saves R8W and RDX, tests the actor-type byte, calls
35 on the client branch, and returns the saved RDX through its common exit.
Their existing five-build prototypes are extended to 3462 and 3479. They
remain native request wrappers with borrowed inputs; the calling shape alone
does not prove a safe service phase.

## Gear Hider: name and visibility

1. ID 1101 `pa::IndexedStringA::Intern` takes a writable u32 index pointer
   in RCX and a NUL-terminated byte string in RDX. It initializes the output
   to zero before the null-input branch. The body uses ID 51's global table,
   hashing, allocation and native synchronization; on 3460 its initialization
   begins with `lock cmpxchg` at `149DEC2`. R8D and R9D affect the operation,
   but their full meanings and the usable return value remain unknown. No
   prototype was added. The input bytes must remain readable during the call;
   ownership after a call, teardown and which thread may enter are unproven.
   An index is a table index, not a portable hash or item row. The caller
   index includes 33,190 direct sites on 2976 and 33,985-33,988 per later
   build; their phases and locks have not been individually classified.
2. ID 9 reads the byte at `R8+0x20`; RDX addresses the u32 part key and R9B
   selects the pass. The containing function 600 returns a float and its
   caller consumes a nonnegative decision. The seven-build instruction and
   caller checks corroborate the earlier five-build semantics in
   [Appearance](../APPEARANCE.md); complete coverage of named meshes and
   the thread of each transition are still unknown. The transition is
   caller-owned temporary state, not a persistent part object.
3. An ordinary equipment-change path constructs descriptor lists through 218,
   collects wrappers, and reaches 78. ID 78 also invokes 220 to unlink
   matching wrappers. ID 78's lists contain a count at `+8`; later builds
   consume R9B, while 2976 overwrites its home slot. ID 220 accepts a parent,
   an identity wrapper and two optional output vectors; it returns a removal
   count. The output vectors and wrapper references need their native cleanup.
   Neither function is a scalar `refresh()` operation. The output-list lifetime
   across all paths and all caller-held scopes/locks remain unknown.

The following are **checked** partial witnesses for 1101's third and fourth
inputs. The body saves R8D in its third register home slot and later compares
that saved dword with zero before a branch around an allocation path. It saves
R9D in EDI and later compares it with `0x2FFFF` on an index-selection path.
These instructions narrow the investigation; they do not establish complete
flag, fallback or failure semantics.

| Build | Saved R8D comparison | Saved R9D comparison |
|---|---|---|
| 2976 | `12BF151` | `12BF247` |
| 3392 | `14995E1` | `14996DC` |
| 3424 | `149A711` | `149A80C` |
| 3446 | `149B221` | `149B31C` |
| 3460 | `149E331` | `149E42C` |
| 3462 | `149E331` | `149E42C` |
| 3479 | `149E2E1` | `149E3DC` |

**Proposed service, currently unavailable:** `resolve_part_names(names)` would
accept a bounded list of copied strings and publish copied keys for the current
generation; `request_appearance_rebuild(actor_key, generation)` would request
a native-owned rebuild and return `pending`, then a separately observed
result. No host-owned phase has yet been shown safe for ID 1101 or a rebuild.
Before implementing either, establish R8/R9 and return behavior for 1101,
the table's synchronization/lifetime, the actual refresh entry and native
arguments, and cancellation on load, actor replacement, shutdown or script
reload. An arbitrary FRAME call or an empty synthetic list is not evidence.

## Live Transmog: descriptor and temporary ownership

ID 218 has seven observed positional arguments: context in RCX, pointer to a
u16 part input in RDX, u16 tag in R8W, pointer to a u32 value in R9, then a
byte option, record pointer and output-list pointer at entry stack offsets
`+0x28`, `+0x30`, `+0x38`. On 2976 the last three are accessed at
`RBP+0x230/+0x238/+0x240`; on later builds they are at
`RBP+0x250/+0x258/+0x260`. Some meanings, all possible paths and the
usable return remain unresolved, so no prototype is added.

The following are **checked call-instruction RVAs**. At the common caller,
the part input and u32 input are addresses of native temporaries, the record
is taken from the current native entry, and a pair of pointers to native lists
is assembled on the stack. Do not keep those pointers after the enclosing
call. The other column lists the other linearly decoded direct 218 call sites;
the protected range on later builds is followed into its reachable fragment,
but its whole outer function and calling thread are not identified.

| Build | Common call to 218 | Other direct 218 calls | 218 call to 166 | Following temporary cleanup entry |
|---|---|---|---|---|
| 2976 | `9813B5` | `665032`, `865A84` | `99B58A` | `465330` |
| 3392 | `A8202D` | `990CAFC` | `A9CE7A` | `5094F0` |
| 3424 | `A8282D` | `9A87EC4` | `A9D67A` | `5097F0` |
| 3446 | `A828ED` | `97E7D38` | `A9D73A` | `509860` |
| 3460 | `A8343D` | `97E84C5` | `A9E28A` | `50A220` |
| 3462 | `A8343D` | `9838881` | `A9E28A` | `50A220` |
| 3479 | `A8340D` | `98DB544` | `A9E25A` | `50A220` |

At each 218 call to ID 166, the output element address is list data plus
count times `0x70`, the source is a local wrapper, and the count is increased
after the call. ID 166 **moves**, rather than shallow-copies, wrapper members.
The following cleanup receives that moved-from local; on 3460 its body clears
and releases owned members and reference counts before a tail call. The
enclosing list's allocator, final owner, complete failure cleanup and delayed
consumers remain unproven. This shows one native transfer, not a recipe for
inventing a replacement descriptor.

ID 822 reads the first u16 of its descriptor and also reads a u16 at `+0xC`.
All three checked direct callers construct a temporary item with ID 119,
pass that item in R8 and a stack descriptor in RDX, then call ID 122 on the
temporary after 822 returns. At 3460 the three caller sites initialize a
descriptor row, byte `+2` to 2, dword `+8` to `0xFFFFFFFF`, and a word at
`+0xC`; that does not establish a complete descriptor layout or make these
values valid for an arbitrary operation. ID 822 takes native scopes, updates
component lists and can reach ID 138. Its result and full retention contract
remain unknown. The [later visual equipment checks](../INVENTORY_DYE.md#visual-equipment-overrides)
cover duplicate rows, removal, the live equipped item and temporary dye copies.

| Build | Three 822 call sites | Item constructor 119 | Item destructor 122 |
|---|---|---|---|
| 2976 | `6204E5`, `6D859A`, `BD2293` | `24097A0` | `240AF60` |
| 3392 | `6DDF86`, `7A6DAA`, `CF76DB` | `25F44C0` | `25F5B50` |
| 3424 | `6DE806`, `7A754A`, `CF7EDB` | `25F5770` | `25F6E00` |
| 3446 | `6DE7F6`, `7A753A`, `CF7F9B` | `25F6920` | `25F7FB0` |
| 3460 | `6DF396`, `7A7EDA`, `CF93DB` | `25FA0A0` | `25FB730` |
| 3462 | `6DF396`, `7A7EDA`, `CF93DB` | `25FA3B0` | `25FBA40` |
| 3479 | `6DF396`, `7A7EDA`, `CF93AB` | `25FA360` | `25FB9F0` |

**Proposed service, currently unavailable:** `request_transmog(actor_key,
slot, target_definition)` would accept copied identifiers, revalidate the
actor and current slot on a proven appearance phase, build a replacement with
the native constructor/move/cleanup sequence, and distinguish request from
observed completion. Cancel on generation or actor changes, reload and timeout.
The replacement construction, descriptor ownership and correct native phase
are not known. Do not call 822 or 218 with a guessed record or retain a list
from an earlier call.

## HAWT Swap: dye-check leads and records

The retained DyeUnlock documentation **reports** an `isDyeable` bypass and
injection of channels derived from overlay data. The compared byte's name and
the effect of changing it are not established by these native instructions.

On 2976, eleven decoded `cmp byte [rax+0x1FA],0` / `je` candidates follow a
call to existing ID 95 `ItemInfo::GetByRow`; RAX is therefore a borrowed
ItemInfo row or the shared empty row on those paths. Their RVAs are `993C10`,
`9E1B49`, `F8A435`, `F8B9C9`, `F8CDF6`, `F8E5ED`, `F8F1E4`, `F94625`,
`2AD87B3`, `2B6B499` and `2BA6286`. Two other comparisons have `jne`, and a
further byte match at `123DDFF` was not a decoded boundary. None has been
identified as the unique counterpart of the later site. ID 95 may load a
definition; do not treat its return as a permanent writable object.

| Build | Later decoded compare RVA | Conditional jump target |
|---|---|---|
| 3392 | `6DCA13` | `6DD038` |
| 3424 | `6DD293` | `6DD8B8` |
| 3446 | `6DD283` | `6DD8A8` |
| 3460 | `6DDE23` | `6DE448` |
| 3462 | `6DDE23` | `6DE448` |
| 3479 | `6DDE23` | `6DE448` |

On these six later builds, the containing routine saves incoming R9 in R15,
examines a type byte through `R15+0x88`, and on this branch obtains RAX via
`[[R15+0x68]+0x30]+0x450` before the comparison. Unlike the 2976 candidates,
there is no immediately preceding ID-95 call. The identity of the final
object, the role of the branch, and the relation to the plugin's intended
check are **unresolved**. No new ID or site pack is assigned to this lead.

The native dye-definition reader 819 and submesh-list reader 820 build a
`0x38`-byte record in an initialized native vector; ID 1119 copies its owned
members. The definition's submesh vector is at `+0x18` on 2976 and `+0x10`
later. Separately, ID 160 upserts a **16-byte item dye record** whose channel
is at `+6`. These are different records and neither establishes HAWT's
SecCheckA/B injection inputs. See [Inventory and dye](../INVENTORY_DYE.md).

The retained DyeUnlock 1.0.1 ASI was also inspected, without running it. Its
SHA-256 is `5104f7c1a88a8d09c51cb5a74c3ec9f03247e063b8231f1f08dd113d25dbe545`.
The following are **ASI RVAs**, not game addresses:

1. Its hook setup at `1CBF1` and `1CC83` selects callback entries `1DBC0`
   and `1DBF0`. Callback A tests a dword at input `+0x340`, calls the helper
   at `1DFC0` when zero, then calls its stored original with the same RCX and
   returns AL=1. Callback B saves the pointer at `+0x338` and count at
   `+0x340`, calls its stored original, and, if the resulting count is zero,
   either restores a previously nonzero pointer/count or calls the helper. It
   also returns AL=1. The validity of a saved pointer after the original call
   is not established; do not reuse this restoration as an ownership rule.
2. When its helper has a resolved indirect native function and sees count
   zero, it calls that function with RCX pointing at input `+0x338` and EDX
   equal to the configured count plus one. If the resulting pointer is
   non-null, it writes the bytes `0, 1, ... count-1` and stores count at
   `+0x340`. Its overlay-data path computes a count between 3 and 36 from
   the largest observed channel plus one. This is the plugin's concrete
   construction, not proof that the pointer is a universally valid game
   vector, that its allocator has the same contract on another build, or
   that the helper safely handles every native lifetime.
3. Its exact 17-byte SecCheckA anchor and 20-byte SecCheckB anchor use
   offsets of `-0x19` and `-0x0A` respectively to locate hook entries. A
   separate 21-byte anchor locates an entry whose call at `+0x37F` supplies
   the indirect function. All three exact anchors had **zero** matches in the
   file-backed executable sections of each supplied image. Runtime protection
   or a different image can change what a live scan sees; a zero offline
   result does not prove the functions do not exist. The ASI's offsets and
   behavior must not be transplanted into these game builds without matching
   game-side entries, ownership, layouts and calling context.

**Proposed service, currently unavailable:** `request_dye_channels(actor_key,
item_identity, channels)` would take bounded copied scalar channels, construct
the correct native-owned record at a proven native validation phase, report
request and observed result separately, and cancel on load/item/actor changes
or timeout. No such phase, injection-site identity, complete record construction
or cleanup is proven on the seven builds. Do not substitute the 16-byte record
for a `0x38`-byte definition or fabricate an acknowledgement.

## Outfit requests and persistence

**Checked:** ID 280 is `ptr(actor, out_i32, item_view, u16 tag)` in RCX,
RDX, R8 and R9W, returning the output pointer in RAX. ID 458 is
`ptr(actor, out_i32, u16 tag)` in RCX, RDX and R8W, returning that pointer.
Both have zero stack arguments. ID 335's previously checked
prototype has seven arguments and a reserved eighth stack slot: it copies an existing native packet into its own queue
allocation and returns the status pointer; queue acceptance is not application.
The packet and output supplied to 335 are caller-owned through the call.

The decoded direct-call index records four sites for 280 and two for 458 per
build. One UI path uses these instructions:

| Build | UI call to 280 | UI call to 458 | Another shared caller's 280 / 458 calls |
|---|---|---|---|
| 2976 | `D5B63C` | `D4F58A` | `EFA037` / `EFA104` |
| 3392 | `EF2032` | `EE547F` | `10B74B7` / `10B7584` |
| 3424 | `EF3162` | `EE65AF` | `10B8677` / `10B8744` |
| 3446 | `EF3202` | `EE664F` | `10B8E57` / `10B8F24` |
| 3460 | `EF4732` | `EE7B7F` | `10BA507` / `10BA5D4` |
| 3462 | `EF4732` | `EE7B7F` | `10BA507` / `10BA5D4` |
| 3479 | `EF46E2` | `EE7B2F` | `10BA4B7` / `10BA584` |

The UI call builds its output on the stack and passes the current item view
or tag. Another checked caller makes and destroys a native item copy around
its equipment work. A supplied 3460 live trace places ordinary equipment
requests and FRAME on MAIN; that does not prove every call above or every
build uses the same phase. The other builds' equivalence is **inferred**.
The existing Changes helpers have their own controlled-player, component,
fresh inventory, native item construction/deep-copy/destruction, FRAME and
sender-token checks. See [the request contract](../REQUEST_PIPELINE.md#lua-equipment-requests).

**Reported:** the retained Outfit Loadouts 1.4.2 readme says an upgrade or
storage transfer can give a piece a new ID, loading an older save can reuse an
ID for a different item, and identical copies can make a fallback ambiguous.
It reports tracking changes while active and skipping ambiguous matches.
These reports do not establish a universal native identity or persistence
contract. ID 541 identifies the copied native ItemNo word; allocation, reuse,
cross-save uniqueness and lineage are not proven. Do not save that word as a
durable identity and assume it still designates the same item.

**Proposed service, currently unavailable:** an `outfit_transaction` would
take copied owner/generation, slot and item identity evidence. For each step it
would reacquire and validate the current actor, holder, unique item and slot;
construct and destroy the native item view; call 280 or 458 only on a proven
native phase; observe 335 with a same-thread token; then require a matching
controlled APPLIED observation and fresh slot/item readback before continuing.
It would return `queued`, `applied`, `refused`, `uncertain` or `cancelled`
separately and cancel on save/load, actor change, replacement, reload, timeout
or fault. Never retry an uncertain send blindly. A durable version additionally
needs proven identity lineage and unique revalidation across saves, upgrades
and storage. Storage and companion workflows require separate contracts.
Do not fabricate packets or treat the sender as an outfit API.

## Outstanding research

- Trace the ordinary name-intern, appearance rebuild and dye-validation paths
  in game to establish the actual thread, phase, reentrancy and held scopes.
- Recover the full 218 replacement constructor, owned resources and cleanup,
  including failure and concurrent rebuild paths; identify when list owners
  release the wrappers. Determine 822's full descriptor and return contract.
- Match HAWT's two injection sites and native record construction on every
  build; resolve the ambiguous 2976 comparisons and later pointer identity.
- Establish a durable item lineage and transaction outcome before extending
  session-only outfits. No new game IDs are allocated in this research.
