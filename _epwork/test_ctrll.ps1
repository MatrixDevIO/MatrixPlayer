$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class W {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
}
"@
function DescCount($h){
  $root=[System.Windows.Automation.AutomationElement]::FromHandle($h)
  $all=$root.FindAll([System.Windows.Automation.TreeScope]::Descendants,[System.Windows.Automation.Condition]::TrueCondition)
  return $all.Count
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
Start-Sleep -Milliseconds 1000
Write-Output ("DESC_NORMAL_BEFORE_CTRLL={0}" -f (DescCount $h))
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
[System.Windows.Forms.SendKeys]::SendWait('^+m')
Start-Sleep -Milliseconds 1800
Write-Output ("DESC_BORDERLESS_BEFORE_CTRLL={0}" -f (DescCount $h))
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
[System.Windows.Forms.SendKeys]::SendWait('^l')
Start-Sleep -Milliseconds 1500
Write-Output ("DESC_BORDERLESS_AFTER_CTRLL={0}" -f (DescCount $h))
Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
Write-Output 'DONE'
