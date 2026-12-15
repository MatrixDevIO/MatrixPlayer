# 将 MatrixPlayer 及其全部运行时依赖收集到可独立运行的目录。
# 安装器（Inno Setup / NSIS）直接打包本脚本生成的 dist\MatrixPlayer 即可。
#
# 用法：
#   powershell -ExecutionPolicy Bypass -File scripts\deploy.ps1
#   powershell -ExecutionPolicy Bypass -File scripts\deploy.ps1 -BuildDir build -DistDir dist\MatrixPlayer

param(
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build'),
    [string]$DistDir = (Join-Path $PSScriptRoot '..\dist\MatrixPlayer'),
    [string]$QtDir = 'D:\Qt\6.8.3\msvc2022_64',
    [string]$FfmpegBin = 'D:\Pocs\ffmpeg\bin',
    [string]$Sdl2Dir = 'D:\Pocs\_deps\SDL2',
    # 要打包的可执行文件。多配置生成器（Visual Studio）下产物在 build\<Config>\ 下，
    # 由 CMake 用 $<TARGET_FILE:MatrixPlayer> 传进来；留空则退回旧的 build 根目录。
    [string]$SourceExe = ''
)

$ErrorActionPreference = 'Stop'

$BuildDir = [System.IO.Path]::GetFullPath($BuildDir)
$DistDir = [System.IO.Path]::GetFullPath($DistDir)
if (-not $SourceExe) {
    $SourceExe = Join-Path $BuildDir 'MatrixPlayer.exe'
}
$SourceExe = [System.IO.Path]::GetFullPath($SourceExe)
$Windeployqt = Join-Path $QtDir 'bin\windeployqt.exe'

if (-not (Test-Path $SourceExe)) {
    throw "找不到可执行文件：$SourceExe，请先完成编译。"
}
if (-not (Test-Path $Windeployqt)) {
    throw "找不到 windeployqt：$Windeployqt，请检查 -QtDir。"
}

# 干净目录，避免残留旧版本文件进入安装包。
if (Test-Path $DistDir) {
    Remove-Item -Recurse -Force $DistDir
}
New-Item -ItemType Directory -Path $DistDir | Out-Null

Copy-Item $SourceExe $DistDir
Write-Host "已复制 MatrixPlayer.exe"

# FFmpeg 运行库（BtbN shared 构建）。
$ffmpegPatterns = @(
    'avcodec*.dll', 'avformat*.dll', 'avutil*.dll',
    'swscale*.dll', 'swresample*.dll', 'avfilter*.dll', 'avdevice*.dll'
)
$ffmpegCount = 0
foreach ($pattern in $ffmpegPatterns) {
    Get-ChildItem -Path $FfmpegBin -Filter $pattern -File -ErrorAction SilentlyContinue |
        ForEach-Object {
            Copy-Item $_.FullName $DistDir -Force
            $ffmpegCount++
        }
}
if ($ffmpegCount -eq 0) {
    throw "未在 $FfmpegBin 找到 FFmpeg DLL。"
}
Write-Host "已复制 $ffmpegCount 个 FFmpeg DLL"

# SDL2 运行库。
$sdl2Dll = Join-Path $Sdl2Dir 'lib\x64\SDL2.dll'
if (-not (Test-Path $sdl2Dll)) {
    $sdl2Dll = Join-Path $Sdl2Dir 'SDL2.dll'
}
if (-not (Test-Path $sdl2Dll)) {
    throw "找不到 SDL2.dll（$Sdl2Dir）。"
}
Copy-Item $sdl2Dll $DistDir -Force
Write-Host "已复制 SDL2.dll"

# yt-dlp：把 YouTube 公开视频解析为可播放直链。
$ytDlp = Join-Path (Join-Path $PSScriptRoot '..\tools') 'yt-dlp.exe'
if (-not (Test-Path $ytDlp)) {
    throw "找不到 tools\yt-dlp.exe，请检查 yt-dlp 是否随项目提供。"
}
Copy-Item $ytDlp $DistDir -Force
Write-Host "已复制 yt-dlp.exe"

# 7-Zip 命令行：读取 zip / rar / 7z 压缩包目录并解压单文件。
$sevenZipDir = Join-Path (Join-Path $PSScriptRoot '..\tools') '7zip'
foreach ($name in @('7z.exe', '7z.dll')) {
    $source = Join-Path $sevenZipDir $name
    if (-not (Test-Path $source)) {
        throw "找不到 tools\7zip\$name，请检查解压组件是否随项目提供。"
    }
    Copy-Item $source $DistDir -Force
}
$sevenZipLicense = Join-Path $sevenZipDir 'License.txt'
if (Test-Path $sevenZipLicense) {
    Copy-Item $sevenZipLicense (Join-Path $DistDir '7-Zip-License.txt') -Force
}
Write-Host "已复制 7-Zip 命令行组件"

# yt-dlp 合并分离的音视频流时依赖 ffmpeg.exe。
$ffmpegExe = Join-Path $FfmpegBin 'ffmpeg.exe'
if (Test-Path $ffmpegExe) {
    Copy-Item $ffmpegExe $DistDir -Force
    Write-Host "已复制 ffmpeg.exe"
}

# 让 windeployqt 能找到 VCINSTALLDIR，从而附带 MSVC 运行库。
if (-not $env:VCINSTALLDIR) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * -property installationPath 2>$null
        if ($vsPath) {
            $env:VCINSTALLDIR = Join-Path $vsPath 'VC'
        }
    }
}

$env:PATH = (Join-Path $QtDir 'bin') + ';' + $env:PATH
& $Windeployqt --release --no-translations --compiler-runtime --dir $DistDir $SourceExe
if ($LASTEXITCODE -ne 0) {
    throw "windeployqt 失败，退出码 $LASTEXITCODE"
}

# 文档与许可证一并放入发布目录。
foreach ($name in @('README.md', 'README.en.md', 'LICENSE')) {
    $source = Join-Path (Join-Path $PSScriptRoot '..') $name
    if (Test-Path $source) {
        Copy-Item $source $DistDir -Force
    }
}

$size = (Get-ChildItem $DistDir -Recurse -File | Measure-Object Length -Sum).Sum
Write-Host ("部署完成：{0}（{1:N1} MB）" -f $DistDir, ($size / 1MB))
Write-Host "可直接运行：$DistDir\MatrixPlayer.exe（无需 Qt/FFmpeg 开发环境）"
