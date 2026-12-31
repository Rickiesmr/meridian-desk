// 会话中的剪贴板同步：文字和图片，两个方向（R-007、D-13，单向门 U-9）。
// 控制端的 SessionModel、被控端的后台模式 AgentModel 各用一个：会话中看着本机剪贴板，变了就经本机组网服务
// （ipc.PushClipboard）推给会话的另一端；对方推来的写进本机剪贴板。文字 ≤ 1 MB 由组网服务截断，图片在这里压到 1.5 MB 以内。
// 内容不进日志（tools/check/log_secrets.py）。
#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

class QMimeData;

namespace meridiandesk::app {

#ifdef Q_OS_MACOS
  /// 系统剪贴板换过几次内容（pasteboard_mac.mm）
  int pasteboardChangeCount();
#endif

  /// 一端的剪贴板同步。没有会话（requestId 为空）时什么都不做。
  class ClipboardSync: public QObject {
    Q_OBJECT

  public:
    /// 建好就监听本机剪贴板（要有 QGuiApplication）
    explicit ClipboardSync(QObject *parent = nullptr);

    /// 会话开始时设成会话的请求编号，结束时设空：之后复制的内容不再推
    void setRequestId(const QString &requestId);

    /// 控制端开始串流时调：把本机剪贴板里现有的内容推一次。只在变化时推的话，连接前复制的内容永远过不去
    /// （2026-12-11 用户报“控制端复制的东西在被控端粘贴不了”，常见用法就是先复制、再连上去粘贴）。被控端不调，
    /// 不然一开始两边互相覆盖
    void pushCurrent();

    /// 这台没在看（specs/006 R-605）：本机复制的不推给它，它推来的不写进本机。放开时，暂停期间本机剪贴板变过才补推一次。
    /// 刚暂停的 2 秒里推来的照收：在这台上按完复制马上切走，内容正在路上
    void setPaused(bool paused);

    /// 对方推来的文字：写进本机剪贴板。写入引起的剪贴板变化不再推回去，免得两边来回回声
    void write(const QString &text);
    /// 对方推来的图片（PNG / JPEG）：写进本机剪贴板（2026-12-11 起截图也同步，U-9 放宽）
    void writeImage(const QByteArray &data);

    /// 每半秒问一次“换过几次内容”，数字变了就当剪贴板变了；空的表示系统会主动通知，不用问。Mac 上默认用
    /// pasteboardChangeCount：Qt 在 Mac 上只在程序切到前台时才报剪贴板变化，被控端的后台模式永远不在前台、
    /// 控制端在别的程序里复制也不算，内容就推不出去（2026-12-29）。测试换成自己的计数
    void setChangeCounter(std::function<int()> counter);

  signals:
    /// 推出去的内容太大，对方只收到了前 1 MB 文字、或没收到图片（errors.md TOO_LARGE 的文字由界面显示）
    void truncated();

  private:
    /// 本机剪贴板变了：是用户复制的文字或图片就推给对方
    void onChanged();
    /// 剪贴板被别的程序占着、读出来是空的：过一会儿再读
    void readLater();
    /// 在后台线程算摘要、压缩后推图片；file 不为空时先从这个图片文件读
    void pushImage(const QImage &image, const QString &file);
    /// 把 m_pendingText 或 m_pendingImage 写进剪贴板并读回核对，没写进去（被别的程序占着）就稍后再试
    void tryWrite();
    /// 本机剪贴板里现在就是这份内容（文字，或图片摘要）：对方又推来同样的，不用再写。两台电脑之间还开着别的
    /// 会同步剪贴板的软件（UU 远程）时，再写一次会被它当成新复制的传回对方，对方又推过来，一圈几秒、转个不停
    /// （2026-12-30）。防回声的 2 秒挡不住这一圈；加长也不行，用户隔一会儿再复制同样的内容要照推
    bool holds(const QString &text, const QByteArray &image) const;
    /// 记下两边刚对上的内容：文字和图片只有一样有值
    void synced(const QString &text, const QByteArray &image);
    /// 刚对上的就是它（文字，或图片摘要）：是写入引起的变化或对方的回声，不推
    bool echo(const QString &text, const QByteArray &image) const;

    QString m_requestId;
    bool m_paused = false;
    bool m_changedWhilePaused = false;
    QElapsedTimer m_pausedAt;
    /// 暂停着，也过了刚暂停的那一小会儿
    bool ignoring() const;
    // 两边最近一次对上的内容（推出去的或替对方写进来的）和时间。替对方写入会触发本机的“剪贴板变了”，不挡会推回去；
    // 只记“写入的”不够，两端在同一台电脑上（开发时）会互相推个不停（K-04 实测）。只挡 2 秒：过后再复制同样的内容
    // 是用户又复制了一次（对方的剪贴板中间可能换过没同步的东西，比如文件），要照推
    QString m_lastText;
    QByteArray m_lastImage;  // 图片的摘要（按像素算，不按编码后的字节：写进去再读出来编码会变）
    QElapsedTimer m_syncedAt;
    QString m_pendingText;  // 对方推来、还没写进本机剪贴板的
    QImage m_pendingImage;
    int m_writes = 0;  // 上面那份已经写了几次
    int m_reads = 0;  // 读出来是空的，已经重读了几次
    // 后台线程做完、定时重试到点时编号对不上的就是过时的，丢掉。写和推分开编：替对方写入也会引起“剪贴板变了”，
    // 共用一个的话会把对方紧接着推来、还在解码的下一张图片丢掉
    quint64 m_writeJob = 0;  // 对方推来、或本机用户又复制了，加一
    quint64 m_pushJob = 0;  // 本机剪贴板变了、或对方推来，加一
    quint64 m_seq = 0;  // 本端推出的序号，对方据此丢掉乱序到达的旧内容
    std::function<int()> m_counter;
    int m_count = 0;
    QTimer m_poll;
  };

}  // namespace meridiandesk::app
