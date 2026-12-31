// 两台电脑不能互相控制（bugfix.md 2026-12-31）：甲正控制乙时乙再控制甲，两边画面套画面，鼠标键盘来回打架。
// 两头都拦：被控的这台不发请求（界面上那台也不能点），控制的那台收到了也拒绝——另一头可能是还不会拦的旧版本。
// 只看直接的一对：乙被甲控制时再去控制丙是正常用法（跳板限制另有规定，单向门 U-10）。
package node

import (
	stdnet "net"
	"time"

	onet "meridiandesk/svc/net"
)

// noteCaller 记下从 addr 来握手的是哪台电脑。同时开着官方 Tailscale 的电脑从官方那个地址连出来，
// 和设备列表里它的地址不同，只比地址会漏。安装编号是对方自报的，只用来多拒绝，不用来放行。
func (n *Node) noteCaller(addr, install string) {
	if install == "" {
		return
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	if n.callers == nil {
		n.callers = map[string]string{}
	}
	n.callers[addr] = install
}

// installsAtLocked 是用过这个地址的安装编号：来握手的和本机握手过去的。调用方持有 mu。
func (n *Node) installsAtLocked(addr string) map[string]bool {
	out := map[string]bool{}
	if id := n.callers[addr]; id != "" {
		out[id] = true
	}
	for _, p := range n.peers {
		if p.node.Addr == addr && p.hello.InstallId != "" {
			out[p.hello.InstallId] = true
		}
	}
	return out
}

// sameMachineLocked：两个地址是不是同一台电脑。连接码连的地址带端口（“[v6]:47911”），只比主机部分。
func (n *Node) sameMachineLocked(a, b string) bool {
	a, b = hostOnly(a), hostOnly(b)
	if a == "" || b == "" {
		return false
	}
	if a == b {
		return true
	}
	ids := n.installsAtLocked(b)
	for id := range n.installsAtLocked(a) {
		if ids[id] {
			return true
		}
	}
	return false
}

// hostOnly 去掉地址里的端口；本来就没有端口（组网地址、裸 IPv6）时原样返回。
func hostOnly(addr string) string {
	if h, _, err := stdnet.SplitHostPort(addr); err == nil {
		return h
	}
	return addr
}

// controlledFromLocked：正在控制本机的是不是 addr 那台电脑（会话中、重连宽限）。
func (n *Node) controlledFromLocked(addr string) bool {
	r, ok := n.adm.Session()
	return ok && n.sameMachineLocked(string(r.Addr), addr)
}

func (n *Node) controlledFrom(addr string) bool {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.controlledFromLocked(addr)
}

// controllingLocked：本机是不是正在控制 addr 那台电脑。还在等对方放行的也算：两边同时点连接时谁也不会先看到对方已放行，
// 只看放行过的会两条都建起来。
func (n *Node) controllingLocked(addr string) bool {
	for _, o := range n.outgoing {
		if n.sameMachineLocked(o.addr, addr) {
			return true
		}
	}
	return false
}

// silentLocked 记下（或消掉）“组网里在线，但它的 Meridian Desk 没回应”。调用方持有 mu。
func (n *Node) silentLocked(id string, silent bool) {
	if !silent {
		delete(n.silent, id)
		return
	}
	if n.silent == nil {
		n.silent = map[string]time.Time{}
	}
	if _, again := n.silent[id]; !again {
		n.silent[id] = n.o.Clock.Now()
	}
}

// strangerRetry：没握手成功过的电脑在线却不应，试这么久。它可能刚登录、服务还没起来；一直不应的多半没装本软件（iPhone、NAS）。
const strangerRetry = 5 * time.Minute

// anySilent：有没有在线却没回应、还值得再试的电脑，有就过一会儿再握手（discover）。认识的一直试，没见过的试 strangerRetry。
func (n *Node) anySilent() bool {
	st := n.o.Net.State()
	n.mu.Lock()
	defer n.mu.Unlock()
	for id, since := range n.silent {
		_, known := n.o.Peers.Get(id)
		if (known || n.o.Clock.Now().Sub(since) < strangerRetry) && online(st, id) {
			return true
		}
	}
	return false
}

// silentRowLabelLocked 是没握上手的电脑写什么：组网里在线的写“连不上”，免得和真离线（关机、睡眠）混在一起。
func (n *Node) silentRowLabelLocked(nd onet.Node) string {
	if _, silent := n.silent[nd.ID]; nd.Online && silent {
		return "unreachable"
	}
	return "offline"
}
