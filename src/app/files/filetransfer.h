// 文件传输窗口背后的东西（R-047，SessionModel.transfer）：左边本机、右边远端两个面板和传输列表，一次会话一份。
// 用户 2026-12-26：“发送文件不要了，换成 uu 远程这样，专门做一个文件传输窗口”。取代了串流工具条上的面板（R-035）和
// 被控端的发送浮窗（R-031）：两个方向都在控制端这一个窗口里做，被控电脑前不用有人。
#pragma once

#include <QObject>
#include <QUrl>

#include "filebackend.h"
#include "filepane.h"
#include "transferqueue.h"

namespace meridiandesk::app {

  /// 给 QML 的 FileTransferWindow 用。
  class FileTransfer: public QObject {
    Q_OBJECT
    Q_PROPERTY(FilePane *local READ local CONSTANT)
    Q_PROPERTY(FilePane *remote READ remote CONSTANT)
    Q_PROPERTY(TransferQueue *queue READ queue CONSTANT)

  public:
    /// 本机一侧马上能用，远端要等 setRequestId
    explicit FileTransfer(QObject *parent = nullptr);

    /// 会话开始时给编号；变成空时全部停掉、清空（对方的半截由对方删）
    void setRequestId(const QString &id);

    /// 窗口打开了：第一次才去读两边，之后接着上次看的地方
    Q_INVOKABLE void opened();
    /// 「发送」：本机选中的发到远端正看着的文件夹；远端停在“此电脑”时存进它的「下载」
    Q_INVOKABLE void send();
    /// 「接收」：反过来
    Q_INVOKABLE void fetch();
    /// 把文件拖到远端那一半
    Q_INVOKABLE void sendUrls(const QList<QUrl> &urls);
    /// 在窗口里按 Ctrl+V：资源管理器、访达里复制的文件发过去；剪贴板里没有文件时返回 false
    Q_INVOKABLE bool paste();

    FilePane *local() { return &m_localPane; }
    FilePane *remote() { return &m_remotePane; }
    TransferQueue *queue() { return &m_queue; }

  private:
    /// 把一边选中的传到另一边正看着的文件夹
    void move(bool toRemote);

    LocalFiles m_local;
    RemoteFiles m_remote;
    FilePane m_localPane {&m_local};
    FilePane m_remotePane {&m_remote};
    TransferQueue m_queue {&m_local, &m_remote};
    bool m_opened = false;
  };

}  // namespace meridiandesk::app
