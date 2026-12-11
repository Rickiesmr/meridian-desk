param(
  [Parameter(Mandatory)][ValidateSet("listen", "connect")][string]$Mode,
  [string]$Address = "",   # connect：对方的公网 IPv6 地址（listen 那台打印出来的“固定地址”）
  [int]$Port = 47911,       # 和 R-036 公网直连用的端口一致
  [int]$Minutes = 10        # listen：等多久
)
# 公网 IPv6 直连的连通实验（实验 E10，R-036）：两台电脑之间不经 Tailscale，看 IPv6 能不能连进来。
# 被控那台（家里）：右键“以管理员身份运行 PowerShell”，运行
#   powershell -ExecutionPolicy Bypass -File ipv6_probe.ps1 -Mode listen
#   以管理员运行时临时加一条只放行这个端口的防火墙规则，结束时删掉；不是管理员就只监听（多半被 Windows 防火墙挡）。
# 控制那台（公司）：运行
#   powershell -ExecutionPolicy Bypass -File ipv6_probe.ps1 -Mode connect -Address <家里那台打印的固定地址>
# 只交换一行探测文字，不传任何文件和个人信息。有中文，存成带 BOM 的 UTF-8（PowerShell 5.1 否则按 ANSI 读）。
$ErrorActionPreference = "Stop"
$Rule = "Meridian Desk IPv6 探测（临时）"

function Get-PublicIPv6 {
  # 全球单播（2000::/3），去掉临时地址（隐私扩展，几小时一换）和已过期的；Tailscale、虚拟网卡上的不算
  Get-NetIPAddress -AddressFamily IPv6 -ErrorAction SilentlyContinue |
    Where-Object { $_.IPAddress -match '^[23]' -and $_.AddressState -eq 'Preferred' -and $_.SuffixOrigin -ne 'Random' -and
                   $_.InterfaceAlias -notmatch 'Tailscale|Meridian|vEthernet|Loopback' }
}

function Test-OutboundIPv6 {
  # 用 IPv6 问一次公共 DNS（阿里、电信两家），有一家回了就算出得去
  foreach ($s in "2400:3200::1", "240c::6666") {
    try { if (Resolve-DnsName "www.baidu.com" -Server $s -DnsOnly -QuickTimeout -ErrorAction Stop) { return $true } } catch {}
  }
  return $false
}

if ($Mode -eq "listen") {
  $addrs = @(Get-PublicIPv6)
  if ($addrs.Count -eq 0) { "这台电脑没有公网 IPv6 地址：路由器 / 光猫没开 IPv6，或运营商没给。公网直连用不了。"; exit 1 }
  "这台电脑的公网 IPv6 固定地址（把其中一个发给另一台）："
  $addrs | ForEach-Object { "  $($_.IPAddress)    网卡：$($_.InterfaceAlias)" }
  "往外的 IPv6：" + $(if (Test-OutboundIPv6) { "通" } else { "不通（可能被代理软件拦了，或上游没通 IPv6）" })
  $admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
  if ($admin) {
    New-NetFirewallRule -DisplayName $Rule -Direction Inbound -Protocol TCP -LocalPort $Port -Action Allow -Profile Any | Out-Null
    "已临时放行 TCP $Port（Windows 防火墙），结束时删掉。"
  } else {
    "不是管理员：没加防火墙放行，Windows 防火墙多半会挡住。要测请用管理员 PowerShell 重新运行。"
  }
  $listener = New-Object System.Net.Sockets.TcpListener([System.Net.IPAddress]::IPv6Any, $Port)
  try {
    $listener.Start()
    "在 TCP $Port 上等另一台连进来（最多 $Minutes 分钟，Ctrl+C 结束）……"
    $deadline = (Get-Date).AddMinutes($Minutes)
    while ((Get-Date) -lt $deadline) {
      if (-not $listener.Pending()) { Start-Sleep -Milliseconds 200; continue }
      $c = $listener.AcceptTcpClient()
      $s = $c.GetStream(); $s.ReadTimeout = 5000
      $r = New-Object IO.StreamReader($s); $w = New-Object IO.StreamWriter($s); $w.AutoFlush = $true
      $line = $r.ReadLine()
      if ($line -eq "MERIDIAN-PROBE") { $w.WriteLine("MERIDIAN-PROBE-OK"); "收到连接：$($c.Client.RemoteEndPoint) —— 公网 IPv6 连得进来。" }
      $c.Close()
    }
  } finally {
    $listener.Stop()
    if ($admin) { Remove-NetFirewallRule -DisplayName $Rule -ErrorAction SilentlyContinue; "已删掉临时防火墙规则。" }
  }
} else {
  if (-not $Address) { "要给 -Address：另一台打印的公网 IPv6 固定地址"; exit 1 }
  "这台电脑有公网 IPv6：" + $(if (@(Get-PublicIPv6).Count -gt 0) { "有" } else { "没有（公司网络常见；那就连不出去）" })
  "往外的 IPv6：" + $(if (Test-OutboundIPv6) { "通" } else { "不通" })
  $c = New-Object System.Net.Sockets.TcpClient([System.Net.Sockets.AddressFamily]::InterNetworkV6)
  try {
    $t = $c.ConnectAsync([System.Net.IPAddress]::Parse($Address.Trim('[', ']')), $Port)
    if (-not $t.Wait(8000)) { throw "8 秒没连上" }
    $s = $c.GetStream(); $s.ReadTimeout = 5000
    $w = New-Object IO.StreamWriter($s); $w.AutoFlush = $true; $r = New-Object IO.StreamReader($s)
    $w.WriteLine("MERIDIAN-PROBE")
    if ($r.ReadLine() -eq "MERIDIAN-PROBE-OK") { "连通：能经公网 IPv6 直连到对方。" } else { "连上了但对方回的不对：可能端口被别的程序占着。" }
  } catch {
    "没连上：$($_.Exception.InnerException.Message) $($_.Exception.Message)"
    "常见原因：这台没有 IPv6；对方光猫 / 路由器的 IPv6 防火墙挡了外面连进来（登录光猫关掉 IPv6 防火墙或放行端口 $Port）；对方 Windows 防火墙没放行；地址抄错或已经换了。"
  } finally { $c.Close() }
}
