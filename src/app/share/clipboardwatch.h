// 给 QML 读写剪贴板文字（R-029：复制到 Tailscale 分享邀请链接时主界面提示一键接受；R-030：设备页「复制绕开设置」）。
// QML 本身碰不到剪贴板。认不认邀请链接的规则在 src/ui/share/invite.js（纯函数，验收测试直接跑它）。
// 串流时剪贴板同步（session/ClipboardSync）写进来的文字也会触发：那是对方复制的，同样可能是发给你的邀请，照常提示。
#pragma once

#include <QObject>
#include <QString>

namespace meridiandesk::app {

  /// 剪贴板当前的文字，变了就通知。
  class ClipboardWatch: public QObject {
    Q_OBJECT
    /// 剪贴板里现在的文字（没有文字时为空）
    Q_PROPERTY(QString text READ text NOTIFY textChanged)

  public:
    /// 建好就开始听系统剪贴板的变化
    explicit ClipboardWatch(QObject *parent = nullptr);

    /// 剪贴板里现在的文字
    QString text() const;

    /// 把 text 放进剪贴板（用户点了复制按钮才调）
    Q_INVOKABLE void copy(const QString &text);

  signals:
    /// 剪贴板换了内容（Windows、macOS 上程序在后台时也会来）
    void textChanged();
  };

}  // namespace meridiandesk::app
