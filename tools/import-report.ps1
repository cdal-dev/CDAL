<#
.SYNOPSIS
    Turns an in-game report from CDAL.Resolver.asi into a database pull request.

.DESCRIPTION
    For a game build you can't resolve yourself: a player with CDAL.Resolver.asi installed
    played past the main menu after a patch and sent you
    CDAL\reports\report-<timestamp>-<size>.json. This script, run from the repository:

    1. Imports the reports into db/builds/<Build>.json on a fresh branch of origin/main
       (in a temporary worktree, so your own checkout is never touched). With reports from
       two or more players, only the values every report agrees on go in.
    2. Validates, and shows what changed against the previous build. With -Image (the new
       exe or a .cddump of it), also runs `cdal audit --strict` on the imported values and
       stops when any needs a look.
    3. Pushes build/<Build> and opens a pull request, as tools/patch-day.ps1 does.
       Merging it publishes a data release.

    A report is a file anyone can write. Every value in it becomes an address that every
    player's cdal.dll trusts on that build, so one report alone is not enough: with a single
    report and no -Image, the pull request opens as a DRAFT marked unverified. Mark it ready
    only after a second player's report agrees or you have audited it against the exe.

    With the new exe installed on your own PC, use tools/patch-day.ps1 instead: it resolves
    every ID, including ones a report can't carry (signatures that didn't match in game).

.EXAMPLE
    .\tools\import-report.ps1 -Build 1.0.0.3100 -Report "$HOME\Downloads\report-6A1B2C3D-9F3A000.json", "$HOME\Downloads\report-from-second-player.json"
.EXAMPLE
    .\tools\import-report.ps1 -Build 1.0.0.3100 -Report "$HOME\Downloads\report-6A1B2C3D-9F3A000.json" -Image D:\dumps\3100.cddump
#>
param(
    [Parameter(Mandatory)][string[]]$Report, # the report-<timestamp>-<size>.json files players sent (two or more: only agreeing values)
    [Parameter(Mandatory)][string]$Build,   # the new CrimsonDesert.exe's file version, e.g. 1.0.0.3100
                                            # (the player sees it in the exe's Properties > Details)
    [string]$GameVersion,                   # the patch's name, e.g. 2.04.0; only used in the pull request title
    [string]$SteamBuildId,                  # Steam's build id for the patch, if known
    [string]$Image,                         # the new exe or a .cddump of it: audit the imported values against it
    [string]$PreviousImage,                 # with -Image: the previous build's exe or .cddump, to compare the code around each value
    [switch]$NoPullRequest                  # stop after committing on the local branch
)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
function Say([string]$msg) { Write-Host "[import-report] $msg" -ForegroundColor Cyan }
if ($Build -notmatch '^\d+\.\d+\.\d+\.\d+$') { throw "-Build is the exe's four-part file version, e.g. 1.0.0.3100." }
$Report = @($Report | ForEach-Object {
    if (-not (Test-Path -LiteralPath $_)) { throw "$_ not found." }
    (Resolve-Path -LiteralPath $_).Path
})
foreach ($i in @($Image, $PreviousImage) | Where-Object { $_ }) { if (-not (Test-Path -LiteralPath $i)) { throw "$i not found." } }
if ($Image) { $Image = (Resolve-Path -LiteralPath $Image).Path }
if ($PreviousImage) { $PreviousImage = (Resolve-Path -LiteralPath $PreviousImage).Path }
# One report and no exe to check it against: nothing confirms its addresses, so its pull request is a draft.
$unverified = $Report.Count -lt 2 -and -not $Image
$python = @("python", "py") | Where-Object { Get-Command $_ -ErrorAction SilentlyContinue } | Select-Object -First 1
if (-not $python) { throw "Python 3 not found on PATH." }

function Quiet {
    # A native command with its stderr dropped; Windows PowerShell 5.1 turns redirected stderr into a
    # terminating error under "Stop", hence the local "Continue".
    $cmd = $args[0]
    $rest = @($args | Select-Object -Skip 1)
    $ErrorActionPreference = "Continue"
    & $cmd @rest 2>$null
}

function Cdal {
    # As patch day does: this checkout's tools on the worktree's database, returning the exit code.
    $ErrorActionPreference = "Continue"
    $old = $env:PYTHONPATH
    $env:PYTHONPATH = Join-Path $repo "python"
    try { & $python -m cdal_tools --db (Join-Path $wt "db") @args | Out-Host; return $LASTEXITCODE }
    finally { $env:PYTHONPATH = $old }
}

$branch = "build/$Build"
Say "Fetching origin/main..."
git -C $repo fetch --quiet origin main
if ($LASTEXITCODE) { throw "git fetch failed" }
Quiet git -C $repo ls-remote --exit-code --heads origin $branch | Out-Null
if ($LASTEXITCODE -eq 0) { Say "Branch $branch is already on GitHub: an update for this build is in progress."; exit 0 }
$wt = Join-Path $env:TEMP "cdal-import-report"
if (Test-Path $wt) { Quiet git -C $repo worktree remove --force $wt; Remove-Item -Recurse -Force $wt -ErrorAction SilentlyContinue }
git -C $repo worktree prune
git -C $repo worktree add --quiet --detach $wt origin/main
if ($LASTEXITCODE) { throw "git worktree add failed" }
$slug = (git -C $repo remote get-url origin) -replace '^.*github\.com[:/]', '' -replace '\.git$', ''

