//go:build !darwin

package guard

// PermissionReset：只有 Mac 有系统隐私授权要清（tcc_darwin.go），别的系统返回 nil，组网服务就不调。
func PermissionReset(marker, version string) func(screen, ax bool) ([]string, error) { return nil }
