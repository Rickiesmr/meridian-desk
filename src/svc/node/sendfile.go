// 被控时拖文件发给控制端（R-031；2026-12-11 用户：“被控时拖拽文件显示发送浮窗，开启后，可在被控时向主控端发送文件”）。
// 路线和剪贴板（D-13）一样，只是按块走：被控端后台模式 → ipc.SendFileChunk → 本机组网服务 → peer.PushFileChunk
// → 控制端组网服务 → Connect 流 → 发起这次会话的主界面，由它写进「下载」。
// 组网服务不落盘：控制端组网服务以系统身份运行，替用户往他的「下载」里写文件既要找对用户、又要防路径穿越，
// 交给以用户身份运行的主界面写更简单；组网服务只把关“只在会话中、只往控制端、名字只留文件名、大小和顺序对得上”。
// 一块回成功才发下一块（主界面收下才回），所以不用另做流量控制，代价是每块多一个来回；1 MB 一块，局域网和直连都够快。
// 反方向（R-035，串流工具条上的文件传输）复用同一条路：控制端主界面答应被控端的下载请求时也调 SendFileChunk，
// 被控端组网服务收到 PushFileChunk 时先看是不是本机后台模式在等的下载（node/fileshelf.go），是就交给那条下载流。
package node

import (
	"context"
	"strings"
	"sync"
	"time"
	"unicode/utf8"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

const (
	// FileLimit 是一个文件的上限（R-031）：再大的走网盘更合适，也免得一次发送占住会话太久。
	FileLimit = 2 << 30
	// ChunkLimit 是一块的上限：留在 gRPC 默认 4 MB 消息上限以内。
	ChunkLimit = 1 << 20
	// fileIdle：一次传输这么久没有下一块就当断了，扔掉到对方的连接。
	fileIdle = time.Minute
	// fileHandoff：控制端组网服务等主界面收下一块的最长时间，过了回 TRANSFER_BROKEN（主界面卡住或已经关了）。
	fileHandoff = 15 * time.Second
	// fileNameMax：文件名最多这么多字节（Windows 单段 255 个字符，留出“ (1)”和“.part”的余量）。
	fileNameMax = 200
	// fileSince 是第一个能收文件的版本（R-031 随 0.1.7 发）：控制端更旧时说清要升级，别让人以为网络断了。
	fileSince = "0.1.7"
)

// fileSend 是被控端一次正在发的文件：到控制端组网服务的连接和下一块的起点。
type fileSend struct {
	rid  string
	conn *grpc.ClientConn
	next uint64
	size uint64
	at   time.Time
}

// fileSends 是本机正在往外发的文件（传输编号 → 状态），自带锁：发文件不该等组网服务的大锁。
type fileSends struct {
	mu sync.Mutex
	m  map[string]*fileSend
}

// fileName 只留文件名：去掉路径（两种分隔符都认）、换掉 Windows 文件名里不许有的字符（含 ADS 的冒号），
// 去掉结尾的点和空格；剩下空的叫“文件”，太长的在字符边界上截。两端组网服务都调，不信对方。
func fileName(s string) string {
	s = strings.ReplaceAll(s, "\\", "/")
	if i := strings.LastIndex(s, "/"); i >= 0 {
		s = s[i+1:]
	}
	s = strings.Map(func(r rune) rune {
		if r < 0x20 || r == 0x7f || strings.ContainsRune(`:*?"<>|`, r) {
			return '_'
		}
		return r
	}, s)
	s = strings.TrimRight(strings.TrimSpace(s), ". ")
	if len(s) > fileNameMax {
		cut := fileNameMax
		for cut > 0 && !utf8.RuneStart(s[cut]) {
			cut--
		}
		s = s[:cut]
	}
	if s == "" {
		return "文件"
	}
	return s
}

// checkChunk 是两端共用的大小和顺序检查（顺序之外的部分）：超大回 FILE_TOO_LARGE，块越界、最后一块标得不对回 TRANSFER_BROKEN。
func checkChunk(size, offset uint64, n int, last bool) string {
	if size > FileLimit || n > ChunkLimit {
		return "FILE_TOO_LARGE"
	}
	end := offset + uint64(n)
	if end > size || last != (end == size) {
		return "TRANSFER_BROKEN"
	}
	return ""
}

// SendFileChunk 见 ipc.proto。两个来源：被控端只收当前控制台会话里的后台模式（和提示条、剪贴板同一个来源），
// 发给提示条上那次会话的控制端（R-031）；控制端收发起、已放行的那次会话的主界面（会话编号就是凭据，同 PushClipboard），
// 发给它正在控制的那台（R-035），收不收由被控端按“是不是自己要的”定。
func (s *ipcServer) SendFileChunk(ctx context.Context, r *ipcpb.FileChunk) (*ipcpb.Result, error) {
	n := s.n
	if code := checkChunk(r.Size, r.Offset, len(r.Data), r.Last); code != "" {
		n.sends.drop(r.TransferId)
		return &ipcpb.Result{Code: code}, nil
	}
	n.mu.Lock()
	addr, host := "", false
	if o, mine := n.outgoing[r.RequestId]; mine && o.granted && !o.quit {
		addr = o.addr
	} else if cur, ok := n.adm.Session(); ok && string(cur.ID) == r.RequestId {
		if cur.From.Direct {
			n.mu.Unlock()
			return &ipcpb.Result{Code: "DIRECT_ONE_WAY"}, nil // 公网直连的控制端没有入口，发不过去（R-036）
		}
		addr, host = string(cur.Addr), true
	}
	n.mu.Unlock()
	if addr == "" {
		n.sends.drop(r.TransferId)
		return &ipcpb.Result{Code: "NOT_IN_SESSION"}, nil
	}
	if host && !n.consoleAgent(ctx) {
		return &ipcpb.Result{Code: "PERMISSION_DENIED"}, nil
	}
	st, code := n.sends.take(r, func() (*grpc.ClientConn, error) { return n.dialPeer(addr) })
	if code != "" {
		return &ipcpb.Result{Code: code}, nil
	}
	ack, err := peerpb.NewPeerClient(st.conn).PushFileChunk(ctx, &peerpb.FileChunk{TransferId: r.TransferId,
		Name: fileName(r.Name), Size: r.Size, Offset: r.Offset, Data: r.Data, Last: r.Last})
	switch {
	case status.Code(err) == codes.Unimplemented:
		n.sends.drop(r.TransferId)
		return &ipcpb.Result{Code: "VERSION_TOO_OLD", Detail: fileSince}, nil
	case err != nil:
		n.sends.drop(r.TransferId)
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	case ack.Code != "" || r.Last:
		n.sends.drop(r.TransferId)
	default:
		n.sends.advance(r.TransferId, r.Offset+uint64(len(r.Data)))
	}
	return &ipcpb.Result{Code: ack.Code}, nil
}

// take 找到这次传输（第一块时拨号新建），核对会话、大小和起点；顺手扔掉闲置太久的传输。
func (f *fileSends) take(r *ipcpb.FileChunk, dial func() (*grpc.ClientConn, error)) (*fileSend, string) {
	f.mu.Lock()
	defer f.mu.Unlock()
	now := time.Now()
	for id, st := range f.m {
		if now.Sub(st.at) > fileIdle {
			_ = st.conn.Close()
			delete(f.m, id)
		}
	}
	st := f.m[r.TransferId]
	if st == nil && r.Offset == 0 {
		conn, err := dial()
		if err != nil {
			return nil, "UNAVAILABLE"
		}
		st = &fileSend{rid: r.RequestId, conn: conn, size: r.Size}
		if f.m == nil {
			f.m = map[string]*fileSend{}
		}
		f.m[r.TransferId] = st
	}
	if st == nil || st.rid != r.RequestId || st.size != r.Size || st.next != r.Offset {
		return nil, "TRANSFER_BROKEN"
	}
	st.at = now
	return st, ""
}

// advance 记下一块的起点。
func (f *fileSends) advance(id string, next uint64) {
	f.mu.Lock()
	defer f.mu.Unlock()
	if st := f.m[id]; st != nil {
		st.next, st.at = next, time.Now()
	}
}

// drop 结束一次传输：关掉到对方的连接。
func (f *fileSends) drop(id string) {
	f.mu.Lock()
	defer f.mu.Unlock()
	if st := f.m[id]; st != nil {
		_ = st.conn.Close()
		delete(f.m, id)
	}
}

// PushFileChunk 见 peer.proto。本机后台模式正在等这个传输编号的下载、又是它要的那台发来的，交给那条下载流（R-035）；
// 否则只认本机正在控制的那台发来的（被控端往控制端，R-031），交给发起会话的主界面，主界面收下（或会话结束、超时）才回。
func (s *peerServer) PushFileChunk(ctx context.Context, r *peerpb.FileChunk) (*peerpb.Ack, error) {
	addr, _, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	if code := checkChunk(r.Size, r.Offset, len(r.Data), r.Last); code != "" {
		return &peerpb.Ack{Code: code}, nil
	}
	n := s.n
	if d := n.downs.get(r.TransferId); d != nil {
		return &peerpb.Ack{Code: d.deliver(ctx, addr, r)}, nil
	}
	n.mu.Lock()
	rid, o := "", (*outgoing)(nil)
	for id, x := range n.outgoing {
		if x.addr == addr && x.granted && !x.quit {
			rid, o = id, x
			break
		}
	}
	if o == nil {
		n.mu.Unlock()
		return &peerpb.Ack{Code: "NOT_IN_SESSION"}, nil
	}
	if o.recv == nil {
		o.recv = map[string]uint64{}
	}
	if o.recv[r.TransferId] != r.Offset {
		n.mu.Unlock()
		return &peerpb.Ack{Code: "TRANSFER_BROKEN"}, nil
	}
	n.mu.Unlock()
	chunk := &ipcpb.FileChunk{RequestId: rid, TransferId: r.TransferId, Name: fileName(r.Name), Size: r.Size,
		Offset: r.Offset, Data: r.Data, Last: r.Last}
	t := time.NewTimer(fileHandoff)
	defer t.Stop()
	select {
	case o.file <- chunk:
	case <-o.done:
		return &peerpb.Ack{Code: "NOT_IN_SESSION"}, nil
	case <-t.C:
		return &peerpb.Ack{Code: "TRANSFER_BROKEN"}, nil
	case <-ctx.Done():
		return &peerpb.Ack{Code: "TRANSFER_BROKEN"}, nil
	}
	n.mu.Lock()
	if r.Last {
		delete(o.recv, r.TransferId)
	} else {
		o.recv[r.TransferId] = r.Offset + uint64(len(r.Data))
	}
	n.mu.Unlock()
	return &peerpb.Ack{}, nil
}
