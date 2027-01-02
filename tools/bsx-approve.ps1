# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
# Approves BSX Lua scripts and enables required INI capabilities in one step:
# "Approve BSX scripts.cmd" in bin64\BSX runs it.
# Matches `python -m cdal_tools bsx-approve`: SHA-256 follows the BSX Lua host
# ("BSX changes v1", every file except top-level data\ and settings.ini).
# python/tests/test_bsx_approve_ps.py checks that the two stay in sync.
#
#   powershell -ExecutionPolicy Bypass -File bsx-approve.ps1 [-Bin64 <folder>] [-Script <name>...] [-Yes]
#
# Exit codes: 0 done (also when nothing needed approval), 3 stopped with a reason already shown.
param(
    [string]$Bin64,          # default: the bin64 folder this file is in (bin64\BSX\bsx-approve.ps1)
    [string[]]$Script = @(), # only these script folders; default every one
    [switch]$Yes             # no questions (automated test runs only)
)
$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2

function Stop-With([string]$why) { Write-Host $why; exit 3 }

if (-not $Bin64) {
    $here = Split-Path -Parent $PSCommandPath
    $Bin64 = if ((Split-Path -Leaf $here) -ieq "BSX") { Split-Path -Parent $here } else { $here }
}
$bsx = Join-Path $Bin64 "BSX"
$scripts = Join-Path $bsx "scripts"
$iniPath = Join-Path $bsx "plugins\BSX.Lua.dll.ini"
$overlayDllPath = Join-Path $bsx "plugins\BSX.Overlay.dll"
$overlayIniPath = Join-Path $bsx "plugins\BSX.Overlay.dll.ini"
$coreIniPath = Join-Path $bsx "bsx.ini"
if (-not (Test-Path -LiteralPath (Join-Path $bsx "plugins\BSX.Lua.dll"))) {
    Stop-With "BSX Lua is not installed in $bsx (no plugins\BSX.Lua.dll). Install the BSX zip first."
}
if (-not (Test-Path -LiteralPath $scripts)) { Stop-With "No scripts folder in ${bsx}: there is nothing to approve." }
if (Get-Process -Name "CrimsonDesert" -ErrorAction SilentlyContinue) {
    Write-Host "The game is running: approvals and INI updates apply from the next start."
}

$utf8 = New-Object System.Text.UTF8Encoding($false)

function Test-SafeName([string]$name) {
    if (-not $name -or $name.Length -gt 255 -or $name -match '[\\:*?"<>|]' -or $name -match '[\x00-\x1f]') { return $false }
    foreach ($part in $name.Split('/')) {
        if (-not $part -or $part -eq "." -or $part -eq ".." -or $part.EndsWith(".") -or $part.EndsWith(" ")) { return $false }
    }
    return $true
}

# The files that count for the approval, as relative names with "/" and their bytes. Refuses links
# and junctions, as the host does, and the host's limits (1024 entries, 8 levels, 8 MiB in all).
function Get-Snapshot([string]$folder) {
    $files = @{}
    $state = @{ entries = 0; total = [int64]0 }
    $walk = {
        param([string]$path, [string]$prefix, [int]$depth)
        foreach ($child in Get-ChildItem -LiteralPath $path -Force) {
            if ($depth -eq 0 -and $child.Name -ieq "data") { continue }
            $state.entries++
            $relative = if ($prefix) { "$prefix/$($child.Name)" } else { $child.Name }
            if ($state.entries -gt 1024 -or $depth -ge 8 -or -not (Test-SafeName $relative)) {
                throw "static snapshot exceeds path/entry limits (1024 entries, 8 levels)"
            }
            if ($child.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "$relative is a link or junction" }
            if ($child.PSIsContainer) { & $walk $child.FullName $relative ($depth + 1); continue }
            $bytes = [IO.File]::ReadAllBytes($child.FullName)
            $state.total += $bytes.Length
            if ($state.total -gt 8MB) { throw "the script's files are larger than 8 MiB" }
            $files[$relative] = $bytes
        }
    }
    & $walk $folder "" 0
    return $files
}

