// 串流工具条上的文件传输（R-035；2026-12-11 用户：“工具栏新增功能：文件传输……另外一台设备可以下载文件……
// 当关闭远程后，文件传输的内容清空”）。
// 控制端主界面把面板里的文件清单经 ipc.OfferFiles → peer.OfferFiles 交给被控端，被控端组网服务存着、推给后台模式；
// 被控端的人点了下载，后台模式开 ipc.DownloadFile 流，本机组网服务先登记这次传输、再 peer.RequestFile 告诉控制端，
// 控制端组网服务经 Connect 流交给主界面，主界面读文件按块调 SendFileChunk，到被控端的 PushFileChunk 时按传输编号
// 认出是这次下载，交进下载流。
// 只同步清单、点了才发：放 2 GB 也不占网络，文件留在控制端原处，没人复制。被控端只收自己登记过的传输，
// 控制端不能往被控端硬塞文件（被控端的人不一定在电脑前，控制端不该能往他的「下载」里写东西）。
// 下载块走单独的流，不走 WatchHost：那条是广播，缓冲满了会把后台模式踢掉（node.go subs.send），连带提示条判定出错。
package node

import (
	"context"
	"sync"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

// OfferLimit 是面板里最多放几个文件（R-035）：清单整份同步，太长的列表被控端的浮窗也放不下。
const OfferLimit = 50

// checkOffers 是两端共用的清单检查：超过 50 个回 TOO_MANY_FILES，有一个超过 2 GB 回 FILE_TOO_LARGE。
func checkOffers(n int, size func(i int) uint64) string {
	if n > OfferLimit {
		return "TOO_MANY_FILES"
	}
	for i := 0; i < n; i++ {
		if size(i) > FileLimit {
			return "FILE_TOO_LARGE"
		}
	}
	return ""
}

// ---- 控制端 ----

// OfferFiles 见 ipc.proto。会话编号就是凭据（同 PushClipboard）：只有发起这次会话的主界面拿得到它。
func (s *ipcServer) OfferFiles(ctx context.Context, r *ipcpb.FileOffers) (*ipcpb.Result, error) {
	n := s.n
	n.mu.Lock()
	cur, hosting := n.adm.Session()
	n.mu.Unlock()
	if hosting && string(cur.ID) == r.RequestId {
		return n.offerHostFiles(ctx, r, string(cur.Addr)) // 被控端后台模式放上的（反方向）
	}
	if code := checkOffers(len(r.Offers), func(i int) uint64 { return r.Offers[i].Size }); code != "" {
		return &ipcpb.Result{Code: code}, nil
	}
	msg := &peerpb.FileOffers{}
	ids := map[string]bool{}
	for _, f := range r.Offers {
		if f.OfferId == "" || ids[f.OfferId] {
			continue
		}
		ids[f.OfferId] = true
		msg.Offers = append(msg.Offers, &peerpb.FileOffer{OfferId: f.OfferId, Name: fileName(f.Name), Size: f.Size})
	}
	n.mu.Lock()
	o, ok := n.outgoing[r.RequestId]
	if !ok || !o.granted || o.quit {
		n.mu.Unlock()
		return &ipcpb.Result{Code: "NOT_IN_SESSION"}, nil
	}
	// 先记下：同步没成功时被控端还看着旧清单，要的若是已移除的就回 FILE_GONE，和面板上一致
	o.offers = ids
	addr := o.addr
	n.mu.Unlock()
	conn, err := n.dialPeer(addr)
	if err != nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	defer conn.Close()
	ack, err := peerpb.NewPeerClient(conn).OfferFiles(ctx, msg)
	switch {
	case status.Code(err) == codes.Unimplemented:
		return &ipcpb.Result{Code: "VERSION_TOO_OLD", Detail: fileSince}, nil
	case err != nil:
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	n.o.Log.Info("文件传输清单已交给对方", "request", r.RequestId, "count", len(msg.Offers), "code", ack.Code)
	return &ipcpb.Result{Code: ack.Code}, nil
}

// RequestFile 见 peer.proto。只认本机正在控制的那台，只给面板里还在的文件；交给 Connect 流，主界面去发。
func (s *peerServer) RequestFile(ctx context.Context, r *peerpb.FileRequest) (*peerpb.Ack, error) {
	addr, _, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	n := s.n
	if r.HostFile {
		return n.hostFileWanted(addr, r), nil // 控制端要本机放上的文件（反方向）
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	for rid, o := range n.outgoing {
		if o.addr != addr || !o.granted || o.quit {
			continue
		}
		if !o.offers[r.OfferId] || r.TransferId == "" {
			return &peerpb.Ack{Code: "FILE_GONE"}, nil
		}
		select {
		case o.want <- &ipcpb.FileRequest{RequestId: rid, OfferId: r.OfferId, TransferId: r.TransferId}:
			n.o.Log.Info("对方要下载文件传输面板里的文件", "request", rid)
			return &peerpb.Ack{}, nil
		default:
			return &peerpb.Ack{Code: "UNAVAILABLE"}, nil // 主界面没在读 Connect 流
		}
	}
	return &peerpb.Ack{Code: "NOT_IN_SESSION"}, nil
}

// ---- 被控端 ----

// OfferFiles 见 peer.proto。只认当前会话的控制端；名字只留文件名，存下来推给后台模式（整份替换）。
func (s *peerServer) OfferFiles(ctx context.Context, r *peerpb.FileOffers) (*peerpb.Ack, error) {
	addr, _, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	if code := checkOffers(len(r.Offers), func(i int) uint64 { return r.Offers[i].Size }); code != "" {
		return &peerpb.Ack{Code: code}, nil
	}
	n := s.n
	if r.FromHost {
		return n.peerOffered(addr, r), nil // 本机控制着的那台放上的（反方向）
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	cur, ok := n.adm.Session()
	if !ok || string(cur.Addr) != addr {
		return &peerpb.Ack{Code: "NOT_IN_SESSION"}, nil
	}
	list := &ipcpb.FileOffers{RequestId: string(cur.ID)}
	for _, f := range r.Offers {
		if f.OfferId != "" {
			list.Offers = append(list.Offers, &ipcpb.FileOffer{OfferId: f.OfferId, Name: fileName(f.Name), Size: f.Size})
		}
	}
	n.offers = list
	n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_FileOffers{FileOffers: list}})
	return &peerpb.Ack{}, nil
}

// endShelfLocked 会话结束：清单清空（推一份空的给后台模式），没下完的下载停掉。调用方持有 mu。
func (n *Node) endShelfLocked(rid string) {
	n.hostOffers = nil
	if n.offers == nil {
		return
	}
	n.offers = nil
	n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_FileOffers{FileOffers: &ipcpb.FileOffers{RequestId: rid}}})
	n.downs.endSession(rid)
}

