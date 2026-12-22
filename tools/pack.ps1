<#
.SYNOPSIS
    Keeps your mod's own game addresses (its site pack) working on every game build, in one command.

.DESCRIPTION
    For ASI mod authors whose mod uses addresses CDAL has no ID for. Your mod lists them once in a
    pack.json (docs/guides/PACKS.md shows how). Then run this:

    - on the game build your addresses are from: it writes a byte pattern for each address;
    - after every game update: it finds each address again in the new build, says which ones moved,
      which ones' code changed and which ones are gone, and writes the files your mod ships.

    The steps:
    1. Finds the game through Steam (or uses -Image).
    2. Sets up Python with the disassembler it needs (once, in its own folder; nothing global).
    3. Signs or resolves the pack, and compiles CDAL/packs/<name>/*.cdal into <pack>\dist\<name>.
    4. With -Install, copies those files into the game's bin64\CDAL\packs\<name>, so you can test.
    5. With -Register, remembers the pack, so CDAL's patch-day run updates it too.

    It only reads the game's exe. Nothing is sent anywhere.

.EXAMPLE
    .\pack.ps1 -Pack C:\src\MyMod\pack                 # sign (first time) or update (after a patch)
.EXAMPLE
    .\pack.ps1 -Pack C:\src\MyMod\pack -Install        # and copy the files into the game to test
.EXAMPLE
    .\pack.ps1 -Pack C:\src\MyMod\pack -Register       # also update it on every patch-day run
.EXAMPLE
    .\pack.ps1 -Pack C:\src\MyMod\pack -Rebase         # move pack.json to the installed game version
.EXAMPLE
    .\pack.ps1 -Pack C:\src\MyMod\pack -FromImage D:\old\CrimsonDesert.exe    # compare with an older game version
#>
param(
    [Parameter(Mandatory = $true)][string]$Pack,  # the folder with your pack.json
    [string]$GameDir,            # the folder that holds bin64\CrimsonDesert.exe; default: found through Steam
    [string]$Image,              # a CrimsonDesert.exe or cdal-dump to use instead of the installed game
    [string]$Build,              # name for a new build (default: the exe's file version)
    [switch]$Install,            # copy the compiled files into bin64\CDAL\packs\<name>
    [switch]$Register,           # add the pack to the list that tools\patch-day.ps1 updates
    [switch]$Rebase,             # make this game version the pack's reference: pack.json gets the addresses found in it
    [switch]$AcceptChanged,      # with -Rebase: also take the new address of sites whose function's code changed
    [string]$FromImage           # an older CrimsonDesert.exe your pack has addresses for: carries your reviews over
)
$ErrorActionPreference = "Stop"
$appId = 3321460
$here = $PSScriptRoot
# Works from the SDK zip (tools\ and python\ side by side) and from a checkout of the repository.
$python_dir = Join-Path (Split-Path -Parent $here) "python"
$registry = Join-Path $env:LOCALAPPDATA "CDAL\packs.txt"

function Say([string]$msg) { Write-Host $msg }
function Warn([string]$msg) { Write-Host "  ! $msg" -ForegroundColor Yellow }
function Stop-With([string]$msg) {
    Write-Host ""
    Write-Host "Stopped: $msg" -ForegroundColor Red
    exit 1
}

function Find-GameDir {
    $steam = (Get-ItemProperty "HKCU:\Software\Valve\Steam" -ErrorAction SilentlyContinue).SteamPath
    if (-not $steam) { return $null }
    $libs = @($steam)
    $vdf = Join-Path $steam "steamapps\libraryfolders.vdf"
    if (Test-Path $vdf) {
        $libs += Select-String -Path $vdf -Pattern '"path"\s+"([^"]+)"' |
            ForEach-Object { $_.Matches[0].Groups[1].Value -replace '\\\\', '\' }
    }
    foreach ($lib in $libs) {
        $acf = Join-Path $lib "steamapps\appmanifest_$appId.acf"
        if (Test-Path $acf) {
            $m = Select-String -Path $acf -Pattern '"installdir"\s+"([^"]+)"' | Select-Object -First 1
            if ($m) { return Join-Path $lib ("steamapps\common\" + $m.Matches[0].Groups[1].Value) }
        }
    }
    return $null
}

function Find-Python {
    foreach ($c in @("py", "python")) {
        $cmd = Get-Command $c -ErrorAction SilentlyContinue
        if (-not $cmd) { continue }
        $ErrorActionPreference = "Continue"
        $v = & $c -c "import sys; print(sys.version_info >= (3, 10))" 2>$null
        if ($v -eq "True") { return $c }
    }
    return $null
}

# The same private environment as request-ids.ps1, so capstone is installed once for both. numpy finds
# the code that calls or reads a site whose own bytes aren't unique.
function Get-Venv {
    $venv = Join-Path $env:LOCALAPPDATA "CDAL\request-venv"
    $py = Join-Path $venv "Scripts\python.exe"
    if (-not (Test-Path $py)) {
        $base = Find-Python
        if (-not $base) {
            Stop-With ("Python 3.10 or newer is needed. Install it from https://www.python.org/downloads/ " +
                       "(tick 'Add python.exe to PATH'), open a new PowerShell window, and run this again.")
        }
        Say "  Setting up Python in $venv (once)..."
        & $base -m venv $venv
        if ($LASTEXITCODE) { Stop-With "Could not create a Python environment in $venv." }
    }
    $ErrorActionPreference = "Continue"
    # Checks without importing, so a first run shows no red ImportError from Windows PowerShell 5.1.
    $probe = "import importlib.util as u, sys; sys.exit(0 if all(u.find_spec(m) for m in ('capstone', 'numpy')) else 1)"
    & $py -c $probe
    if ($LASTEXITCODE) {
        Say "  Installing the capstone disassembler and numpy into that environment (once)..."
        & $py -m pip install --quiet --disable-pip-version-check capstone numpy 2>&1 | Out-Host
        & $py -c $probe
        if ($LASTEXITCODE) { Stop-With "capstone or numpy did not install. Run: & `"$py`" -m pip install capstone numpy" }
    }
    return $py
}

function Cdal {
    $ErrorActionPreference = "Continue"
    $old = $env:PYTHONPATH
    $env:PYTHONPATH = $python_dir
    try { & $script:py -m cdal_tools @args | Out-Host; return $LASTEXITCODE }
    finally { $env:PYTHONPATH = $old }
}

# ==========================================================================================================
Write-Host "CDAL site pack" -ForegroundColor Cyan
$Pack = (Resolve-Path $Pack -ErrorAction SilentlyContinue).Path
if (-not $Pack -or -not (Test-Path (Join-Path $Pack "pack.json"))) {
    Stop-With "No pack.json in that folder. docs\guides\PACKS.md, step 2, shows how to write one."
}
$spec = Get-Content (Join-Path $Pack "pack.json") -Raw | ConvertFrom-Json
Say "  Pack: $($spec.name) ($Pack), $(@($spec.sites).Count) sites, made on build $($spec.reference.build)"
if (-not (Test-Path (Join-Path $python_dir "cdal_tools"))) {
    Stop-With "cdal_tools was not found next to this script ($python_dir). Run it from the unzipped CDAL SDK."
}

$bin = $null
if (-not $Image) {
    if (-not $GameDir) { $GameDir = Find-GameDir }
    if (-not $GameDir) { Stop-With "Crimson Desert was not found in your Steam libraries. Run again with -GameDir `"<folder with bin64>`"." }
    $bin = Join-Path $GameDir "bin64"
    $Image = Join-Path $bin "CrimsonDesert.exe"
}
if (-not (Test-Path $Image)) { Stop-With "$Image does not exist." }
if (-not $Build -and $Image -like "*.exe") {
    $vi = (Get-Item $Image).VersionInfo
    $Build = "$($vi.FileMajorPart).$($vi.FileMinorPart).$($vi.FileBuildPart).$($vi.FilePrivatePart)"
    if ($Build -eq "0.0.0.0") { $Build = $null }
}
Say "  Game: $Image$(if ($Build) { ", version $Build" })"

$script:py = Get-Venv
$updateArgs = @("pack", "update", $Pack, "--image", $Image)
if ($Build) { $updateArgs += @("--build", $Build) }
if ($Rebase) { $updateArgs += "--rebase" }
if ($AcceptChanged) { $updateArgs += "--accept-changed" }
if ($FromImage) {
    if (-not (Test-Path $FromImage)) { Stop-With "$FromImage does not exist." }
    $updateArgs += @("--from-image", $FromImage)
}
$code = Cdal @updateArgs
if ($code -eq 2) { Stop-With "the pack could not be updated (the error is above)." }
if ($code -eq 1) {
    Warn ("Some sites have no signature yet (the FAIL lines above say why). Fix them in pack.json " +
          "(for a site with a `"todo`", put its address in this game version as `"rva`" and delete the `"todo`" line), then run this again.")
}

$dist = Join-Path $Pack "dist\$($spec.name)"
if ($Install) {
    if (-not $bin) { Stop-With "-Install needs the installed game, not -Image." }
    $dest = Join-Path $bin "CDAL\packs\$($spec.name)"
    New-Item -ItemType Directory -Force $dest | Out-Null
    Get-ChildItem $dest -Filter "$($spec.name)-*.cdal" | Remove-Item
    Copy-Item (Join-Path $dist "*.cdal") $dest
    Say "  Installed into $dest"
}
if ($Register) {
    New-Item -ItemType Directory -Force (Split-Path $registry) | Out-Null
    $known = @()
    if (Test-Path $registry) { $known = @(Get-Content $registry | Where-Object { $_.Trim() }) }
    if ($known -notcontains $Pack) { Add-Content $registry $Pack }
    Say "  Registered in ${registry}: tools\patch-day.ps1 updates this pack after every game patch."
}

Write-Host ""
Write-Host "Done." -ForegroundColor Green
Say "Ship the files in $dist with your mod, in CDAL\packs\$($spec.name)\ inside the game's bin64 folder."
Say "Commit pack.json, and the db and reviews folders next to it, so the next update starts from them."