# The game would not load these after an approval: a Lua source (main.lua, or a module require can name)
# over 256 KiB, or a settings.ini over 64 KiB. The same rule as bsx_doctor.refuse_oversized.
function Assert-FileSizes($files) {
    foreach ($name in ($files.Keys | Sort-Object)) {
        $limit = 0
        if ($name -ieq "settings.ini") { $limit = 65536 }
        elseif ($name.Length -le 68 -and $name -cmatch '\A[A-Za-z0-9_]+(/[A-Za-z0-9_]+){0,2}\.[Ll][Uu][Aa]\z' -and
                $name -notmatch '^data(/|\.lua$)' -and
                $name -notmatch '(^|/)(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(/|\.lua$)') { $limit = 262144 }
        $size = ([byte[]]$files[$name]).Length
        if ($limit -and $size -gt $limit) { throw "$name is $size bytes (maximum $limit bytes)" }
    }
}

function Get-Fingerprint($files) {
    $sha = [Security.Cryptography.SHA256]::Create()
    $buffer = New-Object System.IO.MemoryStream
    $head = $utf8.GetBytes("BSX changes v1`n")
    $buffer.Write($head, 0, $head.Length)
    $names = [string[]]@($files.Keys | Where-Object { $_ -ine "settings.ini" })
    [Array]::Sort($names, [StringComparer]::Ordinal)
    foreach ($name in $names) {
        $encoded = $utf8.GetBytes($name)
        $data = [byte[]]$files[$name]
        $buffer.Write([BitConverter]::GetBytes([uint64]$encoded.Length), 0, 8)
        $buffer.Write($encoded, 0, $encoded.Length)
        $buffer.Write([BitConverter]::GetBytes([uint64]$data.Length), 0, 8)
        $buffer.Write($data, 0, $data.Length)
    }
    $hash = $sha.ComputeHash($buffer.ToArray())
    return -join ($hash | ForEach-Object { $_.ToString("x2") })
}

$serverCmdMarkers = @(
    "game.companions.join", "game.companions.standby",
    "game.companions.follow", "game.companions.release", "game.companions.result",
    "game.stats.add", "game.equipment.", "game.world.set_", "game.world.reset_",
    "game.world.teleport", "game.world.snap_to_ground", "game.gameplay.set_",
    "game.movement.set_", "game.camera.set_", "game.camera.reset",
    "game.appearance.set_", "game.appearance.clear_", "game.appearance.apply_preset",
    "game.appearance.apply(", "game.appearance.rebuild",
    "game.hooks.add", "game.tweaks.", "game.input.set_capture",
    "game.ui.open_panel", "game.ui.close_panel", "game.ui.set_",
    "game.audio.play", "game.audio.stop", "game.render.set_", "game.render.reset_",
    "game.vfx.", "game.combat.set_", "game.combat.hitstop", "game.combat.clear_",
    "game.buffs.apply", "game.buffs.remove", "game.buffs.clear",
    "game.pet.", "game.vehicle.", "game.inventory.add", "game.inventory.remove",
    "game.actors.add_groggy", "game.actors.apply_impulse",
    "game.world.spawn_", "game.world.despawn_", "game.world.clear_spawned_", "game.world.move_actor",
    "game.combat.damage_actor", "game.combat.damage_result", "game.audio.post", "game.audio.set_",
    "game.input.set_gamepad_camera", "game.input.reset_gamepad_camera",
    "game.ui.add_class", "game.ui.remove_class", "game.ui.clear_hud_overrides",
    "game.blood.set_", "game.blood.configure", "game.blood.reset", "game.blood.clear_", "game.blood.clean_",
    "game.physics.set_", "game.physics.reset", "game.physics.trigger_", "game.physics.apply_", "game.physics.blast_",
    "game.physics.wake_area", "game.physics.break_radius", "game.physics.vortex_step", "game.physics.antigrav_pulse",
    "game.fishing.set_", "game.pets.set_", "game.pets.summon", "game.pets.dismiss", "game.mounts.set_",
    "game.skills.set_max_level", "game.skills.learn", "game.skills.reset",
    "game.interaction.auto_pickup", "game.minigames.set_"
)
$snapshotMarkers = @(
    "game.companions", "game.actors", "game.position", "game.stats.read", "game.in_cutscene",
    "game.player_state", "game.focused_player", "game.player_position", "character_changed",
    "mount_changed", "grab_changed",
    "quest_changed", "mission_changed", "wanted_changed", "game.missions.", "game.wanted.",
    "appearance_ready", "game.appearance.state", "game.appearance.part_materials", "game.appearance.apply(",
    "game.appearance.set_mesh_part", "game.appearance.set_decoration", "game.appearance.set_material_color",
    "game.appearance.rebuild",
    "game.world.raycast", "game.world.map_marker", "game.world.tracked_destination", "game.world.target",
    "game.world.ground_height", "game.world.map_zoom", "game.camera.pose", "game.camera.dof",
    "game.appearance.parts", "game.appearance.customization", "game.ui.observed_panels",
    "game.combat.action(", "game.combat.watch_", "game.combat.damage_actor", "game.combat.damage_result",
    "game.targeting", "game.projectiles.launch_vfx", "weapon_draw"
)

