// 守护重启策略的单元测试，对应 R-009 的验收标准。
package daemon

import (
	"testing"
	"time"

	"onedesk/svc/timing"
)

var t0 = time.Date(2026, 12, 8, 10, 0, 0, 0, time.UTC)

// crash 模拟“拉起后 d 时间退出”，返回守护的决定，并在要求重启时按决定的延迟再拉起。
func crash(p *Policy, now *time.Time, d time.Duration) Decision {
	*now = now.Add(d)
	dec := p.OnExit(*now)
	if dec.Restart {
		*now = now.Add(dec.After)
		p.OnStarted(*now)
	}
	return dec
}

func TestRestartsWithinTenSeconds(t *testing.T) {
	now := t0
	p := NewPolicy(now)
	dec := crash(p, &now, time.Hour)
	if !dec.Restart || dec.After > 10*time.Second {
		t.Fatalf("R-009 要求 10 秒内拉起，得到 %+v", dec)
	}
}

func TestThreeEarlyExitsInFiveMinutesIsAbnormal(t *testing.T) {
	now := t0
	p := NewPolicy(now)
	for i := 1; i < timing.MaxFailures; i++ {
		if dec := crash(p, &now, 5*time.Second); !dec.Restart {
			t.Fatalf("第 %d 次失败就停了", i)
		}
	}
	if dec := crash(p, &now, 5*time.Second); dec.Restart {
		t.Fatal("第 3 次失败后应停止自动重启")
	}
	if p.State() != Abnormal {
		t.Fatal("应标为推流服务异常")
	}
	if dec := p.OnExit(now.Add(time.Minute)); dec.Restart {
		t.Fatal("异常后不应再自动重启")
	}
}

func TestLongRunningExitIsNotFailure(t *testing.T) {
	now := t0
	p := NewPolicy(now)
	for i := 0; i < 10; i++ {
		if dec := crash(p, &now, timing.EarlyExitWindow); !dec.Restart {
			t.Fatalf("运行满 30 秒后退出不算失败，第 %d 次却停了", i+1)
		}
	}
}

func TestFailuresOutsideWindowAreForgotten(t *testing.T) {
	now := t0
	p := NewPolicy(now)
	crash(p, &now, 5*time.Second)
	crash(p, &now, 5*time.Second)
	// 过了 5 分钟再失败一次，前两次已经出窗口
	now = now.Add(timing.FailureWindow)
	p.OnStarted(now)
	if dec := crash(p, &now, 5*time.Second); !dec.Restart {
		t.Fatal("窗口外的旧失败不应计入")
	}
}

func TestRemoteRestartClearsAbnormal(t *testing.T) {
	now := t0
	p := NewPolicy(now)
	for i := 0; i < timing.MaxFailures; i++ {
		crash(p, &now, time.Second)
	}
	if dec := p.OnRemoteRestart(); !dec.Restart || p.State() != Running {
		t.Fatal("远程重启应恢复并拉起")
	}
	p.OnStarted(now)
	if dec := crash(p, &now, time.Second); !dec.Restart {
		t.Fatal("远程重启后失败计数应清零")
	}
}
