# dmgbuild 的配置（需求 003 Mac 安装；2026-12-14 用户选“DMG 里放安装包”）：安装盘里只放一个 .pkg，双击走原来的安装流程。
# 为什么不做“拖进应用程序”：组网服务是 root 的 LaunchDaemon、推流是登录用户的 LaunchAgent，靠 .pkg 的安装前后脚本装好；
# 拖进去的做法要程序第一次打开时自己注册后台服务（SMAppService），安装、卸载、本机设置里更新都得重写，
# 没有 Apple 开发者账号时系统认不认也没验过。软件内更新仍下载 .pkg（src/svc/update），DMG 只给第一次下载安装的人。
# 用 dmgbuild 而不是让访达排版（AppleScript）：它直接写窗口布局文件（.DS_Store），编译机不用开图形界面、不用授权自动化。
# 由 tools/build/make_dmg.sh 调用，-D 传入：pkg（安装包路径）、background（背景 tiff）、icon（安装盘图标 .icns）。
# 窗口和图标坐标与 background.py 的 W、H、ICON_CENTER 是一套。
import os.path

PKG_NAME = "安装 Meridian Desk.pkg"

pkg = defines["pkg"]  # noqa: F821  dmgbuild 运行配置时注入 defines
files = [(pkg, PKG_NAME)]
symlinks = {}

icon = defines.get("icon") or None  # noqa: F821  挂载后桌面和访达侧栏里安装盘的图标
background = defines["background"]  # noqa: F821

format = "ULFO"  # lzfse 压缩：比默认的 zlib 小，10.11 起都能打开（我们最低 27.2）
filesystem = "APFS"

show_status_bar = False
show_tab_view = False
show_toolbar = False
show_pathbar = False
show_sidebar = False
default_view = "icon-view"
# 窗口大小写内容区 660x420 加标题栏，背景图正好铺满内容区
window_rect = ((240, 160), (660, 448))
icon_size = 128
text_size = 13
icon_locations = {PKG_NAME: (330, 196)}
hide_extensions = [PKG_NAME]
arrange_by = None
