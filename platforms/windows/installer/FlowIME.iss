; FlowIME v0.20.0 Windows x64 Inno Setup Installer Script
; Compiles into FlowIME-Windows-x64-Setup.exe (automated in GitHub Actions)

#define MyAppName "FlowIME"
#define MyAppVersion "0.20.0"
#define MyAppPublisher "FlowIME"
#define MyAppExeName "FlowIMESettings.exe"

[Setup]
AppId={{B8E5F412-9C7A-4D81-A342-61E9F4D8C199}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\FlowIME
DefaultGroupName={#MyAppName}
DisableDirPage=no
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2/ultra64
SolidCompression=yes
PrivilegesRequired=admin
OutputDir=..\..\..\dist
OutputBaseFilename=FlowIME-Windows-x64-Setup
SetupIconFile=..\resources\FlowIME.ico
UninstallDisplayIcon={app}\FlowIMESettings.exe
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Dirs]
Name: "{app}\user_data"; Permissions: users-modify; Tasks: localdata

[Files]
Source: "..\..\..\build-win\Release\flowime.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace
Source: "..\..\..\build-win\Release\FlowIMETSF.dll"; DestDir: "{app}"; Flags: ignoreversion regserver 64bit restartreplace
Source: "..\..\..\build-win-x86\Release\flowime.dll"; DestDir: "{app}\x86"; Flags: ignoreversion restartreplace
Source: "..\..\..\build-win-x86\Release\FlowIMETSF.dll"; DestDir: "{app}\x86"; Flags: ignoreversion regserver 32bit restartreplace
Source: "..\..\..\build-win\Release\FlowIMESettings.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\..\build-win\Release\dict_compiler.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\..\build-win\data\base.fdict"; DestDir: "{app}\data"; Flags: ignoreversion restartreplace
Source: "..\..\..\data\packs\*.txt"; DestDir: "{app}\data\packs"; Flags: ignoreversion
Source: "..\..\..\data\skins\*.json"; DestDir: "{app}\data\skins"; Flags: ignoreversion

[Registry]
Root: HKCU; Subkey: "Software\FlowIME"; ValueType: string; ValueName: "DataDir"; ValueData: "{app}\user_data"; Flags: uninsdeletevalue; Tasks: localdata

[Icons]
Name: "{group}\FlowIME"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\FlowIME"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Tasks]
Name: "localdata"; Description: "Store user dictionaries, packs & settings inside install folder (avoids C: drive AppData)"; GroupDescription: "Data Storage:"
Name: "desktopicon"; Description: "Create a desktop shortcut (FlowIME)"; GroupDescription: "Additional tasks:"

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch FlowIME Settings after installation"; Flags: nowait postinstall skipifsilent
