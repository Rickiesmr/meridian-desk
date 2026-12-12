// 被控端发送浮窗背后的发送（R-031）：电脑前的人把文件拖进浮窗，这里逐个读文件、按 1 MB 一块调 ipc.SendFileChunk，
// 上一块回成功再发下一块（组网服务等控制端主界面收下才回，所以这里不用另管快慢）。会话结束（requestId 变空）就停，
// 排着的也不发了。文件夹不发：要用户先压缩（一个文件夹里有多少东西、要不要保留结构都说不清）。
#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <memory>

class QFile;

namespace meridiandesk::app {

  /// 给 QML 发送浮窗用：发哪次会话、现在发到哪。
  class FileSender: public QObject {
    Q_OBJECT
    /// 发给哪次会话（AgentModel.requestId）；变成空时停下
    Q_PROPERTY(QString requestId READ requestId WRITE setRequestId NOTIFY changed)
    /// idle（平时）、sending（正在发）、sent（刚发完一个）、error（出错，看 message）
    Q_PROPERTY(QString state READ state NOTIFY changed)
    /// 正在发或刚发完的文件名
    Q_PROPERTY(QString name READ name NOTIFY changed)
    /// 当前文件发了多少（0～1）
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    /// 出错、拖了文件夹时的说明
    Q_PROPERTY(QString message READ message NOTIFY changed)
    /// 后面还排着几个文件
    Q_PROPERTY(int queued READ queued NOTIFY changed)

  public:
    /// 建好时什么都不发，等 send
    explicit FileSender(QObject *parent = nullptr);
    ~FileSender() override;

    /// 拖进来的东西（DropArea 的 drop.urls）：文件排队发，文件夹提示先压缩
    Q_INVOKABLE void send(const QVariantList &urls);

    QString requestId() const { return m_requestId; }
    /// 换会话；变成空时扔掉没发完的和排着的
    void setRequestId(const QString &id);
    QString state() const { return m_state; }
    QString name() const { return m_name; }
    double progress() const { return m_size > 0 ? double(m_offset) / double(m_size) : (m_state == "sent" ? 1.0 : 0.0); }
    QString message() const { return m_message; }
    int queued() const { return int(m_queue.size()); }

  signals:
    /// 任一属性变了
    void changed();

  private:
    /// 没在发时开始发队首的文件
    void next();
    /// 读一块发出去，回成功了接着发
    void sendChunk();
    /// 这个文件发不下去：停下它，说明原因，接着发排着的（会话没了就不接着发）
    void fail(const QString &code);

    QString m_requestId;
    QString m_state = QStringLiteral("idle");
    QString m_name;
    QString m_message;
    QStringList m_queue;  // 排着的文件路径
    std::unique_ptr<QFile> m_file;  // 正在发的文件
    QString m_transferId;  // 正在发的传输编号；回调按它认出是不是已经作废的那次
    qint64 m_size = 0;
    qint64 m_offset = 0;
  };

}  // namespace meridiandesk::app
