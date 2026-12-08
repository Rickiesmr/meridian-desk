// 推流进程（Sunshine 分叉）一侧的 hostctl 客户端：开流授权、断开回报、接收指令、取推流服务端身份
// （src/protocol/hostctl.proto，design.md「推流授权」，单向门 U-2、U-11）。
//
// 为什么放在 src/ 而不是 Sunshine 源码里：上游补丁只留挂钩（docs/standards/upstream.md），规则和通信都在这里。
// 为什么接口里没有 Qt 类型：Sunshine 的源文件不该被迫包含 Qt 头文件；实现用 QtGrpc（实验 E10：gRPC C++ 在 Win 上连不了命名管道）。
//
// 线程：内部有一个自己的 Qt 事件循环线程。下面的函数都能在任意线程调用；authorize、server_identity 会阻塞到有结果或超时。
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace onedesk::host {

  /// 推流服务端身份（hostctl.ServerIdentity）。key_pem 只在内存里用，不写盘、不进日志。
  struct identity_t {
    std::string cert_pem;
    std::string key_pem;
    std::string unique_id;
  };

  /// 组网服务下发的指令。回调在内部线程里调用，不要在里面阻塞太久。
  struct callbacks_t {
    /// 立即断开这个证书指纹的客户端；断开（会话、音视频都停了）后调用 kicked(fp)。客户端已经不在也要调 kicked。
    std::function<void(const std::string &fp)> kick;
    /// 切换采集的显示器（D-13，K-04 接）。
    std::function<void(uint32_t display_index)> switch_display;
    /// 指令流断了（组网服务崩溃、重启）：立刻断开全部客户端（第 4 步模型检查 F2）。之后 authorize 一律拒绝，直到重新订阅上。
    std::function<void()> lost;
    /// 写一行日志（Sunshine 里接到 BOOST_LOG）。不会带私钥。
    std::function<void(const std::string &line)> log;
  };

  /// authorize 的结果（hostctl.AuthorizeStreamReply）。
  struct verdict_t {
    bool allowed = false;
    std::string code;  ///< 不放行时的错误码（src/protocol/errors.md），只写日志
    uint32_t display_index = 0;
  };

  /// 通道地址：环境变量 ONEDESK_HOSTCTL（测试用，如 http://127.0.0.1:端口）优先；
  /// 否则 Win 是 unix://onedesk-host（即 \\.\pipe\onedesk-host），Mac 是 unix:///var/run/onedesk-host.sock。
  std::string channel_url();

  /// 启动内部线程、连组网服务、订阅指令。只调一次。
  void start(callbacks_t cb);

  /// 指令流是否订阅上了。没订阅上时 authorize 直接拒绝（F2）。
  bool subscribed();

  /// 取推流服务端身份。组网服务没起来时一直重试到超时。
  std::optional<identity_t> server_identity(std::chrono::milliseconds timeout);

  /// 问能不能放行（hostctl.AuthorizeStream）。is_launch 为真时最长等 3 秒（组网服务端“等提示条”最长 2 秒）。
  /// 出错、超时、没订阅上都按不放行处理——宁可连不上，也不能出现没有提示条的画面（单向门 U-4）。
  verdict_t authorize(const std::string &fp, const std::string &addr, const std::string &grant, bool is_launch);

  /// 客户端断开（hostctl.StreamEnded），不等回复。
  void stream_ended(const std::string &fp, bool graceful);

  /// kick 指令执行完（hostctl.Kicked），不等回复。
  void kicked(const std::string &fp);

}  // namespace onedesk::host
