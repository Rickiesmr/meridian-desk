// Mac 上怎么开、关 awdl0，怎么看上网走的是不是 Wi-Fi（规则在 awdl.go，R-045）。组网服务是 root LaunchDaemon，有权改接口。
package guard

import (
	"fmt"
	"log/slog"
	"net"
	"os/exec"
	"strings"
	"time"
)

const (
	awdlInterface = "awdl0"
	// 放在 /var/run：重启电脑时系统清空它、也自己打开接口，两边一致
	awdlMark = "/var/run/meridiandesk-awdl-paused"
)

// NewAirDropPause 返回本平台的“暂停隔空投送接口”（node.Options.PauseAirDrop）。
// 组网服务上次在远程中崩溃、接口还关着的话，这里先还回去。
func NewAirDropPause(log *slog.Logger) func(on bool) error {
	p := &awdlPause{isUp: awdlUp, set: awdlSet, onWifi: onWifi, mark: awdlMark,
		every: time.Second, wifiEvery: 10 * time.Second, log: log}
	if err := p.Recover(); err != nil {
		log.Warn("上次远程时关掉的隔空投送接口还不回去", "err", err)
	}
	return p.Set
}

func awdlUp() bool {
	i, err := net.InterfaceByName(awdlInterface)
	return err == nil && i.Flags&net.FlagUp != 0
}

func awdlSet(up bool) error {
	arg := "down"
	if up {
		arg = "up"
	}
	if out, err := exec.Command("/sbin/ifconfig", awdlInterface, arg).CombinedOutput(); err != nil {
		return fmt.Errorf("ifconfig %s %s：%w（%s）", awdlInterface, arg, err, strings.TrimSpace(string(out)))
	}
	return nil
}

// onWifi 看优先级最高的那块真网卡是不是 Wi-Fi。读不出来时当成是：多停一会儿隔空投送，好过画面一直顿。
func onWifi() bool {
	nwi, _ := exec.Command("/usr/sbin/scutil", "--nwi").Output()
	for _, name := range networkInterfaces(string(nwi)) {
		sum, _ := exec.Command("/usr/sbin/ipconfig", "getsummary", name).Output()
		if kind := interfaceType(string(sum)); kind != "" {
			return kind == "WiFi"
		}
	}
	return true
}