function Get-ScriptCapabilities($manifest, $files) {
    $caps = New-Object System.Collections.Generic.HashSet[string]
    $uses = @()
    if ($manifest.PSObject.Properties["uses"] -and $null -ne $manifest.uses) {
        $uses = @($manifest.uses)
    }
    $dataOnly = $manifest.PSObject.Properties["data_only"] -and $manifest.data_only -eq $true
    $tweaksKey = $files.Keys | Where-Object { $_ -ieq "tweaks.json" } | Select-Object -First 1
    $hasTweaks = $null -ne $tweaksKey
    $tweaksNeedsServer = $false
    if ($hasTweaks) {
        $tweaksNeedsServer = $true
        try {
            $tText = $utf8.GetString([byte[]]$files[$tweaksKey])
            if ($tText.Length -gt 0 -and $tText[0] -eq [char]0xFEFF) { $tText = $tText.Substring(1) }
            $tObj = $tText | ConvertFrom-Json
            if ($null -ne $tObj -and $tObj -is [pscustomobject]) {
                $tweaksNeedsServer = $false
                foreach ($prop in $tObj.PSObject.Properties) {
                    if ($prop.Name -notin @("schema_version", "description", "strings")) {
                        $tweaksNeedsServer = $true
                        break
                    }
                }
            }
        } catch {
            $tweaksNeedsServer = $true
        }
    }
    $luaChunks = New-Object System.Collections.Generic.List[string]
    foreach ($name in $files.Keys) {
        if ($name.ToLowerInvariant().EndsWith(".lua")) {
            $luaChunks.Add($utf8.GetString([byte[]]$files[$name]))
        }
    }
    $luaText = $luaChunks -join "`n"

    $needCmd = ($dataOnly -and -not $hasTweaks) -or $tweaksNeedsServer -or ($uses -contains "server_commands") -or ($uses -contains "server_stats") -or ($uses -contains "combat")
    if (-not $needCmd -and $luaText) {
        foreach ($m in $serverCmdMarkers) {
            if ($luaText.Contains($m)) { $needCmd = $true; break }
        }
    }
    if ($needCmd) { [void]$caps.Add("Lua.ServerCommands") }

    $needSnap = ($uses -contains "snapshots") -or ($uses -contains "positions") -or ($uses -contains "player")
    if (-not $needSnap -and $luaText) {
        foreach ($m in $snapshotMarkers) {
            if ($luaText.Contains($m)) { $needSnap = $true; break }
        }
    }
    if ($needSnap) { [void]$caps.Add("Lua.SnapshotProvider") }

    if (($uses -contains "ui") -or ($luaText -and ($luaText.Contains("bsx.ui") -or $luaText.Contains("bsx.draw")))) {
        [void]$caps.Add("Overlay.Enabled")
    }
    if ($luaText -and $luaText.Contains("bsx.save")) {
        [void]$caps.Add("BSX.CoSave")
    }
    if (($uses -contains "gamepad") -or ($luaText -and ($luaText.Contains('bsx.on("gamepad"') -or $luaText.Contains("bsx.on('gamepad'")))) {
        [void]$caps.Add("BSX.Gamepad")
    }
    return $caps
}

