// 安装、卸载虚拟显示器驱动（R-048）。安装包的自定义动作和实测程序共用。都要管理员权限。
#pragma once

#include <string>

/// 把 folder 里的驱动放进系统驱动库（不建设备，屏幕不会变），并让它从 folder 读设置。返回 0 或 Windows 错误码。
unsigned long installVirtualDisplay(const std::wstring& folder);

/// 撤掉 installVirtualDisplay 做过的事。别的软件先装的同一个驱动不动。
unsigned long removeVirtualDisplay();