// download 是被控端一次正在下载的控制端文件。
type download struct {
	rid  string
	addr string // 控制端组网地址：只收它发来的块
	name string // 清单里的名字（本机清洗过），不用块里自报的
	size uint64
	mu   sync.Mutex            // 一次只转交一块：对方并发发重复的块时只有一块对得上起点
	next uint64                // 下一块的起点；同一传输的块按顺序来（控制端等回成功才发下一块）
	ch   chan *ipcpb.FileChunk // 交给下载流，不带缓冲：下载流收下了才回控制端
	done chan struct{}         // 下载流结束时关闭
	end  chan struct{}         // 会话结束时关闭
	once sync.Once
}

// downloads 是被控端正在下载的（传输编号 → 状态），自带锁：块转交不该等组网服务的大锁。
type downloads struct {
	mu sync.Mutex
	m  map[string]*download
}

// add 登记一次下载；编号重复回 false。
func (ds *downloads) add(id string, d *download) bool {
	ds.mu.Lock()
	defer ds.mu.Unlock()
	if ds.m == nil {
		ds.m = map[string]*download{}
	}
	if ds.m[id] != nil {
		return false
	}
	ds.m[id] = d
	return true
}

// get 找正在等的下载，没有回 nil。
func (ds *downloads) get(id string) *download {
	ds.mu.Lock()
	defer ds.mu.Unlock()
	return ds.m[id]
}

// remove 下载流结束时去掉登记。
func (ds *downloads) remove(id string) {
	ds.mu.Lock()
	defer ds.mu.Unlock()
	delete(ds.m, id)
}

