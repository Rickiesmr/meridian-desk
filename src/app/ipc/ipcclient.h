// 主界面和组网服务之间的本机接口客户端（ipc.MeridianDesk，契约 src/protocol/ipc.proto）。
// docs/standards/frontend.md：视图模型只经这里调组网服务，不自己拼请求。传输用 QtGrpc（实验 E10：
// gRPC C++ 在 Windows 上连不了命名管道，QtGrpc 的 unix:// 底层是 QLocalSocket，Win 命名管道、Mac Unix 套接字都能连）。
#pragma once

#include <QGrpcCallReply>
#include <QObject>
#include <QString>

#include <memory>

#include "ipc_client.grpc.qpb.h"

namespace meridiandesk::app {

  namespace pb = meridiandesk::ipc::v1;

  /// 本机接口地址。环境变量 MERIDIANDESK_IPC 优先（测试构建监听回环端口，地址写在数据目录的 ipc.addr，
  /// 可写成 127.0.0.1:端口），否则 Win 命名管道 \\.\pipe\meridiandesk、Mac /var/run/meridiandesk.sock（ipc.proto 文件头）。
  QString ipcUrl();

  /// 整个进程共用的客户端：一条 HTTP/2 连接，流和一元调用复用。只在主线程用。
  pb::MeridianDesk::Client &ipc();

  /// 给共用客户端换一条新连接。组网服务重启后旧连接上的订阅可能再也到不了服务（2026-12-11），订阅断开时调。
  void resetIpcChannel();

  /// 一元调用结束时在 ctx 所在线程调 f(reply, status)，然后释放 reply；ctx 先销毁则不调。
  /// lambda 不能持有 reply 自己的 shared_ptr（循环引用会永不释放，推流进程那边踩过，见 src/host/meridiandesk_host.cpp）。
  template<class F>
  void whenDone(std::unique_ptr<QGrpcCallReply> r, QObject *ctx, F f) {
    auto *reply = r.release();
    reply->setParent(ctx);
    QObject::connect(reply, &QGrpcCallReply::finished, ctx, [reply, f](const QGrpcStatus &status) {
      f(reply, status);  // 先回调再释放：回调里还要读 reply
      reply->deleteLater();
    });
  }

  /// 错误码（src/protocol/errors.md「错误码」）对应的界面文字；detail 填进文字里的 {}。不认识的码按 INTERNAL 显示。
  QString codeText(const QString &code, const QString &detail = {});

  /// 文件大小的界面写法：按 1024 进位，单位 B / KB / MB / GB，KB 以上留一位小数（如“184.8 KB”“3.0 MB”）。
  /// 不用 QLocale::formattedDataSize：它的传统格式写成小写的“kB”，用户 2026-12-11 指出看着别扭（R-035）。
  QString sizeText(qint64 bytes);

}  // namespace meridiandesk::app
