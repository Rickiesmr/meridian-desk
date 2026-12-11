// 控制端串流工具条上的“文件传输”面板背后的东西（R-035）：放进来的文件（拖进来、Ctrl+V 粘贴资源管理器里复制的）
// 只记路径，清单经 ipc.OfferFiles 整份同步给被控端；被控端的人点了下载，Connect 流来 file_wanted，这里读那个文件
// 按 1 MB 一块调 ipc.SendFileChunk，上一块回成功才发下一块（被控端组网服务交进下载流才回）。
// 文件不复制、不上传，会话结束时清单清空（被控端同时清空），文件还在原处。
// 文件夹不放：和发送浮窗一样要用户先压缩（filesender.h）。
// 每个文件的“等对方下载 / 对方正在下载 / 对方已下载”由这里按发块的情况算，不另要被控端回报；
// 这次会话被控端拖到发送浮窗、存进本机「下载」的文件（R-031）也记在这里，面板“从对方拿文件”一节列出
// （用户 2026-12-11 问“被控端要拉文件到控制端电脑，又要怎么拉”：两个方向都放在一个面板里看得到）。
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <memory>

#include "../ipc/ipcclient.h"

class QFile;

namespace onedesk::app {

  /// 一次会话里放上去的文件；给 QML 面板用（SessionModel.shelf）。
  class FileShelf: public QObject {
    Q_OBJECT
    /// 放上去的文件，按放的先后：[{ id, name, sizeText, state, progress }]；
    /// state 是 waiting（等对方下载）、downloading（progress 0～1）、done（对方下载完过一次）
    Q_PROPERTY(QVariantList files READ files NOTIFY changed)
    /// 这次会话从对方收到的文件，新的在前：[{ name, sizeText, folderUrl }]
    Q_PROPERTY(QVariantList received READ received NOTIFY changed)
    /// 出错、放了文件夹、对方版本太旧时的说明；没事时为空
    Q_PROPERTY(QString message READ message NOTIFY changed)

  public:
    /// 建好时是空的，等 setRequestId
    explicit FileShelf(QObject *parent = nullptr);
    ~FileShelf() override;

    /// 拖进来的东西（DropArea 的 drop.urls）：文件放上去，文件夹、超过 2 GB 的说明原因
    Q_INVOKABLE void add(const QVariantList &urls);
    /// Ctrl+V：剪贴板里是资源管理器复制的文件就放上去；没有文件时返回 false（面板据此提示）
    Q_INVOKABLE bool paste();
    /// 移除一个（id 是 files 里的 id）
    Q_INVOKABLE void remove(const QString &id);

    /// 会话开始时给编号；变成空时清空清单、停掉正在发的（会话结束，被控端那边由组网服务清空）
    void setRequestId(const QString &id);
    /// 被控端点了下载：把那个文件按块发过去
    void serve(const pb::FileRequest &w);
    /// 从对方收到一个文件、已存好（path 是存下的完整路径）
    void noteReceived(const QString &name, const QString &path);

    /// 见 files 属性
    QVariantList files() const;
    /// 见 received 属性
    QVariantList received() const;
    QString message() const { return m_message; }

  signals:
    /// 任一属性变了
    void changed();

  private:
    /// 放上去的一个文件
    struct Offer {
      QString id;
      QString path;
      QString name;
      qint64 size;
      bool done = false;  // 对方下载完过一次
    };
    /// 一次正在发的下载
    struct Job {
      std::unique_ptr<QFile> file;
      QString offerId;
      QString name;
      qint64 size = 0;
      qint64 offset = 0;
    };
    /// 把清单整份交给组网服务
    void sync();
    /// 读一块发出去，回成功了接着发
    void sendChunk(const QString &transferId);
    /// 一次下载结束（发完或失败）
    void finish(const QString &transferId);

    QString m_requestId;
    QList<Offer> m_offers;
    QHash<QString, Job *> m_jobs;  // 传输编号 → 正在发的
    QStringList m_received;  // 收到的文件存下的路径，新的在前
    QString m_message;
  };

}  // namespace onedesk::app
