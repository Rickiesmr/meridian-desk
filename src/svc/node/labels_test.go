// 设备列表状态标签的单元测试（src/protocol/errors.md「状态标签」，R-003、R-004、R-011）。
package node

import (
	"testing"

	"meridiandesk/svc/protocol/peerpb"
)

func TestPeerLabelPrecedence(t *testing.T) {
	ready := func() *peerpb.Status {
		return &peerpb.Status{AllowControl: true, PermissionsOk: true, HostState: peerpb.HostState_HOST_STATE_RUNNING}
	}
	cases := []struct {
		name string
		edit func(*peerpb.Status)
		want string
	}{
		{"正常", func(*peerpb.Status) {}, ""},
		{"被占用", func(s *peerpb.Status) { s.ControlledBy = "bob" }, "busy"},
		{"缺权限", func(s *peerpb.Status) { s.PermissionsOk = false; s.ControlledBy = "bob" }, "missing_permission"},
		{"没开放", func(s *peerpb.Status) { s.AllowControl = false; s.PermissionsOk = false }, "not_open"},
		// 等登录排最前：Mac 没人登录时推流进程不在，权限也回报不了，先让人去登录
		{"等登录", func(s *peerpb.Status) {
			s.HostState = peerpb.HostState_HOST_STATE_WAITING_LOGIN
			s.AllowControl, s.PermissionsOk = false, false
		}, "waiting_login"},
		// 推流服务异常排在开关前：要主人远程重启，关着允许被控时也该知道推流坏了（R-009）
		{"推流异常", func(s *peerpb.Status) {
			s.HostState = peerpb.HostState_HOST_STATE_ABNORMAL
			s.AllowControl = false
		}, "host_abnormal"},
		{"正在拉起不挡", func(s *peerpb.Status) { s.HostState = peerpb.HostState_HOST_STATE_STARTING }, ""},
	}
	for _, c := range cases {
		s := ready()
		c.edit(s)
		if got := peerLabel(s); got != c.want {
			t.Errorf("%s：得到 %q，要 %q", c.name, got, c.want)
		}
	}
}

func TestSelfLabel(t *testing.T) {
	if got := selfLabel(&peerpb.Status{AllowControl: true, PermissionsOk: true}); got != "" {
		t.Errorf("可被控应为空标签，得到 %q", got)
	}
	if got := selfLabel(&peerpb.Status{AllowControl: true}); got != "missing_permission" {
		t.Errorf("缺权限：得到 %q", got)
	}
	if got := selfLabel(&peerpb.Status{PermissionsOk: false}); got != "not_open" {
		t.Errorf("没开放优先：得到 %q", got)
	}
}
