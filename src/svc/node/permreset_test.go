// 需求 003 R-041：推流进程回报权限没生效时，组网服务自动清掉失效的授权记录（不让用户敲 tccutil）；都有时不清。
package node

import (
	"testing"

	"meridiandesk/svc/protocol/hostctlpb"
)

func TestReportPermissionsResetsOnlyWhenMissing(t *testing.T) {
	type call struct{ screen, ax bool }
	var calls []call
	n, _ := listNode(t) // list_test.go 的假组网节点
	n.o.ResetPermissions = func(screen, ax bool) ([]string, error) {
		calls = append(calls, call{screen, ax})
		return nil, nil // 这一版清过了：不重拉推流进程（n.host 为空也不会碰）
	}
	s := &hostServer{n: n}
	if _, err := s.ReportPermissions(t.Context(), &hostctlpb.Permissions{ScreenRecording: true, Accessibility: true}); err != nil {
		t.Fatal(err)
	}
	if len(calls) != 0 {
		t.Fatalf("两项都有时不该清授权，清了 %v", calls)
	}
	if _, err := s.ReportPermissions(t.Context(), &hostctlpb.Permissions{ScreenRecording: true, Accessibility: false}); err != nil {
		t.Fatal(err)
	}
	if len(calls) != 1 || calls[0] != (call{true, false}) {
		t.Fatalf("辅助功能没有时该清一次、只报辅助功能缺，得到 %v", calls)
	}
}
