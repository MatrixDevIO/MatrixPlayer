$ErrorActionPreference = 'Stop'
Import-Module 'D:/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/Tools/Microsoft.VisualStudio.DevShell.dll'
Enter-VsDevShell -VsInstallPath 'D:/Program Files/Microsoft Visual Studio/18/Enterprise' -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
& 'D:/Pocs/MatrixPlayer/scripts/build_installer.ps1'
if ($LASTEXITCODE -ne 0) { throw ('installer build failed ' + $LASTEXITCODE) }
Write-Host 'PACK_DONE'
