
$exe = 'D:\Pocs\MatrixPlayer\build\MatrixPlayer.exe'
$tag = $args[0]
function M([string]$media, [int]$sec) {
  $argl = @(); if ($media -ne '') { $argl = @($media) }
  $p = if ($argl.Count) { Start-Process -FilePath $exe -ArgumentList $argl -PassThru } else { Start-Process -FilePath $exe -PassThru }
  $pw = 0; $tw = 0; $lastPw = 0
  $sw = [Diagnostics.Stopwatch]::StartNew()
  while ($sw.Elapsed.TotalSeconds -lt $sec -and -not $p.HasExited) {
    try {
      $c = Get-CimInstance -Filter "IDProcess=$($p.Id)" -ClassName Win32_PerfFormattedData_PerfProc_Process -ErrorAction SilentlyContinue
      if ($c) { $v = [double]$c.WorkingSetPrivate/1MB; if ($v -gt $pw) { $pw = $v }; $lastPw = $v }
      $p.Refresh(); $w = $p.WorkingSet64/1MB; if ($w -gt $tw) { $tw = $w }
    } catch {}
    Start-Sleep -Milliseconds 250
  }
  try { if (-not $p.HasExited) { $p.Kill() } } catch {}
  [ordered]@{ peakPrivate=[math]::Round($pw,0); steadyPrivate=[math]::Round($lastPw,0); peakTotal=[math]::Round($tw,0) }
}
$r = [ordered]@{}
$r['idle']   = M '' 8
$r['1080p']  = M 'D:\Pocs\MatrixPlayer\_epwork\1080_test.mp4' 14
$r['4k']     = M 'D:\Pocs\MatrixPlayer\_epwork\4k_test.mp4' 14
$r | ConvertTo-Json -Compress | Out-File -FilePath "D:\Pocs\MatrixPlayer\_epwork\ab_$tag.json" -Encoding utf8
Write-Host "AB_DONE_$tag"
