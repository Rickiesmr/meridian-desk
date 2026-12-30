// 内置 tailscaled 的日志哪几类写进 svc.log（R-008 查“为什么变中继了”）。单独一个文件、不带构建标签：验收测试构建也要编它的测试。
package main

import (
	"fmt"
	"log/slog"
	"strings"
)

// pathLogMarks 是 tailscaled 日志里和“直连还是中继”有关的几类行：选定 / 换了到某台电脑的路径（now using）、
// 本机网络探测结果（netcheck report：UDP 通不通、NAT 是否随目的地变端口、IPv6）、本机对外地址变了、换了常用中继。
// 用户 2026-12-11 两次问“为什么变中继了”，日志里却什么都没有（tailscaled 的日志原来全按调试级别丢掉）。
// 另加我们自己在 tsnode 里记的 “meridiandesk:” 行（重启后沿用登录，2026-12-11）和“绕过本机 VPN”行（只有条数和网卡名，
// 没有地址；2026-12-30 查中继时发现它一直没写进日志）。
var pathLogMarks = []string{"now using", "netcheck: report", "endpoints changed", "home is now derp", "meridiandesk:", "绕过本机 VPN"}

// tailscaledLog 把 tailscaled 的日志交给服务日志：pathLogMarks 那几类按 INFO 写进 svc.log，其余按调试级别（平时不写）。
// 这几类行里有本机和对方的外网地址，只留在本机日志文件里，用户排查时自己看或发来。
func tailscaledLog(log *slog.Logger) func(string, ...any) {
	return func(f string, a ...any) {
		line := fmt.Sprintf(f, a...)
		for _, m := range pathLogMarks {
			if strings.Contains(line, m) {
				log.Info(line, "from", "tailscaled")
				return
			}
		}
		log.Debug(line, "from", "tailscaled")
	}
}
