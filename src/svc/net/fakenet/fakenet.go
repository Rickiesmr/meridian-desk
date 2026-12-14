//go:build fakenet

// Package fakenet 是只给验收测试用的假组网实现：连驱动层起的假组网服务器（tests/acceptance/fakenet.py），
// 由它模拟账号、设备、分享、WhoIs 和时钟（design.md「验收驱动层架构」）。
//
// 只在 build tag fakenet 下编译，发布构建里没有这份代码：WhoIs 和对端地址在这里由假组网服务器给出，
// 进了产品就是冒充身份的后门。
//
// 连接走服务器的“路由”端口：拨号方报自己的令牌和目标，服务器按令牌认出拨号方的组网地址，
// 连到目标登记的本机回环端口，先写一行 "FROM <组网地址>" 再转发。对端地址由服务器写，不由拨号方自报。
package fakenet

import (
	"bufio"
	"bytes"
	"context"
	"encoding/json"
	"fmt"
	"io"
	stdnet "net"
	"net/http"
	"net/url"
	"strings"
	"sync"
	"time"

	"meridiandesk/svc/clock"
	"meridiandesk/svc/guard"
	onet "meridiandesk/svc/net"
)

// Net 是假组网的客户端。
type Net struct {
	base   string // 假组网服务器的 HTTP 地址
	router string // 路由端口地址
	token  string
	clk    *clock.Fake
	http   *http.Client

	mu      sync.Mutex
	state   onet.State
	sys     wireSystem
	version int64
	notify  onet.Notifier
	ready   chan struct{}
}

// New 连假组网服务器 base（如 http://127.0.0.1:5000），用 token 表明自己是哪台电脑。
// 返回的时钟随服务器推进；调用方把它交给其他模块。
func New(base, token string) (*Net, error) {
	n := &Net{base: strings.TrimRight(base, "/"), token: token, clk: clock.NewFake(onet.Epoch),
		http: &http.Client{Timeout: 60 * time.Second}, ready: make(chan struct{})}
	var info struct {
		Router string `json:"router"`
	}
	if err := n.call(context.Background(), "GET", "/info", nil, &info); err != nil {
		return nil, err
	}
	n.router = info.Router
	return n, nil
}

// Clock 返回跟着假组网服务器走的时钟。
func (n *Net) Clock() *clock.Fake { return n.clk }

// Run 长轮询服务器的状态，直到 ctx 结束。每次应用完状态（含到点的计时器）后回报版本号，
// 驱动的 Fleet.advance 等所有电脑都回报了才返回，用例才不会读到推进之前的界面。
func (n *Net) Run(ctx context.Context, applied func()) error {
	var since int64 = -1
	for ctx.Err() == nil {
		var s wireState
		err := n.call(ctx, "GET", fmt.Sprintf("/state?since=%d", since), nil, &s)
		if err != nil {
			if ctx.Err() != nil {
				return nil
			}
			time.Sleep(200 * time.Millisecond)
			continue
		}
		if s.Version == since {
			continue // 长轮询超时，没变化
		}
		since = s.Version
		n.mu.Lock()
		n.state, n.sys, n.version = s.toState(), s.System, s.Version
		n.mu.Unlock()
		n.notify.Notify()
		n.clk.Set(onet.Epoch.Add(time.Duration(s.Now * float64(time.Second))))
		if applied != nil {
			applied()
		}
		_ = n.call(ctx, "POST", "/ack", map[string]int64{"version": s.Version}, nil)
		select {
		case <-n.ready:
		default:
			close(n.ready)
		}
	}
	return nil
}

// Ready 在第一次拿到状态后关闭。
func (n *Net) Ready() <-chan struct{} { return n.ready }

// State 见 net.Tailnet。
func (n *Net) State() onet.State {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.state
}

// Changed 见 net.Tailnet。
func (n *Net) Changed() <-chan struct{} { return n.notify.Wait() }

// WhoIs 见 net.Tailnet。
func (n *Net) WhoIs(addr string) (onet.Who, error) {
	var w onet.Who
	var r struct {
		UserID   string `json:"user_id"`
		UserName string `json:"user_name"`
		Login    string `json:"user_login"`
		NodeID   string `json:"node_id"`
		NodeName string `json:"node_name"`
	}
	if err := n.call(context.Background(), "GET", "/whois?addr="+url.QueryEscape(addr), nil, &r); err != nil {
		return w, err
	}
	return onet.Who{UserID: r.UserID, UserName: r.UserName, UserLogin: r.Login, NodeID: r.NodeID, NodeName: r.NodeName}, nil
}

