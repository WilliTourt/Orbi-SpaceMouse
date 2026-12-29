[Setup]
AppId={{5DBB6E13-3F9C-4609-AB47-EF6C6661B35C}
AppName=Orbi Studio
AppVersion={#OrbiVersion}
AppPublisher=WilliTourt
AppPublisherURL=https://github.com/WilliTourt/Orbi-SpaceMouse
VersionInfoCompany=WilliTourt
VersionInfoVersion={#OrbiVersion}.0
VersionInfoProductVersion={#OrbiVersion}.0
VersionInfoProductName=Orbi Studio
VersionInfoDescription=Orbi Studio Setup
VersionInfoCopyright=Copyright (C) 2026 WilliTourt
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
ShowLanguageDialog=no
SetupLogging=yes
WizardStyle=modern
OutputDir={#OutputPath}
OutputBaseFilename=OrbiStudio-{#OrbiVersion}-windows-x64-setup
SolidCompression=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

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

Root: HKCU; Subkey: "Software\SolidWorks\AddInsStartup\{#SolidWorksClsid}"; ValueType: dword; ValueData: "1"; Flags: uninsdeletevalue

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Icons]
Name: "{group}\Orbi Studio"; Filename: "{app}\OrbiStudio.exe"; WorkingDir: "{app}"
Name: "{group}\Blender Plugin"; Filename: "{app}\plugins\blender"
Name: "{autodesktop}\Orbi Studio"; Filename: "{app}\OrbiStudio.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{sys}\regsvr32.exe"; Parameters: "/s ""{app}\OrbiTdxInput.dll"""; StatusMsg: "Registering TDxInput compatibility layer..."; Flags: runhidden waituntilterminated
Filename: "{app}\OrbiStudio.exe"; Description: "Launch Orbi Studio"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{sys}\regsvr32.exe"; Parameters: "/u /s ""{app}\OrbiTdxInput.dll"""; Flags: runhidden waituntilterminated; RunOnceId: "UnregisterTdxInput"

[UninstallDelete]
Type: files; Name: "{app}\kicad-navlib.txt"
Type: files; Name: "{app}\kicad-navlib.sha256"
Type: files; Name: "{app}\kicad-integration.log"
Type: files; Name: "{app}\created-3dx-version.txt"

[Code]
var
  IntegrationResult: String;

function FindKiCadBin: String;
var
  Names: TArrayOfString;
  I, V, R: Integer;
  SubKey, Display, Location, Candidate, Drive: String;
  Roots: array[0..1] of Integer;
  Versions: array[0..5] of String;
begin
  Result := '';
  Versions[0] := '11.0';
  Versions[1] := '10.0';
  Versions[2] := '9.0';
  Versions[3] := '8.0';
  Versions[4] := '7.0';
  Versions[5] := '6.0';

  Roots[0] := HKLM;
  Roots[1] := HKCU;
  for R := 0 to 1 do
  begin
    if not RegGetSubkeyNames(Roots[R], 'Software\Microsoft\Windows\CurrentVersion\Uninstall', Names) then
      Continue;
    for I := 0 to GetArrayLength(Names) - 1 do
    begin
      SubKey := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\' + Names[I];
      if not RegQueryStringValue(Roots[R], SubKey, 'DisplayName', Display) then
        Continue;
      if Pos('kicad', Lowercase(Display)) = 0 then
        Continue;
      if not RegQueryStringValue(Roots[R], SubKey, 'InstallLocation', Location) then
        Continue;
      if Location = '' then
        Continue;
      Candidate := AddBackslash(Location) + 'bin';
      if FileExists(Candidate + '\kicad.exe') then
      begin
        Result := Candidate;
        Exit;
      end;
    end;
  end;

  for I := Ord('C') to Ord('Z') do
  begin
    Drive := Chr(I) + ':';
    if not DirExists(Drive + '\') then
      Continue;
    for V := 0 to High(Versions) do
    begin
      Candidate := Drive + '\KiCad\' + Versions[V] + '\bin';
      if FileExists(Candidate + '\kicad.exe') then
      begin
        Result := Candidate;
        Exit;
      end;

      Candidate := Drive + '\Program Files\KiCad\' + Versions[V] + '\bin';
      if FileExists(Candidate + '\kicad.exe') then
      begin
        Result := Candidate;
        Exit;
      end;

      Candidate := Drive + '\Program Files (x86)\KiCad\' + Versions[V] + '\bin';
      if FileExists(Candidate + '\kicad.exe') then
      begin
        Result := Candidate;
        Exit;
      end;
    end;
  end;
end;

// Older releases have no ownership hash. Recognize their two embedded identifiers.
function IsOrbiNavlib(const FileName: String): Boolean;
var
  Contents: AnsiString;
begin
  Result := False;
  if LoadStringFromFile(FileName, Contents) then
    Result := (Pos('OrbiNavlibWindow', Contents) > 0) and
              (Pos('OrbiNavlib.log', Contents) > 0);
end;

procedure ReportIntegration(const Message: String);
begin
  IntegrationResult := 'KiCad integration: ' + Message;
  Log(IntegrationResult);
  if not SaveStringToFile(ExpandConstant('{app}\kicad-integration.log'),
      IntegrationResult + #13#10, True) then
    Log('Could not write the KiCad integration result log.');
end;

procedure EnsureKiCadDriverVersion;
begin
  if RegValueExists(HKLM, 'Software\3Dconnexion\3DxSoftware', 'Version') then
    Exit;
  // Record ownership before changing the registry.
  if not SaveStringToFile(ExpandConstant('{app}\created-3dx-version.txt'), '1', False) then
  begin
    ReportIntegration('DLL installed, but driver version ownership could not be recorded.');
    Exit;
  end;
  if not RegWriteStringValue(HKLM, 'Software\3Dconnexion\3DxSoftware', 'Version', '10.9.15') then
  begin
    DeleteFile(ExpandConstant('{app}\created-3dx-version.txt'));
    ReportIntegration('DLL installed, but the driver version could not be registered.');
  end;
end;

procedure CopyNavlibToKiCad;
var
  Source, Target, Backup, KiCadBin: String;
begin
  KiCadBin := FindKiCadBin;
  if KiCadBin = '' then
  begin
    ReportIntegration('Skipped because KiCad was not detected.');
    Exit;
  end;
  Source := ExpandConstant('{app}\TDxNavLib.dll');
  if not FileExists(Source) then
  begin
    ReportIntegration('Failed because the bundled TDxNavLib.dll is missing.');
    Exit;
  end;
  Target := AddBackslash(KiCadBin) + 'TDxNavLib.dll';
  Backup := Target + '.orbibak';
  if FileExists(Target) and not IsOrbiNavlib(Target) then
  begin
    if FileExists(Backup) then
    begin
      // A different original requires manual resolution to preserve both files.
      if GetSHA256OfFile(Target) <> GetSHA256OfFile(Backup) then
      begin
        ReportIntegration('Skipped because an existing backup differs from ' + Target + '.');
        Exit;
      end;
    end
    else if not CopyFile(Target, Backup, True) then
    begin
      ReportIntegration('Failed to back up ' + Target + '. Close KiCad and run Setup again.');
      Exit;
    end;
  end;
  // Keep the legacy marker as one path for the runtime integration helper.
  if not SaveStringToFile(ExpandConstant('{app}\kicad-navlib.txt'),
      Target, False) then
  begin
    ReportIntegration('Failed to record ownership for ' + Target + '.');
    Exit;
  end;
  if not SaveStringToFile(ExpandConstant('{app}\kicad-navlib.sha256'),
      GetSHA256OfFile(Source), False) then
    Log('Could not record the KiCad DLL hash. Legacy ownership detection will be used.');
  if not CopyFile(Source, Target, False) then
  begin
    ReportIntegration('Failed to copy to ' + Target + '. Close KiCad and run Setup again.');
    Exit;
  end;
  ReportIntegration('Installed in ' + KiCadBin + '.');
  EnsureKiCadDriverVersion;
end;

procedure RemoveNavlibFromKiCad;
var
  Target, Backup, Version: String;
  ExpectedHash: AnsiString;
  Lines: TArrayOfString;
  Owned: Boolean;
begin
  if LoadStringsFromFile(ExpandConstant('{app}\kicad-navlib.txt'), Lines) then
    if GetArrayLength(Lines) > 0 then
    begin
      Target := Lines[0];
      Backup := Target + '.orbibak';
      Owned := False;
      if FileExists(Target) then
      begin
        if LoadStringFromFile(ExpandConstant('{app}\kicad-navlib.sha256'), ExpectedHash) then
          Owned := CompareText(GetSHA256OfFile(Target), Trim(String(ExpectedHash))) = 0;
        // The runtime helper may update the DLL independently of this hash.
        if not Owned then
          Owned := IsOrbiNavlib(Target);
      end;
      if Owned or not FileExists(Target) then
      begin
        if FileExists(Backup) and not IsOrbiNavlib(Backup) then
        begin
          if CopyFile(Backup, Target, False) then
          begin
            Log('Restored KiCad DLL from ' + Backup);
            if not DeleteFile(Backup) then
              Log('Could not remove the restored KiCad backup: ' + Backup);
          end
          else
            Log('Could not restore KiCad DLL. Backup retained at ' + Backup);
        end
        else if Owned then
        begin
          if not DeleteFile(Target) then
            Log('Could not remove Orbi KiCad DLL: ' + Target);
        end;
      end
      else
        Log('Preserved replacement KiCad DLL and backup at ' + Target);
    end;

  if FileExists(ExpandConstant('{app}\created-3dx-version.txt')) then
    if RegQueryStringValue(HKLM, 'Software\3Dconnexion\3DxSoftware', 'Version', Version) then
      if Version = '10.9.15' then
        if not RegDeleteValue(HKLM, 'Software\3Dconnexion\3DxSoftware', 'Version') then
          Log('Could not remove the Orbi-created driver version value.');
end;

procedure RemoveManagedIntegrations;
var
  Apps: array[0..7] of String;
  I, ExitCode: Integer;
  Params: String;
begin
  Apps[0] := 'SolidWorks';
  Apps[1] := 'KiCad';
  Apps[2] := 'Blender';
  Apps[3] := 'Photoshop';
  Apps[4] := 'Premiere Pro';
  Apps[5] := 'Fusion';
  Apps[6] := 'CATIA';
  Apps[7] := 'Siemens NX';
  for I := 0 to GetArrayLength(Apps) - 1 do
  begin
    Params := '-NoProfile -ExecutionPolicy Bypass -File "' + ExpandConstant('{app}\integrations.ps1') +
      '" -Application "' + Apps[I] + '" -Action Remove -PayloadDir "' + ExpandConstant('{app}') + '"';
    if Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'), Params, '',
        SW_HIDE, ewWaitUntilTerminated, ExitCode) then
    begin
      if ExitCode <> 0 then
        Log('Integration cleanup returned ' + IntToStr(ExitCode) + ' for ' + Apps[I]);
    end
    else
      Log('Could not launch integration cleanup for ' + Apps[I]);
  end;
end;

function InitializeUninstall(): Boolean;
var
  ExitCode: Integer;
begin
  Result := True;
  if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
      '-NoProfile -Command "if (Get-Process -Name CNEXT,ugraf -ErrorAction SilentlyContinue) { exit 1 }"',
      '', SW_HIDE, ewWaitUntilTerminated, ExitCode) or (ExitCode <> 0) then
  begin
    Result := False;
    if not UninstallSilent then
      MsgBox('Close CATIA and Siemens NX before uninstalling Orbi Studio so their integration settings can be restored.',
        mbError, MB_OK);
  end;
  if Result then
    Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
      '-NoProfile -Command "Get-Process -Name OrbiStudio,OrbiRpcBridge -ErrorAction SilentlyContinue | Stop-Process -Force"',
      '', SW_HIDE, ewWaitUntilTerminated, ExitCode);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    try
      CopyNavlibToKiCad;
    except
      ReportIntegration('Failed. ' + GetExceptionMessage);
    end;
  end;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpFinished) and (IntegrationResult <> '') then
    WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + #13#10 + #13#10 +
      IntegrationResult + #13#10 +
      'Details: ' + ExpandConstant('{app}\kicad-integration.log');
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  AppDataOrbi, TempDir: String;
  RemoveConfig: Boolean;
  ExitCode: Integer;
begin
  if CurUninstallStep <> usPostUninstall then
    Exit;

  RemoveNavlibFromKiCad;
  RemoveManagedIntegrations;

  if Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
      '-NoProfile -Command "Get-Process -Name OrbiStudio,OrbiRpcBridge -ErrorAction SilentlyContinue | Stop-Process -Force"',
      '', SW_HIDE, ewWaitUntilTerminated, ExitCode) then
    Log('Verified Orbi processes stopped after integration cleanup.');

  TempDir := GetEnv('TEMP');
  if TempDir <> '' then
  begin
    DeleteFile(AddBackslash(TempDir) + 'OrbiStudio.log');
    DeleteFile(AddBackslash(TempDir) + 'OrbiSwAtl.log');
    DeleteFile(AddBackslash(TempDir) + 'OrbiNavlib.log');
  end;

  RemoveConfig := False;
  if not UninstallSilent then
    RemoveConfig := MsgBox('Remove Orbi configuration and settings as well?' + #13#10 + #13#10 +
      'This includes motion settings, button bindings, application profiles, navigation settings, and the interface theme.' + #13#10 +
      'Choose No to keep these settings for a future installation.',
      mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
  if not RemoveConfig then
    Exit;

  AppDataOrbi := ExpandConstant('{userappdata}\Orbi');
  if DirExists(AppDataOrbi) then
    DelTree(AppDataOrbi, True, True, True);

  RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Orbi\Orbi Studio');
  RegDeleteKeyIfEmpty(HKCU, 'Software\Orbi');
end;
