param([string]$Installer = '')
$ErrorActionPreference = 'Stop'
if (!$Installer) { $Installer = Join-Path $PSScriptRoot '..\dist\OpenNotepad-Setup.exe' }
$app = Join-Path $env:LOCALAPPDATA 'Programs\OpenNotepad'
if (Test-Path "$app\OpenNotepad.exe") { throw 'Uninstall the existing app before running this isolated install test.' }
$systemNotepad = (Get-FileHash "$env:WINDIR\System32\notepad.exe").Hash
$choiceKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\.txt\UserChoice'
$default = (Get-ItemProperty $choiceKey -ErrorAction SilentlyContinue).ProgId
$settings = Join-Path $env:LOCALAPPDATA 'OpenNotepad\settings.ini'
$settingsHash = if (Test-Path $settings) { (Get-FileHash $settings).Hash } else { $null }
$shortcut = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\OpenNotepad.lnk'
$installerPath = (Resolve-Path $Installer).Path

function Assert($Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
    Write-Output "Passed: $Message"
}

foreach ($pass in 1..2) {
    $process = Start-Process $installerPath -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/SP-' -Wait -PassThru
    Assert ($process.ExitCode -eq 0) "Installation pass $pass exited successfully"
    Assert (Test-Path "$app\OpenNotepad.exe") 'Application executable installed'
    Assert (Test-Path $shortcut) 'Start menu shortcut installed'
    $binary = Get-Item "$app\OpenNotepad.exe"
    Assert ($binary.VersionInfo.ProductName -eq 'OpenNotepad') 'Installed product identity is correct'
    Assert (Test-Path 'HKCU:\Software\Classes\Applications\OpenNotepad.exe\shell\open\command') 'Open with registration exists'
    Assert ((Get-FileHash "$env:WINDIR\System32\notepad.exe").Hash -eq $systemNotepad) 'System Notepad remains unchanged'
    Assert ((Get-ItemProperty $choiceKey -ErrorAction SilentlyContinue).ProgId -eq $default) 'Default text association remains unchanged'
}

$process = Start-Process "$app\unins000.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait -PassThru
Assert ($process.ExitCode -eq 0) 'Uninstaller exited successfully'
Assert (!(Test-Path "$app\OpenNotepad.exe")) 'Application executable removed'
Assert (!(Test-Path $shortcut)) 'Start menu shortcut removed'
Assert (!(Test-Path 'HKCU:\Software\Classes\Applications\OpenNotepad.exe')) 'Open with registration removed'
if ($settingsHash) { Assert ((Get-FileHash $settings).Hash -eq $settingsHash) 'Preferences preserved during reinstall and uninstall' }
Assert ((Get-FileHash "$env:WINDIR\System32\notepad.exe").Hash -eq $systemNotepad) 'System Notepad remains unchanged after uninstall'
Assert ((Get-ItemProperty $choiceKey -ErrorAction SilentlyContinue).ProgId -eq $default) 'Default text association remains unchanged after uninstall'
