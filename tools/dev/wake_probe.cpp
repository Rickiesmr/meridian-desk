// 实测：Windows 锁屏并关了显示器以后，哪种办法能真的叫醒屏幕、让桌面复制截到有内容的画面（spec.md R-011、R-016）。
// 推流进程是控制台会话里的 SYSTEM 进程，这里也要那样跑才算数，由 wake_probe.ps1 用一次性的计划任务起。
//   wake_probe --session <日志>  SYSTEM 起的：把自己放进控制台会话
//   wake_probe --run <日志>      真正的几轮；锁屏由 wake_probe.ps1 做
//   wake_probe --dry <日志>      不锁屏、不关屏，只看量得准不准
// 只记亮度和明暗差，不存任何画面。
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <powrprof.h>
#include <wtsapi32.h>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>

// 6fe69556-704a-47a0-8f24-c28d936fda47：控制台显示器状态，0 关、1 开、2 变暗
static const GUID kDisplayState {0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};
// MSYS2 的头文件里没有这两个（powrprof.h、winuser.h）
#ifndef DEVICE_NOTIFY_CALLBACK
#define DEVICE_NOTIFY_CALLBACK 2
struct DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS { ULONG(CALLBACK *Callback)(void *, ULONG, void *); void *Context; };
#endif
static FILE *out;
static std::atomic<int> display {-1};
static const auto t0 = std::chrono::steady_clock::now();

