// 文件传输窗口在一台电脑磁盘上做的事（R-047）：列文件夹、新建文件夹、按段读、按段写。
// 被控端的后台模式（agent/fileserver）和控制端窗口的“本机”那一半（files/filebackend）用的是同一份，两边规则不会走样。
// 只按 ipc.proto 的 FileCall 做事、回 FileReply，不碰网络和界面；自己不加锁，由用的人固定在一个工作线程里调
// （网络盘、机械盘一卡几秒，放在主线程会卡住串流的键盘鼠标）。
//
// 传来的路径和名字都不可信：路径必须是绝对路径，不许网络路径（\\服务器\…：光是去连就会把 Windows 登录凭据的散列交出去）
// 和设备路径；写文件时名字逐层清洗，不许 ".."，也不穿过里面的符号链接、联接，所以永远落在选中的文件夹里。
// 写的时候先写成旁边的 .mdpart，写完核对大小才改成正式名字；重名改成“名字 (1)”，不覆盖原来的文件。
#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <memory>

#include "ipc.qpb.h"

class QFile;

namespace meridiandesk::app {

  namespace pb = meridiandesk::ipc::v1;

  /// 一个传输用的磁盘；析构时删掉没写完的半截文件。
  class FileStore {
  public:
    /// 不碰磁盘，第一次操作才碰
    FileStore();
    ~FileStore();

    /// 做一次操作，返回结果（call_id 照填）。同一个操作再来一遍结果一样：断线后控制端会照原样重发
    pb::FileReply handle(const pb::FileCall &call);

    /// 把一层名字改成这台电脑存得下的：换掉不许用的字符、去掉结尾的点和空格、避开 CON、NUL 这类保留名。
    /// 空的和 "."、".." 返回空，调用方不收
    static QString safeName(const QString &name);

  private:
    /// 一个正在写的文件
    struct Part {
      std::unique_ptr<QFile> file;
      QString path;  ///< 想要的正式路径；写完时被占了再改名
      qint64 size = 0;
    };

    /// 列一个文件夹
    void list(const QString &path, pb::FileReply &out) const;
    /// 删掉这个文件夹里很久没动的半截文件：上次程序被强行结束时留下的，窗口里又不列，用户看不到
    void sweep(const QString &folder);
    /// “此电脑”：常用文件夹和磁盘
    void places(pb::FileReply &out) const;
    /// 新建文件夹
    void makeDir(const pb::FileMakeDir &q, pb::FileReply &out) const;
    /// 读一段
    void read(const pb::FileRead &q, pb::FileReply &out) const;
    /// 开始写一个文件：查空间、建半截文件
    void writeBegin(const pb::FileWriteBegin &q, pb::FileReply &out);
    /// 写一段
    void write(const pb::FileWrite &q, pb::FileReply &out);
    /// 核对大小，改成正式名字
    void writeEnd(const pb::FileWriteEnd &q, pb::FileReply &out);
    /// 不写了，删掉半截
    void abort(const QString &id);
    /// 全部不写了
    void abortAll();

    QHash<QString, std::shared_ptr<Part>> m_parts;  // 传输编号 → 正在写的
    QSet<QString> m_swept;  // 这次运行里清过半截文件的文件夹
    QHash<QString, QString> m_done;  // 传输编号 → 写到了哪：最后一步的回复路上丢了，重发时照样回成功
  };

}  // namespace meridiandesk::app
