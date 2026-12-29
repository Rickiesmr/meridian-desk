// 会话中的功能：被控端显示器的回报和切换、两端剪贴板文本同步（R-007、D-13，K-04）。
// 规则见 design.md「剪贴板和显示器（D-13）」：只在会话中、只认会话的另一端、只文本、≤ 1 MB；内容不落盘、不进日志。
package node

import (
	"context"
	"fmt"
	"unicode/utf8"

	"google.golang.org/grpc"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/protocol/hostctlpb"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

// ClipboardLimit 是一次同步的剪贴板文本上限（单向门 U-9）。设备间消息上限 2 MB（评审 G9），留出余量。
const ClipboardLimit = 1024 * 1024

// ClipboardImageLimit 是一次同步的剪贴板图片上限（2026-12-11 用户要截图能粘到对方，U-9 放宽到图片）。
// 和文本一样留在 2 MB 消息上限以内；发送方主界面先压成 JPEG、缩小到放得下（src/app/session/clipboardsync.cpp）。
const ClipboardImageLimit = 1536 * 1024

// outgoing 是控制端一条还开着的 Connect（本机发起的一次请求）。
type outgoing struct {
	addr    string                    // 对端组网地址：Cancel、Disconnect、切显示器、剪贴板都转给它；公网直连时是“[v6]:端口”
	direct  bool                      // 用连接码连的（R-036）
	granted bool                      // 收到放行后才算会话中，之前对方推来的剪贴板不收
	clip    chan *ipcpb.ClipboardText // 对方推来的剪贴板，Connect 流转给发起这次会话的主界面
	seq     uint64                    // 收到的对方剪贴板最大序号：乱序到达的旧内容丢掉
	file    chan *ipcpb.FileChunk     // 对方拖来的文件块（R-031，peer.PushFileChunk 收下后放进来），Connect 流转给主界面
	recv    map[string]uint64         // 正在收的文件：传输编号 → 下一块的起点（node/sendfile.go）
	playing bool                      // 串流窗口最近一次回报有画面（ipc.ReportStream，R-018）；没回报过算有
	quit    bool                      // 主界面点了断开：不再重连
	poke    chan struct{}             // 上面两个变了，叫醒 follow
	grant   *ipcpb.Grant              // 对方给的放行：同一台电脑再点连接时原样交给主界面（design.md「请求控制和放行」第 0 条）
	end     *ipcpb.Result             // Connect 流的最后一条 Ended，会话结束后也告诉第 0 条接进来的那条流
	done    chan struct{}             // 发起这次会话的 Connect 结束时关闭
	offers  map[string]bool           // 主界面放进文件传输面板的文件编号（R-035）：被控端只能要这里面的
	want    chan *ipcpb.FileRequest   // 被控端点了下载（peer.RequestFile 收下后放进来），Connect 流转给主界面去发
	// peerOffers 是被控端放上的文件编号（R-035 反方向，被控端上复制的文件）：FetchFile 只能要这里面的
	peerOffers map[string]bool
	peerList   chan *ipcpb.FileOffers // 被控端放上的清单，Connect 流转给主界面；只留最新一份（缓冲 1，满了先扔旧的）
	files      *grpc.ClientConn       // 文件传输窗口用的连接（R-047，node/filecall.go），第一次操作时拨，会话结束时关
	filesOver  bool                   // 会话结束了，不再建文件连接
}

// ---- 显示器 ----

// displaysLocked 是推流进程最近回报的显示器（hostctl.ReportDisplays），带上统一的显示名。
// 推流进程还没报（Mac 没人登录、刚启动）时为空，列表上显示器数量为 0，不能切换。
func (n *Node) displaysLocked() []*peerpb.Display {
	out := make([]*peerpb.Display, 0, len(n.displays))
	for _, d := range n.displays {
		name := fmt.Sprintf("显示器 %d", d.Index)
		if d.Primary {
			name += "（主）"
		}
		p := &peerpb.Display{Index: d.Index, Primary: d.Primary, Width: d.Width, Height: d.Height, Name: name,
			Scale: peerScale(d.Scale), RecommendedScale: peerScale(d.RecommendedScale)}
		for _, s := range d.ScaleSteps {
			p.ScaleSteps = append(p.ScaleSteps, peerScale(s))
		}
		out = append(out, p)
	}
	return out
}

// ReportDisplays 记下推流进程能采集的显示器，有变化就推状态、推给会话的控制端，别人列表和串流工具条随即更新。
func (s *hostServer) ReportDisplays(_ context.Context, r *hostctlpb.Displays) (*hostctlpb.Empty, error) {
	n := s.n
	n.mu.Lock()
	changed := n.setDisplaysLocked(r.Displays)
	n.mu.Unlock()
	n.o.Log.Info("推流进程回报显示器", "count", len(r.Displays), "changed", changed)
	if changed {
		n.pushStatus()
	}
	return &hostctlpb.Empty{}, nil
}

// SwitchDisplay 是串流工具条上的“切换显示器”：控制端组网服务给这次切换起编号，转给对方的 peer.SwitchDisplay。
func (s *ipcServer) SwitchDisplay(ctx context.Context, r *ipcpb.SwitchDisplayRequest) (*ipcpb.Result, error) {
	return s.n.forward(r.RequestId, func(c peerpb.PeerClient) (*peerpb.Ack, error) {
		return c.SwitchDisplay(ctx, &peerpb.SwitchDisplayRequest{RequestId: randomID(), DisplayIndex: r.DisplayIndex,
			SessionRequestId: r.RequestId})
	})
}

// SwitchDisplay 被控端：只接受当前会话的控制端；准入状态机记下当前显示器（之后重开流还推它），再让推流进程换采集的显示器。
// 同一切换编号重复送达只切一次；没有这块显示器（刚拔掉）回 NO_DISPLAY。
func (s *peerServer) SwitchDisplay(ctx context.Context, r *peerpb.SwitchDisplayRequest) (*peerpb.Ack, error) {
	if !s.sameCaller(ctx, r.SessionRequestId) {
		return &peerpb.Ack{Code: "NOT_IN_SESSION"}, nil
	}
	n := s.n
	n.mu.Lock()
	defer n.mu.Unlock()
	if n.switches[r.RequestId] {
		return &peerpb.Ack{}, nil
	}
	known := false
	for _, d := range n.displays {
		known = known || d.Index == r.DisplayIndex
	}
	if !known {
		return &peerpb.Ack{Code: "NO_DISPLAY"}, nil
	}
	for _, e := range n.handleLocked(admission.DisplaySwitched{ID: admission.RequestID(r.SessionRequestId),
		Display: r.DisplayIndex, Now: n.o.Clock.Now()}) {
		if _, ok := e.(admission.SwitchDisplay); ok {
			n.switches[r.RequestId] = true
			return &peerpb.Ack{}, nil
		}
	}
	return &peerpb.Ack{Code: "NOT_IN_SESSION"}, nil
}

// ---- 剪贴板 ----

// truncateUTF8 截到不超过 limit 字节，且不切断一个 UTF-8 字符。
func truncateUTF8(s string, limit int) (string, bool) {
	if len(s) <= limit {
		return s, false
	}
	cut := limit
	for cut > 0 && !utf8.RuneStart(s[cut]) {
		cut--
	}
	return s[:cut], true
}

// PushClipboard 本机主界面（控制端，request_id 是它发起的会话）或后台模式（被控端，request_id 是提示条上的会话）
// 复制了文字：截到 1 MB 以内，转给会话的另一端。截断过时回的结果带 truncated，发送方界面提示“只同步了前 1 MB”。
func (s *ipcServer) PushClipboard(ctx context.Context, r *ipcpb.ClipboardText) (*ipcpb.Result, error) {
	n := s.n
	if len(r.Image) > ClipboardImageLimit {
		return &ipcpb.Result{Code: "TOO_LARGE"}, nil // 主界面没按规矩压缩：不转
	}
	text, cut := truncateUTF8(r.Text, ClipboardLimit)
	msg := &peerpb.ClipboardText{Text: text, Seq: r.Seq, Truncated: cut, Image: r.Image}
	n.mu.Lock()
	o, mine := n.outgoing[r.RequestId]
	addr, granted := "", false
	if mine {
		addr, granted = o.addr, o.granted
	} else if cur, ok := n.adm.Session(); ok && string(cur.ID) == r.RequestId {
		// 被控端往控制端推：只接受当前控制台会话里的后台模式（和提示条同一个来源），别的会话里的程序不能替电脑前的人复制
		addr, granted = string(cur.Addr), true
		if cur.From.Direct {
			n.mu.Unlock()
			return &ipcpb.Result{Code: "DIRECT_ONE_WAY"}, nil // 公网直连的控制端没有入口，推不过去（R-036）
		}
	}
	n.mu.Unlock()
	if !mine && granted && !n.consoleAgent(ctx) {
		return &ipcpb.Result{Code: "PERMISSION_DENIED"}, nil
	}
	if !granted {
		n.o.Log.Info("剪贴板没转出去：不在会话中", "request", r.RequestId)
		return &ipcpb.Result{Code: "NOT_IN_SESSION"}, nil
	}
	conn, err := n.dialPeer(addr)
	if err != nil {
		n.o.Log.Info("剪贴板没转出去：连不上对方", "request", r.RequestId, "err", err)
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	defer conn.Close()
	ack, err := peerpb.NewPeerClient(conn).PushClipboard(ctx, msg)
	if err != nil {
		n.o.Log.Info("剪贴板没转出去：对方没收", "request", r.RequestId, "err", err)
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	// 只记字数和结果，内容不进日志（tools/check/log_secrets.py）；用户报“复制的粘贴不了”时按这几条查断在哪一段
	n.o.Log.Info("剪贴板已转给对方", "request", r.RequestId, "from_controller", mine, "chars", utf8.RuneCountInString(text),
		"image_bytes", len(r.Image), "code", ack.Code)
	if ack.Code == "" && cut {
		return &ipcpb.Result{Code: "TOO_LARGE"}, nil // 不是失败：已同步前 1 MB，界面据此提示（errors.md）
	}
	return &ipcpb.Result{Code: ack.Code}, nil
}

// PushClipboard 收到对方推来的剪贴板。只认会话的另一端（按 WhoIs 出来的组网地址）：
// 本机被控时只收当前控制端的，交给控制台会话里的后台模式写入；本机在控制别人时只收正在控制的那台的，
// 交给发起这次会话的主界面（Connect 流）。其余回 NOT_IN_SESSION（威胁模型：往控制端剪贴板塞内容）。
func (s *peerServer) PushClipboard(ctx context.Context, r *peerpb.ClipboardText) (*peerpb.Ack, error) {
	addr, _, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	n := s.n
	if len(r.Text) > ClipboardLimit || len(r.Image) > ClipboardImageLimit {
		return &peerpb.Ack{Code: "TOO_LARGE"}, nil // 对方没按规矩截断：不写入
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	if cur, ok := n.adm.Session(); ok && string(cur.Addr) == addr {
		if n.clipFrom != cur.ID {
			n.clipFrom, n.clipSeq = cur.ID, 0 // 新会话，序号重新算
		}
		if r.Seq <= n.clipSeq && r.Seq != 0 {
			return &peerpb.Ack{}, nil // 乱序到达的旧内容
		}
		n.clipSeq = r.Seq
		n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_Clipboard{Clipboard: &ipcpb.ClipboardText{
			Text: r.Text, Seq: r.Seq, RequestId: string(cur.ID), Truncated: r.Truncated, Image: r.Image}}})
		n.o.Log.Info("收到控制端复制的内容，交给后台模式写入", "request", cur.ID, "agents", n.agents, "image_bytes", len(r.Image))
		return &peerpb.Ack{}, nil
	}
	for rid, o := range n.outgoing {
		if o.addr != addr || !o.granted {
			continue
		}
		if r.Seq <= o.seq && r.Seq != 0 {
			return &peerpb.Ack{}, nil
		}
		o.seq = r.Seq
		select {
		case o.clip <- &ipcpb.ClipboardText{Text: r.Text, Seq: r.Seq, RequestId: rid, Truncated: r.Truncated, Image: r.Image}:
			// 和被控端那边对称地记一条：用户报“对方复制的这边粘贴不了”时看得出到没到这台
			n.o.Log.Info("收到被控端复制的内容，交给主界面写入", "request", rid, "image_bytes", len(r.Image))
		default:
			n.o.Log.Warn("剪贴板积压，丢一条", "request", rid) // 主界面没在读；只记编号，不记内容
		}
		return &peerpb.Ack{}, nil
	}
	n.o.Log.Info("收到的剪贴板不是会话另一端发来的，没写入", "from", addr)
	return &peerpb.Ack{Code: "NOT_IN_SESSION"}, nil
}
