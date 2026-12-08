// 实验 E10：QtGrpc 的 unix:// 通道底层是 QLocalSocket——Win 上是命名管道，Mac 上是 Unix 套接字。
// 参数是通道地址，例如 unix://onedesk-e10（Win 上连 \.\pipe\onedesk-e10）。依次做一元调用和服务端流，打印结果。
#include <QCoreApplication>
#include <QGrpcHttp2Channel>
#include <QTimer>
#include <iostream>

#include "ipc_client.grpc.qpb.h"

using namespace onedesk::ipc::v1;

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  if (argc < 2) {
    std::cerr << "usage: e10qt <url>\n";
    return 2;
  }
  Onedesk::Client client;
  client.attachChannel(std::make_shared<QGrpcHttp2Channel>(QUrl(QString::fromLocal8Bit(argv[1]))));
  QTimer::singleShot(10000, &app, [] { std::cout << "TIMEOUT" << std::endl; QCoreApplication::exit(1); });

  std::unique_ptr<QGrpcCallReply> call = client.GetSettings(Empty());
  QObject::connect(call.get(), &QGrpcCallReply::finished, &app, [&](const QGrpcStatus &st) {
    auto s = call->read<Settings>();
    std::cout << "GetSettings: " << (st.isOk() ? "OK" : "FAIL") << " " << st.message().toStdString()
              << " allow_control=" << (s ? s->allowControl() : -1) << std::endl;
    if (!st.isOk()) { QCoreApplication::exit(1); return; }
    auto stream = client.WatchAccount(Empty()).release();
    auto n = std::make_shared<int>(0);
    QObject::connect(stream, &QGrpcServerStream::messageReceived, &app, [stream, n] {
      if (auto a = stream->read<Account>()) { std::cout << "WatchAccount: " << a->displayName().toStdString() << std::endl; ++*n; }
    });
    QObject::connect(stream, &QGrpcServerStream::finished, &app, [n](const QGrpcStatus &st) {
      std::cout << "WatchAccount 结束: " << (st.isOk() ? "OK" : "FAIL") << " 收到 " << *n << " 条" << std::endl;
      QCoreApplication::exit(st.isOk() && *n == 3 ? 0 : 1);
    });
  });
  return app.exec();
}
