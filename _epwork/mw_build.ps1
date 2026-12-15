$ErrorActionPreference = 'Stop'
Import-Module 'D:/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/Tools/Microsoft.VisualStudio.DevShell.dll'
Enter-VsDevShell -VsInstallPath 'D:/Program Files/Microsoft Visual Studio/18/Enterprise' -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
$cmake = 'D:/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
& $cmake --build 'D:/Pocs/MatrixPlayer/build' --config Release
if ($LASTEXITCODE -ne 0) { throw ('build failed ' + $LASTEXITCODE) }
Write-Host 'BUILD_DONE'
