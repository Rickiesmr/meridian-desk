// 准入状态机在组网服务里的执行：事件按到达顺序交给 admission.Machine，动作转成发给控制端、后台模式、推流进程的消息
// （R-005、R-006、R-012，单向门 U-4；第 4 步模型检查依赖这里的先进先出）。
package node

import (
	"time"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/daemon"
	"meridiandesk/svc/guard"
	"meridiandesk/svc/protocol/hostctlpb"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
	"meridiandesk/svc/timing"
)

// handle 把一个准入事件交给状态机，并按顺序执行它要的动作（见包注释“并发”）。返回动作，调用方从里面取回复。
func (n *Node) handle(ev admission.Event) []admission.Effect {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.handleLocked(ev)
}

// handleLocked 同 handle，调用方已持有 mu。
func (n *Node) handleLocked(ev admission.Event) []admission.Effect {
	es := n.adm.Handle(ev)
	if h, by := n.hijackedLocked(), n.selfControlledByLocked(); h != n.hijack || by != n.selfBusy {
		// 被控制开始或结束：本机那行立刻写上或去掉“正在被谁控制”；对方不是本人时，列表同时收成只有本机一行、或恢复（U-10）。
		// 先于提示条等动作发出：会话结束时后台模式看到提示条收起，列表已经恢复了
		n.hijack, n.selfBusy = h, by
		n.devSubs.send(n.deviceListLocked())
	}
	// 本人、总是允许的请求一进来就直接等提示条：不给控制端发“等待对方允许”，界面不会闪一下（R-005 不弹允许）
	straight := map[admission.RequestID]bool{}
	for _, e := range es {
		if b, ok := e.(admission.ShowBanner); ok {
			straight[b.ID] = true
		}
	}
	var unsaved []admission.PersonID
	for _, e := range es {
		if q, ok := e.(admission.Queued); ok && straight[q.To] {
			continue
		}
		n.apply(e)
		if a, ok := e.(admission.SetAlwaysAllow); ok && a.On && !n.o.Always.Has(string(a.Person)) {
			unsaved = append(unsaved, a.Person)
		}
	}
	// 打开“总是允许”没存上：状态机里也退回去，下次照问。否则名单上没有他、却一直不问就放进来，到重启才停
	for _, p := range unsaved {
		n.handleLocked(admission.AlwaysSet{Person: p, On: false, Now: n.o.Clock.Now()})
	}
	if len(es) > 0 {
		n.statSubs.send(n.statusLocked()) // 被占用、空闲会改变别人列表上的标签
		n.sessionsChanged()
	}
	return es
}

func (n *Node) apply(e admission.Effect) {
	switch e := e.(type) {
	case admission.Queued:
		n.sendControl(e.To, &peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Waiting{Waiting: &peerpb.Waiting{
			SecondsLeft: uint32(timing.AskTimeout / time.Second), QueuePosition: uint32(e.Position - 1)}}}, false)
	case admission.Allowed:
		self := n.o.Net.State().Self
		a := &peerpb.Allowed{GrantToken: string(e.Grant), StreamEndpoint: hostPort(self.Addr, StreamPort),
			StreamServerCertPem: n.o.Identity.CertPEM, // 控制端没配对过，靠它钉证书（实验 E5）
			Displays:            n.displaysLocked()}
		if c, ok := n.controls[e.To]; ok && c.direct && n.dir.srv != nil {
			// 公网直连（R-036）：推流也走公网地址；控制端没有设备列表，告诉它这台叫什么
			a.StreamEndpoint, a.HostName = hostPort(n.dir.addr.String(), StreamPort), self.Name
		}
		n.sendControl(e.To, &peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Allowed{Allowed: a}}, false)
	case admission.Refused:
		// 被控端日志里要看得出为什么没连上（2026-12-11：用户只看到控制端报 BANNER_FAILED，被控端没有任何记录）
		n.o.Log.Info("请求没放行", "request", string(e.To), "code", e.Code, "agents", n.agents)
		n.sendControl(e.To, &peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Refused{Refused: &peerpb.Refused{Code: e.Code, Detail: e.Detail}}}, true)
	case admission.Ended:
		n.o.Log.Info("会话结束", "request", string(e.To), "code", e.Code, "agents", n.agents)
		n.ended.add(e.To, e.Code)
		n.sendControl(e.To, &peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Ended{Ended: &peerpb.Ended{Code: e.Code}}}, true)
	case admission.AskQueue:
		q := &ipcpb.AskQueue{}
		for _, r := range e.Asks {
			q.Asks = append(q.Asks, &ipcpb.Ask{RequestId: string(r.ID), Who: r.From.Name, WhoLogin: r.From.Login,
				FromDevice: r.From.Device, SecondsLeft: uint32(timing.AskTimeout / time.Second), Direct: r.From.Direct})
		}
		n.asks = q
		n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_AskQueue{AskQueue: q}})
	case admission.ShowBanner:
		b := &ipcpb.Banner{RequestId: string(e.ID), Who: e.From.Name, FromDevice: e.From.Device,
			Since: n.o.Clock.Now().UTC().Format(time.RFC3339), Reconnecting: e.Reconnecting, ShowSeq: e.Seq}
		if n.banner != nil && n.banner.RequestId == b.RequestId {
			b.Since = n.banner.Since // 同一会话的更新（重连、补出），会话开始时间不变
		}
		n.banner = b
		// agents 为 0 时没有后台模式收得到，2 秒后必然 BANNER_FAILED：日志里一眼能分出“没后台模式”和“画得太慢”
		n.o.Log.Info("发提示条", "request", b.RequestId, "seq", b.ShowSeq, "agents", n.agents)
		n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_ShowBanner{ShowBanner: b}})
	case admission.HideBanner:
		n.closeHistoryLocked(e.ID)
		n.banner = nil
		n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_HideBannerReason{HideBannerReason: string(e.ID)}})
		n.endShelfLocked(string(e.ID)) // 会话结束，控制端放上来的文件清空、没下完的停掉（R-035）
		n.endFilesLocked(string(e.ID))
	case admission.Kick:
		n.cmdSubs.send(&hostctlpb.HostCommand{Command: &hostctlpb.HostCommand_KickClientCertSha256{KickClientCertSha256: string(e.FP)}})
	case admission.SwitchDisplay:
		n.cmdSubs.send(&hostctlpb.HostCommand{Command: &hostctlpb.HostCommand_SwitchDisplayIndex{SwitchDisplayIndex: e.Display}})
	case admission.RestartHost:
		// 守护接进来之前（K-07）只记日志；真推流进程由守护按 R-009 重启
		n.o.Log.Warn("推流进程 5 秒没回报已断开，需要重启")
	case admission.Arm:
		t := e.Timer
		n.o.Clock.At(t.At, func() { n.handle(admission.TimerFired{Timer: t}) })
	case admission.SetAlwaysAllow:
		n.saveAlways(e)
	case admission.Record:
		n.o.Log.Info("会话建立", "request", string(e.ID), "how", string(e.How))
		n.openHistoryLocked(e)
	case admission.AuthorizeReply:
		// 由调用方（hostctl.AuthorizeStream）从返回值里取
	}
}

