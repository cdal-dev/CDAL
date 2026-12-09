<#
.SYNOPSIS
    Packages the 13 showcase BSX Lua mods into standalone archives for Nexus Mods or GitHub Releases.

.DESCRIPTION
    Builds one standalone .zip archive per showcase mod without touching CDAL-BSX-v0.8.3.zip.
    Each zip extracts directly into Crimson Desert's bin64 folder:
      - BSX/scripts/<mod_id>/... (includes INSTALL.txt and LICENSE)
      - Optional BSX/plugins/* and CDAL/packs/* when a showcase mod pairs with a native plugin (e.g. photo_studio_pose)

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
    @{ Id = "dps_meter"; RelPath = "bsx\lua\cookbook\dps_meter"; Version = "2.1.0"; Tier = "Safe + Overlay UI"; Experimental = $false },
    @{ Id = "combat_overhaul_kit"; RelPath = "bsx\lua\examples\combat_overhaul_kit"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "player_toolkit"; RelPath = "bsx\lua\examples\player_toolkit"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "resume_anywhere"; RelPath = "bsx\lua\cookbook\resume_anywhere"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "smart_memory_trim"; RelPath = "bsx\lua\cookbook\smart_memory_trim"; Version = "1.0.0"; Tier = "Safe"; Experimental = $false },
    @{ Id = "photo_studio"; RelPath = "bsx\lua\examples\photo_studio"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "world_controller"; RelPath = "bsx\lua\examples\world_controller"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "fast_travel_bookmarks"; RelPath = "bsx\lua\cookbook\fast_travel_bookmarks"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "fishing_gathering_qol"; RelPath = "bsx\lua\cookbook\fishing_gathering_qol"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "auto_potion_lifesaver"; RelPath = "bsx\lua\cookbook\auto_potion_lifesaver"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "godmode_sandbox"; RelPath = "bsx\lua\cookbook\godmode_sandbox"; Version = "1.0.0"; Tier = "Changes + ServerCommands"; Experimental = $false },
    @{ Id = "photo_studio_pose"; RelPath = "bsx\lua\cookbook\photo_studio_pose"; Version = "1.0.0"; Tier = "Changes + ServerCommands + Native Bridge"; Experimental = $false; BridgeDll = "build\bsx\Release\PhotoPoseBridge.dll"; BridgeIni = "bsx\examples\photo_pose_bridge\PhotoPoseBridge.dll.ini"; PackDir = "bsx\examples\photo_pose_bridge\pack\dist\photo-pose-bridge"; PackName = "photo-pose-bridge" },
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
    if ($Entry.Experimental) {
        $warn = @"

IMPORTANT - EXPERIMENTAL TEST NOTICE:
  $($Entry.Id) and the game.vfx v2 pipeline are an EXPERIMENTAL TEST release.
  Multiple behaviors (including weapon alignment, sheathed/drawn state transitions,
  and effect cleanup across weapons) do not work as intended yet. Treat this archive
  as an early preview rather than a finished mod.
"@
    }
    $extraNote = ""
    if ($Entry.BridgeDll) {
        $extraNote = @"

  This archive also includes the companion native bridge plugin and site pack:
    bin64\BSX\plugins\$(Split-Path -Leaf $Entry.BridgeDll)
    bin64\BSX\plugins\$(Split-Path -Leaf $Entry.BridgeIni)
    bin64\CDAL\packs\$($Entry.PackName)\*.cdal
"@
    }
    $text = @"
Showcase BSX Lua Mod: $($Entry.Id) v$($Entry.Version)
Layer / Permissions : $($Entry.Tier)
Requires            : CDAL 0.8.3 (Public Beta) + BSX / BSX Lua 0.6.0 (Public Alpha)
$warn
Install steps:
  1. Make sure CDAL + BSX + BSX.Lua are installed in Crimson Desert's bin64 folder.
  2. Extract this zip's folders into bin64\ so the script lives at:
       bin64\BSX\scripts\$($Entry.Id)\script.json$extraNote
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
    $zipName = "$($entry.Id)-v$($entry.Version)-bsx.zip"
    $zipPath = Join-Path $OutDir $zipName
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }

    $stage = Join-Path ([System.IO.Path]::GetTempPath()) ("bsx-pkg-" + [guid]::NewGuid().ToString("N"))
    $destMod = Join-Path $stage ("BSX\scripts\" + $entry.Id)
    try {
        New-Item -ItemType Directory -Force -Path $destMod | Out-Null
        Copy-Item -Path (Join-Path $srcDir "*") -Destination $destMod -Recurse -Force
        Copy-Item -Path $licensePath -Destination (Join-Path $destMod "LICENSE") -Force
        Copy-Item -Path $noticesPath -Destination (Join-Path $destMod "THIRD_PARTY_NOTICES.md") -Force
        if ($entry.BridgeDll) {
            $dllSrc = Join-Path $root $entry.BridgeDll
            if (-not (Test-Path $dllSrc)) {
                throw "Missing built companion DLL at $dllSrc (build photo_pose_bridge in Release first)"
            }
            $pluginsDst = Join-Path $stage "BSX\plugins"
            New-Item -ItemType Directory -Force -Path $pluginsDst | Out-Null
            Copy-Item -Path $dllSrc -Destination $pluginsDst -Force
            if ($entry.BridgeIni) {
                Copy-Item -Path (Join-Path $root $entry.BridgeIni) -Destination $pluginsDst -Force
            }
            if ($entry.PackDir -and $entry.PackName) {
                $packDst = Join-Path $stage ("CDAL\packs\" + $entry.PackName)
                New-Item -ItemType Directory -Force -Path $packDst | Out-Null
                Copy-Item -Path (Join-Path $root ($entry.PackDir + "\*.cdal")) -Destination $packDst -Force
            }
        }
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
