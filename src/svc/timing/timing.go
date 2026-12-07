// Package timing 集中放组网服务用到的时间常数，每个都注明来自哪条需求。
// 改这里的数字等于改需求，先改 specs/001-一体化远控/spec.md 再改代码（docs/standards/backend.md）。
package timing

import "time"

const (
	// RestartDelay 是推流进程退出后到重新拉起的等待时间。
	// R-009 要求 10 秒内拉起；留 1 秒是为了让端口和显卡编码会话先释放，避免立刻再崩。
	RestartDelay = 1 * time.Second

	// EarlyExitWindow 内又退出的算一次失败（R-009：拉起后 30 秒内又退出）。
	EarlyExitWindow = 30 * time.Second

	// FailureWindow 是累计失败次数的滑动窗口（R-009：5 分钟内累计 3 次）。
	FailureWindow = 5 * time.Minute

	// MaxFailures 次失败后标为“推流服务异常”并停止自动重启（R-009）。
	MaxFailures = 3
)
