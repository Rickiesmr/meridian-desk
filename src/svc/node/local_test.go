// 本机接口调用方校验的单元测试（node/local.go，design.md「提示条判定规则」第 2 条）。
package node

import (
	"context"
	"testing"

	"google.golang.org/grpc/credentials/insecure"
	"google.golang.org/grpc/peer"
)

type fakeCaller struct{ agent bool }

func (fakeCaller) AuthType() string     { return "fake" }
func (c fakeCaller) ConsoleAgent() bool { return c.agent }

func TestConsoleAgentCheck(t *testing.T) {
	withInfo := func(info any) context.Context {
		p := &peer.Peer{}
		if c, ok := info.(fakeCaller); ok {
			p.AuthInfo = c
		}
		return peer.NewContext(context.Background(), p)
	}
	strict := &Node{o: Options{LocalCreds: insecure.NewCredentials()}}
	cases := []struct {
		name string
		n    *Node
		ctx  context.Context
		want bool
	}{
		{"当前控制台会话里的主界面", strict, withInfo(fakeCaller{agent: true}), true},
		{"别的会话或别的程序", strict, withInfo(fakeCaller{agent: false}), false},
		{"取不到身份：宁可拒绝", strict, withInfo(nil), false},
		{"连接上没有对端信息", strict, context.Background(), false},
		{"没设凭据也没声明测试构建：宁可拒绝", &Node{}, withInfo(nil), false},
		{"验收测试构建不校验", &Node{o: Options{InsecureLocal: true}}, context.Background(), true},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			if got := c.n.consoleAgent(c.ctx); got != c.want {
				t.Fatalf("consoleAgent = %v，想要 %v", got, c.want)
			}
		})
	}
}
