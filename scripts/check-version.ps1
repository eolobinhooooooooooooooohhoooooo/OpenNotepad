param([string]$Tag = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$source = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($source -notmatch 'project\(OpenNotepad VERSION ([0-9]+\.[0-9]+\.[0-9]+)') { throw 'Missing project version.' }
$version = $Matches[1]
$numeric = $version.Replace('.', ',') + ',0'
$resource = Get-Content (Join-Path $root 'resources\app.rc') -Raw
foreach ($field in @('FILEVERSION', 'PRODUCTVERSION')) {
    if ($resource -notmatch ($field + '\s+' + [regex]::Escape($numeric))) { throw "Mismatched $field." }
}
foreach ($field in @('FileVersion', 'ProductVersion')) {
    if ($resource -notmatch ('VALUE "' + $field + '", "' + [regex]::Escape($version) + '"')) { throw "Mismatched $field string." }
}
$manifest = Get-Content (Join-Path $root 'resources\app.manifest') -Raw
if (!$manifest.Contains('version="' + $version + '.0"')) { throw 'Mismatched manifest version.' }
$installer = Get-Content (Join-Path $root 'packaging\installer.iss') -Raw
if (!$installer.Contains('#define AppVersion "' + $version + '"')) { throw 'Mismatched installer version.' }
$app = Get-Content (Join-Path $root 'src\app.cpp') -Raw
if (!$app.Contains('L"OpenNotepad ' + $version + '\n')) { throw 'Mismatched About version.' }
if ($Tag -and $Tag -ne "v$version") { throw 'Release tag does not match the source version.' }
Write-Output "Validated OpenNotepad $version release metadata."
