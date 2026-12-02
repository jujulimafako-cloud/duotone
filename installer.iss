[Setup]
AppName=Duotone
AppVersion=0.1.0
DefaultDirName={commoncf64}\VST3\Duotone.vst3
DisableDirPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=installer
OutputBaseFilename=Duotone-Setup
UninstallFilesDir={commonpf64}\Duotone

[Files]
Source: "build\Duotone_artefacts\Release\VST3\Duotone.vst3\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion
