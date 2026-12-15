$ErrorActionPreference = 'Stop'
Import-Module 'D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\Tools\Microsoft.VisualStudio.DevShell.dll'
Enter-VsDevShell -VsInstallPath 'D:\Program Files\Microsoft Visual Studio\18\Enterprise' -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
& 'D:/Pocs/_deps/miniconda3/Scripts/ninja.exe' -C 'D:\Pocs\MatrixPlayer\build' MatrixPlayer
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
Write-Host "BUILD_OK"
