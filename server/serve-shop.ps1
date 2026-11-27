#!/usr/bin/env pwsh
# =============================================================================
#  serve-shop.ps1  --  Host a SwitchShop catalogue from this PC over LAN.
#
#  A dependency free HTTP/1.1 server built on TcpListener (no admin rights, no
#  URL ACL needed, unlike HttpListener).  It serves every file inside -Root, so
#  the Switch can download both catalog.json and the .nro payloads from it.
#
#  Usage:
#      pwsh -File server/serve-shop.ps1                      # port 8000
#      pwsh -File server/serve-shop.ps1 -Port 8080 -Root ./dist
#
#  Then on the Switch set the catalogue URL to:
#      http://<this-pc-lan-ip>:8000/catalog.json
# =============================================================================
[CmdletBinding()]
param(
    [int]$Port = 8000,
    [string]$Root = (Join-Path $PSScriptRoot 'data'),
    [string]$BindAddress = '0.0.0.0'
)

$ErrorActionPreference = 'Stop'

function Get-MimeType([string]$path) {
    switch -Regex ([System.IO.Path]::GetExtension($path).ToLowerInvariant()) {
        '^\.json$' { return 'application/json; charset=utf-8' }
        '^\.nro$'  { return 'application/octet-stream' }
        '^\.txt$'  { return 'text/plain; charset=utf-8' }
        '^\.html$' { return 'text/html; charset=utf-8' }
        '^\.png$'  { return 'image/png' }
        '^\.jpg$'  { return 'image/jpeg' }
        default    { return 'application/octet-stream' }
    }
}

function Get-LanAddresses {
    $addrs = @()
    try {
        $addrs = [System.Net.Dns]::GetHostAddresses([System.Net.Dns]::GetHostName()) |
                 Where-Object { $_.AddressFamily -eq 'InterNetwork' -and
                                -not $_.Equals([System.Net.IPAddress]::Loopback) } |
                 ForEach-Object { $_.ToString() }
    } catch { }
    if (-not $addrs -or $addrs.Count -eq 0) {
        try {
            $addrs = @((Get-NetIPAddress -AddressFamily IPv4 -ErrorAction Stop |
                        Where-Object { $_.IPAddress -notlike '127.*' } |
                        Select-Object -ExpandProperty IPAddress))
        } catch { }
    }
    return $addrs
}

if (-not (Test-Path $Root)) {
    New-Item -ItemType Directory -Path $Root -Force | Out-Null
}

$rootFull = [System.IO.Path]::GetFullPath($Root)

Write-Host ""
Write-Host "  SwitchShop local catalogue server" -ForegroundColor Cyan
Write-Host "  root : $rootFull"
Write-Host "  port : $Port"
Write-Host ""
$ips = @(Get-LanAddresses)
if ($ips.Count -eq 0) {
    Write-Host "  [!] No LAN address detected - connect to Wi-Fi/Ethernet first." -ForegroundColor Yellow
} else {
    Write-Host "  Open these URLs on the Switch:" -ForegroundColor Green
    foreach ($ip in $ips) {
        Write-Host ("      http://{0}:{1}/catalog.json" -f $ip, $Port)
    }
}
Write-Host ""
Write-Host "  Press Ctrl+C to stop." -ForegroundColor DarkGray
Write-Host ""

try {
    $listener = New-Object System.Net.Sockets.TcpListener ([System.Net.IPAddress]::Parse($BindAddress)), $Port
    $listener.Start()
} catch {
    Write-Host "  [X] 无法监听端口 $Port ：$($_.Exception.Message)" -ForegroundColor Red
    Write-Host "      端口可能被其它程序占用，换一个再试，例如：-Port 8080" -ForegroundColor Yellow
    exit 1
}
Write-Host "  Listening on 0.0.0.0:$Port ..." -ForegroundColor Green

