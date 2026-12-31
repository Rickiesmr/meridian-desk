// 串流窗口的标题栏（R-046 控制中心）：把一个 Qt 小窗贴在串流窗口标题栏的系统按钮旁边，跟着它移动、缩放、最小化、关闭。
// 串流窗口是 moonlight 用 SDL 建的，不在 Qt 里，画面区每帧都被视频盖满，标题栏又归系统画：里面放不进 Qt 控件。
// 所以小窗自己是一个窗口，挂成串流窗口的“附属窗口”（Win 的 owner、Mac 的 childWindow）：永远在它上面、
// 不会盖住别的程序，最小化时系统一起收起。
// 改 moonlight 自己画按钮放弃了：菜单、画质面板都要在 SDL 里重做一遍，跟着上游更新也难。
//
// 调画质、断线重连会把串流窗口关掉再开一个，所以每 250 毫秒看一眼换没换。Win 上窗口销毁时系统会把附属窗口一起销毁，
// Qt 却不知道自己的窗口没了，之后一碰就崩：串流窗口隐藏或要销毁时先解开（见 .cpp）。
#pragma once

#include <QPointer>
#include <QRect>
#include <QTimer>
#include <QWindow>

namespace meridiandesk::app {

  /// 给 QML 的小窗用：设 overlay，读 present、fullscreen、room。位置由这里直接设，QML 不要绑 x、y。
  class StreamWindow: public QObject {
    Q_OBJECT
    /// 要贴上去的小窗；宽高由它自己定
    Q_PROPERTY(QWindow *overlay READ overlay WRITE setOverlay NOTIFY changed)
    /// 贴在标题栏左边的小窗（标签条，specs/006）；它的 minimumWidth 是最窄要多宽
    Q_PROPERTY(QWindow *lead READ lead WRITE setLead NOTIFY changed)
    /// 标题栏左边能给它多宽（逻辑像素），已经给 overlay 和拖动留了地方
    Q_PROPERTY(int leadRoom READ leadRoom NOTIFY changed)
    /// 开发用替身画面的窗口：找不到 SDL 窗口时用它
    Q_PROPERTY(QWindow *standIn READ standIn WRITE setStandIn NOTIFY changed)
    /// 要不要找（会话中才要）
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    /// 串流窗口在屏幕上（没最小化、没关）
    Q_PROPERTY(bool present READ present NOTIFY changed)
    /// 串流窗口没有标题栏（全屏）：小窗不显示，改用屏幕顶上的工具条
    Q_PROPERTY(bool fullscreen READ fullscreen NOTIFY changed)
    /// 标题栏的高度（逻辑像素）
    Q_PROPERTY(int barHeight READ barHeight NOTIFY changed)
    /// 标题栏里能给小窗用的宽度（逻辑像素），已经给窗口图标和拖动留了地方
    Q_PROPERTY(int room READ room NOTIFY changed)
    /// 串流窗口在屏幕上的位置（逻辑坐标），提示、文件传输窗口据此摆
    Q_PROPERTY(QRect frame READ frame NOTIFY changed)

  public:
    /// active 之前什么都不做
    explicit StreamWindow(QObject *parent = nullptr);
    ~StreamWindow() override;

    QWindow *overlay() const { return m_overlay; }
    /// 见 overlay 属性
    void setOverlay(QWindow *w);
    QWindow *lead() const { return m_lead; }
    /// 见 lead 属性
    void setLead(QWindow *w);
    int leadRoom() const { return m_now.leadRoom; }
    QWindow *standIn() const { return m_standIn; }
    /// 见 standIn 属性
    void setStandIn(QWindow *w);
    bool active() const { return m_active; }
    /// 见 active 属性
    void setActive(bool on);
    bool present() const { return m_now.present; }
    bool fullscreen() const { return m_now.present && m_now.barHeight == 0; }
    int barHeight() const { return m_now.barHeight; }
    int room() const { return m_now.room; }
    QRect frame() const { return m_now.frame; }

    /// 看一眼串流窗口现在怎样，把小窗摆好
    void update();
    /// 和串流窗口解开；它要关了，或者小窗要没了
    void detach();

  signals:
    /// 上面任何一个属性变了
    void changed();

  private:
    /// 串流窗口此刻的样子
    struct Look {
      bool present = false;
      int barHeight = 0, room = 0, leadRoom = 0;
      QRect frame;
      /// 和另一次量的一样
      bool same(const Look &o) const {
        return present == o.present && barHeight == o.barHeight && room == o.room && leadRoom == o.leadRoom && frame == o.frame;
      }
    };
    /// 找到串流窗口（HWND 或 NSWindow*）；没有为空
    void *find() const;
    /// 量一量它
    Look measure(void *window) const;
    /// 挂上看得见的小窗，摆到标题栏右边、左边
    void place(void *window);
    /// 从标题栏右边的按钮到左边的图标有 total 宽：两个小窗各分多少
    void share(Look &look, int total) const;
    /// 盯着小窗的大小和显示
    void watchSize(QWindow *w);

    QPointer<QWindow> m_overlay, m_lead, m_standIn;
    void *m_host = nullptr;  // 正跟着的串流窗口
    bool m_active = false;
    Look m_now;
    QTimer m_poll;
  };

}  // namespace meridiandesk::app
