#!/bin/bash
# Mac 安装包（需求 003-Mac安装与权限引导）：在 M 芯片 Mac 上编三个组件，拼成 /Applications/Meridian Desk.app，打成 .pkg。
# 产物：dist/Meridian-Desk-<版本>-mac-arm64.pkg
#
# 包里的样子：
#   Meridian Desk.app/Contents/MacOS/Meridian Desk          主界面（moonlight-qt + src/ui），也是后台模式（--agent）
#   Meridian Desk.app/Contents/MacOS/meridiandesk-svc            组网服务，LaunchDaemon（root）
#   Meridian Desk.app/Contents/Helpers/Meridian Desk Host.app  推流（Sunshine），登录用户的 LaunchAgent，由组网服务守护拉起
# 推流单独放一个 .app：屏幕录制、辅助功能按程序授权，系统设置里显示的是这个 .app 的名字和图标（“Meridian Desk Host”），
# 不是一个看不懂的命令行程序名；它也有自己的 Info.plist（不在程序坞里出现）。
#
# 签名：没有 Apple 开发者账号（2026-12-12 用户：都按推荐，没提供），默认用编译机上的本地证书（tools/build/mac_local_signing.sh，
# 本脚本自己调，不用先手动跑）：同一张证书签的各个版本，系统的屏幕录制、辅助功能授权升级后仍有效（0.1.23 起）。
# 以前要先手动 eval 那个脚本，漏了就悄悄用临时签名（ad-hoc），0.1.37、0.1.47～0.1.49 都漏过，用户每次更新都要重新授权两项。
# 代价：第一次打开 .pkg 仍要在「隐私与安全性」里点「仍要打开」（spec「待复核」）。
# 有了开发者账号后设 MERIDIANDESK_MAC_SIGN_ID（Developer ID Application）和 MERIDIANDESK_MAC_INSTALLER_ID（Developer ID Installer）。
# 只想本机试编、不发给人时，设 MERIDIANDESK_MAC_SIGN_ID=- 明确要临时签名。
#
# 发布仓库令牌和 Win 一样从环境变量 MERIDIANDESK_UPDATE_TOKEN 编进组网服务（stamp.py；docs/system/runbook.md「发布仓库令牌」），
# 有了它本机设置里才能检查和安装更新（2026-12-12 用户：“mac 也要支持在本机设置里更新软件”）。没设时照样能打包，只是不能更新。
# 令牌只经 -ldflags 进 go build，本脚本不开 set -x，不进构建日志。
#
# 用法：在主仓库根目录，先 tools/build/mac_upstreams.sh，再 tools/build/package_mac.sh。
# 依赖（Homebrew，只用作编译工具和不限系统版本的库）：go cmake ninja protobuf boost opus curl pkgconf node doxygen graphviz；
# Qt、miniupnpc、OpenSSL 由 tools/build/mac_deps.sh 准备（官方 Qt、按最低系统编），见下面「最低系统版本」。
set -euo pipefail
cd "$(dirname "$0")/../.."
ROOT="$PWD"
eval "$(/opt/homebrew/bin/brew shellenv)"
VERSION="$(tr -d '[:space:]' < VERSION)"
B="$ROOT/build/mac"
STAGE="$B/stage"
APP="$STAGE/Applications/Meridian Desk.app"
HOSTAPP="$APP/Contents/Helpers/Meridian Desk Host.app"
if [ -z "${MERIDIANDESK_MAC_SIGN_ID:-}" ]; then
  # 先存进变量再 eval：直接 eval "$(…)" 时里面失败了 eval 仍算成功，又会悄悄变成临时签名
  sign_env="$(tools/build/mac_local_signing.sh)"
  eval "$sign_env"
