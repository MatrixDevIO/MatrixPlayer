param(
    [string]$QtDir = "D:\Qt\6.8.3\msvc2022_64",
    [string]$Ninja = "D:\Pocs\_deps\miniconda3\Scripts\ninja.exe",
    [string]$Nsis = "D:\Pocs\_deps\nsis\nsis-3.10\makensis.exe"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$cmake = "D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

Write-Host "[1/4] Building player + collecting dist\MatrixPlayer ..."
& $cmake --build "$root\build" --config Release --target deploy
if ($LASTEXITCODE -ne 0) { throw "player build failed" }

$setupSrc = Join-Path $root "installer\setupui"
$setupBuild = Join-Path $setupSrc "build"

Write-Host "[2/4] Building self-drawn setup UI ..."
& $cmake -S $setupSrc -B $setupBuild -G Ninja -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_MAKE_PROGRAM=$Ninja" "-DCMAKE_PREFIX_PATH=$QtDir"
if ($LASTEXITCODE -ne 0) { throw "setupui configure failed" }
& $cmake --build $setupBuild --config Release
if ($LASTEXITCODE -ne 0) { throw "setupui build failed" }

Write-Host "[3/4] Deploying Qt runtime for setup UI ..."
$windeployqt = Join-Path $QtDir "bin\windeployqt.exe"
$setupExe = Join-Path $setupSrc "dist\MatrixPlayerSetupUI.exe"
& $windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw $setupExe
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }

Write-Host "[4/4] Packaging with NSIS ..."
Push-Location (Join-Path $root "installer")
try {
    & $Nsis "MatrixPlayer.nsi"
    if ($LASTEXITCODE -ne 0) { throw "makensis failed" }
} finally {
    Pop-Location
}

Write-Host "Done: $root\dist\MatrixPlayer-Setup-1.0.9.exe"
