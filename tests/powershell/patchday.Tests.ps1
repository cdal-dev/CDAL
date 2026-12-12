# Executes selected production control flow with mocks. Never starts the game,
# calls Git, publishes anything, or touches the installed game folder.
param([Parameter(Mandatory = $true)][string]$OutDir)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
New-Item -ItemType Directory -Force $OutDir | Out-Null

function Read-Ast([string]$path) {
    $tokens = $null; $errors = $null
    $ast = [System.Management.Automation.Language.Parser]::ParseFile($path, [ref]$tokens, [ref]$errors)
    if ($errors) { throw ($errors | Out-String) }
    return $ast
}
function Assert-Equal($actual, $expected) {
    if ($actual -cne $expected) { throw "Expected '$expected', got '$actual'" }
}

$patch = Read-Ast (Join-Path $repo 'tools\patch-day.ps1')
# patch-day.ps1 is a thin wrapper over `python -m cdal_tools patch-day` (python/cdal_tools/patch_day.py, tested
# in python/tests/test_patch_day.py): every one of its parameters must reach the Python command line.
$text = $patch.Extent.Text
foreach ($prm in $patch.ParamBlock.Parameters) {
    $name = $prm.Name.VariablePath.UserPath
    $flag = '--' + (($name -creplace '([a-z0-9])([A-Z])', '$1-$2') -replace 'AI$', '-ai').ToLower() -replace '--+', '-'
    $flag = $flag -replace '^-', '--'
    if (-not $text.Contains("`"$flag`"")) { throw "patch-day.ps1 doesn't pass -$name on as $flag" }
}
if (-not $text.Contains('-m cdal_tools patch-day @a')) { throw 'patch-day.ps1 does not run cdal_tools patch-day' }
if (-not $text.Contains('exit $code')) { throw 'patch-day.ps1 does not pass the exit code on' }
Write-Host 'PASS: patch-day.ps1 passes every parameter and the exit code through to cdal patch-day'

# tools\patch-watch.ps1 is left out of the clean repository (python/cdal_tools/publish.py, EXCLUDE).
if (Test-Path (Join-Path $repo 'tools\patch-watch.ps1')) {
    & (Join-Path $PSScriptRoot 'watch.Tests.ps1') -OutDir $OutDir
} else {
    Write-Host 'SKIP: the patch watch checks (tools\patch-watch.ps1 is only in the work repository)'
}

