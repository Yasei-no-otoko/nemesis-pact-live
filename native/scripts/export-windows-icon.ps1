# Encode the shared Notary artwork as a multi-resolution Windows icon.
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$art = Join-Path $PSScriptRoot '../ios/NemesisPact/Assets.xcassets/AppIcon.appiconset/AppIcon.png'
$iconPath = Join-Path $PSScriptRoot '../packaging/AppIcon.ico'
$source = [Drawing.Image]::FromFile($art)
$frames = [Collections.Generic.List[byte[]]]::new()
$sizes = 16,20,24,32,40,48,64,96,128,256
try {
    foreach ($size in $sizes) {
        $frame = [Drawing.Bitmap]::new($size, $size, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $graphics = [Drawing.Graphics]::FromImage($frame)
        $stream = [IO.MemoryStream]::new()
        try {
            $graphics.InterpolationMode = [Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.PixelOffsetMode = [Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $graphics.DrawImage($source, 0, 0, $size, $size)
            $frame.Save($stream, [Drawing.Imaging.ImageFormat]::Png)
            $frames.Add($stream.ToArray())
        } finally {
            $graphics.Dispose()
            $frame.Dispose()
            $stream.Dispose()
        }
    }
} finally {
    $source.Dispose()
}
$out = [IO.BinaryWriter]::new([IO.File]::Create($iconPath))
try {
    $out.Write([uint16]0)
    $out.Write([uint16]1)
    $out.Write([uint16]$frames.Count)
    $offset = 6 + 16 * $frames.Count
    for ($i = 0; $i -lt $frames.Count; $i++) {
        $dimension = [byte]($sizes[$i] % 256)
        $out.Write($dimension)
        $out.Write($dimension)
        $out.Write([uint16]0)
        $out.Write([uint16]1)
        $out.Write([uint16]32)
        $out.Write([uint32]$frames[$i].Length)
        $out.Write([uint32]$offset)
        $offset += $frames[$i].Length
    }
    foreach ($frame in $frames) { $out.Write([byte[]]$frame) }
} finally {
    $out.Dispose()
}
Get-Item -LiteralPath $iconPath
