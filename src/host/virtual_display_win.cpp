// virtual_display_win.h 的实现。驱动是 VirtualDrivers/Virtual-Display-Driver（MIT），由安装包放进系统的驱动库。
//
// 用“软件设备”（SwDeviceCreate）而不是装一个常驻设备：设备跟着本进程的句柄走，推流进程崩溃、被杀，Windows 自己撤掉，
// 不会给用户留一块看不见的屏幕。也不用驱动自带的命名管道命令，那个管道谁都能连。
#include "virtual_display_win.h"

#include "displays_win.h"

#include <cfgmgr32.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <future>
#include <memory>
#include <thread>

namespace meridiandesk::host::win {

  namespace {
    using namespace std::chrono_literals;

    constexpr auto create_timeout = 10s;  // 第一次用时系统要按硬件编号找驱动、装上设备，比平时慢
    constexpr auto display_timeout = 10s;
    constexpr auto steady_for = 1s;
    constexpr auto extend_after = 3s;  // 家里电脑实测 0.2～0.6 秒就用上了

    // MSYS2 的头文件里没有 swdevice.h，照 Windows SDK 10.0.26100 声明，函数从 cfgmgr32.dll 里取
    using HSWDEVICE = void *;
    struct sw_create_info_t {
      ULONG size;
      PCWSTR instance_id;
      PCWSTR hardware_ids;
      PCWSTR compatible_ids;
      const GUID *container_id;
      ULONG flags;
      PCWSTR description;
      PCWSTR location;
      const void *security;
    };
    constexpr ULONG sw_silent_install = 0x2;
    constexpr ULONG sw_driver_required = 0x8;
    using sw_callback_t = void(WINAPI *)(HSWDEVICE, HRESULT, void *, PCWSTR);
    using sw_create_t = HRESULT(WINAPI *)(PCWSTR, PCWSTR, const sw_create_info_t *, ULONG, const void *, sw_callback_t, void *, HSWDEVICE *);
    using sw_close_t = void(WINAPI *)(HSWDEVICE);

    struct created_t {
      std::promise<std::pair<HRESULT, std::wstring>> done;
    };

    HSWDEVICE device = nullptr;  // 只在 virtual_display_t 的锁里用
    DEVINST device_node = 0;  // 上面那个设备在设备树里的位置，认“哪块屏幕是自己加的”用；同一把锁

