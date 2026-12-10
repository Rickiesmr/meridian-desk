// about 的单元测试：两个平台的第三方组件清单、许可证原文位置（R-015）。
package about

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func names(cs []Component) string {
	var out []string
	for _, c := range cs {
		out = append(out, c.Name)
	}
	return strings.Join(out, ",")
}

// 两个平台都列出 T-R015-1 要的四个上游组件；只有 Win 版用的 libvncclient、wintun 不出现在 Mac 的“关于”里。
func TestThirdPartyPerOS(t *testing.T) {
	win, mac := names(ThirdParty("win")), names(ThirdParty("mac"))
	for _, want := range []string{"Tailscale", "Sunshine", "Moonlight", "FFmpeg", "Qt"} {
		if !strings.Contains(win, want) || !strings.Contains(mac, want) {
			t.Errorf("缺 %s：win=%s mac=%s", want, win, mac)
		}
	}
	if !strings.Contains(win, "wintun") || !strings.Contains(win, "libvncclient") {
		t.Errorf("Win 版应带 wintun、libvncclient：%s", win)
	}
	if strings.Contains(mac, "wintun") || strings.Contains(mac, "libvncclient") {
		t.Errorf("Mac 版不该列 wintun、libvncclient：%s", mac)
	}
}

// 打包脚本按 license_file 拷许可证原文；仓库里的那些路径必须真有（build/ 下的是构建时才下载的预编译组件，不查）。
func TestLicenseFilesExist(t *testing.T) {
	root := filepath.Join("..", "..", "..")
	for _, c := range ThirdParty("win") {
		if c.LicenseFile == "" {
			t.Errorf("%s 没写许可证原文的位置", c.Name)
			continue
		}
		if strings.HasPrefix(c.LicenseFile, "build/") {
			continue
		}
		if _, err := os.Stat(filepath.Join(root, filepath.FromSlash(c.LicenseFile))); err != nil {
			t.Errorf("%s 的许可证原文不在：%v", c.Name, err)
		}
	}
}

func TestNewFillsLicense(t *testing.T) {
	i := New("0.1.0", "abcdef123456", "https://example.com/src", "win")
	if i.License != "GPL-3.0-only" || i.Version != "0.1.0" || i.Commit != "abcdef123456" || len(i.ThirdParty) == 0 {
		t.Fatalf("%+v", i)
	}
}
