$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class W {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
}
"@
function DumpButtons($h,[string]$tag){
  $root=[System.Windows.Automation.AutomationElement]::FromHandle($h)
  $cond=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty,[System.Windows.Automation.ControlType]::Button)
  $all=$root.FindAll([System.Windows.Automation.TreeScope]::Descendants,$cond)
  Write-Output ("[{0}] BUTTON_COUNT={1}" -f $tag,$all.Count)
  for($i=0;$i -lt $all.Count;$i++){
    $e=$all.Item($i)
    $r=$e.Current.BoundingRectangle
    $n=$e.Current.Name
    Write-Output ("  {0}|name='{1}'|{2},{3} {4}x{5}" -f $i,$n,[int]$r.X,[int]$r.Y,[int]$r.Width,[int]$r.Height)
  }
}
Get-Process MatrixPlayer -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 1
$exe='D:\Pocs\MatrixPlayer\build\Release\MatrixPlayer.exe'
$video='D:\Pocs\MatrixPlayer\_epwork\1080_test.mp4'
$p=Start-Process -FilePath $exe -ArgumentList ('"'+$video+'"') -PassThru
Start-Sleep -Seconds 9
$p.Refresh(); $h=$p.MainWindowHandle
[W]::ShowWindow($h,5) | Out-Null
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 1200
DumpButtons $h 'NORMAL'
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
[System.Windows.Forms.SendKeys]::SendWait('^+m')
Start-Sleep -Milliseconds 1800
DumpButtons $h 'BORDERLESS'
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
[System.Windows.Forms.SendKeys]::SendWait('{ESC}')
Start-Sleep -Milliseconds 1800
DumpButtons $h 'AFTER_ESC'
Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
Write-Output 'DONE'
