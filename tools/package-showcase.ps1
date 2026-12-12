<#
.SYNOPSIS
    Packages the 12 showcase BSX Lua mods into standalone archives for Nexus Mods or GitHub Releases.

.DESCRIPTION
    Builds one standalone .zip archive per showcase mod without touching CDAL-BSX-v0.9.1.zip.
    Each zip extracts directly into Crimson Desert's bin64 folder:
      - BSX/scripts/<mod_id>/... (includes INSTALL.txt and LICENSE)

.EXAMPLE
    .\tools\package-showcase.ps1
.EXAMPLE
    .\tools\package-showcase.ps1 -OutDir C:\Temp\showcase-zips
#>
param(
    [string]$OutDir,
    [string[]]$Mod
)

$ErrorActionPreference = "Stop"
$here = $PSScriptRoot
$root = Split-Path -Parent $here
if (-not $OutDir) {
    $OutDir = Join-Path $root "dist\showcase"
}

$Showcase = @(
    @{ Id = "dps_meter"; RelPath = "bsx\lua\cookbook\dps_meter"; Version = "2.3.0"; Tier = "Safe + Overlay UI"; Experimental = $false },
    @{ Id = "combat_overhaul_kit"; RelPath = "bsx\lua\examples\combat_overhaul_kit"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "player_toolkit"; RelPath = "bsx\lua\examples\player_toolkit"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "resume_anywhere"; RelPath = "bsx\lua\cookbook\resume_anywhere"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "smart_memory_trim"; RelPath = "bsx\lua\cookbook\smart_memory_trim"; Version = "1.0.0"; Tier = "Safe"; Experimental = $false },
    @{ Id = "world_controller"; RelPath = "bsx\lua\examples\world_controller"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "fast_travel_bookmarks"; RelPath = "bsx\lua\cookbook\fast_travel_bookmarks"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "fishing_gathering_qol"; RelPath = "bsx\lua\cookbook\fishing_gathering_qol"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "auto_potion_lifesaver"; RelPath = "bsx\lua\cookbook\auto_potion_lifesaver"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "godmode_sandbox"; RelPath = "bsx\lua\cookbook\godmode_sandbox"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "photo_studio_pose"; DisplayName = "Crimson Frame"; ZipSlug = "crimson-frame"; RelPath = "bsx\lua\cookbook\photo_studio_pose"; Version = "1.0.0"; Tier = "Changes + Overlay, optional ServerCommands"; Experimental = $false },
    @{ Id = "spellcraft_enchants"; RelPath = "bsx\lua\cookbook\spellcraft_enchants"; Version = "4.0.0"; Tier = "Experimental Test (Changes + ServerCommands)"; Experimental = $true }
)

if ($Mod -and $Mod.Count -gt 0) {
    $Showcase = $Showcase | Where-Object { $Mod -contains $_.Id }
    if (-not $Showcase) {
        throw "No matching showcase mods found for filter: $($Mod -join ', ')"
    }
}

