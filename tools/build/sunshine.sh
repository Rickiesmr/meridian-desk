#!/usr/bin/env bash
# 在 MSYS2 UCRT64 里编 Sunshine 推流进程（实验 E6）。托盘按 ADR 0001 D-S2-4 去掉；文档、测试先关掉省时间。
# 接上 meridiandesk 推流授权挂钩（src/host/，K-01）：hostctl 客户端用静态 Qt 的 QtGrpc（实验 E10），代码生成器取 qt6-grpc 包。
# 要从 PowerShell / cmd 启动 MSYS2（MSYSTEM=UCRT64、MSYS2_PATH_TYPE=inherit），不要从 Git Bash 里启动：
# Git Bash 里起的 MSYS2 拿不到 USERPROFILE、APPDATA、PROCESSOR_ARCHITECTURE，会导致 FFmpeg 下载名缺架构、dotnet 装 WiX 报 path1 为空。
# 下面两行是保险：万一环境变量没传进来也能编。
set -e
export PROCESSOR_ARCHITECTURE="${PROCESSOR_ARCHITECTURE:-AMD64}"
export PATH="$PATH:/c/Program Files/nodejs"
cd /f/01_Project/Pr_RemoteControl
cmake -B build/sunshine -G Ninja -S upstream/sunshine \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_DOCS=OFF -DBUILD_TESTS=OFF -DSUNSHINE_ENABLE_TRAY=OFF \
  -DNPM="C:/Program Files/nodejs/npm.cmd" \
  -DMERIDIANDESK_HOST_CMAKE="$PWD/src/host/meridiandesk_host.cmake" \
  -DCMAKE_PREFIX_PATH=/ucrt64/qt6-static -DQT_HOST_PATH=/ucrt64 \
  -DQt6ProtobufTools_DIR=/ucrt64/lib/cmake/Qt6ProtobufTools -DQt6GrpcTools_DIR=/ucrt64/lib/cmake/Qt6GrpcTools
ninja ${MERIDIANDESK_JOBS:+-j "$MERIDIANDESK_JOBS"} -C build/sunshine  # 内存紧时限制并行（MERIDIANDESK_JOBS=6），默认按核数会 out of memory
echo BUILD_OK
