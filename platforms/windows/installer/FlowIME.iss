; FlowIME v2.0 Windows x64 Inno Setup Installer Script
; Compiles into FlowIME-Windows-x64-Setup.exe (automated in GitHub Actions)

#define MyAppName "清流输入法 FlowIME"
#define MyAppVersion "2.0.0"
#define MyAppPublisher "FlowIME"
#define MyAppExeName "FlowIMESettings.exe"

[Setup]
AppId={{B8E5F412-9C7A-4D81-A342-61E9F4D8C199}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\FlowIME
DefaultGroupName={#MyAppName}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2/ultra64
SolidCompression=yes
PrivilegesRequired=admin
OutputDir=..\..\..\dist
OutputBaseFilename=FlowIME-Windows-x64-Setup
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Files]
Source: "..\..\..\build-win\Release\flowime.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\..\build-win\Release\FlowIMETSF.dll"; DestDir: "{app}"; Flags: ignoreversion regserver 64bit
Source: "..\..\..\build-win\Release\FlowIMESettings.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\..\build-win\Release\dict_compiler.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\..\build-win\data\base.fdict"; DestDir: "{app}\data"; Flags: ignoreversion

[Icons]
Name: "{group}\清流输入法设置"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\清流输入法设置"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式（清流输入法设置）"; GroupDescription: "附加任务:"

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "安装完成后打开清流输入法设置面板"; Flags: nowait postinstall skipifsilent
