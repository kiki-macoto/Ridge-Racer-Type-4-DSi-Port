param([Parameter(Mandatory)][string]$Image, [string]$Back = '000000')
Add-Type -AssemblyName System.Drawing
$src = [System.Drawing.Image]::FromFile((Resolve-Path $Image))
$bmp = New-Object System.Drawing.Bitmap 256, 192, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$bc = [System.Drawing.Color]::FromArgb(255, [Convert]::ToInt32($Back.Substring(0, 2), 16), [Convert]::ToInt32($Back.Substring(2, 2), 16), [Convert]::ToInt32($Back.Substring(4, 2), 16))
$g.Clear($bc)
$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
$s = [Math]::Min(256 / $src.Width, 192 / $src.Height)
$w = [int]($src.Width * $s); $h = [int]($src.Height * $s)
$g.DrawImage($src, [int]((256 - $w) / 2), [int]((192 - $h) / 2), $w, $h)
$g.Dispose(); $src.Dispose()
$out = New-Object byte[] (256 * 192 * 2)
for ($y = 0; $y -lt 192; $y++) {
    for ($x = 0; $x -lt 256; $x++) {
        $c = $bmp.GetPixel($x, $y)
        $v = 0x8000 -bor ([int]$c.R -shr 3) -bor (([int]$c.G -shr 3) -shl 5) -bor (([int]$c.B -shr 3) -shl 10)
        $i = ($y * 256 + $x) * 2
        $out[$i] = $v -band 0xFF; $out[$i + 1] = $v -shr 8
    }
}
$bmp.Dispose()
$dir = Join-Path $PSScriptRoot '..\ds\data'
New-Item -ItemType Directory -Force $dir | Out-Null
[IO.File]::WriteAllBytes((Join-Path $dir 'logo.bin'), $out)
"ds/data/logo.bin: ${w} x ${h} picture, centred"