try {
    $previous = Get-ChildItem (Join-Path $wt "db\builds") -Filter *.json | Sort-Object { [version]$_.BaseName } | Select-Object -Last 1
    if (Test-Path (Join-Path $wt "db\builds\$Build.json")) { throw "The database already has $Build." }

    # --- 1. Import ---
    $extra = @()
    if ($SteamBuildId) { $extra = @("--steam-build-id", $SteamBuildId) }
    if ((Cdal import-report @Report --build $Build @extra) -ne 0) { throw "cdal import-report failed" }

    # --- 2. Validate and compare ---
    if ((Cdal validate --check-generated --include (Join-Path $wt "include\cdal")) -ne 0) { throw "validate failed; the build file is in $wt\db\builds" }
    $diff = ""
    if ($previous) {
        $ErrorActionPreference = "Continue"
        $old = $env:PYTHONPATH; $env:PYTHONPATH = Join-Path $repo "python"
        try { $diff = (& $python -m cdal_tools --db (Join-Path $wt "db") diff $previous.BaseName $Build) -join "`n" }
        finally { $env:PYTHONPATH = $old; $ErrorActionPreference = "Stop" }
        Write-Host $diff
    }
    $auditText = ""
    if ($Image) {
        $auditFile = Join-Path $wt "audit.md"
        $auditArgs = @("audit", $Image, "--build", $Build, "--strict", "-o", $auditFile)
        if ($PreviousImage) { $auditArgs += @("--previous-image", $PreviousImage) }
        if ((Cdal @auditArgs) -ne 0) { throw "cdal audit found values to look at; read its output above. Nothing was pushed." }
        if (Test-Path $auditFile) { $auditText = Get-Content -Raw $auditFile }
    }
    $lost = @($diff -split "`n" | Where-Object { $_ -match '^- ' }).Count
    $title = "Add game build $Build"
    if ($GameVersion) { $title += " (game $GameVersion)" }
    if ($lost) { $title += ": $lost missing" }
    if ($unverified) { $title += " (unverified: one report)" }

    git -C $wt switch --quiet -c $branch
    # The import also rewrote the generated files that show builds (docs/reference/ids.*, docs/reference/builds.md, docs/reference/mods.*, docs/reference/credits.md).
    git -C $wt add -A -- db docs
    git -C $wt commit --quiet -m "$title`n`nImported from $($Report.Count) in-game CDAL.Resolver report(s) by tools/import-report.ps1."
    if ($LASTEXITCODE) { throw "git commit failed" }
    if ($NoPullRequest) { Say "Committed on the local branch $branch. Push it with: git push -u origin $branch"; exit 0 }

    # --- 3. Push and open the pull request ---
    git -C $wt push --quiet -u origin $branch
    if ($LASTEXITCODE) { throw "git push failed" }
    $text = "Imported from $($Report.Count) in-game ``CDAL.Resolver.asi`` report(s) by ``tools/import-report.ps1``"
    $text += $(if ($Report.Count -gt 1) { "; only the values every report agrees on.`n`n" } else { ".`n`n" })
    if ($unverified) {
        $text += "**Unverified: one report, no exe check.** A report is a file anyone can write, and every value here becomes an address every player's ``cdal.dll`` trusts on this build. Before you mark this ready, get a second player's report and run the script again with both, or audit it against the exe: ``python -m cdal_tools audit <exe or .cddump> --build $Build --strict``.`n`n"
    }
    if ($auditText) { $text += "$auditText`n`n" }
    if ($previous) {
        $text += "Compared with $($previous.BaseName) (``=`` same, ``~`` moved, ``-`` missing from the report, ``+`` new):`n`n``````text`n$diff`n```````n`n"
    }
    if ($lost) { $text += "$lost IDs are missing: their signatures didn't match in game. Fix them before merging (docs/maintainers/MAINTAINING.md, ""When a signature fails"").`n`n" }
    $text += "Merging this publishes a data release with the new ``.cdal`` files.`n"
    $body = Join-Path $wt "pr-body.md"
    Set-Content $body $text -Encoding UTF8
    if (Get-Command gh -ErrorAction SilentlyContinue) {
        $draft = @(); if ($unverified) { $draft = @("--draft") }
        $url = gh pr create --repo $slug --base main --head $branch --title $title --body-file $body @draft
        if ($LASTEXITCODE) { throw "gh pr create failed; the branch is pushed, open the pull request on GitHub." }
        Quiet gh pr edit $url --add-label game-update | Out-Null
        Say "Pull request: $url"
        Start-Process $url
    } else {
        Set-Clipboard -Value $text
        Say "Opening the pull request page; the description is on the clipboard, paste it in."
        if ($unverified) { Say "Open it with 'Create draft pull request': one report alone is unverified." }
        Start-Process ("https://github.com/$slug/compare/main...$($branch)?expand=1&title=" + [uri]::EscapeDataString($title))
    }
} finally {
    Set-Location $repo
    if (Test-Path $wt) { Quiet git -C $repo worktree remove --force $wt | Out-Null }
}
