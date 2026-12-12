// 防火墙规则（design.md「安全」、单向门 U-5；R-003、R-005、R-010）：这台电脑该有哪些入站规则，各自只放行谁。
// 这里只算规则（纯函数，单元测试覆盖），怎么落到系统上由 System.Firewall 做：Win 用 netsh，Mac 只管兜底端口（pf 锚点），
// 验收测试构建把规则报给假组网，驱动据此判断“从局域网 / 公网 / 某台电脑能不能连到”（T-R005-2、T-R010-1）。
package guard

import (
	"fmt"
	"slices"
	"strconv"
	"strings"
	"time"

	"meridiandesk/svc/config"
)

// TailnetRange 是组网地址段：推流和设备间协议只放行它。
const TailnetRange = "100.64.0.0/10"

// PublicV6Range 是公网 IPv6 单播段（2000::/3）：公网直连只对它开，不顺带放开 IPv4 和内网地址。
const PublicV6Range = "2000::/3"

// DirectPort 是公网直连入口的端口（同 direct.Port；guard 不依赖 direct 包，这里再写一次）。
const DirectPort = 47911

// 规则名（Win 防火墙里看得到）。只用英文：netsh 的输出随系统语言变，按名字找。
const (
	RulePeer        = "meridiandesk-peer-tcp"
	RuleStreamTCP   = "meridiandesk-stream-tcp"
	RuleStreamUDP   = "meridiandesk-stream-udp"
	RuleFallbackTCP = "meridiandesk-fallback-tcp"
	// 公网直连（R-036）：入口和推流端口对公网 IPv6 开放。只在开着公网直连时建；谁能连由入口的 PIN、证书和推流授权钩子管
	RuleDirectTCP       = "meridiandesk-direct-tcp"
	RuleDirectStreamTCP = "meridiandesk-direct-stream-tcp"
	RuleDirectStreamUDP = "meridiandesk-direct-stream-udp"
)

// LegacyRulePrefix 是 0.1.33 及以前的规则名前缀（内部代号 onedesk，specs/004 R-402）。升级后旧规则没人管，
// 组网服务启动后第一次落实规则时删掉，免得旧的兜底规则还放行着已经不是本人的电脑。
const LegacyRulePrefix = "onedesk-"

// LegacyRules 返回旧版本可能留下的规则名：和现在的规则一一对应，只是前缀不同。
func LegacyRules(names []string) []string {
	out := make([]string, 0, len(names))
	for _, n := range names {
		out = append(out, LegacyRulePrefix+strings.TrimPrefix(n, "meridiandesk-"))
	}
	return out
}

// 推流端口：Sunshine 以 47989 为基准的固定偏移（HTTPS -5、HTTP 0、RTSP +21；视频 +9、控制 +10、音频 +11、麦克风 +13）。
// 网页管理端口（+1）不放行：我们不用 Sunshine 的网页配置。
var (
	StreamTCP = []int{47984, 47989, 48010}
	StreamUDP = []int{47998, 47999, 48000, 48002}
)

// 兜底远程桌面端口：Win 远程桌面 3389，Mac 屏幕共享 5900。
const (
	FallbackPortWin = 3389
	FallbackPortMac = 5900
)

// 系统版本类别（peer.Status.os_edition）：兜底矩阵要分 Win 专业版和家庭版（家庭版没有远程桌面服务）。
const (
	EditionMac     = "mac"
	EditionWinPro  = "win_pro"
	EditionWinHome = "win_home"
)

// firewallRecheck：规则没变时多久再核对一次系统里的规则（design.md「安全」每 60 秒校验；系统升级、别的软件、用户重置可能删掉）。
const firewallRecheck = 60 * time.Second

// Rule 是一条入站放行规则。From 是放行的来源（地址或网段）；为空的规则不该出现（等于谁都不放行，直接不建）。
type Rule struct {
	Name  string
	Proto string // TCP / UDP
	Ports []int
	From  []string
}

