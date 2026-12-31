// 主界面入口函数的实现（meridiandeskui.h）。
#include "meridiandeskui.h"

#include <QCursor>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QPixmap>
#include <QLockFile>
#include <QOperatingSystemVersion>
#include <QQmlContext>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QStyleHints>
#include <QThread>
#include <QTimer>
#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QUrl>
#include <QWindow>

#include "agent/agentmodel.h"
#include "host/captureguard.h"
#include "devices/devicesmodel.h"
#include "host/aboutmodel.h"
#include "host/hostmodel.h"
#include "session/sessionhub.h"
#include "session/sessionlink.h"
#include "session/sessionmodel.h"
#include "session/streamwindow.h"
#include "agent/trayicon.h"
#include "share/clipboardwatch.h"
#include "share/sharemodel.h"
#include "wizard/wizardmodel.h"
#ifdef MERIDIANDESK_VNC
#include "vnc/vncsession.h"
#include "vnc/vncview.h"
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif
#ifdef Q_OS_MACOS
#include "agent/macapp.h"
#endif

namespace meridiandesk::ui {

  void registerTypes() {
    qmlRegisterSingletonType(QUrl("qrc:/meridiandesk/Theme.qml"), "meridiandesk.theme", 1, 0, "Theme");
    qmlRegisterType<app::DevicesModel>("meridiandesk.app", 1, 0, "DevicesModel");
    qmlRegisterType<app::AgentModel>("meridiandesk.app", 1, 0, "AgentModel");
    qmlRegisterType<app::HostModel>("meridiandesk.app", 1, 0, "HostModel");
    qmlRegisterType<app::AboutModel>("meridiandesk.app", 1, 0, "AboutModel");
    qmlRegisterType<app::WizardModel>("meridiandesk.app", 1, 0, "WizardModel");
    qmlRegisterType<app::ShareModel>("meridiandesk.app", 1, 0, "ShareModel");
    qmlRegisterType<app::ClipboardWatch>("meridiandesk.app", 1, 0, "ClipboardWatch");
    qmlRegisterType<app::StreamWindow>("meridiandesk.app", 1, 0, "StreamWindow");
    // 文件传输窗口的几样东西都挂在 SessionModel.transfer 下面，QML 不自己建
    qmlRegisterUncreatableType<app::FileTransfer>("meridiandesk.app", 1, 0, "FileTransfer", QStringLiteral("用 SessionModel.transfer"));
    qmlRegisterUncreatableType<app::FilePane>("meridiandesk.app", 1, 0, "FilePane", QStringLiteral("用 SessionModel.transfer"));
    qmlRegisterUncreatableType<app::TransferQueue>("meridiandesk.app", 1, 0, "TransferQueue", QStringLiteral("用 SessionModel.transfer"));
#ifdef MERIDIANDESK_VNC
    // 内置 VNC 查看器只在 Win 版里有（meridiandesk.pri）；Mac 版不会走到 builtin_vnc
    qmlRegisterType<app::VncSession>("meridiandesk.vnc", 1, 0, "VncSession");
    qmlRegisterType<app::VncView>("meridiandesk.vnc", 1, 0, "VncView");
#endif
    // 一个进程只有一次连接、一个串流窗口，所以连接状态是单例；同时控制几台时一台一个画面进程（specs/006）：
    // 画面进程的界面用 SessionLink，主程序的用 SessionHub
    auto *session = new app::SessionModel(QCoreApplication::instance());
    qmlRegisterSingletonInstance("meridiandesk.app", 1, 0, "SessionModel", session);
    if (app::SessionLink::isSessionProcess()) {
      qmlRegisterSingletonInstance("meridiandesk.app", 1, 0, "SessionLink", new app::SessionLink(session, QCoreApplication::instance()));
    } else {
      qmlRegisterSingletonInstance("meridiandesk.app", 1, 0, "SessionHub", new app::SessionHub(QCoreApplication::instance()));
    }
  }

