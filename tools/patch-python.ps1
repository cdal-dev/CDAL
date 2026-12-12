# Select only an interpreter that can execute this phase. Lightweight checks need no packages.
function Find-PatchPython {
    param([string[]]$Modules = @())
    $venv = Join-Path $env:LOCALAPPDATA "CDAL\request-venv\Scripts\python.exe"
    $probe = "import sys; assert sys.version_info >= (3,10)"
    if ($Modules.Count) { $probe += "; import " + ($Modules -join ", ") }
    $savedPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "Continue"
        foreach ($candidate in @($venv, "python", "py", "python3")) {
            $cmd = Get-Command $candidate -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
            if (-not $cmd) { continue }
            & $cmd.Source -B -c $probe 2>$null | Out-Null
            if ($LASTEXITCODE -eq 0) { return $cmd.Source }
        }
    } finally { $ErrorActionPreference = $savedPreference }
    throw "No Python 3.10+ found with the required modules ($($Modules -join ', ')). Check the patch PC setup."
}
