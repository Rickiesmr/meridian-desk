//go:build !windows && !darwin

package guard

// NewSystem：只有 Win、Mac 版（D-S2）。其他平台只为了能编译和跑单元测试，什么都不防、什么都不建。
func NewSystem() System { return otherSystem{} }

type otherSystem struct{}

func (otherSystem) Console() Console                { return ConsoleDesktop }
func (otherSystem) FileVault() bool                 { return false }
func (otherSystem) OnPower() bool                   { return true }
func (otherSystem) KeepAwake(bool) error            { return nil }
func (otherSystem) Edition() string                 { return EditionWinPro }
func (otherSystem) Firewall(Firewall) (bool, error) { return true, nil }
func (otherSystem) Changed() <-chan struct{}        { return nil }
