[Setup]
AppName=Nova Horizon
AppVersion=0.1.0
DefaultDirName={commoncf64}\VST3
DisableDirPage=no
UninstallFilesDir={autopf}\Nova Horizon
OutputDir=salida
OutputBaseFilename=NovaHorizon_Setup
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
[Files]
Source: "build\Synth_artefacts\Release\VST3\Nova Horizon.vst3\*"; DestDir: "{app}\Nova Horizon.vst3"; Flags: recursesubdirs ignoreversion
