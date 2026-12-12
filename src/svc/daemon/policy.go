// Package daemon 是守护：拉起、监控、重启推流进程（R-009）。
// 这个文件只放重启决策，不碰进程，时间由调用方传入，方便用假时钟测试（docs/standards/testing.md）。
package daemon

import (
	"time"

	"meridiandesk/svc/timing"
)

// State 是守护对推流进程的判断，界面上显示成对应的状态标签。
type State int

const (
	// Running 表示推流进程在跑，或正在等待自动重启。
	Running State = iota
	// Abnormal 表示 5 分钟内失败 3 次，已停止自动重启，界面显示“推流服务异常”（R-009）。
	Abnormal
)

// Decision 是推流进程退出后守护该做的事。
type Decision struct {
	Restart bool          // 是否重新拉起
	After   time.Duration // 等多久再拉起
}

// Policy 记录拉起时间和失败时间，按 R-009 决定要不要重启。零值不可用，用 NewPolicy。
type Policy struct {
	state     State
	startedAt time.Time
	failures  []time.Time // 只保留 FailureWindow 内的失败时刻
}

// NewPolicy 返回一个刚拉起推流进程时的策略，now 是这次拉起的时间。
func NewPolicy(now time.Time) *Policy {
	return &Policy{state: Running, startedAt: now}
}

// State 返回当前判断。
func (p *Policy) State() State { return p.state }

// OnExit 在推流进程退出时调用，返回是否以及多久后重启。
// 拉起后 EarlyExitWindow 内退出算一次失败；FailureWindow 内累计 MaxFailures 次就转为 Abnormal，不再重启。
// 正常运行超过 EarlyExitWindow 后退出不算失败，照常重启：推流进程也可能因显卡驱动更新等原因正常退出。
func (p *Policy) OnExit(now time.Time) Decision {
	if p.state == Abnormal {
		return Decision{}
	}
	if now.Sub(p.startedAt) < timing.EarlyExitWindow {
		p.failures = append(p.failures, now)
	}
	p.dropOld(now)
	if len(p.failures) >= timing.MaxFailures {
		p.state = Abnormal
		return Decision{}
	}
	return Decision{Restart: true, After: timing.RestartDelay}
}

// OnStarted 在推流进程真正拉起后调用，从这时开始算 EarlyExitWindow。
func (p *Policy) OnStarted(now time.Time) {
	p.startedAt = now
}

// OnRemoteRestart 在本机主人从控制端点“远程重启服务”时调用：清零失败计数、恢复自动重启（R-009）。
// 只接受同组网账号的请求由 peer 包把关，这里不判断身份。
func (p *Policy) OnRemoteRestart() Decision {
	p.state = Running
	p.failures = nil
	return Decision{Restart: true}
}

func (p *Policy) dropOld(now time.Time) {
	keep := p.failures[:0]
	for _, t := range p.failures {
		if now.Sub(t) < timing.FailureWindow {
			keep = append(keep, t)
		}
	}
	p.failures = keep
}
