#!/bin/bash
# Mac 包的低版本依赖（需求 003）：让包装得上比编译机旧的系统。
# 2026-12-14 用户：“其他人的 mac 无法安装，只有我可以”（对方 macOS 26.6，M5）。原来 Qt 和推流用的库都来自 Homebrew，
# Homebrew 只给编译机这一版系统（27）的预编译包，库里写死“至少 27”，旧系统上安装器直接不让装。
# 现在：
#   - Qt 用官方预编译版（aqtinstall 从 Qt 官方源下，6.12.1，和原来的 Homebrew 版同一版本），它最低支持 macOS 14.4，
#     也不再连带 Homebrew 的 glib、icu、freetype 等一串库；
#   - 推流用的 miniupnpc、OpenSSL 按最低系统从源码编成静态库（源码地址和校验和与 Homebrew 的配方一致），不再带动态库
#     （Homebrew 的 openssl@3 要 macOS 26，0.1.43 第一次打包时自查报出来的）。
# 其余依赖（moonlight 的 FFmpeg、SDL 等）来自 moonlight 官方预编译包，本来就支持旧系统；package_mac.sh 拼好后逐个检查。
#
# 用法：tools/build/mac_deps.sh <最低系统版本> <放依赖的目录>。已经编过、版本对的跳过。
# 打印两行 export（MERIDIANDESK_QT、MERIDIANDESK_MAC_DEPS），package_mac.sh 自己调它，也可以 eval 输出单独用。
set -euo pipefail
MIN_OS="$1"
DEPS="$2"
QT_VERSION=6.12.1
MINIUPNPC_VERSION=2.3.5
MINIUPNPC_SHA256=b9a1e57233216c5f62572de6d628e73e910f50cdb71e9c0eb89b169ce154d256
OPENSSL_VERSION=3.5.10
OPENSSL_SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
mkdir -p "$DEPS"
export MACOSX_DEPLOYMENT_TARGET="$MIN_OS"

QT="$DEPS/qt/$QT_VERSION/macos"
if [ ! -x "$QT/bin/qmake" ]; then
  echo "== 下官方 Qt $QT_VERSION（含 gRPC）到 $DEPS/qt" >&2
  command -v aqt >/dev/null || python3 -m pip install -q aqtinstall >&2
  aqt install-qt mac desktop "$QT_VERSION" clang_64 -m qtgrpc -O "$DEPS/qt" >&2
fi

if [ "$(cat "$DEPS/miniupnpc.stamp" 2>/dev/null)" != "$MINIUPNPC_VERSION $MIN_OS" ]; then
  echo "== 编 miniupnpc $MINIUPNPC_VERSION（最低 macOS $MIN_OS，静态库）" >&2
  src="$DEPS/src"; mkdir -p "$src"
  tgz="$src/miniupnpc-$MINIUPNPC_VERSION.tar.gz"
  curl -fsSL -o "$tgz" "https://github.com/miniupnp/miniupnp/releases/download/miniupnpc_${MINIUPNPC_VERSION//./_}/miniupnpc-$MINIUPNPC_VERSION.tar.gz"
  echo "$MINIUPNPC_SHA256  $tgz" | shasum -a 256 -c - >&2
  rm -rf "$src/miniupnpc-$MINIUPNPC_VERSION"; tar -xzf "$tgz" -C "$src"
  cmake -S "$src/miniupnpc-$MINIUPNPC_VERSION" -B "$src/miniupnpc-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$MIN_OS" -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_INSTALL_PREFIX="$DEPS" \
    -DUPNPC_BUILD_SHARED=OFF -DUPNPC_BUILD_STATIC=ON -DUPNPC_BUILD_TESTS=OFF -DUPNPC_BUILD_SAMPLE=OFF >&2
  ninja -C "$src/miniupnpc-build" install >&2
  echo "$MINIUPNPC_VERSION $MIN_OS" > "$DEPS/miniupnpc.stamp"
fi

if [ "$(cat "$DEPS/openssl.stamp" 2>/dev/null)" != "$OPENSSL_VERSION $MIN_OS" ]; then
  echo "== 编 OpenSSL $OPENSSL_VERSION（最低 macOS $MIN_OS，静态库）" >&2
  src="$DEPS/src"; mkdir -p "$src"
  tgz="$src/openssl-$OPENSSL_VERSION.tar.gz"
  curl -fsSL -o "$tgz" "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VERSION/openssl-$OPENSSL_VERSION.tar.gz"
  echo "$OPENSSL_SHA256  $tgz" | shasum -a 256 -c - >&2
  rm -rf "$src/openssl-$OPENSSL_VERSION"; tar -xzf "$tgz" -C "$src"
  (cd "$src/openssl-$OPENSSL_VERSION" \
    && ./Configure darwin64-arm64-cc no-shared no-tests no-docs --prefix="$DEPS/openssl" --libdir=lib "-mmacosx-version-min=$MIN_OS" >&2 \
    && make -j"$(sysctl -n hw.logicalcpu)" >&2 && make install_sw >&2)
  echo "$OPENSSL_VERSION $MIN_OS" > "$DEPS/openssl.stamp"
fi

echo "export MERIDIANDESK_QT='$QT'"
echo "export MERIDIANDESK_MAC_DEPS='$DEPS'"
