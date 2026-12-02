$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class Cap4 {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(int f, int dx, int dy, int d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
  [DllImport("user32.dll")] public static extern bool AttachThreadInput(uint a, uint b, bool attach);
  [DllImport("user32.dll")] public static extern void SwitchToThisWindow(IntPtr h, bool alt);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
$exe = "d:\Pocs\MatrixPlayer\build\MatrixPlayer.exe"
$shotDir = "d:\Pocs\MatrixPlayer\screenshots"
$psBase = "HKCU:\Software\MatrixPlayer\MatrixPlayer"
$sh = New-Object -ComObject WScript.Shell

function Set-Ui($collapsed) {
  if (!(Test-Path "$psBase\ui")) { New-Item -Path "$psBase\ui" | Out-Null }
  Set-ItemProperty -Path "$psBase\ui" -Name playlistCollapsed -Value $collapsed -Type String
  Set-ItemProperty -Path "$psBase\ui" -Name playlistVisible -Value "true" -Type String
}
function Set-Playlist() {
  if (!(Test-Path "$psBase\playlist")) { New-Item -Path "$psBase\playlist" | Out-Null }
  $files = Get-ChildItem "D:\BaiduNetdiskDownload\*.mp4" | Select-Object -First 30 | ForEach-Object { $_.FullName.Replace('\','/') }
  if ($files.Count -lt 1) { throw "no media files found" }
  Set-ItemProperty -Path "$psBase\playlist" -Name files -Value $files -Type MultiString
  Set-ItemProperty -Path "$psBase\playlist" -Name loop -Value 0 -Type DWord
  Set-ItemProperty -Path "$psBase\playlist" -Name current -Value 0 -Type DWord
  Set-ItemProperty -Path "$psBase\playlist" -Name lastFile -Value $files[0] -Type String
  Write-Output "PLAYLIST_ITEMS=$($files.Count) first=$($files[0])"
}
function Get-Rect($h) {
  $r = New-Object Cap4+RECT
  [Cap4]::GetWindowRect($h, [ref]$r) | Out-Null
  return $r
}
function Shot($h, $path) {
  $r = Get-Rect $h
  $w = $r.R - $r.L; $ht = $r.B - $r.T
  $bmp = New-Object System.Drawing.Bitmap($w, $ht)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
  $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
  Write-Output "SHOT $path ${w}x${ht} at $($r.L),$($r.T)"
}
function ForceFocus($h) {
  [Cap4]::ShowWindow($h, 9) | Out-Null
  [Cap4]::SwitchToThisWindow($h, $true)
  $fg = [Cap4]::GetForegroundWindow()
  $pidFg = 0
  $tidFg = [Cap4]::GetWindowThreadProcessId($fg, [ref]$pidFg)
  $cur = [Cap4]::GetCurrentThreadId()
  [Cap4]::AttachThreadInput($cur, $tidFg, $true) | Out-Null
  [Cap4]::BringWindowToTop($h) | Out-Null
  [Cap4]::SetForegroundWindow($h) | Out-Null
  [Cap4]::AttachThreadInput($cur, $tidFg, $false) | Out-Null
  Start-Sleep -Milliseconds 500
}
function Launch() {
  $p = Start-Process $exe -PassThru
  Start-Sleep -Seconds 5
  $p.Refresh()
  $h = $p.MainWindowHandle
  [Cap4]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 3) | Out-Null
  $sh.AppActivate($p.Id) | Out-Null
  Start-Sleep -Milliseconds 400
  ForceFocus $h
  Write-Host "FOCUSED=$([Cap4]::GetForegroundWindow() -eq $h)"
  return @{ Proc = $p; Handle = $h }
}
function Kill($p) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue; Start-Sleep -Milliseconds 800 }

Set-Playlist
Set-Ui "false"
$a = Launch
$r = Get-Rect $a.Handle
[Cap4]::SetCursorPos($r.L + [int](($r.R-$r.L)/2), $r.T + [int](($r.B-$r.T)/2)) | Out-Null
Start-Sleep -Milliseconds 800
Shot $a.Handle "$shotDir\playlist.png"

# 双击第一行
$cx = $r.R - 320 + 220
$cy = $r.T + 126
ForceFocus $a.Handle
Write-Host "PRE_CLICK_FOCUSED=$([Cap4]::GetForegroundWindow() -eq $a.Handle)"
[Cap4]::SetCursorPos($cx, $cy) | Out-Null
Start-Sleep -Milliseconds 300
[Cap4]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero)
[Cap4]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
Start-Sleep -Milliseconds 90
[Cap4]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero)
[Cap4]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
Start-Sleep -Seconds 6
[Cap4]::SetCursorPos($r.L + 300, $r.T + 300) | Out-Null
Start-Sleep -Milliseconds 600
Shot $a.Handle "$shotDir\playing.png"

# 全屏
ForceFocus $a.Handle
$sh.SendKeys("f")
Start-Sleep -Milliseconds 2200
$r = Get-Rect $a.Handle
[Cap4]::SetCursorPos(960, 1030) | Out-Null
Start-Sleep -Milliseconds 400
Shot $a.Handle "$shotDir\fullscreen.png"
Kill $a.Proc

# 折叠态
Set-Ui "true"
$b = Launch
$r = Get-Rect $b.Handle
[Cap4]::SetCursorPos($r.L + [int](($r.R-$r.L)/2), $r.T + [int](($r.B-$r.T)/2)) | Out-Null
Start-Sleep -Milliseconds 900
Shot $b.Handle "$shotDir\playlist-collapsed.png"

# 打开文件对话框
ForceFocus $b.Handle
$sh.SendKeys("^o")
Start-Sleep -Milliseconds 1600
$dlg = [Cap4]::GetForegroundWindow()
Shot $dlg "$shotDir\open-file.png"
$sh.SendKeys("{ESC}")
Start-Sleep -Milliseconds 500
Kill $b.Proc

# 空列表
Remove-Item -Path "$psBase\playlist" -Recurse -Force -ErrorAction SilentlyContinue
Set-Ui "false"
$c = Launch
$r = Get-Rect $c.Handle
[Cap4]::SetCursorPos($r.L + [int](($r.R-$r.L)/2), $r.T + [int](($r.B-$r.T)/2)) | Out-Null
Start-Sleep -Milliseconds 800
Shot $c.Handle "$shotDir\main.png"
Kill $c.Proc

Set-Playlist
Write-Output "DONE"