fi
SIGN_ID="${MERIDIANDESK_MAC_SIGN_ID:?没拿到签名证书，见 tools/build/mac_local_signing.sh}"
SIGN_KC=()
[ -n "${MERIDIANDESK_MAC_SIGN_KEYCHAIN:-}" ] && SIGN_KC=(--keychain "$MERIDIANDESK_MAC_SIGN_KEYCHAIN")
# 最低系统版本 14.4：官方 Qt 6.12 支持的最低版本。0.1.42 及以前用 Homebrew 的 Qt 和库，它们按编译机系统编，整包要 27.2，
# 别人的 Mac（26.6）装不上（2026-12-14 用户反馈；需求 003「待复核」）。现在 Qt 用官方预编译版、miniupnpc 按它从源码编
# （tools/build/mac_deps.sh），三个程序本身也按它编。拼好后逐个检查包里的程序和库，高于它就失败。
MIN_OS=14.4
export MACOSX_DEPLOYMENT_TARGET="$MIN_OS"   # go build 的 cgo 部分也按它编（不设时按编译机系统）
mkdir -p "$B" dist
step() { echo; echo "== $*"; }
step "依赖：官方 Qt、低版本 miniupnpc"
eval "$(tools/build/mac_deps.sh "$MIN_OS" "${MERIDIANDESK_MAC_DEPS:-$HOME/md-build/deps-$MIN_OS}")"
QT="$MERIDIANDESK_QT"
DEPS="$MERIDIANDESK_MAC_DEPS"
export PATH="$QT/bin:$PATH"
# Sunshine 这版自带的 Boost 1.89（Homebrew 的 1.92 版本不对，它会自己下源码编）用 CMake 4.5 配置会报 source_group 错，
# 要 CMake 3.31：MERIDIANDESK_CMAKE 指向一个 3.x 的 cmake（如 python3 -m venv 里 pip install "cmake<4"），不设就用 PATH 里的
CMAKE="${MERIDIANDESK_CMAKE:-cmake}"


step "组网服务 meridiandesk-svc"
if [ -z "${MERIDIANDESK_UPDATE_TOKEN:-}" ]; then
  echo "注意：没设 MERIDIANDESK_UPDATE_TOKEN，这个包装好后不能在本机设置里更新（docs/system/runbook.md「发布仓库令牌」）"
fi
ldflags="$(python3 tools/build/stamp.py --ldflags) -s -w"
(cd src/svc && CGO_ENABLED=1 GOARCH=arm64 go build -trimpath -ldflags "$ldflags" -o "$B/meridiandesk-svc" ./cmd/meridiandesk-svc)

step "推流 Sunshine"
# miniupnpc、OpenSSL 用 mac_deps.sh 编的静态库：pkg-config 先找它的目录、链接时 -L 也排在前面，不会链到 Homebrew 的动态库
export PKG_CONFIG_PATH="$DEPS/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
"$CMAKE" -B "$B/sunshine" -G Ninja -S upstream/sunshine \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_DOCS=OFF -DBUILD_TESTS=OFF -DSUNSHINE_ENABLE_TRAY=OFF \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=$MIN_OS -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_PREFIX_PATH="$DEPS;$QT" -DOPENSSL_ROOT_DIR="$DEPS/openssl" -DOPENSSL_USE_STATIC_LIBS=TRUE \
  -DCMAKE_EXE_LINKER_FLAGS="-L$DEPS/lib" \
  -DMERIDIANDESK_HOST_CMAKE="$ROOT/src/host/meridiandesk_host.cmake" \
  -DCMAKE_INSTALL_PREFIX="$B/sunshine-install"
ninja -C "$B/sunshine"
rm -rf "$B/sunshine-install"
"$CMAKE" --install "$B/sunshine" --component Runtime   # 官方 .app 打法：带上 Resources/assets，fixup_bundle 收齐 Homebrew 的动态库

step "主界面 moonlight-qt"
(cd upstream/moonlight-qt && python3 setup-deps.py)   # 官方预编译依赖（FFmpeg、SDL2 等）到 libs/mac
mkdir -p "$B/mlq"
(cd "$B/mlq" && qmake -r "$ROOT/upstream/moonlight-qt/moonlight-qt.pro" CONFIG+=release QMAKE_APPLE_DEVICE_ARCHS=arm64 \
   QMAKE_MACOSX_DEPLOYMENT_TARGET=$MIN_OS "MERIDIANDESK_UI_PRI=$ROOT/src/ui/meridiandesk.pri" PROTOC="$(brew --prefix protobuf)/bin/protoc" \
   && make -j"$(sysctl -n hw.logicalcpu)" release)