    template<class F>
    F api(const char *name) {
      return reinterpret_cast<F>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"cfgmgr32.dll"), name)));
    }

    /// 设备现在的问题码（设备管理器里的“代码 28”那种），没问题是 0。
    ULONG problem_of(const std::wstring &instance) {
      DEVINST inst = 0;
      ULONG status = 0;
      ULONG problem = 0;
      if (CM_Locate_DevNodeW(&inst, const_cast<wchar_t *>(instance.c_str()), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS || CM_Get_DevNode_Status(&status, &problem, inst, 0) != CR_SUCCESS) {
        return 0;
      }
      return problem;
    }

    /// 这块显示器插在哪个设备上（真显示器是显卡，我们加的是自己建的那个软件设备）。查不出来返回 0。
    /// 不按型号认：别的软件也可能装了同一个驱动，它加的那块不是我们的。
    DEVINST parent_of(const std::string &monitor) {
      // 显示器的设备路径 \\?\DISPLAY#型号#编号#{接口类} 去掉头尾、# 换成 \，就是设备编号
      constexpr std::string_view head = R"(\\?\)";
      const auto tail = monitor.rfind("#{");
      if (!monitor.starts_with(head) || tail == std::string::npos) {
        return 0;
      }
      std::string id = monitor.substr(head.size(), tail - head.size());
      std::ranges::replace(id, '#', '\\');
      DEVINST node = 0;
      DEVINST parent = 0;
      if (CM_Locate_DevNodeA(&node, id.data(), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS || CM_Get_Parent(&parent, node, 0) != CR_SUCCESS) {
        return 0;
      }
      return parent;
    }

    /// 等屏幕名和分辨率连着 steady_for 不变，最多再等 3 秒。刚换过去时 Windows 还会调一两次，桌面复制会被收回
    /// （2026-12-30 实测 0x887A0026），紧接着就探测编码器、开始截屏容易扑空。
    void wait_until_steady() {
      const auto look = [] {
        std::string now;
        for (const auto &s : active_sources()) {
          now += std::format("{} {}x{} {};", s.name, s.width, s.height, s.primary);
        }
        return now;
      };
      const auto end = std::chrono::steady_clock::now() + 3s;
      auto last = look();
      auto since = std::chrono::steady_clock::now();
      while (std::chrono::steady_clock::now() < end && std::chrono::steady_clock::now() - since < steady_for) {
        std::this_thread::sleep_for(100ms);
        if (auto now = look(); now != last) {
          last = std::move(now);
          since = std::chrono::steady_clock::now();
        }
      }
    }
  }  // namespace

  bool plug_virtual_display(const std::function<void(const std::string &)> &log) {
    if (device) {
      return true;
    }
    LoadLibraryW(L"cfgmgr32.dll");
    const auto create = api<sw_create_t>("SwDeviceCreate");
    if (!create) {
      log("虚拟显示器：系统没有 SwDeviceCreate");
      return false;
    }
    const sw_create_info_t info {
      .size = sizeof(sw_create_info_t),
      .instance_id = L"VirtualDisplay",
      .hardware_ids = L"MttVDD\0",  // 驱动 inf 里登记的硬件编号；字符串表要两个 0 结尾
      .compatible_ids = nullptr,
      .container_id = nullptr,
      .flags = sw_silent_install | sw_driver_required,
      .description = L"Meridian Desk Virtual Display",
      .location = nullptr,
      .security = nullptr,
    };
    auto created = std::make_unique<created_t>();
    auto result = created->done.get_future();
    HRESULT hr = create(L"MeridianDesk", L"HTREE\\ROOT\\0", &info, 0, nullptr, [](HSWDEVICE, HRESULT code, void *context, PCWSTR instance) {
      static_cast<created_t *>(context)->done.set_value({code, instance ? instance : L""});
    }, created.get(), &device);
    if (FAILED(hr)) {
      device = nullptr;
      log(std::format("虚拟显示器：建不了设备 0x{:08X}", static_cast<unsigned>(hr)));
      return false;
    }
    std::wstring instance;
    if (result.wait_for(create_timeout) == std::future_status::ready) {
      std::tie(hr, instance) = result.get();
    } else {
      hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }
    if (SUCCEEDED(hr)) {
      CM_Locate_DevNodeW(&device_node, instance.data(), CM_LOCATE_DEVNODE_NORMAL);
      const auto started = std::chrono::steady_clock::now();
      bool extended = false;
      while (std::chrono::steady_clock::now() - started < display_timeout) {
        if (!no_active_display()) {
          wait_until_steady();
          return true;
        }
        // 平时新屏幕一接上 Windows 自己就用；记着“只用第二屏”之类设置的电脑可能不用，过一会儿替它开
        if (!extended && std::chrono::steady_clock::now() - started > extend_after) {
          extended = true;
          log(std::format("虚拟显示器：Windows 没自己用上，改成扩展显示 {}", SetDisplayConfig(0, nullptr, 0, nullptr, SDC_APPLY | SDC_TOPOLOGY_EXTEND)));
        }
        if (problem_of(instance) == CM_PROB_FAILED_INSTALL) {  // 驱动没装：不用等满 10 秒
          break;
        }
        std::this_thread::sleep_for(100ms);
      }
    }
    log(std::format("虚拟显示器：没起来 0x{:08X} 设备问题码 {}", static_cast<unsigned>(hr), problem_of(instance)));
    unplug_virtual_display();  // 关句柄会等回调跑完，之后 created 才能释放
    return false;
  }

  bool real_display_active() {
    if (!device || !device_node) {
      return false;
    }
    return std::ranges::any_of(active_sources(), [](const auto &s) {
      const DEVINST parent = parent_of(s.monitor);
      return parent && parent != device_node;
    });
  }

  void unplug_virtual_display() {
    if (device) {
      api<sw_close_t>("SwDeviceClose")(device);
      device = nullptr;
      device_node = 0;
    }
  }

}  // namespace meridiandesk::host::win
