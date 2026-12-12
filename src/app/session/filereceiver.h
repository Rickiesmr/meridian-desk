// 控制端收下被控端拖来的文件（R-031）：组网服务经 Connect 流一块一块交来（已核对会话、大小、顺序，名字只留文件名），
// 这里写进本机「下载」。先写“名字.part”，最后一块到了才改成正式名字；会话结束时没收完的删掉，不留半截文件。
// 重名不覆盖，改成“名字 (1).扩展名”。Windows 上给收下的文件加“来自网络”标记（Zone.Identifier，ZoneId=3），
// 打开可执行文件时系统照常提示：文件来自另一台电脑，控制端的人不一定知道里面是什么。
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <memory>

#include "../ipc/ipcclient.h"

class QFile;

namespace meridiandesk::app {

  /// 一次会话里收文件；写失败只扔掉那个文件，不影响会话。
  class FileReceiver: public QObject {
    Q_OBJECT

  public:
    /// 建好时什么都没开
    explicit FileReceiver(QObject *parent = nullptr);
    ~FileReceiver() override;

    /// 收一块；第一块时在「下载」里定名字、开 .part 文件
    void accept(const pb::FileChunk &c);
    /// 会话结束：删掉没收完的
    void abortAll();
    /// 一个文件的传输断了：删掉它没收完的部分（R-035 下载失败时用）
    void abort(const QString &transferId) { drop(transferId); }

  signals:
    /// 一个文件收完了：显示名、存在哪（完整路径）、传输编号（文件传输面板据此认出是不是自己点了下载的，R-035）
    void received(const QString &name, const QString &path, const QString &transferId);
    /// 一个文件没能存下（磁盘满、没权限）：文件名、传输编号
    void failed(const QString &name, const QString &transferId);

  private:
    /// 一个正在收的文件
    struct Incoming {
      std::unique_ptr<QFile> file;
      QString finalPath;
      QString name;
    };
    /// 扔掉一个正在收的文件（关掉、删掉 .part）
    void drop(const QString &transferId);

    QHash<QString, Incoming *> m_open;  // 传输编号 → 正在收的文件
  };

}  // namespace meridiandesk::app
