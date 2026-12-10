# Ghidra and REA for research and patch day

Ghidra analyses each game build once into a saved project. Research agents, CDAL's maintainer and patch day then ask it for decompiled C, callers, callees and data references, and for where an older build's functions went (Version Tracking). It gives evidence beside `cdal_tools`, never values: an ID still needs a contract read from the code and two agreeing research runs ([ID_FINDING.md](../agents/ID_FINDING.md)).

Everything runs inside WSL (Ubuntu), only while a command runs. The scripts are in `tools/ghidra/` of the work repository (the clean repository leaves them out).

## Pinned versions

The setup installs exactly these, each checked before it is used:

| Tool | Version | Check |
|---|---|---|
| Ghidra | 12.1.4 (`ghidra_12.1.4_PUBLIC_20260921.zip`, the NSA GitHub release) | SHA-256 `ddac49f9…d4db` from the release notes |
| OpenJDK | 21 (Ubuntu's `openjdk-21-jdk-headless`) | Ubuntu's package signatures |
| Node | v24.22.3 (nodejs.org) | the release's `SHASUMS256.txt` |
| REA | `rea-agents` 6.9.0 | the npm registry's sha512 integrity |

The versions and checksums live at the top of `tools/ghidra/cdal-ghidra.sh`. To move to a new version, change them there in a pull request, run the setup again and import one build to check.

## 1. Set it up

1. WSL itself: if `wsl --status` says it is not installed, run `wsl --install -d Ubuntu --no-launch` in an admin terminal and restart Windows. That step turns on Windows features, so it is yours; the scripts never restart the PC.
2. Run `.\tools\ghidra\setup-ghidra.ps1 -Check`. It lists what is installed and changes nothing.
3. Run `.\tools\ghidra\setup-ghidra.ps1`. Without the Ubuntu distro it stops and says so; `-InstallDistro` adds it. It then installs the tools above as root inside Ubuntu, with no prompts, and creates the plain user `cdal` that owns the projects. Running it again only installs what is missing or at another version.

Nothing is set to start at logon. WSL stops on its own a few seconds after the last command ends.

## 2. Import a game build

1. Run `.\tools\ghidra\import-build.ps1 -Image dumps\1.0.0.3732.exe` (or the exe in the game's `bin64`). Use the plain exe: its protected code is readable on disk, so Ghidra doesn't need the `.cddump`.
2. It copies the exe into WSL and runs Ghidra analysis into `~/rea-projects/cd-3732/` (one project per build, named after the last part of the build). The log and the time it took are in `~/rea-logs/` inside WSL.
3. By default, imports run in **fast mode** (`tools/ghidra/CdalFastAnalysis.java` pre-script), skipping the eight slowest optional whole-program analyzers (`Scalar Operand References`, `Decompiler Parameter ID`, `Decompiler Switch Analysis`, `Stack`, `Call Convention ID`, `Function ID`, `Embedded Media`, `Aggressive Instruction Finder`) while keeping disassembly, `.pdata` functions, RTTI/vtables, strings, direct references, and live decompilation in REA/queries.
4. Pass `-Full` (`.\tools\ghidra\import-build.ps1 -Image dumps\1.0.0.3732.exe -Full`, or `CDAL_GHIDRA_MODE=full`) when a fast project misses an indirect reference, switch target, or parameter type detail. If a `fast` or `partial` project already exists, `-Full` stages the full import in `~/rea-projects/cd-<build>.tmp` and swaps it into place only on success, so the existing fast project stays intact if the full run fails or is cancelled (and stale query slot copies are cleared on swap). Pass `-Force` to re-import an already full project. `setup-ghidra.ps1 -Check` shows `analysed (fast)` or `analysed (full)` from `IMPORTED`.
5. `-Background` starts the import in a hidden window and returns at once; its output is in `%LOCALAPPDATA%\CDAL\ghidra\import-<build>.log`. A build that is already imported at the requested level is skipped.
6. Ghidra's Java heap is 14 GB for an import, 6 GB for a query and 12 GB for Version Tracking. To change them, set `CDAL_GHIDRA_MAXMEM`, `CDAL_GHIDRA_QUERY_MAXMEM` or `CDAL_GHIDRA_VT_MAXMEM` (for example `12G`) in PowerShell before you run the script; `CDAL_GHIDRA_CPUS`, `CDAL_GHIDRA_SLOTS` and `CDAL_GHIDRA_MODE` work the same way, and the scripts pass them on to WSL. The script hands the value to Ghidra as `GHIDRA_HEADLESS_MAXMEM`: Ghidra 12.1.4 ignores a plain `MAXMEM`.
7. WSL itself must have room for the heap plus about 4 GB for Ghidra's native decompiler. If `memory=` in `%USERPROFILE%\.wslconfig` is lower, the import is killed within a few minutes (exit code 137 in `~/rea-logs/import-<build>.time`). Raise it, run `wsl --shutdown`, and import again; with `memory=16GB`, set `CDAL_GHIDRA_MAXMEM=12G`.

Measured on 1.0.0.3732 (checked 2026-11-20, a laptop also running other research): the analysis used about one core and 2 GB of memory for Java (Ghidra's default heap, since the script's heap setting didn't reach Ghidra then), and reached the 10-hour limit it then had before every analyzer was done. Ghidra saves the project as far as the analysis got, which already has the functions, references and decompiler, and the script marks it `partial` in the project's `IMPORTED` file (`setup-ghidra.ps1 -Check` shows it). The limit is 12 hours now. The project takes 2.4 GB of disk inside WSL. Ghidra doesn't print progress while it analyses.

## 3. Ask about addresses and IDs

1. Run `.\tools\ghidra\query.ps1 95 0x101BC80 ItemInfo::GetByRow`. Targets are RVAs, ID numbers or ID names; names and numbers are looked up in `db/builds/<build>.json`. `-Build` picks the build (default: the highest one with a finished project).
2. For each target it prints the function it is in (entry, offset, Ghidra's prototype), the callers and callees, the data the function references, the references to the address itself and the decompiled C. Addresses with a CDAL ID on that build are labelled with it. `-Json` prints the raw JSON Lines instead, `-NoCode` leaves out the C.
3. Give one call many targets: each call opens the program in its own Ghidra process. On 1.0.0.3732 one call took 15 to 25 seconds, four at once added under 1 GB of memory in total, and each of the 3 query copies of the project takes 2.4 GB of disk (made on first use, replaced after the next import).

Queries are read-only: each opens its own copy of the project with `-readOnly -noanalysis` and never saves. At most 3 run at once (`CDAL_GHIDRA_SLOTS` changes it); more wait for a free slot. Ghidra's names, types and argument guesses are leads: check registers and offsets in `python -m cdal_tools disasm` before they go into an ID's description.

For ranking work, `wsl -d Ubuntu -u cdal --exec bash tools/ghidra/cdal-ghidra.sh graph <build> <out.jsonl>` (path inside WSL) writes the whole call graph, one line per function with the functions it calls: 248,968 functions on 1.0.0.3732, in one query.

## 3a. Research agents: REA over MCP

Research agents use REA's MCP server, not query.ps1: one REA session stays open across many questions (decompiled code, callers, callees, references, data types, value flow) and each answer says how complete it is. REA drives the same Ghidra and the same saved project, opened read-only through its own copy. REA puts that copy (a few GB per session) in `~/rea-tmp` on WSL's disk: WSL's `/tmp` is a small RAM disk, and two sessions at once filled it on 2026-11-21.

1. Start the agent with REA as its only MCP server: `claude -p "<brief>" --model sonnet --strict-mcp-config --mcp-config tools\ghidra\rea-mcp.json --add-dir <repository> --allowedTools mcp__rea Bash Read Write Edit Glob Grep --permission-mode dontAsk`. The config starts `~/bin/rea mcp` inside WSL for 1.0.0.3732; copy it and change `CDAL_BUILD` for another build.
2. In the brief, tell it to call `open_binary` on `/home/cdal/bins/CrimsonDesert-<build>.exe` once (the first open takes a few minutes), use REA's tools with `ram:0x14…` addresses, and `close_binary` at the end; signature counts and the other builds' values still come from cdal_tools.
3. Run each list twice, blind, and take only what both runs agree on (ID_FINDING.md rule 5). On 1.0.0.3732 (checked 2026-11-20), two REA runs over 15 open leads agreed on 6 new IDs; each run took about 40 minutes.

Bulk jobs stay as the Ghidra scripts above: the import, the call-graph export and Version Tracking run over the whole program in one pass. Inside WSL, `CDAL_BUILD=1.0.0.3732 ~/bin/rea <command>` runs REA's CLI against the same project.

## 4. Version Tracking after a patch

1. Both builds need a project (step 2).
2. Run `.\tools\ghidra\version-track.ps1 -Old 1.0.0.3663 -New 1.0.0.3732 -Out vt.md`.
3. Ghidra's correlators (exact function bytes, instructions, mnemonics, combined function and data references) say where each function and code ID of the older build is on the newer one. `python -m cdal_tools.ghidra_compare` compares that with the values the database stores: the report counts agreements and lists disagreements, and IDs Ghidra places that have no value.

On 1.0.0.3663 to 1.0.0.3732 (checked 2026-11-20) the correlators paired 151,884 functions; a function whose code changed (a new instruction order, another calling convention) gets no exact match and is listed as `no-match`, which is a reason to use cdal_tools' matcher for it, not a verdict. The full run over the 3,914 function and code IDs with a 1.0.0.3663 value (checked 2026-11-21, about 8 hours on the automation laptop) put 2,153 exactly at their stored 1.0.0.3732 value, contradicted none and left 1,769 as `no-match`.

It changes no value. A disagreement is a reason to look, not a fix: check it with `cdal_tools disasm` and the matcher's suggestion first.

## On patch day

Patch day (`tools/patch-day.ps1`) starts step 2 for the new build only with `-Ghidra`: Ghidra comes after the Auto-Repair AI, for the IDs it leaves ([MAINTAINING.md](MAINTAINING.md#ghidra-in-the-background)). With `-Ghidra` it starts the import in the background, after it has kept the copy of the exe, with Version Tracking from the previous build when the import is done. It doesn't wait for either, and skips both when WSL or Ghidra isn't set up on that PC. Their logs and the Version Tracking report are in `%LOCALAPPDATA%\CDAL\ghidra\`.
