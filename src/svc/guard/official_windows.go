// 本机是否开着 Tailscale 官方客户端（D-11：首次向导第 1 步提示先退出官方客户端，退出后自动继续）。
// 2026-12-11 补：ipc.proto 早有 official_client_running，但发布构建一直没填，向导从不提示；
// 同一天修好组网网卡编号后，我们的服务能和官方客户端同时跑起来，两边抢 100.x 路由，所以这个检测必须真的生效。
package guard

import "golang.org/x/sys/windows"

// officialService 是官方客户端的后台服务名（它持有官方网卡和路由；托盘程序 tailscale-ipn 只是界面，关掉它网络还在）。
const officialService = "Tailscale"

// OfficialClientRunning 看官方客户端的后台服务是不是在跑（启动中、运行中、暂停都算）。只要连接、查状态两种最小权限
// （mgr.Connect 要的是全部权限，普通用户拿不到）。查不到服务或没权限都当作没有：宁可漏提示，也不能因为查询失败把向导卡在第 1 步。
func OfficialClientRunning() bool {
	scm, err := windows.OpenSCManager(nil, nil, windows.SC_MANAGER_CONNECT)
	if err != nil {
		return false
	}
	defer windows.CloseServiceHandle(scm)
	h, err := windows.OpenService(scm, windows.StringToUTF16Ptr(officialService), windows.SERVICE_QUERY_STATUS)
	if err != nil {
		return false
	}
	defer windows.CloseServiceHandle(h)
	var st windows.SERVICE_STATUS
	if err := windows.QueryServiceStatus(h, &st); err != nil {
		return false
	}
	return st.CurrentState != windows.SERVICE_STOPPED && st.CurrentState != windows.SERVICE_STOP_PENDING
}
