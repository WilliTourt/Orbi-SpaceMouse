<#
.SYNOPSIS
Runtime integration management for Windows PowerShell 5.1.
.DESCRIPTION
Writes exactly one JSON object with installed, detected, path and message. Exit 0
means the request completed, exit 1 means an error (possibly partial completion).
PayloadDir defaults to this script's directory in the installed application.
Target accepts an application executable or installation directory. Blender also
accepts APPDATA/Blender Foundation/Blender/<major.minor>. programPath identifies
the application executable or selected Blender user version directory. path
identifies the integration payload.
Blender installed means the addon files are present. Enabling requires Blender UI.
#>
[CmdletBinding()]
param(
    [string]$Application,
    [string]$Action,
    [string]$Target,
    [string]$ResultFile,
    [string]$PayloadDir = $PSScriptRoot
)

[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$nxLog = Join-Path $env:APPDATA 'Orbi\nx-integration.log'
try {
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $nxLog)
    Add-Content -LiteralPath $nxLog -Encoding UTF8 -Value ("$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff') SCRIPT_START app='$Application' action='$Action' target='$Target' payload='$PayloadDir' pid=$PID")
} catch { }
$result = [ordered]@{ installed = $false; detected = $false; path = ''; programPath = ''; message = '' }
$bases = @()

function Open-Base([string]$Hive, [string]$View = 'Registry64') {
    $b = [Microsoft.Win32.RegistryKey]::OpenBaseKey([Microsoft.Win32.RegistryHive]::$Hive, [Microsoft.Win32.RegistryView]::$View)
    $script:bases += $b
    return $b
}
function Read-Reg($Base, [string]$Key, [string]$Name = '') {
    $k = $Base.OpenSubKey($Key)
    if ($null -eq $k) { return $null }
    try { return $k.GetValue($Name) } finally { $k.Dispose() }
}
function Write-Reg($Base, [string]$Key, [string]$Name, $Value, [string]$Kind = 'String') {
    $k = $Base.CreateSubKey($Key)
    try { $k.SetValue($Name, $Value, [Microsoft.Win32.RegistryValueKind]::$Kind) } finally { $k.Dispose() }
}
function Hash([string]$Path) {
    if (!$Path) { return '' }
    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { return '' }
    $sha = [Security.Cryptography.SHA256]::Create()
    $stream = $null
    try {
        $stream = [IO.File]::OpenRead($Path)
        return ([BitConverter]::ToString($sha.ComputeHash($stream))).Replace('-', '')
    } catch { return '' }
    finally {
        if ($stream) { $stream.Dispose() }
        $sha.Dispose()
    }
}
function Is-Navlib([string]$Path) {
    if (!$Path) { return $false }
    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { return $false }
    $s = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($Path))
    return $s.Contains('OrbiNavlibWindow') -and $s.Contains('OrbiNavlib.log')
}
function Is-Addon([string]$Directory) {
    $p = Join-Path $Directory '__init__.py'
    if (!(Test-Path -LiteralPath $p -PathType Leaf)) { return $false }
    $s = [IO.File]::ReadAllText($p)
    return $s -match '(?s)\bbl_info\s*=\s*\{[^}]*["'']name["'']\s*:\s*["'']Orbi 3D Mouse["'']' -and
        $s -match '(?s)\bbl_info\s*=\s*\{[^}]*["'']author["'']\s*:\s*["'']Orbi["'']'
}
function Is-FusionNavlib([string]$Path) {
    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { return $false }
    $bytes = [IO.File]::ReadAllBytes($Path)
    $text = [Text.Encoding]::ASCII.GetString($bytes)
    return $text.StartsWith('MZ') -and $text.Contains('fusion-navlib.log') -and $text.Contains('NlCreate')
}
function Is-CatiaBridge([string]$Path) {
    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { return $false }
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 4096 -or $bytes[0] -ne 0x4d -or $bytes[1] -ne 0x5a) { return $false }
    $ascii = [Text.Encoding]::ASCII.GetString($bytes)
    $unicode = [Text.Encoding]::Unicode.GetString($bytes)
    return (($ascii + $unicode).Contains('Magellan3DController') -and
        ($ascii + $unicode).Contains('MAGELLAN_3D_CONTROLLER'))
}
function Find-CatiaEnvironment([string]$Executable) {
    $installRoot = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $Executable)))
    $shortcutRoots = @(
        (Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs'),
        (Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs'),
        ([Environment]::GetFolderPath('Desktop')),
        ([Environment]::GetFolderPath('CommonDesktopDirectory'))
    ) | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Container) }
    $shell = New-Object -ComObject WScript.Shell
    foreach ($root in $shortcutRoots) {
        foreach ($shortcut in Get-ChildItem -LiteralPath $root -Filter '*.lnk' -File -Recurse -ErrorAction SilentlyContinue) {
            try {
                $link = $shell.CreateShortcut($shortcut.FullName)
                $args = [string]$link.Arguments
                $linkTarget = [string]$link.TargetPath
            } catch { continue }
            if (!$linkTarget -or !([IO.Path]::GetFullPath($linkTarget).StartsWith(
                [IO.Path]::GetFullPath($installRoot).TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase))) { continue }
            $envDirMatch = [regex]::Match($args, '(?i)(?:^|\s)-direnv\s+(?:"([^"]+)"|(\S+))')
            $envNameMatch = [regex]::Match($args, '(?i)(?:^|\s)-env\s+(?:"([^"]+)"|(\S+))')
            if (!$envDirMatch.Success -or !$envNameMatch.Success) { continue }
            $envDir = if ($envDirMatch.Groups[1].Success) { $envDirMatch.Groups[1].Value } else { $envDirMatch.Groups[2].Value }
            $envName = if ($envNameMatch.Groups[1].Success) { $envNameMatch.Groups[1].Value } else { $envNameMatch.Groups[2].Value }
            $candidate = Join-Path $envDir "$envName.txt"
            if (Test-Path -LiteralPath $candidate -PathType Leaf) { return [IO.Path]::GetFullPath($candidate) }
        }
    }
    $envDirs = @(
        $env:CATEnvDir,
        (Join-Path $env:APPDATA 'DassaultSystemes\CATEnv'),
        (Join-Path $env:ProgramData 'DassaultSystemes\CATEnv'),
        (Join-Path $env:ProgramFiles 'Dassault Systemes\CATEnv'),
        (Join-Path (Split-Path -Parent $installRoot) 'CATEnv')
    ) | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Container) } | Select-Object -Unique
    foreach ($dir in $envDirs) {
        foreach ($candidate in Get-ChildItem -LiteralPath $dir -Filter '*.txt' -File -ErrorAction SilentlyContinue) {
            $text = [IO.File]::ReadAllText($candidate.FullName)
            $pathMatch = [regex]::Match($text, '(?im)^\s*CATInstallPath\s*=\s*"?([^"\r\n]+)')
            if ($pathMatch.Success -and [IO.Path]::GetFullPath($pathMatch.Groups[1].Value.Trim()) -ieq [IO.Path]::GetFullPath($installRoot)) {
                return $candidate.FullName
            }
        }
    }
    return ''
}
function Find-Exe([string]$Location, [string]$Name) {
    if (!$Location) { return '' }
    $Location = [Environment]::ExpandEnvironmentVariables($Location.Trim('"'))
    if (Test-Path -LiteralPath $Location -PathType Leaf) {
        if ([IO.Path]::GetFileName($Location) -ieq $Name) { return [IO.Path]::GetFullPath($Location) }
        return ''
    }
    $relativePaths = @($Name, "bin\$Name")
    if ($Name -ieq 'CNEXT.exe') { $relativePaths += @('win_b64\code\bin\CNEXT.exe', 'code\bin\CNEXT.exe', 'intel_a\code\bin\CNEXT.exe') }
    foreach ($relative in $relativePaths) {
        $p = Join-Path $Location $relative
        if (Test-Path -LiteralPath $p -PathType Leaf) { return [IO.Path]::GetFullPath($p) }
    }
    return ''
}
function Detect-Exe([string]$Name) {
    foreach ($hive in @('LocalMachine', 'CurrentUser')) {
        foreach ($view in @('Registry64', 'Registry32')) {
            $b = Open-Base $hive $view
            $u = $b.OpenSubKey('Software\Microsoft\Windows\CurrentVersion\Uninstall')
            if ($null -eq $u) { continue }
            try {
                foreach ($child in $u.GetSubKeyNames()) {
                    $k = $u.OpenSubKey($child)
                    if ($null -eq $k) { continue }
                    try {
                        if ([string]$k.GetValue('DisplayName') -notmatch [regex]::Escape($Application)) { continue }
                        $p = Find-Exe ([string]$k.GetValue('InstallLocation')) $Name
                        if (!$p) {
                            $icon = [string]$k.GetValue('DisplayIcon')
                            $icon = $icon -replace ',\s*-?\d+$', ''
                            $p = Find-Exe $icon $Name
                        }
                        if ($p) { return $p }
                    } finally { $k.Dispose() }
                }
            } finally { $u.Dispose() }
        }
    }
    if ($Application -eq 'Fusion') {
        $fusionRoot = Join-Path $env:LOCALAPPDATA 'Autodesk\webdeploy\production'
        $fusionExecutable = Get-ChildItem -LiteralPath $fusionRoot -Directory -ErrorAction SilentlyContinue |
            ForEach-Object { Join-Path $_.FullName 'Fusion360.exe' } |
            Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
            Sort-Object { (Get-Item -LiteralPath $_).LastWriteTimeUtc } -Descending |
            Select-Object -First 1
        if ($fusionExecutable) { return [IO.Path]::GetFullPath($fusionExecutable) }
    }
    $patterns = switch ($Application) {
        'KiCad' { @('KiCad\*\bin\kicad.exe', 'KiCad\bin\kicad.exe') }
        'SolidWorks' { @('SOLIDWORKS Corp\SOLIDWORKS*\SLDWORKS.exe', 'SOLIDWORKS*\SLDWORKS.exe') }
        'Blender' { @('Blender Foundation\Blender*\blender.exe', 'Blender*\blender.exe') }
        'LCEDA Pro' { @('LCEDA*\lceda-pro.exe', 'LCEDA*\lceda.exe', 'EasyEDA*\lceda-pro.exe') }
        'Photoshop' { @('Adobe\Adobe Photoshop*\Photoshop.exe') }
        'Premiere Pro' { @('Adobe\Adobe Premiere Pro*\Adobe Premiere Pro.exe') }
        'Fusion' { @('Autodesk\webdeploy\production\*\Fusion360.exe', 'Autodesk\webdeploy\production\*\Fusion\Fusion.exe', 'Autodesk\webdeploy\production\*\FusionLauncher.exe') }
        'CATIA' { @('Dassault Systemes\*\win_b64\code\bin\CNEXT.exe', 'CATIA\win_b64\code\bin\CNEXT.exe', 'CATIA*\win_b64\code\bin\CNEXT.exe') }
        'Siemens NX' { @('Siemens\NX*\UGII\ugraf.exe', 'Siemens\NX\UGII\ugraf.exe') }
    }
    foreach ($drive in Get-PSDrive -PSProvider FileSystem) {
        foreach ($prefix in @('', 'Program Files', 'Program Files (x86)')) {
            foreach ($pattern in $patterns) {
                $p = Join-Path (Join-Path $drive.Root $prefix) $pattern
                $found = Get-Item -Path $p -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | Select-Object -First 1
                if ($found) { return $found.FullName }
            }
        }
    }
    return ''
}

