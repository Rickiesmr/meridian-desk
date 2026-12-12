// 内置 VNC 查看器的一次连接（R-010、D-12，K-08b）：Win 控制 Mac 的兜底远程桌面，连那台 Mac 系统自带的屏幕共享（5900）。
// 只在 Win 版里编（Mac 控制 Mac 用系统的屏幕共享），协议实现用 libvncclient（ADR 0001），由 tools/build/libvncclient.cmd 编成静态库。
// 只接受 Apple 远程桌面认证（安全类型 30）：用户输入的是 Mac 的系统账号密码，只设了 VNC 密码的那种（类型 2）不接。
// libvncclient 不是线程安全的，也会阻塞（连接最多等 10 秒），所以收发循环放在单独线程：
// 界面线程只投递键鼠事件、读画面；循环线程把收到的脏区域拷进共享图像再通知界面。
#pragma once

#include <QImage>
#include <QObject>
#include <QPainter>
#include <QRectF>
#include <memory>

namespace meridiandesk::app {

  struct VncShared;

  /// 一次屏幕共享连接；QML 的 VncWindow 一扇窗一个。关窗（析构）即断开，线程在后台收尾。
  class VncSession: public QObject {
    Q_OBJECT
    /// idle（还没连）/ connecting / connected / failed（看 message）/ closed（对方断开）
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    /// 失败或断开时给用户看的一句话（文字和 src/protocol/errors.md「检查器说明」的 vnc_* 几行对应）
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    /// 对方屏幕的像素尺寸（Retina 的 Mac 是实际像素），连上前为 0
    Q_PROPERTY(QSize frameSize READ frameSize NOTIFY frameSizeChanged)

  public:
    /// 建好时还没连（state 为 idle），调 open() 才开始。
    explicit VncSession(QObject *parent = nullptr);
    /// 等于 close()：通知循环线程停下，不等它（它自己收尾）。
    ~VncSession() override;

    /// 开始连接。address 是组网地址，可带端口（默认 5900）；账号密码只交给认证用一次，连上或失败后即从内存抹掉、不落盘。
    Q_INVOKABLE void open(const QString &address, const QString &user, const QString &password);
    /// 断开（关窗时也会调）。
    Q_INVOKABLE void close();

    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QSize frameSize() const { return m_frameSize; }

    /// 鼠标：x、y 是对方屏幕上的像素坐标，buttons 是 RFB 掩码（左 1、中 2、右 4、滚轮上 8、下 16）。
    void pointer(int x, int y, int buttons);
    /// 键盘：keysym 是 X11 键码（键位换算在 vnckeys.h）。
    void key(quint32 keysym, bool down);
    /// 把当前画面画进 target（调用方算好等比缩放后的矩形）。
    void paintFrame(QPainter *painter, const QRectF &target) const;

  signals:
    /// state 或 message 变了
    void stateChanged();
    /// 对方屏幕尺寸变了（连上、或对方换了分辨率）
    void frameSizeChanged();
    /// 有新画面了，视图该重画
    void frameUpdated();

  public:
    /// 循环线程经 VncShared::post 回到界面线程后调用，别处不用。
    void applyState(const QString &state, const QString &message);
    /// 同上：循环线程报来的新屏幕尺寸。
    void applyFrameSize(const QSize &size);

  private:
    std::shared_ptr<VncShared> m_shared;  // 和循环线程共用；本对象先没了，线程照样能安全收尾
    QString m_state = "idle";
    QString m_message;
    QSize m_frameSize;
  };

}  // namespace meridiandesk::app
