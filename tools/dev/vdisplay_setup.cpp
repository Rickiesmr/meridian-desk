// R-048 实测用：和安装包走同一份代码装、卸虚拟显示器驱动。vdisplay_setup install <文件夹> | remove
#include "../../packaging/win/virtual_display.h"

#include <cstdio>
#include <string>

int wmain(int argc, wchar_t** argv) {
    const std::wstring what = argc > 1 ? argv[1] : L"";
    const auto result = what == L"install" && argc > 2 ? installVirtualDisplay(argv[2]) : what == L"remove" ? removeVirtualDisplay() : 87;
    printf("%ls %lu\n", what.c_str(), result);
    return static_cast<int>(result);
}