function Read-IniFile([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return @{ text = ""; unicode = $false } }
    $raw = [IO.File]::ReadAllBytes($path)
    if ($raw.Length -ge 2 -and $raw[0] -eq 0xFF -and $raw[1] -eq 0xFE) {
        return @{ text = [Text.Encoding]::Unicode.GetString($raw, 2, $raw.Length - 2); unicode = $true }
    }
    $start = if ($raw.Length -ge 3 -and $raw[0] -eq 0xEF -and $raw[1] -eq 0xBB -and $raw[2] -eq 0xBF) { 3 } else { 0 }
    return @{ text = $utf8.GetString($raw, $start, $raw.Length - $start); unicode = $false }
}

function Get-IniValue([string]$text, [string]$section, [string]$key, [bool]$caseInsensitiveKey = $false) {
    $current = $null
    $val = $null
    foreach ($line in ($text -split "`r?`n")) {
        $t = $line.Trim()
        if ($t -match '^\[(.*)\]$') { $current = $Matches[1].Trim(); continue }
        if ($null -eq $current -or $current -ine $section) { continue }
        $i = $t.IndexOf("=")
        if ($i -le 0) { continue }
        $k = $t.Substring(0, $i).Trim()
        $rest = $t.Substring($i + 1)
        if ($caseInsensitiveKey) {
            if ($k -ieq $key -and $null -eq $val) {
                $val = (($rest -split '[;#]', 2)[0]).Trim()
            }
        } elseif ($k -ceq $key) {
            $val = $rest.Trim()
        }
    }
    return $val
}

function Set-IniValues([string]$text, $values, [bool]$caseInsensitiveKeys = $false) {
    $lines = New-Object System.Collections.Generic.List[string]
    if ($text) { foreach ($l in ($text -split "`r?`n")) { $lines.Add($l) } }
    if ($lines.Count -gt 0 -and $lines[$lines.Count - 1] -eq "") { $lines.RemoveAt($lines.Count - 1) }
    foreach ($v in $values) {
        $current = $null; $sectionEnd = -1; $done = $false
        for ($i = 0; $i -lt $lines.Count; $i++) {
            $t = $lines[$i].Trim()
            if ($t -match '^\[(.*)\]$') {
                $current = $Matches[1].Trim()
                if ($current -ieq $v.section) { $sectionEnd = $i }
                continue
            }
            if ($null -eq $current -or $current -ine $v.section) { continue }
            if ($t -and -not $t.StartsWith(";") -and -not $t.StartsWith("#")) { $sectionEnd = $i }
            $eq = $t.IndexOf("=")
            if ($eq -gt 0 -and -not $t.StartsWith(";") -and -not $t.StartsWith("#")) {
                $k = $t.Substring(0, $eq).Trim()
                $hit = if ($caseInsensitiveKeys) { $k -ieq $v.key } else { $k -ceq $v.key }
                if ($hit) { $lines[$i] = "$k=$($v.value)"; $done = $true; break }
            }
        }
        if ($done) { continue }
        if ($sectionEnd -lt 0) {
            for ($i = 0; $i -lt $lines.Count; $i++) {
                if ($lines[$i].Trim() -match '^\[(.*)\]$' -and $Matches[1].Trim() -ieq $v.section) { $sectionEnd = $i }
            }
        }
        if ($sectionEnd -ge 0) { $lines.Insert($sectionEnd + 1, "$($v.key)=$($v.value)") }
        else {
            if ($lines.Count -gt 0 -and $lines[$lines.Count - 1].Trim()) { $lines.Add("") }
            $lines.Add("[$($v.section)]"); $lines.Add("$($v.key)=$($v.value)")
        }
    }
    return ($lines -join "`r`n") + "`r`n"
}

function Write-IniUtf8([string]$path, [string]$text) {
    $dir = Split-Path -Parent $path
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
    $tmp = "$path.tmp"
    [IO.File]::WriteAllBytes($tmp, $utf8.GetBytes($text))
    Move-Item -LiteralPath $tmp -Destination $path -Force
}

$ini = Read-IniFile $iniPath
$overlayDllExists = Test-Path -LiteralPath $overlayDllPath
$overlayIni = Read-IniFile $overlayIniPath
$coreIni = Read-IniFile $coreIniPath

