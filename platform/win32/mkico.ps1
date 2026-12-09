<#
.SYNOPSIS
    Builds koreader.ico from the Linux hicolor PNG, so the win32 build never
    needs an SVG/ImageMagick converter at compile time.

.DESCRIPTION
    Emits a multi-size ICO (16/24/32/48/64/128 as 32bpp DIBs, 256 as embedded
    PNG). Commit the generated koreader.ico; re-run this only when the artwork
    changes.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File platform/win32/mkico.ps1
#>
param(
    [string]$Source = '',
    [string]$Out = ''
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

# platform/win32 -> platform -> repo root
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $Source) { $Source = Join-Path $root 'platform/linux/icons/256x256/koreader.png' }
if (-not $Out)    { $Out = Join-Path $PSScriptRoot 'koreader.ico' }

if (-not (Test-Path -LiteralPath $Source)) { throw "source icon not found: $Source" }

$sizes = 16, 24, 32, 48, 64, 128, 256
$src = [System.Drawing.Bitmap]::new($Source)

function New-SquareBitmap {
    param([System.Drawing.Bitmap]$Source, [int]$Size)

    $bmp = [System.Drawing.Bitmap]::new($Size, $Size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    try {
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $g.Clear([System.Drawing.Color]::Transparent)
        # Scale to fit, preserving the aspect ratio.
        $scale = [Math]::Min($Size / $Source.Width, $Size / $Source.Height)
        $w = [int][Math]::Round($Source.Width * $scale)
        $h = [int][Math]::Round($Source.Height * $scale)
        $g.DrawImage($Source, [System.Drawing.Rectangle]::new(($Size - $w) / 2, ($Size - $h) / 2, $w, $h))
    } finally {
        $g.Dispose()
    }
    return $bmp
}

function Get-DibBytes {
    param([System.Drawing.Bitmap]$Bmp)

    $w = $Bmp.Width
    $h = $Bmp.Height
    $rowBytes = [int][Math]::Ceiling($w / 8.0) * 4   # 1bpp AND mask, dword-aligned
    $pixels = New-Object byte[] ($w * $h * 4)
    $i = 0
    for ($y = 0; $y -lt $h; $y++) {
        # ICO stores rows bottom-up.
        $i = ($h - 1 - $y) * $w * 4
        for ($x = 0; $x -lt $w; $x++) {
            $c = $Bmp.GetPixel($x, $y)
            $pixels[$i]     = $c.B
            $pixels[$i + 1] = $c.G
            $pixels[$i + 2] = $c.R
            $pixels[$i + 3] = $c.A
            $i += 4
        }
    }

    $ms = New-Object System.IO.MemoryStream
    $bw = New-Object System.IO.BinaryWriter($ms)
    $bw.Write([UInt32]40)        # biSize
    $bw.Write([Int32]$w)
    $bw.Write([Int32]($h * 2))   # colour + mask
    $bw.Write([UInt16]1)         # biPlanes
    $bw.Write([UInt16]32)        # biBitCount
    $bw.Write([UInt32]0)         # BI_RGB
    $bw.Write([UInt32]($pixels.Length + $rowBytes * $h))
    $bw.Write([Int32]0); $bw.Write([Int32]0); $bw.Write([UInt32]0); $bw.Write([UInt32]0)
    $bw.Write($pixels)
    $bw.Write((New-Object byte[] ($rowBytes * $h)))   # fully opaque AND mask
    $bw.Flush()
    # NOTE: the leading comma stops PowerShell from unrolling byte[] into Object[].
    return , $ms.ToArray()
}

function Get-PngBytes {
    param([System.Drawing.Bitmap]$Bmp)
    $ms = New-Object System.IO.MemoryStream
    $Bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    return , $ms.ToArray()
}

$images = @()
foreach ($size in $sizes) {
    $bmp = New-SquareBitmap -Source $src -Size $size
    try {
        if ($size -ge 256) { $bytes = Get-PngBytes -Bmp $bmp } else { $bytes = Get-DibBytes -Bmp $bmp }
    } finally {
        $bmp.Dispose()
    }
    $images += [pscustomobject]@{ Size = $size; Bytes = $bytes }
}
$src.Dispose()

$headerSize = 6 + (16 * $images.Count)
$offset = $headerSize
$entries = foreach ($img in $images) {
    $dim = if ($img.Size -ge 256) { 0 } else { $img.Size }
    [pscustomobject]@{
        Width     = $dim
        Height    = $dim
        Bytes     = $img.Bytes
        Offset    = $offset
    }
    $offset += $img.Bytes.Length
}

$outMs = New-Object System.IO.MemoryStream
$outBw = New-Object System.IO.BinaryWriter($outMs)
$outBw.Write([UInt16]0)              # reserved
$outBw.Write([UInt16]1)              # type: icon
$outBw.Write([UInt16]$entries.Count)
foreach ($e in $entries) {
    $outBw.Write([Byte]$e.Width)
    $outBw.Write([Byte]$e.Height)
    $outBw.Write([Byte]0)            # palette colours
    $outBw.Write([Byte]0)            # reserved
    $outBw.Write([UInt16]1)          # planes
    $outBw.Write([UInt16]32)         # bit count
    $outBw.Write([UInt32]$e.Bytes.Length)
    $outBw.Write([UInt32]$e.Offset)
}
foreach ($e in $entries) { $outBw.Write([byte[]]$e.Bytes) }
$outBw.Flush()
[System.IO.File]::WriteAllBytes($Out, [byte[]]$outMs.ToArray())
$outBw.Dispose()

Write-Host "wrote $Out ($((Get-Item -LiteralPath $Out).Length) bytes, sizes: $($sizes -join ', '))"
