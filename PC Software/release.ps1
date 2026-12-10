#requires -Version 5.1
<#
    release.ps1 —— 一条命令完成「改版本号 + 构建 + 打包」

    用法：
        release.cmd 1.2.0             正常发版
        release.cmd 1.2.0 -DryRun     只检查，不动任何文件
        release.cmd 1.2.0 -NoPackage  只构建，不打包

    它会做：
        1. 把 CMakeLists.txt 里的 VERSION 改成你给的数字
        2. 检查 SolidWorks / OrbiStudio 有没有占着文件
        3. 跑 build.cmd（Release）
        4. 跑 installer\package.ps1 生成安装包
        5. 确认产物存在，并打印下一步的 git 命令

    任何一步失败都会停下，并把 CMakeLists.txt 还原。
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
    Write-Host "用法: release.cmd 1.2.0 [-DryRun] [-NoPackage]" -ForegroundColor Yellow
    exit 1
}
if ($Version -notmatch '^\d+\.\d+\.\d+$') {
    Die "版本号必须是 X.Y.Z（例如 1.2.0），收到的是 '$Version'"
}
if (-not (Test-Path $cmakeLists)) {
    Die "找不到 CMakeLists.txt：$cmakeLists"
}

$text = [IO.File]::ReadAllText($cmakeLists)
if ($text -notmatch $pattern) {
    Die "在 CMakeLists.txt 里没找到 project(OrbiStudio VERSION x.y.z)"
}
$current = $Matches[1]

Step 1 "版本号：$current -> $Version"
if ($current -eq $Version) {
    Warn "版本号没有变化，这次会覆盖同名的安装包"
}

Step 2 "检查有没有程序占着要重新编译的文件"
$busy = @()
foreach ($n in 'SLDWORKS', 'OrbiStudio', 'OrbiRpcBridge') {
    if (Get-Process -Name $n -ErrorAction SilentlyContinue) { $busy += $n }
}
if ($busy.Count -gt 0) {
    Die ("这些程序还在运行，先关掉再发版：" + ($busy -join '、'))
}
Ok "没有占用"

Step 3 "写入新版本号"
$newText = $text -replace $pattern, "project(OrbiStudio VERSION $Version"
if ($newText -ne $text) {
    if ($DryRun) {
        Ok "（DryRun，不写文件）"
    } else {
        Copy-Item -LiteralPath $cmakeLists -Destination $backup -Force
        [IO.File]::WriteAllText($cmakeLists, $newText, (New-Object System.Text.UTF8Encoding($false)))
        Ok "CMakeLists.txt 已更新"
    }
} else {
    Ok "版本号已经是目标值，无需改写"
}

Step 4 "构建（Release）"
if ($DryRun) {
    Ok "（DryRun，跳过）"
} else {
    & cmd /c "`"$root\build.cmd`""
    if ($LASTEXITCODE -ne 0) {
        if (Test-Path $backup) { Copy-Item -LiteralPath $backup -Destination $cmakeLists -Force }
        Die "构建失败，CMakeLists.txt 已还原"
    }
    Ok "构建完成"
}

Step 5 "打包安装程序"
if ($DryRun) {
    Ok "（DryRun，跳过）"
} elseif ($NoPackage) {
    Warn "按参数跳过"
} else {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'installer\package.ps1')
    if ($LASTEXITCODE -ne 0) { Die "打包失败（Inno Setup 装了吗？）" }
    Ok "打包完成"
}

Step 6 "确认产物"
$setup = Join-Path $buildDir "installer\OrbiStudio-$Version-windows-x64-setup.exe"
if (Test-Path $setup) {
    $mb = [math]::Round((Get-Item $setup).Length / 1MB, 1)
    Ok "$setup   ($mb MB)"
} elseif ($DryRun -or $NoPackage) {
    Warn "（本次没有生成安装包）"
} else {
    Die "没找到预期的安装包：$setup"
}

if (Test-Path $backup) { Remove-Item -LiteralPath $backup -Force }

Write-Host ""
Write-Host "===============================================================" -ForegroundColor DarkGray
Write-Host " 下一步：提交并打标签" -ForegroundColor Cyan
Write-Host "===============================================================" -ForegroundColor DarkGray
Write-Host "   cd C:\Users\WilliTourt\Desktop\Orbi-SpaceMouse"
Write-Host "   git add -A"
Write-Host "   git commit -m `"release $Version`""
Write-Host "   git tag v$Version"
Write-Host "   git push; git push --tags"
Write-Host ""
Write-Host " 然后在 GitHub 建 Release：" -ForegroundColor Cyan
Write-Host "   tag 选 v$Version，上传上面那个 exe，别勾 pre-release。"
Write-Host ""