step "拼 Meridian Desk.app"
rm -rf "$STAGE"
mkdir -p "$STAGE/Applications"
cp -R "$B/mlq/app/Moonlight.app" "$APP"
mv "$APP/Contents/MacOS/Moonlight" "$APP/Contents/MacOS/Meridian Desk"
cp "$B/meridiandesk-svc" "$APP/Contents/MacOS/meridiandesk-svc"
plist() { plutil -replace "$2" "-$3" "$4" "$1"; }   # 文件 键 类型 值：有就改、没有就加
P="$APP/Contents/Info.plist"
plist "$P" CFBundleExecutable string "Meridian Desk"
plist "$P" CFBundleName string "Meridian Desk"
plist "$P" CFBundleDisplayName string "Meridian Desk"
plist "$P" CFBundleIdentifier string "com.onedesk.meridian"
plist "$P" CFBundleShortVersionString string "$VERSION"
plist "$P" CFBundleVersion string "$VERSION"
plist "$P" LSMinimumSystemVersion string "$MIN_OS"
# 后台模式（launchd 拉起的 --agent）不进程坞、退不掉的问题：所有进程默认不进程坞，主界面进程自己切成普通 App
# （src/app/agent/macapp.h；2026-12-12 用户装 0.1.20 后反馈“关闭后无法退出”“打不开了”）
plist "$P" LSUIElement bool true
plist "$P" NSLocalNetworkUsageDescription string "用来连接同一网络里你的其他电脑"
# 文件传输窗口（R-047）读这几处时系统会问一次，写明是谁要看：被控的 Mac 上弹出来时，远程的人在画面里也能点
plist "$P" NSDesktopFolderUsageDescription string "文件传输：让正在远程控制这台 Mac 的人查看和传送桌面上的文件"
plist "$P" NSDocumentsFolderUsageDescription string "文件传输：让正在远程控制这台 Mac 的人查看和传送「文稿」里的文件"
plist "$P" NSDownloadsFolderUsageDescription string "文件传输：把传来的文件存进「下载」，也可以从那里发送"
plist "$P" NSRemovableVolumesUsageDescription string "文件传输：查看和传送移动硬盘、U 盘里的文件"
plist "$P" NSNetworkVolumesUsageDescription string "文件传输：查看和传送网络磁盘里的文件"
plist "$P" LSApplicationCategoryType string "public.app-category.productivity"
# 图标：程序坞、访达、系统设置的授权列表都用包里的 .icns，不是程序运行时设的窗口图标（2026-12-12 用户：“图标也不是蓝色那个”，
# 当时还是 moonlight 自带的）。从 src/ui/meridian.svg 生成：按 Mac 图标网格放在 1024 画布中间 824 见方、四周留透明边，
# 各尺寸用 rsvg-convert 画（brew install librsvg），iconutil 打成 .icns。推流程序 Meridian Desk Host 用同一个。
command -v rsvg-convert >/dev/null || { echo "缺 rsvg-convert：brew install librsvg"; exit 1; }
ICONSET="$B/Meridian.iconset"
rm -rf "$ICONSET"; mkdir -p "$ICONSET"
{ echo '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024"><g transform="translate(100 100) scale(20.6)">'
  sed -e '1d' -e '$d' "$ROOT/src/ui/meridian.svg"
  echo '</g></svg>'; } > "$B/meridian-mac.svg"
for s in 16 32 128 256 512; do
  rsvg-convert -w $s -h $s "$B/meridian-mac.svg" -o "$ICONSET/icon_${s}x${s}.png"
  rsvg-convert -w $((s * 2)) -h $((s * 2)) "$B/meridian-mac.svg" -o "$ICONSET/icon_${s}x${s}@2x.png"
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/meridian.icns"
rm -f "$APP/Contents/Resources/moonlight.icns"
plist "$P" CFBundleIconFile string "meridian.icns"
macdeployqt "$APP" -qmldir="$ROOT/src/ui" -qmldir="$ROOT/upstream/moonlight-qt/app/gui" -no-codesign
# 官方 Qt 的数据库驱动插件用不上，其中 ODBC 那个还引用编译机上 Homebrew 的 libiodbc（0.1.43 核对时发现），一起删掉
rm -rf "$APP/Contents/PlugIns/sqldrivers"

mkdir -p "$APP/Contents/Helpers"
cp -R "$B/sunshine-install/Sunshine.app" "$HOSTAPP"
mv "$HOSTAPP/Contents/MacOS/Sunshine" "$HOSTAPP/Contents/MacOS/meridiandesk-host"
P="$HOSTAPP/Contents/Info.plist"
plist "$P" CFBundleExecutable string "meridiandesk-host"
plist "$P" CFBundleName string "Meridian Desk Host"
plist "$P" CFBundleDisplayName string "Meridian Desk Host"
plist "$P" CFBundleIdentifier string "com.onedesk.host"
plist "$P" CFBundleShortVersionString string "$VERSION"
plist "$P" CFBundleVersion string "$VERSION"
plist "$P" LSUIElement bool true   # 不在程序坞出现：它在后台推流，界面都在主界面里
plist "$P" NSScreenCaptureUsageDescription string "让你的其他电脑看到这台 Mac 的画面"
cp "$APP/Contents/Resources/meridian.icns" "$HOSTAPP/Contents/Resources/sunshine.icns"   # 授权列表里显示蓝色图标

