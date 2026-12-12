# Windows PowerShell 5.1. Test receipt matching first, then the updater with offline fixtures.
$ErrorActionPreference = 'Stop'
$tool = Join-Path $PSScriptRoot '..\..\tools\update-data.ps1'
$tokens = $null
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile((Resolve-Path $tool), [ref]$tokens, [ref]$errors)
if ($errors) { throw $errors[0] }
foreach ($name in 'Get-PatchState', 'ConvertFrom-DeliveryJson') {
    $definition = $ast.Find({ param($n)
        $n -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq $name
    }, $true)
    . ([scriptblock]::Create($definition.Extent.Text))
}
$build = '1.0.0.4000'
$record = @{ build = $build; state = 'available'; revision = 'a' * 40; zip_sha256 = '1' * 64; catalog_sha256 = '2' * 64 }
$zip = @{ name = "CDAL-data-$build.zip"; digest = 'sha256:' + $record.zip_sha256 }
$catalog = @{ name = 'ids.json.gz'; digest = 'sha256:' + $record.catalog_sha256 }
$release = @{ tag_name = "data-$build"; assets = @($zip, $catalog) }
function Assert-Delivery($rows, $rel, $expected) {
    $actual = Get-PatchState $build $rows $rel
    if ($expected -ne $actual) { throw "Expected $expected, got $actual" }
}
Assert-Delivery @($record) $release 'available'
$records = @(ConvertFrom-DeliveryJson (ConvertTo-Json @($record, @{build = '1.0.0.3999'; state = 'failed'})))
if ($records.Count -ne 2) { throw 'delivery.json array not expanded' }
Assert-Delivery $records $release 'available'
Assert-Delivery @($record, $record) $release 'unknown'
Assert-Delivery @() $release 'unknown'
Assert-Delivery $record $null 'unknown'
Assert-Delivery @{build = '1.0.0.3999'; state = 'checking'} $null 'unknown'
foreach ($state in 'publishing', 'checking', 'failed') {
    Assert-Delivery @{build = $build; state = $state} $null $state
}
$catalog.digest = 'sha256:' + '3' * 64
Assert-Delivery $record $release 'unknown'
$release.assets = @($zip)
Assert-Delivery $record $release 'unknown'
Write-Host 'PASS: public delivery, suspended publication, delayed refresh, missing and ambiguous receipts'

# Exercise the real selection, extraction and data-release.json writer offline.
# The previous tag contains the installed build too, just like a refreshed three-build ZIP.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$game = Join-Path ([IO.Path]::GetTempPath()) ("cdal-delivery-test-" + [guid]::NewGuid().ToString("N"))
$folder = Join-Path $game 'bin64\CDAL'
$fixture = Join-Path $game 'update-data.ps1'
try {
    New-Item -ItemType Directory -Force $folder | Out-Null
    $exe = & "$PSScriptRoot\updater-fixture.ps1" -GameDir $game
    $vi = (Get-Item -LiteralPath $exe).VersionInfo
    $version = "$($vi.FileMajorPart).$($vi.FileMinorPart).$($vi.FileBuildPart).$($vi.FilePrivatePart)"
    $db = "cdal-$version.cdal"
    $archive = Join-Path $game 'previous.zip'
    $z = [IO.Compression.ZipFile]::Open($archive, 'Create')
    try {
        foreach ($name in $db, 'cdal-1.0.0.3999.cdal') {
            $writer = [IO.StreamWriter]::new($z.CreateEntry("CDAL/$name").Open())
            try { $writer.Write('replacement') } finally { $writer.Dispose() }
        }
    } finally { $z.Dispose() }
    Set-Content "$folder\$db" 'original' -NoNewline
    Set-Content "$folder\data-release.json" '{}' -NoNewline
    $mocks = {
        # If Windows cannot report a matching process's path the updater must still stop.
        if ($case -eq 'running') {
            function Get-Process([string]$Name) {
                if ($Name -ne [IO.Path]::GetFileNameWithoutExtension($exe)) { throw "Unexpected process $Name" }
                [pscustomobject]@{ Path = $null }
            }
        }
        function Get-Token { return }
        function Get-Api {
            $digest = (Get-FileHash "$GameDir\previous.zip" -Algorithm SHA256).Hash.ToLower()
            return @{ tag_name = 'data-1.0.0.3999'; published_at = '2026-01-01'; body = '<!-- CDAL:delivery-v1 -->'
                      assets = @(@{ name = 'CDAL-data-1.0.0.3999.zip'; digest = "sha256:$digest"; url = 'fixture' },
                                 @{ name = 'ids.json.gz'; digest = 'sha256:' + '2' * 64 }) }
        }
        function Save-Asset([string]$url, [string]$out) { Copy-Item "$GameDir\previous.zip" $out }
        function Get-DeliveryStatus {
            $receipt = @{ build = '1.0.0.3999'; state = 'available'; revision = 'a' * 40;
                          zip_sha256 = (Get-FileHash "$GameDir\previous.zip" -Algorithm SHA256).Hash.ToLower()
                          catalog_sha256 = '2' * 64 }
            $receipt
            if ($case -notin 'unlisted', 'running') {
                $other = $receipt.Clone()
                $other.build = $build
                $other.state = $case
                $other
            }
        }
    }
    $source = Get-Content -LiteralPath $fixture -Raw
    $anchor = '$script:auth = Get-Token'
    if (-not $source.Contains($anchor)) { throw 'Cannot inject offline fixture' }
    $source.Replace($anchor, $mocks.ToString() + [Environment]::NewLine + $anchor) | Set-Content $fixture -Encoding UTF8
    foreach ($case in 'failed', 'checking', 'publishing', 'unknown', 'available', 'running', 'unlisted') {
        $output = (& $fixture -GameDir $game -Force -NoPause 6>&1 | Out-String)
        if ($case -eq 'running') {
            if ($LASTEXITCODE -ne 3 -or $output -notmatch 'Close the game first' -or
                (Get-Content "$folder\$db" -Raw) -ne 'original') { throw $output }
            continue
        }
        if ($LASTEXITCODE) { throw $output }
        if ($case -eq 'unlisted') {
            $saved = Get-Content "$folder\data-release.json" -Raw | ConvertFrom-Json
            if ($saved.tag -ne 'data-1.0.0.3999' -or (Get-Content "$folder\$db" -Raw) -ne 'replacement') {
                throw "Unlisted version lost its working fallback. $output"
            }
        } else {
            if ((Get-Content "$folder\data-release.json" -Raw) -ne '{}' -or
                (Get-Content "$folder\$db" -Raw) -ne 'original' -or
                (Test-Path "$folder\cdal-1.0.0.3999.cdal") -or $output -match 'Downloading') {
                throw "Changed data without an exact release ($case). $output"
            }
            $expected = switch ($case) {
                'failed' { 'verification failed' }
                'checking' { 'being checked' }
                'publishing' { 'being published' }
                default { 'status unknown' }
            }
            if (-not $output.Contains("$expected for game version $version.")) { throw $output }
        }
    }
} finally {
    Remove-Item -LiteralPath $game -Recurse -Force
}
Write-Host 'PASS: missing exact tag, running game refusal, verified previous ZIP and unlisted fallback'
