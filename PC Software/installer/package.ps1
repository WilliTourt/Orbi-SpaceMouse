param(
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build'),
    [string]$Iscc = (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe')
)

$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDir).Path
$cache = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') -Raw
if ($cache -notmatch '(?m)^CMAKE_PROJECT_VERSION:STATIC=(\d+\.\d+\.\d+)\r?$') {
    throw 'Cannot read the Orbi Studio version from CMakeCache.txt.'
}
$version = $Matches[1]
if ($cache -notmatch '(?m)^CMAKE_BUILD_TYPE:STRING=Release\r?$') {
    throw 'Build Orbi Studio in Release mode before packaging.'
}
if ($cache -notmatch '(?m)^WINDEPLOYQT_EXE:FILEPATH=(.+?\.exe)\r?$') {
    throw 'Cannot find windeployqt in CMakeCache.txt.'
}
$deploy = $Matches[1]
$cmake = Get-Command cmake -ErrorAction SilentlyContinue
if ($cache -match '(?m)^CMAKE_COMMAND:INTERNAL=(.+?\.exe)\r?$') {
    $cmake = $Matches[1]
} elseif ($cmake) {
    $cmake = $cmake.Source
} else {
    throw 'Cannot find CMake.'
}

$stage = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ('orbi-stage-' + [guid]::NewGuid()))
$output = Join-Path $build 'installer'
try {
    & $cmake --install $build --config Release --prefix $stage.FullName
    if ($LASTEXITCODE) { throw 'CMake install failed.' }
    & $deploy --release --no-translations --no-compiler-runtime (Join-Path $stage.FullName 'OrbiStudio.exe')
    if ($LASTEXITCODE) { throw 'Qt deployment failed.' }
    if (!(Test-Path (Join-Path $stage.FullName 'vcruntime140.dll'))) {
        throw 'The MSVC runtime was not staged. Check the Visual Studio redistributable components.'
    }
    & $Iscc "/DOrbiVersion=$version" "/DStagePath=$($stage.FullName)" "/DOutputPath=$output" (Join-Path $PSScriptRoot 'OrbiStudio.iss')
    if ($LASTEXITCODE) { throw 'Installer compilation failed.' }
} finally {
    $resolved = (Resolve-Path -LiteralPath $stage.FullName).Path
    $temp = (Resolve-Path -LiteralPath $env:TEMP).Path.TrimEnd('\')
    if ($resolved.StartsWith("$temp\orbi-stage-", [StringComparison]::OrdinalIgnoreCase)) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
