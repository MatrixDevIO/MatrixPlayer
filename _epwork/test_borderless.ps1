$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class W {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
"@
$shots='D:\Pocs\MatrixPlayer\_epwork\shots'
New-Item -ItemType Directory -Force -Path $shots | Out-Null
function Shot([string]$name,[int]$x,[int]$y,[int]$w,[int]$h){
  $bmp=New-Object System.Drawing.Bitmap($w,$h)
  $g=[System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($x,$y,0,0,(New-Object System.Drawing.Size($w,$h)))
  $bmp.Save((Join-Path $shots $name),[System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
}
Get-Process MatrixPlayer -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 1
$exe='D:\Pocs\MatrixPlayer\build\Release\MatrixPlayer.exe'
$video='D:\Pocs\MatrixPlayer\_epwork\1080_test.mp4'
$p=Start-Process -FilePath $exe -ArgumentList ('"'+$video+'"') -PassThru
Start-Sleep -Seconds 9
$p.Refresh()
$h=$p.MainWindowHandle
if($h -eq [IntPtr]::Zero){ Write-Output 'NO_WINDOW'; exit 1 }
[W]::ShowWindow($h,5) | Out-Null
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 800
$r=New-Object W+RECT
[W]::GetWindowRect($h,[ref]$r) | Out-Null
$w=$r.Right-$r.Left; $ht=$r.Bottom-$r.Top
Write-Output ("RECT_NORMAL {0}x{1} @{2},{3}" -f $w,$ht,$r.Left,$r.Top)
# 把鼠标移到窗口底部，让控制栏浮现
$cx=[int](($r.Left+$r.Right)/2); $cy=[int]($r.Bottom-45)
[System.Windows.Forms.Cursor]::Position=New-Object System.Drawing.Point($cx,$cy)
Start-Sleep -Milliseconds 900
Shot 'bb_normal.png' $r.Left ([int]($r.Bottom-110)) $w 110
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
[System.Windows.Forms.SendKeys]::SendWait('^+m')
Start-Sleep -Milliseconds 1500
[W]::GetWindowRect($h,[ref]$r) | Out-Null
$w2=$r.Right-$r.Left; $ht2=$r.Bottom-$r.Top
Write-Output ("RECT_BORDERLESS {0}x{1} @{2},{3}" -f $w2,$ht2,$r.Left,$r.Top)
$cx=[int](($r.Left+$r.Right)/2); $cy=[int]($r.Bottom-45)
[System.Windows.Forms.Cursor]::Position=New-Object System.Drawing.Point($cx,$cy)
Start-Sleep -Milliseconds 900
Shot 'bb_borderless.png' $r.Left ([int]($r.Bottom-110)) $w2 110
Shot 'bb_borderless_full.png' $r.Left $r.Top $w2 $ht2
# 无边框下按 Ctrl+L，应当没有任何反应
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
[System.Windows.Forms.SendKeys]::SendWait('^l')
Start-Sleep -Milliseconds 1200
[System.Windows.Forms.Cursor]::Position=New-Object System.Drawing.Point($cx,$cy)
Start-Sleep -Milliseconds 600
Shot 'bb_ctrl_l.png' $r.Left $r.Top $w2 $ht2
# Esc 退出无边框
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
[System.Windows.Forms.SendKeys]::SendWait('{ESC}')
Start-Sleep -Milliseconds 1500
[W]::GetWindowRect($h,[ref]$r) | Out-Null
$w3=$r.Right-$r.Left; $ht3=$r.Bottom-$r.Top
Write-Output ("RECT_AFTER_ESC {0}x{1} @{2},{3}" -f $w3,$ht3,$r.Left,$r.Top)
$cx=[int](($r.Left+$r.Right)/2); $cy=[int]($r.Bottom-45)
[System.Windows.Forms.Cursor]::Position=New-Object System.Drawing.Point($cx,$cy)
Start-Sleep -Milliseconds 900
Shot 'bb_after_esc.png' $r.Left ([int]($r.Bottom-110)) $w3 110
Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
Write-Output 'DONE'
