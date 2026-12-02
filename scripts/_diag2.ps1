$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class D2 {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(int f, int dx, int dy, int d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
$p = Start-Process "d:\Pocs\MatrixPlayer\build\MatrixPlayer.exe" -PassThru
Start-Sleep -Seconds 5
$p.Refresh(); $h = $p.MainWindowHandle
[D2]::SetWindowPos($h,[IntPtr](-1),0,0,0,0,3)|Out-Null
$sh = New-Object -ComObject WScript.Shell
$sh.AppActivate($p.Id) | Out-Null
Start-Sleep -Milliseconds 800
[D2]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 500
$r = New-Object D2+RECT
[D2]::GetWindowRect($h,[ref]$r)|Out-Null
$fg = [D2]::GetForegroundWindow()
Write-Output "FGMATCH=$($fg -eq $h) RECT=$($r.L),$($r.T),$($r.R),$($r.B)"
$cx = $r.R - 320 + 220
$cy = $r.T + 126
[D2]::SetCursorPos($cx,$cy)|Out-Null
Start-Sleep -Milliseconds 500
[D2]::mouse_event(0x0002,0,0,0,[UIntPtr]::Zero)
[D2]::mouse_event(0x0004,0,0,0,[UIntPtr]::Zero)
Start-Sleep -Milliseconds 120
[D2]::mouse_event(0x0002,0,0,0,[UIntPtr]::Zero)
[D2]::mouse_event(0x0004,0,0,0,[UIntPtr]::Zero)
Start-Sleep -Seconds 6
$sb = New-Object System.Text.StringBuilder 256
[D2]::GetWindowText($h,$sb,256)|Out-Null
Write-Output "TITLE_AFTER=$($sb.ToString())"
[D2]::SetCursorPos($r.L+300,$r.T+300)|Out-Null
Start-Sleep -Milliseconds 700
$w=$r.R-$r.L; $ht=$r.B-$r.T
$bmp=New-Object System.Drawing.Bitmap($w,$ht)
$g=[System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($r.L,$r.T,0,0,$bmp.Size)
$bmp.Save("d:\Pocs\MatrixPlayer\screenshots\_diag2.png",[System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose();$bmp.Dispose()
Stop-Process -Id $p.Id -Force
