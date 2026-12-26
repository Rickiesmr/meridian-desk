// 文件传输窗口的把关（node/filecall.go，R-047，T-R047-1）：谁能在被控电脑上读写文件、锁屏时、会话结束时、
// 后台模式不在或换了一个时。端到端在 tests/acceptance/test_file_window.py，真读写文件在 tools/dev/filestore_test.py。
package node

import (
	"context"
	"sync/atomic"
	"testing"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/credentials"
	"google.golang.org/grpc/peer"
	"google.golang.org/grpc/status"
	"google.golang.org/protobuf/reflect/protoreflect"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/guard"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

// fileAgent 让一个后台模式来领文件操作，返回它收到的操作；t 结束时断开。
func fileAgent(t *testing.T, n *Node) (<-chan *ipcpb.FileCall, context.CancelFunc) {
	t.Helper()
	n.o.InsecureLocal = true // 调用方是不是后台模式另有测试（local_test.go）
	ctx, cancel := context.WithCancel(context.Background())
	got, done := make(chan *ipcpb.FileCall, 64), make(chan struct{})
	n.mu.Lock()
	before := n.files.agent
	n.mu.Unlock()
	go func() {
		defer close(done)
		_ = (&ipcServer{n: n}).ServeFileCalls(&ipcpb.Empty{}, &callStream{ctx: ctx, got: got})
	}()
	eventually(t, "后台模式来领文件操作", func() bool {
		n.mu.Lock()
		defer n.mu.Unlock()
		return n.files.agent != nil && n.files.agent != before
	})
	stop := func() { cancel(); <-done }
	t.Cleanup(stop)
	return got, stop
}

type callStream struct {
	grpc.ServerStream
	ctx context.Context
	got chan *ipcpb.FileCall
}

func (s *callStream) Context() context.Context     { return s.ctx }
func (s *callStream) Send(c *ipcpb.FileCall) error { s.got <- c; return nil }
func listCall(rid string) *peerpb.FileCall {
	return &peerpb.FileCall{CallId: "对方的编号", RequestId: rid, Op: &peerpb.FileCall_List{List: &peerpb.FileList{Path: "D:/"}}}
}

// doFile 从 addr 那台电脑发一次文件操作。
func doFile(n *Node, addr string, c *peerpb.FileCall) <-chan *peerpb.FileReply {
	out := make(chan *peerpb.FileReply, 1)
	go func() {
		r, err := (&peerServer{n: n}).DoFile(fromAddr(addr), c)
		if err != nil {
			r = &peerpb.FileReply{Code: err.Error()}
		}
		out <- r
	}()
	return out
}

func answer(t *testing.T, n *Node, r *ipcpb.FileReply) {
	t.Helper()
	if _, err := (&ipcServer{n: n}).AnswerFileCall(context.Background(), r); err != nil {
		t.Fatal(err)
	}
}

func TestDoFile_R047_OnlyCurrentController(t *testing.T) {
	n, _ := scaleHost(t)
	calls, _ := fileAgent(t, n)
	if r := next(t, doFile(n, scaleAddr, listCall(scaleSession))); r.Code != "NOT_IN_SESSION" {
		t.Fatalf("还没有会话，回了 %v", r)
	}
	startSession(t, n)
	for name, c := range map[string]struct{ addr, rid string }{"别的电脑": {"100.64.0.3", scaleSession}, "别的会话": {scaleAddr, "r9"}} {
		if r := next(t, doFile(n, c.addr, listCall(c.rid))); r.Code != "NOT_IN_SESSION" {
			t.Errorf("%s：回了 %v", name, r)
		}
	}
	none(t, "不该交给后台模式", calls)

	got := doFile(n, scaleAddr, listCall(scaleSession))
	c := next(t, calls)
	if c.GetList().GetPath() != "D:/" || c.RequestId != scaleSession || c.CallId == "对方的编号" {
		t.Fatalf("交给后台模式的不对（编号要在本机另编）：%v", c)
	}
	answer(t, n, &ipcpb.FileReply{CallId: "没人在等", Code: "INTERNAL"})
	answer(t, n, &ipcpb.FileReply{CallId: c.CallId, Entries: []*ipcpb.FileEntry{{Name: "a.txt", Kind: "file", Size: 3}}})
	if r := next(t, got); r.Code != "" || r.CallId != "对方的编号" || len(r.Entries) != 1 || r.Entries[0].Size != 3 {
		t.Fatalf("结果没原样回去：%v", r)
	}
}

func TestDoFile_R047_BadCallsRefused(t *testing.T) {
	n, _ := scaleHost(t)
	calls, _ := fileAgent(t, n)
	startSession(t, n)
	for name, c := range map[string]*peerpb.FileCall{
		"没写要做什么":    {RequestId: scaleSession},
		"冒充会话结束":    {RequestId: scaleSession, Op: &peerpb.FileCall_SessionEnded{SessionEnded: true}},
		"一段超过 1 MB": {RequestId: scaleSession, Op: &peerpb.FileCall_Write{Write: &peerpb.FileWrite{Data: make([]byte, ChunkLimit+1)}}},
		"一次读太多":     {RequestId: scaleSession, Op: &peerpb.FileCall_Read{Read: &peerpb.FileRead{Length: ChunkLimit + 1}}},
	} {
		if r := next(t, doFile(n, scaleAddr, c)); r.Code != "PERMISSION_DENIED" {
			t.Errorf("%s：回了 %v", name, r)
		}
	}
	none(t, "不该交给后台模式", calls)
}

// 锁屏、没人登录时控制端只看得到锁屏画面，不能借后台模式绕过密码读文件。
func TestDoFile_R047_LockedScreen(t *testing.T) {
	n, _ := scaleHost(t)
	calls, _ := fileAgent(t, n)
	startSession(t, n)
	for _, c := range []guard.Console{guard.ConsoleLocked, guard.ConsoleNoUser} {
		n.mu.Lock()
		n.console = c
		n.mu.Unlock()
		if r := next(t, doFile(n, scaleAddr, listCall(scaleSession))); r.Code != "HOST_LOCKED" {
			t.Errorf("%v：回了 %v", c, r)
		}
	}
	none(t, "锁屏时不该交给后台模式", calls)
}

func TestDoFile_R047_SessionEnds(t *testing.T) {
	n, clk := scaleHost(t)
	calls, _ := fileAgent(t, n)
	startSession(t, n)
	got := doFile(n, scaleAddr, listCall(scaleSession))
	next(t, calls)
	n.handle(admission.HostEnded{Now: clk.Now()})
	n.handle(admission.Kicked{FP: "fp", Now: clk.Now()})
	if r := next(t, got); r.Code != "NOT_IN_SESSION" {
		t.Fatalf("会话结束时没做完的回了 %v", r)
	}
	if c := next(t, calls); !c.GetSessionEnded() {
		t.Fatalf("要叫后台模式删掉半截文件，收到 %v", c)
	}
	if r := next(t, doFile(n, scaleAddr, listCall(scaleSession))); r.Code != "NOT_IN_SESSION" {
		t.Fatalf("会话结束以后，回了 %v", r)
	}
}

func TestDoFile_R047_AgentGoneOrReplaced(t *testing.T) {
	n, _ := scaleHost(t)
	startSession(t, n)
	if r := next(t, doFile(n, scaleAddr, listCall(scaleSession))); r.Code != "UNAVAILABLE" {
		t.Fatalf("没有后台模式，回了 %v", r)
	}
	old, _ := fileAgent(t, n)
	got := doFile(n, scaleAddr, listCall(scaleSession))
	next(t, old)
	fresh, stop := fileAgent(t, n) // 升级后新的来了：旧的没回的算没做成，之后都交给新的
	if r := next(t, got); r.Code != "UNAVAILABLE" {
		t.Fatalf("旧后台模式没回的，回了 %v", r)
	}
	got = doFile(n, scaleAddr, listCall(scaleSession))
	c := next(t, fresh)
	none(t, "旧的不该再收到", old)
	stop()
	if r := next(t, got); r.Code != "UNAVAILABLE" {
		t.Fatalf("后台模式退出时没回的，回了 %v", r)
	}
	answer(t, n, &ipcpb.FileReply{CallId: c.CallId}) // 迟到的回报不出错
}

// switchable 是一个能换到后台去的登录用户（快速切换用户）。
type switchable struct {
	credentials.AuthInfo
	front atomic.Bool
}

func (s *switchable) ConsoleAgent() bool { return s.front.Load() }

// 电脑前换了用户：不能再拿先前那个用户的身份读写；他的后台模式要报错结束，它才会一直来问、换回来时接得上。
func TestDoFile_R047_UserSwitched(t *testing.T) {
	n, _ := scaleHost(t)
	startSession(t, n)
	who := &switchable{}
	who.front.Store(true)
	ctx, cancel := context.WithCancel(peer.NewContext(context.Background(), &peer.Peer{AuthInfo: who}))
	defer cancel()
	calls, over := make(chan *ipcpb.FileCall, 4), make(chan error, 1)
	go func() { over <- (&ipcServer{n: n}).ServeFileCalls(&ipcpb.Empty{}, &callStream{ctx: ctx, got: calls}) }()
	eventually(t, "后台模式来领", func() bool { n.mu.Lock(); defer n.mu.Unlock(); return n.files.agent != nil })
	who.front.Store(false)
	if r := next(t, doFile(n, scaleAddr, listCall(scaleSession))); r.Code != "UNAVAILABLE" {
		t.Fatalf("回了 %v", r)
	}
	none(t, "不该交给后台那个用户", calls)
	if err := next(t, over); status.Code(err) != codes.PermissionDenied {
		t.Fatalf("要报错结束，得到 %v", err)
	}
}

// 做到一半锁屏：读到的内容不交出去。
func TestDoFile_R047_LockedWhileReading(t *testing.T) {
	n, _ := scaleHost(t)
	calls, _ := fileAgent(t, n)
	startSession(t, n)
	got := doFile(n, scaleAddr, listCall(scaleSession))
	c := next(t, calls)
	n.mu.Lock()
	n.console = guard.ConsoleLocked
	n.mu.Unlock()
	answer(t, n, &ipcpb.FileReply{CallId: c.CallId, Entries: []*ipcpb.FileEntry{{Name: "a.txt"}}})
	if r := next(t, got); r.Code != "HOST_LOCKED" || len(r.Entries) != 0 {
		t.Fatalf("锁屏后还交出了内容：%v", r)
	}
}

// ---- 控制端 ----

type filePeer struct {
	peerpb.UnimplementedPeerServer
	asked chan *peerpb.FileCall
}

func (p *filePeer) DoFile(_ context.Context, c *peerpb.FileCall) (*peerpb.FileReply, error) {
	p.asked <- c
	return &peerpb.FileReply{CallId: c.CallId, Data: []byte("内容"), Size: 6}, nil
}

func fileFromUI(t *testing.T, n *Node, rid string) *ipcpb.FileReply {
	t.Helper()
	r, err := (&ipcServer{n: n}).DoFile(context.Background(), &ipcpb.FileCall{CallId: "界面", RequestId: rid,
		Op: &ipcpb.FileCall_Read{Read: &ipcpb.FileRead{Path: "D:/a.txt", Offset: 7, Length: 9}}})
	if err != nil {
		t.Fatal(err)
	}
	if r.CallId != "界面" {
		t.Fatalf("回复没带界面自己的编号：%v", r)
	}
	return r
}

func TestDoFile_R047_ForwardsToControlledPeer(t *testing.T) {
	p := &filePeer{asked: make(chan *peerpb.FileCall, 4)}
	n := scaleController(t, func(s *grpc.Server) { registerPeer(s, p) })
	o := &outgoing{addr: scaleAddr, done: make(chan struct{})}
	n.outgoing["r1"] = o
	if r := fileFromUI(t, n, "r1"); r.Code != "NOT_IN_SESSION" {
		t.Fatalf("对方还没放行，回了 %v", r)
	}
	o.granted, o.direct = true, true
	if r := fileFromUI(t, n, "r1"); r.Code != "DIRECT_ONE_WAY" {
		t.Fatalf("公网直连，回了 %v", r)
	}
	none(t, "不该发给对方", p.asked)
	o.direct = false
	if r := fileFromUI(t, n, "r1"); r.Code != "" || string(r.Data) != "内容" || r.Size != 6 {
		t.Fatalf("对方回的没带给界面：%v", r)
	}
	if c := next(t, p.asked); c.RequestId != "r1" || c.GetRead().GetPath() != "D:/a.txt" || c.GetRead().GetOffset() != 7 || c.GetRead().GetLength() != 9 {
		t.Fatalf("发给对方的不对：%v", c)
	}
	conn := o.files
	fileFromUI(t, n, "r1")
	if o.files != conn || conn == nil {
		t.Fatal("同一次会话要共用一条连接")
	}
	n.dropOutgoing("r1", o)
	if o.files != nil {
		t.Fatal("会话结束要关掉文件连接")
	}
}

func TestDoFile_R047_OldHost(t *testing.T) {
	n := scaleController(t, func(s *grpc.Server) { registerPeer(s, peerpb.UnimplementedPeerServer{}) })
	n.outgoing["r1"] = &outgoing{addr: scaleAddr, granted: true}
	if r := fileFromUI(t, n, "r1"); r.Code != "VERSION_TOO_OLD" || r.Detail != filesSince {
		t.Fatalf("旧版本被控端，回了 %v", r)
	}
}

// recode 按字节转：两份协议里的同名消息必须逐个字段一样，改了一边忘了另一边在这里拦下。
func TestFileMessages_R047_SameOnBothSides(t *testing.T) {
	a, b := ipcpb.File_ipc_proto.Messages(), peerpb.File_peer_proto.Messages()
	for _, name := range []protoreflect.Name{"FileCall", "FileList", "FileMakeDir", "FileRead", "FileWriteBegin", "FileWrite",
		"FileWriteEnd", "FileAbort", "FileEntry", "FileReply"} {
		x, y := a.ByName(name), b.ByName(name)
		if x == nil || y == nil || x.Fields().Len() != y.Fields().Len() {
			t.Errorf("%s 两边不一样", name)
			continue
		}
		for i := range x.Fields().Len() {
			f := x.Fields().Get(i)
			g := y.Fields().ByNumber(f.Number())
			if g == nil || g.Name() != f.Name() || g.Kind() != f.Kind() || g.Cardinality() != f.Cardinality() {
				t.Errorf("%s.%s 两边不一样", name, f.Name())
			}
		}
	}
	if fileCallReply <= 10*time.Second {
		t.Error("休眠的机械盘转起来要十来秒，等的时间不能更短")
	}
}