static void say(const char *f, ...) {
  fprintf(out, "%7.2f ", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  va_list a;
  va_start(a, f);
  vfprintf(out, f, a);
  va_end(a);
  fputc('\n', out);
  fflush(out);
}

static ULONG CALLBACK on_power(void *, ULONG type, void *data) {
  if (type == PBT_POWERSETTINGCHANGE) {
    display = *reinterpret_cast<DWORD *>(static_cast<POWERBROADCAST_SETTING *>(data)->Data);
    say("  display state = %d", display.load());
  }
  return 0;
}

/// 在挂到当前输入桌面（锁屏时是锁屏桌面）的新线程里做一件事，和推流进程的 wake_display 一样。
static void on_input_desktop(const std::function<void()> &f) {
  std::thread([&] {
    HDESK d = OpenInputDesktop(0, FALSE, GENERIC_ALL);
    if (!d || !SetThreadDesktop(d)) say("  OpenInputDesktop/SetThreadDesktop err %lu", GetLastError());
    wchar_t n[64] = L"?";
    if (d) GetUserObjectInformationW(d, UOI_NAME, n, sizeof n, nullptr);
    say("  input desktop = %ls", n);
    f();
    if (d) CloseDesktop(d);
  }).join();
}

static void mouse(LONG dx, LONG dy) {
  INPUT i {};
  i.type = INPUT_MOUSE;
  i.mi.dwFlags = MOUSEEVENTF_MOVE;
  i.mi.dx = dx;
  i.mi.dy = dy;
  UINT n = SendInput(1, &i, sizeof i);
  say("  SendInput mouse %ld,%ld -> %u err %lu", dx, dy, n, n ? 0 : GetLastError());
}

static void key(WORD vk) {
  INPUT i[2] {};
  i[0].type = i[1].type = INPUT_KEYBOARD;
  i[0].ki.wVk = i[1].ki.wVk = vk;
  i[1].ki.dwFlags = KEYEVENTF_KEYUP;
  UINT n = SendInput(2, i, sizeof(INPUT));
  say("  SendInput key %u -> %u err %lu", vk, n, n ? 0 : GetLastError());
}

static void es() {
  say("  SetThreadExecutionState -> %lx", SetThreadExecutionState(ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED));
}

/// 截 seconds 秒：每半秒记一次收到几帧、平均亮度和最亮点。复制被收回就重来，和推流时一样。
static void watch(double seconds) {
  std::thread([=] {
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED);  // 和 display_base_t::capture 一样
    auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    std::string last;
    while (std::chrono::steady_clock::now() < end) {
      HDESK desk = OpenInputDesktop(0, FALSE, GENERIC_ALL);
      if (desk) SetThreadDesktop(desk);
      IDXGIFactory1 *fac = nullptr;
      CreateDXGIFactory1(IID_IDXGIFactory1, reinterpret_cast<void **>(&fac));
      IDXGIAdapter1 *ad = nullptr;
      int outputs = 0;
      HRESULT why = 0;
      IDXGIOutputDuplication *dup = nullptr;
      ID3D11Device *dev = nullptr;
      ID3D11DeviceContext *ctx = nullptr;
      for (UINT a = 0; !dup && fac && fac->EnumAdapters1(a, &ad) == S_OK; ++a) {
        IDXGIOutput *o = nullptr;
        for (UINT b = 0; !dup && ad->EnumOutputs(b, &o) == S_OK; ++b) {
          DXGI_OUTPUT_DESC d {};
          o->GetDesc(&d);
          ++outputs;
          IDXGIOutput1 *o1 = nullptr;
          o->QueryInterface(IID_IDXGIOutput1, reinterpret_cast<void **>(&o1));
          if (d.AttachedToDesktop && o1 && SUCCEEDED(D3D11CreateDevice(ad, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx))) {
            why = o1->DuplicateOutput(dev, &dup);
            if (FAILED(why)) { ctx->Release(); dev->Release(); ctx = nullptr; dev = nullptr; }
          }
          if (o1) o1->Release();
          o->Release();
        }
        ad->Release();
      }
      if (!dup) {
        std::string s = "  capture: outputs " + std::to_string(outputs) + ", no duplication";
        if (s != last) say("%s err %lx", (last = s).c_str(), why);
        Sleep(200);
      } else {
        say("  capture: duplication ok, outputs %d", outputs);
        last.clear();
        ID3D11Texture2D *cpu = nullptr;
        int frames = 0;
        auto mark = std::chrono::steady_clock::now();
        double avg = -1;
        int top = -1;
        while (std::chrono::steady_clock::now() < end) {
          DXGI_OUTDUPL_FRAME_INFO fi {};
          IDXGIResource *r = nullptr;
          HRESULT h = dup->AcquireNextFrame(100, &fi, &r);
          if (h == DXGI_ERROR_ACCESS_LOST || (FAILED(h) && h != DXGI_ERROR_WAIT_TIMEOUT)) {
            say("  capture: lost %lx", h);
            break;
          }
          if (h == S_OK) {
            if (fi.LastPresentTime.QuadPart) {
              ++frames;
              ID3D11Texture2D *t = nullptr;
              r->QueryInterface(IID_ID3D11Texture2D, reinterpret_cast<void **>(&t));
              D3D11_TEXTURE2D_DESC d {};
              t->GetDesc(&d);
              if (!cpu) {
                auto c = d;
                c.Usage = D3D11_USAGE_STAGING; c.BindFlags = 0; c.CPUAccessFlags = D3D11_CPU_ACCESS_READ; c.MiscFlags = 0;
                dev->CreateTexture2D(&c, nullptr, &cpu);
              }
              D3D11_MAPPED_SUBRESOURCE m {};
              if (cpu) {
                ctx->CopyResource(cpu, t);
                if (SUCCEEDED(ctx->Map(cpu, 0, D3D11_MAP_READ, 0, &m))) {
                  unsigned long long sum = 0, n = 0;
                  top = 0;
                  for (UINT y = 0; y < d.Height; y += 16)
                    for (UINT x = 0; x < d.Width; x += 16, ++n) {
                      int g = static_cast<BYTE *>(m.pData)[y * m.RowPitch + x * 4 + 1];
                      sum += g;
                      if (g > top) top = g;
                    }
                  avg = double(sum) / n;
                  ctx->Unmap(cpu, 0);
                }
              }
              t->Release();
            }
            r->Release();
            dup->ReleaseFrame();
          }
          if (std::chrono::steady_clock::now() - mark > std::chrono::milliseconds(500)) {
            char b[96];
            snprintf(b, sizeof b, "  frames %s, avg %.0f, max %d", frames ? (frames < 5 ? "few" : "many") : "none", avg, top);
            if (last != b) say("%s", (last = b).c_str());
            frames = 0;
            mark = std::chrono::steady_clock::now();
          }
        }
        if (cpu) cpu->Release();
        dup->Release(); ctx->Release(); dev->Release();
      }
      if (fac) fac->Release();
      if (desk) CloseDesktop(desk);
    }
    SetThreadExecutionState(ES_CONTINUOUS);
  }).join();
}