  namespace {
    /// 系统关了窗口动画（Win“动画效果”关）时为 true：界面直接切换、不播动画。
    bool systemReducedMotion() {
#ifdef Q_OS_WIN
      BOOL animate = TRUE;
      if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0)) return !animate;
#endif
      return false;
    }

    /// 结束占着“只开一个后台模式”锁的旧后台模式，结束了返回 true。只认我们自己的程序：同名的 meridiandesk.exe，
    /// 或被安装程序挪进 Config.Msi 的旧程序（升级时在跑的旧文件被改名成 *.rbf 放在那里）。
    bool endOldAgent(qint64 pid) {
#ifdef Q_OS_WIN
      if (pid <= 0 || pid == QCoreApplication::applicationPid()) return false;
      const HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
      if (!h) return false;
      wchar_t buf[MAX_PATH * 4]{};
      DWORD n = ARRAYSIZE(buf);
      bool ours = false;
      if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
        const QFileInfo image(QString::fromWCharArray(buf, int(n)));
        const QString self = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
        ours = image.fileName().compare(self, Qt::CaseInsensitive) == 0 ||
               image.absolutePath().endsWith(QStringLiteral("/Config.Msi"), Qt::CaseInsensitive);
      }
      bool ended = ours && TerminateProcess(h, 0);
      if (ended) WaitForSingleObject(h, 3000);
      CloseHandle(h);
      return ended;
#else
      Q_UNUSED(pid);
      return false;  // Mac 的后台模式由 launchd 管，只会有一个
