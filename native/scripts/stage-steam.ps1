#Requires -Version 5.1
# Prepare a local, Preview-only Windows depot. Never launches Steam tools.
[CmdletBinding()]
param(
    [string]$WindowsDirectory,
    [string]$OutputDirectory,
    [string]$AppId,
    [string]$DepotId
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$nativeRoot = Split-Path -Parent $PSScriptRoot
$projectRoot = Split-Path -Parent $nativeRoot
if (!$WindowsDirectory) { $WindowsDirectory = Join-Path $projectRoot '.artifacts/premium/Windows' }
if (!$OutputDirectory) { $OutputDirectory = Join-Path $projectRoot '.artifacts/premium/Steam' }

function Get-PactLocalPath([string]$Path) {
    $absolute = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
    if ($absolute -notmatch '^[a-zA-Z]:[\\/]' -or [IO.DriveInfo]::new($absolute).DriveType -eq 'Network') {
        throw "Use a local Windows directory: $Path"
    }
    $dir = [IO.DirectoryInfo]::new($absolute)
    if ($null -eq $dir.Parent) { throw 'Choose a directory below the drive root.' }
    for ($check = $dir; $null -ne $check; $check = $check.Parent) {
        if ($check.Exists -and ($check.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "A linked directory is not a staging path: $($check.FullName)"
        }
    }
    return $dir.FullName.TrimEnd('\', '/')
}

function Test-PactExecutable([string]$Path) {
    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo($Path)
    if ($info.OriginalFilename -cne 'NEMESIS-PACT.exe' -or $info.ProductName -cne 'NEMESIS PACT' -or
        $info.ProductVersion -notmatch '\A[0-9]+\.[0-9]+\.[0-9]+\z' -or $info.IsDebug) {
        throw 'Expected a Release executable with NEMESIS PACT version resources.'
    }
    $inputFile = [IO.BinaryReader]::new([IO.File]::OpenRead($Path))
    try {
        if ($inputFile.ReadUInt16() -ne 0x5a4d) { throw 'Missing MZ header.' }
        $inputFile.BaseStream.Position = 0x3c
        $offset = $inputFile.ReadUInt32()
        $inputFile.BaseStream.Position = $offset
        if ($inputFile.ReadUInt32() -ne 0x4550 -or $inputFile.ReadUInt16() -ne 0x8664) {
            throw 'Expected a Windows x64 executable.'
        }
        $inputFile.BaseStream.Position = $offset + 22
        if (($inputFile.ReadUInt16() -band 0x2002) -ne 2 -or $inputFile.ReadUInt16() -ne 0x20b) {
            throw 'Expected a PE32+ executable.'
        }
    } finally { $inputFile.Dispose() }
    return $info.ProductVersion
}

$hasIds = $PSBoundParameters.ContainsKey('AppId') -or $PSBoundParameters.ContainsKey('DepotId')
$scriptName = 'steam-preview.vdf.in'
if ($hasIds) {
    foreach ($id in @($AppId, $DepotId)) {
        if ($id -notmatch '\A[1-9][0-9]{0,9}\z' -or [uint64]$id -gt [uint32]::MaxValue) {
            throw 'Specify both -AppId and -DepotId as positive decimal IDs, or omit both to generate a template.'
        }
    }
    $scriptName = 'steam-preview.vdf'
} else {
    $AppId = '@APP_ID@'
    $DepotId = '@DEPOT_ID@'
}
$source = Get-PactLocalPath $WindowsDirectory
$output = Get-PactLocalPath $OutputDirectory
if ($source -eq $output -or $output.StartsWith("$source\", [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Choose a staging directory outside the Windows build.'
}
if ((Test-Path -LiteralPath $output) -and
    (!(Test-Path -LiteralPath $output -PathType Container) -or (Get-ChildItem -LiteralPath $output -Force))) {
    throw "Choose a fresh or empty staging directory. Existing files are left untouched: $output"
}

# Match the pinned dependencies in native/render/CMakeLists.txt. Never recurse
# over a build directory or accept arbitrary files placed in a license folder.
$licenses = @(
    'Barlow-OFL.txt', 'BIZUDPGothic-OFL.txt', 'InstrumentSerif-OFL.txt', 'jsoncpp-LICENSE',
    'pact_openxr-COPYING.adoc', 'pact_openxr-LICENSE', 'pact_vk_headers-LICENSE.md', 'pact_volk-LICENSE.md',
    'pact_vk_headers/Apache-2.0.txt', 'pact_vk_headers/MIT.txt',
    'pact_openxr/Apache-2.0.txt', 'pact_openxr/BSD-3-Clause.txt', 'pact_openxr/BSL-1.0.txt',
    'pact_openxr/CC-BY-4.0.txt', 'pact_openxr/CC0-1.0.txt', 'pact_openxr/ISC.txt',
    'pact_openxr/LicenseRef-jsoncpp-public-domain.txt',
    'pact_openxr/LicenseRef-Khronos-Free-Use-License-for-Software-and-Documentation.txt',
    'pact_openxr/LicenseRef-KhronosSpecCopyright-WithNormativeWording-v10.txt',
    'pact_openxr/MIT.txt', 'pact_openxr/OFL-1.1-RFN.txt', 'pact_openxr/Unlicense.txt',
    'pact_openxr/WTFPL.txt', 'pact_openxr/Zlib.txt'
)
$files = [ordered]@{
    'NEMESIS-PACT.exe' = Join-Path $source 'NEMESIS-PACT.exe'
    'QUICKSTART-ja.md' = Join-Path $nativeRoot 'store/ja/QUICKSTART.md'
    'QUICKSTART-en.md' = Join-Path $nativeRoot 'store/en/QUICKSTART.md'
}
foreach ($license in $licenses) { $files["licenses/$license"] = Join-Path $source "licenses/$license" }

# Check every input before creating output. Copy only the unnamed data stream.
$hashes = @{}
foreach ($item in $files.GetEnumerator()) {
    $null = Get-PactLocalPath (Split-Path -Parent $item.Value)
    $file = Get-Item -LiteralPath $item.Value -Force
    if ($file.PSIsContainer -or $file.Length -le 0 -or
        ($file.Attributes -band ([IO.FileAttributes]::ReparsePoint -bor [IO.FileAttributes]::Hidden))) {
        throw "Expected a non-empty regular file: $($item.Value)"
    }
    $hashes[$item.Key] = (Get-FileHash -LiteralPath $item.Value -Algorithm SHA256).Hash.ToLowerInvariant()
}
$version = Test-PactExecutable $files['NEMESIS-PACT.exe']
$content = Join-Path $output 'content'
$scripts = Join-Path $output 'scripts'
$manifest = [Collections.Generic.List[string]]::new()
$mappings = foreach ($item in $files.GetEnumerator()) {
    $local = $item.Key.Replace('/', '\')
    $depot = [IO.Path]::GetDirectoryName($local)
    if (!$depot) { $depot = '.' }
    $target = Join-Path $content $local
    $null = [IO.Directory]::CreateDirectory((Split-Path -Parent $target))
    $stream = [IO.File]::Open($target, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
    try {
        $data = [IO.File]::ReadAllBytes($item.Value)
        $stream.Write($data, 0, $data.Length)
    } finally { $stream.Dispose() }
    $digest = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($digest -cne $hashes[$item.Key]) { throw "Copy changed during staging: $local" }
    $manifest.Add("$digest  content/$($item.Key)")
    # A stray file added later cannot enter the mapping via a wildcard.
    @"
            "FileMapping"
            {
                "LocalPath" "$local"
                "DepotPath" "$depot"
                "Recursive" "0"
            }
"@
}
$vdf = @"
"AppBuild"
{
    "AppID" "$AppId"
    "Desc" "NEMESIS PACT $version Windows x64 preview"
    "Preview" "1"
    "ContentRoot" "..\content"
    "BuildOutput" "..\preview"
    "Depots"
    {
        "$DepotId"
        {
$($mappings -join [Environment]::NewLine)
        }
    }
}
"@
$null = [IO.Directory]::CreateDirectory($scripts)
$null = [IO.Directory]::CreateDirectory((Join-Path $output 'preview'))
$scriptPath = Join-Path $scripts $scriptName
$encoding = [Text.UTF8Encoding]::new($false)
[IO.File]::WriteAllText($scriptPath, $vdf + [Environment]::NewLine, $encoding)
$scriptHash = (Get-FileHash -LiteralPath $scriptPath -Algorithm SHA256).Hash.ToLowerInvariant()
$manifest.Add("$scriptHash  scripts/$scriptName")
[IO.File]::WriteAllLines((Join-Path $output 'manifest.sha256'), $manifest, $encoding)
[pscustomobject]@{
    ProductVersion = $version
    ContentRoot = $content
    Files = $files.Count
    PreviewOnly = $true
    Template = !$hasIds
    Script = $scriptPath
    Manifest = Join-Path $output 'manifest.sha256'
}
