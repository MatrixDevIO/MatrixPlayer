$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class W4 {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(int f, int dx, int dy, int d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
reg add "HKCU\Software\MatrixPlayer\MatrixPlayer" /v "ui\playlistCollapsed" /t REG_SZ /d "false" /f | Out-Null
$proc = Start-Process "d:\Pocs\MatrixPlayer\build\MatrixPlayer.exe" -PassThru
Start-Sleep -Seconds 4
$proc.Refresh()
$h = $proc.MainWindowHandle
[W4]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 0x0001 -bor 0x0002) | Out-Null
Start-Sleep -Milliseconds 600
$r = New-Object W4+RECT
[W4]::GetWindowRect($h, [ref]$r) | Out-Null
$w = $r.R - $r.L; $ht = $r.B - $r.T
$cx = $r.L + $w - 320
$cy = $r.T + [int]($ht / 2)
[W4]::SetCursorPos($cx, $cy) | Out-Null
Start-Sleep -Milliseconds 400
[W4]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero)
[W4]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
Start-Sleep -Milliseconds 900
[W4]::SetCursorPos($r.L + [int]($w / 2), $r.T + [int]($ht / 2)) | Out-Null
Start-Sleep -Milliseconds 500
$bmp = New-Object System.Drawing.Bitmap($w, $ht)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
$bmp.Save("d:\Pocs\MatrixPlayer\screenshots\_verify_collapsed.png", [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $bmp.Dispose()
Write-Output "CLICK_AT=$cx,$cy WIN=$($r.L),$($r.T) ${w}x${ht} alive=$(-not $proc.HasExited)"
Stop-Process -Id $proc.Id -Force