$folders = @(Get-ChildItem -LiteralPath $scripts -Directory | Sort-Object Name)
if ($Script.Count) {
    $wanted = @($Script | ForEach-Object { $_.ToLowerInvariant() })
    foreach ($n in $wanted) { if (-not ($folders | Where-Object { $_.Name.ToLowerInvariant() -eq $n })) { Write-Host "No script folder named $n in $scripts." } }
    $folders = @($folders | Where-Object { $wanted -contains $_.Name.ToLowerInvariant() })
}

$values = New-Object System.Collections.Generic.List[object]
$overlayValues = New-Object System.Collections.Generic.List[object]
$coreValues = New-Object System.Collections.Generic.List[object]
$capRequesters = @{}
$approved = 0
$left = $false  # something was refused or declined

foreach ($folder in $folders) {
    try {
        if (-not (Test-SafeName $folder.Name)) { throw "unsafe script folder name" }
        $files = Get-Snapshot $folder.FullName
        $manifestName = @($files.Keys | Where-Object { $_ -ieq "script.json" }) | Select-Object -First 1
        if (-not $manifestName) { throw "no script.json" }
        $manifest = $utf8.GetString([byte[]]$files[$manifestName]) | ConvertFrom-Json
        Assert-FileSizes $files
    } catch {
        Write-Host "$($folder.Name): not approved: $($_.Exception.Message)"
        $left = $true
        continue
    }
    $tiers = @()
    if ($manifest.PSObject.Properties["changes"] -and $manifest.changes -eq $true) { $tiers += "Changes" }
    if ($manifest.PSObject.Properties["native"] -and $manifest.native -eq $true) { $tiers += "Native" }
    $digest = Get-Fingerprint $files
    $scriptActive = ($tiers.Count -eq 0)

    if ($tiers.Count -gt 0) {
        $have = @($tiers | Where-Object { (Get-IniValue $ini.text $_ $folder.Name $false) -eq "1" -and (Get-IniValue $ini.text "$_.SHA256" $folder.Name $false) -ieq $digest })
        if ($have.Count -eq $tiers.Count -and -not $Script.Count) {
            $scriptActive = $true
        } else {
            $author = if ($manifest.PSObject.Properties["author"] -and $manifest.author) { " by $($manifest.author)" } else { "" }
            Write-Host ""
            Write-Host "$($folder.Name): $($manifest.name) $($manifest.version)$author"
            if ($tiers -contains "Native") { Write-Host "  Native tier: the script runs with full access, like a DLL mod. Approve it only if you trust its author." }
            else { Write-Host "  Changes tier: the script may change the game through BSX Lua's checked helpers." }
            foreach ($name in ($files.Keys | Where-Object { $_ -ine "settings.ini" } | Sort-Object)) {
                Write-Host ("  {0} ({1} bytes)" -f $name, ([byte[]]$files[$name]).Length)
            }
            Write-Host "  SHA-256 $digest"
            $okApprove = $true
            if (-not $Yes) {
                $answer = Read-Host "Approve $($folder.Name)? [y/N]"
                $okApprove = ($answer.Trim().ToLowerInvariant() -in @("y", "yes"))
            }
            if (-not $okApprove) {
                Write-Host "$($folder.Name): not approved."
                $left = $true
            } else {
                foreach ($tier in $tiers) {
                    $values.Add(@{ section = $tier; key = $folder.Name; value = "1" })
                    $values.Add(@{ section = "$tier.SHA256"; key = $folder.Name; value = $digest })
                }
                $approved++
                $scriptActive = $true
            }
        }
    } elseif ($Script.Count) {
        Write-Host "$($folder.Name): needs no approval (it only reads the game)."
    }

    if ($scriptActive) {
        $caps = Get-ScriptCapabilities $manifest $files
        foreach ($cap in $caps) {
            if (-not $capRequesters.ContainsKey($cap)) {
                $capRequesters[$cap] = New-Object System.Collections.Generic.List[string]
            }
            $capRequesters[$cap].Add($folder.Name)
        }
    }
}

