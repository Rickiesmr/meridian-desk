// 会话中的剪贴板文本同步（R-007、D-13，单向门 U-9；K-04）。
// 控制端的 SessionModel、被控端的后台模式 AgentModel 各用一个：会话中监听本机剪贴板的文本变化，经本机组网服务
// （ipc.PushClipboard）推给会话的另一端；对方推来的由 write() 写进本机剪贴板。只文本、≤ 1 MB 由组网服务截断；
// 内容不进日志（tools/check/log_secrets.py）。
#pragma once

#include <QObject>
#include <QString>

namespace meridiandesk::app {

  /// 一端的剪贴板同步。没有会话（requestId 为空）时什么都不做。
  class ClipboardSync: public QObject {
    Q_OBJECT

  public:
    /// 建好就监听本机剪贴板（要有 QGuiApplication）
    explicit ClipboardSync(QObject *parent = nullptr);

    /// 会话开始时设成会话的请求编号，结束时设空：之后复制的文字不再推
    void setRequestId(const QString &requestId);

    /// 控制端开始串流时调：把本机剪贴板里现有的文字推一次。只在变化时推的话，连接前复制的内容永远过不去
    /// （2026-12-11 用户报“控制端复制的东西在被控端粘贴不了”，常见用法就是先复制、再连上去粘贴）。被控端不调，
    /// 不然一开始两边互相覆盖
    void pushCurrent();

    /// 对方推来的文字：写进本机剪贴板。写入引起的剪贴板变化不再推回去，免得两边来回回声
    void write(const QString &text);
    /// 对方推来的图片（PNG / JPEG）：写进本机剪贴板（2026-12-11 起截图也同步，U-9 放宽）
    void writeImage(const QByteArray &data);

  signals:
    /// 推出去的文字超过 1 MB，对方只收到了前 1 MB（errors.md TOO_LARGE 的文字由界面显示）
    void truncated();

  private:
    /// 本机剪贴板变了：是用户复制的文字就推给对方
    void onChanged();
    /// 把 m_pending 写进剪贴板并读回核对，没写进去（被别的程序占着）就稍后再试
    void tryWrite();

    QString m_requestId;
    // 两边最近一次对上的文字（推出去的或替对方写进来的）。和它一样就不推：替对方写入会触发本机的“剪贴板变了”，
    // 不挡会推回去；只记“写入的”不够，推完清掉的话两端在同一台电脑上（开发时）会互相推个不停（K-04 实测）。
    // 代价：对方复制了图片（不同步）后，这边再复制同一段文字不会推，对方要等下一段不同的文字
    QString m_last;
    QString m_pending;  // 对方推来、还没写进本机剪贴板的文字
    int m_tries = 0;    // m_pending 已经写了几次
    quint64 m_seq = 0;  // 本端推出的序号，对方据此丢掉乱序到达的旧内容
    QByteArray m_lastImage;  // 最近一次对上的图片的摘要（按像素算，不按编码后的字节：写进去再读出来编码会变）
  };

}  // namespace meridiandesk::app
