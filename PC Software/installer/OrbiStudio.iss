[Setup]
AppId={{5DBB6E13-3F9C-4609-AB47-EF6C6661B35C}
AppName=Orbi Studio
AppVersion={#OrbiVersion}
AppPublisher=Orbi
AppPublisherURL=https://github.com/WilliTourt/Orbi-SpaceMouse
DefaultDirName={autopf}\Orbi Studio
DisableDirPage=no
DefaultGroupName=Orbi Studio
DisableProgramGroupPage=no
AllowNoIcons=yes
UninstallDisplayIcon={app}\OrbiStudio.exe
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes
RestartApplications=no
WizardStyle=modern
OutputDir={#OutputPath}
OutputBaseFilename=OrbiStudio-{#OrbiVersion}-windows-x64-setup
SolidCompression=yes

[Files]
Source: "{#StagePath}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

#define SolidWorksClsid "{{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}"
#define SolidWorksClass "Software\Classes\CLSID\" + SolidWorksClsid
#define SolidWorksAddin "Software\SolidWorks\Addins\" + SolidWorksClsid

[Registry]
Root: HKLM; Subkey: "{#SolidWorksClass}"; ValueType: string; ValueData: "Orbi 3D Mouse"; Flags: uninsdeletekey
Root: HKLM; Subkey: "{#SolidWorksClass}\InprocServer32"; ValueType: string; ValueData: "{app}\Orbi-SolidWorks.dll"
Root: HKLM; Subkey: "{#SolidWorksClass}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"
Root: HKLM; Subkey: "{#SolidWorksClass}\ProgID"; ValueType: string; ValueData: "Orbi.SwAddin.1"
Root: HKLM; Subkey: "{#SolidWorksClass}\VersionIndependentProgID"; ValueType: string; ValueData: "Orbi.SwAddin"
Root: HKLM; Subkey: "{#SolidWorksClass}\Programmable"
Root: HKLM; Subkey: "{#SolidWorksClass}\TypeLib"; ValueType: string; ValueData: "{{C71C31CD-898C-11D4-AEF6-00C04F603FAF}"
Root: HKLM; Subkey: "Software\Classes\Orbi.SwAddin.1"; Flags: uninsdeletekey
Root: HKLM; Subkey: "Software\Classes\Orbi.SwAddin.1\CLSID"; ValueType: string; ValueData: "{#SolidWorksClsid}"
Root: HKLM; Subkey: "Software\Classes\Orbi.SwAddin"; Flags: uninsdeletekey
Root: HKLM; Subkey: "Software\Classes\Orbi.SwAddin\CLSID"; ValueType: string; ValueData: "{#SolidWorksClsid}"
Root: HKLM; Subkey: "{#SolidWorksAddin}"; ValueType: dword; ValueData: "1"; Flags: uninsdeletekey
Root: HKLM; Subkey: "{#SolidWorksAddin}"; ValueType: string; ValueName: "Title"; ValueData: "Orbi 3D Mouse"
Root: HKLM; Subkey: "{#SolidWorksAddin}"; ValueType: string; ValueName: "Description"; ValueData: "Orbi SpaceMouse integration"
Root: HKLM; Subkey: "{#SolidWorksAddin}"; ValueType: dword; ValueName: "DesktopAddinType"; ValueData: "2"
Root: HKLM; Subkey: "{#SolidWorksAddin}"; ValueType: dword; ValueName: "3DExperienceAddinType"; ValueData: "2"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Icons]
Name: "{group}\Orbi Studio"; Filename: "{app}\OrbiStudio.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Orbi Studio"; Filename: "{app}\OrbiStudio.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\OrbiStudio.exe"; Description: "Launch Orbi Studio"; Flags: nowait postinstall skipifsilent
