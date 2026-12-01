#ifndef AppVersion
  #define AppVersion "0.1.1"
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
Name: "{userprograms}\OpenNotepad"; Filename: "{app}\OpenNotepad.exe"
Name: "{userdesktop}\OpenNotepad"; Filename: "{app}\OpenNotepad.exe"; Tasks: desktopicon

[Registry]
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
function UseX86: Boolean;
begin
  Result := not IsWin64;
end;

function UseX64: Boolean;
begin
  Result := IsWin64 and not IsArm64;
end;
