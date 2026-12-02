$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class FS2 {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(int f, int dx, int dy, int d, UIntPtr e);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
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
$dir = "d:\Pocs\MatrixPlayer\screenshots"
$reg = "HKCU:\Software\MatrixPlayer\MatrixPlayer"

function Set-Playlist() {
  if (!(Test-Path "$reg\playlist")) { New-Item -Path "$reg\playlist" | Out-Null }
  $f = Get-ChildItem "D:\BaiduNetdiskDownload\*.mp4" | Select-Object -First 30 | ForEach-Object { $_.FullName.Replace('\','/') }
  Set-ItemProperty -Path "$reg\playlist" -Name files -Value $f -Type MultiString
  Set-ItemProperty -Path "$reg\playlist" -Name loop -Value 0 -Type DWord
  Set-ItemProperty -Path "$reg\playlist" -Name current -Value 0 -Type DWord
  Set-ItemProperty -Path "$reg\playlist" -Name lastFile -Value $f[0] -Type String
}
function Clear-Playlist() {
  Set-ItemProperty -Path "$reg\playlist" -Name files -Value @("") -Type MultiString
  Set-ItemProperty -Path "$reg\playlist" -Name current -Value 0 -Type DWord
  Set-ItemProperty -Path "$reg\playlist" -Name lastFile -Value "" -Type String
}
function Set-Ui($c) {
  Set-ItemProperty -Path "$reg\ui" -Name playlistCollapsed -Value $c -Type String
  Set-ItemProperty -Path "$reg\ui" -Name playlistVisible -Value "true" -Type String
}
function Force($h) {
  for ($i = 0; $i -lt 6; $i++) {
    [FS2]::ShowWindow($h, 9) | Out-Null
    [FS2]::SwitchToThisWindow($h, $true)
    $fg = [FS2]::GetForegroundWindow()
    $dummy = 0
    $tid = [FS2]::GetWindowThreadProcessId($fg, [ref]$dummy)
    $cur = [FS2]::GetCurrentThreadId()
    [FS2]::AttachThreadInput($cur, $tid, $true) | Out-Null
    [FS2]::BringWindowToTop($h) | Out-Null
    [FS2]::SetForegroundWindow($h) | Out-Null
    [FS2]::AttachThreadInput($cur, $tid, $false) | Out-Null
    Start-Sleep -Milliseconds 400
    if ([FS2]::GetForegroundWindow() -eq $h) { return $true }
  }
  return $false
}
function Rect($h) {
  $r = New-Object FS2+RECT
  [FS2]::GetWindowRect($h, [ref]$r) | Out-Null
  return $r
}
function Title($h) {
  $sb = New-Object System.Text.StringBuilder 256
  [FS2]::GetWindowText($h, $sb, 256) | Out-Null
  return $sb.ToString()
}
function Cap($h, $name) {
  $r = Rect $h
  $w = $r.R-$r.L; $ht = $r.B-$r.T
  $bmp = New-Object System.Drawing.Bitmap($w,$ht)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.L,$r.T,0,0,$bmp.Size)
  $bmp.Save("$dir\$name",[System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
  Write-Output "SHOT $name ${w}x${ht}"
}
function TapKey($vk) {
  [FS2]::keybd_event($vk, 0, 0, [UIntPtr]::Zero)
  Start-Sleep -Milliseconds 40
  [FS2]::keybd_event($vk, 0, 2, [UIntPtr]::Zero)
  Start-Sleep -Milliseconds 200
}
function Click($x, $y) {
  [FS2]::SetCursorPos($x, $y) | Out-Null
  Start-Sleep -Milliseconds 350
  [FS2]::mouse_event(0x0002,0,0,0,[UIntPtr]::Zero)
  [FS2]::mouse_event(0x0004,0,0,0,[UIntPtr]::Zero)
}
function DblClick($x, $y) {
  Click $x $y
  Start-Sleep -Milliseconds 350
  Click $x $y
  Start-Sleep -Milliseconds 60
  Click $x $y
}

Set-Playlist
Set-Ui "false"
$p = Start-Process $exe -PassThru
Start-Sleep -Seconds 5
$p.Refresh(); $h = $p.MainWindowHandle
[FS2]::SetWindowPos($h,[IntPtr](-1),0,0,0,0,3)|Out-Null
Write-Output "FOCUS1=$(Force $h)"
$r = Rect $h

# 播放
DblClick ($r.R-100) ($r.T+126)
Start-Sleep -Seconds 5
if ((Title $h) -eq "MatrixPlayer") {
  Write-Output "RETRY_PLAY"
  DblClick ($r.R-100) ($r.T+126)
  Start-Sleep -Seconds 5
}
Write-Output "TITLE=$(Title $h)"
[FS2]::SetCursorPos($r.L+300,$r.T+300)|Out-Null
Start-Sleep -Milliseconds 700
Cap $h "playing.png"

# 全屏
Force $h | Out-Null
TapKey 0x46
Start-Sleep -Milliseconds 2200
$r = Rect $h
[FS2]::SetCursorPos(960,1030)|Out-Null
Start-Sleep -Milliseconds 500
Cap $h "fullscreen.png"
TapKey 0x1B
Start-Sleep -Milliseconds 1400

# 折叠
$r = Rect $h
Force $h | Out-Null
Click ($r.R-320-15) ($r.T+[int](($r.B-$r.T)/2))
Start-Sleep -Milliseconds 900
Write-Output "COLLAPSED_REG=$((Get-ItemProperty -Path "$reg\ui").playlistCollapsed)"
[FS2]::SetCursorPos($r.L+300,$r.T+300)|Out-Null
Start-Sleep -Milliseconds 600
Cap $h "playlist-collapsed.png"

# 打开文件对话框 Ctrl+O
Force $h | Out-Null
[FS2]::keybd_event(0x11,0,0,[UIntPtr]::Zero)
TapKey 0x4F
[FS2]::keybd_event(0x11,0,2,[UIntPtr]::Zero)
Start-Sleep -Milliseconds 1600
$dlg = [FS2]::GetForegroundWindow()
Cap $dlg "open-file.png"
[FS2]::keybd_event(0x1B,0,0,[UIntPtr]::Zero)
[FS2]::keybd_event(0x1B,0,2,[UIntPtr]::Zero)
Start-Sleep -Milliseconds 500
Stop-Process -Id $p.Id -Force
Start-Sleep -Milliseconds 1200

# 空列表：置空文件列表
Clear-Playlist
Set-Ui "false"
$p2 = Start-Process $exe -PassThru
Start-Sleep -Seconds 5
$p2.Refresh(); $h2 = $p2.MainWindowHandle
[FS2]::SetWindowPos($h2,[IntPtr](-1),0,0,0,0,3)|Out-Null
Write-Output "FOCUS2=$(Force $h2)"
$r2 = Rect $h2
[FS2]::SetCursorPos($r2.L+[int](($r2.R-$r2.L)/2),$r2.T+[int](($r2.B-$r2.T)/2))|Out-Null
Start-Sleep -Milliseconds 800
Cap $h2 "main.png"
Stop-Process -Id $p2.Id -Force

Set-Playlist
Write-Output "DONE"