static bool wait_display(int want, int seconds) {
  for (int i = 0; i < seconds * 10 && display != want; ++i) Sleep(100);
  return display == want;
}

/// 用一个自己的窗口关显示器，不给别的程序广播消息
static void monitor_off() {
  on_input_desktop([] {
    HWND w = CreateWindowW(L"STATIC", L"", 0, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
    DefWindowProcW(w, WM_SYSCOMMAND, SC_MONITORPOWER, 2);
    DestroyWindow(w);
  });
}

int main(int argc, char **argv) {
  if (argc < 3) return 2;
  std::string mode = argv[1];
  if (mode == "--session") {  // 计划任务里的 SYSTEM 在会话 0：把自己的令牌换到控制台会话再起一份
    HANDLE me = nullptr, tok = nullptr;
    DWORD sid = WTSGetActiveConsoleSessionId();
    OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &me);
    DuplicateTokenEx(me, TOKEN_ALL_ACCESS, nullptr, SecurityImpersonation, TokenPrimary, &tok);
    SetTokenInformation(tok, TokenSessionId, &sid, sizeof sid);
    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string cmd = std::string("\"") + exe + "\" --run \"" + argv[2] + "\"";
    STARTUPINFOA si {sizeof si};
    si.lpDesktop = const_cast<char *>("winsta0\\default");
    PROCESS_INFORMATION pi {};
    if (!CreateProcessAsUserA(tok, nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return GetLastError();
    WaitForSingleObject(pi.hProcess, 330000);
    TerminateProcess(pi.hProcess, 9);  // 正常早就自己退了
    return 0;
  }
  out = fopen(argv[2], "w");
  if (!out) return 3;
  DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS p {on_power, nullptr};
  HPOWERNOTIFY reg = nullptr;
  PowerSettingRegisterNotification(&kDisplayState, DEVICE_NOTIFY_CALLBACK, &p, &reg);
  if (mode == "--dry") {
    on_input_desktop([] {});
    watch(3);
    say("done");
    return 0;
  }
  const auto current = [] { es(); mouse(0, 0); };  // 现在推流进程的做法
  say("round 1: natural lock timeout, current method, then hold 75 s");
  if (!wait_display(0, 80)) say("  display never turned off by itself");
  Sleep(3000);
  on_input_desktop(current);
  Sleep(300);
  watch(75);
  const std::pair<const char *, std::function<void()>> ways[] = {
    {"current method", current},
    {"execution state only", es},
    {"mouse 0,0 only", [] { mouse(0, 0); }},
    {"mouse 1 px and back", [] { mouse(1, 0); mouse(-1, 0); }},
    {"key shift", [] { key(VK_SHIFT); }},
  };
  for (auto &w : ways) {
    say("round: forced off, %s", w.first);
    monitor_off();
    if (!wait_display(0, 5)) say("  display did not turn off");
    Sleep(4000);  // 等显示器真的睡着、断开
    on_input_desktop(w.second);
    Sleep(300);
    watch(6);
  }
  on_input_desktop([] { es(); mouse(1, 0); mouse(-1, 0); });
  say("done");
  return 0;
}
