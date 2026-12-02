$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class D1 {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(int f, int dx, int dy, int d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
$base = "HKCU:\Software\MatrixPlayer\MatrixPlayer\ui"
Set-ItemProperty -Path $base -Name playlistCollapsed -Value "true" -Type String
$p = Start-Process "d:\Pocs\MatrixPlayer\build\MatrixPlayer.exe" -PassThru
Start-Sleep -Seconds 5
$p.Refresh()
$h = $p.MainWindowHandle
$sb = New-Object System.Text.StringBuilder 256
[D1]::GetWindowText($h, $sb, 256) | Out-Null
$r = New-Object D1+RECT
[D1]::GetWindowRect($h, [ref]$r) | Out-Null
Write-Output "PID=$($p.Id) HWND=$h TITLE=$($sb.ToString()) RECT=$($r.L),$($r.T),$($r.R),$($r.B)"
[D1]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 3) | Out-Null
Start-Sleep -Milliseconds 800
$w = $r.R-$r.L; $ht = $r.B-$r.T
$bmp = New-Object System.Drawing.Bitmap($w,$ht)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($r.L,$r.T,0,0,$bmp.Size)
$bmp.Save("d:\Pocs\MatrixPlayer\screenshots\_diag1.png",[System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose();$bmp.Dispose()
Start-Sleep -Seconds 2
[System.IO.File]::WriteAllText("d:\Pocs\MatrixPlayer\screenshots\_diag_check.txt", "collapsed=" + (Get-ItemProperty -Path $base).playlistCollapsed)
Stop-Process -Id $p.Id -Force
