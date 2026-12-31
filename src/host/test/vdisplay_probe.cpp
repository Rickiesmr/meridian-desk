// R-048 实测：在这台电脑上真的加一块虚拟显示器，截它几秒，再撤掉。只打印屏幕名、尺寸、帧数和平均亮度，不存画面。
// 先要装好驱动（安装包会装；开发机用 pnputil /add-driver <inf>），再以管理员身份运行：vdisplay_probe [秒数，默认 6]
// vdisplay_probe wait：等 90 秒，期间拔掉显示器的线，按推流进程的规则（virtual_display.h）加上、截 8 秒，再等显示器插回来，看它自己撤掉、真显示器截得到画面
#include "../displays_win.h"
#include "../virtual_display.h"
#include "../virtual_display_win.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <thread>

using Microsoft::WRL::ComPtr;
using namespace std::chrono_literals;
namespace win = meridiandesk::host::win;

namespace {
  /// 截 span 这么久，返回真画面的帧数。桌面复制被系统收回时返回 -1，由调用方重开，和推流进程的做法一样。
  int capture_once(const std::string &wanted, std::chrono::steady_clock::time_point end) {
    ComPtr<IDXGIFactory1> factory;
    CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, &adapter) == S_OK; ++a) {
      ComPtr<IDXGIOutput> output;
      for (UINT o = 0; adapter->EnumOutputs(o, &output) == S_OK; ++o) {
        DXGI_OUTPUT_DESC desc {};
        output->GetDesc(&desc);
        char name[64] {};
        WideCharToMultiByte(CP_UTF8, 0, desc.DeviceName, -1, name, sizeof(name), nullptr, nullptr);
        if (wanted != name) {
          continue;
        }
        ComPtr<ID3D11Device> dev;
        ComPtr<ID3D11DeviceContext> ctx;
        D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx);
        ComPtr<IDXGIOutput1> out1;
        output.As(&out1);
        ComPtr<IDXGIOutputDuplication> dup;
        HRESULT hr = out1->DuplicateOutput(dev.Get(), &dup);
        printf("采集 %s（显卡 %ls）0x%08lX\n", name, [&] { static DXGI_ADAPTER_DESC1 d; adapter->GetDesc1(&d); return d.Description; }(), static_cast<unsigned long>(hr));
        if (FAILED(hr)) {
          return -1;
        }
        int frames = 0;
        double brightness = -1;
        while (std::chrono::steady_clock::now() < end) {
          DXGI_OUTDUPL_FRAME_INFO info {};
          ComPtr<IDXGIResource> res;
          hr = dup->AcquireNextFrame(200, &info, &res);
          if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
            continue;
          }
          if (FAILED(hr)) {
            printf("  取了 %d 帧后被收回 0x%08lX\n", frames, static_cast<unsigned long>(hr));
            return -1;
          }
          if (info.LastPresentTime.QuadPart) {
            ++frames;
            ComPtr<ID3D11Texture2D> tex;
            res.As(&tex);
            D3D11_TEXTURE2D_DESC td {};
            tex->GetDesc(&td);
            td.Usage = D3D11_USAGE_STAGING;
            td.BindFlags = 0;
            td.MiscFlags = 0;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ComPtr<ID3D11Texture2D> copy;
            D3D11_MAPPED_SUBRESOURCE m {};
            if (SUCCEEDED(dev->CreateTexture2D(&td, nullptr, &copy))) {
              ctx->CopyResource(copy.Get(), tex.Get());
              if (SUCCEEDED(ctx->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m))) {
                double sum = 0;
                long n = 0;
                for (UINT y = 0; y < td.Height; y += 16) {
                  const auto *row = static_cast<const unsigned char *>(m.pData) + y * m.RowPitch;
                  for (UINT x = 0; x < td.Width; x += 16, ++n) {
                    sum += (row[x * 4] + row[x * 4 + 1] + row[x * 4 + 2]) / 3.0;
                  }
                }
                brightness = sum / n;
                ctx->Unmap(copy.Get(), 0);
              }
            }
          }
          dup->ReleaseFrame();
        }
        printf("  真画面 %d 帧，平均亮度 %.1f\n", frames, brightness);
        return frames;
      }
    }
    printf("采集列表里没有 %s\n", wanted.c_str());
    return -1;
  }

  /// 截到真画面才返回真。
  bool capture(const std::string &wanted, std::chrono::seconds span) {
    const auto end = std::chrono::steady_clock::now() + span;
    while (std::chrono::steady_clock::now() < end) {
      if (const int frames = capture_once(wanted, end); frames >= 0) {
        return frames > 0;
      }
      std::this_thread::sleep_for(200ms);
    }
    return false;
  }

  std::set<std::string> list(const char *when) {
    std::set<std::string> names;
    printf("%s：\n", when);
    for (const auto &s : win::active_sources()) {
      printf("  %s %ux%u%s\n", s.name.c_str(), s.width, s.height, s.primary ? " 主" : "");
      names.insert(s.name);
    }
    fflush(stdout);
    return names;
  }
}  // namespace

