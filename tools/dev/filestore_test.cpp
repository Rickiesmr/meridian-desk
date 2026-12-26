// T-R047-2：FileStore 在真磁盘上的规则（src/app/files/filestore.h）。对方发来的路径和名字都不可信，所以重点是拦得住：
// 网络路径、设备路径、相对路径、“..”、保留名；写到一半的不留半截，重名不覆盖，断线重发不出错。
// 由 tools/dev/filestore_test.py 编译，和已经编好的主界面目标文件链接。只在临时目录里读写。
#define SDL_MAIN_HANDLED
#include <iostream>

#include <QAtomicInt>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

#include "files/filestore.h"

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << "\n";
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  FileStore *store;

  pb::FileReply list(const QString &path) {
    pb::FileCall c;
    pb::FileList q;
    q.setPath(path);
    c.setList(q);
    return store->handle(c);
  }
  pb::FileReply makeDir(const QString &parent, const QString &name) {
    pb::FileCall c;
    pb::FileMakeDir q;
    q.setParent(parent);
    q.setName(name);
    c.setMakeDir(q);
    return store->handle(c);
  }
  pb::FileReply read(const QString &path, qint64 offset, int length) {
    pb::FileCall c;
    pb::FileRead q;
    q.setPath(path);
    q.setOffset(offset);
    q.setLength(length);
    c.setRead(q);
    return store->handle(c);
  }
  pb::FileReply begin(const QString &id, const QString &dir, const QString &name, quint64 size) {
    pb::FileCall c;
    pb::FileWriteBegin q;
    q.setTransferId(id);
    q.setDir(dir);
    q.setName(name);
    q.setSize(size);
    c.setWriteBegin(q);
    return store->handle(c);
  }
  pb::FileReply write(const QString &id, qint64 offset, const QByteArray &data) {
    pb::FileCall c;
    pb::FileWrite q;
    q.setTransferId(id);
    q.setOffset(offset);
    q.setData(data);
    c.setWrite(q);
    return store->handle(c);
  }
  pb::FileReply end(const QString &id, qint64 modified = 0) {
    pb::FileCall c;
    pb::FileWriteEnd q;
    q.setTransferId(id);
    q.setModifiedMs(modified);
    c.setWriteEnd(q);
    return store->handle(c);
  }
  void put(const QString &path, const QByteArray &data) {
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
      f.write(data);
    }
  }
  QByteArray get(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<没有>");
  }
  QStringList names(const pb::FileReply &r) {
    QStringList out;
    for (const auto &e : r.entries()) {
      out << e.name();
    }
    out.sort();
    return out;
  }
  int leftovers(const QString &dir) { return int(QDir(dir).entryList({"*.mdpart"}, QDir::AllEntries | QDir::Hidden).size()); }

  void paths(const QString &d) {
    put(d + "/报价单.pdf", "abc");
    QDir(d).mkdir("子文件夹");
    put(d + "/~x.mdpart", "半截");
    // 上次被强行结束时留下的：放久了的删掉，刚写的（可能是别的进程正在写）不动
    QDir().mkpath(d + "/清");
    const QString stale = d + "/清/~11111111-2222-3333-4444-555555555555.mdpart", fresh = d + "/清/~11111111-2222-3333-4444-666666666666.mdpart";
    put(stale, "旧");
    put(fresh, "新");
    if (QFile f(stale); f.open(QIODevice::ReadWrite)) {
      f.setFileTime(QDateTime::currentDateTime().addDays(-3), QFileDevice::FileModificationTime);
    }
    CHECK(begin("sweep", d + "/清", "a.txt", 0).code().isEmpty() && end("sweep").code().isEmpty());
    CHECK(!QFile::exists(stale) && QFile::exists(fresh));
    QDir(d + "/清").removeRecursively();
#ifdef Q_OS_WIN
    QProcess::execute("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(d + "/绕圈"), QDir::toNativeSeparators(d)});
    CHECK(QFileInfo(d + "/绕圈").isJunction());
    // 目标文件夹里已经有同名的联接：不能顺着它写到外面去
    const QString outside = d + "-外面";
    QDir().mkpath(outside);
    QProcess::execute("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(d + "/Application Data"), QDir::toNativeSeparators(outside)});
    CHECK(makeDir(d, "Application Data").code() == "NAME_TAKEN");
    CHECK(makeDir(d, "Application Data/Startup").code() == "NAME_TAKEN");
    CHECK(begin("link", d, "Application Data/坏.exe", 1).code() == "NAME_TAKEN");
    CHECK(QDir(outside).isEmpty());
    QDir().rmdir(d + "/Application Data");  // 只删联接本身
    QDir().rmdir(outside);
    CHECK(FileStore::safeName("COM¹.txt") == "_COM¹.txt" && FileStore::safeName("CON .txt") == "_CON .txt");
    CHECK(read("//服务器/共享/a.txt", 0, 10).code() == "NETWORK_PATH");
    CHECK(list("//服务器/共享").code() == "PATH_GONE");
    CHECK(list("\\\\127.0.0.1\\c$").code() == "PATH_GONE");
    CHECK(list("\\\\?\\UNC\\127.0.0.1\\c$").code() == "PATH_GONE");
    CHECK(list("\\\\.\\C:\\").code() == "PATH_GONE");
    CHECK(read(d + "/报价单.pdf:Zone.Identifier", 0, 10).code() == "PATH_GONE");
    CHECK(begin("ads", d, "a.txt:藏起来", 0).code().isEmpty());
    CHECK(end("ads").path() == d + "/a.txt_藏起来");
    QFile::remove(d + "/a.txt_藏起来");
#endif
    CHECK(names(list(d)) == QStringList({"子文件夹", "报价单.pdf"}));
    CHECK(list(d).parent() == QFileInfo(d).path());
    CHECK(list("相对/路径").code() == "PATH_GONE");
    CHECK(list("../..").code() == "PATH_GONE");
    CHECK(list(d + "/没有").code() == "PATH_GONE");
    CHECK(read(d, 0, 10).code() == "PATH_GONE");
    CHECK(read(d + "/报价单.pdf", 1, 100).data() == "bc");
    CHECK(read(d + "/报价单.pdf", 0, 0).size() == 3);
    CHECK(read(d + "/报价单.pdf", 99, 10).code().isEmpty());
    const auto home = list({});
    CHECK(home.code().isEmpty() && home.path().isEmpty());
    bool drive = false, folder = false;
    for (const auto &e : home.entries()) {
      drive |= e.kind() == "drive";
      folder |= e.kind() == "downloads";
      CHECK(QFileInfo(e.path()).isDir());
    }
    CHECK(drive && folder);
  }

  void names() {
    CHECK(FileStore::safeName("..").isEmpty());
    CHECK(FileStore::safeName(" . ").isEmpty());
    CHECK(FileStore::safeName("a/b\\c:d*?\"<>|") == "a_b_c_d______");
    CHECK(FileStore::safeName("CON.txt") == "_CON.txt");
    CHECK(FileStore::safeName("nul") == "_nul");
    CHECK(FileStore::safeName("报告. .") == "报告");
    const QString longName = FileStore::safeName(QString(300, QChar(0x62a5)) + ".xlsx");
    CHECK(longName.toUtf8().size() <= 200 && longName.endsWith(".xlsx"));
  }

  void folders(const QString &d) {
    CHECK(makeDir(d, "新建/里面").path() == d + "/新建/里面");
    CHECK(makeDir(d, "新建/里面").code().isEmpty());  // 重发的
    CHECK(makeDir(d, "../逃出去").code() == "BAD_NAME");
    CHECK(!QFileInfo::exists(QFileInfo(d).path() + "/逃出去"));
    CHECK(makeDir(d, "报价单.pdf").code() == "NAME_TAKEN");
    CHECK(makeDir(d + "/没有", "x").code() == "PATH_GONE");
  }

  void writing(const QString &d) {
    const qint64 when = QDateTime(QDate(2024, 5, 6), QTime(7, 8, 9)).toMSecsSinceEpoch();
    CHECK(begin("t1", d, "报价单.pdf", 6).code().isEmpty());
    CHECK(write("t1", 3, "def").code().isEmpty());  // 后一段先到
    CHECK(begin("t1", d, "报价单.pdf", 6).code().isEmpty());  // 重发的不会清空
    CHECK(write("t1", 0, "ABC").code().isEmpty());
    const QString first = end("t1", when).path();
    CHECK(get(d + "/报价单.pdf") == "abc");  // 原来的没动
    CHECK(get(d + "/报价单 (1).pdf") == "ABCdef");
    CHECK(end("t1", when).path() == first);  // 重发最后一步
    CHECK(QFileInfo(d + "/报价单 (1).pdf").lastModified().toMSecsSinceEpoch() == when);
    CHECK(write("t1", 0, "zzz").code().isEmpty());  // 晚到的重发，不能再改
    CHECK(get(d + "/报价单 (1).pdf") == "ABCdef");

    CHECK(begin("t2", d, "文件夹/深/空.txt", 0).code().isEmpty());
    CHECK(end("t2").path() == d + "/文件夹/深/空.txt");
    CHECK(begin("t3", d, "a/../../逃.txt", 1).code() == "BAD_NAME");
    CHECK(begin("t4", d, "x", quint64(1) << 60).code() == "DISK_FULL");
    CHECK(begin("t5", d, "y", 2).code().isEmpty());
    CHECK(write("t5", 1, "zz").code() == "TRANSFER_LOST");  // 超出说好的大小
    CHECK(write("t5", quint64(-1), "z").code() == "TRANSFER_LOST");
    CHECK(end("t5").code() == "TRANSFER_LOST");  // 没写够
    CHECK(write("没见过", 0, "z").code() == "TRANSFER_LOST");
    pb::FileCall stop;
    pb::FileAbort a;
    a.setTransferId("t5");
    stop.setAbort(a);
    store->handle(stop);
    CHECK(!QFileInfo::exists(d + "/y"));

    CHECK(begin("t6", d + "/子文件夹", "z", 2).code().isEmpty());
    CHECK(leftovers(d + "/子文件夹") == 1);
    pb::FileCall over;
    over.setSessionEnded(true);
    store->handle(over);
    CHECK(leftovers(d + "/子文件夹") == 0);
  }
}  // namespace

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  QTemporaryDir tmp;
  const QString d = QFileInfo(tmp.path()).canonicalFilePath();
  store = new FileStore;
  paths(d);
  names();
  folders(d);
  writing(d);
  begin("last", d + "/子文件夹", "q", 5);
  delete store;
  CHECK(leftovers(d + "/子文件夹") == 0);  // 后台模式退出也不留半截
#ifdef Q_OS_WIN
  QDir().rmdir(d + "/绕圈");  // 先拆掉联接，免得清临时目录时顺着它走
#endif
  std::cout << (failures ? "FAILED " : "PASS ") << failures << "\n";
  return failures ? 1 : 0;
}
