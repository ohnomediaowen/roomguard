; Inno Setup script: installs RoomGuard.vst3 into the system VST3 folder and the standalone app.
#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif
#ifndef BuildDir
  #define BuildDir "..\..\build\RoomGuard_artefacts\Release"
#endif

[Setup]
AppId={{6B0E2C4A-3F1D-4C8E-9B57-52A1D0C4F1A9}
AppName=RoomGuard
AppVersion={#AppVersion}
AppPublisher=RoomGuard Audio
DefaultDirName={autopf}\RoomGuard
DefaultGroupName=RoomGuard
DisableProgramGroupPage=yes
OutputDir=..\..\dist
OutputBaseFilename=RoomGuard-{#AppVersion}-Windows
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName=RoomGuard

[Types]
Name: "full"; Description: "Plugin and standalone app"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plugin (for RigHost and other hosts)"; Types: full custom; Flags: fixed
Name: "app"; Description: "RoomGuard standalone app"; Types: full

[Files]
Source: "{#BuildDir}\VST3\RoomGuard.vst3\*"; DestDir: "{commoncf64}\VST3\RoomGuard.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#BuildDir}\Standalone\RoomGuard.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "..\..\README.md"; DestDir: "{app}"; Flags: ignoreversion isreadme

[Icons]
Name: "{group}\RoomGuard"; Filename: "{app}\RoomGuard.exe"; Components: app
Name: "{group}\Uninstall RoomGuard"; Filename: "{uninstallexe}"

[Run]
Filename: "{app}\RoomGuard.exe"; Description: "Launch RoomGuard standalone"; Flags: nowait postinstall skipifsilent; Components: app
