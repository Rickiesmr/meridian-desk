// 远程调被控电脑的显示缩放（node/displayscale.go，R-044，T-R044-2）：谁能改、改哪块、改成哪档、推流进程不回怎么办，
// 以及被控端的显示器变了怎么让控制端看到。端到端的在 tests/acceptance/test_display_scale.py（T-R044-1）。
package node

import (
	"context"
	"encoding/pem"
	"io"
	"log/slog"
	stdnet "net"
	"net/netip"
	"path/filepath"
	"testing"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
	"google.golang.org/protobuf/proto"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/clock"
	"meridiandesk/svc/config"
	"meridiandesk/svc/direct"
	onet "meridiandesk/svc/net"
	"meridiandesk/svc/pairing"
	"meridiandesk/svc/protocol/hostctlpb"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

const (
	scaleSession = "s1"         // 这些用例里那次会话的请求编号
	scaleAddr    = "100.64.0.2" // 它的控制端
)

// ---- 被控端 ----

// scaleHost 是一台被控电脑：一块 Windows 屏幕，现在 150%（也是推荐），能选 100%～300%。
func scaleHost(t *testing.T) (*Node, *clock.Fake) {
	t.Helper()
	clk := clock.NewFake(listT0)
	n := New(Options{Net: &whoNet{stubNet{st: onet.State{LoggedIn: true, Self: onet.Node{ID: "self", UserID: "alice", Addr: "100.64.0.1"}}}},
		Clock: clk, Log: slog.New(slog.NewTextHandler(io.Discard, nil)), Settings: config.Settings{AllowControl: true},
		System: quietSystem{}, OS: "win"})
	report(t, n, screen(1, 150))
	return n, clk
}

// screen 是推流进程报的一块 Windows 屏幕，第 1 块是主显示器。
func screen(index, percent uint32) *hostctlpb.Display {
	d := &hostctlpb.Display{Index: index, Primary: index == 1, Width: 3840, Height: 2160,
		Scale: &hostctlpb.DisplayScale{Percent: percent}, RecommendedScale: &hostctlpb.DisplayScale{Percent: 150}}
	for _, p := range []uint32{100, 125, 150, 175, 200, 225, 250, 300} {
		d.ScaleSteps = append(d.ScaleSteps, &hostctlpb.DisplayScale{Percent: p})
	}
	return d
}

func report(t *testing.T, n *Node, ds ...*hostctlpb.Display) {
	t.Helper()
	if _, err := (&hostServer{n: n}).ReportDisplays(context.Background(), &hostctlpb.Displays{Displays: ds}); err != nil {
		t.Fatal(err)
	}
}

// finish 是推流进程回报一次改缩放的结果。
func finish(t *testing.T, n *Node, id, code string, d *hostctlpb.Display) {
	t.Helper()
	if _, err := (&hostServer{n: n}).DisplayScaleFinished(context.Background(),
		&hostctlpb.DisplayScaleResult{RequestId: id, Code: code, Display: d}); err != nil {
		t.Fatal(err)
	}
}

// hostProcess 让推流进程订阅指令。
func hostProcess(n *Node) <-chan *hostctlpb.HostCommand {
	n.mu.Lock()
	defer n.mu.Unlock()
	_, ch := n.cmdSubs.add()
	return ch
}

// startSession 让本人的另一台电脑连上来、提示条显示好，返回控制端那条 RequestControl 流上收到的消息（放行那条已经取走）。
func startSession(t *testing.T, n *Node) <-chan *peerpb.ControlUpdate {
	t.Helper()
	ch := make(chan *peerpb.ControlUpdate, 16)
	n.mu.Lock()
	n.controls[scaleSession] = &control{ch: ch, addr: scaleAddr}
	n.mu.Unlock()
	n.handle(admission.Requested{Now: n.o.Clock.Now(), Request: admission.Request{ID: scaleSession, FP: "fp", Addr: scaleAddr,
		From: admission.Requester{Person: "alice", Name: "alice", Owner: true}}})
	showBanner(n)
	if a := next(t, ch).GetAllowed(); a == nil || len(a.Displays) != 1 || a.Displays[0].Scale.GetPercent() != 150 {
		t.Fatalf("放行时要带上此刻的显示器和缩放：%v", a)
	}
	return ch
}

// showBanner 是后台模式回报“提示条已显示”。
func showBanner(n *Node) {
	n.mu.Lock()
	b := n.banner
	n.mu.Unlock()
	n.handle(admission.BannerShown{ID: admission.RequestID(b.RequestId), Seq: b.ShowSeq, Now: n.o.Clock.Now()})
}

func next[T any](t *testing.T, ch <-chan T) T {
	t.Helper()
	select {
	case v := <-ch:
		return v
	case <-time.After(5 * time.Second):
		t.Fatal("等不到消息")
	}
	panic("走不到")
}

func none[T any](t *testing.T, what string, ch <-chan T) {
	t.Helper()
	select {
	case v := <-ch:
		t.Fatalf("%s：%v", what, v)
	case <-time.After(50 * time.Millisecond):
	}
}

func scaleReq(id string, display, percent uint32) *peerpb.SetDisplayScaleRequest {
	return &peerpb.SetDisplayScaleRequest{RequestId: id, SessionRequestId: scaleSession, DisplayIndex: display,
		Scale: &peerpb.DisplayScale{Percent: percent}}
}

// setScale 从 addr 那台电脑发一次改缩放，结果码从返回的通道里取。
func setScale(n *Node, addr string, r *peerpb.SetDisplayScaleRequest) <-chan string {
	out := make(chan string, 1)
	go func() {
		ack, err := (&peerServer{n: n}).SetDisplayScale(fromAddr(addr), r)
		if err != nil {
			out <- err.Error()
			return
		}
		out <- ack.Code
	}()
	return out
}

func percentOf(l *peerpb.DisplayList) []uint32 {
	var out []uint32
	for _, d := range l.GetDisplays() {
		out = append(out, d.Scale.GetPercent())
	}
	return out
}

func TestDisplayScale_R044_ChangesAndTellsController(t *testing.T) {
	n, _ := scaleHost(t)
	cmds, up := hostProcess(n), startSession(t, n)
	n.mu.Lock()
	_, others := n.statSubs.add() // 别的电脑（设备列表）订着这台的状态
	n.mu.Unlock()
	done := setScale(n, scaleAddr, scaleReq("c1", 1, 200))
	c := next(t, cmds).GetSetDisplayScale()
	if c.GetRequestId() != "c1" || c.GetDisplayIndex() != 1 || c.GetScale().GetPercent() != 200 {
		t.Fatalf("给推流进程的指令不对：%v", c)
	}
	none(t, "推流进程还没做完就回了", done)
	none(t, "还没改成就告诉控制端改了", up)
	finish(t, n, "c1", "", screen(1, 200))
	if code := next(t, done); code != "" {
		t.Fatalf("改成了却回 %q", code)
	}
	l := next(t, up).GetDisplays()
	want := &peerpb.Display{Index: 1, Primary: true, Name: "显示器 1（主）", Width: 3840, Height: 2160,
		Scale: &peerpb.DisplayScale{Percent: 200}, RecommendedScale: &peerpb.DisplayScale{Percent: 150}}
	for _, p := range []uint32{100, 125, 150, 175, 200, 225, 250, 300} {
		want.ScaleSteps = append(want.ScaleSteps, &peerpb.DisplayScale{Percent: p})
	}
	if len(l.GetDisplays()) != 1 || !proto.Equal(l.Displays[0], want) {
		t.Fatalf("推给控制端的显示器不对：\n%v\n应为\n%v", l, want)
	}
	if s := next(t, others); !proto.Equal(s.Displays[0], want) {
		t.Fatalf("别的电脑列表上还是旧的缩放：%v", s.Displays)
	}
}

func TestDisplayScale_R044_MacLooksLike(t *testing.T) {
	n, _ := scaleHost(t)
	step := func(w, h uint32) *hostctlpb.DisplayScale {
		return &hostctlpb.DisplayScale{LooksLikeWidth: w, LooksLikeHeight: h}
	}
	mac := func(cur *hostctlpb.DisplayScale) *hostctlpb.Display {
		return &hostctlpb.Display{Index: 1, Primary: true, Width: 2880, Height: 1800, Scale: cur, RecommendedScale: step(1440, 900),
			ScaleSteps: []*hostctlpb.DisplayScale{step(1024, 640), step(1280, 800), step(1440, 900), step(1680, 1050)}}
	}
	cmds, up := hostProcess(n), startSession(t, n)
	report(t, n, mac(step(1440, 900)))
	next(t, up)
	r := scaleReq("c1", 1, 0)
	r.Scale = &peerpb.DisplayScale{LooksLikeWidth: 1680, LooksLikeHeight: 900} // 宽对高不对：不是能选的那一档
	if code := next(t, setScale(n, scaleAddr, r)); code != "SCALE_UNSUPPORTED" {
		t.Fatalf("没有这一档，却回 %q", code)
	}
	r = scaleReq("c2", 1, 0)
	r.Scale = &peerpb.DisplayScale{LooksLikeWidth: 1680, LooksLikeHeight: 1050}
	done := setScale(n, scaleAddr, r)
	if c := next(t, cmds).GetSetDisplayScale(); !proto.Equal(c.GetScale(), step(1680, 1050)) {
		t.Fatalf("给推流进程的档不对：%v", c)
	}
	finish(t, n, "c2", "", mac(step(1680, 1050)))
	if code := next(t, done); code != "" {
		t.Fatalf("改成了却回 %q", code)
	}
	if s := next(t, up).GetDisplays().Displays[0].Scale; s.LooksLikeWidth != 1680 || s.LooksLikeHeight != 1050 || s.Percent != 0 {
		t.Fatalf("控制端看到的不对：%v", s)
	}
}

func TestDisplayScale_R044_OnlyCurrentController(t *testing.T) {
	n, clk := scaleHost(t)
	cmds := hostProcess(n)
	if code := next(t, setScale(n, scaleAddr, scaleReq("c0", 1, 200))); code != "NOT_IN_SESSION" {
		t.Fatalf("没有会话时回了 %q", code)
	}
	startSession(t, n)
	if code := next(t, setScale(n, "100.64.0.3", scaleReq("c1", 1, 200))); code != "NOT_IN_SESSION" {
		t.Fatalf("别的电脑拿着会话编号来改，回了 %q", code)
	}
	r := scaleReq("c2", 1, 200)
	r.SessionRequestId = "s0"
	if code := next(t, setScale(n, scaleAddr, r)); code != "NOT_IN_SESSION" {
		t.Fatalf("上一次会话的编号，回了 %q", code)
	}
	n.handle(admission.ControllerEnded{ID: scaleSession, Now: clk.Now()})
	if c := next(t, cmds); c.GetKickClientCertSha256() == "" {
		t.Fatalf("会话结束先该收到踢人，却是 %v", c)
	}
	if code := next(t, setScale(n, scaleAddr, scaleReq("c3", 1, 200))); code != "NOT_IN_SESSION" {
		t.Fatalf("会话结束以后回了 %q", code)
	}
	none(t, "被拒的不该到推流进程", cmds)
}

func TestDisplayScale_R044_OnlyReportedDisplaysAndSteps(t *testing.T) {
	n, _ := scaleHost(t)
	custom := screen(2, 0)
	custom.Scale, custom.RecommendedScale, custom.ScaleSteps = nil, nil, nil // 正用着自定义缩放，推流进程读不出档
	cmds, up := hostProcess(n), startSession(t, n)
	report(t, n, screen(1, 150), custom)
	if d := next(t, up).GetDisplays().Displays[1]; d.Scale != nil || d.RecommendedScale != nil {
		t.Fatalf("读不出是哪一档，要照样说“没有”，不能变成 0%%：%v", d)
	}
	noStep := scaleReq("c3", 1, 0)
	noStep.Scale = nil
	for _, c := range []struct {
		why  string
		req  *peerpb.SetDisplayScaleRequest
		want string
	}{
		{"没有这块显示器", scaleReq("c1", 3, 200), "NO_DISPLAY"},
		{"没有这一档", scaleReq("c2", 1, 137), "SCALE_UNSUPPORTED"},
		{"没说哪一档", noStep, "SCALE_UNSUPPORTED"},
		{"那块屏幕没有能选的档", scaleReq("c4", 2, 100), "SCALE_UNSUPPORTED"},
	} {
		if code := next(t, setScale(n, scaleAddr, c.req)); code != c.want {
			t.Errorf("%s：回了 %q，应为 %q", c.why, code, c.want)
		}
	}
	none(t, "被拒的不该到推流进程", cmds)
}

func TestDisplayScale_R044_SameRequestActsOnce(t *testing.T) {
	n, _ := scaleHost(t)
	cmds := hostProcess(n)
	startSession(t, n)
	a := setScale(n, scaleAddr, scaleReq("c1", 1, 200))
	next(t, cmds)
	b := setScale(n, scaleAddr, scaleReq("c1", 1, 200))
	none(t, "重复送达又让推流进程改了一次", cmds)
	finish(t, n, "c1", "SCALE_FAILED", screen(1, 150))
	// 两次送达、做完以后才到的第三次，回的都是那一次的真实结果，不是含糊的“成功”
	for i, ch := range []<-chan string{a, b, setScale(n, scaleAddr, scaleReq("c1", 1, 200))} {
		if code := next(t, ch); code != "SCALE_FAILED" {
			t.Fatalf("第 %d 次送达回了 %q", i+1, code)
		}
	}
	none(t, "做完以后重复送达又改了一次", cmds)
}

func TestDisplayScale_R044_FailureShowsWhatIsReallyThere(t *testing.T) {
	n, _ := scaleHost(t)
	cmds, up := hostProcess(n), startSession(t, n)
	done := setScale(n, scaleAddr, scaleReq("c1", 1, 200))
	next(t, cmds)
	finish(t, n, "c1", "SCALE_FAILED", screen(1, 150))
	if code := next(t, done); code != "SCALE_FAILED" {
		t.Fatalf("系统没接受，却回 %q", code)
	}
	none(t, "什么都没变，不该推给控制端", up)
	// 没改成要的那档、却停在了另一档：控制端要看到真实的
	done = setScale(n, scaleAddr, scaleReq("c2", 1, 200))
	next(t, cmds)
	finish(t, n, "c2", "SCALE_FAILED", screen(1, 175))
	next(t, done)
	if p := percentOf(next(t, up).GetDisplays()); len(p) != 1 || p[0] != 175 {
		t.Fatalf("控制端看到的是 %v，真实是 175", p)
	}
	// 显示器刚被拔掉：推流进程回 NO_DISPLAY、不带显示器，清单等它下一次 ReportDisplays
	done = setScale(n, scaleAddr, scaleReq("c3", 1, 200))
	next(t, cmds)
	finish(t, n, "c3", "NO_DISPLAY", nil)
	if code := next(t, done); code != "NO_DISPLAY" {
		t.Fatalf("回了 %q", code)
	}
}

func TestDisplayScale_R044_GivesUpAfterTenSeconds(t *testing.T) {
	n, clk := scaleHost(t)
	cmds, up := hostProcess(n), startSession(t, n)
	done := setScale(n, scaleAddr, scaleReq("c1", 1, 200))
	next(t, cmds)
	clk.Set(listT0.Add(10*time.Second - time.Millisecond))
	none(t, "没到 10 秒就放弃了", done)
	clk.Set(listT0.Add(10 * time.Second))
	if code := next(t, done); code != "UNAVAILABLE" {
		t.Fatalf("推流进程 10 秒没回，应回 UNAVAILABLE，实际 %q", code)
	}
	finish(t, n, "c1", "", screen(1, 200)) // 迟到的结果：没人等了，但屏幕真的变了，控制端要看到
	if p := percentOf(next(t, up).GetDisplays()); len(p) != 1 || p[0] != 200 {
		t.Fatalf("迟到的结果没让控制端看到：%v", p)
	}
}

func TestDisplayScale_R044_NoHostProcess(t *testing.T) {
	n, _ := scaleHost(t)
	startSession(t, n)
	if code := next(t, setScale(n, scaleAddr, scaleReq("c1", 1, 200))); code != "UNAVAILABLE" { // 假时钟没走：是当场回的
		t.Fatalf("推流进程不在，应当场回 UNAVAILABLE，实际 %q", code)
	}
	// 这次没做，不能记成做过：推流进程回来以后同一编号再送来要照做
	cmds := hostProcess(n)
	setScale(n, scaleAddr, scaleReq("c1", 1, 200))
	if c := next(t, cmds).GetSetDisplayScale(); c.GetRequestId() != "c1" {
		t.Fatalf("推流进程回来以后没收到指令：%v", c)
	}
}

func TestReportDisplays_R044_PushedOnlyWhenChanged(t *testing.T) {
	n, _ := scaleHost(t)
	report(t, n, screen(1, 125)) // 没有会话：没人可推
	report(t, n, screen(1, 150))
	up := startSession(t, n)
	report(t, n, screen(1, 150))
	none(t, "没变，不该推", up)
	report(t, n, screen(1, 200)) // 电脑前的人自己改了缩放
	if p := percentOf(next(t, up).GetDisplays()); len(p) != 1 || p[0] != 200 {
		t.Fatalf("缩放变了：%v", p)
	}
	report(t, n, screen(1, 200), screen(2, 100)) // 插上第二块
	if p := percentOf(next(t, up).GetDisplays()); len(p) != 2 || p[1] != 100 {
		t.Fatalf("插上一块：%v", p)
	}
	smaller := screen(1, 200)
	smaller.Width, smaller.Height = 1920, 1080
	report(t, n, smaller) // 拔掉第二块、改了分辨率
	if l := next(t, up).GetDisplays().GetDisplays(); len(l) != 1 || l[0].Width != 1920 {
		t.Fatalf("改了分辨率：%v", l)
	}
	none(t, "一次变化只推一份", up)
}

// 断网期间被控端的显示器变了，那时的推送没人收：接回以后要补一份。
func TestResume_R044_SendsDisplaysAgain(t *testing.T) {
	n, _ := scaleHost(t)
	startSession(t, n)
	n.mu.Lock()
	delete(n.controls, scaleSession) // 控制端那条流断了
	n.mu.Unlock()
	report(t, n, screen(1, 200))
	ctx, cancel := context.WithCancel(fromAddr(scaleAddr))
	defer cancel()
	s := &sentTo[peerpb.ControlUpdate]{ctx: ctx, ch: make(chan *peerpb.ControlUpdate, 4)}
	go func() {
		_ = (&peerServer{n: n}).RequestControl(&peerpb.ControlRequest{RequestId: scaleSession, Resume: true}, s)
	}()
	if u := next(t, s.ch); u.GetResumed() == nil {
		t.Fatalf("接回后第一条该是 Resumed：%v", u)
	}
	if p := percentOf(next(t, s.ch).GetDisplays()); len(p) != 1 || p[0] != 200 {
		t.Fatalf("接回后没补上断网时的变化：%v", p)
	}
}

// 用连接码连来的（R-036）没有设备列表，这条流是它知道对方显示器的唯一途径；改缩放也要能用。
func TestDisplayScale_R044_DirectSession(t *testing.T) {
	identity := func(name string) pairing.Identity {
		id, err := pairing.LoadIdentity(pairing.FileStore(filepath.Join(t.TempDir(), name)))
		if err != nil {
			t.Fatal(err)
		}
		return id
	}
	guest := identity("guest.json")
	b, _ := pem.Decode([]byte(guest.CertPEM))
	always := mustAlways(t)
	if err := always.Set(direct.PersonID(b.Bytes), "dave", true, listT0); err != nil { // 总是允许：不用 PIN、不弹窗，用例短
		t.Fatal(err)
	}
	n := New(Options{Net: &stubNet{st: onet.State{LoggedIn: true, Self: onet.Node{ID: "self", UserID: "alice"}}},
		Clock: clock.NewFake(listT0), Log: slog.New(slog.NewTextHandler(io.Discard, nil)), System: quietSystem{}, OS: "win",
		Settings: config.Settings{AllowControl: true, DirectOn: true}, Identity: identity("host.json"), Always: always,
		PublicIPv6: func() (netip.Addr, bool) { return netip.IPv6Loopback(), true }})
	n.reconcileDirect()
	t.Cleanup(func() { n.closeDirect("") })
	report(t, n, screen(1, 150))
	cmds := hostProcess(n)
	fp, _ := n.serverCodeFP()
	c := dialDirect(t, n, guest, fp)
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	st, err := c.RequestControl(ctx, &peerpb.ControlRequest{RequestId: scaleSession, StreamClientCertSha256: "fp"})
	if err != nil {
		t.Fatal(err)
	}
	eventually(t, "提示条", func() bool { n.mu.Lock(); defer n.mu.Unlock(); return n.banner != nil })
	showBanner(n)
	u, err := st.Recv()
	if err != nil || len(u.GetAllowed().GetDisplays()) != 1 || u.GetAllowed().Displays[0].Name != "显示器 1（主）" {
		t.Fatalf("放行时没带显示器：%v %v", u, err)
	}
	done := make(chan string, 1)
	go func() {
		ack, err := c.SetDisplayScale(ctx, scaleReq("c1", 1, 200))
		if err != nil {
			done <- err.Error()
			return
		}
		done <- ack.Code
	}()
	next(t, cmds)
	finish(t, n, "c1", "", screen(1, 200))
	if code := next(t, done); code != "" {
		t.Fatalf("公网直连的会话改不了缩放：%s", code)
	}
	if u, err = st.Recv(); err != nil || u.GetDisplays().GetDisplays()[0].Scale.GetPercent() != 200 {
		t.Fatalf("公网直连的控制端没看到新的一档：%v %v", u, err)
	}
}

// ---- 控制端 ----

// sentTo 是只会发的服务端流：发出去的进 ch。
type sentTo[T any] struct {
	grpc.ServerStream
	ctx context.Context
	ch  chan *T
}

func (s *sentTo[T]) Context() context.Context { return s.ctx }
func (s *sentTo[T]) Send(m *T) error          { s.ch <- m; return nil }

// scalePeer 是扮演被控端的服务：RequestControl 发 updates 里的，改缩放的请求记进 asked、回 code。
type scalePeer struct {
	stubPeer
	updates chan *peerpb.ControlUpdate
	asked   chan *peerpb.SetDisplayScaleRequest
	code    string
}

func (p *scalePeer) RequestControl(_ *peerpb.ControlRequest, s grpc.ServerStreamingServer[peerpb.ControlUpdate]) error {
	return pump(s.Context(), p.updates, s.Send)
}

func (p *scalePeer) SetDisplayScale(_ context.Context, r *peerpb.SetDisplayScaleRequest) (*peerpb.Ack, error) {
	p.asked <- r
	return &peerpb.Ack{Code: p.code}, nil
}

// dialNet 是把所有拨号都接到 addr 的假组网。
type dialNet struct {
	stubNet
	addr string
}

func (d *dialNet) Dial(ctx context.Context, _ string, _ int) (stdnet.Conn, error) {
	return (&stdnet.Dialer{}).DialContext(ctx, "tcp", d.addr)
}

// scaleController 是控制端：设备列表里有一台被控电脑，拨过去到 register 注册的服务上。
func scaleController(t *testing.T, register func(*grpc.Server)) *Node {
	t.Helper()
	n := New(Options{Net: &dialNet{addr: startPeer(t, register)}, Clock: clock.NewFake(listT0),
		Log: slog.New(slog.NewTextHandler(io.Discard, nil)), System: quietSystem{}, OS: "win"})
	n.addLive(onet.Node{ID: "n-office", Name: "办公室电脑", UserID: "alice", Addr: scaleAddr, Online: true}, "i-office")
	return n
}

// connect 是主界面点连接，返回 Connect 流上收到的消息。
func connect(t *testing.T, n *Node) <-chan *ipcpb.ConnectUpdate {
	t.Helper()
	ctx, cancel := context.WithCancel(context.Background())
	s := &sentTo[ipcpb.ConnectUpdate]{ctx: ctx, ch: make(chan *ipcpb.ConnectUpdate, 16)}
	done := make(chan struct{})
	go func() {
		defer close(done)
		_ = (&ipcServer{n: n}).Connect(&ipcpb.ConnectRequest{DeviceId: "i-office"}, s)
	}()
	t.Cleanup(func() { cancel(); <-done })
	return s.ch
}

func peerDisplays(percent uint32) []*peerpb.Display {
	return []*peerpb.Display{{Index: 1, Primary: true, Name: "显示器 1（主）", Width: 3840, Height: 2160,
		Scale: &peerpb.DisplayScale{Percent: percent}, RecommendedScale: &peerpb.DisplayScale{Percent: 150},
		ScaleSteps: []*peerpb.DisplayScale{{Percent: 100}, {Percent: 150}, {Percent: 200}, {LooksLikeWidth: 1440, LooksLikeHeight: 900}}}}
}

func uiDisplaysWant(percent uint32) *ipcpb.DisplayList {
	return &ipcpb.DisplayList{Displays: []*ipcpb.Display{{Index: 1, Primary: true, Name: "显示器 1（主）", Width: 3840, Height: 2160,
		Scale: &ipcpb.DisplayScale{Percent: percent}, RecommendedScale: &ipcpb.DisplayScale{Percent: 150},
		ScaleSteps: []*ipcpb.DisplayScale{{Percent: 100}, {Percent: 150}, {Percent: 200}, {LooksLikeWidth: 1440, LooksLikeHeight: 900}}}}}
}

func TestConnect_R044_UIGetsDisplaysAndUpdates(t *testing.T) {
	p := &scalePeer{updates: make(chan *peerpb.ControlUpdate, 16)}
	n := scaleController(t, func(s *grpc.Server) { registerPeer(s, p) })
	list := func(percent uint32) *peerpb.ControlUpdate {
		return &peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Displays{Displays: &peerpb.DisplayList{Displays: peerDisplays(percent)}}}
	}
	ui := connect(t, n)
	p.updates <- list(100) // 放行以前就来的：对方不该发，不收
	p.updates <- &peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Allowed{Allowed: &peerpb.Allowed{GrantToken: "g", Displays: peerDisplays(150)}}}
	g := next(t, ui).GetGrant()
	if g == nil || !proto.Equal(&ipcpb.DisplayList{Displays: g.Displays}, uiDisplaysWant(150)) {
		t.Fatalf("放行没把显示器带给主界面：%v", g)
	}
	p.updates <- list(200)
	if l := next(t, ui).GetDisplays(); !proto.Equal(l, uiDisplaysWant(200)) {
		t.Fatalf("变了以后主界面收到的不对：%v", l)
	}
	if g.Displays[0].Scale.Percent != 150 {
		t.Fatal("改了已经交给主界面的那份放行：两条流会同时读写它")
	}
	// 同一台电脑再点连接：回的是那次会话的放行，显示器是最新的
	again := next(t, connect(t, n)).GetGrant()
	if again.GetGrantToken() != "g" || !proto.Equal(&ipcpb.DisplayList{Displays: again.Displays}, uiDisplaysWant(200)) {
		t.Fatalf("接回已有会话的主界面拿到的是旧的：%v", again)
	}
}

