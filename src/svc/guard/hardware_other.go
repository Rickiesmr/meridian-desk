//go:build !windows && !darwin

package guard

// ReadHardware：只有 Win、Mac 版（D-S2），其他平台只为编译和单元测试。
func ReadHardware() Hardware { return Hardware{FormFactor: FormDesktop} }
