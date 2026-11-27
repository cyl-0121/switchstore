# =============================================================================
#  build.ps1  --  Windows 一键编译 SwitchShop
#
#  用法：
#      pwsh -File .\build.ps1            # 编译
#      pwsh -File .\build.ps1 -Clean     # 清理后编译
#
#  前提：已安装 devkitPro（https://github.com/devkitPro/pacman/releases）
#        并在 devkitPro 的 MSYS2 里执行过：
#            pacman -S --needed switch-dev switch-curl
# =============================================================================
[CmdletBinding()]
param(
    [switch]$Clean,
    [int]$Jobs = 4
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

function Fail($msg) {
    Write-Host ""
    Write-Host "  [X] $msg" -ForegroundColor Red
    Write-Host ""
    exit 1
}

# ---- 1. 定位 devkitPro ------------------------------------------------------
$devkit = $env:DEVKITPRO
if (-not $devkit) {
    foreach ($guess in @('C:\devkitPro', 'C:\devkitpro', 'D:\devkitPro')) {
        if (Test-Path (Join-Path $guess 'libnx')) { $devkit = $guess; break }
    }
}
if (-not $devkit -or -not (Test-Path (Join-Path $devkit 'libnx'))) {
    Fail "找不到 devkitPro。请先安装：https://github.com/devkitPro/pacman/releases`n       安装后在系统环境变量里设置 DEVKITPRO，例如 C:\devkitPro"
}
$env:DEVKITPRO = $devkit
Write-Host "  DEVKITPRO = $devkit" -ForegroundColor Green

# ---- 2. 检查依赖 ------------------------------------------------------------
$curlLib = Join-Path $devkit 'portlibs\switch\lib\libcurl.a'
$nxLib   = Join-Path $devkit 'libnx\lib\libnx.a'
if (-not (Test-Path $nxLib)) {
    Fail "缺少 switch-dev（libnx）。请在 devkitPro 的 MSYS2 里执行：pacman -S switch-dev"
}
if (-not (Test-Path $curlLib)) {
    Fail "缺少 switch-curl。请在 devkitPro 的 MSYS2 里执行：pacman -S switch-curl"
}
Write-Host "  libnx / libcurl 已就绪" -ForegroundColor Green

# ---- 3. 调用 make -----------------------------------------------------------
# devkitPro 自带的 make 在 msys2 里，直接用会找不到 aarch64-none-elf-g++，
# 所以通过 msys2_shell.cmd 进入它的环境再编译。
$msys = Join-Path $devkit 'msys2\msys2_shell.cmd'
$makeTarget = if ($Clean) { 'make clean && make -j' } else { 'make -j' }
$makeCmd = "$makeTarget$Jobs"

if (Test-Path $msys) {
    # MSYS2 的 shell 对非 ASCII（中文）路径支持很差，先检查并提示。
    if ($root -match '[^\x00-\x7F]') {
        Write-Host ""
        Write-Host "  [!] 项目路径含中文或特殊字符：" -ForegroundColor Yellow
        Write-Host "      $root" -ForegroundColor Yellow
        Write-Host "      MSYS2 下的 make 很可能因此失败。" -ForegroundColor Yellow
        Write-Host "      建议把整个项目复制到纯英文路径再编译，例如 C:\switchshop" -ForegroundColor Yellow
        Write-Host ""
        $answer = Read-Host "  仍要继续尝试吗？(y/N)"
        if ($answer -ne 'y' -and $answer -ne 'Y') { exit 1 }
    }

    # 把 D:\a\b 转成 /d/a/b 形式（MSYS2 风格，盘符小写）。
    $drive = $root.Substring(0, 1).ToLower()
    $rest = $root.Substring(2) -replace '\\', '/'
    $unixRoot = "/$drive$rest"

    Write-Host "  使用 MSYS2 编译：$makeCmd" -ForegroundColor Cyan
    & $msys -defterm -no-start -here -lc "cd '$unixRoot' && $makeCmd"
} else {
    Write-Host "  直接调用 make（未找到 msys2_shell.cmd）" -ForegroundColor Yellow
    if ($Clean) { & make clean }
    & make "-j$Jobs"
}

if ($LASTEXITCODE -ne 0) {
    Fail "编译失败，请查看上面的错误信息。常见原因：缺少 switch-curl / 路径含中文"
}

# ---- 4. 结果 ---------------------------------------------------------------
$nro = Join-Path $root 'switchshop.nro'
if (Test-Path $nro) {
    $size = [math]::Round((Get-Item $nro).Length / 1KB, 1)
    Write-Host ""
    Write-Host "  编译成功！" -ForegroundColor Green
    Write-Host "  产物：$nro  ($size KB)" -ForegroundColor Green
    Write-Host ""
    Write-Host "  下一步：把 switchshop.nro 放到 SD 卡的" -ForegroundColor Cyan
    Write-Host "          switch/switchshop/switchshop.nro" -ForegroundColor Cyan
    Write-Host ""
} else {
    Fail "make 成功但没找到 switchshop.nro"
}
