
$ErrorActionPreference = 'SilentlyContinue'
$exe  = 'D:\Pocs\MatrixPlayer\build\MatrixPlayer.exe'
$media= 'D:\Pocs\MatrixPlayer\_epwork\long_1080.mp4'
$out  = 'D:\Pocs\MatrixPlayer\_epwork\mem_probe_baseline.log'
$p = Start-Process -FilePath $exe -ArgumentList @($media) -PassThru
$sw = [Diagnostics.Stopwatch]::StartNew()
$rows = @()
while ($sw.Elapsed.TotalSeconds -lt 200 -and -not $p.HasExited) {
  try {
    $p.Refresh()
    $rows += ('{0,6:N1}s  {1,8:N1} MB' -f $sw.Elapsed.TotalSeconds, ($p.WorkingSet64/1MB))
  } catch {}
  Start-Sleep -Seconds 2
}
try { if (-not $p.HasExited) { $p.Kill() } } catch {}
$rows | Out-File -FilePath $out -Encoding utf8
'PROBE_DONE'