$licensePath = Join-Path $root "LICENSE"
if (-not (Test-Path $licensePath)) {
    throw "Missing repository LICENSE at $licensePath"
}
$noticesPath = Join-Path $root "THIRD_PARTY_NOTICES.md"
if (-not (Test-Path $noticesPath)) {
    throw "Missing repository THIRD_PARTY_NOTICES.md at $noticesPath"
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

function Write-InstallGuide([string]$TargetPath, [hashtable]$Entry) {
    $warn = ""
    if ($Entry.Id -eq "photo_studio_pose") {
        $warn = @"

Enable the experimental BSX Overlay and approve Changes. You can pose
and light Kliff without ServerCommands. Free Cam, mouse drag, depth of
field, weather, time and teleport need [Lua] ServerCommands=1.

After loading a save, press F10 and open Crimson Frame. Pick a pose
under Character & Pose and adjust lights under Lights & World. Use General
& Camera > Reset Everything & Return to Gameplay when finished.
See README.md for controls, saving and update instructions.
"@
    }
    if ($Entry.Experimental) {
        $warn = @"

IMPORTANT - EXPERIMENTAL TEST NOTICE:
  $($Entry.Id) and the game.vfx v2 pipeline are an EXPERIMENTAL TEST release.
  Multiple behaviors (including weapon alignment, sheathed/drawn state transitions,
  and effect cleanup across weapons) do not work as intended yet. Treat this archive
  as an early preview rather than a finished mod.
"@
    }
    $displayName = if ($Entry.DisplayName) { "$($Entry.DisplayName) ($($Entry.Id))" } else { $Entry.Id }
    $text = @"
Showcase BSX Lua Mod: $displayName v$($Entry.Version)
Layer / Permissions : $($Entry.Tier)
Requires            : CDAL 0.9.1 (Public Beta) + BSX / BSX Lua 0.7.1 (Public Alpha)
$warn
Install steps:
  1. Make sure CDAL + BSX + BSX.Lua are installed in Crimson Desert's bin64 folder.
  2. Extract this zip's folders into bin64\ so the script lives at:
       bin64\BSX\scripts\$($Entry.Id)\script.json
  3. Double-click "bin64\BSX\Approve BSX scripts.cmd" to approve the script and
     enable any required INI settings (including the F10 BSX Overlay for UI mods).
     You can also set [Overlay] Enabled=1 in bin64\BSX\plugins\BSX.Overlay.dll.ini
     and press F10 in game.
  4. Launch Crimson Desert. Logs are written to bin64\BSX\bsx.log.
"@
    [System.IO.File]::WriteAllText($TargetPath, $text, [System.Text.UTF8Encoding]::new($false))
}

$built = @()
foreach ($entry in $Showcase) {
    $srcDir = Join-Path $root $entry.RelPath
    if (-not (Test-Path (Join-Path $srcDir "script.json"))) {
        throw "Missing script.json in $srcDir"
    }
    $zipSlug = if ($entry.ZipSlug) { $entry.ZipSlug } else { $entry.Id }
    $zipName = "$zipSlug-v$($entry.Version)-bsx.zip"
    $zipPath = Join-Path $OutDir $zipName
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }

    $stage = Join-Path ([System.IO.Path]::GetTempPath()) ("bsx-pkg-" + [guid]::NewGuid().ToString("N"))
    $destMod = Join-Path $stage ("BSX\scripts\" + $entry.Id)
    try {
        New-Item -ItemType Directory -Force -Path $destMod | Out-Null
        if ($entry.Id -eq "photo_studio_pose") {
            # Only ship the static catalogs. Players store their own shots and presets in data.
            Copy-Item -Path (Join-Path $srcDir "*.lua") -Destination $destMod
            foreach ($name in @("locales", "script.json", "settings.ini", "README.md")) {
                Copy-Item -LiteralPath (Join-Path $srcDir $name) -Destination $destMod -Recurse
            }
            $dataDir = New-Item -ItemType Directory -Path (Join-Path $destMod "data")
            Copy-Item -LiteralPath (Join-Path $srcDir "data\catalogs") -Destination $dataDir.FullName -Recurse
        } else {
            Copy-Item -Path (Join-Path $srcDir "*") -Destination $destMod -Recurse -Force
        }
        Copy-Item -Path $licensePath -Destination (Join-Path $destMod "LICENSE") -Force
        Copy-Item -Path $noticesPath -Destination (Join-Path $destMod "THIRD_PARTY_NOTICES.md") -Force
        Write-InstallGuide -TargetPath (Join-Path $destMod "INSTALL.txt") -Entry $entry

        $zip = [System.IO.Compression.ZipFile]::Open($zipPath, [System.IO.Compression.ZipArchiveMode]::Create)
        try {
            $files = Get-ChildItem -Path $stage -Recurse -File | Sort-Object FullName
            foreach ($f in $files) {
                $rel = $f.FullName.Substring($stage.Length + 1).Replace('\', '/')
                [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                    $zip, $f.FullName, $rel, [System.IO.Compression.CompressionLevel]::Optimal
                ) | Out-Null
            }
        } finally {
            $zip.Dispose()
        }
        $built += $zipPath
        Write-Host ("Packaged {0} -> {1}" -f $entry.Id, $zipName)
    } finally {
        if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
    }
}

Write-Host ("Done: {0} showcase archive(s) written to {1}" -f $built.Count, $OutDir)
