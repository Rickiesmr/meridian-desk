// 本机接口调用方的身份校验（design.md「提示条判定规则」第 2 条、「安全设计」本机通道；单向门 U-4、U-7）。
//
// 提示条回报、允许弹窗的回答、后台模式的订阅只认当前控制台会话里、安装时登记过的主界面程序：快速切换用户后
// 后台会话里的后台模式、别的程序冒充的回报都不算。身份由发布构建的本机通道在建连接时从对端进程取
// （cmd/meridiandesk-svc/localcreds_*.go），放进 gRPC 的 AuthInfo；这里只按它判断。
package node

import (
	"context"

	"google.golang.org/grpc/credentials"
	"google.golang.org/grpc/peer"
)

// LocalCaller 是本机通道对端进程的身份。
type LocalCaller interface {
	credentials.AuthInfo
	// ConsoleAgent：对端是当前控制台会话里、登记过的主界面程序（窗口或后台模式，同一个程序）。
	ConsoleAgent() bool
}

// consoleAgent 判断这次调用是不是来自当前控制台会话里的主界面。
// 有 LocalCreds 却取不到身份的一律不算（宁可让提示条回报失败、连不上，也不放过冒充）；
// 只有验收测试构建（InsecureLocal，本机通道是回环端口，驱动扮演后台模式）不校验。
func (n *Node) consoleAgent(ctx context.Context) bool {
	if n.o.InsecureLocal {
		return true
	}
	p, ok := peer.FromContext(ctx)
	if !ok {
		return false
	}
	c, ok := p.AuthInfo.(LocalCaller)
	return ok && c.ConsoleAgent()
}

// callerInfo 是写日志用的调用方描述（进程、会话、映像路径），身份不合格时帮着看是哪一项对不上。
// 对端身份实现了 fmt.Stringer 就用它，否则只写类型。
func callerInfo(ctx context.Context) string {
	p, ok := peer.FromContext(ctx)
	if !ok || p.AuthInfo == nil {
		return "没有身份"
	}
	if s, ok := p.AuthInfo.(interface{ String() string }); ok {
		return s.String()
	}
	return p.AuthInfo.AuthType()
}
