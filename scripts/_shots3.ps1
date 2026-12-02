$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class PW {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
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

Set-ItemProperty -Path "$reg\playlist" -Name files -Value @("") -Type MultiString
Set-ItemProperty -Path "$reg\playlist" -Name current -Value 0 -Type DWord
Set-ItemProperty -Path "$reg\playlist" -Name lastFile -Value "" -Type String
Set-ItemProperty -Path "$reg\ui" -Name playlistCollapsed -Value "false" -Type String
Set-ItemProperty -Path "$reg\ui" -Name playlistVisible -Value "true" -Type String

function ShotPW($h, $name) {
  $r = New-Object PW+RECT
  [PW]::GetWindowRect($h, [ref]$r) | Out-Null
  $w = $r.R-$r.L; $ht = $r.B-$r.T
  $bmp = New-Object System.Drawing.Bitmap($w,$ht)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $hdc = $g.GetHdc()
  [PW]::PrintWindow($h, $hdc, 2) | Out-Null
  $g.ReleaseHdc($hdc)
  $bmp.Save("$dir\$name",[System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
  Write-Output "SHOT $name ${w}x${ht}"
}

$p = Start-Process $exe -PassThru
Start-Sleep -Seconds 6
$p.Refresh(); $h = $p.MainWindowHandle
[PW]::SetWindowPos($h,[IntPtr](-1),0,0,0,0,3)|Out-Null
[PW]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 800
$r = New-Object PW+RECT
[PW]::GetWindowRect($h,[ref]$r)|Out-Null
[PW]::SetCursorPos($r.L+500,$r.T+300)|Out-Null
Start-Sleep -Milliseconds 1200
ShotPW $h "main.png"

# 点击“打开视频”按钮
[PW]::SetForegroundWindow($h) | Out-Null
[PW]::SetCursorPos($r.L+480,$r.T+534)|Out-Null
Start-Sleep -Milliseconds 400
[PW]::mouse_event(0x0002,0,0,0,[UIntPtr]::Zero)
[PW]::mouse_event(0x0004,0,0,0,[UIntPtr]::Zero)
Start-Sleep -Milliseconds 1800
$dlg = [PW]::GetForegroundWindow()
if ($dlg -eq $h) { Write-Output "DIALOG_NOT_OPEN"; ShotPW $h "open-file.png" }
else { ShotPW $dlg "open-file.png" }
Stop-Process -Id $p.Id -Force
