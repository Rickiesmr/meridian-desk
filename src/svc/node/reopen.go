// 更新装完重新打开主界面（R-028）：安装程序（msiexec /qn）先关掉旧的主界面和后台模式才能换文件
// （安装包里的 CloseApplication，tools/build/package_win.py），换好后启动新的组网服务。新服务发现自己的版本和上次运行时不同，
// 而屏幕前有人，就把主界面拉进控制台会话，用户不用自己再去开（后台模式由 ensureAgent 照常拉）。
//
// 按“版本变了”判断，不按旧服务写的标记：0.1.6 及以前的组网服务没有这段代码，按标记判断的话从它们升上来时不会重开。
// 用户自己双击新安装包升级时这里打开一次、安装向导最后一页「打开软件」又开一次，主界面单实例（src/app/singlewindow.cpp）把第二次并进第一个窗口。
package node

import (
	"os"
	"path/filepath"
	"strings"

	"meridiandesk/svc/config"
)

// lastVersionFile 记上次运行的版本号，在数据目录（ProgramData\meridiandesk，覆盖升级保留）。
const lastVersionFile = "last-version"

// VersionChanged 读数据目录里上次运行的版本号，写成这次的；上次有记录而且和这次不同时返回 true。
// 第一次装（没有记录）返回 false：第一次装由安装向导最后一页打开主界面。
func VersionChanged(dir, version string) bool {
	p := filepath.Join(dir, lastVersionFile)
	b, err := os.ReadFile(p)
	_ = config.WriteFileAtomic(p, []byte(version)) // 写不进去下次再判一次，不影响启动
	return err == nil && strings.TrimSpace(string(b)) != version
}

// reopenMarkFile 是托盘菜单「重启」前主窗口开着时留下的标记（数据目录里），下次启动打开主界面后删掉。
const reopenMarkFile = "reopen-ui"

// WriteReopenMark 留下“重启后打开主界面”的标记。写不进去只是重启后不自动打开，不影响重启。
func WriteReopenMark(dir string) {
	_ = config.WriteFileAtomic(filepath.Join(dir, reopenMarkFile), []byte("1"))
}

// TakeReopenMark 有标记就删掉并返回 true（只打开一次）。
func TakeReopenMark(dir string) bool {
	return os.Remove(filepath.Join(dir, reopenMarkFile)) == nil
}

// restartMarkFile 是「重启」（托盘菜单或远程）前留下的标记，下次启动换掉后台模式后删掉。
const restartMarkFile = "restart-agent"

// WriteRestartMark 留下“重启后换掉后台模式”的标记。
func WriteRestartMark(dir string) {
	_ = config.WriteFileAtomic(filepath.Join(dir, restartMarkFile), []byte("1"))
}

// TakeRestartMark 有标记就删掉并返回 true（只生效一次）。
func TakeRestartMark(dir string) bool {
	return os.Remove(filepath.Join(dir, restartMarkFile)) == nil
}

// reopenAfterUpdate 刚升级过（Options.Updated）或托盘菜单「重启」前主窗口开着（Options.ReopenUI），而且屏幕前有人登录时
// 打开一次主界面（Options.OpenUI）。登录界面上没人时不开：等用户登录后自己打开，不在下次登录时突然弹出来。
func (n *Node) reopenAfterUpdate() {
	if !(n.o.Updated || n.o.ReopenUI) || n.o.OpenUI == nil || !n.guard.Snapshot().ConsoleUser {
		return
	}
	n.o.Log.Info("重新打开主界面", "version", n.o.AppVersion, "updated", n.o.Updated, "restarted", n.o.ReopenUI)
	n.o.OpenUI()
}
