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

$stage = New-Item -ItemType Directory -Force -Path (Join-Path $build 'installer-stage')
$output = Join-Path $build 'installer'
try {
    & $cmake --install $build --config Release --prefix $stage.FullName
    if ($LASTEXITCODE) { throw 'CMake install failed.' }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'integrations.ps1') -Destination $stage.FullName -Force
    $blenderSource = Join-Path $PSScriptRoot '..\src\plugins\blender'
    $blenderZip = Join-Path $build 'Orbi-3D-Mouse.zip'
    Add-Type -AssemblyName System.IO.Compression
    $stream = [IO.File]::Open($blenderZip, [IO.FileMode]::Create)
    $archive = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($item in @(
            @('orbi_3d_mouse\__init__.py', 'orbi_3d_mouse/__init__.py'),
            @('README.md', 'orbi_3d_mouse/README.md')
        )) {
            $entryStream = $archive.CreateEntry($item[1]).Open()
            try {
                $bytes = [IO.File]::ReadAllBytes((Join-Path $blenderSource $item[0]))
                $entryStream.Write($bytes, 0, $bytes.Length)
            } finally { $entryStream.Dispose() }
        }
    } finally {
        $archive.Dispose()
        $stream.Dispose()
    }
    $blenderDestination = New-Item -ItemType Directory -Force -Path (Join-Path $stage.FullName 'plugins\blender')
    Copy-Item -LiteralPath $blenderZip -Destination $blenderDestination.FullName -Force
    Copy-Item -LiteralPath (Join-Path $blenderSource 'README.md') -Destination $blenderDestination.FullName -Force
    $lcedaSource = Join-Path $PSScriptRoot '..\src\plugins\lceda'
    $lcedaDestination = New-Item -ItemType Directory -Force -Path (Join-Path $stage.FullName 'plugins\lceda')
    Copy-Item -LiteralPath (Join-Path $lcedaSource 'extension.json'),(Join-Path $lcedaSource 'main.js'),(Join-Path $lcedaSource 'README.md') -Destination $lcedaDestination.FullName -Force
    $lcedaDist = New-Item -ItemType Directory -Force -Path (Join-Path $lcedaDestination.FullName 'dist')
    Copy-Item -LiteralPath (Join-Path $lcedaSource 'main.js') -Destination (Join-Path $lcedaDist.FullName 'index.js') -Force
    $lcedaZip = Join-Path $build 'Orbi-LCEDA-Pro.eext'
    $lcedaArchive = Join-Path $build 'Orbi-LCEDA-Pro.zip'
    if (Test-Path $lcedaZip) { Remove-Item -LiteralPath $lcedaZip -Force }
    if (Test-Path $lcedaArchive) { Remove-Item -LiteralPath $lcedaArchive -Force }
    Copy-Item -LiteralPath (Join-Path $lcedaSource 'Orbi-LCEDA-Pro.eext') -Destination $lcedaZip -Force
    Copy-Item -LiteralPath $lcedaZip -Destination $lcedaDestination.FullName -Force
    & (Join-Path $PSScriptRoot 'package-adobe.ps1') -OutputDir (Join-Path $stage.FullName 'plugins\adobe')
    $fusionSource = Join-Path $PSScriptRoot '..\src\plugins\fusion'
    $fusionDestination = New-Item -ItemType Directory -Force -Path (Join-Path $stage.FullName 'plugins\fusion')
    Copy-Item -LiteralPath (Join-Path $fusionSource 'OrbiNavigation.py'),(Join-Path $fusionSource 'OrbiNavigation.manifest') -Destination $fusionDestination.FullName -Force
    & $deploy --release --no-translations --no-compiler-runtime (Join-Path $stage.FullName 'OrbiStudio.exe')
    if ($LASTEXITCODE) { throw 'Qt deployment failed.' }
    if (!(Test-Path (Join-Path $stage.FullName 'vcruntime140.dll'))) {
        throw 'The MSVC runtime was not staged. Check the Visual Studio redistributable components.'
    }
    & $Iscc "/DOrbiVersion=$version" "/DStagePath=$($stage.FullName)" "/DOutputPath=$output" (Join-Path $PSScriptRoot 'OrbiStudio.iss')
    if ($LASTEXITCODE) { throw 'Installer compilation failed.' }
} finally {
    $resolved = (Resolve-Path -LiteralPath $stage.FullName).Path
    $expected = [IO.Path]::GetFullPath((Join-Path $build 'installer-stage'))
    if ($resolved -ine $expected) {
        throw "Unexpected staging directory: $resolved"
    }
}
