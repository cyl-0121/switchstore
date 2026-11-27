# =============================================================================
#  gen-font.ps1  --  Generate embedded bitmap font headers for SwitchShop.
#
#  Renders a 16x16 CJK bitmap font (GB2312 level-1 hanzi + symbol area) and an
#  8x16 ASCII bitmap font using the Windows built-in "SimSun" bitmap glyphs,
#  then writes two C headers consumed by the homebrew app:
#
#      source/font_cjk.h     16x16 glyph table indexed by Unicode codepoint
#      source/font_ascii.h   8x16 glyph table for U+0020..U+007E
#
#  The script is pure ASCII on purpose so it runs under both PowerShell 5.1
#  and PowerShell 7 regardless of console code page.
#
#  Usage:  powershell -ExecutionPolicy Bypass -File tools\gen-font.ps1
# =============================================================================

$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$OutDir    = Join-Path (Split-Path -Parent $ScriptDir) 'source'
if (-not (Test-Path $OutDir)) { New-Item -ItemType Directory -Path $OutDir | Out-Null }

$Gbk = [System.Text.Encoding]::GetEncoding(936)

# -----------------------------------------------------------------------------
# 1. Collect the CJK character set: GB2312 symbol rows (0xA1-0xA9) plus the
#    3755 level-1 hanzi (0xB0-0xD7).  Each candidate is a two byte GBK sequence;
#    we keep only sequences that round-trip, which filters out holes.
# -----------------------------------------------------------------------------
function Test-GbkChar([int]$hi, [int]$lo) {
    $bytes = [byte[]]@($hi, $lo)
    $s = $Gbk.GetString($bytes)
    if ($s.Length -ne 1) { return $null }
    $back = $Gbk.GetBytes($s)
    if ($back.Length -ne 2) { return $null }
    if ($back[0] -ne $hi -or $back[1] -ne $lo) { return $null }
    return [int][char]$s
}

$unicodeSet = New-Object 'System.Collections.Generic.HashSet[int]'
$rows = @(@(0xA1, 0xA9), @(0xB0, 0xD7))
foreach ($r in $rows) {
    for ($hi = $r[0]; $hi -le $r[1]; $hi++) {
        for ($lo = 0xA1; $lo -le 0xFE; $lo++) {
            $u = Test-GbkChar $hi $lo
            if ($u -ne $null) { [void]$unicodeSet.Add($u) }
        }
    }
}

$cjkList = New-Object 'System.Collections.Generic.List[int]'
foreach ($u in $unicodeSet) { $cjkList.Add($u) }
$cjkList.Sort()
Write-Host ("CJK glyphs to render: " + $cjkList.Count)

# -----------------------------------------------------------------------------
# 2. Batch-render a page of glyphs and pull out 16x16 bitmaps.
#    Cell is 24x24 with the glyph drawn at (3,0) inside the cell; we sample the
#    region (cx+3 .. cx+18, cy .. cy+15) which lands the hanzi box on a 16x16
#    grid (SimSun's 16px bitmap face leaves 3px left side bearing).
# -----------------------------------------------------------------------------
$fontCjk = New-Object System.Drawing.Font "SimSun", 16, ([System.Drawing.FontStyle]::Regular), ([System.Drawing.GraphicsUnit]::Pixel)
$cell = 24
$perRow = 48
$white = [System.Drawing.Color]::White

