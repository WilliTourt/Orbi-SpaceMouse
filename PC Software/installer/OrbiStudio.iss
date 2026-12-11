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
; ---- SolidWorks 插件（机器级）----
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

; 让 SOLIDWORKS 启动时自动加载这个插件（用户级，卸载时删掉这个值）
Root: HKCU; Subkey: "Software\SolidWorks\AddInsStartup\{#SolidWorksClsid}"; ValueType: dword; ValueData: "1"; Flags: uninsdeletevalue

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "kicadnavlib"; Description: "为 KiCad 启用原生 3D 导航（复制 TDxNavLib.dll 到 KiCad 目录）"; GroupDescription: "额外集成"; Flags: checkedonce

[Icons]
Name: "{group}\Orbi Studio"; Filename: "{app}\OrbiStudio.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Orbi Studio"; Filename: "{app}\OrbiStudio.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
; TDxInput 兼容层：只写 HKCU，不需要额外权限
Filename: "{sys}\regsvr32.exe"; Parameters: "/s ""{app}\OrbiTdxInput.dll"""; StatusMsg: "注册 TDxInput 兼容层..."; Flags: runhidden waituntilterminated
Filename: "{app}\OrbiStudio.exe"; Description: "Launch Orbi Studio"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{sys}\regsvr32.exe"; Parameters: "/u /s ""{app}\OrbiTdxInput.dll"""; Flags: runhidden waituntilterminated; RunOnceId: "UnregisterTdxInput"

[UninstallDelete]
Type: files; Name: "{app}\kicad-navlib.txt"
Type: files; Name: "{app}\created-3dx-version.txt"

[Code]
var
  KiCadBin: String;
  CreatedVersionKey: Boolean;

// 在某个基目录下找 <版本>\bin\kicad.exe
// 找 KiCad 的 bin 目录：卸载项 → 盘符 × 常见目录 × 版本号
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

  // 1) 卸载项里的 InstallLocation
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

  // 2) 常见安装位置（KiCad 允许装在 D:\KiCad\10.0 这种地方）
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

// KiCad 只有在 HKLM 里看到 3Dconnexion 的版本号才会去加载 navlib，
// 没装 3DxWare 的机器需要补这个键。只在我们创建时记录，卸载时删掉。
procedure EnsureKiCadDriverVersion;
begin
  if RegValueExists(HKLM, 'Software\3Dconnexion\3DxSoftware', 'Version') then
    Exit;
  if RegWriteStringValue(HKLM, 'Software\3Dconnexion\3DxSoftware', 'Version', '10.9.15') then
  begin
    CreatedVersionKey := True;
    SaveStringToFile(ExpandConstant('{app}\created-3dx-version.txt'), '1', False);
  end;
end;

procedure CopyNavlibToKiCad;
var
  Source, Target: String;
begin
  Source := ExpandConstant('{app}\TDxNavLib.dll');
  if not FileExists(Source) then
    Exit;

  KiCadBin := FindKiCadBin;
  if KiCadBin = '' then
  begin
    MsgBox('没有找到 KiCad 安装目录，navlib 兼容层没有安装。' + #13#10 +
           '可以先正常运行 Orbi Studio，等装了 KiCad 再重装一次本软件。', mbInformation, MB_OK);
    Exit;
  end;

  Target := AddBackslash(KiCadBin) + 'TDxNavLib.dll';
  if FileExists(Target) then
  begin
    // 已经有同名文件（可能是 3Dconnexion 官方的或之前装的），先备份
    if not FileExists(Target + '.orbibak') then
      CopyFile(Target, Target + '.orbibak', False);
  end;

  if not CopyFile(Source, Target, False) then
  begin
    MsgBox('复制 TDxNavLib.dll 到 KiCad 失败：' + #13#10 + Target + #13#10 +
           '请先关闭 KiCad 再重装。', mbError, MB_OK);
    Exit;
  end;

  SaveStringToFile(ExpandConstant('{app}\kicad-navlib.txt'), Target, False);
  EnsureKiCadDriverVersion;
end;

procedure RemoveNavlibFromKiCad;
var
  Marker, Target: String;
  Lines: TArrayOfString;
begin
  Marker := ExpandConstant('{app}\kicad-navlib.txt');
  if not LoadStringsFromFile(Marker, Lines) then
    Exit;
  if GetArrayLength(Lines) = 0 then
    Exit;

  Target := Lines[0];
  if FileExists(Target) then
    DeleteFile(Target);

  // 有备份就还原（3Dconnexion 官方的 navlib）
  if FileExists(Target + '.orbibak') then
  begin
    CopyFile(Target + '.orbibak', Target, False);
    DeleteFile(Target + '.orbibak');
  end;

  if FileExists(ExpandConstant('{app}\created-3dx-version.txt')) then
  begin
    RegDeleteValue(HKLM, 'Software\3Dconnexion\3DxSoftware', 'Version');
    DeleteFile(ExpandConstant('{app}\created-3dx-version.txt'));
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    if WizardIsTaskSelected('kicadnavlib') then
      CopyNavlibToKiCad;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  AppDataOrbi, TempDir: String;
  RemoveConfig: Boolean;
begin
  if CurUninstallStep <> usUninstall then
    Exit;

  // 1) KiCad 里的 navlib 兼容层：无条件移除，并还原原来的文件
  RemoveNavlibFromKiCad;

  // 2) 临时日志
  TempDir := GetEnv('TEMP');
  if TempDir <> '' then
  begin
    DeleteFile(AddBackslash(TempDir) + 'OrbiStudio.log');
    DeleteFile(AddBackslash(TempDir) + 'OrbiSwAtl.log');
    DeleteFile(AddBackslash(TempDir) + 'OrbiNavlib.log');
  end;

  // 3) 配置：让用户选保留还是删掉
  RemoveConfig := MsgBox('是否同时删除 Orbi 的配置和设置？' + #13#10 + #13#10 +
                         '包含：手感参数、按键绑定、按应用配置、navlib 调参、界面主题。' + #13#10 +
                         '选“否”会保留这些，下次安装直接沿用。',
                         mbConfirmation, MB_YESNO) = IDYES;
  if not RemoveConfig then
    Exit;

  AppDataOrbi := ExpandConstant('{userappdata}\Orbi');
  if DirExists(AppDataOrbi) then
    DelTree(AppDataOrbi, True, True, True);

  RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Orbi\Orbi Studio');
  RegDeleteKeyIfEmpty(HKCU, 'Software\Orbi');
end;
