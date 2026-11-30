# A camera pan over a still photo as a clip: a 2:1 window of half the photo's height, moved from left to right (and a
# little down) over $Frames frames, each scaled to 128 x 64 grey; the output as gif2grey.ps1's (a frame a line, base64)
param([string]$Photo, [int]$Frames, [string]$Out, [string]$Sheet)
Add-Type -AssemblyName System.Drawing
$src = [System.Drawing.Image]::FromFile($Photo)
$ch = [int]($src.Height / 2); $cw = 2 * $ch
$lines = New-Object System.Collections.Generic.List[string]
$sheetBmp = New-Object System.Drawing.Bitmap (4 * 260), ([math]::Ceiling($Frames / 8 / 4) * 132)
for ($n = 0; $n -lt $Frames; $n++) {
    $t = $n / ($Frames - 1)
    $sx = [int](($src.Width - $cw) * $t)
    $sy = [int](($src.Height - $ch) * (0.3 + 0.4 * $t))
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
        $grey[$i] = [byte][math]::Min(255, [int](0.299 * $raw[$i * 4 + 2] + 0.587 * $raw[$i * 4 + 1] + 0.114 * $raw[$i * 4]))
    }
    $lines.Add([Convert]::ToBase64String($grey))
    if ($n % 8 -eq 0) {
        $k = $n / 8; $ox = ($k % 4) * 260; $oy = [math]::Floor($k / 4) * 132
        for ($y = 0; $y -lt 64; $y++) { for ($x = 0; $x -lt 128; $x++) {
            $v = $grey[$y * 128 + $x]; $c = [System.Drawing.Color]::FromArgb($v, $v, $v)
            $sheetBmp.SetPixel($ox + 2 * $x, $oy + 2 * $y, $c); $sheetBmp.SetPixel($ox + 2 * $x + 1, $oy + 2 * $y, $c)
            $sheetBmp.SetPixel($ox + 2 * $x, $oy + 2 * $y + 1, $c); $sheetBmp.SetPixel($ox + 2 * $x + 1, $oy + 2 * $y + 1, $c)
        } }
    }
    $small.Dispose()
}
Set-Content -Path $Out -Value $lines
$sheetBmp.Save($Sheet, [System.Drawing.Imaging.ImageFormat]::Png)
"$Frames frames of a ${cw} x ${ch} window over $($src.Width) x $($src.Height)"
