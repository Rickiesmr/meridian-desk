// 内置 VNC 查看器的画面（R-010、D-12，K-08b）：把 VncSession 的画面等比缩放画进窗口，收键鼠换算成对方屏幕坐标和 keysym 发过去。
#pragma once

#include <QHash>
#include <QPointer>
#include <QQuickPaintedItem>

#include "vncsession.h"

namespace meridiandesk::app {

  /// QML 里的 VncView { session: ... }；有焦点时键盘才发给对方。
  class VncView: public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(meridiandesk::app::VncSession *session READ session WRITE setSession NOTIFY sessionChanged)

  public:
    /// 接收三个鼠标键和悬停移动；Tab 不拿来切焦点。
    explicit VncView(QQuickItem *parent = nullptr);

    /// 画哪个连接的画面、键鼠发给谁
    VncSession *session() const { return m_session; }
    /// 换连接；旧连接的画面通知断开
    void setSession(VncSession *session);
    /// 黑底上画等比缩放的画面
    void paint(QPainter *painter) override;

  signals:
    /// session 换了
    void sessionChanged();

  protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;

  private:
    /// 画面在本控件里的矩形（等比、居中）
    QRectF target() const;
    /// 换算成对方屏幕坐标发出去；extra 是滚轮这一下的掩码
    void sendPointer(QPointF pos, int extra = 0);
    /// Qt 的鼠标键 → RFB 掩码
    static int mask(Qt::MouseButtons buttons);
    QPointer<VncSession> m_session;
    int m_buttons = 0;
    QHash<quint32, quint32> m_down;  // 物理键（扫描码）→ 按下时发的 keysym；松开要发同一个，失焦时全部松开
  };

}  // namespace meridiandesk::app
