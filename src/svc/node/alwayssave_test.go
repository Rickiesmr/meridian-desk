// 总是允许存不进硬盘时（磁盘满、被别的程序占着）：说出来、能重试，这次运行和名单都按更严的来（R-006 第 3 条，bugfix.md 2026-12-30）。
package node

import (
	"context"
	"os"
	"path/filepath"
	"testing"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/trust"
)

// alwaysNode 返回一个名单存在临时目录里的节点；block 让之后的存盘都失败，返回的函数恢复。
func alwaysNode(t *testing.T, trusted ...string) (n *Node, path string, block func() func()) {
	t.Helper()
	path = filepath.Join(t.TempDir(), "trust.json")
	n, _ = listNode(t)
	var err error
	if n.o.Always, err = trust.LoadAlways(path); err != nil {
		t.Fatal(err)
	}
	var ids []admission.PersonID
	for _, p := range trusted {
		if err := n.o.Always.Set(p, p, true, listT0); err != nil {
			t.Fatal(err)
		}
		ids = append(ids, admission.PersonID(p))
	}
	n.adm = admission.New(admission.Options{AllowControl: true, AlwaysAllow: ids, NewToken: newToken})
	return n, path, func() func() {
		tmp := path + ".tmp" // 存盘先写这个文件：占成目录就写不进去
		if err := os.Mkdir(tmp, 0o700); err != nil {
			t.Fatal(err)
		}
		return func() { _ = os.Remove(tmp) }
	}
}

// asked 让这个人来请求一次，返回是不是要问电脑前的人。
func asked(n *Node, person string) bool {
	n.handle(admission.Requested{Request: admission.Request{ID: "r-" + admission.RequestID(person),
		From: admission.Requester{Person: admission.PersonID(person), Name: person}, FP: "fp"}, Now: listT0})
	return n.adm.Mode() == admission.Asking
}

func TestAlwaysOffReportsAndRetriesWhenSaveFails(t *testing.T) {
	n, path, block := alwaysNode(t, "u-bob")
	s, off := &ipcServer{n: n}, &ipcpb.AlwaysAllowMessage{PersonId: "u-bob"}
	unblock := block()
	if r, _ := s.SetAlwaysAllow(context.Background(), off); r.Code != "SAVE_FAILED" {
		t.Fatalf("没存上要说：%q", r.Code)
	}
	if !n.o.Always.Has("u-bob") {
		t.Fatal("名单要照硬盘上的显示（重启后还在），不能假装关掉了")
	}
	unblock()
	if r, _ := s.SetAlwaysAllow(context.Background(), off); r.Code != "" {
		t.Fatalf("能存了，再关一次要成功：%q", r.Code)
	}
	if a, err := trust.LoadAlways(path); err != nil || a.Has("u-bob") {
		t.Fatalf("重启后不能又回来：%v", err)
	}
	if !asked(n, "u-bob") {
		t.Fatal("关掉后再来要问")
	}
}

func TestAlwaysOffTakesEffectEvenWhenSaveFails(t *testing.T) {
	n, _, block := alwaysNode(t, "u-bob")
	defer block()()
	_, _ = (&ipcServer{n: n}).SetAlwaysAllow(context.Background(), &ipcpb.AlwaysAllowMessage{PersonId: "u-bob"})
	if !asked(n, "u-bob") {
		t.Fatal("没存上，这次运行也要按关掉算")
	}
}

func TestAlwaysOnUndoneWhenSaveFails(t *testing.T) {
	n, _, block := alwaysNode(t)
	defer block()()
	n.handle(admission.AlwaysSet{Person: "u-bob", Name: "bob", On: true, Now: listT0})
	if n.o.Always.Has("u-bob") {
		t.Fatal("没存上就不在名单里")
	}
	if !asked(n, "u-bob") {
		t.Fatal("名单上没有他，就不能不问就放进来")
	}
}
