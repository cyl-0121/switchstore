# =============================================================================
#  make-catalog.ps1  --  Build catalog.json from a folder of homebrew apps.
#
#  Layout expected under -Root:
#
#      apps/
#        ftpd/
#          ftpd.nro
#          meta.json          <- optional, see below
#        openbor/
#          OpenBOR.nro
#          meta.json
#
#  meta.json fields (all optional):
#      { "name": "...", "author": "...", "version": "...",
#        "category": "game|tool|emulator|system|theme|other",
#        "desc": "...", "homepage": "..." }
#
#  The generated catalogue uses RELATIVE download URLs so the very same
#  catalog.json works no matter which IP/port the server ends up on.  SwitchShop
#  resolves relative URLs against the catalogue location.
#
#  Usage:
#      pwsh -File server/make-catalog.ps1
#      pwsh -File server/make-catalog.ps1 -Root .\server\data -Title "我的商店"
# =============================================================================
[CmdletBinding()]
param(
    [string]$Root  = (Join-Path $PSScriptRoot 'data'),
    [string]$Title = (Join-Path 'SwitchShop' '本地商店'),
    [string]$OutFile
)

$ErrorActionPreference = 'Stop'

if (-not $OutFile) { $OutFile = Join-Path $Root 'catalog.json' }

$appsDir = Join-Path $Root 'apps'
if (-not (Test-Path $appsDir)) {
    New-Item -ItemType Directory -Path $appsDir -Force | Out-Null
    Write-Host "Created $appsDir - put one folder per app inside it." -ForegroundColor Yellow
}

$entries = New-Object System.Collections.Generic.List[object]

foreach ($dir in (Get-ChildItem $appsDir -Directory | Sort-Object Name)) {
    $meta = $null
    $metaPath = Join-Path $dir.FullName 'meta.json'
    if (Test-Path $metaPath) {
        try { $meta = Get-Content $metaPath -Raw -Encoding UTF8 | ConvertFrom-Json }
        catch { Write-Host ("[warn] bad meta.json in " + $dir.Name) -ForegroundColor Yellow }
    }

    $nro = Get-ChildItem $dir.FullName -Filter *.nro -File | Select-Object -First 1
    if (-not $nro) {
        Write-Host ("[skip] no .nro in " + $dir.Name) -ForegroundColor DarkGray
        continue
    }

    $id = $dir.Name
    $name = if ($meta -and $meta.name) { $meta.name } else { $id }
    $author = if ($meta -and $meta.author) { $meta.author } else { '未知作者' }
    $version = if ($meta -and $meta.version) { $meta.version } else { '1.0' }
    $category = if ($meta -and $meta.category) { $meta.category } else { 'game' }
    $desc = if ($meta -and $meta.desc) { $meta.desc } else { '' }
    $homepage = if ($meta -and $meta.homepage) { $meta.homepage } else { '' }

    $rel = 'apps/' + $id + '/' + $nro.Name

    $entries.Add([ordered]@{
        id       = $id
        name     = $name
        author   = $author
        version  = $version
        category = $category
        desc     = $desc
        size     = [int64]$nro.Length
        url      = $rel
        filename = $nro.Name
        homepage = $homepage
    })
    Write-Host ("[add] {0,-20} {1,10:N0} bytes  {2}" -f $id, $nro.Length, $nro.Name) -ForegroundColor Green
}

$catalog = [ordered]@{
    shop    = $Title
    version = 1
    updated = (Get-Date -Format 'yyyy-MM-dd')
    apps    = $entries
}

$json = $catalog | ConvertTo-Json -Depth 6
[System.IO.File]::WriteAllText($OutFile, $json, (New-Object System.Text.UTF8Encoding($false)))

Write-Host ""
Write-Host ("Wrote {0} with {1} apps" -f $OutFile, $entries.Count) -ForegroundColor Cyan
