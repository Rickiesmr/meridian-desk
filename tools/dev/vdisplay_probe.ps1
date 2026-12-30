# R-048 实测：用安装包同一份代码装虚拟显示器驱动，临时加一块屏幕截几秒，再把屏幕、驱动、设置全部撤掉。
# 用法（自己会要管理员权限）：powershell -ExecutionPolicy Bypass -File tools\dev\vdisplay_probe.ps1
# 加 -Unplug：改成等你拔掉显示器的线（90 秒内），看没有显示器时能不能自己加上；听到“嘀”两声就可以插回去。
# 日志在 build\vdisplay\probe.log，只有屏幕名、尺寸、帧数和亮度，没有画面。
param([switch]$Unplug)
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$out = "$root\build\vdisplay"
if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole('Administrators')) {
    Start-Process powershell -Verb RunAs -Wait -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" $(if ($Unplug) { '-Unplug' })"
    Get-Content "$out\probe.log" -Encoding utf8
    return
}
[Console]::OutputEncoding = [Text.Encoding]::UTF8
$log = "$out\probe.log"
$folder = "$env:ProgramFiles\Meridian Desk vdisplay test"
function Get-Trusted { @(Get-ChildItem Cert:\LocalMachine\TrustedPublisher | Where-Object Thumbprint -eq '3CF8CF26D8BA266C3A483AB7D26D4A818E317D76').Count }
function Get-Drivers { @(Get-ChildItem "$env:windir\System32\DriverStore\FileRepository" -Directory -Filter 'mttvdd.inf_*').Count }
& {
    "开始 $(Get-Date -Format s) 受信任发布者 $(Get-Trusted) 驱动库 $(Get-Drivers)"
    New-Item -ItemType Directory -Force $folder | Out-Null
    Copy-Item "$root\build\vdd\MttVDD.*", "$root\packaging\win\vdisplay\vdd_settings.xml" $folder
    try {
        & "$out\vdisplay_setup.exe" install $folder
        "装好以后 受信任发布者 $(Get-Trusted) 驱动库 $(Get-Drivers)"
        if ($Unplug) {
            # 屏幕黑着看不到字，截完用声音提醒
            & "$out\vdisplay_probe.exe" wait | ForEach-Object { $_; if ($_ -match '真画面|没加上|没起来') { [Console]::Beep(1000, 400); [Console]::Beep(1000, 400) } }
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
} | Out-File $log -Encoding utf8
