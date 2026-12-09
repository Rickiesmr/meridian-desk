// Windows 的硬件信息：注册表读版本号和版本（家庭版、专业版），有电池算笔记本，K-13。
package guard

import (
	"strconv"
	"unsafe"

	"golang.org/x/sys/windows/registry"
)

// ReadHardware 读注册表的版本号和 EditionID，读电源状态判断有没有电池。
// 不用注册表的 ProductName：Win11 上它仍写“Windows 10”，要按内部版本号 22000 起算 Win11。
func ReadHardware() Hardware {
	h := Hardware{FormFactor: FormDesktop}
	if hasBattery() {
		h.FormFactor = FormLaptop
	}
	k, err := registry.OpenKey(registry.LOCAL_MACHINE, `SOFTWARE\Microsoft\Windows NT\CurrentVersion`, registry.QUERY_VALUE)
	if err != nil {
		return h
	}
	defer k.Close()
	name := "Windows 10"
	if b, _, err := k.GetStringValue("CurrentBuildNumber"); err == nil {
		if n, _ := strconv.Atoi(b); n >= 22000 {
			name = "Windows 11"
		}
	}
	id, _, _ := k.GetStringValue("EditionID")
	h.OSDisplay = name + editionText(id)
	return h
}

// hasBattery：GetSystemPowerStatus 的 BatteryFlag 为 128 表示“没有系统电池”，即台式机；读不出来按台式机。
func hasBattery() bool {
	var st struct {
		ACLineStatus, BatteryFlag, BatteryLifePercent, SystemStatusFlag byte
		BatteryLifeTime, BatteryFullLifeTime                            uint32
	}
	if r, _, _ := procGetSystemPower.Call(uintptr(unsafe.Pointer(&st))); r == 0 {
		return false
	}
	return st.BatteryFlag != 128 && st.BatteryFlag != 255
}
