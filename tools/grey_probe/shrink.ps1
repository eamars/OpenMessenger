# Crops a photo to 2:1 at its centre, scales it to 128 x 64 (high-quality bicubic) and writes the grey (0-255) of each
# pixel, one row a line, space-separated, to $Out; also a 4x preview PNG
param([string]$Photo, [string]$Out, [string]$Preview)
Add-Type -AssemblyName System.Drawing
$src = [System.Drawing.Image]::FromFile($Photo)
$w = $src.Width; $h = $src.Height
if ($w / 2 -gt $h) { $cw = $h * 2; $ch = $h } else { $cw = $w; $ch = [int]($w / 2) }
$sx = [int](($w - $cw) / 2); $sy = [int](($h - $ch) / 2)
$small = New-Object System.Drawing.Bitmap 128, 64
$g = [System.Drawing.Graphics]::FromImage($small)
$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
$g.DrawImage($src, (New-Object System.Drawing.Rectangle 0, 0, 128, 64), $sx, $sy, $cw, $ch, [System.Drawing.GraphicsUnit]::Pixel)
$lines = for ($y = 0; $y -lt 64; $y++) {
    (0..127 | ForEach-Object { $c = $small.GetPixel($_, $y); [int](0.299 * $c.R + 0.587 * $c.G + 0.114 * $c.B) }) -join ' '
}
Set-Content -Path $Out -Value $lines
if ($Preview) {
    $big = New-Object System.Drawing.Bitmap 512, 256
    for ($y = 0; $y -lt 64; $y++) {
        $row = $lines[$y].Split(' ')
        for ($x = 0; $x -lt 128; $x++) {
            $v = [int]$row[$x]; $col = [System.Drawing.Color]::FromArgb($v, $v, $v)
            for ($dy = 0; $dy -lt 4; $dy++) { for ($dx = 0; $dx -lt 4; $dx++) { $big.SetPixel($x * 4 + $dx, $y * 4 + $dy, $col) } }
        }
    }
    $big.Save($Preview, [System.Drawing.Imaging.ImageFormat]::Png)
}
