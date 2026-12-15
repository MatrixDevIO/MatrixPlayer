$ErrorActionPreference = 'Stop'
Import-Module 'D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\Tools\Microsoft.VisualStudio.DevShell.dll'
Enter-VsDevShell -VsInstallPath 'D:\Program Files\Microsoft Visual Studio\18\Enterprise' -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
$w = 'D:\Pocs\MatrixPlayer\_epwork'
& cl.exe /nologo /EHsc /O2 /std:c++17 "/utf-8" "/ID:\Pocs\ffmpeg\include" "$w\thread_probe.cpp" "/Fe:$w\thread_probe.exe" "/link" "/LIBPATH:D:\Pocs\ffmpeg\lib" avcodec.lib avformat.lib avutil.lib 2>&1 | Select-String -Pattern 'error|thread_probe' | Out-String
Write-Host 'PROBE_BUILD_DONE'
