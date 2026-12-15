$ErrorActionPreference = 'Stop'
Import-Module 'D:/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/Tools/Microsoft.VisualStudio.DevShell.dll'
Enter-VsDevShell -VsInstallPath 'D:/Program Files/Microsoft Visual Studio/18/Enterprise' -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
$cmake = 'D:/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
& $cmake -S 'D:/Pocs/MatrixPlayer' -B 'D:/Pocs/MatrixPlayer/build' -G 'Visual Studio 18 2026' -A x64 `
    '-DCMAKE_BUILD_TYPE=Release' `
    '-DCMAKE_PREFIX_PATH=D:/Qt/6.8.3/msvc2022_64' `
    '-DFFMPEG_ROOT=D:/Pocs/ffmpeg' `
    '-DSDL2_DIR=D:/Pocs/_deps/SDL2/cmake'
if ($LASTEXITCODE -ne 0) { throw ('configure failed ' + $LASTEXITCODE) }
Write-Host 'CFG_OK'