func TestDeviceList_R044_CarriesScale(t *testing.T) {
	n, _ := listNode(t, onet.Node{ID: "n-office", UserID: "alice", Online: true})
	// 第二块来自旧版本被控端（或正用着自定义缩放）：没有缩放，不能变成 0%，界面靠这个决定不显示这一项
	n.addLive(onet.Node{ID: "n-office"}, "i-office").status.Displays = append(peerDisplays(150), &peerpb.Display{Index: 2})
	want := uiDisplaysWant(150)
	want.Displays = append(want.Displays, &ipcpb.Display{Index: 2})
	if d := n.deviceList().Devices[1]; !proto.Equal(&ipcpb.DisplayList{Displays: d.Displays}, want) {
		t.Fatalf("设备列表里的显示器不对：%v", d.Displays)
	}
}

// askFromUI 是主界面在显示器面板里点了一档。
func askFromUI(t *testing.T, n *Node, rid string) *ipcpb.Result {
	t.Helper()
	r, err := (&ipcServer{n: n}).SetDisplayScale(context.Background(), &ipcpb.SetDisplayScaleRequest{RequestId: rid, DisplayIndex: 1,
		Scale: &ipcpb.DisplayScale{LooksLikeWidth: 1440, LooksLikeHeight: 900}})
	if err != nil {
		t.Fatal(err)
	}
	return r
}

