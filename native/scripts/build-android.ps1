[CmdletBinding()]
param([string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$nativeRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (!$OutputDirectory) { $OutputDirectory = Join-Path (Split-Path $nativeRoot) '.artifacts/native/Android' }
$android = Join-Path $nativeRoot 'android'
& (Join-Path $android 'gradlew.bat') -p $android :app:assembleFlatDebug :app:assembleXrDebug --console plain
if ($LASTEXITCODE) { throw "APK build failed ($LASTEXITCODE)" }
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
foreach ($flavor in @('flat','xr')) {
    $apk = Join-Path $android "app/build/outputs/apk/$flavor/debug/app-$flavor-debug.apk"
    Copy-Item -LiteralPath $apk -Destination (Join-Path $OutputDirectory "NEMESIS-PACT-$flavor.apk")
}
Get-ChildItem -LiteralPath $OutputDirectory -Filter '*.apk'
