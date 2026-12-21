# Regenerate the checked-in artwork from logo.png. No build-time dependency.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent $PSScriptRoot
$source = [Drawing.Bitmap]::new((Join-Path $root 'logo.png'))
$png = [Drawing.Imaging.ImageFormat]::Png
try {
    if ($source.Width -ne 1536 -or $source.Height -ne 1024) {
        throw 'The logo sheet changed. Check both crop rectangles before regenerating.'
    }
    $wordmark = $source.Clone([Drawing.Rectangle]::new(128, 150, 1280, 344), $source.PixelFormat)
    $wordmark.Save((Join-Path $root 'assets/wordmark.png'), $png)
    $wordmark.Dispose()

    # The lower mark spans x=608..928 and y=594..894. Keep its aspect ratio.
    $mark = $source.Clone([Drawing.Rectangle]::new(600, 576, 336, 336), [Drawing.Imaging.PixelFormat]::Format32bppArgb)
    for ($y = 0; $y -lt $mark.Height; $y++) {
        for ($x = 0; $x -lt $mark.Width; $x++) {
            # Preserve the white letter inside the badge. Only unmatte the outer rim.
            if ($x -ge 50 -and $x -lt 286 -and $y -ge 54 -and $y -lt 282) { continue }
            $p = $mark.GetPixel($x, $y)
            if ($p.R -gt 235) { $mark.SetPixel($x, $y, [Drawing.Color]::Transparent) }
            elseif ($p.R -gt 28) {
                $a = 255 - $p.R
                $g = [Math]::Min(255, [Math]::Max(0, [int](255 * ($p.G - $p.R) / $a)))
                $b = [Math]::Min(255, [Math]::Max(0, [int](255 * ($p.B - $p.R) / $a)))
                $mark.SetPixel($x, $y, [Drawing.Color]::FromArgb($a, 0, $g, $b))
            }
        }
    }

    # Windows ICO: one directory entry per PNG. A zero dimension means 256.
    $sizes = 16, 20, 24, 32, 40, 48, 64, 96, 128, 256
    $stream = [IO.MemoryStream]::new()
    $writer = [IO.BinaryWriter]::new($stream)
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]$sizes.Count)
    $offset = 6 + 16 * $sizes.Count
    foreach ($size in $sizes) {
        $bitmap = [Drawing.Bitmap]::new($size, $size)
        $graphics = [Drawing.Graphics]::FromImage($bitmap)
        $graphics.InterpolationMode = [Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $graphics.PixelOffsetMode = [Drawing.Drawing2D.PixelOffsetMode]::Half
        $graphics.DrawImage($mark, 0, 0, $size, $size)
        $graphics.Dispose()
        $image = [IO.MemoryStream]::new()
        $bitmap.Save($image, $png)
        $bitmap.Dispose()
        $writer.Write([byte]($size % 256))
        $writer.Write([byte]($size % 256))
        $writer.Write([uint16]0)
        $writer.Write([uint16]1)
        $writer.Write([uint16]32)
        $writer.Write([uint32]$image.Length)
        $writer.Write([uint32]$offset)
        $next = $stream.Position
        $stream.Position = $offset
        $image.WriteTo($stream)
        $offset = $stream.Position
        $stream.Position = $next
        $image.Dispose()
    }
    [IO.File]::WriteAllBytes((Join-Path $root 'src/platform/editcraft.ico'), $stream.ToArray())
    $writer.Dispose()
    $mark.Dispose()
} finally {
    $source.Dispose()
}
