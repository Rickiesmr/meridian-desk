// iPhone 用 PIN 配对和它开流（R-019，K-11；design.md「iPhone（R-019）」「K-11 设计补充」）。
//
// 配对：推流进程（Sunshine）收到官方 Moonlight 的配对请求 → hostctl.PinRequested → 这里先 WhoIs，不是本机主人直接拒
// （防被分享人骗主人输 PIN，安全设计 S5）→ 后台模式提示、设置页显示“在等你输入 PIN” → 主人输入（ipc.SubmitPairingPin）
// → 指令 submit_pin 给推流进程 → 它回报 hostctl.PairingFinished → 记进 trust.json 的 paired_phones。
//
// 开流：iPhone 不调 RequestControl。它开流（AuthorizeStream，没有放行码）时，证书指纹在已配对名单里、组网地址 WhoIs
// 还是配对时那个用户、也还是本机主人，就由这里代它发起一次本人请求：状态机里和本人电脑同一条路（不问、先等提示条），
// 提示条回报了才放行。为什么不在状态机里另开一条路：本人请求已经过第 4 步穷举验证，复用它不用重新验证新规则。
package node

import (
	"context"
	"crypto/rand"
	"fmt"
	"regexp"
	"time"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/pairing"
	"meridiandesk/svc/protocol/hostctlpb"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
	"meridiandesk/svc/timing"
)

// pinAsk 是一次等着主人输 PIN 的配对。
type pinAsk struct {
	id, name, person string
	at               time.Time
}

// maxPinAsks：同时等着的配对最多留几个（Sunshine 自己最多 MAX_PENDING_PAIRING_SESSIONS 个），多了丢最早的。
const maxPinAsks = 8

var (
	pinFormat = regexp.MustCompile(`^\d{4}$`)
	fpFormat  = regexp.MustCompile(`^[0-9a-f]{64}$`)
)

// PinRequested 推流进程收到了官方 Moonlight 的 PIN 配对请求。不是本机主人的 iPhone 回 PERMISSION_DENIED，推流进程据此
// 直接结束那次配对，主人这边什么也不提示。
func (s *hostServer) PinRequested(_ context.Context, r *hostctlpb.PinRequest) (*hostctlpb.Result, error) {
	n := s.n
	who, err := n.o.Net.WhoIs(addrOnly(r.ClientAddress))
	self := n.o.Net.State().Self
	if err != nil || who.UserID == "" || who.UserID != self.UserID {
		n.o.Log.Warn("拒绝 iPhone 配对：不是本机主人", "addr", r.ClientAddress)
		return &hostctlpb.Result{Code: "PERMISSION_DENIED"}, nil
	}
	if r.PairingId == "" {
		return &hostctlpb.Result{Code: "PERMISSION_DENIED"}, nil
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	n.prunePinsLocked()
	n.dropPinLocked(r.PairingId)
	n.pins = append(n.pins, &pinAsk{id: r.PairingId, name: r.ClientName, person: who.UserID, at: n.o.Clock.Now()})
	if len(n.pins) > maxPinAsks {
		n.pins = n.pins[len(n.pins)-maxPinAsks:]
	}
	n.o.Log.Info("iPhone 请求配对，等主人输入 PIN", "pairing", r.PairingId)
	n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_PinRequested{PinRequested: &ipcpb.PinAsk{
		PairingId: r.PairingId, ClientName: r.ClientName}}})
	return &hostctlpb.Result{}, nil
}

// PairingFinished 推流进程完成（或放弃）一次配对。成功时把手机证书指纹和配对时 WhoIs 到的用户编号记进 trust.json，
// 再回复等着的 SubmitPairingPin。
func (s *hostServer) PairingFinished(_ context.Context, r *hostctlpb.PairingResult) (*hostctlpb.Empty, error) {
	n := s.n
	n.mu.Lock()
	ask := n.dropPinLocked(r.PairingId)
	wait := n.pinWait[r.PairingId]
	n.mu.Unlock()
	code := r.Code
	switch {
	case !r.Ok && code == "":
		code = "PIN_WRONG"
	case r.Ok && (ask == nil || !fpFormat.MatchString(r.ClientCertSha256)):
		// 没有 PinRequested 记下的那次（WhoIs 结果）就不认：不能凭推流进程一句话把一张证书加成本人设备
		n.o.Log.Warn("推流进程回报配对成功，但没有对应的配对请求或指纹不对，不记", "pairing", r.PairingId)
		code = "PIN_WRONG"
	case r.Ok:
		ph := pairing.Phone{ID: uuid4(), Name: ask.name, SHA256: r.ClientCertSha256, PersonID: ask.person,
			PairedAt: n.o.Clock.Now().UTC().Format(time.RFC3339)}
		if err := n.phones.Add(ph); err != nil {
			n.o.Log.Error("保存已配对 iPhone 出错", "err", err)
			code = "UNAVAILABLE"
		} else {
			n.o.Log.Info("iPhone 配对成功", "phone", ph.ID)
		}
	}
	if wait != nil {
		select {
		case wait <- code:
		default:
		}
	}
	return &hostctlpb.Empty{}, nil
}

