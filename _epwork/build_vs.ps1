$ErrorActionPreference = 'Stop'
$cmake = 'D:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
& $cmake --build 'D:\Pocs\MatrixPlayer\build' --config Release --target MatrixPlayer
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
Write-Host 'BUILD_OK'
