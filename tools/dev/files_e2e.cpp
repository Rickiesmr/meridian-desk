// T-R047-3：真的 FileTransfer（面板 + 传输列表）经两台真实组网服务，对着真的后台模式传文件。由 files_e2e.py 起好环境后运行：
//   files_e2e <请求编号> <目录>，MERIDIANDESK_IPC 是控制端的本机接口。目录里 local、remote 两边的文件由 Python 备好，传完由它逐个比对散列。
// 要杀后台模式、改源文件时打印“@动作”，等标准输入来一行再往下走。
#define SDL_MAIN_HANDLED
#include <iostream>
#include <string>

#include <QAtomicInt>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QTimer>

#include "files/filetransfer.h"

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << std::endl;
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  template<class F>
  bool until(F f, int ms) {
    QElapsedTimer t;
    t.start();
    while (!f()) {
      if (t.elapsed() > ms) {
        return false;
      }
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return true;
  }
  void spin(int ms) {
    until([] { return false; }, ms);
  }

  /// 让 Python 做一件事，做完再回来
  void outside(const char *what) {
    std::cout << "@" << what << std::endl;
    std::string line;
    std::getline(std::cin, line);
  }

  bool open(FilePane *pane, const QString &path) {
    pane->open(path);
    return until([&] { return !pane->loading(); }, 10000) && pane->error().isEmpty() && pane->path() == path;
  }
  /// 只选这几个名字
  void select(FilePane *pane, const QStringList &names) {
    pane->selectAll(false);
    for (int i = 0; i < pane->count(); ++i) {
      if (names.contains(pane->data(pane->index(i), FilePane::Name).toString())) {
        pane->toggle(i);
      }
    }
  }
  QString cell(TransferQueue *q, int row, int role) { return q->data(q->index(row), role).toString(); }
  double progress(TransferQueue *q, int row) { return q->data(q->index(row), TransferQueue::Progress).toDouble(); }
}  // namespace

