<#
.SYNOPSIS
    Checks a game build's CDAL IDs in the running game, with no one at the PC: hooks every function and
    code ID, reads every data ID, and writes a report.

.DESCRIPTION
    For maintainers, after patch day (or any time). Signatures and the function matcher say where an ID is;
    this says whether the running game agrees. The steps are:

    1. Finds the game through Steam, puts back anything an interrupted earlier run left in bin64, and
       takes the game slot (.work\GAME-SLOT.txt) by default.
    2. Writes the probe's site lists with `cdal_tools idcheck plan`, one per game run: cdal.dll has 512 mid
       hook sites per process, so every ID takes several runs (4 on 1.0.0.3663, 10 on 1.0.0.4090). Before anything is listed,
       each site is checked against the exe on disk: a function ID must start a function, a code ID must
       start an instruction, and no jump may land in the 5 bytes a hook replaces. What fails is reported,
       never hooked. Two hooks whose bytes overlap go into different runs.
    3. For each run, starts the game through Steam with only cdal.dll, CDAL.Probe.asi and Crimson FastLoad
       (which loads the newest save; without it the run clicks Play and the world isn't confirmed). Every
       other .asi is set aside and put back afterwards, even if the script is interrupted (the next start
       puts them back first). The probe places one hit-counting mid hook per address, 50 at a time, and reads
       the data IDs every 5 seconds. lab-world.ps1 takes the game into the world and waits there
       -WorldSeconds, then the game is closed.
    4. Puts bin64 back and writes report.md and report.json with `idcheck report`: for
       each ID, ran / hooked but didn't run / couldn't be hooked, and for data IDs what they held (a
       `sInstance` must hold an object of its class).

    Exit code: 0 when no ID has a problem, 1 when some have (listed in the report), 2 when a game run
    failed (the game closed or crashed on its own).

.EXAMPLE
    .\tools\id-check.ps1                                   # the installed build, every ID
.EXAMPLE
    .\tools\id-check.ps1 -Ids 52,162,3020 -WorldSeconds 60 # a few IDs (one game run)
.EXAMPLE
    .\tools\id-check.ps1 -Out .work\id-check\run2 -Run 3    # only the third game run of the plan
.EXAMPLE
    .\tools\id-check.ps1 -SlotFile .work\GAME-SLOT.txt -Out .work\id-check
#>
param(
    [string]$GameDir,            # the folder that holds bin64\CrimsonDesert.exe; default: found through Steam
    [string]$Out,                # output folder (default: .work\id-check\<build>-<date> in the repository)
    [string]$Probe,              # CDAL.Probe.asi (default: next to this script, or build\Release)
    [string]$Ids,                # only these IDs (comma-separated)
    [string]$Run,                # only these game runs of the plan (comma-separated, e.g. 2,3)
    [int]$Limit = 0,             # at most this many hooks and readings, IDs repaired on this build first; 0 = every ID
    [int]$WorldSeconds = 120,    # how long to stay in the world
    [int]$Minutes = 10,          # end each game run after this long, whatever happens
    [string]$SlotFile,           # the game slot file to hold during the run (one in-game job at a time)
    [string]$Db                  # the database folder (default: db\ of this repository)
)
$ErrorActionPreference = "Stop"
$appId = 3321460
$here = $PSScriptRoot
$root = Split-Path -Parent $here
$python_dir = Join-Path $root "python"
if (-not $Db) { $Db = Join-Path $root "db" }
$proxyDlls = @("dinput8.dll", "winmm.dll", "version.dll", "winhttp.dll", "wininet.dll", "dsound.dll",
               "xinput1_3.dll", "xinput1_4.dll", "dxgi.dll", "d3d11.dll", "d3d12.dll", "opengl32.dll")
$keep = @("CrimsonFastLoad.asi")


function Say([string]$msg) { Write-Host "[id-check] $msg" -ForegroundColor Cyan }
function Warn([string]$msg) { Write-Host "[id-check] ! $msg" -ForegroundColor Yellow }
function Stop-With([string]$msg, [int]$code = 2) { Write-Host "[id-check] Stopped: $msg" -ForegroundColor Red; exit $code }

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

# --- bin64 changes go through a journal, so any later run can undo them -----------------------------------
function Get-Journal([string]$bin) { Join-Path $bin "CDAL-idcheck-run.json" }
function Restore-Bin64([string]$bin) {
    $journal = Get-Journal $bin
    if (-not (Test-Path $journal)) { return }
    $binRoot = [IO.Path]::GetFullPath($bin).TrimEnd('\', '/') + '\'
    $inBin = { param([string]$p) $p -and [IO.Path]::GetFullPath($p).StartsWith($binRoot, [StringComparison]::OrdinalIgnoreCase) }
    $entries = @(Get-Content $journal -Raw | ConvertFrom-Json | ForEach-Object { $_ })
    foreach ($e in $entries) {
        foreach ($p in @($e.path, $e.from, $e.to)) {
            if ($p -and -not (& $inBin $p)) {
                Stop-With "Journal entry '$p' lies outside '$binRoot'; inspect $journal before continuing."
            }
        }
    }
    [array]::Reverse($entries)
    $matched = 0
    foreach ($e in $entries) {
        if ($e.action -eq "moved" -and (Test-Path $e.to)) {
            if (Test-Path $e.from) { Stop-With "Both $($e.from) and $($e.to) exist. Keep the right one, then delete $journal." }
            Move-Item $e.to $e.from
            $matched++
        } elseif ($e.action -eq "added" -and (Test-Path $e.path)) {
            Remove-Item $e.path -Force
            $matched++
        }
    }
    if ($entries.Count -gt 0 -and $matched -eq 0) {
        Say "No journaled paths matched in $bin; keeping $journal so set-aside files are not stranded."
        return
    }
    Remove-Item $journal
    $aside = Join-Path $bin "_cdal_idcheck_aside"
    if ((Test-Path $aside) -and -not (Get-ChildItem $aside)) { Remove-Item $aside }
    Say "bin64 is back as it was ($($entries.Count) changes undone)."
}
function Stop-Game([System.Diagnostics.Process]$p) {
    if ($p.HasExited) { return }
    $p.CloseMainWindow() | Out-Null
    if (-not $p.WaitForExit(30000)) { Stop-Process -Id $p.Id -Force; $p.WaitForExit(15000) | Out-Null }
    Start-Sleep -Seconds 3
}

function Find-Python {
    $venv = Join-Path $env:LOCALAPPDATA "CDAL\request-venv\Scripts\python.exe"
    $list = @()
    if (Test-Path $venv) { $list += $venv }
    $list += @("py", "python")
    foreach ($c in $list) {
        if (-not (Get-Command $c -ErrorAction SilentlyContinue)) { continue }
        $ErrorActionPreference = "Continue"
        & $c -c "import capstone, sys; sys.exit(0 if sys.version_info >= (3, 10) else 1)" 2>$null
        $ok = $LASTEXITCODE -eq 0
        $ErrorActionPreference = "Stop"
        if ($ok) { return $c }
    }
    return $null
}
function Cdal {
    $ErrorActionPreference = "Continue"
    $old = $env:PYTHONPATH
    $env:PYTHONPATH = $python_dir
    try { & $script:py -m cdal_tools --db $Db @args | Out-Host; return $LASTEXITCODE }
    finally { $env:PYTHONPATH = $old }
}

# --- the game slot: one in-game job at a time ---------------------------------------------------------------
. (Join-Path $here 'game-slot.ps1')
if (-not $SlotFile) { $SlotFile = Join-Path $root ".work\GAME-SLOT.txt" }

# ==========================================================================================================
if (-not $GameDir) { $GameDir = Find-GameDir }
if (-not $GameDir) { Stop-With "Crimson Desert was not found in your Steam libraries. Run again with -GameDir `"<folder with bin64>`"." }
$bin = Join-Path $GameDir "bin64"
$exe = Join-Path $bin "CrimsonDesert.exe"
if (-not (Test-Path $exe)) { Stop-With "$exe does not exist. Check -GameDir." }
$reservation = Enter-CdalGameSlot $SlotFile "CDAL ID check"
if (-not $reservation) { Stop-With "The game slot is held." 4 }
try {
Restore-Bin64 $bin  # an interrupted earlier run
if (Get-Process -Name "CrimsonDesert" -ErrorAction SilentlyContinue) { Stop-With "The game is running. Close it, then run this again." }
if (-not (Test-Path (Join-Path $bin "cdal.dll"))) { Stop-With "cdal.dll is not in $bin. Install CDAL first (the probe hooks through it)." }
if (-not $Probe) {
    $Probe = @((Join-Path $here "CDAL.Probe.asi"), (Join-Path $root "build\Release\CDAL.Probe.asi"),
               (Join-Path $root "build\CDAL.Probe.asi")) | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Probe -or -not (Test-Path $Probe)) { Stop-With "CDAL.Probe.asi was not found. Build it (cmake --build build --config Release --target cdal_probe) or pass -Probe." }
$loader = $proxyDlls | Where-Object { Test-Path (Join-Path $bin $_) }
if (-not $loader) { Stop-With "No ASI loader in bin64. Install Ultimate ASI Loader (winmm.dll) into $bin." }
$script:py = Find-Python
if (-not $script:py) { Stop-With "Python 3.10+ with capstone is needed (py -m pip install capstone)." }

# 2. The plan: one probe-<n>.txt per game run (cdal.dll has 512 mid hook sites per process)
$stamp = Get-Date -Format "yyyyMMdd-HHmm"
if (-not $Out) { $Out = Join-Path $root ".work\id-check\$stamp" }
New-Item -ItemType Directory -Force $Out | Out-Null
$planArgs = @("idcheck", "plan", $exe, "-o", $Out, "--limit", $Limit)
if ($Ids) { $planArgs += @("--ids", $Ids) }
$code = Cdal @planArgs
if ($code) { Stop-With "idcheck plan failed (exit $code); is this build in the database?" }
$runs = @(Get-ChildItem $Out -Filter "probe-*.txt" | ForEach-Object { [int]($_.BaseName -replace '^probe-', '') } | Sort-Object)
if ($Run) { $runs = @($runs | Where-Object { $_ -in @($Run -split ',' | ForEach-Object { [int]$_.Trim() }) }) }
if (-not $runs) { Stop-With "Nothing to run (no probe-<n>.txt for -Run $Run)." }
Say "$($runs.Count) game run(s) of about 5 minutes each: $($runs -join ', ')."

$cdalDir = Join-Path $bin "CDAL"
$log = Join-Path $cdalDir "probe.log"
$probeTxt = Join-Path $cdalDir "probe.txt"
$results = @()
$world = $null
try {
    # 3. bin64 for the runs: the probe and its site list in, the other mods aside. Journal first, then move.
    $aside = Join-Path $bin "_cdal_idcheck_aside"
    $plan = @()
    foreach ($f in @(@{ path = (Join-Path $bin "CDAL.Probe.asi"); source = $Probe }, @{ path = $probeTxt; source = (Join-Path $Out "probe-$($runs[0]).txt") })) {
        if (Test-Path $f.path) { $plan += [pscustomobject]@{ action = "moved"; from = $f.path; to = (Join-Path $aside (Split-Path -Leaf $f.path)) } }
        $plan += [pscustomobject]@{ action = "added"; path = $f.path; source = $f.source }
    }
    if (Test-Path $log) { $plan += [pscustomobject]@{ action = "moved"; from = $log; to = (Join-Path $aside "probe.log") } }
    $plan += [pscustomobject]@{ action = "added"; path = $log; source = $null }  # the probe writes it
    foreach ($a in Get-ChildItem $bin -File -Filter *.asi) {
        if ($a.Name -in $keep -or $a.Name -eq "CDAL.Probe.asi") { continue }
        $plan += [pscustomobject]@{ action = "moved"; from = $a.FullName; to = (Join-Path $aside $a.Name) }
    }
    foreach ($e in $plan) {
        if ($e.action -eq "moved" -and (Test-Path $e.to)) { Stop-With "$($e.to) is already there; remove it first." }
    }
    $journal = @($plan | ForEach-Object {
        if ($_.action -eq "added") { [pscustomobject]@{ action = "added"; path = $_.path } }
        else { [pscustomobject]@{ action = "moved"; from = $_.from; to = $_.to } } })
    ConvertTo-Json -InputObject @($journal) | Set-Content (Get-Journal $bin) -Encoding UTF8
    New-Item -ItemType Directory -Force $cdalDir | Out-Null
    foreach ($e in $plan) {
        if ($e.action -eq "moved") { New-Item -ItemType Directory -Force $aside | Out-Null; Move-Item $e.from $e.to }
    }
    foreach ($e in $plan) { if ($e.action -eq "added" -and $e.source) { Copy-Item $e.source $e.path } }
    $set = @($plan | Where-Object { $_.action -eq "moved" -and $_.from -like "*.asi" } | ForEach-Object { Split-Path -Leaf $_.from })
    if ($set) { Say ("Set aside for these runs: " + ($set -join ", ")) }
    if (-not (Test-Path (Join-Path $bin "CrimsonFastLoad.asi"))) { Warn "Crimson FastLoad is not installed: the run clicks Play and can't confirm the world." }

    foreach ($n in $runs) {
        Copy-Item (Join-Path $Out "probe-$n.txt") $probeTxt -Force
        Remove-Item $log -ErrorAction SilentlyContinue
        $started = Get-Date
        $closedBy = $null
        $worldJson = Join-Path $Out "world-$n.json"
        $done = [IO.Path]::ChangeExtension($worldJson, ".done")
        Remove-Item $done -ErrorAction SilentlyContinue
        $wargs = @("-NoProfile", "-File", "`"$(Join-Path $here 'lab-world.ps1')`"", "-Out", "`"$worldJson`"",
                   "-WorldSeconds", $WorldSeconds, "-GameDir", "`"$GameDir`"")
        $world = Start-Process powershell -ArgumentList $wargs -WindowStyle Hidden -PassThru
        Say "Run $n of $($runs[-1]): starting the game through Steam..."
        Start-Process "steam://rungameid/$appId"
        $proc = $null
        for ($i = 0; $i -lt 180 -and -not $proc; $i++) {
            Start-Sleep -Seconds 1
            $proc = Get-Process -Name "CrimsonDesert" -ErrorAction SilentlyContinue | Select-Object -First 1
        }
        if (-not $proc) { Stop-With "The game did not start within 3 minutes. Check Steam." }
        $deadline = (Get-Date).AddMinutes($Minutes)
        $said = @{}
        # cdal.dll appends to hooks.log and never clears it: keep only what this run adds
        $hooksLog = Join-Path $cdalDir "hooks.log"
        $hooksFrom = if (Test-Path $hooksLog) { (Get-Item $hooksLog).Length } else { 0 }
        while (-not $proc.HasExited) {
            Start-Sleep -Seconds 2
            if (Test-Path $done) { $closedBy = "done"; Say "Run ${n}: the world check is done; closing the game..."; Stop-Game $proc; break }
            if ((Get-Date) -gt $deadline) { $closedBy = "deadline"; Warn "Run ${n}: $Minutes minutes are up; closing the game..."; Stop-Game $proc; break }
            # Hit lines follow the progress lines, so look further back than the last line.
            foreach ($step in @(Get-Content $log -Tail 400 -ErrorAction SilentlyContinue | Where-Object { $_ -match 'batch done|all sites done|watching ' })) {
                if (-not $said.ContainsKey($step)) { Say "  probe: $($step.Substring(14))"; $said[$step] = $true }
            }
        }
        if (-not $closedBy) { $closedBy = "itself"; Warn "Run ${n}: the game closed by itself after $([int]((Get-Date) - $started).TotalSeconds) s." }
        $proc.WaitForExit() | Out-Null
        if ($world -and -not $world.HasExited) { $world.WaitForExit(30000) | Out-Null; if (-not $world.HasExited) { $world.Kill() } }
        Start-Sleep -Seconds 5
        if (Test-Path $log) { Copy-Item $log (Join-Path $Out "probe-$n.log") }
        foreach ($c in @(Get-ChildItem $cdalDir -Filter "crash-*.txt" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $started })) {
            Copy-Item $c.FullName (Join-Path $Out "run$n-$($c.Name)")
            Warn "Run ${n}: cdal.dll wrote a crash note: $($c.Name) (copied to the output folder)."
        }
        if (Test-Path $hooksLog) {
            $fs = [IO.File]::Open($hooksLog, 'Open', 'Read', 'ReadWrite')
            try {
                if ($fs.Length -lt $hooksFrom) { $hooksFrom = 0 }  # started again from empty
                [void]$fs.Seek($hooksFrom, 'Begin')
                $part = New-Object byte[] ($fs.Length - $hooksFrom)
                [void]$fs.Read($part, 0, $part.Length)
                [IO.File]::WriteAllBytes((Join-Path $Out "hooks-$n.log"), $part)
            } finally { $fs.Dispose() }
        }
        $w = if (Test-Path $worldJson) { Get-Content $worldJson -Raw | ConvertFrom-Json } else { $null }
        $reached = if ($w -and $w.reached -eq "world") { "the world" } else { "the menu only" }
        $results += [pscustomobject]@{ run = $n; reached = $reached; closed = $closedBy; notes = @($w.notes | Where-Object { $_ }) }
        Say "Run ${n}: reached $reached; the game closed ($closedBy)."
    }
} finally {
    if ($world -and -not $world.HasExited) { $world.WaitForExit(30000) | Out-Null; if (-not $world.HasExited) { $world.Kill() } }
    Restore-Bin64 $bin
}
} finally { Exit-CdalGameSlot $reservation }

# 4. The report, over every run's log
if (-not (Get-ChildItem $Out -Filter "probe-*.log")) { Stop-With "The probe wrote no log: did cdal.dll and the ASI loader load? See $cdalDir." }
$md = Join-Path $Out "report.md"
$code = Cdal idcheck report $Out --strict
$note = "`n## The game runs`n`n| Run | Reached | The game closed |`n|---|---|---|`n"
foreach ($r in $results) { $note += "| $($r.run) | $($r.reached) | $($r.closed)$(if ($r.notes) { ': ' + ($r.notes -join '; ') }) |`n" }
$note += "`n``done`` means the world check finished; ``itself`` means the game closed or crashed on its own (look for a crash note in this folder; the last ``batch done`` line in that run's probe log says which hooks were being placed).`n"
Add-Content $md $note -Encoding UTF8
Say "Report: $md"
if (@($results | Where-Object { $_.closed -eq "itself" }).Count) { exit 2 }
exit $code
