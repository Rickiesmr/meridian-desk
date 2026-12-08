// 守护重启策略的单元测试，对应 R-009 的验收标准。
// 边界值故意写字面数字（29/30 秒、4 分 59 秒 / 5 分 01 秒、3 次），不引用 timing 包的常量：
// 有人改了常量，测试要红，提醒他先改需求。
package daemon

import (
	"testing"
	"time"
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

// failAt 让进程在 at 时刻异常退出（拉起后 1 秒），用来精确摆放失败时刻。
func failAt(p *Policy, at time.Time) Decision {
	p.OnStarted(at.Add(-time.Second))
	return p.OnExit(at)
}

func TestRestartsWithinTenSeconds(t *testing.T) {
	now := t0
	p := NewPolicy(now)
	dec := crash(p, &now, time.Hour)
	if !dec.Restart || dec.After > 10*time.Second {
		t.Fatalf("R-009 要求 10 秒内拉起，得到 %+v", dec)
	}
}

func TestThirdExitAt29sIsAbnormal(t *testing.T) {
	now := t0
	p := NewPolicy(now)
	for i := 1; i <= 2; i++ {
		if dec := crash(p, &now, 29*time.Second); !dec.Restart {
			t.Fatalf("第 %d 次失败就停了", i)
		}
	}
	if dec := crash(p, &now, 29*time.Second); dec.Restart {
		t.Fatal("拉起后 29 秒退出算失败，第 3 次失败后应停止自动重启")
	}
	if p.State() != Abnormal {
		t.Fatal("应标为推流服务异常")
	}
	if dec := p.OnExit(now.Add(time.Minute)); dec.Restart {
		t.Fatal("异常后不应再自动重启")
	}
}

func TestExitAt30sOrLaterIsNotFailure(t *testing.T) {
	for _, d := range []time.Duration{30 * time.Second, 31 * time.Second} {
		now := t0
		p := NewPolicy(now)
		for i := 0; i < 10; i++ {
			if dec := crash(p, &now, d); !dec.Restart {
				t.Fatalf("运行 %v 后退出不算失败，第 %d 次却停了", d, i+1)
			}
		}
	}
}

func TestThreeFailuresWithin4m59sCount(t *testing.T) {
	p := NewPolicy(t0)
	failAt(p, t0)
	failAt(p, t0.Add(2*time.Minute))
	if dec := failAt(p, t0.Add(4*time.Minute+59*time.Second)); dec.Restart || p.State() != Abnormal {
		t.Fatal("3 次失败落在 4 分 59 秒内，应标异常")
	}
}

func TestFailureOlderThan5m01sForgotten(t *testing.T) {
	p := NewPolicy(t0)
	failAt(p, t0)
	failAt(p, t0.Add(2*time.Minute))
	if dec := failAt(p, t0.Add(5*time.Minute+time.Second)); !dec.Restart || p.State() == Abnormal {
		t.Fatal("第 1 次失败已过 5 分 01 秒，不应计入")
	}
}

func TestRemoteRestartClearsAbnormal(t *testing.T) {
	now := t0
	p := NewPolicy(now)
	for i := 0; i < 3; i++ {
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
