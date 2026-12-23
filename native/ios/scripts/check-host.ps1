# Windows integration test for the portable Swift/C++ boundary, without UIKit or Metal.
[CmdletBinding()]
param([string]$ToolsetInclude = "")

$ErrorActionPreference = "Stop"
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
$native = (Resolve-Path -LiteralPath (Join-Path $root "..")).Path
$build = Join-Path $root ".build/bridge"
New-Item -ItemType Directory -Force -Path $build | Out-Null

# Prefer the VS 2022 standard library when clang-cl comes from the Swift 6.2 Windows SDK.
if (-not $ToolsetInclude) {
    $vswhere = Join-Path ([Environment]::GetFolderPath("ProgramFilesX86")) "Microsoft Visual Studio/Installer/vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $visualStudio = & $vswhere -version "[17.0,18.0)" -latest -products "*" -property installationPath
        if ($visualStudio) {
            $tools = Get-ChildItem -Directory -LiteralPath (Join-Path $visualStudio "VC/Tools/MSVC") |
                Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
            if ($tools) { $ToolsetInclude = Join-Path $tools.FullName "include" }
        }
    }
}
$flags = @("/std:c++17", "/MD", "/EHsc", "/utf-8", "/W3", "/c", "/I$native/game", "/I$native/audio")
if ($ToolsetInclude) { $flags += "-imsvc$ToolsetInclude" }
$sources = Get-ChildItem -Path "$native/game/*.cpp", "$native/audio/*.cpp", "$root/NemesisPact/PactBridge.cpp"
$swiftSources = Get-ChildItem -Path "$root/NemesisPact/*.swift", "$root/Tests/*.swift"
$header = Join-Path $root "NemesisPact/PactBridge.h"

Push-Location -LiteralPath $build
try {
    python -B "$PSScriptRoot/check_project.py"
    if ($LASTEXITCODE -ne 0) { throw "Project validation failed." }
    python -B "$PSScriptRoot/check_app.py" settings
    if ($LASTEXITCODE -ne 0) { throw "App settings validation failed." }
    swiftc -frontend -parse -swift-version 5 $swiftSources.FullName
    if ($LASTEXITCODE -ne 0) { throw "Swift parse failed." }
    clang-cl @flags $sources.FullName
    if ($LASTEXITCODE -ne 0) { throw "C++ compile failed." }
    $objects = $sources | ForEach-Object { Join-Path $build ($_.BaseName + ".obj") }
    $link = @("-swift-version", "5", "-import-objc-header", $header,
              "$root/NemesisPact/GameSession.swift", "$root/Tests/BridgeSmoke.swift") +
            $objects + @("-Xlinker", "winmm.lib", "-o", "BridgeSmoke.exe")
    swiftc @link
    if ($LASTEXITCODE -ne 0) { throw "Swift and native game link failed." }
    & (Join-Path $build "BridgeSmoke.exe")
    if ($LASTEXITCODE -ne 0) { throw "Game integration test failed." }
} finally {
    Pop-Location
}