int main(int argc, char **argv) {
  QGuiApplication app(argc, argv);
  const QString rid = argv[1], dir = QDir::fromNativeSeparators(QString::fromLocal8Bit(argv[2]));
  FileTransfer t;
  auto *q = t.queue();
  t.setRequestId(rid);

  // 打开窗口：两边都从“此电脑”开始
  t.opened();
  CHECK(until([&] { return t.local()->count() > 0 && t.remote()->count() > 0; }, 10000));
  CHECK(t.remote()->places().size() == t.remote()->count() + 1);
  CHECK(!t.remote()->canUp());

  CHECK(open(t.local(), dir + "/local"));
  CHECK(open(t.remote(), dir + "/remote"));
  t.remote()->makeDir("收");
  CHECK(until([&] { return t.remote()->count() == 5; }, 5000));
  t.remote()->open(dir + "/没有");
  CHECK(until([&] { return !t.remote()->error().isEmpty(); }, 5000));
  CHECK(t.remote()->path() == dir + "/remote");  // 打不开时留在原来的地方
  CHECK(open(t.remote(), dir + "/remote/收"));

  // 发送：大文件、带空文件夹和几百个小文件的文件夹、空文件
  select(t.local(), {"大.bin", "资料", "空.txt"});
  CHECK(t.local()->selectedCount() == 3);
  QElapsedTimer clock;
  clock.start();
  t.send();
  CHECK(t.local()->selectedCount() == 0);
  CHECK(q->count() == 3 && q->unfinished() == 3);
  CHECK(until([&] { return q->unfinished() == 0; }, 60000));
  std::cout << "     发送用了 " << clock.elapsed() << " 毫秒" << std::endl;
  for (int i = 0; i < 3; ++i) {
    CHECK(cell(q, i, TransferQueue::State) == "done");
  }
  CHECK(until([&] { return t.remote()->count() == 3; }, 5000));  // 正看着的文件夹自己刷新

  // 刷新只动变了的行：点过的那行跟着文件走，Shift 连选不会从第一行算起
  {
    int resets = 0;
    const auto c = QObject::connect(t.remote(), &QAbstractItemModel::modelReset, [&] { ++resets; });
    const auto name = [&](int row) { return t.remote()->data(t.remote()->index(row), FilePane::Name).toString(); };
    const QString last = name(2);
    t.remote()->pick(2, false);
    QDir().mkpath(dir + "/remote/收/0 排最前");
    t.remote()->refresh();
    CHECK(until([&] { return t.remote()->count() == 4; }, 5000));
    CHECK(resets == 0 && name(0) == "0 排最前" && name(3) == last && t.remote()->anchorRow() == 3 && t.remote()->selectedCount() == 1);
    QDir().rmdir(dir + "/remote/收/0 排最前");
    t.remote()->sortBy("name");  // 倒过来排
    CHECK(name(t.remote()->anchorRow()) == last);
    t.remote()->sortBy("name");
    t.remote()->refresh();
    CHECK(until([&] { return t.remote()->count() == 3; }, 5000));
    CHECK(name(2) == last && resets == 2);
    QObject::disconnect(c);
    // 正往里走时又有文件传完：不能把刚点的这一次顶掉
    t.remote()->open(dir + "/remote/收/资料");
    t.remote()->landed();
    CHECK(until([&] { return !t.remote()->loading(); }, 5000) && t.remote()->path() == dir + "/remote/收/资料");
    t.remote()->back();
    CHECK(until([&] { return t.remote()->path() == dir + "/remote/收"; }, 5000));
  }

  // 接收：反过来
  CHECK(open(t.local(), dir + "/back"));
  t.remote()->selectAll(true);
  t.fetch();
  CHECK(until([&] { return q->unfinished() == 0; }, 60000));
  CHECK(q->count() == 6);
  q->clearFinished();
  CHECK(q->count() == 0);

  // 暂停就不动，继续接着传
  CHECK(open(t.local(), dir + "/local"));
  CHECK(open(t.remote(), dir + "/remote/停"));
  select(t.local(), {"大.bin"});
  t.send();
  CHECK(until([&] { return progress(q, 0) > 0.05; }, 10000));
  q->pauseAll();
  spin(600);  // 在路上的收完
  const double at = progress(q, 0);
  spin(500);
  CHECK(at < 1 && progress(q, 0) == at);
  CHECK(cell(q, 0, TransferQueue::State) == "paused" && q->unfinished() == 1);
  q->resumeAll();
  CHECK(until([&] { return q->unfinished() == 0; }, 60000));
  CHECK(cell(q, 0, TransferQueue::State) == "done");
  q->clearFinished();

  // 传到一半对方断网（重连宽限 60 秒内回来）：自己接上，结果还是对的
  CHECK(open(t.remote(), dir + "/remote/断"));
  select(t.local(), {"大.bin", "资料"});
  t.send();
  CHECK(until([&] { return progress(q, 0) > 0.05; }, 10000));
  outside("network-down");
  CHECK(until([&] { return !cell(q, 0, TransferQueue::StateText).isEmpty() && q->unfinished() > 0; }, 1000));
  spin(qMax(3000, qEnvironmentVariableIntValue("DOWN_MS")));  // DOWN_MS=50000：断到快满 60 秒才回来
  std::cout << "     断网时写着：" << cell(q, 0, TransferQueue::StateText).toStdString() << std::endl;
  outside("network-up");
  CHECK(until([&] { return q->unfinished() == 0; }, 60000));
  CHECK(cell(q, 0, TransferQueue::State) == "done" && cell(q, 1, TransferQueue::State) == "done");
  q->clearFinished();

  // 取消：对面的半截删掉
  CHECK(open(t.remote(), dir + "/remote/消"));
  select(t.local(), {"大.bin"});
  t.send();
  CHECK(until([&] { return progress(q, 0) > 0.05; }, 10000));
  q->cancelAll();
  CHECK(q->count() == 0);
  spin(1000);
  CHECK(QDir(dir + "/remote/消").entryList(QDir::Files | QDir::Hidden).isEmpty());
  // 断着网取消：连回来以后对面的半截也要删掉
  select(t.local(), {"大.bin"});
  t.send();
  CHECK(until([&] { return progress(q, 0) > 0.05; }, 10000));
  outside("network-down");
  spin(1000);
  q->cancelAll();
  spin(1000);
  outside("network-up");
  CHECK(until([&] { return QDir(dir + "/remote/消").entryList(QDir::Files | QDir::Hidden).isEmpty(); }, 30000));

  // 传到一半源文件被改了：停下说明，不留半新半旧的
  select(t.local(), {"会变.bin"});
  t.send();
  CHECK(until([&] { return progress(q, 0) > 0.05; }, 10000));
  q->pauseAll();
  spin(500);
  outside("change-source");
  q->resumeAll();
  CHECK(until([&] { return cell(q, 0, TransferQueue::State) == "failed"; }, 10000));
  std::cout << "     源文件被改时写着：" << cell(q, 0, TransferQueue::StateText).toStdString() << std::endl;
  spin(500);
  CHECK(QDir(dir + "/remote/消").entryList(QDir::Files | QDir::Hidden).isEmpty());
  q->resumeAll();  // 重试：传的是改过的
  CHECK(until([&] { return cell(q, 0, TransferQueue::State) == "done"; }, 30000));

  // 会话结束：对面的半截由它自己删，窗口清空
  CHECK(open(t.remote(), dir + "/remote/完"));
  select(t.local(), {"大.bin"});
  t.send();
  CHECK(until([&] { return progress(q, 1) > 0.05; }, 10000));
  outside("end-session");
  t.setRequestId({});
  CHECK(q->count() == 0 && t.remote()->count() == 0);
  CHECK(until([&] { return QDir(dir + "/remote/完").entryList(QDir::Files | QDir::Hidden).isEmpty(); }, 10000));
  spin(300);

  std::cout << (failures ? "FAILED " : "PASS ") << failures << std::endl;
  return failures ? 1 : 0;
}
