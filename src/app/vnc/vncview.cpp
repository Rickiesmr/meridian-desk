// 内置 VNC 查看器的画面（vncview.h）。
#include "vncview.h"

#include <QPainter>

#include "vnckeys.h"

namespace meridiandesk::app {

  VncView::VncView(QQuickItem *parent): QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
    setAcceptHoverEvents(true);  // 没按键时移动鼠标也要发，Mac 上的悬停提示、菜单要靠它
    setFlag(ItemIsFocusScope, false);
    setActiveFocusOnTab(false);  // Tab 要发给 Mac，不拿来切焦点
    setFillColor(Qt::black);
  }

  void VncView::setSession(VncSession *session) {
    if (session == m_session) {
      return;
    }
    if (m_session) {
      disconnect(m_session, nullptr, this, nullptr);
    }
    m_session = session;
    if (m_session) {
      connect(m_session, &VncSession::frameUpdated, this, [this] { update(); });
      connect(m_session, &VncSession::frameSizeChanged, this, [this] { update(); });
    }
    emit sessionChanged();
    update();
  }

  QRectF VncView::target() const {
    if (!m_session || m_session->frameSize().isEmpty()) {
      return {};
    }
    QSizeF fb = m_session->frameSize();
    QSizeF fit = fb.scaled(width(), height(), Qt::KeepAspectRatio);
    return QRectF(QPointF((width() - fit.width()) / 2, (height() - fit.height()) / 2), fit);
  }

  void VncView::paint(QPainter *painter) {
    if (m_session) {
      m_session->paintFrame(painter, target());
    }
  }

  int VncView::mask(Qt::MouseButtons buttons) {
    return (buttons & Qt::LeftButton ? 1 : 0) | (buttons & Qt::MiddleButton ? 2 : 0) | (buttons & Qt::RightButton ? 4 : 0);
  }

  void VncView::sendPointer(QPointF pos, int extra) {
    const QRectF t = target();
    if (!m_session || t.isEmpty()) {
      return;
    }
    const QSize fb = m_session->frameSize();
    const int x = qBound(0, int((pos.x() - t.left()) * fb.width() / t.width()), fb.width() - 1);
    const int y = qBound(0, int((pos.y() - t.top()) * fb.height() / t.height()), fb.height() - 1);
    m_session->pointer(x, y, m_buttons | extra);
  }

  void VncView::mousePressEvent(QMouseEvent *e) {
    forceActiveFocus();
    m_buttons = mask(e->buttons());
    sendPointer(e->position());
  }

  void VncView::mouseReleaseEvent(QMouseEvent *e) {
    m_buttons = mask(e->buttons());
    sendPointer(e->position());
  }

  void VncView::mouseMoveEvent(QMouseEvent *e) {
    sendPointer(e->position());
  }

  void VncView::hoverMoveEvent(QHoverEvent *e) {
    sendPointer(e->position());
  }

  void VncView::wheelEvent(QWheelEvent *e) {
    // RFB 的滚轮是按一下松一下的“按键”4（上）、5（下）；一格 120
    const int steps = qMax(1, qAbs(e->angleDelta().y()) / 120);
    const int bit = e->angleDelta().y() > 0 ? 8 : 16;
    for (int i = 0; i < steps; ++i) {
      sendPointer(e->position(), bit);
      sendPointer(e->position());
    }
  }

  void VncView::keyPressEvent(QKeyEvent *e) {
    if (!m_session) {
      return;
    }
    const quint32 sym = vnckeys::keysymFor(e->key(), e->text(), e->modifiers());
    if (sym) {
      m_down.insert(e->nativeScanCode() ? e->nativeScanCode() : quint32(e->key()), sym);
      m_session->key(sym, true);
    }
    e->accept();  // 包括 Tab：不让 Qt 拿去切焦点
  }

  void VncView::keyReleaseEvent(QKeyEvent *e) {
    if (!m_session || e->isAutoRepeat()) {
      return;
    }
    const quint32 code = e->nativeScanCode() ? e->nativeScanCode() : quint32(e->key());
    const quint32 sym = m_down.contains(code) ? m_down.take(code) : vnckeys::keysymFor(e->key(), e->text(), e->modifiers());
    if (sym) {
      m_session->key(sym, false);
    }
    e->accept();
  }

  void VncView::focusOutEvent(QFocusEvent *e) {
    // 切走窗口时还按着的键（比如 Alt+Tab 的 Alt）在 Mac 上会一直按着，全部松开
    if (m_session) {
      for (quint32 sym : std::as_const(m_down)) {
        m_session->key(sym, false);
      }
    }
    m_down.clear();
    QQuickPaintedItem::focusOutEvent(e);
  }

}  // namespace meridiandesk::app
