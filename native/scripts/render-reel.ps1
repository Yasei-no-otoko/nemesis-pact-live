#Requires -Version 7.2
# Windows only. FFmpeg must support rawvideo, libx264 and native AAC.
# Frame data flows through a single pipe. Do not redirect it to a file.
[CmdletBinding()]
param(
    [string]$BuildDirectory,
    [string]$OutputDirectory,
    [ValidateSet('ja', 'en', 'both')] [string]$Language = 'both',
    [string]$FFmpeg = 'ffmpeg',
    [switch]$SkipBuild,
    [switch]$PlanOnly
)
$ErrorActionPreference = 'Stop'
$nativeRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$projectRoot = Split-Path $nativeRoot
if (!$BuildDirectory) { $BuildDirectory = Join-Path $projectRoot '.work/native-regression' }
if (!$OutputDirectory) { $OutputDirectory = Join-Path $projectRoot '.artifacts/premium/Media' }
if (!$SkipBuild) {
    cmake -S $nativeRoot -B $BuildDirectory -G 'Visual Studio 17 2022' -A x64 -DPACT_BUILD_TESTS=ON
    if ($LASTEXITCODE) { throw "CMake configuration failed ($LASTEXITCODE)" }
    cmake --build $BuildDirectory --config Release --target pact_gameplay_reel --parallel 3
    if ($LASTEXITCODE) { throw "Reel build failed ($LASTEXITCODE)" }
}
$reel = (Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'tests/Release/pact_gameplay_reel.exe')).Path
$work = (New-Item -ItemType Directory -Force -Path (Join-Path $projectRoot '.work/gameplay-reel')).FullName
$plan = Join-Path $work 'cuts.tsv'
$pcm = Join-Path $work 'flight.s16le'
& $reel --list > $plan
if ($LASTEXITCODE) { throw "Could not scout the flight ($LASTEXITCODE)" }
$cuts = @(Import-Csv -LiteralPath $plan -Delimiter ([char]9))
$frames = [int](($cuts | Measure-Object -Property length -Sum).Sum)
if (!$frames) { throw 'No shots selected' }
& $reel --mix $pcm
if ($LASTEXITCODE -or (Get-Item -LiteralPath $pcm).Length -ne 3200L * $frames) {
    throw 'Expected 800 stereo PCM samples per 60 Hz frame'
}
Write-Host "$($cuts.Count) shots, $frames frames at 60 Hz. Edit list in $plan"
if ($PlanOnly) { return }

function New-ReelProcess([string]$Path, [string[]]$Arguments) {
    $process = [Diagnostics.Process]::new()
    $process.StartInfo.FileName = $Path
    $process.StartInfo.UseShellExecute = $false
    $process.StartInfo.CreateNoWindow = $true
    foreach ($arg in $Arguments) {
        $process.StartInfo.ArgumentList.Add($arg)
    }
    $process
}

function Write-ReelVideo([string]$Tag, [string]$TemporaryFile) {
    $audio = "afade=t=out:ss=$(($frames - 48) * 800):ns=38400"
    $video = 'scale=in_range=full:out_range=tv:out_color_matrix=bt709:flags=bicubic+accurate_rnd,' +
             "format=yuv420p,fade=t=out:s=$($frames - 36):n=35," +
             'setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709'
    $lang = if ($Tag -eq 'ja') { 'jpn' } else { 'eng' }
    $keys = ($cuts | ForEach-Object {
        ([double]$_.frame / 60).ToString('0.000000', [Globalization.CultureInfo]::InvariantCulture)
    }) -join ','
    $reader = New-ReelProcess $reel @('--frames', $Tag)
    $writer = New-ReelProcess $encoder @(
        '-loglevel', 'warning', '-nostdin', '-xerror', '-filter_threads', '3',
        '-f', 'rawvideo', '-pixel_format', 'bgra', '-video_size', '1920x1080',
        '-framerate', '60', '-i', 'pipe:0',
        '-f', 's16le', '-ar', '48000', '-ac', '2', '-i', $pcm,
        '-map', '0:v', '-map', '1:a', '-vf', $video, '-af', $audio,
        '-color_range', 'tv', '-color_primaries', 'bt709', '-color_trc', 'bt709',
        '-colorspace', 'bt709', '-c:v', 'libx264', '-profile:v', 'high', '-level:v', '4.2',
        '-preset', 'medium', '-crf', '16', '-maxrate', '40M', '-bufsize', '50M',
        '-x264-params', 'colorprim=bt709:transfer=bt709:colormatrix=bt709',
        '-threads:v', '6', '-g', '120', '-force_key_frames', $keys,
        '-c:a', 'aac', '-b:a', '256k', '-movflags', '+faststart',
        '-metadata:s:v:0', "language=$lang", '-metadata', 'title=NEMESIS PACT',
        '-f', 'mp4', '-n', $TemporaryFile
    )
    $reader.StartInfo.RedirectStandardOutput = $true
    $writer.StartInfo.RedirectStandardInput = $true
    try {
        if (!$writer.Start()) { throw 'Could not start FFmpeg' }
        try {
            if (!$reader.Start()) { throw 'Could not start the renderer' }
            try {
                $reader.StandardOutput.BaseStream.CopyTo($writer.StandardInput.BaseStream, 1MB)
            } finally {
                $reader.StandardOutput.Close()
                $reader.WaitForExit()
            }
        } finally {
            $writer.StandardInput.Close()
            $writer.WaitForExit()
        }
        if ($reader.ExitCode -or $writer.ExitCode) {
            throw "Renderer exit $($reader.ExitCode), encoder exit $($writer.ExitCode)"
        }
    } finally {
        $reader.Dispose()
        $writer.Dispose()
    }
    # Decode both streams, count actual frames and check that AAC padding stays bounded.
    $stats = & $encoder -v error -xerror -nostdin -threads:v 4 -i $TemporaryFile -map 0:v:0 -map 0:a:0 -progress pipe:1 -f null -
    if ($LASTEXITCODE) { throw 'Reel failed to decode' }
    $decoded = ($stats -match '^frame=' | Select-Object -Last 1) -replace '^frame=', ''
    $usec = ($stats -match '^out_time_us=' | Select-Object -Last 1) -replace '^out_time_us=', ''
    if ([int]$decoded -ne $frames -or [Math]::Abs([long]$usec - $frames * 1e6 / 60) -gt 40000) {
        throw "Decoded count or duration mismatch ($decoded frames, $usec microseconds)"
    }
}

$encoder = if (Test-Path -LiteralPath $FFmpeg -PathType Leaf) {
    (Resolve-Path -LiteralPath $FFmpeg).Path
} else {
    (Get-Command -Name $FFmpeg -CommandType Application -ErrorAction Stop | Select-Object -First 1).Path
}
$folder = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$languages = if ($Language -eq 'both') { 'ja', 'en' } else { $Language }
foreach ($tag in $languages) {
    $movie = Join-Path $folder "NEMESIS-PACT-Gameplay-$tag.mp4"
    $temp = Join-Path $work "$([guid]::NewGuid()).mp4"
    Write-ReelVideo $tag $temp
    Move-Item -LiteralPath $temp -Destination $movie -Force
    Get-Item -LiteralPath $movie
}
