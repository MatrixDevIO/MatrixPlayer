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
$setupDist = Join-Path $setupSrc "dist"
# Drop leftovers from the previous deploy, otherwise they get packaged again.
foreach ($name in @('Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Network.dll',
                    'Qt6OpenGL.dll', 'Qt6OpenGLWidgets.dll', 'vc_redist.x64.exe',
                    'dxcompiler.dll', 'dxil.dll', 'D3Dcompiler_47.dll')) {
    Remove-Item (Join-Path $setupDist $name) -Force -ErrorAction SilentlyContinue
}
foreach ($name in @('platforms', 'styles', 'imageformats', 'tls', 'generic',
                    'networkinformation', 'iconengines')) {
    Remove-Item (Join-Path $setupDist $name) -Recurse -Force -ErrorAction SilentlyContinue
}

$windeployqt = Join-Path $QtDir "bin\windeployqt.exe"
$setupExe = Join-Path $setupDist "MatrixPlayerSetupUI.exe"
# The wizard only uses Core / Gui / Widgets: no DXC, no system D3D compiler, no vc_redist,
# and no TLS / network-info / touch plugins (see scripts\deploy.ps1 for the rationale).
& $windeployqt --release --no-translations --no-compiler-runtime `
    --no-system-dxc-compiler --no-system-d3d-compiler --no-opengl-sw `
    --skip-plugin-types generic,tls,networkinformation `
    $setupExe
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }

# The wizard runs before installation, so it needs an app-local CRT to start on a clean system.
$vcRoot = $env:VCINSTALLDIR
if (-not $vcRoot) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * -property installationPath 2>$null
        if ($vsPath) { $vcRoot = Join-Path $vsPath 'VC' }
    }
}
$crtNames = @('msvcp140.dll', 'msvcp140_1.dll', 'msvcp140_2.dll',
              'vcruntime140.dll', 'vcruntime140_1.dll')
$crtDir = $null
if ($vcRoot) {
    $crtDir = Get-ChildItem (Join-Path $vcRoot 'Redist\MSVC') -Recurse -Filter 'vcruntime140.dll' `
        -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\x64\\Microsoft\.VC\d+\.CRT\\vcruntime140\.dll$' } |
        Sort-Object FullName -Descending |
        Select-Object -First 1 -ExpandProperty DirectoryName
}
if (-not $crtDir) { throw "MSVC CRT runtime not found (VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT)" }
foreach ($name in $crtNames) {
    Copy-Item (Join-Path $crtDir $name) $setupDist -Force
}

Write-Host "[4/4] Packaging with NSIS ..."
Push-Location (Join-Path $root "installer")
try {
    & $Nsis "MatrixPlayer.nsi"
    if ($LASTEXITCODE -ne 0) { throw "makensis failed" }
} finally {
    Pop-Location
}

Write-Host "Done: $root\dist\MatrixPlayer-Setup-1.0.9.exe"
