param([string]$OutputDir = (Join-Path $PSScriptRoot '..\build\plugins\adobe'))

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$source = Join-Path $PSScriptRoot '..\src\plugins\adobe'
$output = (New-Item -ItemType Directory -Path $OutputDir -Force).FullName
$packages = @{ photoshop = 'Orbi-Photoshop.ccx'; premiere = 'Orbi-Premiere-Pro.ccx' }

foreach ($plugin in @('photoshop', 'premiere')) {
    $directory = (Resolve-Path -LiteralPath (Join-Path $source $plugin)).Path
    $destination = Join-Path $output $packages[$plugin]
    $temporary = Join-Path $output ([Guid]::NewGuid().ToString() + '.tmp')
    try {
        [IO.Compression.ZipFile]::CreateFromDirectory($directory, $temporary)
        Move-Item -LiteralPath $temporary -Destination $destination -Force
        Write-Output $destination
    } finally {
        if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary }
    }
}
