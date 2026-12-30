// R-048 排查：显示器关掉、拔掉时 Windows 各个接口报什么，变了才记一行。只读，不要管理员，不碰显示设置。
// 用法：display_watch [秒数，默认 100]。编译：g++ -std=c++20 -O2 -static tools/dev/display_watch.cpp -o build/vdisplay/display_watch.exe -luser32 -ldxgi -luuid
#include <windows.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
  std::string paths(UINT32 kind, bool only_available) {
    std::vector<DISPLAYCONFIG_PATH_INFO> p;
    std::vector<DISPLAYCONFIG_MODE_INFO> m;
    UINT32 np = 0, nm = 0;
    LONG size = GetDisplayConfigBufferSizes(kind, &np, &nm);
    p.resize(np);
    m.resize(nm);
    LONG rc = np ? QueryDisplayConfig(kind, &np, p.data(), &nm, m.data(), nullptr) : 0;
    std::string out = "rc" + std::to_string(size) + "/" + std::to_string(rc) + " n" + std::to_string(np);
    for (UINT32 i = 0; i < np && rc == 0; ++i) {
      if (only_available && !p[i].targetInfo.targetAvailable) {
        continue;
      }
      DISPLAYCONFIG_TARGET_DEVICE_NAME t {};
      t.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(t), p[i].targetInfo.adapterId, p[i].targetInfo.id};
      LONG name = DisplayConfigGetDeviceInfo(&t.header);
      char text[200];
      snprintf(text, sizeof(text), " [target%u avail%d status%x flags%x tech%d name%ld:%ls path%d]", p[i].targetInfo.id, p[i].targetInfo.targetAvailable, p[i].targetInfo.statusFlags, p[i].flags, static_cast<int>(p[i].targetInfo.outputTechnology), name, t.monitorFriendlyDeviceName, t.monitorDevicePath[0] != 0);
      if (out.find(text) == std::string::npos) {
        out += text;
      }
    }
    return out;
  }

  std::string dxgi() {
    Microsoft::WRL::ComPtr<IDXGIFactory1> f;
    CreateDXGIFactory1(IID_PPV_ARGS(&f));
    std::string out;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> a;
    for (UINT i = 0; f && f->EnumAdapters1(i, &a) == S_OK; ++i) {
      Microsoft::WRL::ComPtr<IDXGIOutput> o;
      for (UINT j = 0; a->EnumOutputs(j, &o) == S_OK; ++j) {
        DXGI_OUTPUT_DESC d {};
        o->GetDesc(&d);
        char text[120];
        snprintf(text, sizeof(text), " %ls %ldx%ld att%d", d.DeviceName, d.DesktopCoordinates.right - d.DesktopCoordinates.left, d.DesktopCoordinates.bottom - d.DesktopCoordinates.top, d.AttachedToDesktop);
        out += text;
      }
    }
    return out;
  }
}  // namespace

int main(int argc, char **argv) {
  SetConsoleOutputCP(CP_UTF8);
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  std::string last;
  const ULONGLONG start = GetTickCount64();
  while (GetTickCount64() - start < (argc > 1 ? atoi(argv[1]) : 100) * 1000ULL) {
    const std::string now = "  在用 " + paths(QDC_ONLY_ACTIVE_PATHS, false) + "\n  全部里接着的 " + paths(QDC_ALL_PATHS, true) + "\n  DXGI" + dxgi() + "\n  GetSystemMetrics 屏幕数 " + std::to_string(GetSystemMetrics(SM_CMONITORS));
    if (now != last) {
      SYSTEMTIME t;
      GetLocalTime(&t);
      printf("%02d:%02d:%02d.%03d\n%s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, now.c_str());
      fflush(stdout);
      last = now;
    }
    Sleep(50);
  }
}