// Ping 见 net.Tailnet：假组网服务器按两头有没有被挡（驱动的 block_direct）回答，并把结果记进之后下发的状态。
func (n *Net) Ping(ctx context.Context, addr string) (onet.PingResult, error) {
	var r struct {
		Direct    bool   `json:"direct"`
		Relay     string `json:"relay"`
		LatencyMs int    `json:"latency_ms"`
	}
	if err := n.call(ctx, "POST", "/ping", map[string]string{"addr": addr}, &r); err != nil {
		return onet.PingResult{}, err
	}
	return onet.PingResult{Direct: r.Direct, Relay: r.Relay, Latency: time.Duration(r.LatencyMs) * time.Millisecond}, nil
}

// Login 见 net.Tailnet。
func (n *Net) Login(ctx context.Context) (string, error) {
	var r struct {
		URL string `json:"url"`
	}
	err := n.call(ctx, "POST", "/login", nil, &r)
	return r.URL, err
}

// Logout 见 net.Tailnet：让假组网服务器把这台记成没登录。
func (n *Net) Logout(ctx context.Context) error {
	return n.call(ctx, "POST", "/logout", nil, nil)
}

// SetName 见 net.Tailnet：让假组网服务器改这台的机器名，它再推给所有节点。
func (n *Net) SetName(ctx context.Context, name string) error {
	return n.call(ctx, "POST", "/rename", map[string]string{"name": name}, nil)
}

// Repunch 见 net.Tailnet：转给假组网服务器的 /repunch。验收测试的假状态里没有公网 IPv6，换端口不会被触发；服务器没有这个接口时返回错误。
func (n *Net) Repunch() (uint16, error) {
	var r struct {
		Port uint16 `json:"port"`
	}
	err := n.call(context.Background(), "POST", "/repunch", nil, &r)
	return r.Port, err
}

// Listen 在本机回环地址上开一个端口，向服务器登记成组网地址上的 port。
func (n *Net) Listen(port int) (stdnet.Listener, error) {
	l, err := stdnet.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return nil, err
	}
	local := l.Addr().(*stdnet.TCPAddr).Port
	if err := n.call(context.Background(), "POST", "/listen", map[string]int{"port": port, "local": local}, nil); err != nil {
		l.Close()
		return nil, err
	}
	return &listener{Listener: l}, nil
}

// Dial 经服务器的路由端口连到 addr:port。
func (n *Net) Dial(ctx context.Context, addr string, port int) (stdnet.Conn, error) {
	var d stdnet.Dialer
	c, err := d.DialContext(ctx, "tcp", n.router)
	if err != nil {
		return nil, err
	}
	fmt.Fprintf(c, "DIAL %s %s %d\n", n.token, addr, port)
	br := bufio.NewReader(c)
	line, err := br.ReadString('\n')
	if err != nil {
		c.Close()
		return nil, err
	}
	if line = strings.TrimSpace(line); line != "OK" {
		c.Close()
		return nil, fmt.Errorf("假组网拨号 %s:%d：%s", addr, port, line)
	}
	return &conn{Conn: c, r: br, remote: &stdnet.TCPAddr{IP: stdnet.ParseIP(addr), Port: port}}, nil
}

func (n *Net) call(ctx context.Context, method, path string, body, out any) error {
	var rd io.Reader
	if body != nil {
		b, _ := json.Marshal(body)
		rd = bytes.NewReader(b)
	}
	req, err := http.NewRequestWithContext(ctx, method, n.base+path, rd)
	if err != nil {
		return err
	}
	req.Header.Set("X-Fakenet-Token", n.token)
	resp, err := n.http.Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		b, _ := io.ReadAll(resp.Body)
		return fmt.Errorf("假组网 %s %s：%d %s", method, path, resp.StatusCode, strings.TrimSpace(string(b)))
	}
	if out == nil {
		return nil
	}
	return json.NewDecoder(resp.Body).Decode(out)
}

// listener 读掉服务器写的 "FROM <组网地址>" 那一行，把它当作连接的对端地址。
type listener struct{ stdnet.Listener }

func (l *listener) Accept() (stdnet.Conn, error) {
	for {
		c, err := l.Listener.Accept()
		if err != nil {
			return nil, err
		}
		br := bufio.NewReader(c)
		c.SetReadDeadline(time.Now().Add(5 * time.Second))
		line, err := br.ReadString('\n')
		c.SetReadDeadline(time.Time{})
		addr, ok := strings.CutPrefix(strings.TrimSpace(line), "FROM ")
		if err != nil || !ok {
			c.Close() // 不是经路由来的连接：不认
			continue
		}
		return &conn{Conn: c, r: br, remote: &stdnet.TCPAddr{IP: stdnet.ParseIP(addr)}}, nil
	}
}

