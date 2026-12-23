// Package timing 集中放组网服务用到的时间常数，每个都注明来自哪条需求。
// 改这里的数字等于改需求，先改 specs/001-一体化远控/spec.md 再改代码（docs/standards/backend.md）。
package timing

import "time"

const (
	// RestartDelay 是推流进程退出后到重新拉起的等待时间。
	// R-009 要求 10 秒内拉起；留 1 秒是为了让端口和显卡编码会话先释放，避免立刻再崩。
	RestartDelay = 1 * time.Second

	// EarlyExitWindow 内又退出的算一次失败（R-009：拉起后 30 秒内又退出）。
	EarlyExitWindow = 30 * time.Second

	// FailureWindow 是累计失败次数的滑动窗口（R-009：5 分钟内累计 3 次）。
	FailureWindow = 5 * time.Minute

	// MaxFailures 次失败后标为“推流服务异常”并停止自动重启（R-009）。
	MaxFailures = 3

	// AskTimeout 内电脑前的人没回答允许弹窗，自动拒绝，回“无人响应”（R-006 第 2 条）。
	AskTimeout = 60 * time.Second

	// BannerTimeout 内后台模式没回报“提示条已显示”，就不放行，回 BANNER_FAILED（单向门 U-4，design.md「提示条判定规则」）。
	BannerTimeout = 2 * time.Second

	// BannerRestore：会话中锁屏、UAC 安全桌面结束后，提示条要在这么久内补出（R-012 补充说明）；没补出就结束会话（BANNER_FAILED）。
	BannerRestore = 1 * time.Second
	// BannerRestoreAfterLogin：从登录界面刚登录时的补出时限。组网服务要先把后台模式拉进新会话，1 秒做不到（D-16）。
	BannerRestoreAfterLogin = 3 * time.Second

	// GrantTTL 内放行码没被用来开流，会话结束（design.md「请求控制和放行」第 5 条）。
	GrantTTL = 60 * time.Second

	// ReconnectGrace 是推流断开后等同一个控制端重新开流的时间（R-018）。
	ReconnectGrace = 60 * time.Second

	// ReconnectRetry 是控制端断网后重连对方组网服务的间隔（R-018）；组网状态一变（网络回来了）也会马上再试。
	ReconnectRetry = 2 * time.Second

	// PeerKeepalive、PeerKeepaliveTimeout：设备间连接空闲这么久发一次心跳，心跳这么久没回就当连接断了（R-018）。
	// 换网络时 TCP 不一定会报错，不靠心跳要等到系统的重传超时（几分钟）才发现，60 秒重连期限就过了。
	PeerKeepalive        = 10 * time.Second
	PeerKeepaliveTimeout = 5 * time.Second

	// OfflineNotice 我的电脑离线多久后在我的其他电脑上弹通知（R-013：超过 10 分钟）。
	OfflineNotice = 10 * time.Minute
	// KeyExpiryNotice 本机组网登录剩多少天以内开始提醒（R-013：14 天内）。
	KeyExpiryNotice = 14 * 24 * time.Hour

	// UpdateCheckFirst、UpdateCheckEvery：组网服务启动后多久第一次检查更新、之后每隔多久查一次（R-014）。
	// 启动时不马上查：开机时网络常常还没通，查不到也只是白记一条日志。一天一次够了：更新不急，发布页也不该被频繁请求。
	UpdateCheckFirst = 1 * time.Minute
	UpdateCheckEvery = 24 * time.Hour

	// PhoneBannerWait：已配对 iPhone 开流时等提示条回报的最长时间（R-019，design.md「iPhone」：这条路径最长 2 秒）。
	// 推流进程那边最多等 3 秒（src/host/meridiandesk_host.h authorize），这里要比它短，超时撤回请求、收起提示条。
	PhoneBannerWait = 2 * time.Second

	// PairingReply 是 ipc.SubmitPairingPin 等推流进程回报配对结果的最长时间。Sunshine 判断 PIN 错要等到它自己的
	// ping_timeout（默认 10 秒），所以取 15 秒；原设计写的 10 秒会和它同时到点，常把“PIN 不正确”报成连不上。
	PairingReply = 15 * time.Second

	// PairingPending：一次 iPhone 配对请求在设置页上等多久（Sunshine 的 PAIRING_SESSION_TIMEOUT 是 5 分钟，过了它那边就作废了）。
	PairingPending = 5 * time.Minute

	// DisplayScaleReply 是被控端等推流进程回报“缩放改好了”的最长时间（R-044，peer.proto SetDisplayScale）。
	// 验收标准是 3 秒内变好；系统忙时改一次显示模式可能要几秒，留到 10 秒再当成推流进程没在工作。
	DisplayScaleReply = 10 * time.Second

	// KickAckTimeout 内推流进程没回报“已断开”，就重启推流进程（design.md「状态机验证」F1）。
	KickAckTimeout = 5 * time.Second

	// RevokeConfirm：一个人的节点从组网状态里消失后，隔这么久再看一次还不在，才算分享已收回（design.md「收回分享」）。
	// 防止网络图一时不全（服务刚启动、tailscaled 重连）时误删“总是允许”。消失通常 1～2 秒后才看到，加上它最长约 7 秒，
	// 满足 R-006 第 5 条的 10 秒内。
	RevokeConfirm = 5 * time.Second

	// HistoryTrimEvery：连接记录多久裁一次（启动时一次，之后每天一次，data-dictionary.md「history.jsonl」）。
	HistoryTrimEvery = 24 * time.Hour

	// RequestIDMemory 内同一请求编号重复送达只处理一次，包括已经回过拒绝的（api.md 去重规则）。
	// 取 2 分钟：比控制端等一次请求最长的 60 秒询问加重发间隔都长。
	RequestIDMemory = 2 * time.Minute
)
