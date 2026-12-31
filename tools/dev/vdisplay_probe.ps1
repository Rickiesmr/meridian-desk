# R-048 实测：用安装包同一份代码装虚拟显示器驱动，临时加一块屏幕截几秒，再把屏幕、驱动、设置全部撤掉。
# 用法（自己会要管理员权限）：powershell -ExecutionPolicy Bypass -File tools\dev\vdisplay_probe.ps1
# 加 -Unplug：改成等你关掉显示器或拔掉它的线（90 秒内），看没有显示器时能不能自己加上；听到“嘀”两声就打开，看能不能自己撤掉换回来。
# 加 -Cleanup：只清理。跑到一半窗口被关掉时，驱动、测试文件夹、注册表会留下，用它撤掉（再跑一次完整的也会撤）。
# 日志在 build\vdisplay\probe.log，只有屏幕名、尺寸、帧数和亮度，没有画面。
param([switch]$Unplug, [switch]$Cleanup)
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$out = "$root\build\vdisplay"
if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole('Administrators')) {
    Start-Process powershell -Verb RunAs -Wait -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" $(if ($Unplug) { '-Unplug' }) $(if ($Cleanup) { '-Cleanup' })"
    Get-Content "$out\probe.log" -Encoding utf8
    return
}
[Console]::OutputEncoding = [Text.Encoding]::UTF8
$log = "$out\probe.log"
$folder = "$env:ProgramFiles\Meridian Desk vdisplay test"
function Get-Trusted { @(Get-ChildItem Cert:\LocalMachine\TrustedPublisher | Where-Object Thumbprint -eq '3CF8CF26D8BA266C3A483AB7D26D4A818E317D76').Count }
function Get-Drivers { @(Get-ChildItem "$env:windir\System32\DriverStore\FileRepository" -Directory -Filter 'mttvdd.inf_*').Count }
# 窗口里也要有字：第一版只写日志，用户看到空窗口以为坏了，中途关掉，清理没做完（2026-12-30）
function Show-Step($text) { Write-Host "`n  $text`n" -ForegroundColor Yellow }
$Host.UI.RawUI.WindowTitle = 'Meridian Desk 虚拟显示器实测（请不要关这个窗口）'
Show-Step $(if ($Cleanup) { '正在清理上次留下的东西……' } else { '正在装测试驱动，几秒钟。请不要关这个窗口。' })
& {
    "开始 $(Get-Date -Format s) 受信任发布者 $(Get-Trusted) 驱动库 $(Get-Drivers)"
    New-Item -ItemType Directory -Force $folder | Out-Null
    Copy-Item "$root\build\vdd\MttVDD.*", "$root\packaging\win\vdisplay\vdd_settings.xml" $folder
    try {
        if ($Cleanup) { return }  # 直接去 finally 里清理
        & "$out\vdisplay_setup.exe" install $folder
        "装好以后 受信任发布者 $(Get-Trusted) 驱动库 $(Get-Drivers)"
        if ($Unplug) {
            Show-Step '现在按显示器的电源键关掉它（或拔掉信号线），90 秒内都可以。'
            Show-Step '屏幕会黑，正常。听到“嘀嘀”两声，或者等 30 秒，就再打开（插回去）。'
            [Console]::Beep(700, 300)
            # 屏幕黑着看不到字，截完用声音提醒
            & "$out\vdisplay_probe.exe" wait | ForEach-Object { $_; if ($_ -match '可以打开显示器了|RESULT 显示器一直在') { [Console]::Beep(1000, 400); [Console]::Beep(1000, 400) } }
        } else {
            & "$out\vdisplay_probe.exe" 5
            "第二次"
            & "$out\vdisplay_probe.exe" 2
        }
    } finally {
        & "$out\vdisplay_setup.exe" remove
        Remove-Item -LiteralPath $folder -Recurse -Force -Confirm:$false
        "撤掉以后 受信任发布者 $(Get-Trusted) 驱动库 $(Get-Drivers) 注册表 $((Get-ItemProperty 'HKLM:\SOFTWARE\MikeTheTech\VirtualDisplayDriver' -ErrorAction SilentlyContinue).VDDPATH)"
    }
} | ForEach-Object { Write-Host $_; $_ } | Out-File $log -Encoding utf8
Show-Step '做完了，都已清理，窗口 5 秒后自己关。'
Start-Sleep 5
