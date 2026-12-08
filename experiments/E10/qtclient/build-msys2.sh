#!/bin/bash
# 用推流进程（Sunshine）同一套工具链编 E10 的 QtGrpc 客户端：MSYS2 UCRT64 + 静态 Qt（qt6-static，Sunshine 托盘本来就链它）。
# 用法：build-msys2.sh <仓库根> <输出目录>
set -e
ROOT="$1"; OUT="$2"
cmake -S "$ROOT/experiments/E10/qtclient" -B "$OUT" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/ucrt64/qt6-static -DQT_HOST_PATH=/ucrt64 -DQt6ProtobufTools_DIR=/ucrt64/lib/cmake/Qt6ProtobufTools -DQt6GrpcTools_DIR=/ucrt64/lib/cmake/Qt6GrpcTools -DPROTO_DIR="$ROOT/src/protocol"
cmake --build "$OUT"
echo BUILD-OK
