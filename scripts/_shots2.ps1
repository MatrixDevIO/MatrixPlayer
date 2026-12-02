$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class S5 {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(int f, int dx, int dy, int d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
$exe = "d:\Pocs\MatrixPlayer\build\MatrixPlayer.exe"
$dir = "d:\Pocs\MatrixPlayer\screenshots"
$reg = "HKCU:\Software\MatrixPlayer\MatrixPlayer"
$sh = New-Object -ComObject WScript.Shell

function Ui($collapsed) {
  Set-ItemProperty -Path "$reg\ui" -Name playlistCollapsed -Value $collapsed -Type String
  Set-ItemProperty -Path "$reg\ui" -Name playlistVisible -Value "true" -Type String
}
function Files30() {
  if (!(Test-Path "$reg\playlist")) { New-Item -Path "$reg\playlist" | Out-Null }
  $f = Get-ChildItem "D:\BaiduNetdiskDownload\*.mp4" | Select-Object -First 30 | ForEach-Object { $_.FullName.Replace('\','/') }
  Set-ItemProperty -Path "$reg\playlist" -Name files -Value $f -Type MultiString
  Set-ItemProperty -Path "$reg\playlist" -Name loop -Value 0 -Type DWord
  Set-ItemProperty -Path "$reg\playlist" -Name current -Value 0 -Type DWord
  Set-ItemProperty -Path "$reg\playlist" -Name lastFile -Value $f[0] -Type String
  return $f[0]
}
function Cap($h, $name) {
  $r = New-Object S5+RECT
  [S5]::GetWindowRect($h, [ref]$r) | Out-Null
  $w = $r.R-$r.L; $ht = $r.B-$r.T
  $bmp = New-Object System.Drawing.Bitmap($w,$ht)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.L,$r.T,0,0,$bmp.Size)
  $bmp.Save("$dir\$name",[System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
  Write-Output "SHOT $name ${w}x${ht} at $($r.L),$($r.T)"
}

Files30 | Out-Null
Ui "false"

# 播放中
Write-Host "EXE=$exe exists=$(Test-Path $exe)"
$p = Start-Process -FilePath $exe -PassThru
Write-Host "PROC_NULL=$($null -eq $p)"
Start-Sleep -Seconds 5
$p.Refresh(); $h = $p.MainWindowHandle
[S5]::SetWindowPos($h,[IntPtr](-1),0,0,0,0,3)|Out-Null
$sh.AppActivate($p.Id) | Out-Null
Start-Sleep -Milliseconds 800
[S5]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 500
$r = New-Object S5+RECT
[S5]::GetWindowRect($h,[ref]$r)|Out-Null
Write-Output "FOCUS=$([S5]::GetForegroundWindow() -eq $h) RECT=$($r.L),$($r.T),$($r.R),$($r.B)"
$cx = $r.R - 320 + 220
$cy = $r.T + 126
[S5]::SetCursorPos($cx,$cy)|Out-Null
Start-Sleep -Milliseconds 500
[S5]::mouse_event(0x0002,0,0,0,[UIntPtr]::Zero)
[S5]::mouse_event(0x0004,0,0,0,[UIntPtr]::Zero)
Start-Sleep -Milliseconds 120
[S5]::mouse_event(0x0002,0,0,0,[UIntPtr]::Zero)
[S5]::mouse_event(0x0004,0,0,0,[UIntPtr]::Zero)
Start-Sleep -Seconds 6
[S5]::SetCursorPos($r.L+300,$r.T+300)|Out-Null
Start-Sleep -Milliseconds 700
Cap $h "playing.png"

# 全屏
[S5]::SetForegroundWindow($h) | Out-Null
$sh.SendKeys("f")
Start-Sleep -Milliseconds 2200
[S5]::SetCursorPos(960,1030)|Out-Null
Start-Sleep -Milliseconds 500
Cap $h "fullscreen.png"
$sh.SendKeys("{ESC}")
Start-Sleep -Milliseconds 1200

# 打开文件对话框
[S5]::SetForegroundWindow($h) | Out-Null
$sh.SendKeys("^o")
Start-Sleep -Milliseconds 1600
$dlg = [S5]::GetForegroundWindow()
Cap $dlg "open-file.png"
$sh.SendKeys("{ESC}")
Start-Sleep -Milliseconds 500
Stop-Process -Id $p.Id -Force
Start-Sleep -Milliseconds 1200
Write-Host "AFTER_KILL1=$( @(Get-Process MatrixPlayer -ErrorAction SilentlyContinue).Count )"

# 折叠态
Ui "true"
Write-Host "COLLAPSED_SET=$((Get-ItemProperty -Path "$reg\ui").playlistCollapsed)"
$p2 = Start-Process $exe -PassThru
Start-Sleep -Seconds 5
Write-Host "COLLAPSED_NOW=$((Get-ItemProperty -Path "$reg\ui").playlistCollapsed)"
Write-Host "PROCS=$( @(Get-Process MatrixPlayer -ErrorAction SilentlyContinue | ForEach-Object { $_.Id }) -join ',' ) p2=$($p2.Id)"
$p2.Refresh(); $h2 = $p2.MainWindowHandle
[S5]::SetWindowPos($h2,[IntPtr](-1),0,0,0,0,3)|Out-Null
$sh.AppActivate($p2.Id) | Out-Null
Start-Sleep -Milliseconds 800
$r2 = New-Object S5+RECT
[S5]::GetWindowRect($h2,[ref]$r2)|Out-Null
[S5]::SetCursorPos($r2.L+[int](($r2.R-$r2.L)/2),$r2.T+[int](($r2.B-$r2.T)/2))|Out-Null
Start-Sleep -Milliseconds 900
Cap $h2 "playlist-collapsed.png"
Stop-Process -Id $p2.Id -Force
Start-Sleep -Milliseconds 1200
Write-Host "AFTER_KILL2=$( @(Get-Process MatrixPlayer -ErrorAction SilentlyContinue).Count )"

# 空列表
Remove-Item -Path "$reg\playlist" -Recurse -Force
Write-Output "PLAYLIST_KEY_EXISTS=$(Test-Path "$reg\playlist")"
Ui "false"
$p3 = Start-Process $exe -PassThru
Start-Sleep -Seconds 5
$p3.Refresh(); $h3 = $p3.MainWindowHandle
[S5]::SetWindowPos($h3,[IntPtr](-1),0,0,0,0,3)|Out-Null
$sh.AppActivate($p3.Id) | Out-Null
Start-Sleep -Milliseconds 800
$r3 = New-Object S5+RECT
[S5]::GetWindowRect($h3,[ref]$r3)|Out-Null
[S5]::SetCursorPos($r3.L+[int](($r3.R-$r3.L)/2),$r3.T+[int](($r3.B-$r3.T)/2))|Out-Null
Start-Sleep -Milliseconds 900
Cap $h3 "main.png"
Stop-Process -Id $p3.Id -Force

Files30 | Out-Null
Write-Output "DONE"
