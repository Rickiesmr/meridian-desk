// Package net 是组网服务看到的组网：本机和其他节点、WhoIs、在组网地址上监听和拨号（design.md「组网服务的模块」net/）。
//
// 发布构建由内嵌 tailscaled 实现（还没接，K-01 真机部分）；验收测试的 fakenet 构建由 net/fakenet 连假组网服务器实现。
// 其他模块只依赖这里的接口，所以准入、设备间协议、设备列表在两种构建里是同一份代码。
package net

import (
	"context"
	stdnet "net"
	"sync"
	"time"
)

// Node 是组网里的一个节点。
type Node struct {
	ID       string // 节点编号（tailcfg StableNodeID）
	Name     string // 节点名（电脑名）
	UserID   string // 节点所属用户编号；准入只按它认人（单向门 U-3）
	UserName string // 用户显示名
	Addr     string // 组网地址 100.x
	OS       string // win / mac / ios / linux……
	Online   bool
	Shared   bool // 别人分享进本组网的节点（“分享给我的”，字段待实验 E8 确认）
	// Sharee：反方向——我把本机分享给了这个节点的主人，它为了能连进来出现在我的网络图里（tailscaled 的 ShareeNode，
	// 字段待实验 E8 确认）。分享管理页的“已分享给”就是这些节点的主人（R-006 第 1 条）。
	Sharee bool
	Direct bool   // 和本机之间有直连路径（tailscaled 对端状态的 CurAddr 不为空，R-008）
	Relay  string // 中继区域名（tailscaled 的 DERP 区域）；直连时也照给，界面只在中继时显示
	// PublicV6：它对外公布的直连地址里有公网 IPv6（2000::/3）。两头都有时打洞本该通，长时间中继多半是路上某台路由器
	// 的连接记录坏了，值得换端口重打（node/repunch.go）。
	PublicV6 bool
}

// PingResult 是一次组网 ping 的结果（R-008 的“重新检测”）。
type PingResult struct {
	Direct  bool          // 这次走的是直连
	Relay   string        // 走中继时的区域名
	Latency time.Duration // 往返时间
}

// Who 是 WhoIs 的结果：一个组网地址背后的人和设备。
type Who struct {
	UserID    string
	UserName  string
	UserLogin string // 登录名（邮箱）：允许弹窗里和显示名一起显示，显示名可以随便改，登录名冒充不了（ipc.Ask.who_login）
	NodeID    string
	NodeName  string
}

// State 是某一刻的组网状态。
type State struct {
	LoggedIn bool
	// Starting：组网还在启动，登录了没有还不知道（tailscaled 的 NoState / Starting）。LoggedIn 为 false 时才有意义：
	// 主界面据此不在升级、重启后的头几秒误弹首次向导。
	Starting  bool
	LoginName string // 登录名（邮箱），只在设置页显示，不进日志
	Self      Node
	Peers     []Node // 本机能看到的其他节点（含离线的）
	// KeyExpiry 是本机节点密钥的过期时间（tailscaled 的 Self.KeyExpiry）；零值表示在 Tailscale 后台关闭了过期（R-013）。
	KeyExpiry time.Time
}

// Tailnet 是组网服务对组网的全部依赖。
type Tailnet interface {
	// State 返回当前组网状态。
	State() State
	// Changed 返回一个通道，状态下次变化时关闭。
	Changed() <-chan struct{}
	// WhoIs 问组网地址 addr（不含端口）背后是谁；不认识时返回错误。
	WhoIs(addr string) (Who, error)
	// Listen 在本机组网地址的 port 上监听。接受的连接 RemoteAddr 是对端组网地址。
	Listen(port int) (stdnet.Listener, error)
	// Dial 连另一个节点组网地址上的 port。
	Dial(ctx context.Context, addr string, port int) (stdnet.Conn, error)
	// Ping 对另一个节点的组网地址发一次组网层的 ping（tailscaled 的 disco ping），顺带让它重新探一次直连路径。
	// 调用方负责超时（R-008：10 秒）。
	Ping(ctx context.Context, addr string) (PingResult, error)
	// Login 开始登录，返回要在浏览器里打开的地址。
	Login(ctx context.Context) (string, error)
	// Logout 退出组网登录（R-042）：通知协调服务器作废本机的节点密钥（Tailscale 后台里这台变成“已退出”），
	// 删掉本机存的这个账号，回到“要登录”。之后可以换别的账号登录。
	Logout(ctx context.Context) error
	// SetName 改本机在组网里的机器名（R-027）：别的节点和 Tailscale 后台看到的名字跟着变（后台手动改过名的除外）。
	// 调用方已检查过名字（node/rename.go）。
	SetName(ctx context.Context, name string) error
	// Repunch 换一个本地 UDP 端口重新打洞，返回新端口。到某台电脑的这条连接（两头地址和端口）在路上某台路由器的
	// 连接记录里坏了时（2026-12-11 Rickie 到 23 楼：OpenWrt 流量卸载下记录卡在“未回复”），新端口就是一条新连接。
	// 换的那几秒所有直连重新建立；重启组网服务后回到 41641。
	Repunch() (uint16, error)
}

// Notifier 帮实现者做 Changed：每次 Notify 关闭当前通道并换一个新的。
type Notifier struct {
	mu sync.Mutex
	ch chan struct{}
}

// Wait 返回下次 Notify 时关闭的通道。
func (n *Notifier) Wait() <-chan struct{} {
	n.mu.Lock()
	defer n.mu.Unlock()
	if n.ch == nil {
		n.ch = make(chan struct{})
	}
	return n.ch
}

// Notify 通知所有等待者。
func (n *Notifier) Notify() {
	n.mu.Lock()
	defer n.mu.Unlock()
	if n.ch != nil {
		close(n.ch)
	}
	n.ch = make(chan struct{})
}

// PeerPort 是设备间协议的端口（单向门 U-1）。
const PeerPort = 47910

// Epoch 是假组网时钟的起点，测试和日志里好认。
var Epoch = time.Date(2026, 12, 8, 0, 0, 0, 0, time.UTC)
