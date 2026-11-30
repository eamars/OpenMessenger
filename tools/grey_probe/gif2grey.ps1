# Frames of a GIF, cropped to 2:1 at the centre, scaled to 128 x 64 and turned to grey (0-255, luminance): one frame
# a line, base64 of its 8192 bytes, rows top first, to $Out; a sheet of every frame taken (4 across, 2x) to $Sheet
param([string]$Gif, [int]$First, [int]$Last, [int]$Step, [string]$Out, [string]$Sheet)
Add-Type -AssemblyName System.Drawing
$src = [System.Drawing.Image]::FromFile($Gif)
$dim = New-Object System.Drawing.Imaging.FrameDimension $src.FrameDimensionsList[0]
$w = $src.Width; $h = $src.Height
if ($w / 2 -gt $h) { $cw = $h * 2; $ch = $h } else { $cw = $w; $ch = [int]($w / 2) }
$sx = [int](($w - $cw) / 2); $sy = [int](($h - $ch) / 2)
$frames = @($First..$Last | Where-Object { ($_ - $First) % $Step -eq 0 })
$cols = 4; $rowsN = [math]::Ceiling($frames.Count / $cols)
$sheetBmp = New-Object System.Drawing.Bitmap ($cols * 260), ($rowsN * 132)
$lines = New-Object System.Collections.Generic.List[string]
$n = 0
foreach ($f in $frames) {
    [void]$src.SelectActiveFrame($dim, $f)
    $small = New-Object System.Drawing.Bitmap 128, 64
    $g = [System.Drawing.Graphics]::FromImage($small)
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.DrawImage($src, (New-Object System.Drawing.Rectangle 0, 0, 128, 64), $sx, $sy, $cw, $ch, [System.Drawing.GraphicsUnit]::Pixel)
    $g.Dispose()
    $rect = New-Object System.Drawing.Rectangle 0, 0, 128, 64
    $data = $small.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $raw = New-Object byte[] (128 * 64 * 4)
    [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $raw, 0, $raw.Length)
    $small.UnlockBits($data)
    $grey = New-Object byte[] 8192
    for ($i = 0; $i -lt 8192; $i++) {
        $b = $raw[$i * 4]; $gg = $raw[$i * 4 + 1]; $r = $raw[$i * 4 + 2]
        $grey[$i] = [byte][math]::Min(255, [int](0.299 * $r + 0.587 * $gg + 0.114 * $b))
    }
    $lines.Add([Convert]::ToBase64String($grey))
    $ox = ($n % $cols) * 260; $oy = [math]::Floor($n / $cols) * 132
    for ($y = 0; $y -lt 64; $y++) { for ($x = 0; $x -lt 128; $x++) {
        $v = $grey[$y * 128 + $x]; $c = [System.Drawing.Color]::FromArgb($v, $v, $v)
        $sheetBmp.SetPixel($ox + 2 * $x, $oy + 2 * $y, $c); $sheetBmp.SetPixel($ox + 2 * $x + 1, $oy + 2 * $y, $c)
        $sheetBmp.SetPixel($ox + 2 * $x, $oy + 2 * $y + 1, $c); $sheetBmp.SetPixel($ox + 2 * $x + 1, $oy + 2 * $y + 1, $c)
    } }
    $small.Dispose(); $n++
}
Set-Content -Path $Out -Value $lines
$sheetBmp.Save($Sheet, [System.Drawing.Imaging.ImageFormat]::Png)
"$n frames"
