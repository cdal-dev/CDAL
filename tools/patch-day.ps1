<#
.SYNOPSIS
    The whole database update after a game patch, in one command.

.DESCRIPTION
    A thin wrapper: everything happens in `python -m cdal_tools patch-day` (python/cdal_tools/patch_day.py),
    run with a Python that can import the packages for the selected mode. The steps
    are in docs/maintainers/MAINTAINING.md, "After a game patch". In short:

    Wave 1: reads CrimsonDesert.exe from the Steam install and stops if the database already has it; resolves
    it on disk in a temporary worktree of origin/main (your own checkout is never touched); starts the game
    once without mods and compares it with the exe on disk (cdal-dump --verify-disk, dumping it only when they
    differ); runs `cdal patch-analyze --apply-safe --quarantine` (safe repairs, audit twice, quarantine what is
    still broken or flagged); regenerates and validates; pushes build/<version> and opens the pull request.
    -AutoMerge merges it when no global risk was found and CI passed (quarantined IDs don't block).
    Wave 2: when IDs stay quarantined or broken, pushes repair/<version> and opens a draft pull request with
    the repair queue, most needed first.

    One run per PC: a second one touches nothing and exits 4 while the first holds
    %LOCALAPPDATA%\CDAL\patch-day.lock. Every full run writes %LOCALAPPDATA%\CDAL\patch-day-result.json, which
    tools\patch-watch.ps1 reads.

.EXAMPLE
    .\tools\patch-day.ps1                      # the usual case: nothing else to do
.EXAMPLE
    .\tools\patch-day.ps1 -AutoMerge           # merge it too when nothing puts the build in doubt (what patch-watch runs)
.EXAMPLE
    .\tools\patch-day.ps1 -Check               # only say whether the installed exe is new (exit 3 if so)
.EXAMPLE
    .\tools\patch-day.ps1 -Rehearse -NoVerify  # practise on the installed exe without starting the game; push nothing
.EXAMPLE
    .\tools\patch-day.ps1 -Rehearse -Dump dumps\2976.cddump   # resolve an existing dump instead
#>
param(
    [string]$GameDir,            # folder that holds bin64\CrimsonDesert.exe; default: found through Steam
    [string]$GameVersion,        # the patch's name, e.g. 2.04.0; only used in the pull request title
    [int]$MenuDelay = 120,       # seconds the in-memory check waits at most for the protector to settle (120 or more)
    [switch]$KeepMods,           # start the game with the ASI loader and ReShade in place
    [switch]$NoPullRequest,      # stop after writing and committing the build file
    [switch]$Resume,             # reconcile PRs for the installed build, without launching the game
    [string]$RunId,              # supplied by the watcher to identify this run
    [switch]$Force,              # run even if the database already has this exe
    [switch]$Check,              # only say whether the installed exe is new (exit 3 if so)
    [switch]$Rehearse,           # the whole run on the installed exe, pushing nothing
    [string]$Dump,               # resolve this dump instead of the exe on disk or the game
    [switch]$AlwaysDump,         # skip the exe on disk and always start and dump the game
    [switch]$NoVerify,           # don't start the game to compare it with the exe on disk
    [switch]$Verify,             # in a rehearsal, start the game for that check too (real runs always do)
    [switch]$Ghidra,             # start the background Ghidra import of the new build (tools\ghidra); off by default
    [switch]$NoGhidra,           # don't start it (the default now; kept for older callers, wins over -Ghidra)
    [switch]$NoProgressWindow,   # don't open the progress window (tools\patch-progress.pyw)
    [switch]$AutoMerge,          # merge the build pull request when no global risk was found and CI passed
    [int]$CheckTimeout = 45,     # minutes -AutoMerge waits for CI on the pull request
    [switch]$NoAutoRepair,       # don't add patch-analyze's safe repairs (broken and flagged IDs are still quarantined)
    [switch]$DeferSuggestions,   # leave tier 1 and 2 suggestions to Wave 2, still audit and quarantine all
    [switch]$ResearchDuringCI,   # with -AutoMerge -AutoRepairAI, spend quota on one read-only tier 0 batch during CI
    [switch]$AutoRepairAI        # start the repair hook (yours, else tools\auto-repair-ai.ps1) on the repair queue (off by default; MAINTAINING.md)
)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot

. (Join-Path $PSScriptRoot "patch-python.ps1")

$a = @()
if ($Resume) { $a += "--resume" }
if ($RunId) { $a += @("--run-id", $RunId) }
if ($GameDir) { $a += @("--game-dir", $GameDir) }
if ($GameVersion) { $a += @("--game-version", $GameVersion) }
$a += @("--menu-delay", $MenuDelay, "--check-timeout", $CheckTimeout)
if ($Dump) { $a += @("--dump", (Resolve-Path $Dump).Path) }
$flags = [ordered]@{ "--keep-mods" = $KeepMods; "--no-pull-request" = $NoPullRequest; "--force" = $Force
                     "--check" = $Check; "--rehearse" = $Rehearse; "--always-dump" = $AlwaysDump
                     "--no-verify" = $NoVerify; "--verify" = $Verify; "--ghidra" = $Ghidra; "--no-ghidra" = $NoGhidra
                     "--no-progress-window" = $NoProgressWindow; "--auto-merge" = $AutoMerge
                     "--defer-suggestions" = $DeferSuggestions; "--research-during-ci" = $ResearchDuringCI
                     "--no-auto-repair" = $NoAutoRepair; "--auto-repair-ai" = $AutoRepairAI }
foreach ($k in $flags.Keys) { if ($flags[$k]) { $a += $k } }

$modules = @("capstone", "numpy")
if ($Resume -or ($Check -and -not $Rehearse)) { $modules = @() }
elseif (-not ($NoPullRequest -or $Rehearse)) { $modules += "pytest" }
$python = Find-PatchPython -Modules $modules
$old = $env:PYTHONPATH
$env:PYTHONPATH = Join-Path $repo "python"
# Python holds its output back when it goes to a pipe or a file (the patch watch's transcript): unbuffered, the
# console and the progress window see every line as it comes (PF-073).
$env:PYTHONUNBUFFERED = "1"
# cdal_tools writes some messages to stderr; under "Stop", Windows PowerShell 5.1 would turn them into errors.
$ErrorActionPreference = "Continue"
try {
    & $python -u -m cdal_tools patch-day @a
    $code = $LASTEXITCODE
} finally {
    $env:PYTHONPATH = $old
}
exit $code
