// 推流进程自己的代码，在真屏幕、真编码器上核对两件只有它知道的事（由 sunshine_live_test.py 编译、运行和判断）：
//   displays  本进程正占着桌面复制（探测编码器时就是这样）时，列出来的屏幕要和平时一样（R-044）
//   flags     RTSP 的 DESCRIBE 里报没报“改码率要重建编码器”，和这次选中的编码器对不对得上（R-045）
// 不截图、不改显示设置、不开窗口；flags 只在 127.0.0.1 上听几秒，端口和装着的那份错开。
//
// 用法：sunshine_live_test displays <日志文件>
//       sunshine_live_test flags <编码器名，auto 为自动挑> <端口基数> <日志文件>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

#include <boost/asio.hpp>
#include <d3d11.h>
#include <dxgi1_2.h>

#include "src/config.h"
#include "src/globals.h"
#include "src/logging.h"
#include "src/platform/common.h"
#include "src/rtsp.h"
#include "src/video.h"

using namespace std::literals;

namespace {
  void print_displays(const char *when) {
    std::string line = when;
    for (const auto &name : platf::display_names(platf::mem_type_e::dxgi)) {  // 列的时候会写日志，也到标准输出，所以列完再打
      line += " " + name;
    }
    std::puts(line.c_str());
  }

  /// 占住第一块能占的屏幕，到进程退出都不放。
  bool hold_desktop_duplication() {
    IDXGIFactory1 *factory;
    IDXGIAdapter1 *adapter;
    IDXGIOutput *output;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
      return false;
    }
    for (UINT a = 0; factory->EnumAdapters1(a, &adapter) == S_OK; ++a) {
      ID3D11Device *device;
      if (FAILED(D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr))) {
        continue;
      }
      for (UINT o = 0; adapter->EnumOutputs(o, &output) == S_OK; ++o) {
        IDXGIOutput1 *output1;
        IDXGIOutputDuplication *held;
        if (SUCCEEDED(output->QueryInterface(IID_PPV_ARGS(&output1))) && SUCCEEDED(output1->DuplicateOutput(device, &held))) {
          return true;
        }
      }
    }
    return false;
  }

  int run_displays() {
    print_displays("FREE");
    if (!hold_desktop_duplication()) {
      return 3;  // 锁屏、远程桌面：这时候什么都占不住
    }
    print_displays("HELD");
    return 0;
  }

  int run_flags(const std::string &encoder, int port) {
    config::video.encoder = encoder == "auto" ? "" : encoder;
    config::sunshine.port = static_cast<std::uint16_t>(port);
    config::sunshine.bind_address = "127.0.0.1";
    const auto platform = platf::init();
    // 和 nvhttp.cpp 的 launch 同样的先后：先探测编码器，再放行 RTSP
    if (!platform || video::probe_encoders()) {
      return 3;
    }
    std::thread(rtsp_stream::start).detach();
    rtsp_stream::launch_session_raise(std::make_shared<rtsp_stream::launch_session_t>());

    boost::asio::io_context io;
    boost::asio::ip::tcp::socket sock(io);
    boost::system::error_code ec;
    for (int i = 0; i < 50; ++i) {
      sock.connect({boost::asio::ip::make_address("127.0.0.1"), static_cast<std::uint16_t>(port + rtsp_stream::RTSP_SETUP_PORT)}, ec);
      if (!ec) {
        break;
      }
      sock.close();
      std::this_thread::sleep_for(100ms);
    }
    boost::asio::write(sock, boost::asio::buffer("DESCRIBE rtsp://127.0.0.1 RTSP/1.0\r\nCSeq: 1\r\n\r\n"sv), ec);
    std::string answer;
    boost::asio::read(sock, boost::asio::dynamic_buffer(answer), ec);
    const auto key = "x-ss-general.featureFlags:"s;
    const auto at = answer.find(key);
    if (at == std::string::npos) {
      return 4;
    }
    std::printf("FLAGS %lu\n", std::stoul(answer.substr(at + key.size())));
    return 0;
  }
}  // namespace

int main(int argc, char **argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  auto log_guard = logging::init(2, argv[argc - 1]);
  mail::man = std::make_shared<safe::mail_raw_t>();
  int code = 2;
  if (mode == "displays" && argc == 3) {
    code = run_displays();
  } else if (mode == "flags" && argc == 5) {
    code = run_flags(argv[2], std::stoi(argv[3]));
  }
  std::fflush(stdout);
  logging::log_flush();
  std::_Exit(code);  // 不走 Sunshine 的全局析构：没经过它的 main，里面的线程和队列没按顺序起过
}
