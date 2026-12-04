param([string]$Installer = '', [string]$ExpectedExecutable = '', [string]$ExpectedVersion = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (!$Installer) { $Installer = Join-Path $root 'dist\OpenNotepad-Setup.exe' }
if (!$ExpectedVersion) {
    $source = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
    if ($source -notmatch 'project\(OpenNotepad VERSION ([0-9.]+)') { throw 'Missing project version.' }
    $ExpectedVersion = $Matches[1]
}
$architecture = [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString().ToLowerInvariant()
$machines = @{ x86 = 0x014c; x64 = 0x8664; arm64 = 0xaa64 }
if (!$machines.ContainsKey($architecture)) { throw 'Unsupported test host architecture.' }
if (!$ExpectedExecutable) { $ExpectedExecutable = Join-Path $root "build\$architecture\Release\OpenNotepad.exe" }
$expectedHash = (Get-FileHash (Resolve-Path $ExpectedExecutable) -Algorithm SHA256).Hash
$app = Join-Path $env:LOCALAPPDATA 'Programs\OpenNotepad'
$hasExistingFiles = (Test-Path -LiteralPath $app) -and (@(Get-ChildItem -LiteralPath $app -Force).Count -gt 0)
$existingRegistration = Test-Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{8E4D96D8-BD28-46F4-B0AB-4232BEBC6C69}_is1'
if ($hasExistingFiles -or $existingRegistration) {
    throw 'An existing or incomplete installation must not be overwritten by this test.'
}
$systemNotepad = (Get-FileHash "$env:WINDIR\System32\notepad.exe").Hash
$extensions = @('.txt', '.text', '.md', '.markdown', '.log', '.csv', '.tsv', '.ini', '.cfg', '.conf', '.json', '.xml', '.yaml', '.yml')
$defaults = @{}
$settings = Join-Path $env:LOCALAPPDATA 'OpenNotepad\settings.ini'
$settingsHash = if (Test-Path $settings) { (Get-FileHash $settings).Hash } else { $null }
$shortcut = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\OpenNotepad (Notepad).lnk'
$installerPath = (Resolve-Path $Installer).Path
$sandbox = Join-Path ([IO.Path]::GetTempPath()) ('OpenNotepad-installer-' + [guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($sandbox)
[IO.File]::WriteAllText((Join-Path $sandbox 'settings.ini'), "[Application]`r`nDefaultPromptShown=1`r`n", [Text.Encoding]::Unicode)

Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class InstallerWindow {
    private const uint AssocStrProgId = 20;
    [DllImport("shlwapi.dll", CharSet=CharSet.Unicode)] private static extern uint AssocQueryString(uint flags, uint query, string association, string extra, StringBuilder output, ref uint size);
    public static string DefaultAssociation(string extension) {
        var output = new StringBuilder(256);
        uint size = 256;
        return AssocQueryString(0, AssocStrProgId, extension, null, output, ref size) == 0 ? output.ToString() : null;
    }
    private delegate bool Callback(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] private static extern bool EnumWindows(Callback callback, IntPtr data);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetClassName(IntPtr window, StringBuilder name, int count);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr window, StringBuilder text, int count);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);
    public static IntPtr Find(uint pid) {
        IntPtr result = IntPtr.Zero;
        EnumWindows((window, data) => {
            uint owner; GetWindowThreadProcessId(window, out owner);
            var name = new StringBuilder(128); GetClassName(window, name, 128);
            if (owner == pid && name.ToString() == "OpenNotepad.MainWindow") { result = window; return false; }
            return true;
        }, IntPtr.Zero);
        return result;
    }
}
'@

foreach ($extension in $extensions) {
    $defaults[$extension] = [InstallerWindow]::DefaultAssociation($extension)
}

function Assert($Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
    Write-Output "Passed: $Message"
}

function Get-PeMachine([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    $reader = [IO.BinaryReader]::new($stream)
    try {
        [void]$stream.Seek(0x3c, [IO.SeekOrigin]::Begin)
        $offset = $reader.ReadInt32()
        [void]$stream.Seek($offset, [IO.SeekOrigin]::Begin)
        if ($reader.ReadUInt32() -ne 0x00004550) { throw 'Invalid executable signature.' }
        return $reader.ReadUInt16()
    } finally { $reader.Dispose() }
}

function Assert-DefaultsUnchanged {
    foreach ($extension in $extensions) {
        Assert ([InstallerWindow]::DefaultAssociation($extension) -eq $defaults[$extension]) "Effective default $extension association remains unchanged"
    }
}

$installedByTest = $false
try {
    foreach ($pass in 1..2) {
        $process = Start-Process $installerPath -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/SP-' -Wait -PassThru
        Assert ($process.ExitCode -eq 0) "Installation pass $pass exited successfully"
        $installedByTest = $true
        $binary = Get-Item "$app\OpenNotepad.exe"
        Assert ($binary.VersionInfo.ProductName -eq 'OpenNotepad') 'Installed product identity is correct'
        Assert ($binary.VersionInfo.FileVersion -eq $ExpectedVersion) 'Installed version matches the release'
        Assert ((Get-PeMachine $binary.FullName) -eq $machines[$architecture]) 'Installed architecture matches Windows'
        Assert ((Get-FileHash $binary.FullName -Algorithm SHA256).Hash -eq $expectedHash) 'Installed executable matches the expected SHA-256'
        Assert (Test-Path $shortcut) 'Searchable Notepad Start menu shortcut installed'
        $link = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut)
        Assert ($link.TargetPath -eq $binary.FullName) 'Start menu shortcut targets the installed application'
        Assert ($link.WorkingDirectory -eq $app) 'Start menu shortcut uses the application directory'
        Assert ($link.IconLocation -match ('^' + [regex]::Escape($binary.FullName) + ',\s*0$')) 'Start menu shortcut uses the application icon'
        $shellFolder = (New-Object -ComObject Shell.Application).Namespace((Split-Path $shortcut))
        $shellItem = $shellFolder.ParseName((Split-Path $shortcut -Leaf))
        Assert ($shellItem.ExtendedProperty('System.AppUserModel.ID') -eq 'OpenNotepad.Desktop') 'Start menu shortcut uses the application identity'
        Assert ((Get-ItemProperty 'HKCU:\Software\RegisteredApplications').OpenNotepad -eq 'Software\OpenNotepad\Capabilities') 'Default Apps registration exists'
        foreach ($extension in $extensions) {
            Assert ((Get-ItemProperty 'HKCU:\Software\OpenNotepad\Capabilities\FileAssociations').$extension -eq 'OpenNotepad.Text') "Default Apps supports $extension"
        }
        $previousData = $env:OPENNOTEPAD_DATA_DIR
        $smoke = $null
        try {
            $env:OPENNOTEPAD_DATA_DIR = $sandbox
            $smoke = Start-Process $binary.FullName -WindowStyle Hidden -PassThru
            Assert ($smoke.WaitForInputIdle(10000)) 'Installed application reached an input-ready state'
            $window = [InstallerWindow]::Find($smoke.Id)
            Assert ($window -ne [IntPtr]::Zero) 'Installed editor window was created'
            $title = [Text.StringBuilder]::new(256)
            [void][InstallerWindow]::GetWindowText($window, $title, 256)
            Assert ($title.ToString() -eq 'Untitled - OpenNotepad') 'Installed window caption is English without broken characters'
            [void][InstallerWindow]::PostMessage($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
            Assert ($smoke.WaitForExit(5000) -and $smoke.ExitCode -eq 0) 'Installed application closes successfully'
        } finally {
            $env:OPENNOTEPAD_DATA_DIR = $previousData
            if ($smoke -and !$smoke.HasExited) { $smoke.Kill(); $smoke.WaitForExit() }
        }
        Assert ((Get-FileHash "$env:WINDIR\System32\notepad.exe").Hash -eq $systemNotepad) 'System Notepad remains unchanged'
        Assert-DefaultsUnchanged
    }
    $process = Start-Process "$app\unins000.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait -PassThru
    Assert ($process.ExitCode -eq 0) 'Uninstaller exited successfully'
    $installedByTest = $false
    Assert (!(Test-Path "$app\OpenNotepad.exe")) 'Application executable removed'
    Assert (!(Test-Path $shortcut)) 'Start menu shortcut removed'
    Assert (!(Test-Path 'HKCU:\Software\Classes\Applications\OpenNotepad.exe')) 'Open with registration removed'
    Assert (!(Test-Path 'HKCU:\Software\Classes\OpenNotepad.Text')) 'Application ProgID removed'
    Assert (!(Test-Path 'HKCU:\Software\OpenNotepad\Capabilities')) 'Application capabilities removed'
    Assert (!(Test-Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\App Paths\OpenNotepad.exe')) 'Application launch registration removed'
    Assert (!(Get-ItemProperty 'HKCU:\Software\RegisteredApplications' -ErrorAction SilentlyContinue).OpenNotepad) 'Default Apps registration removed'
    if ($settingsHash) { Assert ((Get-FileHash $settings).Hash -eq $settingsHash) 'Personal preferences preserved' }
    Assert ((Get-FileHash "$env:WINDIR\System32\notepad.exe").Hash -eq $systemNotepad) 'System Notepad remains unchanged after uninstall'
    Assert-DefaultsUnchanged
} finally {
    if ($installedByTest -and (Test-Path "$app\unins000.exe")) {
        [void](Start-Process "$app\unins000.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait -PassThru)
    }
    Remove-Item -LiteralPath $sandbox -Recurse -Force
}