func TestSetDisplayScale_R044_ForwardsToControlledPeer(t *testing.T) {
	p := &scalePeer{asked: make(chan *peerpb.SetDisplayScaleRequest, 4), code: "SCALE_FAILED"}
	n := scaleController(t, func(s *grpc.Server) { registerPeer(s, p) })
	o := &outgoing{addr: scaleAddr}
	n.outgoing["r1"] = o
	if r := askFromUI(t, n, "r1"); r.Code != "NOT_IN_SESSION" {
		t.Fatalf("对方还没放行，回了 %v", r)
	}
	o.granted = true
	if r := askFromUI(t, n, "别的会话"); r.Code != "NOT_IN_SESSION" {
		t.Fatalf("没有这次会话，回了 %v", r)
	}
	none(t, "不在会话中的不该发给对方", p.asked)
	if r := askFromUI(t, n, "r1"); r.Code != "SCALE_FAILED" {
		t.Fatalf("对方回的结果没带给主界面：%v", r)
	}
	askFromUI(t, n, "r1")
	a, b := next(t, p.asked), next(t, p.asked)
	if a.SessionRequestId != "r1" || a.DisplayIndex != 1 || !proto.Equal(a.Scale, &peerpb.DisplayScale{LooksLikeWidth: 1440, LooksLikeHeight: 900}) {
		t.Fatalf("发给对方的不对：%v", a)
	}
	if a.RequestId == "" || a.RequestId == b.RequestId {
		t.Fatalf("两次点击要有各自的编号，否则第二次会被当成重复送达：%q %q", a.RequestId, b.RequestId)
	}
	o.quit = true
	if r := askFromUI(t, n, "r1"); r.Code != "NOT_IN_SESSION" {
		t.Fatalf("已经点了断开，回了 %v", r)
	}
}

