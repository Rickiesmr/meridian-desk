// Package about 是“关于”页的内容（R-015，K-12）：许可证、源码地址、第三方组件清单，加上构建时写进来的版本号和提交哈希。
//
// 第三方组件清单 third_party.json 有两个读者：这里（经 ipc.GetAbout 给主界面显示）和 Win 打包脚本
// tools/build/package_win.py（按 license_file 把许可证原文放进安装目录的 licenses 文件夹）。两边读同一份，
// 界面上列出来的和安装包里带的许可证不会对不上。
package about

import (
	_ "embed"
	"encoding/json"
)

// License 是本软件整体的许可证：Sunshine、Moonlight 都是 GPL-3.0-only，合在一起只能是它（ADR 0001「许可证」）。
const License = "GPL-3.0-only"

// Component 是一个第三方组件。
type Component struct {
	Name    string `json:"name"`
	License string `json:"license"`
	Version string `json:"version"`
	// LicenseFile 是许可证原文在仓库里的位置（相对仓库根目录），打包脚本用。
	LicenseFile string `json:"license_file"`
	// OS 非空时只有这个系统的安装包带它（win / mac）：libvncclient 只有 Win 版用（K-08b），wintun 是 Win 的网卡驱动。
	OS string `json:"os,omitempty"`
}

// Info 是“关于”页显示的全部内容。
type Info struct {
	Version    string
	Commit     string
	License    string
	SourceURL  string
	ThirdParty []Component
}

//go:embed third_party.json
var thirdPartyJSON []byte

// ThirdParty 返回 os（win / mac）的安装包里带的第三方组件，按界面显示顺序。
func ThirdParty(os string) []Component {
	var all []Component
	if err := json.Unmarshal(thirdPartyJSON, &all); err != nil {
		panic("about/third_party.json 格式错: " + err.Error()) // 随程序编进去的文件，单元测试保证它能读
	}
	out := all[:0]
	for _, c := range all {
		if c.OS == "" || c.OS == os {
			out = append(out, c)
		}
	}
	return out
}

// New 组出本机“关于”页的内容。version、commit、sourceURL 是构建时用 -ldflags 写进入口程序的（tools/build/stamp.py）。
func New(version, commit, sourceURL, os string) Info {
	return Info{Version: version, Commit: commit, License: License, SourceURL: sourceURL, ThirdParty: ThirdParty(os)}
}
