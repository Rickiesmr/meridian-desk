// Mac 的硬件信息：sw_vers 读系统版本，sysctl hw.model 读机型标识（MacBookPro18,1 → 笔记本），K-13。
package guard

import (
	"os/exec"
	"strings"
)

// ReadHardware 读 sw_vers 的系统版本和 sysctl hw.model 的机型标识（formFromModel）。
func ReadHardware() Hardware {
	h := Hardware{FormFactor: FormLaptop}
	if out, err := exec.Command("/usr/bin/sw_vers", "-productVersion").Output(); err == nil {
		h.OSDisplay = "macOS " + strings.TrimSpace(string(out))
	}
	if out, err := exec.Command("/usr/sbin/sysctl", "-n", "hw.model").Output(); err == nil {
		h.FormFactor = formFromModel(strings.TrimSpace(string(out)))
	}
	return h
}
