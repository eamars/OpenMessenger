# A picture (PNG, JPEG, WebP: whatever Windows' own codecs read) to its pixels, 4 bytes a pixel (B, G, R, A), rows
# from the top, for figure_grey.py; prints its size. No Pillow: the venv has none.
param([string]$Image, [string]$Out)
Add-Type -AssemblyName PresentationCore, WindowsBase
$stream = [IO.File]::OpenRead($Image)
try {
    $decoder = [Windows.Media.Imaging.BitmapDecoder]::Create($stream, 'PreservePixelFormat', 'OnLoad')
    $bgra = New-Object Windows.Media.Imaging.FormatConvertedBitmap($decoder.Frames[0], [Windows.Media.PixelFormats]::Bgra32, $null, 0)
    $w = $bgra.PixelWidth
    $h = $bgra.PixelHeight
    $pixels = New-Object byte[] ($w * $h * 4)
    $bgra.CopyPixels($pixels, $w * 4, 0)
    [IO.File]::WriteAllBytes($Out, $pixels)
    "$w x $h"
}
finally {
    $stream.Close()
}
