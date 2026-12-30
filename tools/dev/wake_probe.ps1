# 锁屏并关显示器后的唤醒实测（wake_probe.cpp），约 4 分钟：会锁屏、关几次显示器，结束后自己输密码解锁。
# 不改任何系统设置：只建一个一次性的计划任务（让程序以 SYSTEM 身份跑，和推流进程一样），跑完就删。
# 先编：g++ -std=c++20 -O2 -static tools/dev/wake_probe.cpp -o build/wake/wake_probe.exe -ld3d11 -ldxgi -lpowrprof -lwtsapi32 -lole32 -luuid
$ErrorActionPreference = "Stop"
$root = Split-Path (Split-Path $PSScriptRoot)
$exe = Join-Path $root "build\wake\wake_probe.exe"
$log = Join-Path $root "build\wake\wake.txt"
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole("Administrators")
if (-not $admin) {
  Start-Process powershell -Verb RunAs -ArgumentList "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$PSCommandPath`""
  return
}
$name = "MeridianDeskWakeProbe"
$action = New-ScheduledTaskAction -Execute $exe -Argument "--session `"$log`""
$limits = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Minutes 7)
Register-ScheduledTask -TaskName $name -Action $action -Settings $limits -User "SYSTEM" -RunLevel Highest -Force | Out-Null
try {
  Start-ScheduledTask -TaskName $name
  Start-Sleep -Seconds 2
  rundll32.exe user32.dll,LockWorkStation
  for ($i = 0; $i -lt 340; $i++) {
    Start-Sleep -Seconds 1
    if ((Get-ScheduledTask -TaskName $name).State -ne "Running") { break }
  }
} finally {
  Unregister-ScheduledTask -TaskName $name -Confirm:$false
}