#endif
    }
  }  // namespace

  void adoptLegacyNames() {
    // 开发和验收测试用的环境变量：已锁定的验收测试 tests/acceptance/test_single_window.py 还在设旧名字，
    // 用户同意改那份测试后这几行可以删（specs/004「待复核」）
    for (const char *name : {"IPC", "START_VIEW"}) {
      const QByteArray cur = QByteArray("MERIDIANDESK_") + name, old = QByteArray("ONEDESK_") + name;
      if (qEnvironmentVariableIsEmpty(cur.constData()) && !qEnvironmentVariableIsEmpty(old.constData()))
        qputenv(cur.constData(), qgetenv(old.constData()));
    }
    const QString cur = QSettings().fileName();
    const QString old = QSettings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("onedesk"), QStringLiteral("onedesk")).fileName();
    if (QFileInfo::exists(cur) || !QFileInfo::exists(old)) return;
    // 抄不删：抄到一半失败时下次还能再抄；旧文件只有几 KB
    QDir().mkpath(QFileInfo(cur).absolutePath());
    if (!QFile::copy(old, cur)) qWarning() << "meridiandesk: 旧设置没抄过来" << old;
  }

  // 窗口图标：32 像素以下用线条加粗的矢量版，再大用 Blender 渲染的大图（tools/art/make_icon.py 打 .ico 也是这么分）
  static QIcon appIcon() {
    QIcon icon;
    const QIcon vector(QStringLiteral(":/meridiandesk/meridian.svg"));
    for (int px : {16, 20, 24, 32}) {
      icon.addPixmap(vector.pixmap(QSize(px, px), 1.0));
    }
    icon.addPixmap(QPixmap(QStringLiteral(":/meridiandesk/art/logo.png")));
    return icon;
  }

  bool isAgentMode(const QStringList &args) {
    return args.contains("--agent");
  }

  int runAgent(QGuiApplication &app) {
    // 后台模式不串流，不需要 moonlight 为串流给整个进程定的单线程渲染（main.cpp 的 QSG_RENDER_LOOP=basic）：单线程时
    // 提示条、通知、每块屏幕的防窥画面（满屏代码一直在动）轮流在主线程画、每画一个都等一次垂直同步，
    // 窗口一多就跟不上鼠标（2026-12-12 用户：“win 使用这个卡卡的”）。改回 Qt 默认的多线程渲染，每个窗口自己一个渲染线程；
    // Mac 上同一个改动实测掉帧从每 3 秒 8～11 帧降到 1～4 帧（moonlight 补丁 0014）。第一个窗口建出来前改才生效。
    qunsetenv("QSG_RENDER_LOOP");
    app.setWindowIcon(appIcon());
    // 每个用户会话只留一个后台模式：Win 刚登录时组网服务先拉一个（赶提示条 3 秒补出，D-16），系统的登录自启随后再拉一个，
    // 两个都订阅就会画两条提示条。锁文件在用户自己的临时目录里，进程退出（含崩溃）后锁自动失效。
    QLockFile single(QDir::temp().filePath("meridiandesk-agent.lock"));
    if (!single.tryLock(0)) {
      // 组网服务只在“几秒内没有后台模式来订阅”时才拉起后台模式（带 --replace，svc node.ensureAgent），所以占着位置的那个
      // 是坏的：2026-12-11 升级后旧后台模式和组网服务的连接断了一直没连回来，却占着位置，新拉起的进来就退出，
      // 别的电脑连这台一直报“提示条没能显示”。这时结束旧的、自己顶上；登录自启（不带 --replace）照旧让位。
      qint64 pid = 0;
      QString host, name;
      if (app.arguments().contains("--replace") && single.getLockInfo(&pid, &host, &name) && endOldAgent(pid)) {
        single.tryLock(3000);
      }
      if (!single.isLocked()) {
        qInfo() << "meridiandesk: 这个会话已经有后台模式在跑，退出";
        return 0;
      }
      qInfo() << "meridiandesk: 结束了占着位置的旧后台模式" << pid << "，由这个接管";
    }
    registerTypes();
    app.setQuitOnLastWindowClosed(false);  // 提示条收起时窗口全隐藏，进程要继续等下一次会话
    QQmlApplicationEngine engine;
    // 通知、弹窗的动画按它开关；后台模式原来没设，日志里每次报 ReferenceError
    engine.rootContext()->setContextProperty("reducedMotion", systemReducedMotion());
    engine.load(QUrl("qrc:/meridiandesk/host/AgentRoot.qml"));
    if (engine.rootObjects().isEmpty()) {
      return 1;
    }
    if (auto *banner = qobject_cast<QWindow *>(engine.rootObjects().first())) {
      app::excludeFromCapture(banner);  // 显示前就设好，第一帧起就不进推流画面（T-R012-3）
      // 通知窗口（NoticeStack）也不进推流画面：被分享人控制时不该看到主人别的电脑掉线、配对这类提醒（K-10）；允许弹窗同理。
      // 防窥画面（R-037）：系统接受了“采集时跳过”才让它显示（captureExcluded），不然控制的人只会看到满屏代码。
      // 以后新插的屏幕会多出防窥窗口，屏幕变化时再补一遍。
      auto guardCovers = [banner] {
        for (auto *w : banner->findChildren<QWindow *>(QStringLiteral("privacyCover"))) {
          if (w->property("captureExcluded").toBool()) continue;
          w->setProperty("captureExcluded", app::excludeFromCapture(w));
          if (w->property("odLogHooked").toBool()) continue;  // 重试排除时不重复挂日志
          w->setProperty("odLogHooked", true);
          QObject::connect(w, &QWindow::visibleChanged, w, [w](bool on) {
            if (!on) return;
            qInfo() << "meridiandesk: 防窥画面盖上" << w->screen()->name() << app::captureState(w);
            if (auto *q = qobject_cast<QQuickWindow *>(w); q && !qEnvironmentVariableIsEmpty("MERIDIANDESK_GRAB_PAD")) {
              // 开发验证用：用 Qt 自己截这张防窥画面，不截屏幕
              QTimer::singleShot(1500, q, [q] {
                q->grabWindow().scaled(q->width() / 2, q->height() / 2, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                    .save(QDir(qEnvironmentVariable("MERIDIANDESK_GRAB_PAD")).filePath(QStringLiteral("cover-%1x%2.png").arg(q->width()).arg(q->height())));
              });
            }
          });
        }
      };
      guardCovers();
      QObject::connect(&app, &QGuiApplication::screenAdded, banner, [guardCovers] {
        QTimer::singleShot(0, guardCovers);  // 等 Instantiator 按新屏幕建好窗口
      });
      for (auto *w : banner->findChildren<QWindow *>()) {
        if (w->objectName() == QStringLiteral("privacyCover")) {
          continue;  // 上面处理过
        }
        app::excludeFromCapture(w);
      }
    }
    app::TrayIcon tray;  // R-033：通知区域图标跟着后台模式，进程在它就在
#ifdef Q_OS_MACOS
    listenForQuitAll(&engine);  // 主窗口 Command+Q 时一起退出，自己被 Command+Q 也退出
    // Mac 上 App 已在跑（就是这个后台模式）时，用户再点 App 图标，系统不会再开一个进程，只把这个叫到前台（macapp.h）。
    // 叫到前台时鼠标不在自己的哪个窗口上、也没有窗口拿到焦点，就是用户要打开主界面。点通知也会把后台模式叫到
    // 前台，它不接焦点，原来只看焦点会每点一次就弹主界面（2026-12-12 用户：“点击蓝色的文件传输图标老是弹出远程控制界面”）；
    // 远程控制时的点击也一样，被控端的鼠标就在点的地方。点下去那一刻就查，不等。
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app, [](Qt::ApplicationState state) {
      if (state != Qt::ApplicationActive || app::TrayIcon::dialogOpen()) return;
      const QPoint at = QCursor::pos();
      for (QWindow *w : QGuiApplication::topLevelWindows()) {
        if (w->isVisible() && w->geometry().contains(at)) return;
      }
      QTimer::singleShot(300, [] {
        if (!QGuiApplication::focusWindow() && !app::TrayIcon::dialogOpen()) app::TrayIcon::openMainWindow();
      });
    });
#endif
    return app.exec();
  }

  QString homeView() {
    return app::SessionLink::isSessionProcess() ? "qrc:/meridiandesk/session/SessionLayer.qml" : "qrc:/meridiandesk/Shell.qml";
  }

  QString mainWindow() {
    return app::SessionLink::isSessionProcess() ? "qrc:/meridiandesk/SessionWindow.qml" : "qrc:/meridiandesk/MainWindow.qml";
  }

  namespace {
    /// 系统能给窗口铺材质：Windows 11 22H2（内部版本 22621）起有 DWMWA_SYSTEMBACKDROP_TYPE；更早的 Win11、Win10 没有，
    /// 用不透明底（tokens windowSolid）。Mac 的窗口材质（NSVisualEffectView）要在 Mac 上做，先不透明（PROJECT_SNAPSHOT 第 7 节）。
    bool materialSupported() {
#ifdef Q_OS_WIN
      return QOperatingSystemVersion::current() >= QOperatingSystemVersion(QOperatingSystemVersion::Windows, 10, 0, 22621);
#else
      return false;
#endif
    }

#ifdef Q_OS_WIN
    void startInstalledService() {
      if (!qEnvironmentVariableIsEmpty("MERIDIANDESK_IPC")) return;
      QThread *thread = QThread::create([] {
        const auto manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
        if (!manager) return;
        if (const auto service = OpenServiceW(manager, L"MeridianDesk", SERVICE_START)) {
          StartServiceW(service, 0, nullptr);
          CloseServiceHandle(service);
        }
        CloseServiceHandle(manager);
      });
      QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
      thread->start();
    }

    /// 标题栏跟随系统深浅色（DWMWA_USE_IMMERSIVE_DARK_MODE = 20），否则深色模式下标题栏还是白的
    void applyDarkTitle(HWND hwnd) {
      BOOL dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
      DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark);
    }
