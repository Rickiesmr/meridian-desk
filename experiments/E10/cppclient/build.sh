#!/bin/bash
# 在 MSYS2 UCRT64 里编 E10 的 gRPC C++ 客户端（和 Sunshine 同一套工具链）。用法：build.sh <仓库根> <输出目录>
set -e
ROOT="$1"; OUT="$2"; mkdir -p "$OUT"
protoc -I "$ROOT/src/protocol" --cpp_out="$OUT" --grpc_out="$OUT" --plugin=protoc-gen-grpc="$(cygpath -m /ucrt64/bin/grpc_cpp_plugin.exe)" "$ROOT/src/protocol/ipc.proto"
g++ -std=c++20 -O1 -I "$OUT" "$ROOT/experiments/E10/cppclient/main.cpp" "$OUT/ipc.pb.cc" "$OUT/ipc.grpc.pb.cc" -o "$OUT/cppclient.exe" \
  $(pkg-config --cflags --libs grpc++ protobuf)
echo BUILD-OK
