param(
  [Parameter(Mandatory)][ValidateSet("names", "invoke", "fill", "keys", "close")][string]$Action,
  [Parameter(Mandatory)][int[]]$ProcId,  # 可以给几个：主程序和它起的画面进程（specs/006）
  [string]$Title = "",   # 只在这个标题的顶层窗口里找；空 = 这个进程的所有窗口
  [string]$Name = "",    # invoke：按读屏名字找（支持 * 通配）；names：过滤
  [int]$Index = 0,       # fill：窗口里第几个输入框
  [string]$Value = ""    # fill：要填的字
)
# 开发用：按 Windows UI Automation 操作主界面（K-08b 内置 VNC 查看器的冒烟 tools/dev/vnc_smoke.py 用）。
# names 列出可见元素；invoke 按按钮 / 列表行；fill 往输入框填字（ValuePattern，屏幕锁着也能用）；
# keys 把窗口提到前台后发真的键鼠事件（Ctrl+C、Shift+1、Tab、中间点左键、滚轮下一格；屏幕锁着时发不出去）；close 关窗。
# 有中文，存成带 BOM 的 UTF-8（PowerShell 5.1 否则按 ANSI 读）。
$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [Text.Encoding]::UTF8  # 输出给 Python 按 UTF-8 读（默认是 GBK）
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$A = [System.Windows.Automation.AutomationElement]
$Scope = [System.Windows.Automation.TreeScope]

function Get-Windows {
  $all = foreach ($id in $ProcId) {
    $A::RootElement.FindAll($Scope::Children, (New-Object System.Windows.Automation.PropertyCondition($A::ProcessIdProperty, $id)))
  }
  if (-not $Title) { return $all }
  return $all | Where-Object { $_.Current.Name -eq $Title }
}

function Get-All {
  foreach ($w in Get-Windows) { $w.FindAll($Scope::Descendants, [System.Windows.Automation.Condition]::TrueCondition) }
}

switch ($Action) {
  "names" {
    foreach ($e in Get-All) {
      $n = $e.Current.Name
      if ($n -and (-not $Name -or $n -like $Name)) { "$($e.Current.ControlType.ProgrammaticName)`t$n" }
      elseif (-not $n -and $e.Current.HelpText) { "$($e.Current.ControlType.ProgrammaticName)`t(help) $($e.Current.HelpText)" }
    }
  }
  "invoke" {
    $e = Get-All | Where-Object { $_.Current.Name -like $Name -and $_.Current.IsEnabled } | Select-Object -First 1
    if (-not $e) { "not found: $Name"; exit 1 }
    $p = $null
    if ($e.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$p)) { $p.Invoke(); "invoked" } else { "no invoke: $Name"; exit 1 }
  }
  "fill" {
    $edits = @(Get-All | Where-Object { $_.Current.ControlType -eq [System.Windows.Automation.ControlType]::Edit })
    if ($edits.Count -le $Index) { "no edit #$Index"; exit 1 }
    $p = $null
    if ($edits[$Index].TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern, [ref]$p)) { $p.SetValue($Value); "filled #$Index name='$($edits[$Index].Current.Name)'" } else { exit 1 }
  }
  "close" {
    $w = Get-Windows | Select-Object -First 1
    $p = $null
    if ($w -and $w.TryGetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern, [ref]$p)) { $p.Close(); "closed" } else { exit 1 }
  }
  "keys" {
    Add-Type @"
using System; using System.Runtime.InteropServices; using System.Text;
public class OdKeys {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc f, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] public static extern void mouse_event(uint flags, int dx, int dy, int data, UIntPtr extra);
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  public struct R { public int L, T, Rt, B; }
  public static IntPtr Find(uint pid, string title) { IntPtr found = IntPtr.Zero;
    EnumWindows((h, x) => { uint p; GetWindowThreadProcessId(h, out p); var s = new StringBuilder(256); GetWindowText(h, s, 256);
      if (p == pid && s.ToString() == title) found = h; return true; }, IntPtr.Zero); return found; }
  public static void Key(byte vk, bool up) { keybd_event(vk, (byte)MapVirtualKey(vk, 0), up ? 2u : 0u, UIntPtr.Zero); }
}
"@
    [OdKeys]::SetProcessDPIAware() | Out-Null
    $h = [OdKeys]::Find($ProcId[0], $Title)
    if ($h -eq [IntPtr]::Zero) { "no window"; exit 1 }
    [OdKeys]::SetForegroundWindow($h) | Out-Null
    Start-Sleep -Milliseconds 400
    if ([OdKeys]::GetForegroundWindow() -ne $h) { "not foreground (screen locked?)"; exit 2 }
    [OdKeys]::Key(0x11, $false); [OdKeys]::Key(0x43, $false); [OdKeys]::Key(0x43, $true); [OdKeys]::Key(0x11, $true)   # Ctrl+C
    Start-Sleep -Milliseconds 200
    [OdKeys]::Key(0x10, $false); [OdKeys]::Key(0x31, $false); [OdKeys]::Key(0x31, $true); [OdKeys]::Key(0x10, $true)   # Shift+1
    Start-Sleep -Milliseconds 200
    [OdKeys]::Key(0x09, $false); [OdKeys]::Key(0x09, $true)                                                             # Tab
    Start-Sleep -Milliseconds 200
    $r = New-Object OdKeys+R; [OdKeys]::GetWindowRect($h, [ref]$r) | Out-Null
    [OdKeys]::SetCursorPos([int](($r.L + $r.Rt) / 2), [int](($r.T + $r.B) / 2)) | Out-Null
    Start-Sleep -Milliseconds 100
    [OdKeys]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero); [OdKeys]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)   # 左键
    Start-Sleep -Milliseconds 100
    [OdKeys]::mouse_event(0x0800, 0, 0, -120, [UIntPtr]::Zero)                                                          # 滚轮下一格
    Start-Sleep -Milliseconds 500
    "sent"
  }
}