// SubmitPairingPin 本机主人在设置页输入 iPhone 上显示的 PIN（危险操作：只接受控制台会话里的主界面，单向门 U-7）。
// 没带 pairing_id 时用最近的那次配对（设置页一般带；只有一个在等时两者一样）。
func (s *ipcServer) SubmitPairingPin(ctx context.Context, r *ipcpb.PinMessage) (*ipcpb.Result, error) {
	n := s.n
	if code := n.danger(ctx); code != "" {
		return &ipcpb.Result{Code: code}, nil
	}
	if !pinFormat.MatchString(r.Pin) {
		return &ipcpb.Result{Code: "PIN_WRONG"}, nil
	}
	n.mu.Lock()
	n.prunePinsLocked()
	var ask *pinAsk
	for _, a := range n.pins {
		if r.PairingId == "" || a.id == r.PairingId {
			ask = a
		}
	}
	if ask == nil {
		n.mu.Unlock()
		return &ipcpb.Result{Code: "PAIRING_NOT_FOUND"}, nil
	}
	wait := make(chan string, 1)
	n.pinWait[ask.id] = wait
	n.cmdSubs.send(&hostctlpb.HostCommand{Command: &hostctlpb.HostCommand_SubmitPin{SubmitPin: &hostctlpb.SubmitPin{
		PairingId: ask.id, Pin: r.Pin}}})
	n.mu.Unlock()
	defer func() {
		n.mu.Lock()
		if n.pinWait[ask.id] == wait {
			delete(n.pinWait, ask.id)
		}
		n.mu.Unlock()
	}()
	select {
	case code := <-wait:
		return &ipcpb.Result{Code: code}, nil
	case <-time.After(timing.PairingReply):
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	case <-ctx.Done():
		return nil, ctx.Err()
	}
}

