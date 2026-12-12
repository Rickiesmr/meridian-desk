// 文件传输的反方向（R-035 补充；用户 2026-12-11：“被控制端无法将资料放到文件传输上面”“被控制端如何拿到资料”）。
// 被控端上复制的文件（控制者在远程画面里按 Ctrl+C，或电脑前的人复制）由后台模式经 ipc.OfferFiles 放上，本机组网服务
// 用 peer.OfferFiles（from_host）交给控制端，控制端组网服务经 Connect 流的 peer_offers 交给主界面，列在面板“从对方拿文件”。
// 控制端点了下载：主界面 ipc.FetchFile → 控制端组网服务 peer.RequestFile（host_file）→ 被控端组网服务经 WatchHost 的
// file_wanted 交给后台模式 → 后台模式按块调 ipc.SendFileChunk，后面和 R-031 被控端拖文件发过去是同一条路
// （peer.PushFileChunk → Connect 流的 file_chunk → 主界面存进「下载」）。
// 和正方向一样只同步清单、点了才发；被控端只交自己放上的文件，控制端要别的回 FILE_GONE。
// 公网直连（R-036）的会话这一版不支持：被控端要拨控制端，直连的控制端没有入口。
package node

import (
	"context"

	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

// reverseSince 是第一个能从被控端拿文件的版本：控制端更旧时它不认 from_host、FetchFile 也没有。
const reverseSince = "0.1.8"

// offerHostFiles 是 ipc.OfferFiles 的被控端一半：只收当前控制台会话里的后台模式，记下编号，整份交给控制端。
func (n *Node) offerHostFiles(ctx context.Context, r *ipcpb.FileOffers, addr string) (*ipcpb.Result, error) {
	if !n.consoleAgent(ctx) {
		return &ipcpb.Result{Code: "PERMISSION_DENIED"}, nil
	}
	if code := checkOffers(len(r.Offers), func(i int) uint64 { return r.Offers[i].Size }); code != "" {
		return &ipcpb.Result{Code: code}, nil
	}
	msg := &peerpb.FileOffers{FromHost: true}
	ids := map[string]bool{}
	for _, f := range r.Offers {
		if f.OfferId == "" || ids[f.OfferId] {
			continue
		}
		ids[f.OfferId] = true
		msg.Offers = append(msg.Offers, &peerpb.FileOffer{OfferId: f.OfferId, Name: fileName(f.Name), Size: f.Size})
	}
	n.mu.Lock()
	if n.directSessionLocked() {
		n.mu.Unlock()
		return &ipcpb.Result{Code: "DIRECT_ONE_WAY"}, nil // 公网直连的控制端没有入口（R-036）
	}
	n.hostOffers = ids
	n.mu.Unlock()
	conn, err := n.dialPeer(addr)
	if err != nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	defer conn.Close()
	ack, err := peerpb.NewPeerClient(conn).OfferFiles(ctx, msg)
	switch {
	case status.Code(err) == codes.Unimplemented:
		return &ipcpb.Result{Code: "VERSION_TOO_OLD", Detail: reverseSince}, nil
	case err != nil:
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	n.o.Log.Info("本机放上的文件清单已交给控制端", "request", r.RequestId, "count", len(msg.Offers), "code", ack.Code)
	return &ipcpb.Result{Code: ack.Code}, nil
}

// peerOffered 是 peer.OfferFiles（from_host）的控制端一半：只认本机正在控制的那台，名字只留文件名，交给 Connect 流。
func (n *Node) peerOffered(addr string, r *peerpb.FileOffers) *peerpb.Ack {
	n.mu.Lock()
	defer n.mu.Unlock()
	for rid, o := range n.outgoing {
		if o.addr != addr || !o.granted || o.quit {
			continue
		}
		ids := map[string]bool{}
		list := &ipcpb.FileOffers{RequestId: rid}
		for _, f := range r.Offers {
			if f.OfferId == "" || ids[f.OfferId] {
				continue
			}
			ids[f.OfferId] = true
			list.Offers = append(list.Offers, &ipcpb.FileOffer{OfferId: f.OfferId, Name: fileName(f.Name), Size: f.Size})
		}
		o.peerOffers = ids
		select { // 只留最新一份：主界面还没读走的旧清单作废
		case <-o.peerList:
		default:
		}
		o.peerList <- list
		return &peerpb.Ack{}
	}
	return &peerpb.Ack{Code: "NOT_IN_SESSION"}
}

// FetchFile 见 ipc.proto。会话编号就是凭据（同 OfferFiles）。
func (s *ipcServer) FetchFile(ctx context.Context, r *ipcpb.FileRequest) (*ipcpb.Result, error) {
	n := s.n
	n.mu.Lock()
	o, ok := n.outgoing[r.RequestId]
	if !ok || !o.granted || o.quit {
		n.mu.Unlock()
		return &ipcpb.Result{Code: "NOT_IN_SESSION"}, nil
	}
	if !o.peerOffers[r.OfferId] {
		n.mu.Unlock()
		return &ipcpb.Result{Code: "FILE_GONE"}, nil
	}
	addr := o.addr
	n.mu.Unlock()
	if r.TransferId == "" {
		return &ipcpb.Result{Code: "TRANSFER_BROKEN"}, nil
	}
	conn, err := n.dialPeer(addr)
	if err != nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	defer conn.Close()
	ack, err := peerpb.NewPeerClient(conn).RequestFile(ctx, &peerpb.FileRequest{OfferId: r.OfferId, TransferId: r.TransferId, HostFile: true})
	switch {
	case status.Code(err) == codes.Unimplemented:
		return &ipcpb.Result{Code: "VERSION_TOO_OLD", Detail: reverseSince}, nil
	case err != nil:
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	return &ipcpb.Result{Code: ack.Code}, nil
}

// hostFileWanted 是 peer.RequestFile（host_file）的被控端一半：只认当前会话的控制端、只给本机放上的文件，交给后台模式去推。
func (n *Node) hostFileWanted(addr string, r *peerpb.FileRequest) *peerpb.Ack {
	n.mu.Lock()
	defer n.mu.Unlock()
	cur, ok := n.adm.Session()
	if !ok || string(cur.Addr) != addr {
		return &peerpb.Ack{Code: "NOT_IN_SESSION"}
	}
	if !n.hostOffers[r.OfferId] || r.TransferId == "" {
		return &peerpb.Ack{Code: "FILE_GONE"}
	}
	n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_FileWanted{FileWanted: &ipcpb.FileRequest{
		RequestId: string(cur.ID), OfferId: r.OfferId, TransferId: r.TransferId}}})
	n.o.Log.Info("控制端要下载本机放上的文件", "request", string(cur.ID))
	return &peerpb.Ack{}
}