function Render-Page([int[]]$codes) {
    $n = $codes.Count
    $rowsNeeded = [int][Math]::Ceiling($n / $perRow)
    $w = $perRow * $cell
    $h = $rowsNeeded * $cell
    $bmp = New-Object System.Drawing.Bitmap $w, $h, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::Black)
    $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::SingleBitPerPixelGridFit
    for ($i = 0; $i -lt $n; $i++) {
        $cx = ($i % $perRow) * $cell
        $cy = [int][Math]::Floor($i / $perRow) * $cell
        $ch = [string][char]$codes[$i]
        [System.Windows.Forms.TextRenderer]::DrawText($g, $ch, $fontCjk, (New-Object System.Drawing.Point($cx, $cy)), $white)
    }
    $g.Dispose()

    # Lock the bitmap once and read raw BGRA bytes; drastically faster than GetPixel.
    $rect = New-Object System.Drawing.Rectangle 0, 0, $w, $h
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $stride = $data.Stride
    $buf = New-Object byte[] ($stride * $h)
    [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $buf, 0, $buf.Length)
    $bmp.UnlockBits($data)

    $out = New-Object 'System.Collections.Generic.List[byte[]]'
    for ($i = 0; $i -lt $n; $i++) {
        $cx = ($i % $perRow) * $cell
        $cy = [int][Math]::Floor($i / $perRow) * $cell
        $glyph = New-Object byte[] 32
        for ($y = 0; $y -lt 16; $y++) {
            $v1 = 0; $v0 = 0
            for ($x = 0; $x -lt 16; $x++) {
                $sx = $cx + $x + 3
                $sy = $cy + $y
                $off = $sy * $stride + $sx * 4
                $b = $buf[$off]; $gr = $buf[$off + 1]; $r = $buf[$off + 2]
                $lum = ($r * 299 + $gr * 587 + $b * 114) / 1000
                if ($lum -gt 96) {
                    if ($x -lt 8) { $v1 = $v1 -bor (0x80 -shr $x) }
                    else          { $v0 = $v0 -bor (0x80 -shr ($x - 8)) }
                }
            }
            $glyph[$y * 2] = [byte]$v1
            $glyph[$y * 2 + 1] = [byte]$v0
        }
        $out.Add($glyph)
    }
    $bmp.Dispose()
    return $out
}

# Store glyphs keyed by codepoint.
$glyphMap = New-Object 'System.Collections.Generic.Dictionary[int,byte[]]'
$all = $cjkList.ToArray()
$page = 480
$sw = [System.Diagnostics.Stopwatch]::StartNew()
for ($i = 0; $i -lt $all.Length; $i += $page) {
    $count = [Math]::Min($page, $all.Length - $i)
    $sub = New-Object int[] $count
    [Array]::Copy($all, $i, $sub, 0, $count)
    $gl = Render-Page $sub
    for ($k = 0; $k -lt $count; $k++) { $glyphMap[$sub[$k]] = $gl[$k] }
    Write-Host ("  page {0}/{1}  ({2:N1}s)" -f ([int]($i / $page) + 1), [int][Math]::Ceiling($all.Length / $page), $sw.Elapsed.TotalSeconds)
}
$sw.Stop()
Write-Host ("CJK rendered in {0:N1}s" -f $sw.Elapsed.TotalSeconds)

# -----------------------------------------------------------------------------
# 3. ASCII 8x16 from SimSun.  Draw at (0,0) in a 24x24 cell and sample with a
#    -3 x / +1 y correction so the glyph sits on a 8x16 grid.
# -----------------------------------------------------------------------------
$glyphsAscii = @{}
for ($code = 32; $code -le 126; $code++) {
    $bmp = New-Object System.Drawing.Bitmap 24, 24, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::Black)
    $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::SingleBitPerPixelGridFit
    [System.Windows.Forms.TextRenderer]::DrawText($g, [string][char]$code, $fontCjk, (New-Object System.Drawing.Point(0, 0)), $white)
    $g.Dispose()
    $rect = New-Object System.Drawing.Rectangle 0, 0, 24, 24
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $stride = $data.Stride
    $buf = New-Object byte[] ($stride * 24)
    [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $buf, 0, $buf.Length)
    $bmp.UnlockBits($data)
    $glyph = New-Object byte[] 16
    for ($y = 0; $y -lt 16; $y++) {
        $v = 0
        for ($x = 0; $x -lt 8; $x++) {
            $sx = $x + 3
            $sy = $y
            $off = $sy * $stride + $sx * 4
            $lum = ($buf[$off + 2] * 299 + $buf[$off + 1] * 587 + $buf[$off] * 114) / 1000
            if ($lum -gt 96) { $v = $v -bor (0x80 -shr $x) }
        }
        $glyph[$y] = [byte]$v
    }
    $glyphsAscii[$code] = $glyph
    $bmp.Dispose()
}

# -----------------------------------------------------------------------------
# 4. Emit headers.
# -----------------------------------------------------------------------------
function Hex-Nibbles([byte[]]$bytes) {
    $sb = New-Object System.Text.StringBuilder
    [void]$sb.Append('{')
    for ($i = 0; $i -lt $bytes.Length; $i++) {
        if ($i -gt 0) { [void]$sb.Append(',') }
        if (($i % 32) -eq 0) { [void]$sb.Append("`n    ") }
        [void]$sb.Append(('0x{0:X2}' -f $bytes[$i]))
    }
    [void]$sb.Append('}')
    return $sb.ToString()
}

