# Windows game jobs take the same companion file as cc-agent and patch_day.py.
# The open handle excludes competing writers, even while the slot message is being written.
function Enter-CdalGameSlot([string]$Path, [string]$Owner) {
    if ($env:CDAL_GAME_SLOT_FILE) { $Path = $env:CDAL_GAME_SLOT_FILE }
    $Path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Path))
    $suffix = ' [CDAL lease]'
    $handle = $null
    try {
        try {
            $handle = [IO.File]::Open("$Path.lock", 'OpenOrCreate', 'ReadWrite', 'Read')
        } catch [IO.IOException] {
            # Command Center's child may borrow its own job's reservation.
        }
        $line = if ([IO.File]::Exists($Path)) { [IO.File]::ReadAllText($Path).Trim().Split([char]10)[0].Trim() }
        $job = $env:CDAL_COMMAND_CENTER_JOB
        if ($job -and $line -and $line.StartsWith('CDAL Command Center:') -and $line.Contains("(job $job), since ")) {
            return @{ Borrowed = $true }
        }
        if (-not $handle -or ($line -and $line -notmatch '^free' -and -not $line.EndsWith($suffix))) {
            return $null
        }
        $claim = "$Owner (process $PID)$suffix"
        [IO.File]::WriteAllText($Path, $claim)
        $slot = @{ Path = $Path; Claim = $claim; Handle = $handle }
        $handle = $null
        return $slot
    } finally { if ($handle) { $handle.Dispose() } }
}

function Exit-CdalGameSlot($Slot) {
    if (-not $Slot -or $Slot.Borrowed) { return }
    try {
        if ([IO.File]::Exists($Slot.Path) -and [IO.File]::ReadAllText($Slot.Path) -ceq $Slot.Claim) {
            [IO.File]::Delete($Slot.Path)
        }
    } finally { $Slot.Handle.Dispose() }
}