#endif
  }  // namespace

  void prepareMainWindow(QQmlApplicationEngine &engine) {
    QGuiApplication::setWindowIcon(appIcon());
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Meridian Desk"));
    const bool session = app::SessionLink::isSessionProcess();
    if (session) {
      QGuiApplication::setQuitOnLastWindowClosed(false);  // 藏在后面时一个窗口都没有；什么时候退出由主程序说
      // Qt 在 Win 上每帧先等显卡说“上一帧用完了”，最多等 1 秒；窗口藏过以后那一声不会来，换回来时主线程就停一两秒，
      // 串流窗口也在这个线程上（实测 tools/dev/tabs_smoke.py）。这里只画几个小窗，不需要它省的那点延迟
      qputenv("QT_D3D_MAX_FRAME_LATENCY", "0");
    }
#ifdef Q_OS_WIN
    if (!session) {
      startInstalledService();
    }
#endif
#ifdef Q_OS_MACOS
    if (!session) {  // 程序坞里只有主程序一个图标，画面进程不进（specs/006）
      quitAgentWithMainWindow();  // Command+Q 连后台模式一起退出（singlewindow.cpp）
      app::showInDock();  // Info.plist 的 LSUIElement 让所有进程默认不进程坞，主界面自己切回来（macapp.h）
    }
#endif
    auto updateMotion = [&engine] {
      const bool reduced = systemReducedMotion();
      if (engine.rootContext()->contextProperty("reducedMotion").toBool() != reduced ||
          !engine.rootContext()->contextProperty("reducedMotion").isValid()) {
        engine.rootContext()->setContextProperty("reducedMotion", reduced);
      }
    };
    updateMotion();
    auto *motionTimer = new QTimer(&engine);
    QObject::connect(motionTimer, &QTimer::timeout, &engine, updateMotion);
    motionTimer->start(1000);
    // 开发用（tools/dev/ui_shots.py）：不动系统设置就能看深色界面
    if (qEnvironmentVariable("MERIDIANDESK_COLOR_SCHEME") == QStringLiteral("dark")) {
      QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    }
    const bool material = !session && materialSupported() && qEnvironmentVariableIsEmpty("MERIDIANDESK_NO_MATERIAL");
    engine.rootContext()->setContextProperty("windowMaterial", material);
    // 后台模式的通知上点“去更新”“去输入 PIN”时，用这个环境变量拉起主窗口、直接停在本机设置（AgentModel::openSettings）。
    // 不用命令行参数：moonlight 的命令行解析器不认识的参数会当成错误弹框
    engine.rootContext()->setContextProperty("startView", qEnvironmentVariable("MERIDIANDESK_START_VIEW", QStringLiteral("devices")));
    if (material) {
      QQuickWindow::setDefaultAlphaBuffer(true);  // 窗口底透明的地方才透出系统材质
    }
  }

  void decorateMainWindow(QQmlApplicationEngine &engine) {
#ifdef Q_OS_WIN
    auto *window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QWindow *>(engine.rootObjects().first());
    if (!window) {
      return;
    }
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    const DWM_WINDOW_CORNER_PREFERENCE round = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof round);
    applyDarkTitle(hwnd);
    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, window, [hwnd] { applyDarkTitle(hwnd); });
    if (!engine.rootContext()->contextProperty("windowMaterial").toBool()) {
      return;
    }
    // 系统标题栏保留（拖动、贴靠、最大化按钮都是系统的），材质铺满整个客户区：
    // 边框延伸进客户区（-1 = 全部），再选 Mica（DWMWA_SYSTEMBACKDROP_TYPE = 38，DWMSBT_MAINWINDOW = 2）
    const MARGINS all{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &all);
    const int mica = 2;
    DwmSetWindowAttribute(hwnd, 38, &mica, sizeof mica);
#else
    Q_UNUSED(engine);
#endif
  }

}  // namespace meridiandesk::ui