// Unpair 取消一部 iPhone 的配对。它正在控制本机时同时结束那次会话（取消了就不该还连着）。
func (s *ipcServer) Unpair(_ context.Context, r *ipcpb.PairedRef) (*ipcpb.Result, error) {
	n := s.n
	ph, ok, err := n.phones.Remove(r.Id)
	if err != nil {
		n.o.Log.Error("保存已配对 iPhone 出错", "err", err)
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	if !ok {
		return &ipcpb.Result{}, nil // 已经没了：重复点按成功算
	}
	n.mu.Lock()
	cur, inSession := n.adm.Attached()
	n.mu.Unlock()
	if inSession && string(cur.FP) == ph.SHA256 {
		n.handle(admission.HostEnded{Now: n.o.Clock.Now()})
	}
	return &ipcpb.Result{}, nil
}

// phoneAuthorize：放行码那条路没放行时，看是不是已配对 iPhone（指纹在名单里、地址 WhoIs 是配对时那个用户、也还是本机主人）。
// 不是时 ok 为 false，照原来的拒绝回。TLS 校验（不是开流）直接放行：只能看到电脑信息和应用列表，开流时才真正判断。
func (n *Node) phoneAuthorize(r *hostctlpb.AuthorizeStreamRequest) (reply *hostctlpb.AuthorizeStreamReply, ok bool) {
	if r.GrantToken != "" {
		return nil, false
	}
	ph, found := n.phones.ByFingerprint(r.ClientCertSha256)
	if !found {
		return nil, false
	}
	addr := addrOnly(r.ClientAddress)
	who, err := n.o.Net.WhoIs(addr)
	if err != nil || who.UserID != ph.PersonID || who.UserID != n.o.Net.State().Self.UserID {
		n.o.Log.Warn("已配对 iPhone 的证书从别的用户的地址来，拒绝", "phone", ph.ID, "addr", addr)
		return nil, false
	}
	if !r.IsLaunch {
		return &hostctlpb.AuthorizeStreamReply{Allowed: true}, true
	}
	return n.phoneLaunch(ph, who.UserName, addr), true
}

// phoneLaunch 代 iPhone 发起一次本人请求，等提示条回报后用拿到的放行码走正常的开流判断（绑定指纹和地址、记连接记录）。
// 推流进程最多等 3 秒，这里最多等 timing.PhoneBannerWait；没等到就撤回请求（提示条收起），iPhone 那边连不上，可以再点一次。
func (n *Node) phoneLaunch(ph pairing.Phone, owner, addr string) *hostctlpb.AuthorizeStreamReply {
	id := admission.RequestID("phone-" + randomID())
	ch := make(chan *peerpb.ControlUpdate, 16)
	n.mu.Lock()
	if code := n.notReadyLocked(); code != "" {
		n.mu.Unlock()
		return &hostctlpb.AuthorizeStreamReply{Code: code}
	}
	n.controls[id] = &control{ch: ch, addr: addr} // 状态机的回复（放行、拒绝、之后的结束）照常发到这里
	n.mu.Unlock()
	fp := admission.CertFP(ph.SHA256)
	n.handle(admission.Requested{Now: n.o.Clock.Now(), Request: admission.Request{ID: id, FP: fp, Addr: admission.Addr(addr),
		From: admission.Requester{Person: admission.PersonID(ph.PersonID), Name: owner, Device: ph.Name, Owner: true, Phone: true}}})
	timeout := time.After(timing.PhoneBannerWait)
	for {
		select {
		case u, open := <-ch:
			if !open {
				return &hostctlpb.AuthorizeStreamReply{Code: "BANNER_FAILED"}
			}
			switch v := u.Update.(type) {
			case *peerpb.ControlUpdate_Refused:
				return &hostctlpb.AuthorizeStreamReply{Code: v.Refused.Code}
			case *peerpb.ControlUpdate_Allowed:
				for _, e := range n.handle(admission.Authorize{FP: fp, Addr: admission.Addr(addr), Grant: admission.GrantToken(v.Allowed.GrantToken),
					Launch: true, Now: n.o.Clock.Now()}) {
					if a, ok := e.(admission.AuthorizeReply); ok {
						return &hostctlpb.AuthorizeStreamReply{Allowed: a.Allowed, Code: a.Code, DisplayIndex: a.Display}
					}
				}
				return &hostctlpb.AuthorizeStreamReply{Code: "GRANT_INVALID"}
			}
		case <-timeout:
			n.handle(admission.Canceled{ID: id, Now: n.o.Clock.Now()})
			return &hostctlpb.AuthorizeStreamReply{Code: "BANNER_FAILED"}
		}
	}
}

// pinAsksLocked 是设置页显示的“在等你输入 PIN”。调用方持有 mu。
func (n *Node) pinAsksLocked() []*ipcpb.PinAsk {
	n.prunePinsLocked()
	out := []*ipcpb.PinAsk{}
	for _, a := range n.pins {
		out = append(out, &ipcpb.PinAsk{PairingId: a.id, ClientName: a.name})
	}
	return out
}

// prunePinsLocked 丢掉超过 timing.PairingPending 的配对（Sunshine 那边 5 分钟就作废了）。
func (n *Node) prunePinsLocked() {
	now := n.o.Clock.Now()
	keep := n.pins[:0]
	for _, a := range n.pins {
		if now.Sub(a.at) < timing.PairingPending {
			keep = append(keep, a)
		}
	}
	n.pins = keep
}

// dropPinLocked 把这次配对从等待名单里拿掉，返回它（没有时为 nil）。
func (n *Node) dropPinLocked(id string) *pinAsk {
	for i, a := range n.pins {
		if a.id == id {
			n.pins = append(n.pins[:i:i], n.pins[i+1:]...)
			return a
		}
	}
	return nil
}

// pairedList 是设置页的已配对 iPhone。
func (n *Node) pairedList() []*ipcpb.PairedPhone {
	out := []*ipcpb.PairedPhone{}
	for _, ph := range n.phones.List() {
		out = append(out, &ipcpb.PairedPhone{Id: ph.ID, Name: ph.Name, PairedAt: ph.PairedAt})
	}
	return out
}

// uuid4 生成配对编号（data-dictionary.md：UUID v4）。
func uuid4() string {
	b := make([]byte, 16)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	b[6], b[8] = b[6]&0x0f|0x40, b[8]&0x3f|0x80
	return fmt.Sprintf("%x-%x-%x-%x-%x", b[0:4], b[4:6], b[6:8], b[8:10], b[10:])
}
