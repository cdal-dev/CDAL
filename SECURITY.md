# Security Policy

## Supported versions

Security fixes apply to the current CDAL / CDAL Companion / BSX release series (`0.8.0` and later) and the latest shipped `data-*` database releases.

## Reporting a vulnerability

Do **not** open a public GitHub issue for an unpatched security vulnerability.

Report vulnerabilities privately through either:

- **GitHub Private Vulnerability Reporting** on [github.com/cdal-dev/CDAL/security/advisories/new](https://github.com/cdal-dev/CDAL/security/advisories/new)
- Direct message to the maintainer (`Ratty123`) on the [CDAL Discord server](https://discord.gg/Ucyp39ayUX)

Include the affected component (`cdal.dll`, `BSX.asi`, `BSX.Lua.dll`, `BSX.Overlay.dll`, `cdal-studio`, or a PowerShell tool), the release version, reproduction steps, and expected vs actual behavior.

### What is in scope

- Sandbox escapes in `BSX.Lua.dll` (file access outside the script's folder, unauthorized native execution, or privilege bypasses in the safe or changes tiers)
- Command injection, path traversal, or archive extraction flaws in `tools/update-data.ps1`, `tools/cdal-diagnostics.ps1`, `tools/bsx-approve.ps1`, or CDAL Companion (`cdal-studio`)
- Privilege or local IPC security issues in `[Lua] DevMode=1` (`\\.\pipe\BSX.Lua.DevBridge.v1`)
- Tampered or mismatched official release archives

For ordinary game crashes, hook conflicts, or missing CDAL IDs, use `Collect report.cmd` and open a normal **Bug report** instead ([REPORTING.md](docs/guides/REPORTING.md)).

## Verifying official downloads

Every `v*` release includes `SHA256SUMS.txt` covering all release archives, `cdal.dll`, `BSX.asi`, `BSX.Lua.dll`, `BSX.Overlay.dll`, and the CDAL Companion installer. Check any downloaded or installed file in PowerShell with `Get-FileHash <file>` and compare it against `SHA256SUMS.txt` on the [releases page](https://github.com/cdal-dev/CDAL/releases) ([antivirus verification steps](docs/guides/QUICKSTART.md#if-your-antivirus-flags-cdal)).