$capSpecs = @(
    @{ cap = "Lua.ServerCommands"; path = $iniPath; sec = "Lua"; key = "ServerCommands"; ok = ((Get-IniValue $ini.text "Lua" "ServerCommands" $false) -eq "1"); desc = "gameplay, world, combat, and tweaks.json changes ([Lua] ServerCommands=1)" },
    @{ cap = "Lua.SnapshotProvider"; path = $iniPath; sec = "Lua"; key = "SnapshotProvider"; ok = ((Get-IniValue $ini.text "Lua" "SnapshotProvider" $false) -ne "0"); desc = "read-only actor, position, and raycast snapshots ([Lua] SnapshotProvider=1)" },
    @{ cap = "Overlay.Enabled"; path = $overlayIniPath; sec = "Overlay"; key = "Enabled"; ok = ((-not $overlayDllExists) -or ((Get-IniValue $overlayIni.text "Overlay" "Enabled" $false) -eq "1")); desc = "in-game F10 overlay, HUDs, and mod UIs ([Overlay] Enabled=1, Experimental preview)" },
    @{ cap = "BSX.CoSave"; path = $coreIniPath; sec = "BSX"; key = "CoSave"; ok = ((Get-IniValue $coreIni.text "BSX" "CoSave" $true) -eq "1"); desc = "per-save slot storage for bsx.save ([BSX] CoSave=1)" },
    @{ cap = "BSX.Gamepad"; path = $coreIniPath; sec = "BSX"; key = "Gamepad"; ok = ((Get-IniValue $coreIni.text "BSX" "Gamepad" $true) -eq "1"); desc = "controller button hotkeys ([BSX] Gamepad=1)" }
)

foreach ($spec in $capSpecs) {
    if (-not $capRequesters.ContainsKey($spec.cap) -or $spec.ok) { continue }
    $reqs = ($capRequesters[$spec.cap] -join ", ")
    Write-Host ""
    Write-Host "Capability $($spec.sec).$($spec.key)=1 needed by ${reqs}: enables $($spec.desc)."
    if (-not $Yes) {
        $fileLeaf = Split-Path -Leaf $spec.path
        $ans = Read-Host "Enable $($spec.key)=1 in ${fileLeaf}? [y/N]"
        if ($ans.Trim().ToLowerInvariant() -notin @("y", "yes")) {
            Write-Host "  $($spec.sec).$($spec.key) left unchanged."
            $left = $true
            continue
        }
    }
    $entry = @{ section = $spec.sec; key = $spec.key; value = "1" }
    if ($spec.path -eq $iniPath) { $values.Add($entry) }
    elseif ($spec.path -eq $overlayIniPath) { $overlayValues.Add($entry) }
    else { $coreValues.Add($entry) }
}

$wroteAny = $false
# BSX reads plugin INIs as UTF-8 only (bsx.ini alone may be UTF-16), so a UTF-16 file is rewritten as UTF-8
if ($values.Count -or $ini.unicode) {
    $text = if ($values.Count) { Set-IniValues $ini.text $values $false } else { $ini.text }
    Write-IniUtf8 $iniPath $text
    $wroteAny = $true
    if ($ini.unicode) { Write-Host "BSX.Lua.dll.ini was UTF-16, which BSX can't read: saved it as UTF-8." }
}
if ($overlayValues.Count -or $overlayIni.unicode) {
    $text = if ($overlayValues.Count) { Set-IniValues $overlayIni.text $overlayValues $false } else { $overlayIni.text }
    Write-IniUtf8 $overlayIniPath $text
    $wroteAny = $true
    if ($overlayIni.unicode) { Write-Host "BSX.Overlay.dll.ini was UTF-16, which BSX can't read: saved it as UTF-8." }
}
if ($coreValues.Count) {
    $text = Set-IniValues $coreIni.text $coreValues $true
    Write-IniUtf8 $coreIniPath $text
    $wroteAny = $true
}

if ($values.Count -or $wroteAny) {
    Write-Host ""
    Write-Host "Wrote $approved script approval(s) and updated BSX settings. Restart the game to load them."
    Write-Host "A change to a script's files (other than settings.ini and data\) needs a new approval."
} elseif ($left) {
    Write-Host "Nothing was changed."
} else {
    Write-Host "Everything installed is already approved and configured."
}
exit 0