// Firewall 是这台电脑此刻应有的防火墙状态。
type Firewall struct {
	Rules []Rule
	// FallbackService：系统远程桌面服务该不该开（Win 改注册表开远程桌面、停用系统自带的“远程桌面”规则组；
	// Mac 的屏幕共享只能用户在系统设置里打开，这里不动它）。
	FallbackService bool
}

// FallbackSupported：这台电脑能不能开兜底远程桌面（Win 家庭版没有远程桌面服务，R-010 矩阵）。
func FallbackSupported(edition string) bool { return edition != EditionWinHome }

// FirewallFor 按设置算出应有的规则。ownPeers 是本人其他电脑（同一用户编号的节点）的组网地址：
// 兜底端口只放行它们，被分享人虽然也在组网里，也连不到系统远程桌面（单向门 U-5，R-006 第 6 条）。
func FirewallFor(edition string, s config.Settings, ownPeers []string) Firewall {
	f := Firewall{Rules: []Rule{{Name: RulePeer, Proto: "TCP", Ports: []int{47910}, From: []string{TailnetRange}}}}
	if s.AllowControl {
		f.Rules = append(f.Rules,
			Rule{Name: RuleStreamTCP, Proto: "TCP", Ports: StreamTCP, From: []string{TailnetRange}},
			Rule{Name: RuleStreamUDP, Proto: "UDP", Ports: StreamUDP, From: []string{TailnetRange}})
	}
	if s.DirectOn {
		f.Rules = append(f.Rules, Rule{Name: RuleDirectTCP, Proto: "TCP", Ports: []int{DirectPort}, From: []string{PublicV6Range}})
		if s.AllowControl {
			f.Rules = append(f.Rules,
				Rule{Name: RuleDirectStreamTCP, Proto: "TCP", Ports: StreamTCP, From: []string{PublicV6Range}},
				Rule{Name: RuleDirectStreamUDP, Proto: "UDP", Ports: StreamUDP, From: []string{PublicV6Range}})
		}
	}
	if s.FallbackDesktop && FallbackSupported(edition) {
		f.FallbackService = true
		if len(ownPeers) > 0 {
			port := FallbackPortWin
			if edition == EditionMac {
				port = FallbackPortMac
			}
			from := slices.Clone(ownPeers)
			slices.Sort(from) // 顺序固定：比较“规则变了没有”时不因组网状态里的先后变化而重建
			f.Rules = append(f.Rules, Rule{Name: RuleFallbackTCP, Proto: "TCP", Ports: []int{port}, From: slices.Compact(from)})
		}
	}
	return f
}

// Equal 判断两份防火墙状态是否一样（系统实现据此决定要不要重建规则）。
func (f Firewall) Equal(o Firewall) bool {
	return f.FallbackService == o.FallbackService && slices.EqualFunc(f.Rules, o.Rules, Rule.Equal)
}

// Equal 判断两条规则是否一样。
func (r Rule) Equal(o Rule) bool {
	return r.Name == o.Name && r.Proto == o.Proto && slices.Equal(r.Ports, o.Ports) && slices.Equal(r.From, o.From)
}

// Rule 返回名字为 name 的规则；没有时第二个返回值为假。
func (f Firewall) Rule(name string) (Rule, bool) {
	i := slices.IndexFunc(f.Rules, func(r Rule) bool { return r.Name == name })
	if i < 0 {
		return Rule{}, false
	}
	return f.Rules[i], true
}

// PFRules 把兜底那条规则写成 Mac pf 锚点的语法：先放行本人其他电脑，再挡掉其余（quick：命中就停）。回环不挡。没开兜底时为空（清空锚点）。
func PFRules(want Firewall) string {
	if !want.FallbackService {
		return ""
	}
	var b strings.Builder
	port := strconv.Itoa(FallbackPortMac)
	if r, ok := want.Rule(RuleFallbackTCP); ok {
		fmt.Fprintf(&b, "pass in quick proto tcp from { %s } to any port %s\n", strings.Join(r.From, ", "), port)
	}
	fmt.Fprintf(&b, "block in quick on ! lo0 proto tcp to any port %s\n", port)
	return b.String()
}