type conn struct {
	stdnet.Conn
	r      *bufio.Reader
	remote stdnet.Addr
}

func (c *conn) Read(p []byte) (int, error) { return c.r.Read(p) }
func (c *conn) RemoteAddr() stdnet.Addr    { return c.remote }

type wireNode struct {
	ID       string `json:"id"`
	Name     string `json:"name"`
	UserID   string `json:"user_id"`
	UserName string `json:"user_name"`
	Addr     string `json:"addr"`
	OS       string `json:"os"`
	Online   bool   `json:"online"`
	Shared   bool   `json:"shared"`
	Sharee   bool   `json:"sharee"`
	Direct   bool   `json:"direct"`
	Relay    string `json:"relay"`
	PublicV6 bool   `json:"public_v6"`
}

func (w wireNode) node() onet.Node {
	return onet.Node{ID: w.ID, Name: w.Name, UserID: w.UserID, UserName: w.UserName, Addr: w.Addr, OS: w.OS, Online: w.Online,
		Shared: w.Shared, Sharee: w.Sharee, Direct: w.Direct, Relay: w.Relay, PublicV6: w.PublicV6}
}

type wireSystem struct {
	ConsoleUser bool `json:"console_user"`
	Locked      bool `json:"locked"`
	FileVault   bool `json:"filevault"`
	OnPower     bool `json:"on_power"`
	// Edition：mac / win_pro / win_home（驱动加电脑时定，R-010 矩阵）
	Edition string `json:"edition"`
}

type wireState struct {
	Version   int64      `json:"version"`
	System    wireSystem `json:"system"`
	Now       float64    `json:"now"` // 从 net.Epoch 起的秒数
	LoggedIn  bool       `json:"logged_in"`
	LoginName string     `json:"login_name"`
	Self      wireNode   `json:"self"`
	Peers     []wireNode `json:"peers"`
	KeyExpiry *float64   `json:"key_expiry"` // 本机密钥过期时刻，从 net.Epoch 起的秒数；null = 关了过期（驱动 Fleet.set_key_expiry）
}

func (s wireState) toState() onet.State {
	st := onet.State{LoggedIn: s.LoggedIn, LoginName: s.LoginName, Self: s.Self.node()}
	if s.KeyExpiry != nil {
		st.KeyExpiry = onet.Epoch.Add(time.Duration(*s.KeyExpiry * float64(time.Second)))
	}
	for _, p := range s.Peers {
		st.Peers = append(st.Peers, p.node())
	}
	return st
}

// System 返回假组网模拟的操作系统（guard.System）：登录、锁屏、FileVault、电源由驱动经假组网服务器设，
// 防睡眠声明回报给服务器，服务器据此决定 Fleet.idle 时这台“电脑”会不会睡着（R-016）。
// 防火墙规则回报给服务器（/firewall），驱动据此判断从局域网、公网或另一台电脑能不能连到某个端口（T-R005-2、T-R010-1）；
// 规则总是“建成了”。
func (n *Net) System() guard.System { return (*fakeSystem)(n) }

type fakeSystem Net

func (s *fakeSystem) now() wireSystem {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.sys
}

func (s *fakeSystem) Console() guard.Console {
	switch w := s.now(); {
	case !w.ConsoleUser:
		return guard.ConsoleNoUser
	case w.Locked:
		return guard.ConsoleLocked
	}
	return guard.ConsoleDesktop
}
func (s *fakeSystem) FileVault() bool          { return s.now().FileVault }
func (s *fakeSystem) OnPower() bool            { return s.now().OnPower }
func (s *fakeSystem) Changed() <-chan struct{} { return s.notify.Wait() }
func (s *fakeSystem) Edition() string          { return s.now().Edition }

// wireRule 是回报给服务器的一条规则（guard.Rule 没有 JSON 标签）。
type wireRule struct {
	Name  string   `json:"name"`
	Proto string   `json:"proto"`
	Ports []int    `json:"ports"`
	From  []string `json:"from"`
}

func (s *fakeSystem) Firewall(want guard.Firewall) (bool, error) {
	rules := []wireRule{}
	for _, r := range want.Rules {
		rules = append(rules, wireRule{r.Name, r.Proto, r.Ports, r.From})
	}
	body := map[string]any{"rules": rules, "service": want.FallbackService}
	if err := (*Net)(s).call(context.Background(), "POST", "/firewall", body, nil); err != nil {
		return false, err
	}
	return true, nil
}

func (s *fakeSystem) KeepAwake(on bool) error {
	return (*Net)(s).call(context.Background(), "POST", "/awake", map[string]bool{"on": on}, nil)
}
