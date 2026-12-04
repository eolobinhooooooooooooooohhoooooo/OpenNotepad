$ErrorActionPreference = 'Stop'
$checker = Join-Path $PSScriptRoot 'check-assets.ps1'
$folder = Join-Path ([IO.Path]::GetTempPath()) ('OpenNotepad-assets-' + [guid]::NewGuid().ToString('N'))
$names = @('OpenNotepad-Setup.exe', 'OpenNotepad-x86.zip', 'OpenNotepad-x64.zip', 'OpenNotepad-arm64.zip')
$manifest = Join-Path $folder 'SHA256SUMS.txt'
$script:checks = 0

function Reset-Fixture {
    foreach ($name in $names) {
        [IO.File]::WriteAllText((Join-Path $folder $name), "Isolated checksum fixture: $name")
    }
    $entries = foreach ($name in $names) {
        $algorithm = [Security.Cryptography.SHA256]::Create()
        try {
            $hash = [BitConverter]::ToString($algorithm.ComputeHash([IO.File]::ReadAllBytes(
                (Join-Path $folder $name)))).Replace('-', '').ToLowerInvariant()
            '{0}  {1}' -f $hash, $name
        } finally { $algorithm.Dispose() }
    }
    $entries | Set-Content -LiteralPath $manifest -Encoding ascii
}

function Assert-Rejected([string]$Reason) {
    $rejected = $false
    try { & $checker -Directory $folder | Out-Null } catch { $rejected = $true }
    if (!$rejected) { throw "Invalid release assets were accepted: $Reason" }
    $script:checks++
}

try {
    [void][IO.Directory]::CreateDirectory($folder)
    Reset-Fixture
    & $checker -Directory $folder | Out-Null
    $script:checks++
    $valid = @(Get-Content -LiteralPath $manifest)
    @($valid[0], $valid[0], $valid[0], $valid[0]) | Set-Content -LiteralPath $manifest -Encoding ascii
    Assert-Rejected 'four duplicate entries hiding missing architecture checksums'
    Reset-Fixture
    $valid[0..2] | Set-Content -LiteralPath $manifest -Encoding ascii
    Assert-Rejected 'missing manifest entry'
    Reset-Fixture
    Remove-Item -LiteralPath (Join-Path $folder $names[2])
    Assert-Rejected 'missing payload'
    Reset-Fixture
    [IO.File]::AppendAllText((Join-Path $folder $names[1]), 'corruption')
    Assert-Rejected 'payload checksum mismatch'
    Reset-Fixture
    $valid[0].Replace('OpenNotepad-Setup.exe', '..\OpenNotepad-Setup.exe'), $valid[1], $valid[2], $valid[3] |
        Set-Content -LiteralPath $manifest -Encoding ascii
    Assert-Rejected 'path traversal in a manifest entry'
    Reset-Fixture
    'invalid', $valid[1], $valid[2], $valid[3] | Set-Content -LiteralPath $manifest -Encoding ascii
    Assert-Rejected 'malformed checksum'
    Reset-Fixture
    [IO.File]::WriteAllText((Join-Path $folder 'extra.txt'), 'This must never be published.')
    Assert-Rejected 'unexpected publishable file'
    [IO.File]::SetAttributes((Join-Path $folder 'extra.txt'), [IO.FileAttributes]::Hidden)
    Assert-Rejected 'unexpected hidden file'
    Remove-Item -LiteralPath (Join-Path $folder 'extra.txt') -Force
    Reset-Fixture
    Remove-Item -LiteralPath $manifest
    Assert-Rejected 'missing manifest'
    Reset-Fixture
    [array]::Reverse($valid)
    $valid | Set-Content -LiteralPath $manifest -Encoding ascii
    & $checker -Directory $folder | Out-Null
    $script:checks++
    Write-Output "$script:checks release-asset checks passed."
} finally {
    Remove-Item -LiteralPath $folder -Recurse -Force
}