try {
    while ($true) {
        $client = $listener.AcceptTcpClient()
        try {
            $client.ReceiveTimeout = 10000
            $client.SendTimeout = 120000
            $stream = $client.GetStream()

            # --- read request head -----------------------------------------
            $buffer = New-Object byte[] 8192
            $sb = New-Object System.Text.StringBuilder
            do {
                $read = $stream.Read($buffer, 0, $buffer.Length)
                if ($read -le 0) { break }
                [void]$sb.Append([System.Text.Encoding]::ASCII.GetString($buffer, 0, $read))
            } while (-not $sb.ToString().Contains("`r`n`r`n") -and $sb.Length -lt 16384)

            $head = $sb.ToString()
            if ([string]::IsNullOrWhiteSpace($head)) { continue }

            $firstLine = ($head -split "`r`n")[0]
            $parts = $firstLine -split ' '
            $method = if ($parts.Count -ge 1) { $parts[0] } else { 'GET' }
            $rawPath = if ($parts.Count -ge 2) { $parts[1] } else { '/' }

            Write-Host ("  {0} {1}" -f $method, $rawPath) -ForegroundColor DarkGray

            # --- resolve target -------------------------------------------
            $pathOnly = $rawPath.Split('?')[0]
            $pathOnly = [System.Uri]::UnescapeDataString($pathOnly)
            if ($pathOnly -eq '/') { $pathOnly = '/catalog.json' }
            $rel = $pathOnly.TrimStart('/').Replace('/', [System.IO.Path]::DirectorySeparatorChar)
            $target = [System.IO.Path]::GetFullPath((Join-Path $rootFull $rel))

            # Path traversal guard.
            if (-not $target.StartsWith($rootFull, [System.StringComparison]::OrdinalIgnoreCase)) {
                $body = [System.Text.Encoding]::UTF8.GetBytes("{`"error`":`"forbidden`"}")
                $header = "HTTP/1.1 403 Forbidden`r`nContent-Type: application/json`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n"
                $hb = [System.Text.Encoding]::ASCII.GetBytes($header)
                $stream.Write($hb, 0, $hb.Length)
                $stream.Write($body, 0, $body.Length)
                continue
            }

            if (-not (Test-Path $target -PathType Leaf)) {
                $body = [System.Text.Encoding]::UTF8.GetBytes("{`"error`":`"not found`",`"path`":`"$($pathOnly.Replace('"',''))`"}")
                $header = "HTTP/1.1 404 Not Found`r`nContent-Type: application/json`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n"
                $hb = [System.Text.Encoding]::ASCII.GetBytes($header)
                $stream.Write($hb, 0, $hb.Length)
                $stream.Write($body, 0, $body.Length)
                continue
            }

            # --- send file -------------------------------------------------
            $len = (Get-Item $target).Length
            $mime = Get-MimeType $target
            $header = "HTTP/1.1 200 OK`r`n" +
                      "Content-Type: $mime`r`n" +
                      "Content-Length: $len`r`n" +
                      "Cache-Control: no-store`r`n" +
                      "Connection: close`r`n" +
                      "`r`n"
            $hb = [System.Text.Encoding]::ASCII.GetBytes($header)
            $stream.Write($hb, 0, $hb.Length)

            if ($method -ne 'HEAD') {
                $fs = [System.IO.File]::OpenRead($target)
                try {
                    $copyBuf = New-Object byte[] 65536
                    while (($n = $fs.Read($copyBuf, 0, $copyBuf.Length)) -gt 0) {
                        $stream.Write($copyBuf, 0, $n)
                    }
                } finally {
                    $fs.Dispose()
                }
            }
            $stream.Flush()
        } catch {
            Write-Host ("  [warn] " + $_.Exception.Message) -ForegroundColor Yellow
        } finally {
            try { $client.Close() } catch { }
        }
    }
} finally {
    $listener.Stop()
    Write-Host ""
    Write-Host "  Server stopped." -ForegroundColor DarkGray
}
