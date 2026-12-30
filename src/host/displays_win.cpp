// displays_win.h 的实现。
#include "displays_win.h"

#include <algorithm>
#include <dxgi.h>
#include <wrl/client.h>

namespace meridiandesk::host::win {

  namespace {
    std::string utf8(const wchar_t *text) {
      const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
      std::string out(size > 0 ? size - 1 : 0, '\0');
      WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
      return out;
    }

    template<class T>
    bool get_info(T &info, DISPLAYCONFIG_DEVICE_INFO_TYPE type, LUID adapter, UINT32 id) {
      info.header.type = type;
      info.header.size = sizeof(info);
      info.header.adapterId = adapter;
      info.header.id = id;
      return DisplayConfigGetDeviceInfo(&info.header) == ERROR_SUCCESS;
    }

    /// 取正在输出的通路。返回系统错误码，成功时数组长度正好是实际条数。
    LONG query_active(std::vector<DISPLAYCONFIG_PATH_INFO> &paths, std::vector<DISPLAYCONFIG_MODE_INFO> &modes) {
      LONG result = ERROR_INSUFFICIENT_BUFFER;
      while (result == ERROR_INSUFFICIENT_BUFFER) {  // 两次调用之间插了一块屏幕，数组就不够大了，重来
        UINT32 path_count = 0;
        UINT32 mode_count = 0;
        result = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count);
        if (result != ERROR_SUCCESS) {
          return result;
        }
        paths.resize(path_count);
        modes.resize(mode_count);
        if (path_count == 0) {
          return ERROR_SUCCESS;  // 一块都没有：空数组传给 QueryDisplayConfig 会报参数错
        }
        result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr);
        if (result == ERROR_SUCCESS) {
          paths.resize(path_count);
          modes.resize(mode_count);
        }
      }
      return result;
    }
  }  // namespace

  bool really_connected(const DISPLAYCONFIG_PATH_INFO &path, const std::wstring &monitor) {
    return path.targetInfo.targetAvailable && !monitor.empty();
  }

  bool no_active_display() {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    return query_active(paths, modes) == ERROR_SUCCESS && std::none_of(paths.begin(), paths.end(), [](const auto &path) {
             DISPLAYCONFIG_TARGET_DEVICE_NAME target {};
             const bool ok = get_info(target, DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, path.targetInfo.adapterId, path.targetInfo.id);
             return really_connected(path, ok ? target.monitorDevicePath : L"");
           });
  }

  std::vector<source_t> active_sources() {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    if (query_active(paths, modes) != ERROR_SUCCESS) {
      return {};
    }

    std::vector<source_t> out;
    for (const auto &path : paths) {
      const auto &from = path.sourceInfo;
      if (from.modeInfoIdx >= modes.size() || modes[from.modeInfoIdx].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
        continue;
      }
      DISPLAYCONFIG_SOURCE_DEVICE_NAME source {};
      DISPLAYCONFIG_TARGET_DEVICE_NAME target {};
      if (!get_info(source, DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, from.adapterId, from.id) || !get_info(target, DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, path.targetInfo.adapterId, path.targetInfo.id)) {
        continue;
      }
      const auto &mode = modes[from.modeInfoIdx].sourceMode;
      out.push_back({
        .adapter = from.adapterId,
        .id = from.id,
        .name = utf8(source.viewGdiDeviceName),
        .monitor = utf8(target.monitorDevicePath),
        .primary = mode.position.x == 0 && mode.position.y == 0,  // 系统规定主显示器在原点
        .width = mode.width,
        .height = mode.height,
      });
    }
    return out;
  }

  std::vector<std::string> attached_displays() {
    using Microsoft::WRL::ComPtr;
    std::vector<std::string> out;
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
      return out;
    }
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, &adapter) == S_OK; ++a) {
      ComPtr<IDXGIOutput> output;
      for (UINT o = 0; adapter->EnumOutputs(o, &output) == S_OK; ++o) {
        DXGI_OUTPUT_DESC desc {};
        if (SUCCEEDED(output->GetDesc(&desc)) && desc.AttachedToDesktop) {
          out.push_back(utf8(desc.DeviceName));
        }
      }
    }
    return out;
  }

}  // namespace meridiandesk::host::win
