// 剪贴板双向同步（src/app/session/clipboardsync.h，R-007；bugfix.md 2026-12-29）。由 clipboard_test.py 编译，和已经编好的主界面目标文件链接。
// 用 Qt 的 offscreen 平台：它的剪贴板只在本进程里，不碰用户的系统剪贴板。
#define SDL_MAIN_HANDLED
#include <iostream>

#include <QAbstractGrpcChannel>
#include <QAtomicInt>
#include <QBuffer>
#include <QClipboard>
#include <QElapsedTimer>
#include <QGrpcOperationContext>
#include <QGuiApplication>
#include <QMimeData>
#include <QPainter>
#include <QProtobufSerializer>
#include <QTemporaryDir>
#include <QUrl>

#include "ipc/ipcclient.h"
#include "session/clipboardowner.h"
#include "session/clipboardsync.h"
#include "share/clipboardwatch.h"

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << std::endl;
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  /// 假的组网服务：记下推出来的内容，回“成功”
  class FakeService: public QAbstractGrpcChannel {
  public:
    std::shared_ptr<QAbstractProtobufSerializer> serializer() const override { return m_serializer; }
    QList<pb::ClipboardText> pushed;

  private:
    void call(QGrpcOperationContext *ctx, QByteArray &&data) override {
      pb::ClipboardText m;
      m_serializer->deserialize(&m, data);
      pushed << m;
      const pb::Result ok;
      const QByteArray reply = m_serializer->serialize(&ok);
      QMetaObject::invokeMethod(ctx, [ctx, reply] {
        emit ctx->messageReceived(reply);
        emit ctx->finished({});
      }, Qt::QueuedConnection);
    }
    void serverStream(QGrpcOperationContext *, QByteArray &&) override {}
    void clientStream(QGrpcOperationContext *, QByteArray &&) override {}
    void bidiStream(QGrpcOperationContext *, QByteArray &&) override {}
    std::shared_ptr<QProtobufSerializer> m_serializer = std::make_shared<QProtobufSerializer>();
  };

  /// 数一数内容被读了几次的剪贴板数据：UU 远程放的内容，一读就要等它去另一台电脑现取
  class LazyData: public QMimeData {
  public:
    explicit LazyData(int *reads): m_reads(reads) {}
    QStringList formats() const override { return {"text/plain"}; }

  protected:
    QVariant retrieveData(const QString &, QMetaType) const override {
      ++*m_reads;
      return QStringLiteral("from remote tool");
    }

  private:
    int *m_reads;
  };

  void spin(int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
  }

  bool waitFor(const std::function<bool()> &cond, int ms = 5000) {
    QElapsedTimer t;
    t.start();
    while (!cond() && t.elapsed() < ms) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return cond();
  }

  QImage picture(QColor c, QSize size = {320, 200}) {
    QImage i(size, QImage::Format_RGB32);
    i.fill(c);
    QPainter(&i).drawLine(0, 0, size.width(), size.height());
    return i;
  }

  bool same(const QByteArray &data, const QImage &want) {
    return QImage::fromData(data).convertToFormat(QImage::Format_RGB32) == want.convertToFormat(QImage::Format_RGB32);
  }

  QByteArray png(const QImage &i) {
    QByteArray out;
    QBuffer b(&out);
    b.open(QIODevice::WriteOnly);
    i.save(&b, "PNG");
    return out;
  }
}  // namespace

