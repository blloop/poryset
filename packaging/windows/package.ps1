# Packages a built poryset.exe as a standalone, portable zip, the way porymap
# ships on Windows: unzip it and run poryset.exe. No installer.
#
#   powershell -File packaging\windows\package.ps1 <path\to\poryset.exe> <output.zip>
#
# Run it from a shell where windeployqt (from the same Qt that built the exe) is
# on PATH. In a Visual Studio developer prompt, the Visual C++ runtime DLLs are
# copied in too, so users don't need to install the redistributable.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$Out
)
$ErrorActionPreference = 'Stop'

if (-not (Test-Path $Exe -PathType Leaf)) {
    throw "$Exe is not a file"
}
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..')

$Stage = Join-Path ([System.IO.Path]::GetTempPath()) ("poryset-" + [guid]::NewGuid())
$App = Join-Path $Stage 'poryset'
New-Item -ItemType Directory -Force $App | Out-Null
try {
    Copy-Item $Exe $App
    Copy-Item (Join-Path $Root 'LICENSE.md'), (Join-Path $Root 'README.md'), (Join-Path $Root 'CHANGELOG.md') $App

    # Copy the Qt DLLs and plugins next to the exe.
    windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw (Join-Path $App 'poryset.exe')
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }

    # The Visual C++ runtime, next to the exe (MSVC builds only).
    if ($env:VCToolsRedistDir) {
        $crt = Join-Path $env:VCToolsRedistDir 'x64\Microsoft.VC143.CRT\*.dll'
        if (Test-Path $crt) { Copy-Item $crt $App }
    }

    $OutDir = Split-Path -Parent $Out
    if ($OutDir) { New-Item -ItemType Directory -Force $OutDir | Out-Null }
    if (Test-Path $Out) { Remove-Item $Out }
    # The zip holds a single poryset\ folder.
    Compress-Archive -Path $App -DestinationPath $Out
    Write-Host "Created $Out"
}
finally {
    Remove-Item -Recurse -Force $Stage
}
