#ifndef AppVersion
  #define AppVersion "0.1.10"
#endif
#ifndef BuildRoot
  #define BuildRoot "..\build"
#endif

[Setup]
AppId={{8E4D96D8-BD28-46F4-B0AB-4232BEBC6C69}
AppName=OpenNotepad
AppVersion={#AppVersion}
AppPublisher=OpenNotepad contributors
AppPublisherURL=https://github.com/eolobinhooooooooooooooohhoooooo/OpenNotepad
AppSupportURL=https://github.com/eolobinhooooooooooooooohhoooooo/OpenNotepad/issues
DefaultDirName={localappdata}\Programs\OpenNotepad
DefaultGroupName=OpenNotepad
PrivilegesRequired=lowest
MinVersion=10.0.10240
OutputDir=..\dist
OutputBaseFilename=OpenNotepad-Setup
SetupIconFile=..\resources\app.ico
UninstallDisplayIcon={app}\OpenNotepad.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
DisableWelcomePage=yes
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
CloseApplications=yes
RestartApplications=no
ChangesAssociations=yes
UninstallDisplayName=OpenNotepad
VersionInfoVersion={#AppVersion}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "{#BuildRoot}\x86\Release\OpenNotepad.exe"; DestDir: "{app}"; Flags: ignoreversion; Check: UseX86
Source: "{#BuildRoot}\x64\Release\OpenNotepad.exe"; DestDir: "{app}"; Flags: ignoreversion; Check: UseX64
Source: "{#BuildRoot}\arm64\Release\OpenNotepad.exe"; DestDir: "{app}"; Flags: ignoreversion; Check: IsArm64
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{userprograms}\OpenNotepad (Notepad)"; Filename: "{app}\OpenNotepad.exe"; WorkingDir: "{app}"; IconFilename: "{app}\OpenNotepad.exe"; Comment: "OpenNotepad text editor"; AppUserModelID: "OpenNotepad.Desktop"
Name: "{userdesktop}\OpenNotepad"; Filename: "{app}\OpenNotepad.exe"; Tasks: desktopicon

[InstallDelete]
Type: files; Name: "{userprograms}\OpenNotepad.lnk"

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\OpenNotepad.exe"; ValueType: string; ValueName: ""; ValueData: "{app}\OpenNotepad.exe"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "OpenNotepad"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "A native text reader and editor for plain-text documents."
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities"; ValueType: string; ValueName: "ApplicationIcon"; ValueData: "{app}\OpenNotepad.exe,0"
Root: HKCU; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "OpenNotepad"; ValueData: "Software\OpenNotepad\Capabilities"; Flags: uninsdeletevalue
Root: HKCU; Subkey: "Software\Classes\OpenNotepad.Text"; ValueType: string; ValueName: ""; ValueData: "OpenNotepad text document"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\OpenNotepad.Text\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\OpenNotepad.exe,0"
Root: HKCU; Subkey: "Software\Classes\OpenNotepad.Text\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\OpenNotepad.exe"" ""%1"""
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".txt"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".text"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".md"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".markdown"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".log"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".csv"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".tsv"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".ini"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".cfg"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".conf"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".json"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".xml"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".yaml"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\OpenNotepad\Capabilities\FileAssociations"; ValueType: string; ValueName: ".yml"; ValueData: "OpenNotepad.Text"
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "OpenNotepad"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\shell\open\command"; ValueType: string; ValueData: """{app}\OpenNotepad.exe"" ""%1"""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".txt"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".text"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".log"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".md"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".markdown"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".csv"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".tsv"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".ini"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".cfg"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".conf"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".json"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".xml"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".yaml"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\Applications\OpenNotepad.exe\SupportedTypes"; ValueType: string; ValueName: ".yml"; ValueData: ""

[Run]
Filename: "{app}\OpenNotepad.exe"; Description: "Open OpenNotepad"; Flags: nowait postinstall skipifsilent

[Code]
const
  SHCNE_UPDATEITEM = $00002000;
  SHCNF_PATHW = $0005;
  SHCNF_FLUSH = $1000;

procedure SHChangeNotify(EventId: Integer; Flags: Cardinal; Item1: String; Item2: Integer);
  external 'SHChangeNotify@shell32.dll stdcall';

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW or SHCNF_FLUSH,
      ExpandConstant('{userprograms}\OpenNotepad (Notepad).lnk'), 0);
end;

function UseX86: Boolean;
begin
  Result := not IsWin64;
end;

function UseX64: Boolean;
begin
  Result := IsWin64 and not IsArm64;
end;
