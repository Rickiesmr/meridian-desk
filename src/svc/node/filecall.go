// 文件传输窗口（R-047）：控制端主界面列出被控电脑的文件夹、两个方向传文件。
// 控制端主界面 ipc.DoFile → 本机组网服务 → peer.DoFile → 被控端组网服务 → 后台模式（ServeFileCalls 领、AnswerFileCall 回）。
//
// 组网服务自己不碰文件：它是系统身份，替控制端读写会绕过电脑前那个用户的权限；后台模式只有他自己的权限，
// 控制端用鼠标在桌面上能打开什么，这里就能传什么，不多。
// 锁屏、登录界面时不做：控制端这时只看得到锁屏画面，后台模式却还以用户身份在跑，照做就等于绕过了锁屏密码。
//
// 每次操作都是一问一答，互不依赖。大文件由控制端主界面同时发出好几段把线路跑满（R-031 那条路一次一段，隔着公网每段
// 白等一个来回），断线后照原样再发一次就能接上，组网服务不记传到哪了。
package node

import (
	"context"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/backoff"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
	"google.golang.org/protobuf/proto"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

const (
	// filesSince 是第一个有文件传输窗口的版本，对方更旧时界面提示要升级到它。
	filesSince = "0.1.52"
	// fileCallReply：等后台模式做完一次操作的最长时间。网络盘、刚休眠的机械盘要十几秒才转起来；
	// Mac 第一次碰「桌面」「文稿」「下载」会弹系统授权框，要等人点。
	fileCallReply = 30 * time.Second
	// fileCallsMax 是同时交给后台模式的操作数上限：主界面最多十几个，多出来的是坏掉或恶意的控制端，不让它堆满内存。
	fileCallsMax = 32
	// fileRedial 是文件连接断了以后最多隔多久重拨。gRPC 默认会越等越久（最长 2 分钟）：断网 50 秒会话已经接回来了，
	// 这条连接还没去试，界面等满 60 秒就把传输判了失败。
	fileRedial = 2 * time.Second
)

// fileCalls 是被控端正在做的文件操作和领活的后台模式。由 Node.mu 保护。
type fileCalls struct {
	agent chan *ipcpb.FileCall             // 后台模式的 ServeFileCalls 流；nil = 没有后台模式在领
	ctx   context.Context                  // 那条流的上下文：派活前重新核对它是不是还在屏幕前（切换用户）
	wait  map[string]chan *ipcpb.FileReply // 交出去还没回的，按本机另编的编号；通道带 1 个缓冲，回的人不用等
}

// ---- 控制端 ----

// DoFile 见 ipc.proto。同一次会话共用一条到对方的连接：每段文件都重新拨号的话，隔着公网一大半时间花在握手上。
func (s *ipcServer) DoFile(ctx context.Context, r *ipcpb.FileCall) (*ipcpb.FileReply, error) {
	n := s.n
	fail := func(code, detail string) (*ipcpb.FileReply, error) {
		return &ipcpb.FileReply{CallId: r.CallId, Code: code, Detail: detail}, nil
	}
	n.mu.Lock()
	o, ok := n.outgoing[r.RequestId]
	if !ok || !o.granted || o.quit {
		n.mu.Unlock()
		return fail("NOT_IN_SESSION", "")
	}
	if o.direct {
		n.mu.Unlock()
		return fail("DIRECT_ONE_WAY", "") // 连接码那条入口只开放控制要用的几个请求（R-036）
	}
	conn := o.files
	n.mu.Unlock()
	if conn == nil {
		var err error
		if conn, err = n.dialFiles(o); err != nil {
			return fail("UNAVAILABLE", "")
		}
	}
	call := &peerpb.FileCall{}
	if err := recode(r, call); err != nil {
		return fail("INTERNAL", "")
	}
	call.CallId = randomID()
	// 比被控端等后台模式的时间多留 5 秒：同时到点的话，对方说得出的原因会被这边的超时盖掉
	ctx, cancel := context.WithTimeout(ctx, fileCallReply+5*time.Second)
	defer cancel()
	ack, err := peerpb.NewPeerClient(conn).DoFile(ctx, call)
	switch {
	case status.Code(err) == codes.Unimplemented:
		return fail("VERSION_TOO_OLD", filesSince)
	case err != nil:
		return fail("UNAVAILABLE", "")
	}
	out := &ipcpb.FileReply{}
	if err := recode(ack, out); err != nil {
		return fail("INTERNAL", "")
	}
	out.CallId = r.CallId
	return out, nil
}

// dialFiles 建这次会话的文件连接；同时来的几次操作只留先建好的那条。
func (n *Node) dialFiles(o *outgoing) (*grpc.ClientConn, error) {
	retry := backoff.DefaultConfig
	retry.MaxDelay = fileRedial
	// 它自己要拿 mu，不能持着锁调
	conn, err := n.dialPeer(o.addr, grpc.WithConnectParams(grpc.ConnectParams{Backoff: retry, MinConnectTimeout: 5 * time.Second}))
	if err != nil {
		return nil, err
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	switch {
	case o.files != nil:
		_ = conn.Close()
	case o.filesOver: // 拨的时候会话结束了：不留没人关的连接
		_ = conn.Close()
		return nil, status.Error(codes.Canceled, "会话已结束")
	default:
		o.files = conn
	}
	return o.files, nil
}

// closeFiles 收掉一次会话的文件连接（Connect 流结束时调）。调用方持有 mu。
func (o *outgoing) closeFiles() {
	o.filesOver = true
	if o.files != nil {
		_ = o.files.Close()
		o.files = nil
	}
}

// recode 在 ipc.proto 和 peer.proto 的同形消息之间转换：两边字段编号一样，按字节转，不逐个字段抄
// （加了字段忘了抄会悄悄丢掉）。filecall_test.go 核对两边的定义没走样。
func recode(from, to proto.Message) error {
	b, err := proto.Marshal(from)
	if err != nil {
		return err
	}
	return proto.Unmarshal(b, to)
}

// ---- 被控端 ----

// DoFile 见 peer.proto。只认当前会话的控制端；会话按准入状态机里的编号和地址认（同 SetDisplayScale），所以没放行、
// 提示条没显示好之前不收。
func (s *peerServer) DoFile(ctx context.Context, r *peerpb.FileCall) (*peerpb.FileReply, error) {
	addr, _, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	fail := func(code string) (*peerpb.FileReply, error) {
		return &peerpb.FileReply{CallId: r.CallId, Code: code}, nil
	}
	if r.Op == nil || r.GetSessionEnded() || len(r.GetWrite().GetData()) > ChunkLimit || r.GetRead().GetLength() > ChunkLimit {
		return fail("PERMISSION_DENIED") // “会话结束”只由本机组网服务说
	}
	call := &ipcpb.FileCall{}
	if err := recode(r, call); err != nil {
		return fail("INTERNAL")
	}
	n := s.n
	id := randomID() // 另编一个：对方的编号可能和别的撞上，拿走别人的结果
	call.CallId = id
	done, code := n.askFiles(addr, call)
	if code != "" {
		return fail(code)
	}
	defer func() {
		n.mu.Lock()
		delete(n.files.wait, id)
		n.mu.Unlock()
	}()
	t := time.NewTimer(fileCallReply)
	defer t.Stop()
	select {
	case got := <-done:
		// 做的这会儿会话可能结束、屏幕可能锁了：读到的内容不再交出去
		n.mu.Lock()
		code := n.fileRefusalLocked(addr, r.RequestId)
		n.mu.Unlock()
		if code != "" {
			return fail(code)
		}
		out := &peerpb.FileReply{}
		if err := recode(got, out); err != nil {
			return fail("INTERNAL")
		}
		out.CallId = r.CallId
		return out, nil
	case <-t.C:
		n.o.Log.Warn("后台模式没回文件操作的结果", "request", r.RequestId)
		return fail("UNAVAILABLE")
	case <-ctx.Done():
		return nil, ctx.Err()
	}
}

// fileRefusalLocked 说 addr 那台电脑现在能不能动这台电脑的文件，不能时返回错误码。调用方持有 mu。
func (n *Node) fileRefusalLocked(addr, rid string) string {
	cur, ok := n.adm.Session()
	switch {
	case !ok || string(cur.Addr) != addr || string(cur.ID) != rid:
		return "NOT_IN_SESSION"
	case cur.From.Direct:
		return "DIRECT_ONE_WAY"
	case admissionConsole(n.console) != admission.ConsoleDesktop:
		return "HOST_LOCKED"
	}
	return ""
}

// askFiles 核对一次文件操作，交给后台模式，返回等结果的通道；不做时返回错误码。
func (n *Node) askFiles(addr string, call *ipcpb.FileCall) (<-chan *ipcpb.FileReply, string) {
	n.mu.Lock()
	defer n.mu.Unlock()
	if code := n.fileRefusalLocked(addr, call.RequestId); code != "" {
		return nil, code
	}
	// 电脑前换了用户：先前那个用户的后台模式还连着，照派就是拿他的身份读写。让它走，屏幕前那个的会自己来领
	if n.files.agent != nil && !n.consoleAgent(n.files.ctx) {
		n.dropFileAgentLocked()
	}
	if n.files.agent == nil || len(n.files.wait) >= fileCallsMax {
		return nil, "UNAVAILABLE"
	}
	done := make(chan *ipcpb.FileReply, 1)
	select {
	case n.files.agent <- call:
	default:
		return nil, "UNAVAILABLE" // 缓冲比上限大，走到这里说明后台模式卡住了
	}
	if n.files.wait == nil {
		n.files.wait = map[string]chan *ipcpb.FileReply{}
	}
	n.files.wait[call.CallId] = done
	return done, ""
}

// ServeFileCalls 见 ipc.proto。后来的后台模式顶掉先来的：先来的是升级时没退干净的旧进程（同 node.ensureAgent），
// 或电脑前换了用户。前一种正常结束，它就不再来；后一种报错结束，它每秒再来问一次，换回他时接得上。
func (s *ipcServer) ServeFileCalls(_ *ipcpb.Empty, stream grpc.ServerStreamingServer[ipcpb.FileCall]) error {
	n := s.n
	if !n.consoleAgent(stream.Context()) {
		return status.Error(codes.PermissionDenied, "只接受当前控制台会话里的后台模式")
	}
	ch := make(chan *ipcpb.FileCall, fileCallsMax*2) // 留出“会话结束”的位置
	n.mu.Lock()
	n.dropFileAgentLocked()
	n.files.agent, n.files.ctx = ch, stream.Context()
	n.mu.Unlock()
	defer func() {
		n.mu.Lock()
		if n.files.agent == ch {
			n.dropFileAgentLocked()
		}
		n.mu.Unlock()
	}()
	if err := pump(stream.Context(), ch, stream.Send); err != nil {
		return err
	}
	if !n.consoleAgent(stream.Context()) {
		return status.Error(codes.PermissionDenied, "电脑前换了用户")
	}
	return nil
}

// dropFileAgentLocked 不再给现在这个后台模式派活，它没回的都算没做成（控制端会照原样再发）。调用方持有 mu。
func (n *Node) dropFileAgentLocked() {
	if n.files.agent == nil {
		return
	}
	close(n.files.agent)
	n.files.agent, n.files.ctx = nil, nil
	for id := range n.files.wait {
		n.answerFileLocked(&ipcpb.FileReply{CallId: id, Code: "UNAVAILABLE"})
	}
}

// answerFileLocked 把结果交给等着的那次操作；不认识、已经回过的编号忽略。调用方持有 mu。
func (n *Node) answerFileLocked(r *ipcpb.FileReply) {
	if done := n.files.wait[r.CallId]; done != nil {
		delete(n.files.wait, r.CallId)
		done <- r
	}
}

// AnswerFileCall 见 ipc.proto。
func (s *ipcServer) AnswerFileCall(ctx context.Context, r *ipcpb.FileReply) (*ipcpb.Result, error) {
	n := s.n
	if !n.consoleAgent(ctx) {
		return &ipcpb.Result{Code: "PERMISSION_DENIED"}, nil
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	n.answerFileLocked(r)
	return &ipcpb.Result{}, nil
}

// endFilesLocked 会话结束：没回的不等了，叫后台模式删掉半截文件。调用方持有 mu。
func (n *Node) endFilesLocked(rid string) {
	for id := range n.files.wait {
		n.answerFileLocked(&ipcpb.FileReply{CallId: id, Code: "NOT_IN_SESSION"})
	}
	if n.files.agent != nil {
		select {
		case n.files.agent <- &ipcpb.FileCall{RequestId: rid, Op: &ipcpb.FileCall_SessionEnded{SessionEnded: true}}:
		default: // 后台模式卡住了；它碰到下一次会话的第一个操作时会先清（agent/fileserver.cpp）
		}
	}
}
