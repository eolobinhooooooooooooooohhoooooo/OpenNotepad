param([string]$Directory = (Join-Path (Split-Path $PSScriptRoot -Parent) 'dist'))
$ErrorActionPreference = 'Stop'
$Directory = (Resolve-Path -LiteralPath $Directory).ProviderPath

function Get-AssetHash([string]$Path) {
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try {
        $stream = [IO.File]::OpenRead($Path)
        try {
            return [BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-', '').ToLowerInvariant()
        } finally { $stream.Dispose() }
    } finally {
        $algorithm.Dispose()
    }
}

$expected = @('OpenNotepad-Setup.exe', 'OpenNotepad-x86.zip', 'OpenNotepad-x64.zip', 'OpenNotepad-arm64.zip')
$entries = @(Get-Content -LiteralPath (Join-Path $Directory 'SHA256SUMS.txt'))
if ($entries.Count -ne $expected.Count) { throw 'Incomplete checksum manifest.' }
$seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach ($entry in $entries) {
    if ($entry -cnotmatch '^([a-f0-9]{64})  (OpenNotepad-(Setup\.exe|x86\.zip|x64\.zip|arm64\.zip))$') {
        throw 'Invalid checksum manifest entry.'
    }
    $hash = $Matches[1]
    $name = $Matches[2]
    if (!$seen.Add($name)) { throw 'Duplicate checksum manifest entry.' }
    $file = Join-Path $Directory $name
    if (!(Test-Path -LiteralPath $file -PathType Leaf) -or
        (Get-AssetHash $file) -cne $hash) {
        throw "Release asset is missing or has the wrong checksum: $name"
    }
}
foreach ($name in $expected) {
    if (!$seen.Contains($name)) { throw "Required release asset is missing: $name" }
}
$allowed = $expected + 'SHA256SUMS.txt'
$files = @(Get-ChildItem -LiteralPath $Directory -File -Force)
if ($files.Count -ne $allowed.Count -or @($files | Where-Object { $allowed -cnotcontains $_.Name }).Count) {
    throw 'Unexpected files in the release asset directory.'
}
Write-Output 'Verified the exact release asset set, unique manifest entries, and SHA-256 checksums.'
