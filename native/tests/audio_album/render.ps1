#requires -Version 7.3
[CmdletBinding()]
param(
    [string]$OutputDirectory,
    [string]$FFmpeg,
    [string]$Compiler = 'g++.exe',
    [switch]$OvertureOnly,
    [switch]$EffectsOnly
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../../..')).Path
if (!$OutputDirectory) { $OutputDirectory = Join-Path $root '.artifacts/premium/Audio' }
$dest = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$work = (New-Item -ItemType Directory -Force -Path (Join-Path $root '.work/audio-album')).FullName
if ($dest -eq $work) { throw 'Choose a destination outside .work/audio-album.' }
$compilerPath = (Get-Command $Compiler -CommandType Application).Source
if ($EffectsOnly -and $OvertureOnly) { throw 'Select either EffectsOnly or OvertureOnly.' }
if (!$OvertureOnly -and !$EffectsOnly) {
    $hint = Join-Path $root '.work/ffmpeg-path.txt'
    if (!$FFmpeg -and (Test-Path -LiteralPath $hint)) {
        $local = (Get-Content -LiteralPath $hint -Raw).Trim()
        if (Test-Path -LiteralPath $local -PathType Leaf) { $FFmpeg = $local }
    }
    if (!$FFmpeg) { $FFmpeg = 'ffmpeg.exe' }
    $ff = (Get-Command $FFmpeg -CommandType Application).Source
    $cover = Join-Path $root 'native/ios/NemesisPact/Assets.xcassets/AppIcon.appiconset/AppIcon.png'
    $flags = @('-nostdin', '-nostats', '-hide_banner', '-threads', '1', '-filter_threads', '1')
    $raw = @('-f', 's16le', '-ar', '48000', '-ac', '2')
}

function Measure-Audio([string]$Path, [switch]$Decode) {
    # Measure the unquantized decoder output. Keep a gapless PCM copy for sample checks.
    $source = if ($Decode) { @('-i', $Path) } else { $raw + @('-i', $Path) }
    $sink = if ($Decode) { @('-c:a', 'pcm_s16le', '-f', 's16le', '-y', 'decoded.s16') } else { @('-f', 'null', '-') }
    $log = (& $ff @flags -loglevel info @source -map 0:a:0 -af ebur128=peak=true:framelog=verbose @sink 2>&1 | Out-String)
    if ($LASTEXITCODE -ne 0) { throw $log }
    if ($Decode -and ($log -notmatch 'Audio: mp3.*48000 Hz, stereo' -or $log -notmatch 'Video: png.*attached pic')) {
        throw "Missing stereo MP3 or attached artwork in $Path"
    }
    if ($log -notmatch '(?s)Integrated loudness:\s+I:\s+(-?[\d.]+) LUFS.*True peak:\s+Peak:\s+(-?[\d.]+) dBFS') {
        throw "Missing EBU measurement for $Path"
    }
    return @{ Loudness = [double]$Matches[1]; Peak = [double]$Matches[2] }
}

function Test-Frames([string]$Path, [int]$Frames) {
    $gap = & .\render.exe --check $Path $Frames
    if ($LASTEXITCODE -ne 0) { throw "PCM checks failed for $Path" }
    return [int]$gap
}

function Write-AlbumZip([string]$Path, [string[]]$Files) {
    # Package only files checked in this run, with stable timestamps and order.
    $zip = [IO.Compression.ZipArchive]::new([IO.File]::Create($Path), [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($name in $Files) {
            $entry = $zip.CreateEntry($name, [IO.Compression.CompressionLevel]::NoCompression)
            $entry.LastWriteTime = [DateTimeOffset]::new(1980, 1, 1, 0, 0, 0, [TimeSpan]::Zero)
            $stream = $entry.Open()
            try { $stream.Write([IO.File]::ReadAllBytes((Join-Path $work $name))) } finally { $stream.Dispose() }
        }
    } finally { $zip.Dispose() }

    $zip = [IO.Compression.ZipFile]::OpenRead($Path)
    try {
        if ($zip.Entries.Count -ne $Files.Length) { throw 'Wrong archive size' }
        foreach ($name in $Files) {
            $stream = $zip.GetEntry($name).Open()
            try { $hash = (Get-FileHash -InputStream $stream).Hash } finally { $stream.Dispose() }
            if ($hash -ne (Get-FileHash -LiteralPath $name).Hash) { throw "Archive mismatch for $name" }
        }
    } finally { $zip.Dispose() }
}

Push-Location -LiteralPath $work
try {
    & $compilerPath -std=c++17 -O2 -Wall -Wextra -Werror -pedantic -static -pthread `
        -I "$root/native/audio" -I "$root/native/game" "$PSScriptRoot/render.cpp" `
        "$root/native/audio/audio.cpp" "$root/native/audio/mixer.cpp" -lwinmm -o render.exe
    if ($LASTEXITCODE -ne 0) { throw 'Audio renderer build failed' }
    if (!$OvertureOnly) {
        & .\render.exe --effects
        if ($LASTEXITCODE) { throw 'Sound effects render failed' }
        $effects = New-Item -ItemType Directory -Force -Path (Join-Path $dest 'Effects')
        foreach ($i in 1..17) {
            Copy-Item -LiteralPath ('SE-{0:D2}.wav' -f $i) -Destination $effects.FullName -Force
        }
        if ($EffectsOnly) { return }
    }
    if ($OvertureOnly) { & .\render.exe --overture } else { & .\render.exe }
    if ($LASTEXITCODE -ne 0) { throw 'Audio render failed' }
    $wav = 'NEMESIS-PACT-Overture.wav'
    $target = Join-Path $dest $wav
    if (!(Test-Path -LiteralPath $target)) { [IO.File]::Copy((Join-Path $work $wav), $target) }
    if ((Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $wav).Hash) {
        throw "Kept the existing, different $wav. Use -OutputDirectory with an empty folder."
    }
    if ($OvertureOnly) { return }

    $tracks = Import-Csv -LiteralPath tracks.tsv -Delimiter "`t"
    if ($tracks.Count -ne 17 -or @($tracks | Where-Object Phases -eq 3).Count -ne 6) {
        throw 'Expected 17 tracks including 6 adaptive boss arrangements'
    }
    $playlist = @('#EXTM3U', '#EXTALB:NEMESIS PACT')
    $files = @()
    $checks = foreach ($track in $tracks) {
        $id = [int]$track.Number
        $frames = [int]$track.Frames
        $name = '{0:00} - {1}.mp3' -f $id, $track.Title
        $gap = Test-Frames "$id.s16" $frames
        $before = Measure-Audio "$id.s16"
        # A single gain per song retains the game mix and its dynamics.
        $goal = if ($track.Phases -eq 3) { -18 } elseif ($id -in 1, 3, 17) { -20 } else { -19 }
        $gain = [math]::Min($goal - $before.Loudness, -2.5 - $before.Peak)
        $filter = 'volume=' + $gain.ToString('F1', [cultureinfo]::InvariantCulture) + 'dB'
        $tags = @('album=NEMESIS PACT', "title=$($track.Title)", 'genre=Game Soundtrack',
                  "track=$id/17", "TBPM=$($track.Bpm)")
        $metadata = foreach ($tag in $tags) { '-metadata'; $tag }
        & $ff @flags -loglevel error @raw -i "$id.s16" -i $cover -map 0:a:0 -map 1:v:0 -map_metadata -1 `
            -af $filter -c:a libmp3lame -q:a 0 -threads:a 1 -write_xing 1 -id3v2_version 3 -c:v copy `
            -disposition:v attached_pic -metadata:s:v 'title=Album cover' -metadata:s:v 'comment=Cover (front)' `
            @metadata -y $name
        if ($LASTEXITCODE -ne 0) { throw "Encode failed for $name" }
        $actual = & $ff @flags -loglevel error -i $name -f ffmetadata -
        if ($LASTEXITCODE -ne 0) { throw "Reading tags failed for $name" }
        foreach ($tag in $tags) { if ($tag -cnotin $actual) { throw "Missing $tag in $name" } }
        $after = Measure-Audio $name -Decode
        $mp3Gap = Test-Frames decoded.s16 $frames
        if ($after.Peak -gt -1 -or [math]::Abs($after.Loudness - $before.Loudness - $gain) -gt .6) {
            throw "Unexpected level for $name ($($after.Loudness) LUFS, $($after.Peak) dBTP)"
        }
        $playlist += "#EXTINF:$([math]::Round($frames / 48000)),$($track.Title)", $name
        $files += $name
        Write-Host "$name  $($after.Loudness) LUFS  $($after.Peak) dBTP"
        [pscustomobject]@{
            File = $name; BPM = $track.Bpm; Phases = $track.Phases; Frames = $frames
            SourceLUFS = $before.Loudness; SourceDBTP = $before.Peak; SourceGapFrames = $gap
            GainDB = [math]::Round($gain, 1); MP3LUFS = $after.Loudness; MP3DBTP = $after.Peak
            MP3GapFrames = $mp3Gap; SHA256 = (Get-FileHash -LiteralPath $name).Hash
        }
    }
    $checks | Export-Csv -LiteralPath 'checks.csv' -Encoding utf8NoBOM
    $playlist | Set-Content -LiteralPath 'NEMESIS-PACT.m3u8' -Encoding utf8NoBOM
    $album = 'NEMESIS-PACT-Soundtrack.zip'
    $archive = Join-Path $work $album
    Write-AlbumZip $archive ($files + 'NEMESIS-PACT.m3u8')
    $target = Join-Path $dest $album
    [IO.File]::Copy($archive, $target, $true)
    if ((Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $archive).Hash) {
        throw 'Output archive did not match the checked copy'
    }
    Write-Host "Checked 17 tracks in $target"
} finally { Pop-Location }