/// 显示器真的消失时走一遍完整的规则：这是公司电脑关屏后的情形，只有拔线才造得出来。
int wait_for_loss() {
  const auto print = [](const std::string &line) { printf("%s\n", line.c_str()); };
  meridiandesk::host::virtual_display_t display({
    .no_display = win::no_active_display,
    .real_display = win::real_display_active,
    .plug = [&] { return win::plug_virtual_display(print); },
    .unplug = win::unplug_virtual_display,
    .pause = [](std::chrono::milliseconds d) { std::this_thread::sleep_for(d); },
    .log = print,
  });
  const auto before = list("关掉之前");
  printf("等显示器消失\n");
  const auto until = [](std::chrono::seconds limit, bool gone) {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (win::no_active_display() != gone && std::chrono::steady_clock::now() < end) {
      std::this_thread::sleep_for(100ms);
    }
    return win::no_active_display() == gone;
  };
  if (!until(90s, true)) {
    printf("RESULT 显示器一直在\n");
    return 2;
  }
  list("消失以后，Windows 仍列着的通路");
  const auto t0 = std::chrono::steady_clock::now();
  const bool ok = display.ensure([] { return true; });
  printf("用时 %.1f 秒\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  const auto now = list("加上以后");
  const bool seen = ok && !now.empty() && capture(*now.begin(), 8s);
  const bool alone = !win::real_display_active();  // 此刻只有自己加的那块，不能当成真的
  printf("可以打开显示器了（只有虚拟的，认对了：%s）\n", alone ? "是" : "否");
  // 会话还没结束时显示器打开了：和推流进程一样每 2 秒看一次，自己撤（2026-12-31）
  bool back = false;
  const auto end = std::chrono::steady_clock::now() + 90s;
  for (size_t shown = now.size(); !back && std::chrono::steady_clock::now() < end; std::this_thread::sleep_for(2s)) {
    if (const auto n = win::active_sources().size(); n != shown) {
      shown = n;
      list("屏幕变了");
    }
    back = display.watch(std::chrono::steady_clock::now());
  }
  std::this_thread::sleep_for(2s);
  const auto after = list(back ? "自己撤掉以后" : "一直没撤");
  const bool real = back && after == before && capture(*after.begin(), 4s);
  display.end();
  const bool ok_all = seen && alone && real;
  printf("RESULT %s\n", ok_all ? "正常" : "不对");
  return ok_all ? 0 : 1;
}

int main(int argc, char **argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  SetConsoleOutputCP(CP_UTF8);
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  if (argc > 1 && !strcmp(argv[1], "wait")) {
    return wait_for_loss();
  }
  const auto before = list("加之前");
  const auto t0 = std::chrono::steady_clock::now();
  if (!win::plug_virtual_display([](const std::string &line) { printf("%s\n", line.c_str()); })) {
    printf("RESULT 没加上\n");
    return 1;
  }
  // 平时本来就有屏幕，plug 一看到有屏幕就返回：这里再等到多出一块
  std::string added;
  while (added.empty() && std::chrono::steady_clock::now() - t0 < 10s) {
    for (const auto &s : win::active_sources()) {
      if (!before.count(s.name)) {
        added = s.name;
      }
    }
    std::this_thread::sleep_for(50ms);
  }
  printf("用时 %.1f 秒\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  list("加之后");
  const bool told_apart = win::real_display_active();  // 真的和虚拟的都在，要认出真的
  printf("认出真显示器：%s\n", told_apart ? "是" : "否");
  const bool seen = !added.empty() && capture(added, std::chrono::seconds(argc > 1 ? atoi(argv[1]) : 6));
  win::unplug_virtual_display();
  std::this_thread::sleep_for(2s);
  const auto after = list("撤掉以后");
  const bool ok = seen && told_apart && after == before;
  printf("RESULT %s\n", ok ? "正常" : "不对");
  return ok ? 0 : 1;
}
