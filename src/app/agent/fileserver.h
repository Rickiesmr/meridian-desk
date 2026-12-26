// 被控端替控制端的文件传输窗口动文件（R-047）：后台模式从 ipc.ServeFileCalls 领操作，用 FileStore 做，AnswerFileCall 回。
// 在后台模式里做而不在组网服务里做：后台模式是电脑前这个用户的身份，控制端碰得到的文件和用鼠标在桌面上能打开的一样多。
// 整个在自己的线程里，用自己的本机连接：磁盘卡住时提示条、允许弹窗照常动。
#pragma once

#include <QObject>
#include <QThread>

#include "../ipc/ipcclient.h"
#include "../files/filestore.h"

class QGrpcServerStream;

namespace meridiandesk::app {

  /// 建好就开始领活，析构时停下并删掉没写完的半截文件。
  class FileServer: public QObject {
    Q_OBJECT

  public:
    /// 建好就开线程、订阅；parent 只管释放
    explicit FileServer(QObject *parent = nullptr);
    ~FileServer() override;

  signals:
    /// 这次会话里控制端第一次动文件：弹通知让电脑前的人知道
    void used(const QString &requestId);

  private:
    class Worker;
    QThread m_thread;
  };

}  // namespace meridiandesk::app
