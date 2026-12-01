[CmdletBinding()]
param([string]$BuildDirectory, [string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$nativeRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$projectRoot = Split-Path $nativeRoot
if (!$BuildDirectory) { $BuildDirectory = Join-Path $projectRoot '.work/native-win64' }
if (!$OutputDirectory) { $OutputDirectory = Join-Path $projectRoot '.artifacts/native/Windows' }

cmake -S $nativeRoot -B $BuildDirectory -G 'Visual Studio 17 2022' -A x64
if ($LASTEXITCODE) { throw "CMake configuration failed ($LASTEXITCODE)" }
cmake --build $BuildDirectory --config Release --target nemesis_pact --parallel 8
if ($LASTEXITCODE) { throw "Windows build failed ($LASTEXITCODE)" }
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
Copy-Item -LiteralPath (Join-Path $BuildDirectory 'Release/NEMESIS-PACT.exe') -Destination $OutputDirectory
Copy-Item -LiteralPath (Join-Path $nativeRoot 'windows/Play-OpenXR.cmd') -Destination $OutputDirectory
# Keep the runtime licenses next to the standalone executable.
$licenses = Join-Path $OutputDirectory 'licenses'
New-Item -ItemType Directory -Force -Path $licenses | Out-Null
foreach ($dep in @('pact_openxr','pact_volk','pact_vk_headers')) {
    $depsRoot = Join-Path $BuildDirectory "_deps/${dep}-src"
    Get-ChildItem -LiteralPath $depsRoot -File | Where-Object { $_.Name -match '^(LICENSE|COPYING)' } |
        ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $licenses "$dep-$($_.Name)") }
    $licenseDirectory = Join-Path $depsRoot 'LICENSES'
    if (Test-Path -LiteralPath $licenseDirectory) {
        $destination = Join-Path $licenses $dep
        New-Item -ItemType Directory -Force $destination | Out-Null
        Copy-Item -Path (Join-Path $licenseDirectory '*') -Destination $destination -Recurse -Force
    }
}
$jsonLicense = Join-Path $BuildDirectory '_deps/pact_openxr-src/src/external/jsoncpp/LICENSE'
Copy-Item -LiteralPath $jsonLicense -Destination (Join-Path $licenses 'jsoncpp-LICENSE')
Copy-Item -Path (Join-Path $nativeRoot 'game/fonts/*-OFL.txt') -Destination $licenses
Get-Item -LiteralPath (Join-Path $OutputDirectory 'NEMESIS-PACT.exe')
