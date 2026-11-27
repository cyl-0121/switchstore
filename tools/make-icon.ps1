# =============================================================================
#  make-icon.ps1  --  Generate icon.jpg (256x256) for the homebrew menu.
#
#  The icon is embedded into the .nro/.nacp by elf2nro/nacptool.  Keeping the
#  generator in the repo means the icon can be regenerated without any binary
#  asset in version control.
#
#  Usage: powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
# =============================================================================
$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Drawing

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$OutPath   = Join-Path (Split-Path -Parent $ScriptDir) 'icon.jpg'

$S = 256
$bmp = New-Object System.Drawing.Bitmap $S, $S
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode     = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
$g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit

# --- background gradient -----------------------------------------------------
$rect = New-Object System.Drawing.Rectangle 0, 0, $S, $S
$brush = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect,
    ([System.Drawing.Color]::FromArgb(255, 27, 36, 48)),
    ([System.Drawing.Color]::FromArgb(255, 12, 14, 18)), 55.0
$g.FillRectangle($brush, $rect)
$brush.Dispose()

# --- subtle diagonal accent ----------------------------------------------
$accentSoft = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(38, 74, 144, 217))
$pts = @(
    (New-Object System.Drawing.Point 0, 256),
    (New-Object System.Drawing.Point 256, 96),
    (New-Object System.Drawing.Point 256, 256)
)
$g.FillPolygon($accentSoft, $pts)
$accentSoft.Dispose()

# --- rounded "phone/card" plate ------------------------------------------
$plateX = 48; $plateY = 40; $plateW = 160; $plateH = 156; $r = 28
$path = New-Object System.Drawing.Drawing2D.GraphicsPath
$path.AddArc($plateX, $plateY, $r, $r, 180, 90)
$path.AddArc($plateX + $plateW - $r, $plateY, $r, $r, 270, 90)
$path.AddArc($plateX + $plateW - $r, $plateY + $plateH - $r, $r, $r, 0, 90)
$path.AddArc($plateX, $plateY + $plateH - $r, $r, $r, 90, 90)
$path.CloseFigure()

$plateBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush `
    (New-Object System.Drawing.Rectangle $plateX, $plateY, $plateW, $plateH),
    ([System.Drawing.Color]::FromArgb(255, 86, 158, 226)),
    ([System.Drawing.Color]::FromArgb(255, 46, 106, 190)), 90.0
$g.FillPath($plateBrush, $path)
$plateBrush.Dispose()

$pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(90, 255, 255, 255)), 2.0
$g.DrawPath($pen, $path)
$pen.Dispose()
$path.Dispose()

# --- download arrow inside the plate -------------------------------------
$white = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::White)
$cx = 128
$g.FillRectangle($white, $cx - 10, 66, 20, 52)

$tri = @(
    (New-Object System.Drawing.Point ($cx - 30), 118),
    (New-Object System.Drawing.Point ($cx + 30), 118),
    (New-Object System.Drawing.Point $cx, 150)
)
$g.FillPolygon($white, $tri)
$white.Dispose()

# --- base line of the arrow ----------------------------------------------
$bar = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 242, 179, 61))
$barPath = New-Object System.Drawing.Drawing2D.GraphicsPath
$bw = 76; $bh = 12; $bx = $cx - $bw / 2; $by = 160; $br = 6
$barPath.AddArc($bx, $by, $br, $br, 180, 90)
$barPath.AddArc($bx + $bw - $br, $by, $br, $br, 270, 90)
$barPath.AddArc($bx + $bw - $br, $by + $bh - $br, $br, $br, 0, 90)
$barPath.AddArc($bx, $by + $bh - $br, $br, $br, 90, 90)
$barPath.CloseFigure()
$g.FillPath($bar, $barPath)
$bar.Dispose()
$barPath.Dispose()

# --- caption -------------------------------------------------------------
$font = New-Object System.Drawing.Font "Segoe UI", 15, ([System.Drawing.FontStyle]::Bold), ([System.Drawing.GraphicsUnit]::Pixel)
$fmt = New-Object System.Drawing.StringFormat
$fmt.Alignment = [System.Drawing.StringAlignment]::Center
$capRect = New-Object System.Drawing.RectangleF 0, 206, 256, 30
$g.DrawString("SWITCHSHOP", $font, [System.Drawing.Brushes]::White, $capRect, $fmt)

$font2 = New-Object System.Drawing.Font "Segoe UI", 11, ([System.Drawing.FontStyle]::Regular), ([System.Drawing.GraphicsUnit]::Pixel)
$capRect2 = New-Object System.Drawing.RectangleF 0, 226, 256, 24
$dim = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(200, 139, 150, 168))
$g.DrawString("STOREFRONT", $font2, $dim, $capRect2, $fmt)
$dim.Dispose()
$fmt.Dispose()
$font.Dispose()
$font2.Dispose()

$g.Dispose()

# --- save as JPEG --------------------------------------------------------
$codec = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() |
         Where-Object { $_.MimeType -eq 'image/jpeg' } | Select-Object -First 1
$encParams = New-Object System.Drawing.Imaging.EncoderParameters 1
$encParams.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter (
    [System.Drawing.Imaging.Encoder]::Quality), 92L
$bmp.Save($OutPath, $codec, $encParams)
$bmp.Dispose()

Write-Host ("Wrote {0} ({1:N0} bytes)" -f $OutPath, (Get-Item $OutPath).Length)
