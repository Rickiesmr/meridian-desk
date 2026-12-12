// 被控端下载控制端放上来的文件（R-035）：发送浮窗里“对方放上来的文件”每个有「下载」，点了开 ipc.DownloadFile 流，
// 组网服务向控制端要、按块交来，这里交给 FileReceiver 写进本机「下载」（先写 .part、收完改名、重名加“ (1)”、
// Windows 上标“来自网络”，和 R-031 控制端收文件同一套）。会话结束（requestId 变空）就停，没下完的删掉。
// 后台模式以电脑前那个用户的身份运行，「下载」就是他的；组网服务以系统身份运行，不替用户写文件（node/sendfile.go 开头）。
#pragma once

#include <QHash>
#include <QObject>
#include <QVariantMap>

#include "../ipc/ipcclient.h"
#include "../session/filereceiver.h"

class QGrpcServerStream;

namespace meridiandesk::app {

  /// 给 QML 发送浮窗用：点了哪个下载、下到哪。
  class FileFetcher: public QObject {
    Q_OBJECT
    /// 哪次会话（AgentModel.requestId）；变成空时停下
    Q_PROPERTY(QString requestId READ requestId WRITE setRequestId NOTIFY changed)
    /// 每个点过下载的文件现在怎样：编号 → { state: downloading / saved / error, progress（0～1）, message, folderUrl }
    Q_PROPERTY(QVariantMap states READ states NOTIFY changed)

  public:
    /// 建好时什么都不下，等 download
    explicit FileFetcher(QObject *parent = nullptr);
    ~FileFetcher() override;

    /// 下载清单里的一个（id 是 AgentModel.offers 里的 id）；正在下的不重复开
    Q_INVOKABLE void download(const QString &id);

    QString requestId() const { return m_requestId; }
    /// 换会话；变成空时停掉在下的、删掉没下完的
    void setRequestId(const QString &id);
    QVariantMap states() const { return m_states; }

  signals:
    /// 任一属性变了
    void changed();

  private:
    /// 一次正在下的
    struct Fetch {
      QString offerId;
      QGrpcServerStream *stream = nullptr;  // 流结束后 deleteLater：不能在它自己的 finished 回调里删
      bool ended = false;  // 收到了 ended（成功或带错误码）
      QString savedPath;  // 最后一块写完、改成正式名字后的完整路径；空 = 没存下来
    };
    /// 处理下载流里的一条
    void onEvent(const QString &transferId, const pb::DownloadEvent &e);
    /// 记下一个文件的状态
    void setState(const QString &offerId, const QVariantMap &state);

    QString m_requestId;
    QVariantMap m_states;
    QHash<QString, Fetch> m_fetches;  // 传输编号 → 正在下的
    FileReceiver m_receiver;
    QString m_savedPath;  // FileReceiver::received 带出来的路径：accept 最后一块时同步发，紧接着记进那次下载
  };

}  // namespace meridiandesk::app
