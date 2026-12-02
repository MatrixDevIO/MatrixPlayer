$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class W2 {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(int f, int dx, int dy, int d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
$proc = Start-Process "d:\Pocs\MatrixPlayer\build\MatrixPlayer.exe" -PassThru
Start-Sleep -Seconds 4
$proc.Refresh()
$h = $proc.MainWindowHandle
$sh = New-Object -ComObject WScript.Shell
$sh.AppActivate($proc.Id) | Out-Null
Start-Sleep -Milliseconds 600
[W2]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
$r = New-Object W2+RECT
[W2]::GetWindowRect($h, [ref]$r) | Out-Null
$w = $r.R - $r.L; $ht = $r.B - $r.T
Write-Output "WIN=$($r.L),$($r.T) ${w}x${ht} FG=$([W2]::GetForegroundWindow() -eq $h)"

function Shot($path) {
  $bmp = New-Object System.Drawing.Bitmap($w, $ht)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
  $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
}

# 点击浮动折叠手柄中心（面板左边界）
$cx = $r.L + $w - 320
$cy = $r.T + [int]($ht / 2)
[W2]::SetCursorPos($cx, $cy) | Out-Null
Start-Sleep -Milliseconds 300
[W2]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero)
[W2]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
Start-Sleep -Milliseconds 900
[W2]::SetCursorPos($r.L + [int]($w / 2), $r.T + [int]($ht / 2)) | Out-Null
Start-Sleep -Milliseconds 400
Shot "d:\Pocs\MatrixPlayer\screenshots\_verify_collapsed.png"
Write-Output "FG_AFTER=$([W2]::GetForegroundWindow() -eq $h)"
Stop-Process -Id $proc.Id -Force
