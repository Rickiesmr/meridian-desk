// 本机正被控制时，设备列表本机那行写“正在被谁控制”，会话开始和结束都立刻刷新（bugfix.md 2026-12-30）。
package node

import (
	"testing"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

func TestSelfLabelBusy(t *testing.T) {
	if got := selfLabel(&peerpb.Status{AllowControl: true, PermissionsOk: true, ControlledBy: "alice"}); got != "busy" {
		t.Errorf("正被控制：得到 %q", got)
	}
	if got := selfLabel(&peerpb.Status{PermissionsOk: true, ControlledBy: "alice"}); got != "not_open" {
		t.Errorf("刚关掉允许被控、正在收尾：得到 %q", got)
	}
}

func TestSelfRowFollowsSession(t *testing.T) {
	n, _ := listNode(t)
	n.settings.AllowControl = true
	n.adm = admission.New(admission.Options{AllowControl: true, NewToken: newToken})
	id, ch := n.devSubs.add()
	defer n.devSubs.remove(id)
	// last 返回最近一次推给主界面的本机那行；没推就是空
	last := func() (self *ipcpb.Device) {
		for {
			select {
			case l := <-ch:
				self = l.Devices[0]
			default:
				return self
			}
		}
	}
	n.handle(admission.Requested{Request: admission.Request{ID: "r1", FP: "fp",
		From: admission.Requester{Person: "alice", Name: "alice", Device: "办公室电脑", Owner: true}}, Now: listT0})
	n.handle(admission.BannerShown{ID: "r1", Seq: 1, Now: listT0})
	if n.adm.Mode() != admission.InSession {
		t.Fatalf("前提：会话该建立了，现在是 %v", n.adm.Mode())
	}
	if d := last(); d == nil || d.ControlledBy != "alice（办公室电脑）" {
		t.Fatalf("会话开始要推本机那行，写谁从哪台电脑控制：%v", d)
	}
	n.handle(admission.ControllerEnded{ID: "r1", Now: listT0})
	n.handle(admission.Kicked{FP: "fp", Now: listT0})
	if d := last(); d == nil || d.ControlledBy != "" {
		t.Fatalf("会话结束要推本机那行，不再写被控制：%v", d)
	}
}