step "检查最低系统版本 $MIN_OS"
too_new=0
while IFS= read -r -d '' f; do
  if file -b "$f" | grep -q Mach-O; then
    # awk 读完不提前 exit：提前退出会让 otool 写入断掉（SIGPIPE），在 pipefail 下整条算失败，脚本不吭声就退出（0.1.47 碰到过）
    v=$(otool -l "$f" | awk '/LC_BUILD_VERSION/{b=1} b&&/minos/&&!v{v=$2} END{print v}')
    if [ -n "$v" ] && [ "$(printf '%s\n%s\n' "$v" "$MIN_OS" | sort -V | tail -1)" != "$MIN_OS" ]; then
      echo "要求 macOS $v：${f#$STAGE/}"; too_new=1
    fi
  fi
done < <(find "$APP" -type f -print0)
[ $too_new = 0 ] || { echo "有程序或库要求的系统高于 $MIN_OS"; exit 1; }

step "签名（$([ "$SIGN_ID" = - ] && echo 临时签名 || echo "$SIGN_ID")）"
xattr -rc "$APP"
codesign --force --deep --sign "$SIGN_ID" ${SIGN_KC[@]+"${SIGN_KC[@]}"} "$HOSTAPP"
codesign --force --sign "$SIGN_ID" ${SIGN_KC[@]+"${SIGN_KC[@]}"} "$APP/Contents/MacOS/meridiandesk-svc"
codesign --force --deep --sign "$SIGN_ID" ${SIGN_KC[@]+"${SIGN_KC[@]}"} "$APP"
codesign --verify --deep --strict "$APP"
# 系统的隐私授权按“指定要求”（designated requirement）认程序：里面写着证书的，下一版还认得；只写代码摘要（cdhash）的，
# 每一版都是新程序，用户更新后要重新授权。这里查的就是这一条，不只看签没签
requirement="$(codesign -d -r- "$HOSTAPP" 2>&1)"
case "$requirement" in
  *certificate*) ;;
  *) if [ "$SIGN_ID" = - ]; then echo "注意：临时签名的包，装上后屏幕录制、辅助功能要重新授权，不要发给用户"
     else echo "推流程序的签名不认证书，更新后授权会失效：$requirement"; exit 1; fi ;;
esac

step "打 .pkg"
PKG="dist/Meridian-Desk-$VERSION-mac-arm64.pkg"
# pkgbuild 默认把包里的每个 .app、.framework 当成“可搬迁”：机器上别处有同一包标识的程序（比如开发时编出来的那份）时，
# 安装器会把文件装到那里，「应用程序」里反而没有。全部改成不可搬迁，固定装到 /Applications。
pkgbuild --analyze --root "$STAGE" "$B/components.plist"
python3 -c 'import plistlib,sys
p=sys.argv[1]; d=plistlib.load(open(p,"rb"))
for x in d: x["BundleIsRelocatable"]=False
plistlib.dump(d,open(p,"wb"))' "$B/components.plist"
pkgbuild --root "$STAGE" --component-plist "$B/components.plist" --scripts packaging/mac/scripts \
  --identifier com.onedesk.meridian.pkg --version "$VERSION" --install-location / "$B/component.pkg"
sed -e "s/@VERSION@/$VERSION/g" -e "s/@MIN_OS@/$MIN_OS/g" packaging/mac/distribution.xml > "$B/distribution.xml"
INSTALLER_SIGN=()
[ -n "${MERIDIANDESK_MAC_INSTALLER_ID:-}" ] && INSTALLER_SIGN=(--sign "$MERIDIANDESK_MAC_INSTALLER_ID")
# macOS 自带的 bash 3.2 在 set -u 下展开空数组会报错，所以写成 ${a[@]+"${a[@]}"}
productbuild --distribution "$B/distribution.xml" --package-path "$B" --resources packaging/mac/resources ${INSTALLER_SIGN[@]+"${INSTALLER_SIGN[@]}"} "$PKG"
ls -la "$PKG"
shasum -a 256 "$PKG"

step "打 .dmg"
# 第一次下载安装用的安装盘，里面就是上面这个 .pkg（2026-12-14 用户选“DMG 里放安装包”）；软件内更新仍用 .pkg
tools/build/make_dmg.sh "$PKG"
echo "PACKAGE_MAC_OK"