// endSession 叫停这次会话的全部下载。
func (ds *downloads) endSession(rid string) {
	ds.mu.Lock()
	defer ds.mu.Unlock()
	for _, d := range ds.m {
		if d.rid == rid {
			d.once.Do(func() { close(d.end) })
		}
	}
}

// deliver 把控制端发来的一块交给下载流，返回给控制端的错误码。
func (d *download) deliver(ctx context.Context, addr string, r *peerpb.FileChunk) string {
	d.mu.Lock()
	defer d.mu.Unlock()
	if addr != d.addr || r.Size != d.size || r.Offset != d.next {
		return "TRANSFER_BROKEN"
	}
	c := &ipcpb.FileChunk{RequestId: d.rid, TransferId: r.TransferId, Name: d.name, Size: r.Size,
		Offset: r.Offset, Data: r.Data, Last: r.Last}
	t := time.NewTimer(fileHandoff)
	defer t.Stop()
	select {
	case d.ch <- c:
		d.next = r.Offset + uint64(len(r.Data))
		return ""
	case <-d.done:
		return "TRANSFER_BROKEN"
	case <-d.end:
		return "NOT_IN_SESSION"
	case <-t.C:
		return "TRANSFER_BROKEN"
	case <-ctx.Done():
		return "TRANSFER_BROKEN"
	}
}

// DownloadFile 见 ipc.proto。
func (s *ipcServer) DownloadFile(r *ipcpb.FileRequest, stream grpc.ServerStreamingServer[ipcpb.DownloadEvent]) error {
	n := s.n
	ctx := stream.Context()
	end := func(code string) error {
		return stream.Send(&ipcpb.DownloadEvent{Event: &ipcpb.DownloadEvent_Ended{Ended: &ipcpb.Result{Code: code}}})
	}
	n.mu.Lock()
	cur, ok := n.adm.Session()
	var offer *ipcpb.FileOffer
	if ok && n.offers != nil && n.offers.RequestId == r.RequestId {
		for _, f := range n.offers.Offers {
			if f.OfferId == r.OfferId {
				offer = f
			}
		}
	}
	n.mu.Unlock()
	switch {
	case !ok || string(cur.ID) != r.RequestId:
		return end("NOT_IN_SESSION")
	case cur.From.Direct:
		return end("DIRECT_ONE_WAY") // 要向控制端要文件，公网直连的控制端没有入口（R-036）
	case !n.consoleAgent(ctx):
		return end("PERMISSION_DENIED")
	case offer == nil:
		return end("FILE_GONE")
	case r.TransferId == "":
		return end("TRANSFER_BROKEN")
	}
	d := &download{rid: r.RequestId, addr: string(cur.Addr), name: offer.Name, size: offer.Size,
		ch: make(chan *ipcpb.FileChunk), done: make(chan struct{}), end: make(chan struct{})}
	if !n.downs.add(r.TransferId, d) {
		return end("TRANSFER_BROKEN")
	}
	defer func() {
		n.downs.remove(r.TransferId)
		close(d.done)
	}()
	conn, err := n.dialPeer(d.addr)
	if err != nil {
		return end("UNAVAILABLE")
	}
	ack, err := peerpb.NewPeerClient(conn).RequestFile(ctx, &peerpb.FileRequest{OfferId: r.OfferId, TransferId: r.TransferId})
	_ = conn.Close()
	switch {
	case status.Code(err) == codes.Unimplemented:
		return end("VERSION_TOO_OLD")
	case err != nil:
		return end("UNAVAILABLE")
	case ack.Code != "":
		return end(ack.Code)
	}
	idle := time.NewTimer(fileIdle)
	defer idle.Stop()
	for {
		select {
		case c := <-d.ch:
			if err := stream.Send(&ipcpb.DownloadEvent{Event: &ipcpb.DownloadEvent_Chunk{Chunk: c}}); err != nil {
				return err
			}
			if c.Last {
				n.o.Log.Info("下载完控制端放上来的文件", "request", r.RequestId, "bytes", c.Size)
				return end("")
			}
			idle.Reset(fileIdle)
		case <-d.end:
			return end("NOT_IN_SESSION")
		case <-idle.C:
			return end("TRANSFER_BROKEN")
		case <-ctx.Done():
			return nil
		}
	}
}
