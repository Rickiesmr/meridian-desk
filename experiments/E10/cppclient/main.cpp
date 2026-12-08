// 实验 E10：推流进程那一侧（Sunshine 分叉，MSYS2 MinGW + gRPC C++）能不能连上组网服务的本机通道。
// 参数是 gRPC 目标地址，例如 unix:C:/Users/x/AppData/Local/Temp/onedesk-e10.sock。
// 依次做一元调用 GetSettings 和服务端流 WatchAccount，打印结果；失败时打印 gRPC 状态。
#include <grpcpp/grpcpp.h>

#include <iostream>

#include "ipc.grpc.pb.h"

int main(int argc, char **argv) {
  if (argc < 2) {
    std::cerr << "用法: cppclient <target>\n";
    return 2;
  }
  auto ch = grpc::CreateChannel(argv[1], grpc::InsecureChannelCredentials());
  auto stub = onedesk::ipc::v1::Onedesk::NewStub(ch);
  {
    grpc::ClientContext ctx;
    ctx.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(5));
    onedesk::ipc::v1::Empty req;
    onedesk::ipc::v1::Settings rep;
    auto st = stub->GetSettings(&ctx, req, &rep);
    std::cout << "GetSettings: " << (st.ok() ? "OK" : "FAIL") << " code=" << st.error_code() << " msg=" << st.error_message()
              << " allow_control=" << rep.allow_control() << std::endl;
    if (!st.ok()) return 1;
  }
  grpc::ClientContext ctx;
  onedesk::ipc::v1::Empty req;
  auto r = stub->WatchAccount(&ctx, req);
  onedesk::ipc::v1::Account a;
  int n = 0;
  while (r->Read(&a)) {
    std::cout << "WatchAccount: " << a.display_name() << std::endl;
    ++n;
  }
  auto st = r->Finish();
  std::cout << "WatchAccount 结束: " << (st.ok() ? "OK" : "FAIL") << " 收到 " << n << " 条" << std::endl;
  return st.ok() && n == 3 ? 0 : 1;
}