try {
    if ($Application -notin @('SolidWorks', 'KiCad', 'Blender', 'LCEDA Pro', 'Photoshop', 'Premiere Pro', 'Fusion', 'CATIA', 'Siemens NX')) { throw 'Unsupported application.' }
    if ($Action -notin @('Status', 'Install', 'Remove')) { throw 'Action must be Status, Install or Remove.' }
    if (!$PayloadDir) { $PayloadDir = $PSScriptRoot }
    $PayloadDir = [IO.Path]::GetFullPath($PayloadDir)
    $lm = Open-Base 'LocalMachine'
    $cu = Open-Base 'CurrentUser'
    $exeName = switch ($Application) { 'SolidWorks' { 'SLDWORKS.exe' } 'KiCad' { 'kicad.exe' } 'Blender' { 'blender.exe' } 'LCEDA Pro' { 'lceda-pro.exe' } 'Photoshop' { 'Photoshop.exe' } 'Premiere Pro' { 'Adobe Premiere Pro.exe' } 'Fusion' { 'Fusion360.exe' } 'CATIA' { 'CNEXT.exe' } 'Siemens NX' { 'ugraf.exe' } }
    $userVersion = ''
    if ($Application -eq 'Blender' -and $Target -and (Test-Path -LiteralPath $Target -PathType Container)) {
        $full = [IO.Path]::GetFullPath($Target).TrimEnd('\')
        $blenderRoot = [IO.Path]::GetFullPath((Join-Path $env:APPDATA 'Blender Foundation\Blender')).TrimEnd('\')
        if ((Split-Path $full -Parent) -ieq $blenderRoot -and (Split-Path $full -Leaf) -match '^\d+\.\d+$') { $userVersion = $full }
    }
    $exe = ''
    if (!$userVersion) {
        if ($Target) {
            $exe = Find-Exe $Target $exeName
            if (!$exe) { throw "Target must contain $exeName. Blender also accepts its APPDATA user version directory." }
        } else { $exe = Detect-Exe $exeName }
    }
    $result.detected = [bool]($exe -or $userVersion)
    $result.path = $exe
    $result.programPath = if ($exe) { $exe } elseif ($userVersion) { $userVersion } else { '' }

    switch ($Application) {
        'KiCad' {
            $marker = Join-Path $PayloadDir 'kicad-navlib.txt'
            $versionMarker = Join-Path $PayloadDir 'created-3dx-version.txt'
            $lines = @()
            if (Test-Path -LiteralPath $marker) { $lines = @(Get-Content -LiteralPath $marker) }
            $dll = ''
            if ($exe) { $dll = Join-Path (Split-Path $exe) 'TDxNavLib.dll' }
            if (!$Target -and $lines.Count -gt 0) { $dll = $lines[0].Trim() }
            if ($dll -and [IO.Path]::GetFileName($dll) -ine 'TDxNavLib.dll') { throw 'Invalid KiCad ownership marker.' }
            $result.path = $dll
            if ($Action -ne 'Status' -and $Target -and $lines.Count -gt 0 -and $lines[0] -ine $dll) {
                throw 'The KiCad marker belongs to a different installation. Remove that integration first.'
            }
            $source = Join-Path $PayloadDir 'TDxNavLib.dll'
            $hash = Hash $dll
            $owned = $hash -and ($hash -eq (Hash $source))
            if ($lines.Count -gt 1 -and $lines[0] -ieq $dll) {
                $owned = $owned -or ($hash -and $hash -eq $lines[1])
            } elseif (Is-Navlib $dll) { $owned = $true }
            $key = 'Software\3Dconnexion\3DxSoftware'
            if ($Action -eq 'Install') {
                if (!$exe) { throw 'KiCad was not detected. Select kicad.exe or its installation directory.' }
                if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw 'Payload TDxNavLib.dll is missing.' }
                if ($lines.Count -gt 0 -and $lines[0] -ine $dll -and (Test-Path -LiteralPath $lines[0])) { throw 'Remove the integration from the previously recorded KiCad directory first.' }
                if ($hash -and !$owned) {
                    if (Test-Path -LiteralPath "$dll.orbibak") {
                        if ($hash -ne (Hash "$dll.orbibak")) { throw 'Existing KiCad DLL differs from its backup. Resolve the backup before installing.' }
                    } else { Copy-Item -LiteralPath $dll -Destination "$dll.orbibak" }
                }
                [IO.File]::WriteAllText($marker, "$dll`r`n$(Hash $source)")
                Copy-Item -LiteralPath $source -Destination $dll -Force
                if ($null -eq (Read-Reg $lm $key 'Version')) {
                    [IO.File]::WriteAllText($versionMarker, '1')
                    Write-Reg $lm $key 'Version' '10.9.15'
                }
                $owned = $true
            }
            if ($Action -eq 'Remove') {
                if ($hash -and !$owned) { throw 'KiCad DLL ownership could not be verified. Replacement DLL and backup preserved.' }
                if ($dll -and (Test-Path -LiteralPath "$dll.orbibak") -and !(Is-Navlib "$dll.orbibak")) {
                    Copy-Item -LiteralPath "$dll.orbibak" -Destination $dll -Force
                    Remove-Item -LiteralPath "$dll.orbibak"
                } elseif ($owned) { Remove-Item -LiteralPath $dll }
                if ((Test-Path -LiteralPath $versionMarker) -and (Read-Reg $lm $key 'Version') -ceq '10.9.15') {
                    $k = $lm.OpenSubKey($key, $true)
                    try { $k.DeleteValue('Version', $false) } finally { $k.Dispose() }
                }
                foreach ($p in @($marker, $versionMarker)) { if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p } }
                $owned = $false
            }
            $result.installed = [bool]($owned -and (Read-Reg $lm $key 'Version'))
            $result.message = if ($Action -eq 'Remove') { 'Orbi KiCad integration removed. Any original DLL was restored.' } elseif ($result.installed) { 'Orbi NavLib is present and the required 3Dx Version value exists. Restart KiCad.' } elseif ($owned) { 'Orbi NavLib is present but the required HKLM 3Dx Version value is missing.' } else { 'Orbi NavLib is absent or its ownership is unverified.' }
        }
        'SolidWorks' {
            $guid = '{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}'
            $cls = "Software\Classes\CLSID\$guid"
            $addin = "Software\SolidWorks\Addins\$guid"
            $startup = "Software\SolidWorks\AddInsStartup\$guid"
            $dll = Join-Path $PayloadDir 'Orbi-SolidWorks.dll'
            $rows = @(
                @($cls, '', 'Orbi 3D Mouse', 'String'),
                @("$cls\InprocServer32", '', $dll, 'String'),
                @("$cls\InprocServer32", 'ThreadingModel', 'Apartment', 'String'),
                @("$cls\ProgID", '', 'Orbi.SwAddin.1', 'String'),
                @("$cls\VersionIndependentProgID", '', 'Orbi.SwAddin', 'String'),
                @("$cls\TypeLib", '', '{C71C31CD-898C-11D4-AEF6-00C04F603FAF}', 'String'),
                @('Software\Classes\Orbi.SwAddin.1\CLSID', '', $guid, 'String'),
                @('Software\Classes\Orbi.SwAddin\CLSID', '', $guid, 'String'),
                @($addin, '', 1, 'DWord'), @($addin, 'Title', 'Orbi 3D Mouse', 'String'),
                @($addin, 'Description', 'Orbi SpaceMouse integration', 'String'),
                @($addin, 'DesktopAddinType', 2, 'DWord'), @($addin, '3DExperienceAddinType', 2, 'DWord')
            )
            if ($Action -ne 'Status') {
                foreach ($row in $rows) {
                    $old = Read-Reg $lm $row[0] $row[1]
                    if ($row[0] -eq "$cls\InprocServer32" -and $old -and
                        [IO.Path]::GetFileName([string]$old) -ieq 'Orbi-SolidWorks.dll' -and
                        (Test-Path -LiteralPath ([string]$old) -PathType Leaf)) {
                        continue
                    }
                    if ($null -ne $old -and [string]$old -ine [string]$row[2]) { throw "Conflicting SolidWorks registration at $($row[0])." }
                }
                if ($Action -eq 'Install') {
                    if (!(Test-Path -LiteralPath $dll -PathType Leaf)) { throw 'Payload Orbi-SolidWorks.dll is missing.' }
                    foreach ($row in $rows) { Write-Reg $lm $row[0] $row[1] $row[2] $row[3] }
                    $k = $lm.CreateSubKey("$cls\Programmable"); $k.Dispose()
                    Write-Reg $cu $startup '' 1 'DWord'
                } else {
                    foreach ($row in $rows) {
                        $k = $lm.OpenSubKey($row[0], $true)
                        if ($k) { try { $k.DeleteValue($row[1], $false) } finally { $k.Dispose() } }
                    }
                    # Delete only empty keys, preserving unknown values and children.
                    $keys = @($rows | ForEach-Object { $_[0] }) + @("$cls\Programmable", 'Software\Classes\Orbi.SwAddin.1', 'Software\Classes\Orbi.SwAddin')
                    foreach ($key in ($keys | Sort-Object Length -Descending -Unique)) {
                        $k = $lm.OpenSubKey($key)
                        if ($k) {
                            $empty = $k.ValueCount -eq 0 -and $k.SubKeyCount -eq 0; $k.Dispose()
                            if ($empty) { $lm.DeleteSubKey($key, $false) }
                        }
                    }
                    if ((Read-Reg $cu $startup) -eq 1) {
                        $k = $cu.OpenSubKey($startup, $true)
                        try { $k.DeleteValue('', $false) } finally { $k.Dispose() }
                    }
                }
            }
            $registeredDll = [string](Read-Reg $lm "$cls\InprocServer32")
            $complete = $registeredDll -and
                [IO.Path]::GetFileName($registeredDll) -ieq 'Orbi-SolidWorks.dll' -and
                (Test-Path -LiteralPath $registeredDll -PathType Leaf)
            foreach ($row in $rows) {
                if ($row[0] -eq "$cls\InprocServer32") { continue }
                if ($row[0] -eq $addin -and $row[1] -eq 'Description') { continue }
                if ([string](Read-Reg $lm $row[0] $row[1]) -ine [string]$row[2]) { $complete = $false }
            }
            $result.installed = [bool]($complete -and (Read-Reg $cu $startup) -eq 1)
            $result.message = if ($result.installed) { 'Orbi add-in is registered in the 64-bit registry with startup enabled for this user. Restart SolidWorks.' } elseif ($Action -eq 'Remove') { 'Orbi SolidWorks registration removed.' } else { 'Orbi registry entries, registered DLL or current-user startup are missing or invalid.' }
        }
        'Blender' {
            $statePath = Join-Path $env:APPDATA 'Orbi\integration-blender.json'
            $state = $null
            if (Test-Path -LiteralPath $statePath -PathType Leaf) {
                try { $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json }
                catch { throw 'Blender integration state is invalid.' }
            }
            if (!$Target -and !$userVersion -and $state.userVersion -and
                (Test-Path -LiteralPath $state.userVersion -PathType Container)) {
                $userVersion = [IO.Path]::GetFullPath($state.userVersion)
                $result.detected = $true
                $result.programPath = $userVersion
            }
            if (!$userVersion -and $exe) {
                $info = [Diagnostics.FileVersionInfo]::GetVersionInfo($exe)
                $version = ''
                if ($info.FileVersion -match '(\d+)\.(\d+)') { $version = "$($Matches[1]).$([int]$Matches[2])" }
                if (!$version) {
                    $sibling = @(Get-ChildItem -LiteralPath (Split-Path $exe) -Directory | Where-Object Name -Match '^\d+\.\d+$')
                    if ($sibling.Count -eq 1) { $version = $sibling[0].Name }
                }
                if (!$version) { throw 'Cannot determine Blender version. Select its APPDATA user version directory.' }
                $userVersion = Join-Path $env:APPDATA "Blender Foundation\Blender\$version"
            }
            if (!$userVersion) {
                $result.message = 'Blender was not detected. Select blender.exe or its APPDATA user version directory.'
                if ($Action -ne 'Status') { throw $result.message }
                break
            }
            $addon = Join-Path $userVersion 'scripts\addons\orbi_3d_mouse'
            $backup = "$addon.orbibak"
            $result.path = $addon
            if ($Action -eq 'Install') {
                if ($state -and $state.userVersion -and ($state.userVersion -ine $userVersion)) {
                    throw 'A Blender integration for another user version exists. Remove it before selecting another version.'
                }
                $zipPath = Join-Path $PayloadDir 'plugins\blender\Orbi-3D-Mouse.zip'
                if (!(Test-Path -LiteralPath $zipPath)) { $zipPath = Join-Path $PayloadDir 'Orbi-3D-Mouse.zip' }
                Add-Type -AssemblyName System.IO.Compression.FileSystem
                $zip = [IO.Compression.ZipFile]::OpenRead($zipPath)
                $stage = "$addon.stage-$([guid]::NewGuid().ToString('N'))"
                $previous = ''
                try {
                    $allowed = @('orbi_3d_mouse/__init__.py', 'orbi_3d_mouse/README.md')
                    if ($zip.Entries.Count -ne 2) { throw 'Blender archive must contain exactly the two expected files.' }
                    foreach ($name in $allowed) {
                        $entries = @($zip.Entries | Where-Object { $_.FullName -ceq $name })
                        if ($entries.Count -ne 1 -or $entries[0].Length -gt 4MB) { throw 'Invalid Blender archive entry.' }
                    }
                    $null = New-Item -ItemType Directory -Path $stage
                    foreach ($entry in $zip.Entries) { [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, (Join-Path $stage ([IO.Path]::GetFileName($entry.FullName)))) }
                    if (!(Is-Addon $stage)) { throw 'Payload bl_info does not identify the Orbi addon.' }
                    if (Test-Path -LiteralPath $addon) {
                        $previous = $backup
                        if (Test-Path -LiteralPath $backup) {
                            if (!(Is-Addon $addon)) { throw 'A Blender backup already exists and the current addon is unrecognized.' }
                            $previous = "$stage.previous"
                        }
                        Move-Item -LiteralPath $addon -Destination $previous
                    }
                    try { Move-Item -LiteralPath $stage -Destination $addon } catch {
                        if ($previous -and (Test-Path -LiteralPath $previous) -and !(Test-Path -LiteralPath $addon)) { Move-Item -LiteralPath $previous -Destination $addon }
                        throw
                    }
                    if ($previous -and $previous -ne $backup) { Remove-Item -LiteralPath $previous -Recurse -Force }
                } finally {
                    $zip.Dispose()
                    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
                }
            }
            if ($Action -eq 'Remove') {
                if (Test-Path -LiteralPath $addon) {
                    if (!(Is-Addon $addon)) { throw 'Existing addon bl_info does not identify Orbi. Directory preserved.' }
                    Remove-Item -LiteralPath $addon -Recurse -Force
                }
                if (Test-Path -LiteralPath $backup) { Move-Item -LiteralPath $backup -Destination $addon }
                if (Test-Path -LiteralPath $statePath) { Remove-Item -LiteralPath $statePath -Force }
            }
            if ($Action -eq 'Install') {
                $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $statePath)
                [IO.File]::WriteAllText($statePath, (@{ userVersion = $userVersion } | ConvertTo-Json -Compress), [Text.Encoding]::UTF8)
            }
            $result.installed = [bool](Is-Addon $addon)
            $result.message = if ($Action -eq 'Remove') { 'Orbi addon removed and any prior addon restored. Restart Blender.' } elseif ($result.installed) { 'Orbi addon files are present. Restart Blender and enable Orbi 3D Mouse in Preferences > Add-ons. Enablement cannot be verified by this helper.' } else { 'Orbi addon files are absent from the selected Blender user version.' }
        }
        'LCEDA Pro' {
            $result.installed = $true
            $result.message = if ($result.detected) { 'LCEDA Pro extension is available in the Orbi installation. Import it from Extension Manager.' } else { 'LCEDA Pro was not detected. The extension can still be imported manually.' }
        }
        { $_ -in 'Photoshop', 'Premiere Pro' } {
            $stateName = if ($Application -eq 'Photoshop') { 'integration-photoshop.json' } else { 'integration-premiere.json' }
            $statePath = Join-Path $env:APPDATA "Orbi\$stateName"
            $state = $null
            if (Test-Path -LiteralPath $statePath -PathType Leaf) {
                try { $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json }
                catch { throw 'Adobe integration state is invalid.' }
            }
            $pluginId = if ($Application -eq 'Photoshop') { 'com.orbi.photoshop.navigation' } else { 'com.orbi.premiere.navigation' }
            $packageName = if ($Application -eq 'Photoshop') { 'Orbi-Photoshop.ccx' } else { 'Orbi-Premiere-Pro.ccx' }
            $minimum = if ($Application -eq 'Photoshop') { [version]'25.0.0' } else { [version]'25.6.0' }
            $version = if ($exe) {
                $info = [Diagnostics.FileVersionInfo]::GetVersionInfo($exe)
                [version]::new($info.ProductMajorPart, $info.ProductMinorPart, $info.ProductBuildPart)
            }
            $result.compatible = [bool]($version -and $version -ge $minimum)
            $pluginRoot = if ($Application -eq 'Photoshop') {
                if ($exe) { Join-Path (Split-Path $exe) "Plug-ins\$pluginId" }
            } else {
                Join-Path $env:APPDATA "Adobe\UXP\Plugins\External\$($pluginId)_1.0.0"
            }
            if (!$Target -and $state.pluginRoot) { $pluginRoot = [IO.Path]::GetFullPath($state.pluginRoot) }
            if (!$result.detected -and $state.programPath -and (Test-Path -LiteralPath $state.programPath -PathType Leaf)) {
                $result.detected = $true
                $result.programPath = $state.programPath
            }
            $files = @('manifest.json', 'index.html', 'index.js')
            if ($Action -eq 'Install' -and $state.pluginRoot -and $pluginRoot -and
                ([IO.Path]::GetFullPath($state.pluginRoot) -ine [IO.Path]::GetFullPath($pluginRoot))) {
                throw 'An Adobe integration for another installation exists. Remove it before selecting another version.'
            }
            $owned = $false
            if ($pluginRoot -and (Test-Path -LiteralPath $pluginRoot)) {
                $folder = Get-Item -LiteralPath $pluginRoot -Force
                if ($folder.PSIsContainer -and !($folder.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                    $manifestPath = Join-Path $pluginRoot 'manifest.json'
                    $unexpected = @(Get-ChildItem -LiteralPath $pluginRoot -Force | Where-Object {
                        $_.PSIsContainer -or ($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $_.Name -notin $files
                    })
                    if (!$unexpected.Count -and (Test-Path -LiteralPath $manifestPath -PathType Leaf)) {
                        $owned = (Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json).id -ceq $pluginId
                    }
                }
                if (!$owned -and $Action -ne 'Status') { throw 'Adobe plugin folder ownership could not be verified.' }
            }
            if ($Action -eq 'Install') {
                if (!$result.compatible) { throw "Adobe host requires version $minimum or later." }
                $package = Join-Path $PayloadDir "plugins\adobe\$packageName"
                if (!(Test-Path -LiteralPath $package -PathType Leaf)) { throw 'Adobe plugin payload is missing.' }
                Add-Type -AssemblyName System.IO.Compression.FileSystem
                $archive = [IO.Compression.ZipFile]::OpenRead($package)
                $contents = @{}
                try {
                    foreach ($file in $files) {
                        $entry = $archive.GetEntry($file)
                        if (!$entry -or $entry.Length -gt 4MB) { throw 'Invalid Adobe plugin package entry.' }
                        $reader = [IO.StreamReader]::new($entry.Open())
                        try { $contents[$file] = $reader.ReadToEnd() } finally { $reader.Dispose() }
                    }
                } finally { $archive.Dispose() }
                $manifest = $contents['manifest.json'] | ConvertFrom-Json
                if ($manifest.id -cne $pluginId -or [version]$manifest.host.minVersion -ne $minimum) {
                    throw 'Invalid Adobe plugin manifest.'
                }
                New-Item -ItemType Directory -Path $pluginRoot -Force | Out-Null
                foreach ($file in $files) {
                    [IO.File]::WriteAllText((Join-Path $pluginRoot $file), $contents[$file])
                }
                $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $statePath)
                [IO.File]::WriteAllText($statePath, (@{ pluginRoot = $pluginRoot; programPath = $exe } | ConvertTo-Json -Compress), [Text.Encoding]::UTF8)
                $owned = $true
            } elseif ($Action -eq 'Remove' -and $owned) {
                foreach ($file in $files) {
                    $path = Join-Path $pluginRoot $file
                    if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path }
                }
                [IO.Directory]::Delete($pluginRoot)
                if (Test-Path -LiteralPath $statePath) { Remove-Item -LiteralPath $statePath -Force }
                $owned = $false
            }
            $result.installed = $owned -and (Test-Path -LiteralPath (Join-Path $pluginRoot 'index.js') -PathType Leaf) -and
                (Test-Path -LiteralPath (Join-Path $pluginRoot 'index.html') -PathType Leaf)
            $result.message = if ($version -and !$result.compatible) { "Adobe host version $version requires an update to $minimum or later." }
                elseif ($result.installed) { 'Adobe plugin files deployed. Restart the application to load Orbi Navigation.' }
                elseif ($Action -eq 'Remove') { 'Orbi Adobe plugin removed.' }
                else { 'Orbi Adobe plugin files are not installed.' }
        }
        'Fusion' {
            $statePath = Join-Path $env:APPDATA 'Orbi\integration-fusion.json'
            $state = $null
            if (Test-Path -LiteralPath $statePath -PathType Leaf) {
                try { $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json }
                catch { throw 'Fusion integration state is invalid.' }
            }
            $dll = ''
            if (!$Target -and $state.dllPath -and
                ((Test-Path -LiteralPath $state.dllPath) -or (Test-Path -LiteralPath "$($state.dllPath).orbi-fusion-original"))) {
                $dll = [IO.Path]::GetFullPath($state.dllPath)
            }
            if (!$exe -and $state.programPath -and (Test-Path -LiteralPath $state.programPath -PathType Leaf)) {
                $result.detected = $true
                $result.programPath = $state.programPath
            }
            if (!$exe -and !$dll) {
                if ($Action -ne 'Status') { throw 'Fusion was not detected. Select Fusion360.exe.' }
                $result.message = 'Fusion was not detected. Select Fusion360.exe.'
                break
            }
            if (!$dll) { $dll = Join-Path (Split-Path -Parent $exe) 'TDxNavLib.dll' }
            $backup = "$dll.orbi-fusion-original"
            $source = Join-Path $PayloadDir 'plugins\fusion\TDxNavLib.dll'
            $result.path = $dll
            $owned = Is-FusionNavlib $dll
            if ($Action -ne 'Status' -and (Get-Process Fusion360,Fusion -ErrorAction SilentlyContinue)) {
                throw 'Close Fusion before changing its navigation DLL.'
            }
            foreach ($path in @($dll, $backup)) {
                if ($Action -ne 'Status' -and (Test-Path -LiteralPath $path)) {
                    $item = Get-Item -LiteralPath $path -Force
                    if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                        throw 'Unexpected Fusion navigation DLL or backup path.'
                    }
                }
            }
            if ($Action -eq 'Install') {
                if ($state -and $state.dllPath -and ($state.dllPath -ine $dll)) {
                    throw 'A Fusion integration for another installation exists. Remove it before selecting another version.'
                }
                if (!(Is-FusionNavlib $source)) { throw 'Fusion navigation DLL payload is missing or invalid.' }
                if (!$owned -and (Test-Path -LiteralPath $backup)) { throw 'Fusion DLL conflicts with its existing backup.' }
                $stage = "$dll.orbi-$([guid]::NewGuid().ToString('N')).tmp"
                try {
                    Copy-Item -LiteralPath $source -Destination $stage
                    if (Test-Path -LiteralPath $dll) {
                        if ($owned) { [IO.File]::Replace($stage, $dll, [NullString]::Value) }
                        else { [IO.File]::Replace($stage, $dll, $backup) }
                    } else {
                        [IO.File]::Move($stage, $dll)
                    }
                } finally {
                    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage }
                }
                $owned = $true
                $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $statePath)
                [IO.File]::WriteAllText($statePath, (@{ dllPath = $dll; programPath = $exe } | ConvertTo-Json -Compress), [Text.Encoding]::UTF8)
            } elseif ($Action -eq 'Remove') {
                if (!$owned -and (Test-Path -LiteralPath $dll)) { throw 'Fusion DLL ownership could not be verified.' }
                if (Test-Path -LiteralPath $backup) {
                    if ($owned) { [IO.File]::Replace($backup, $dll, [NullString]::Value) }
                    else { [IO.File]::Move($backup, $dll) }
                } elseif ($owned) {
                    Remove-Item -LiteralPath $dll
                }
                $owned = $false
                if (Test-Path -LiteralPath $statePath) { Remove-Item -LiteralPath $statePath -Force }
            }
            $result.installed = $owned
            $result.message = if ($owned) { 'Orbi Fusion navigation DLL is installed. Restart Fusion.' }
                elseif ($Action -eq 'Remove') { 'Orbi Fusion navigation DLL removed.' }
                else { 'Orbi Fusion navigation DLL is not installed.' }
        }
        'CATIA' {
            $statePath = Join-Path $env:APPDATA 'Orbi\integrations-catia.json'
            $bridge = Join-Path $PayloadDir 'plugins\catia\OrbiRpcBridge.exe'
            $state = $null
            if (Test-Path -LiteralPath $statePath -PathType Leaf) {
                try { $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json }
                catch { throw 'CATIA integration state is invalid. Keep the backup and inspect it before retrying.' }
            }
            if (!$exe -and $state -and $state.programPath -and (Test-Path -LiteralPath $state.programPath -PathType Leaf)) {
                $exe = [IO.Path]::GetFullPath($state.programPath)
                $result.detected = $true
                $result.programPath = $exe
            }
            $result.path = $bridge
            $installed = [bool]($state -and (Is-CatiaBridge $bridge))
            if ($installed -and $state.envPath -and (Test-Path -LiteralPath $state.envPath -PathType Leaf)) {
                try {
                    $installed = [IO.File]::ReadAllText($state.envPath, [Text.Encoding]::GetEncoding(28591)) -match '(?im)^\s*CATVRStartSpaceDaemon\s*=\s*1\s*$'
                } catch { $installed = $false }
            }
            if ($Action -ne 'Status' -and (Get-Process CNEXT -ErrorAction SilentlyContinue)) {
                throw 'Close CATIA before changing its integration.'
            }
            if ($Action -eq 'Install') {
                if (!$exe) { throw 'CATIA was not detected. Select CNEXT.exe or the CATIA installation directory.' }
                if (!(Is-CatiaBridge $bridge)) { throw 'CATIA RPC bridge payload is missing or invalid. Repair Orbi Studio.' }
                $service = Get-CimInstance Win32_Service -Filter "Name='Mgl3DCtlrRPCService'" -ErrorAction SilentlyContinue
                $conflictProcess = Get-Process 3DxService -ErrorAction SilentlyContinue
                if (($service -and $service.State -eq 'Running') -or $conflictProcess) {
                    if ($service -and $service.State -eq 'Running') {
                        Stop-Service -Name 'Mgl3DCtlrRPCService' -Force -ErrorAction Stop
                    }
                    if ($conflictProcess) {
                        $conflictProcess | Stop-Process -Force -ErrorAction SilentlyContinue
                    }
                    Start-Sleep -Milliseconds 900
                    $stillService = Get-CimInstance Win32_Service -Filter "Name='Mgl3DCtlrRPCService'" -ErrorAction SilentlyContinue
                    if (($stillService -and $stillService.State -eq 'Running') -or (Get-Process 3DxService -ErrorAction SilentlyContinue)) {
                        throw '3DxWare is using the CATIA controller channel and could not be stopped. Exit 3DxWare and retry.'
                    }
                }
                $envPath = Find-CatiaEnvironment $exe
                if (!$envPath) { throw 'CATIA environment file was not found. Check the CATIA Start Menu shortcut has -env and -direnv arguments.' }
                if ($state -and (($state.envPath -ine $envPath) -or ($state.programPath -ine $exe))) {
                    throw 'A CATIA integration for another installation already exists. Remove it before selecting a different CATIA version.'
                }
                $backup = "$envPath.orbi-catia-bak"
                if (!$state -and !(Test-Path -LiteralPath $backup -PathType Leaf) -and (Test-Path -LiteralPath "$envPath.orbi-orig" -PathType Leaf)) {
                    $backup = "$envPath.orbi-orig"
                }
                if (!$state -and (Test-Path -LiteralPath $backup -PathType Leaf)) {
                    $currentText = [IO.File]::ReadAllText($envPath, [Text.Encoding]::GetEncoding(28591))
                    if ($currentText -notmatch '(?im)^\s*CATVRStartSpaceDaemon\s*=\s*1\s*$') {
                        if ((Hash $envPath) -and ((Hash $envPath) -eq (Hash $backup))) {
                            Remove-Item -LiteralPath $backup -Force
                        } else {
                            throw 'A CATIA environment backup already exists. Resolve it before installing.'
                        }
                    }
                }
                if (!$state -and !(Test-Path -LiteralPath $backup -PathType Leaf)) { Copy-Item -LiteralPath $envPath -Destination $backup }
                $serviceStartMode = if ($state -and $state.serviceStartMode) { [string]$state.serviceStartMode } else { '' }
                $serviceDisabledByOrbi = [bool]($state -and $state.serviceDisabledByOrbi)
                $service = Get-CimInstance Win32_Service -Filter "Name='Mgl3DCtlrRPCService'" -ErrorAction SilentlyContinue
                if ($service) {
                    if (!$serviceStartMode) { $serviceStartMode = [string]$service.StartMode }
                    if ($service.StartMode -ne 'Disabled') {
                        Set-Service -Name 'Mgl3DCtlrRPCService' -StartupType Disabled -ErrorAction Stop
                        $serviceDisabledByOrbi = $true
                    }
                }
                $catiaEncoding = [Text.Encoding]::GetEncoding(28591)
                $contents = [IO.File]::ReadAllText($envPath, $catiaEncoding)
                $contents = [regex]::Replace($contents, '(?im)^\s*CATVRDoNotStartSpaceDaemon\s*=.*(?:\r?\n|$)', '')
                if ($contents -notmatch '(?im)^\s*CATVRStartSpaceDaemon\s*=\s*1\s*$') {
                    $contents = $contents.TrimEnd("`r", "`n") + "`r`nCATVRStartSpaceDaemon=1`r`n"
                    [IO.File]::WriteAllText($envPath, $contents, $catiaEncoding)
                }
                $stateObject = [ordered]@{ programPath = $exe; envPath = $envPath; backupPath = $backup; bridgePath = $bridge; serviceName = 'Mgl3DCtlrRPCService'; serviceStartMode = $serviceStartMode; serviceDisabledByOrbi = $serviceDisabledByOrbi }
                $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $statePath)
                [IO.File]::WriteAllText($statePath, ($stateObject | ConvertTo-Json -Compress), [Text.Encoding]::UTF8)
                $installed = $true
            } elseif ($Action -eq 'Remove') {
                if ($state) {
                    if ($state.backupPath -and (Test-Path -LiteralPath $state.backupPath -PathType Leaf)) {
                        Copy-Item -LiteralPath $state.backupPath -Destination $state.envPath -Force
                        Remove-Item -LiteralPath $state.backupPath -Force
                    } elseif ($state.envPath -and (Test-Path -LiteralPath $state.envPath -PathType Leaf)) {
                        $contents = [IO.File]::ReadAllText($state.envPath, [Text.Encoding]::GetEncoding(28591))
                        $contents = [regex]::Replace($contents, '(?im)^\s*CATVRStartSpaceDaemon\s*=\s*1\s*(?:\r?\n|$)', '')
                        [IO.File]::WriteAllText($state.envPath, $contents, [Text.Encoding]::GetEncoding(28591))
                    }
                    Get-CimInstance Win32_Process -Filter "Name='OrbiRpcBridge.exe'" -ErrorAction SilentlyContinue |
                        Where-Object { $_.ExecutablePath -and $_.ExecutablePath -ieq $state.bridgePath } |
                        ForEach-Object { Stop-Process -Id $_.ProcessId -ErrorAction SilentlyContinue }
                    if ($state.serviceDisabledByOrbi -and $state.serviceStartMode) {
                        $svcInfo = Get-CimInstance Win32_Service -Filter "Name='Mgl3DCtlrRPCService'" -ErrorAction SilentlyContinue
                        if ($svcInfo) {
                            $targetMode = if ([string]$state.serviceStartMode -eq 'Auto') { 'Automatic' } else { [string]$state.serviceStartMode }
                            if ($targetMode -in @('Automatic', 'Manual', 'Disabled')) {
                                Set-Service -Name 'Mgl3DCtlrRPCService' -StartupType $targetMode -ErrorAction SilentlyContinue
                            }
                        }
                    }
                    Remove-Item -LiteralPath $statePath -Force
                }
                $installed = $false
            }
            $result.installed = $installed
            $result.message = if ($Action -eq 'Remove') { 'Orbi CATIA bridge removed and the CATIA environment restored.' }
                elseif ($installed) { 'Orbi CATIA bridge installed. Restart CATIA with Orbi Studio running.' }
                else { 'Orbi CATIA bridge is not installed.' }
        }
        'Siemens NX' {
            $nxLog = Join-Path $env:APPDATA 'Orbi\nx-integration.log'
            function Write-NxIntegrationLog([string]$Line) {
                $stamp = [DateTime]::Now.ToString('yyyy-MM-dd HH:mm:ss.fff')
                Add-Content -LiteralPath $nxLog -Value "$stamp $Line" -Encoding UTF8
            }
            function Read-NxUserEnv([string]$Name) {
                $key = $cu.OpenSubKey('Environment')
                if ($null -eq $key) { return @{ exists = $false; value = ''; kind = 'String' } }
                try {
                    if ($key.GetValueNames() -notcontains $Name) { return @{ exists = $false; value = ''; kind = 'String' } }
                    $raw = $key.GetValue($Name, $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
                    return @{ exists = $true; value = [string]$raw; kind = $key.GetValueKind($Name).ToString() }
                } finally { $key.Dispose() }
            }
            function Write-NxUserEnv([string]$Name, [string]$Value) {
                $key = $cu.CreateSubKey('Environment')
                try { $key.SetValue($Name, $Value, [Microsoft.Win32.RegistryValueKind]::String) } finally { $key.Dispose() }
            }
            function Remove-NxUserEnv([string]$Name) {
                $key = $cu.OpenSubKey('Environment', $true)
                if ($null -eq $key) { return }
                try {
                    if ($key.GetValueNames() -contains $Name) { $key.DeleteValue($Name, $false) }
                } finally { $key.Dispose() }
            }
            function Restore-NxUserEnvEntry($Entry) {
                if ($null -eq $Entry) { return }
                $name = [string]$Entry.name
                if (!$name) { return }
                if ([bool]$Entry.exists) {
                    $kind = [Microsoft.Win32.RegistryValueKind]::String
                    try { if ($Entry.kind) { $kind = [Microsoft.Win32.RegistryValueKind]$Entry.kind } } catch { }
                    $key = $cu.CreateSubKey('Environment')
                    try { $key.SetValue($name, [string]$Entry.value, $kind) } finally { $key.Dispose() }
                } else {
                    Remove-NxUserEnv $name
                }
            }
            function Publish-NxEnvironmentChange {
                if (-not ('OrbiNxEnvBroadcast' -as [type])) {
                    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class OrbiNxEnvBroadcast {
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr SendMessageTimeout(IntPtr hWnd, uint Msg, UIntPtr wParam, string lParam, uint flags, uint timeout, out UIntPtr result);
    public static void Notify() {
        UIntPtr result;
        SendMessageTimeout(new IntPtr(0xffff), 0x001A, UIntPtr.Zero, "Environment", 0x0002, 5000, out result);
    }
}
'@
                }
                [OrbiNxEnvBroadcast]::Notify()
            }
            $statePath = Join-Path $env:APPDATA 'Orbi\integration-nx.json'
            $plugin = Join-Path $PayloadDir 'plugins\nx\ugii_dir\v2312\startup\OrbiNX.dll'
            $pluginRoot = Join-Path $PayloadDir 'plugins\nx\ugii_dir'
            $pluginDirValue = $pluginRoot.TrimEnd('\') + '\'
            $state = $null
            if (Test-Path -LiteralPath $statePath -PathType Leaf) {
                try { $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json }
                catch { throw 'NX integration state is invalid.' }
            }
            if (!$exe -and $state.programPath -and (Test-Path -LiteralPath $state.programPath -PathType Leaf)) {
                $exe = $state.programPath
                $result.detected = $true
                $result.programPath = $exe
            }
            $nxRoot = if ($exe) { Split-Path -Parent (Split-Path -Parent $exe) } else { [string]$state.nxRoot }
            $envFile = if ($state.envFile) { [IO.Path]::GetFullPath($state.envFile) }
                elseif ($nxRoot) { Join-Path $nxRoot 'UGII\ugii_env.dat' } else { '' }
            $result.path = $plugin
            $envDirNow = Read-NxUserEnv 'UGII_3DCONNEXION_DIR'
            $envDir32Now = Read-NxUserEnv 'UGII_3DCONNEXION_DIR32'
            $envLibNow = Read-NxUserEnv 'UGII_3DCONNEXION_LIBRARY'
            $envReady = [bool]($envDirNow.exists -and $envDir32Now.exists -and $envLibNow.exists -and
                ([string]$envDirNow.value -ieq $pluginDirValue) -and
                ([string]$envDir32Now.value -ieq $pluginDirValue) -and
                ([string]$envLibNow.value -ieq $plugin))
            $installed = [bool]($state -and $envFile -and $envReady -and (Test-Path -LiteralPath $plugin -PathType Leaf) -and
                (Test-Path -LiteralPath $envFile -PathType Leaf) -and
                ([IO.File]::ReadAllText($envFile) -match '(?im)^\s*UGII_3DCONNEXION_LIBRARY\s*=.*OrbiNX\.dll\s*;?\s*$'))
            Write-NxIntegrationLog("action=$Action exe='$exe' nxRoot='$nxRoot' envFile='$envFile' plugin='$plugin' stateExists=$([bool]$state) envReady=$envReady installed=$installed")
            if ($state) { Write-NxIntegrationLog("stateEnv='$($state.envFile)' stateProgram='$($state.programPath)' backup='$($state.backupPath)'") }
            Write-NxIntegrationLog("userEnv dir='$($envDirNow.value)' dir32='$($envDir32Now.value)' library='$($envLibNow.value)'")
            if ($Action -ne 'Status' -and (Get-Process ugraf -ErrorAction SilentlyContinue)) {
                throw 'Close NX before changing its integration.'
            }
            if ($Action -eq 'Install') {
                if (!$exe) { throw 'Siemens NX was not detected. Select ugraf.exe or its NX installation directory.' }
                if (!(Test-Path -LiteralPath $plugin -PathType Leaf)) { throw 'NX plugin payload is missing. Repair Orbi Studio.' }
                if (!$envFile -or !(Test-Path -LiteralPath $envFile -PathType Leaf)) { throw 'NX UGII\ugii_env.dat was not found.' }
                if ($state -and $state.envFile -ine $envFile) { throw 'An NX integration for another installation exists. Remove it first.' }
                $backup = "$envFile.orbi-nx-bak"
                if (!$state -and (Test-Path -LiteralPath $backup -PathType Leaf)) {
                    $currentText = [IO.File]::ReadAllText($envFile)
                    if ($currentText -match '(?m)^# BEGIN ORBI NX INTEGRATION\r?$') {
                        Write-NxIntegrationLog('orphan Orbi NX block without state: restoring backup before reinstall')
                        Copy-Item -LiteralPath $backup -Destination $envFile -Force
                        Remove-Item -LiteralPath $backup -Force
                    } elseif ((Hash $envFile) -and ((Hash $envFile) -eq (Hash $backup))) {
                        Write-NxIntegrationLog('removing identical orphan backup')
                        Remove-Item -LiteralPath $backup -Force
                    } else {
                        throw 'An NX environment backup already exists. Resolve it before installing.'
                    }
                }
                if (!$state) { Copy-Item -LiteralPath $envFile -Destination $backup }
                $blockLines = @(
                    ('UGII_3DCONNEXION_DIR=' + $pluginRoot + '\'),
                    ('UGII_3DCONNEXION_DIR32=' + $pluginRoot + '\'),
                    ('UGII_3DCONNEXION_LIBRARY=' + $plugin)
                )
                $block = $blockLines -join "`r`n"
                $contents = [IO.File]::ReadAllText($envFile)
                $contents = [regex]::Replace($contents, '(?ms)^# BEGIN ORBI NX INTEGRATION\r?\n.*?^# END ORBI NX INTEGRATION\r?\n?', '')
                $managedBlock = "# BEGIN ORBI NX INTEGRATION`r`n" + $block + "`r`n# END ORBI NX INTEGRATION`r`n"
                [IO.File]::WriteAllText($envFile, $contents.TrimEnd("`r", "`n") + "`r`n" + $managedBlock, [Text.Encoding]::Default)
                Write-NxIntegrationLog("wrote managed block to '$envFile': $block")

                if ($state -and ($state.PSObject.Properties.Name -contains 'envBackup')) {
                    $envBackup = @($state.envBackup)
                } else {
                    $envBackup = @()
                    foreach ($name in @('UGII_3DCONNEXION_DIR', 'UGII_3DCONNEXION_DIR32', 'UGII_3DCONNEXION_LIBRARY')) {
                        $old = Read-NxUserEnv $name
                        $envBackup += [pscustomobject]@{
                            name = $name
                            exists = [bool]$old.exists
                            value = [string]$old.value
                            kind = [string]$old.kind
                        }
                    }
                }
                Write-NxUserEnv 'UGII_3DCONNEXION_DIR' $pluginDirValue
                Write-NxUserEnv 'UGII_3DCONNEXION_DIR32' $pluginDirValue
                Write-NxUserEnv 'UGII_3DCONNEXION_LIBRARY' $plugin
                Publish-NxEnvironmentChange
                Write-NxIntegrationLog("set user env DIR='$pluginDirValue' DIR32='$pluginDirValue' LIBRARY='$plugin'")

                $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $statePath)
                [IO.File]::WriteAllText($statePath, (@{ programPath = $exe; nxRoot = $nxRoot; envFile = $envFile; backupPath = $backup; envBackup = @($envBackup) } | ConvertTo-Json -Depth 8 -Compress), [Text.Encoding]::UTF8)
                $installed = $true
            } elseif ($Action -eq 'Remove' -and $state) {
                if ($state.backupPath -and (Test-Path -LiteralPath $state.backupPath -PathType Leaf)) {
                    Copy-Item -LiteralPath $state.backupPath -Destination $state.envFile -Force
                    Remove-Item -LiteralPath $state.backupPath -Force
                } elseif (Test-Path -LiteralPath $state.envFile -PathType Leaf) {
                    $contents = [IO.File]::ReadAllText($state.envFile)
                    $contents = [regex]::Replace($contents, '(?ms)^# BEGIN ORBI NX INTEGRATION\r?\n.*?^# END ORBI NX INTEGRATION\r?\n?', '')
                    [IO.File]::WriteAllText($state.envFile, $contents, [Text.Encoding]::Default)
                }
                if ($state.PSObject.Properties.Name -contains 'envBackup') {
                    foreach ($entry in @($state.envBackup)) { Restore-NxUserEnvEntry $entry }
                    Publish-NxEnvironmentChange
                    Write-NxIntegrationLog('restored user NX environment from state backup')
                } else {
                    foreach ($entry in @(
                        @{ name = 'UGII_3DCONNEXION_DIR'; orbi = $true },
                        @{ name = 'UGII_3DCONNEXION_DIR32'; orbi = $true },
                        @{ name = 'UGII_3DCONNEXION_LIBRARY'; orbi = $false })) {
                        $old = Read-NxUserEnv $entry.name
                        if ($old.exists) {
                            $value = [string]$old.value
                            $isOrbi = if ($entry.orbi) { $value -match '(?i)\\plugins\\nx\\ugii_dir\\?$' } else { $value -match '(?i)OrbiNX\.dll$' }
                            if ($isOrbi) { Remove-NxUserEnv $entry.name }
                        }
                    }
                    Publish-NxEnvironmentChange
                }
                Remove-Item -LiteralPath $statePath -Force
                $installed = $false
            }
            $result.installed = $installed
            $result.message = if ($Action -eq 'Remove') { 'Orbi NX integration removed and the environment restored.' }
                elseif ($installed) { 'Orbi NX plugin installed. Restart NX with Orbi Studio running.' }
                else { 'Orbi NX plugin is not installed.' }
        }
    }
    $code = 0
} catch {
    $result.message = $_.Exception.Message
    if ($Application -eq 'Siemens NX') {
        try { Add-Content -LiteralPath $nxLog -Encoding UTF8 -Value ("$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff') SCRIPT_ERROR app='$Application' action='$Action' line=$($_.InvocationInfo.ScriptLineNumber) error='$($_.ToString())'") } catch { }
    }
    if ($Application -eq 'Siemens NX') {
        try { Add-Content -LiteralPath (Join-Path $env:APPDATA 'Orbi\nx-integration.log') -Value (([DateTime]::Now.ToString('yyyy-MM-dd HH:mm:ss.fff')) + ' ERROR ' + $_.ToString()) -Encoding UTF8 } catch { }
    }
    if ($_.InvocationInfo -and $_.InvocationInfo.PositionMessage) {
        $result.message += ' [' + $_.InvocationInfo.ScriptLineNumber + ']'
    }
    $code = 1
} finally {
    foreach ($b in $bases) { $b.Dispose() }
}
$result | ConvertTo-Json -Compress
if ($ResultFile) {
    try { [IO.File]::WriteAllText($ResultFile, ($result | ConvertTo-Json -Compress), [Text.Encoding]::UTF8) } catch { }
}
exit $code