$keys = New-Object 'System.Collections.Generic.List[int]'
foreach ($k in $glyphMap.Keys) { $keys.Add($k) }
$keys.Sort()

$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine('/* ==========================================================================')
[void]$sb.AppendLine(' *  font_cjk.h  --  generated by tools/gen-font.ps1, do not edit by hand.')
[void]$sb.AppendLine(' *')
[void]$sb.AppendLine(' *  16x16 monochrome CJK bitmap font.  Glyphs are sorted by Unicode code')
[void]$sb.AppendLine(' *  point so the renderer can binary search the FontCjkUnicode[] table.')
[void]$sb.AppendLine(' *  Each glyph is 32 bytes, 2 bytes per row, MSB = leftmost pixel.')
[void]$sb.AppendLine(' * ========================================================================== */')
[void]$sb.AppendLine('#pragma once')
[void]$sb.AppendLine('#include <stdint.h>')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('#define FONT_CJK_COUNT ' + $keys.Count)
[void]$sb.AppendLine('#define FONT_CJK_W 16')
[void]$sb.AppendLine('#define FONT_CJK_H 16')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('/* Codepoints, ascending. */')
[void]$sb.AppendLine('static const uint16_t FontCjkUnicode[FONT_CJK_COUNT] = {')
$line = '    '
for ($i = 0; $i -lt $keys.Count; $i++) {
    $line += ('0x{0:X4}' -f $keys[$i])
    if ($i -lt $keys.Count - 1) { $line += ',' }
    if (($i % 16) -eq 15 -or $i -eq $keys.Count - 1) { [void]$sb.AppendLine($line); $line = '    ' }
}
[void]$sb.AppendLine('};')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('/* Glyph bitmaps, one row of 32 bytes each, same order as FontCjkUnicode. */')
[void]$sb.AppendLine('static const uint8_t FontCjkGlyphs[FONT_CJK_COUNT][32] = {')
for ($i = 0; $i -lt $keys.Count; $i++) {
    [void]$sb.AppendLine('    ' + (Hex-Nibbles $glyphMap[$keys[$i]]) + ',')
}
[void]$sb.AppendLine('};')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('/* End of font_cjk.h */')

$cjkPath = Join-Path $OutDir 'font_cjk.h'
[System.IO.File]::WriteAllText($cjkPath, $sb.ToString(), (New-Object System.Text.UTF8Encoding($false)))

$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine('/* ==========================================================================')
[void]$sb.AppendLine(' *  font_ascii.h  --  generated by tools/gen-font.ps1, do not edit by hand.')
[void]$sb.AppendLine(' *')
[void]$sb.AppendLine(' *  8x16 monochrome ASCII bitmap font for U+0020..U+007E, 1 byte per row,')
[void]$sb.AppendLine(' *  MSB = leftmost pixel.')
[void]$sb.AppendLine(' * ========================================================================== */')
[void]$sb.AppendLine('#pragma once')
[void]$sb.AppendLine('#include <stdint.h>')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('#define FONT_ASCII_COUNT 95')
[void]$sb.AppendLine('#define FONT_ASCII_W 8')
[void]$sb.AppendLine('#define FONT_ASCII_H 16')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('static const uint8_t FontAsciiGlyphs[FONT_ASCII_COUNT][16] = {')
for ($code = 32; $code -le 126; $code++) {
    $hex = ($glyphsAscii[$code] | ForEach-Object { '0x{0:X2}' -f $_ }) -join ','
    $comment = if ($code -eq 92) { '\' } elseif ($code -eq 39) { "'" } else { [string][char]$code }
    [void]$sb.AppendLine('    {' + $hex + '},  /* ' + $comment + ' */')
}
[void]$sb.AppendLine('};')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('/* End of font_ascii.h */')

$asciiPath = Join-Path $OutDir 'font_ascii.h'
[System.IO.File]::WriteAllText($asciiPath, $sb.ToString(), (New-Object System.Text.UTF8Encoding($false)))

Write-Host ("Wrote {0} ({1:N0} bytes)" -f $cjkPath, (Get-Item $cjkPath).Length)
Write-Host ("Wrote {0} ({1:N0} bytes)" -f $asciiPath, (Get-Item $asciiPath).Length)
