// 本机硬件信息（主界面对齐原型，K-13）：系统版本文字和电脑形态（台式机、笔记本、Mac mini、iMac），
// 经 peer.HelloReply.form_factor 告诉别的电脑，列表图标和检查器渲染图按它画。各系统的读法在 hardware_<系统>.go。
package guard

import "strings"

// 电脑形态（Device.form_factor）：主界面按它选列表图标和检查器里的渲染图（design.md「主界面对齐原型」，原型 prototype/index.html 的 ICON、hero）。
// 只分界面上画得出的四种；读不出来时 Win 按台式机、Mac 按笔记本（最常见的那种）。
const (
	FormDesktop = "desktop" // 台式机（显示器 + 主机）、Mac Studio、Mac Pro
	FormLaptop  = "laptop"  // 笔记本、MacBook
	FormMini    = "mini"    // Mac mini
	FormIMac    = "imac"    // iMac（一体机）
)

// Hardware 是这台电脑的系统版本文字和形态，握手时告诉别的电脑（peer.HelloReply），离线后也留在对端缓存里。
type Hardware struct {
	OSDisplay  string // 列表第二行，如“Windows 11 专业版”“macOS 15.4”；读不出来时为空
	FormFactor string // FormDesktop 等
}

// editionText 是 EditionID 的中文叫法（和兜底矩阵的家庭版判断同源：Core 开头都是家庭版）。不认识的版本只写“Windows 11”。
func editionText(id string) string {
	switch {
	case strings.HasPrefix(id, "Core"):
		return " 家庭版"
	case id == "Professional", id == "ProfessionalN":
		return " 专业版"
	case id == "ProfessionalWorkstation":
		return " 专业工作站版"
	case id == "Enterprise", id == "EnterpriseN":
		return " 企业版"
	case id == "Education", id == "EducationN":
		return " 教育版"
	}
	return ""
}

// formFromModel 按 Mac 的 sysctl hw.model 机型标识分形态：MacBook… 是笔记本，iMac… 是一体机，Macmini… 是 Mac mini；
// Apple 芯片的 Mac Studio、Mac Pro 标识是“Mac13,1”这种，按台式机画；认不出按笔记本。
func formFromModel(model string) string {
	switch {
	case strings.HasPrefix(model, "MacBook"):
		return FormLaptop
	case strings.HasPrefix(model, "iMac"):
		return FormIMac
	case strings.HasPrefix(model, "Macmini"):
		return FormMini
	case strings.HasPrefix(model, "Mac"):
		return FormDesktop
	}
	return FormLaptop
}
