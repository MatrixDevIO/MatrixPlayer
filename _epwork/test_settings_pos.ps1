$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
Add-Type -AssemblyName System.Windows.Forms
Add-Type @'
using System;
using System.Runtime.InteropServices;
public class U {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint d, IntPtr e);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
'@
[U]::SetProcessDPIAware() | Out-Null
$cBo=[char]0x64AD; $cShe=[char]0x8BBE
Get-Process MatrixPlayer -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 1
$exe='D:\Pocs\MatrixPlayer\build\Release\MatrixPlayer.exe'
$video='D:\Pocs\MatrixPlayer\_epwork\1080_test.mp4'
$p=Start-Process -FilePath $exe -ArgumentList ('"'+$video+'"') -PassThru
Start-Sleep -Seconds 9
$p.Refresh(); $h=$p.MainWindowHandle
[U]::ShowWindow($h,5) | Out-Null
[U]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 1200
$r=New-Object U+RECT
[U]::GetWindowRect($h,[ref]$r) | Out-Null
Write-Output ('MAINWINDOW top={0} left={1} w={2} h={3}' -f $r.Top,$r.Left,($r.Right-$r.Left),($r.Bottom-$r.Top))
$cx=$r.Left+480; $cy=$r.Top+380
[U]::SetCursorPos($cx,$cy) | Out-Null
Start-Sleep -Milliseconds 400
[U]::mouse_event(0x0008,0,0,0,[IntPtr]::Zero)
Start-Sleep -Milliseconds 120
[U]::mouse_event(0x0010,0,0,0,[IntPtr]::Zero)
Start-Sleep -Milliseconds 1500
$root=[System.Windows.Automation.AutomationElement]::RootElement
$mc=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty,[System.Windows.Automation.ControlType]::MenuItem)
$items=$root.FindAll([System.Windows.Automation.TreeScope]::Descendants,$mc)
$target=$null
foreach($it in $items){ $n=$it.Current.Name; if($n.StartsWith($cBo) -and $n.Contains($cShe)){ $target=$it; break } }
if($target -eq $null){ Write-Output 'TARGET_NOT_FOUND'; Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue; exit 1 }
Write-Output ('TARGET=' + $target.Current.Name)
$target.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
Start-Sleep -Milliseconds 1800
$wins=$root.FindAll([System.Windows.Automation.TreeScope]::Children,[System.Windows.Automation.Condition]::TrueCondition)
foreach($w in $wins){ $nm=$w.Current.Name; $rt=$w.Current.BoundingRectangle; if([int]$rt.Height -gt 150){ Write-Output ('WINDOW name=' + $nm + ' top=' + [int]$rt.Top + ' left=' + [int]$rt.Left + ' w=' + [int]$rt.Width + ' h=' + [int]$rt.Height) } }
$wa=[System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
Write-Output ('WORKAREA top=' + $wa.Top + ' left=' + $wa.Left + ' w=' + $wa.Width + ' h=' + $wa.Height)
Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
Write-Output 'DONE'