int main(int argc, char **argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QGuiApplication app(argc, argv);
  auto service = std::make_shared<FakeService>();
  ipc().attachChannel(service);
  auto &pushed = service->pushed;
  QClipboard *clip = QGuiApplication::clipboard();
  QTemporaryDir dir;
  setClipboardOwnerProbe([] { return false; });  // 剪贴板是假的，“谁放的”看的却是真的系统剪贴板：开着 UU 时跑会全红

  {
    std::cout << "== 复制文字和图片都推过去；会话外不推" << std::endl;
    ClipboardSync s;
    s.setChangeCounter({});  // 有系统通知的平台（Windows）
    clip->setText("before");
    spin(100);
    CHECK(pushed.isEmpty());
    s.setRequestId("r1");
    clip->setText(QStringLiteral("一段文字\n第二行"));
    CHECK(waitFor([&] { return pushed.size() == 1; }) && pushed.last().text() == QStringLiteral("一段文字\n第二行") && pushed.last().requestId() == "r1");
    const QImage red = picture(Qt::red), blue = picture(Qt::blue);
    clip->setImage(red);
    CHECK(waitFor([&] { return pushed.size() == 2; }) && same(pushed.last().image(), red) && pushed.last().text().isEmpty());

    std::cout << "== 图片、文字、又是同一张图片：第二次的图片也要推" << std::endl;
    clip->setText("middle");
    CHECK(waitFor([&] { return pushed.size() == 3; }));
    clip->setImage(red);
    CHECK(waitFor([&] { return pushed.size() == 4; }) && same(pushed.last().image(), red));

    std::cout << "== 对方推来的写进剪贴板，不推回去" << std::endl;
    s.write("from peer");
    spin(300);
    CHECK(clip->text() == "from peer" && pushed.size() == 4);
    s.writeImage(png(blue));
    CHECK(waitFor([&] { return clip->image().size() == blue.size() && same(png(clip->image()), blue); }));
    spin(700);
    CHECK(pushed.size() == 4);

    std::cout << "== 对方连着推来两张图片：写进去的是后一张" << std::endl;
    const QImage big = picture(Qt::yellow, {2560, 1440}), green = picture(Qt::green);
    s.writeImage(png(big));
    s.writeImage(png(green));
    spin(1000);
    CHECK(same(png(clip->image()), green) && pushed.size() == 4);

    std::cout << "== 对方又推来剪贴板里现有的内容：不重写，不然别的远程软件会当成新复制的再传回去，两边转个不停（bugfix.md 2026-12-30）" << std::endl;
    int writes = 0;
    const auto counting = QObject::connect(clip, &QClipboard::dataChanged, [&] { ++writes; });
    spin(2200);  // 过了防回声的 2 秒
    s.writeImage(png(green));
    spin(500);
    CHECK(writes == 0 && same(png(clip->image()), green));
    s.write("loop");
    CHECK(waitFor([&] { return clip->text() == "loop"; }));
    writes = 0;
    spin(2200);
    s.write("loop");
    spin(300);
    CHECK(writes == 0 && clip->text() == "loop");

    std::cout << "== 中间本机复制过文件（文件不同步）：对方再推同样的内容，照写" << std::endl;
    const auto copyFile = [&] {
      auto *files = new QMimeData;
      files->setUrls({QUrl::fromLocalFile(dir.filePath("note.docx"))});
      clip->setMimeData(files);
    };
    copyFile();
    s.write("loop");
    CHECK(waitFor([&] { return clip->text() == "loop"; }) && !clip->mimeData()->hasUrls());
    s.writeImage(png(green));
    CHECK(waitFor([&] { return clip->image().size() == green.size(); }));
    copyFile();
    s.writeImage(png(green));
    CHECK(waitFor([&] { return same(png(clip->image()), green); }) && !clip->mimeData()->hasUrls());
    spin(300);
    CHECK(pushed.size() == 4);
    QObject::disconnect(counting);

    std::cout << "== 过了一会儿又复制同样的内容：是用户又复制了一次，照推" << std::endl;
    clip->setText("again");
    CHECK(waitFor([&] { return pushed.size() == 5; }));
    clip->setText("again");
    spin(300);
    CHECK(pushed.size() == 5);
    spin(2000);
    clip->setText("again");
    CHECK(waitFor([&] { return pushed.size() == 6; }));

    std::cout << "== 复制一个图片文件：推图片本身；别的文件、几个文件不推" << std::endl;
    const QString file = dir.filePath(QStringLiteral("截图.png"));
    blue.save(file);
    auto *one = new QMimeData;
    one->setUrls({QUrl::fromLocalFile(file)});
    one->setText(file);
    clip->setMimeData(one);
    CHECK(waitFor([&] { return pushed.size() == 7; }) && same(pushed.last().image(), blue) && pushed.last().text().isEmpty());
    auto *two = new QMimeData;
    two->setUrls({QUrl::fromLocalFile(file), QUrl::fromLocalFile(file)});
    clip->setMimeData(two);
    auto *doc = new QMimeData;
    doc->setUrls({QUrl::fromLocalFile(dir.filePath("a.docx"))});
    clip->setMimeData(doc);
    spin(500);
    CHECK(pushed.size() == 7);

    std::cout << "== 图片附一段空白文字的算图片；表格（文字和图片都有）算文字" << std::endl;
    auto *blank = new QMimeData;
    blank->setImageData(green);
    blank->setText(" \n");
    clip->setMimeData(blank);
    CHECK(waitFor([&] { return pushed.size() == 8; }) && same(pushed.last().image(), green));
    auto *cells = new QMimeData;
    cells->setImageData(red);
    cells->setText("1\t2");
    clip->setMimeData(cells);
    CHECK(waitFor([&] { return pushed.size() == 9; }) && pushed.last().text() == "1\t2" && pushed.last().image().isEmpty());

    std::cout << "== 4K 图片：压到 1.5 MB 以内，压的时候不占主线程" << std::endl;
    QImage noise(3840, 2160, QImage::Format_RGB32);
    quint32 seed = 1;
    for (int y = 0; y < noise.height(); ++y) {
      auto *line = reinterpret_cast<quint32 *>(noise.scanLine(y));
      for (int x = 0; x < noise.width(); ++x) {
        seed = seed * 1664525 + 1013904223;
        line[x] = 0xff000000 | (x / 15) << 16 | (y / 9) << 8 | (seed >> 27);
      }
    }
    clip->setImage(noise);
    qint64 worst = 0;
    QElapsedTimer all, gap;
    all.start();
    gap.start();
    while (pushed.size() < 10 && all.elapsed() < 15000) {
      QCoreApplication::processEvents(QEventLoop::AllEvents);
      worst = std::max(worst, gap.restart());
    }
    std::cout << "     共 " << all.elapsed() << " 毫秒，主线程最久停 " << worst << " 毫秒，" << (pushed.last().image().size() >> 10) << " KB" << std::endl;
    CHECK(pushed.size() == 10 && pushed.last().image().size() <= 1536 * 1024 && worst < 100);

    s.setRequestId({});
    clip->setText("after");
    spin(300);
    CHECK(pushed.size() == 10);
  }

  {
    std::cout << "== Mac：系统不通知，自己看计数；会话开始前复制的不推，自己写的不推回去" << std::endl;
    pushed.clear();
    int count = 7;
    ClipboardSync s;
    s.setChangeCounter([&] { return count; });
    clip->blockSignals(true);  // Qt 在 Mac 上：程序不在前台时没有 dataChanged
    clip->setText("old");
    s.setRequestId("r2");
    spin(700);
    CHECK(pushed.isEmpty());
    clip->setText("copied in background");
    ++count;
    CHECK(waitFor([&] { return pushed.size() == 1; }, 1500) && pushed.last().text() == "copied in background");
    clip->setImage(picture(Qt::cyan));
    ++count;
    CHECK(waitFor([&] { return pushed.size() == 2; }, 2000) && same(pushed.last().image(), picture(Qt::cyan)));
    spin(700);
    CHECK(pushed.size() == 2);

    std::cout << "== 剪贴板刚清空、内容还没放好：过一会儿再读" << std::endl;
    clip->clear();
    ++count;
    spin(700);
    clip->setText("late");
    CHECK(waitFor([&] { return pushed.size() == 3; }, 2000) && pushed.last().text() == "late");
    s.setRequestId({});
    clip->setText("after");
    ++count;
    spin(700);
    CHECK(pushed.size() == 3);
    clip->blockSignals(false);
  }

  {
    std::cout << "== 别的远程软件（UU 远程）放进剪贴板的：不读、不推；它走了照常（bugfix.md 2026-12-30）" << std::endl;
    pushed.clear();
    bool remote = true;
    int reads = 0;
    setClipboardOwnerProbe([&] { return remote; });
    ClipboardWatch watch;  // 主窗口认邀请链接的那一个
    QString seen;
    QObject::connect(&watch, &ClipboardWatch::textChanged, [&] { seen = watch.text(); });
    ClipboardSync s;
    s.setChangeCounter({});
    s.setRequestId("r3");
    clip->setMimeData(new LazyData(&reads));
    s.pushCurrent();
    spin(500);
    CHECK(reads == 0 && pushed.isEmpty() && seen.isEmpty());
    remote = false;
    clip->setMimeData(new LazyData(&reads));  // 同样的数据，换成普通程序放的：要读、要推，证明上面不是因为没触发
    CHECK(waitFor([&] { return pushed.size() == 1; }) && reads > 0 && seen == "from remote tool");
    // 对方推来的照写；刚写完就被远程软件接手，不读回来核对，也不反复重写
    int writes = 0;
    QObject::connect(clip, &QClipboard::dataChanged, &watch, [&] { ++writes; });
    remote = true;
    s.write("from peer");
    spin(1000);
    CHECK(writes == 1 && pushed.size() == 1);
    s.setRequestId({});
    setClipboardOwnerProbe({});
    CHECK(isRemoteToolExe("D:/UUYC/GameViewer/bin/GameViewer.exe") && isRemoteToolExe("ToDesk.exe") && isRemoteToolExe("rustdesk.exe"));
    CHECK(!isRemoteToolExe("C:/Windows/System32/mstsc.exe") && !isRemoteToolExe("EXCEL.EXE") && !isRemoteToolExe("meridiandesk.exe"));
    std::cout << "     现在系统剪贴板的内容是别的远程软件放的：" << (clipboardFromRemoteTool() ? "是" : "不是") << std::endl;
  }

  std::cout << (failures ? "FAIL " : "PASS ") << failures << std::endl;
  return failures ? 1 : 0;
}
