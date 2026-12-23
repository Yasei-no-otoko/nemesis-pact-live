#Requires -Version 7.2
# Short edit of the 49 s gameplay reels. Only the joined stereo track is encoded.
[CmdletBinding()]
param(
    [string]$MediaDirectory,
    [ValidateSet('ja', 'en', 'both')] [string]$Language = 'both',
    [string]$FFmpeg = 'ffmpeg'
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
if (!$MediaDirectory) { $MediaDirectory = Join-Path $root '.artifacts/premium/Media' }
$folder = (Resolve-Path -LiteralPath $MediaDirectory).Path
$encoder = if (Test-Path -LiteralPath $FFmpeg -PathType Leaf) {
    (Resolve-Path -LiteralPath $FFmpeg).Path
} else {
    (Get-Command -Name $FFmpeg -CommandType Application -ErrorAction Stop | Select-Object -First 1).Path
}
$work = (New-Item -ItemType Directory -Force -Path (Join-Path $root '.work/gameplay-reel/preview')).FullName
$common = @('-nostdin', '-hide_banner', '-loglevel', 'error', '-xerror', '-filter_threads', '1', '-filter_complex_threads', '1')
$cpu = @('-hwaccel', 'none', '-threads:v', '2', '-threads:a', '1')

# Zero-based cuts in the standard reel. Both boundaries start closed GOPs.
$fps = 60
$perFrame = 800
$bodyFrames = 1818     # First frame of Leviathan, excluded
$titleStart = 2770     # First frame of the title menu
$originalFrames = 2959
$titleFrames = $originalFrames - $titleStart
$bodySamples = $bodyFrames * $perFrame

function ConvertTo-ReelTime([int]$Frame) {
    ($Frame / $fps).ToString('0.000000', [Globalization.CultureInfo]::InvariantCulture)
}

function Get-ReelFrameHashes([string]$Path, [int]$ExpectedFrames) {
    # Decode both streams in presentation order. Keep only checksums, never raw video.
    $rows = & $encoder @common @cpu -i $Path -map 0:v:0 -map 0:a:0 `
        -c:v rawvideo -pix_fmt yuv420p -threads:v 1 -fps_mode:v passthrough `
        -c:a pcm_s16le -threads:a 1 -f framemd5 pipe:1
    if ($LASTEXITCODE) { throw "Decode failed for $Path" }
    foreach ($header in '#tb 0: 1/60', '#dimensions 0: 1920x1080', '#tb 1: 1/48000', '#channel_layout_name 1: stereo') {
        if ($rows -notcontains $header) { throw "Unexpected format in $Path. Expected $header" }
    }
    $hashes = [Collections.Generic.List[string]]::new()
    $samples = 0
    foreach ($row in $rows) {
        if ($row.StartsWith('#')) { continue }
        $stream, $dts, $pts, $duration, $size, $digest = $row.Split(',')
        if ($stream -eq '0') {
            if ([int]$pts -ne $hashes.Count -or [int]$duration -ne 1) { throw "Broken video timing at $pts in $Path" }
            $hashes.Add($digest.Trim())
        } else {
            if ([int]$pts -ne $samples) { throw "Broken audio timing at $pts in $Path" }
            $samples += [int]$duration
        }
    }
    # The last decoded AAC packet can have up to 1,023 padding samples.
    $pad = $samples - $ExpectedFrames * $perFrame
    if ($hashes.Count -ne $ExpectedFrames -or $pad -lt 0 -or $pad -ge 1024) {
        throw "Unexpected reel length in $Path ($($hashes.Count) frames, $samples stereo samples)"
    }
    return $hashes
}

function Write-ReelPreview([string]$Tag) {
    $inputMovie = Join-Path $folder "NEMESIS-PACT-Gameplay-$Tag.mp4"
    $outputMovie = Join-Path $folder "NEMESIS-PACT-Preview-$Tag.mp4"
    $source = @(Get-ReelFrameHashes $inputMovie $originalFrames)
    $lang = if ($Tag -eq 'ja') { 'jpn' } else { 'eng' }
    $id = [guid]::NewGuid().ToString('N')
    $body = Join-Path $work "$id-body.mp4"
    $title = Join-Path $work "$id-title.mp4"
    $sequence = Join-Path $work "$id.ffconcat"
    $temp = Join-Path $work "$id-preview.mp4"
    try {
        & $encoder @common @cpu -i $inputMovie -map 0:v:0 -c:v copy -frames:v $bodyFrames -n $body
        if ($LASTEXITCODE) { throw 'Could not copy the opening sectors' }
        & $encoder @common @cpu -ss (ConvertTo-ReelTime $titleStart) -i $inputMovie `
            -map 0:v:0 -c:v copy -frames:v $titleFrames -n $title
        if ($LASTEXITCODE) { throw 'Could not copy the title' }

        @(
            'ffconcat version 1.0'
            "file $id-body.mp4"
            "duration $(ConvertTo-ReelTime $bodyFrames)"
            "file $id-title.mp4"
            "duration $(ConvertTo-ReelTime $titleFrames)"
        ) | Set-Content -LiteralPath $sequence -Encoding ascii

        # Smooth the splice after the parry without shifting either side of the edit.
        $mix = '[1:a:0]asplit=2[flight][menu];' +
               "[flight]atrim=end_sample=$bodySamples,asetpts=PTS-STARTPTS," +
               "afade=t=out:ss=$($bodySamples - 5760):ns=5760:curve=qsin[a];" +
               "[menu]atrim=start_sample=$($titleStart * $perFrame):end_sample=$($originalFrames * $perFrame)," +
               'asetpts=PTS-STARTPTS,afade=t=in:ss=0:ns=1920:curve=qsin[b];' +
               '[a][b]concat=n=2:v=0:a=1[mix]'
        & $encoder @common @cpu -f concat -safe 1 -i $sequence @cpu -i $inputMovie `
            -filter_complex $mix -map 0:v:0 -map '[mix]' -map_metadata -1 -map_chapters -1 `
            -c:v copy -c:a aac -threads:a 1 -b:a 320k -movflags +faststart `
            -metadata:s:v:0 "language=$lang" -metadata 'title=NEMESIS PACT' -n $temp
        if ($LASTEXITCODE) { throw 'Preview mux failed' }

        $preview = @(Get-ReelFrameHashes $temp ($bodyFrames + $titleFrames))
        for ($n = 0; $n -lt $preview.Count; $n++) {
            $ref = if ($n -lt $bodyFrames) { $n } else { $titleStart + $n - $bodyFrames }
            if ($preview[$n] -ne $source[$ref]) { throw "Unexpected image at frame $n (expected source frame $ref)" }
        }
        Write-Host "$Tag verified $($preview.Count) frames and continuous stereo audio."
        Move-Item -LiteralPath $temp -Destination $outputMovie -Force
        Get-Item -LiteralPath $outputMovie
    } finally {
        foreach ($file in $body, $title, $sequence, $temp) {
            if (Test-Path -LiteralPath $file -PathType Leaf) { Remove-Item -LiteralPath $file }
        }
    }
}

$languages = if ($Language -eq 'both') { 'ja', 'en' } else { $Language }
foreach ($tag in $languages) { Write-ReelPreview $tag }
