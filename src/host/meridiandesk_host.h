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
#include <vector>

#include "display_scale.h"

namespace meridiandesk::host {

  /// 推流服务端身份（hostctl.ServerIdentity）。key_pem 只在内存里用，不写盘、不进日志。
  struct identity_t {
    std::string cert_pem;
    std::string key_pem;
    std::string unique_id;
  };

  /// 一块能采集的显示器（K-04，R-007、D-13）。
  struct display_t {
    std::string name;  ///< Sunshine 的采集名（Win 如 \\.\DISPLAY1）：认屏幕、判断列表变没变用，不上报
    bool primary = false;
    uint32_t width = 0;
    uint32_t height = 0;
    std::optional<scale_state_t> scale;  ///< 显示缩放（R-044），本模块自己读；读不出、自定义缩放时为空
    bool operator==(const display_t &) const = default;
  };

  /// 组网服务下发的指令。回调在内部线程里调用，不要在里面阻塞太久。
  struct callbacks_t {
    /// 立即断开这个证书指纹的客户端；断开（会话、音视频都停了）后调用 kicked(fp)。客户端已经不在也要调 kicked。
    std::function<void(const std::string &fp)> kick;
    /// 切换采集的显示器（D-13，K-04）。position 已从组网服务的显示器编号换算成 list_displays 列表里的位置（从 0 起），
    /// 正是 Sunshine 切显示器（mail::switch_display）用的值。
    std::function<void(int position)> switch_display;
    /// 本机主人在设置页输入了 iPhone 上的 PIN（HostCommand.submit_pin，R-019，K-11）：完成 pairing_id 那次配对，
    /// 完成或放弃后调用 pairing_finished。Sunshine 的 nvhttp::pin 会阻塞到 iPhone 回应（最长约 10 秒），所以要另开线程，不能堵在这里。
    std::function<void(const std::string &pairing_id, const std::string &pin)> submit_pin;
    /// 列出能采集的显示器，顺序就是 Sunshine 采集用的位置。Win 上有客户端在推时返回 nullopt：枚举时要试一次桌面复制，
    /// 会和正在用的那个冲突，这时由本模块自己列（displays_win.h）。Win 上只填 name 就行，其余本模块自己查。
    /// 在内部线程里调用，组网服务订阅上时、改过缩放后，以及每 10 秒一次。
    std::function<std::optional<std::vector<display_t>>()> list_displays;
    /// 推流进程自己的数据目录（Win）：远程改缩放前把原来那档记在这里（display-scale.json），被杀、断电以后下次启动时改回。
    std::string data_dir;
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

  /// 通道地址：环境变量 MERIDIANDESK_HOSTCTL（测试用，如 http://127.0.0.1:端口）优先；
  /// 否则 Win 是 unix://meridiandesk-host（即 \\.\pipe\meridiandesk-host），Mac 是 unix:///var/run/meridiandesk-host.sock。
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

  /// 官方 Moonlight（iPhone）发起了一次 PIN 配对（hostctl.PinRequested，R-019）。组网服务对 addr 做 WhoIs，
  /// 不是本机主人就拒绝（PERMISSION_DENIED），这时调用方应当取消这次配对。最长等 2 秒；出错、超时也算拒绝。
  bool pin_requested(const std::string &pairing_id, const std::string &name, const std::string &addr);

  /// 一次 PIN 配对完成或放弃（hostctl.PairingFinished），不等回复。ok 时 fp 是 iPhone 客户端证书指纹；失败时 code 如 PIN_WRONG。
  void pairing_finished(const std::string &pairing_id, bool ok, const std::string &fp, const std::string &code);

  /// kick 指令执行完（hostctl.Kicked），不等回复。
  void kicked(const std::string &fp);

  /// 组网服务的显示器编号（hostctl.Display.index，从 1 起；0 表示主显示器）换成采集列表里的位置（从 0 起），
  /// 开流时按 authorize 返回的 display_index 选显示器用。还没列出过显示器、或编号不认识时返回 nullopt（按 Sunshine 默认采）。
  std::optional<int> capture_position(uint32_t display_index);

}  // namespace meridiandesk::host
