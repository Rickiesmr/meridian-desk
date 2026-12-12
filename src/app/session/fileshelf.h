// 控制端串流工具条上的“文件传输”面板背后的东西（R-035）：放进来的文件（拖进来、Ctrl+V 粘贴资源管理器里复制的）
// 只记路径，清单经 ipc.OfferFiles 整份同步给被控端；被控端的人点了下载，Connect 流来 file_wanted，这里读那个文件
// 按 1 MB 一块调 ipc.SendFileChunk，上一块回成功才发下一块（被控端组网服务交进下载流才回）。
// 文件不复制、不上传，会话结束时清单清空（被控端同时清空），文件还在原处。
// 文件夹不放：和发送浮窗一样要用户先压缩（filesender.h）。
// 每个文件的“等对方下载 / 对方正在下载 / 对方已下载”由这里按发块的情况算，不另要被控端回报；
// 这次会话被控端拖到发送浮窗、存进本机「下载」的文件（R-031）也记在这里，面板“从对方拿文件”一节列出
// （用户 2026-12-11 问“被控端要拉文件到控制端电脑，又要怎么拉”：两个方向都放在一个面板里看得到）。
// 反方向（R-035 补充，用户 2026-12-11：“被控制端无法将资料放到文件传输上面”）：在被控端上复制的文件由被控端后台模式
// 放上（后台模式也用一个 FileShelf，见 agentmodel.h），清单经 Connect 流的 peer_offers 来，列在 peerFiles，
// 点了下载（fetch）走 ipc.FetchFile，块照 R-031 经 FileReceiver 存进「下载」，进度和结果按传输编号认回来。
// 对方复制的文件先不列出来（用户 2026-12-11：“不要点击 ctrl+c 就会出现在从对方拿文件，而是鼠标移到文件传输窗口按 ctrl+v 后”）：
// 在面板里按 Ctrl+V（或点「粘贴」）时，比本机最近一次复制文件和对方最近一次复制文件哪个晚——对方的晚就把它们列出来，
// 本机的晚就照旧放上本机的。组网服务那边清单照常同步（T-R035-4 验的是那一层），只是这里先藏着。
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <memory>

#include "../ipc/ipcclient.h"

class QFile;

namespace meridiandesk::app {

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
    /// 对方（被控端）上复制、可以下载的文件，按复制的先后：[{ id, name, sizeText, state, progress }]；
    /// state 是 ready（可以下载）、downloading（progress 0～1）、saved（已存进「下载」，folderUrl 是所在文件夹）
    Q_PROPERTY(QVariantList peerFiles READ peerFiles NOTIFY changed)

  public:
    /// 建好时是空的，等 setRequestId
    explicit FileShelf(QObject *parent = nullptr);
    ~FileShelf() override;

    /// 拖进来的东西（DropArea 的 drop.urls）：文件放上去，文件夹、超过 2 GB 的说明原因
    Q_INVOKABLE void add(const QVariantList &urls);
    /// Ctrl+V：对方刚复制过文件（比本机最近一次复制文件晚）就把它们列进 peerFiles；否则本机剪贴板里是资源管理器复制的文件
    /// 就放上去发给对方。两样都没有时返回 false（面板据此提示）
    Q_INVOKABLE bool paste();
    /// 移除一个（id 是 files 里的 id）
    Q_INVOKABLE void remove(const QString &id);
    /// 下载对方复制的一个文件（id 是 peerFiles 里的 id），存进「下载」
    Q_INVOKABLE void fetch(const QString &id);

    /// 会话开始时给编号；变成空时清空清单、停掉正在发的（会话结束，被控端那边由组网服务清空）
    void setRequestId(const QString &id);
    /// 被控端点了下载：把那个文件按块发过去
    void serve(const pb::FileRequest &w);
    /// 从对方收到一个文件、已存好（path 是存下的完整路径，transferId 是那次传输）
    void noteReceived(const QString &path, const QString &transferId);
    /// 从对方收到一块：是自己点了下载的那次就更新进度
    void noteChunk(const pb::FileChunk &c);
    /// 一次接收没能存下：是自己点了下载的那次就退回“可以下载”
    void noteFailed(const QString &transferId);
    /// 对方复制的文件清单（整份替换，Connect 流的 peer_offers）
    void setPeerOffers(const pb::FileOffers &list);

    /// 见 files 属性
    QVariantList files() const;
    /// 见 received 属性
    QVariantList received() const;
    /// 见 peerFiles 属性
    QVariantList peerFiles() const;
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
    /// 对方复制的一个文件
    struct PeerFile {
      QString id;
      QString name;
      qint64 size;
      QString transferId;  // 正在下载的那次；空是没在下
      qint64 got = 0;
      QString path;  // 下完存下的完整路径；空是还没下完过
      bool shown = false;  // 已经在面板里按过 Ctrl+V 列出来了
    };
    /// 本机剪贴板变了：是本机复制的文件就记下时间，Ctrl+V 时和对方复制的比先后
    void onClipboard();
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
    QList<PeerFile> m_peer;  // 对方复制的文件
    qint64 m_localCopyAt = 0;  // 本机最近一次复制文件的时间（毫秒）
    qint64 m_peerCopyAt = 0;   // 对方清单最近一次多出文件的时间（毫秒）
    QString m_message;
  };

}  // namespace meridiandesk::app
