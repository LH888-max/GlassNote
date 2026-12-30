; Optional Inno Setup 6 script template (GlassNote also builds a zero-dependency native GlassNoteSetup.exe via CMake)
#define MyAppName "GlassNote"
#define MyAppExeName "GlassNote.exe"
#define VerHandle FileOpen(SourcePath + "\..\VERSION.txt")
#define MyAppVersion Trim(FileRead(VerHandle))
#expr FileClose(VerHandle)

[Setup]
AppId={{8D6B4A7E-9E2C-4A9F-A7D5-3D9E4A12F811}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher=GlassNote
DefaultDirName={localappdata}\Programs\{#MyAppName}
DefaultGroupName={#MyAppName}
PrivilegesRequired=lowest
SetupIconFile=..\assets\GlassNote.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
OutputBaseFilename=GlassNote-Setup-v{#MyAppVersion}

[Languages]
Name: "chinesesimp"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加任务:"
Name: "autostart"; Description: "开机静默启动 GlassNote"; GroupDescription: "附加任务:"; Flags: unchecked

[Files]
Source: "..\_build\dev\{#MyAppExeName}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "GlassNote"; ValueData: """{app}\{#MyAppExeName}"" --silent"; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "立即启动 GlassNote"; Flags: nowait postinstall skipifsilent
