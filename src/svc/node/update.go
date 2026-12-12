// 自动更新和“关于”（R-014、R-015，K-12；design.md 3e「自动更新」、单向门 U-8）。
// 组网服务启动 1 分钟后查一次、之后每天一次（timing.UpdateCheck*）；查到新版本时后台模式弹一次通知（同一个版本只弹一次，
// 和掉线提醒一样不补发）。设置页打开时自己调 CheckUpdate 显示“可以更新”，点“更新”调 ApplyUpdate。
// 下载、验签、防降级、同句柄校验后安装都在 update 包里；这里只管什么时候查、通知怎么写、谁能装。
package node

import (
	"context"
	"errors"
	"fmt"
	"strings"
	"time"

	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/timing"
	"meridiandesk/svc/update"
)

// checkTimeout 是一次后台检查（取清单和签名，几 KB）最长等多久。
const checkTimeout = 30 * time.Second

// startUpdateChecks 排上第一次后台检查。没有 Updater（开发构建）时什么都不做。
func (n *Node) startUpdateChecks() {
	if n.o.Updater == nil {
		return
	}
	n.o.Clock.At(n.o.Clock.Now().Add(timing.UpdateCheckFirst), n.updateTimer)
}

// updateTimer 查一次、排下一次。假时钟下在应用组网状态时同步调用（clock.Fake.Set），驱动等回执后就能读到通知。
func (n *Node) updateTimer() {
	ctx, cancel := context.WithTimeout(context.Background(), checkTimeout)
	defer cancel()
	_, _ = n.checkUpdate(ctx)
	n.o.Clock.At(n.o.Clock.Now().Add(timing.UpdateCheckEvery), n.updateTimer)
}

// checkUpdate 取清单；有新版本而且这个版本还没通知过，就给后台模式发通知。
func (n *Node) checkUpdate(ctx context.Context) (*update.Manifest, error) {
	m, err := n.o.Updater.Check(ctx)
	if err != nil {
		if !errors.Is(err, update.ErrNoUpdate) && !errors.Is(err, update.ErrDisabled) {
			n.o.Log.Warn("检查更新失败", "err", err)
		}
		return nil, err
	}
	n.mu.Lock()
	if n.updateNotified != m.Version {
		n.updateNotified = m.Version
		n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_Notice{Notice: updateNotice(m)}})
	}
	n.mu.Unlock()
	return m, nil
}

// updateNotice 是“有新版本”通知（原型 nUpdate）。正文先说“新版本”改了什么（发布时写的更新说明；T-R014-1 按“新版本”认这条通知），
// 再说设置都会保留——用户最担心更新后要重新配。
func updateNotice(m *update.Manifest) *ipcpb.Notice {
	const keep = "更新后设置、配对、分享和系统授权都会保留。到本机设置里点「更新」。"
	text := "有新版本。" + keep
	if m.Notes != "" {
		text = "新版本：" + m.Notes + noteSep(m.Notes) + keep
	}
	return &ipcpb.Notice{Kind: "update", Title: fmt.Sprintf("一体远控 %s 可以更新", m.Version), Text: text}
}

// CheckUpdate 给设置页：有没有新版本、版本号、更新说明。没查成时 available 为 false、code 写原因（不报 gRPC 错误）：
// 设置页“关于”里据此写“已是最新”还是为什么没查成，有新版本时顶上多一张卡片。
func (s *ipcServer) CheckUpdate(ctx context.Context, _ *ipcpb.Empty) (*ipcpb.UpdateInfo, error) {
	if s.n.o.Updater == nil {
		return &ipcpb.UpdateInfo{Code: update.ErrDisabled.Error()}, nil
	}
	m, err := s.n.checkUpdate(ctx)
	if errors.Is(err, update.ErrNoUpdate) {
		return &ipcpb.UpdateInfo{}, nil
	}
	if err != nil {
		for _, code := range []error{update.ErrDisabled, update.ErrSignature, update.ErrFetch} {
			if errors.Is(err, code) {
				return &ipcpb.UpdateInfo{Code: code.Error()}, nil
			}
		}
		return &ipcpb.UpdateInfo{Code: update.ErrFetch.Error()}, nil
	}
	return &ipcpb.UpdateInfo{Available: true, Version: m.Version, Notes: m.Notes}, nil
}

// ApplyUpdate 下载、校验并安装新版本。危险操作：只接受控制台会话里的主界面（单向门 U-7）。
// 成功时安装程序已经启动；Win 上它随后会停掉并替换本服务，主界面看到连接断开、重连上新版本。
// 危险操作：只接受控制台会话的主界面，本机被控期间回 IN_SESSION（单向门 U-7，node/share.go danger）。
func (s *ipcServer) ApplyUpdate(ctx context.Context, _ *ipcpb.Empty) (*ipcpb.Result, error) {
	n := s.n
	if code := n.danger(ctx); code != "" {
		return &ipcpb.Result{Code: code}, nil
	}
	if n.o.Updater == nil {
		return &ipcpb.Result{Code: update.ErrDisabled.Error()}, nil
	}
	err := n.o.Updater.Apply(ctx)
	if err == nil {
		n.o.Log.Info("已启动安装程序", "from", n.o.Updater.Current())
		return &ipcpb.Result{}, nil
	}
	n.o.Log.Warn("更新失败", "err", err)
	for _, code := range []error{update.ErrDisabled, update.ErrSignature, update.ErrDowngrade, update.ErrHash, update.ErrFetch} {
		if errors.Is(err, code) {
			return &ipcpb.Result{Code: code.Error()}, nil
		}
	}
	return &ipcpb.Result{Code: "INTERNAL"}, nil
}

// GetAbout 给“关于”：构建时写进来的版本号、提交哈希，加许可证、源码地址、第三方组件（about 包）。
func (s *ipcServer) GetAbout(context.Context, *ipcpb.Empty) (*ipcpb.About, error) {
	a := s.n.o.About
	out := &ipcpb.About{Version: a.Version, Commit: a.Commit, License: a.License, SourceUrl: a.SourceURL}
	for _, c := range a.ThirdParty {
		out.ThirdParty = append(out.ThirdParty, &ipcpb.Component{Name: c.Name, License: c.License, Version: c.Version})
	}
	return out, nil
}

// noteSep 是更新说明和后面那句之间的分隔：中文说明以全角句号、叹号、问号收尾时直接接（中文句子之间不空格），否则空一格。
// 主界面的更新卡片同一规则（UpdateCard.qml）。
func noteSep(notes string) string {
	for _, end := range []string{"。", "！", "？"} {
		if strings.HasSuffix(notes, end) {
			return ""
		}
	}
	return " "
}