// 0.1.49 及以前的被控端没有这个方法；公网直连入口上它们对没放行的方法回 PermissionDenied，这里连同那种入口一起验。
func TestSetDisplayScale_R044_OldHost(t *testing.T) {
	old := func(name string) func(*grpc.Server) {
		return func(s *grpc.Server) {
			d := peerpb.Peer_ServiceDesc
			d.ServiceName, d.Methods = name, nil
			for _, m := range peerpb.Peer_ServiceDesc.Methods {
				if m.MethodName != "SetDisplayScale" {
					d.Methods = append(d.Methods, m)
				}
			}
			s.RegisterService(&d, stubPeer{})
		}
	}
	both := func(s *grpc.Server) { old(peerpb.Peer_ServiceDesc.ServiceName)(s); old(legacyPeerName)(s) }
	for name, addr := range map[string]string{
		"0.1.34 以后": startPeer(t, both),
		"0.1.33 以前": startPeer(t, old(legacyPeerName)),
		"公网直连入口":    startOldDirect(t, both),
	} {
		n := scaleController(t, both)
		n.o.Net = &dialNet{addr: addr}
		n.outgoing["r1"] = &outgoing{addr: scaleAddr, granted: true}
		if r := askFromUI(t, n, "r1"); r.Code != "VERSION_TOO_OLD" || r.Detail != "0.1.50" {
			t.Errorf("%s 的被控端：回了 %v，应为 VERSION_TOO_OLD 0.1.50", name, r)
		}
	}
}

// startOldDirect 起一个像旧版本公网直连入口那样的服务：白名单外的方法由拦截器回 PermissionDenied。
func startOldDirect(t *testing.T, register func(*grpc.Server)) string {
	ln, err := stdnet.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	srv := grpc.NewServer(grpc.UnaryInterceptor(func(context.Context, any, *grpc.UnaryServerInfo, grpc.UnaryHandler) (any, error) {
		return nil, status.Error(codes.PermissionDenied, "公网直连不开放这个方法")
	}))
	register(srv)
	go func() { _ = srv.Serve(ln) }()
	t.Cleanup(srv.Stop)
	return ln.Addr().String()
}

func TestSetDisplayScale_R044_PeerUnreachable(t *testing.T) {
	n, _ := listNode(t) // stubNet 不拨号
	n.outgoing = map[string]*outgoing{"r1": {addr: scaleAddr, granted: true}}
	if r := askFromUI(t, n, "r1"); r.Code != "UNAVAILABLE" {
		t.Fatalf("连不上对方，回了 %v", r)
	}
}