// sendControl 发给被控端某条 RequestControl 流；last 为真时这是最后一条，之后关流。
func (n *Node) sendControl(id admission.RequestID, u *peerpb.ControlUpdate, last bool) {
	c, ok := n.controls[id]
	if !ok {
		return // 控制端已经断开（流断了不结束会话，design.md「请求控制和放行」第 3 条），消息没人收
	}
	select {
	case c.ch <- u:
	default:
		n.o.Log.Warn("RequestControl 流积压，丢一条", "request", string(id))
	}
	if last {
		delete(n.controls, id)
		close(c.ch)
	}
}

// statusLocked 是本机此刻对别人报的状态（peer.Status）。调用方持有 mu。
// 推流进程状态来自守护（K-07）；没守护时报正常运行。“等待本机登录”优先：那时守护是暂停的。
func (n *Node) statusLocked() *peerpb.Status {
	sys := n.guard.Snapshot()
	s := &peerpb.Status{AllowControl: n.settings.AllowControl, PermissionsOk: guard.AllGranted(sys.Permissions(n.o.OS)),
		HostState: peerpb.HostState_HOST_STATE_RUNNING, Displays: n.displaysLocked(), FallbackEnabled: n.settings.FallbackDesktop,
		Filevault: sys.FileVault, OsEdition: sys.Edition}
	if n.host != nil {
		switch n.host.Phase() {
		case daemon.Starting:
			s.HostState = peerpb.HostState_HOST_STATE_STARTING
		case daemon.Down:
			s.HostState = peerpb.HostState_HOST_STATE_ABNORMAL
		}
	}
	if sys.WaitingLogin(n.o.OS) {
		s.HostState = peerpb.HostState_HOST_STATE_WAITING_LOGIN
	}
	if who, _, ok := n.adm.Controller(); ok {
		s.ControlledBy = who.Name
	}
	return s
}

// notReadyLocked：「允许被控」开着、但这台电脑此刻推不了流时，请求控制直接回的错误码（R-003、R-011）；能推流时为空。
// 放在准入状态机外面：它只看系统条件，不改会话状态，第 4 步的模型不用变。「允许被控」关着由状态机回 NOT_OPEN。
func (n *Node) notReadyLocked() string {
	if !n.settings.AllowControl {
		return ""
	}
	switch st := n.statusLocked(); {
	case st.HostState == peerpb.HostState_HOST_STATE_WAITING_LOGIN:
		return "WAITING_LOGIN"
	case st.HostState == peerpb.HostState_HOST_STATE_ABNORMAL:
		return "HOST_ABNORMAL"
	case !st.PermissionsOk:
		return "MISSING_PERMISSION"
	}
	return ""
}
