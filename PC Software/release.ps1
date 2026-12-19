#requires -Version 5.1
<#
    release.ps1 - bump version, build, package (one command)

    Usage:
        release.cmd 1.2.0             normal release
        release.cmd 1.2.0 -DryRun     check only, touch nothing
        release.cmd 1.2.0 -NoPackage  build only, no installer

    Steps:
        1. rewrite VERSION in CMakeLists.txt
        2. make sure SolidWorks / OrbiStudio are not locking files
        3. run build.cmd (Release)
        4. run installer\package.ps1
        5. verify the setup exe exists, print git commands

    Any failure stops the script and restores CMakeLists.txt.

    NOTE: keep this file pure ASCII. Windows PowerShell 5.1 reads a BOM-less
    .ps1 as the system code page (GBK here), and any non-ASCII text inside
    would be mangled into syntax errors.
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [string]$Version,

    [switch]$DryRun,
    [switch]$NoPackage
)

$ErrorActionPreference = 'Stop'
$root       = $PSScriptRoot
$cmakeLists = Join-Path $root 'CMakeLists.txt'
$buildDir   = Join-Path $root 'build'
$pattern    = 'project\(\s*OrbiStudio\s+VERSION\s+(\d+\.\d+\.\d+)'
$backup     = "$cmakeLists.release-backup"

function Step($n, $m) { Write-Host "[$n] $m" -ForegroundColor Cyan }
function Ok($m)       { Write-Host "    $m" -ForegroundColor Green }
function Warn($m)     { Write-Host "    $m" -ForegroundColor Yellow }
function Die($m)      { Write-Host ""; Write-Host "[x] $m" -ForegroundColor Red; exit 1 }

if (-not $Version) {
    Write-Host "usage: release.cmd 1.2.0 [-DryRun] [-NoPackage]" -ForegroundColor Yellow
    exit 1
}
if ($Version -notmatch '^\d+\.\d+\.\d+$') {
    Die "version must be X.Y.Z (e.g. 1.2.0), got '$Version'"
}
if (-not (Test-Path $cmakeLists)) {
    Die "CMakeLists.txt not found: $cmakeLists"
}

$text = [IO.File]::ReadAllText($cmakeLists)
if ($text -notmatch $pattern) {
    Die "no 'project(OrbiStudio VERSION x.y.z)' line in CMakeLists.txt"
}
$current = $Matches[1]

Step 1 "version: $current -> $Version"
if ($current -eq $Version) {
    Warn "version unchanged; this will overwrite the same-named setup exe"
}

Step 2 "checking for processes that lock build outputs"
$busy = @()
foreach ($n in 'SLDWORKS', 'OrbiStudio', 'OrbiRpcBridge') {
    if (Get-Process -Name $n -ErrorAction SilentlyContinue) { $busy += $n }
}
if ($busy.Count -gt 0) {
    Die ("still running, close them first: " + ($busy -join ', '))
}
Ok "nothing is locking the files"

Step 3 "writing new version into CMakeLists.txt"
$newText = $text -replace $pattern, "project(OrbiStudio VERSION $Version"
if ($newText -ne $text) {
    if ($DryRun) {
        Ok "(DryRun: file not written)"
    } else {
        Copy-Item -LiteralPath $cmakeLists -Destination $backup -Force
        [IO.File]::WriteAllText($cmakeLists, $newText, (New-Object System.Text.UTF8Encoding($false)))
        Ok "CMakeLists.txt updated"
    }
} else {
    Ok "already at target version, nothing to rewrite"
}

Step 4 "build (Release)"
if ($DryRun) {
    Ok "(DryRun: skipped)"
} else {
    & cmd /c "`"$root\build.cmd`""
    if ($LASTEXITCODE -ne 0) {
        if (Test-Path $backup) { Copy-Item -LiteralPath $backup -Destination $cmakeLists -Force }
        Die "build failed, CMakeLists.txt restored"
    }
    Ok "build finished"
}

Step 5 "package installer"
if ($DryRun) {
    Ok "(DryRun: skipped)"
} elseif ($NoPackage) {
    Warn "skipped by -NoPackage"
} else {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'installer\package.ps1')
    if ($LASTEXITCODE -ne 0) { Die "packaging failed (is Inno Setup 6 installed?)" }
    Ok "package finished"
}

Step 6 "verify output"
$setup = Join-Path $buildDir "installer\OrbiStudio-$Version-windows-x64-setup.exe"
if (Test-Path $setup) {
    $mb = [math]::Round((Get-Item $setup).Length / 1MB, 1)
    Ok "$setup   ($mb MB)"
} elseif ($DryRun -or $NoPackage) {
    Warn "(no installer produced this run)"
} else {
    Die "expected installer not found: $setup"
}

if (Test-Path $backup) { Remove-Item -LiteralPath $backup -Force }

Write-Host ""
Write-Host "===============================================================" -ForegroundColor DarkGray
Write-Host " Next: commit and tag" -ForegroundColor Cyan
Write-Host "===============================================================" -ForegroundColor DarkGray
Write-Host "   cd <repository root>"
Write-Host "   git add -A"
Write-Host "   git commit -m `"release $Version`""
Write-Host "   git tag v$Version"
Write-Host "   git push; git push --tags"
Write-Host ""
Write-Host " Then create a GitHub Release:" -ForegroundColor Cyan
Write-Host "   tag = v$Version, attach the setup exe above, do NOT tick pre-release."
Write-Host ""
