# 实验 E10 结果：C++ 两端怎么连本机通道

时间：2026-12-09 00:31～00:34，这台 Windows 11（26300）。

## 为什么做

设计里本机通道是 gRPC：Win 走命名管道（`\.\pipe\onedesk`、`\.\pipe\onedesk-host`，用安全描述符限权），Mac 走 Unix 套接字。
组网服务（Go）这边已经写好（`src/svc/cmd/onedesk-svc/local_*.go`）。主界面（moonlight-qt，MSVC）和推流进程（Sunshine，MSYS2 MinGW）都是 C++，
要确认它们各自能用什么 gRPC 库连上，再写推流补丁和主界面。

## 做法

- `server/`：组网服务替身，同一个 ipc 服务同时开在命名管道 `\.\pipe\onedesk-e10` 和 AF_UNIX 套接字 `%TEMP%\onedesk-e10.sock`。
- 每个客户端做一次一元调用 `GetSettings` 和一次服务端流 `WatchAccount`（收 3 条），全收到才算通过。
- `cppclient/`：gRPC C++ 1.85（MSYS2 `mingw-w64-ucrt-x86_64-grpc`），`build.sh`。
- `qtclient/`：Qt 自带的 QtGrpc，地址 `unix://onedesk-e10`（底层是 QLocalSocket：Win 上即命名管道，Mac 上即 Unix 套接字）。
  - `build.cmd`：主界面那套，VS 2026 MSVC + Qt 6.11.3 的 qtgrpc 模块；
  - `build-msys2.sh`：推流进程那套，MSYS2 UCRT64 + 静态 Qt 6.12.1（`qt6-static`；上游托盘链它，我们的构建关了托盘）；代码生成器用同版本 `qt6-grpc` 包里的（`QT_HOST_PATH`）。

## 结果

| 客户端 | 地址 | 结果 |
|---|---|---|
| gRPC C++ 1.85 | `unix:C:/…/onedesk-e10.sock`、`unix:///C:/…`、`unix-abstract:` | 失败：Windows 版根本不认 unix 地址，当成域名去解析（"Misformatted domain name"） |
| gRPC C++ 1.85 | 命名管道 | 不支持（官方没有命名管道传输） |
| QtGrpc（MSVC + Qt 6.11.3） | `unix://onedesk-e10`（命名管道） | 通过：GetSettings OK，WatchAccount 收到 3 条 |
| QtGrpc（MSVC + Qt 6.11.3） | `unix:///C:/…/onedesk-e10.sock`（AF_UNIX） | 失败：QLocalSocket 在 Win 上只认命名管道 |
| QtGrpc（MSYS2 + 静态 Qt 6.12.1） | `unix://onedesk-e10`（命名管道） | 通过：同上；生成的 exe 不依赖任何 Qt DLL（全静态） |

## 结论

- 主界面和推流进程都用 **QtGrpc** 连本机通道；设计不用改（Win 命名管道 + 安全描述符、Mac Unix 套接字照旧）。
- 不用 gRPC C++：它在 Windows 上连不了命名管道，也连不了 AF_UNIX。
- 推流进程静态链 Qt（MSYS2 `qt6-static` 6.12.1 的 Core、Network、Grpc、Protobuf）：上游托盘本来链它，我们按 ADR 0001 D-S2-4 关了托盘，所以这是新增的静态库——不加运行时 DLL，exe 变大；Mac 上用 Homebrew 的 Qt，和主界面共用打进安装包的 Qt 框架（打包时 K-12 定）。
- 还没验：Mac 上 QtGrpc 连 `/var/run/onedesk-host.sock`（Qt 文档写明 `unix://` 在 Mac 上是 Unix 套接字），随 CI 的 Mac 构建和 K-01 真机实测一起验。
