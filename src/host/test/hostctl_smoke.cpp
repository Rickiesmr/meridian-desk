// src/host 冒烟测试：扮演推流进程，对着真实组网服务（测试构建）走一遍 hostctl。由 smoke.py 驱动，逐行打印结果。
// 验的是：订阅上指令流、取到推流服务端身份、没放行码时 TLS 校验和开流都被拒、
// 组网服务退出后收到 lost 回调且之后一律拒绝（第 4 步模型检查 F2）。
#include <iostream>
#include <thread>

#include "onedesk_host.h"

using namespace std::chrono_literals;
namespace h = onedesk::host;

static bool wait_for(auto cond, std::chrono::milliseconds t) {
  auto end = std::chrono::steady_clock::now() + t;
  while (std::chrono::steady_clock::now() < end) {
    if (cond()) {
      return true;
    }
    std::this_thread::sleep_for(50ms);
  }
  return false;
}

int main() {
  std::atomic<bool> lost {false};
  h::start({.kick = [](const std::string &fp) { std::cout << "KICK " << fp << std::endl; },
            .switch_display = {},
            .lost = [&] { lost = true; std::cout << "LOST" << std::endl; },
            .log = [](const std::string &l) { std::cout << "LOG " << l << std::endl; }});
  std::cout << "URL " << h::channel_url() << std::endl;

  if (!wait_for([] { return h::subscribed(); }, 10s)) {
    std::cout << "FAIL 没订阅上指令流" << std::endl;
    return 1;
  }
  std::cout << "SUBSCRIBED" << std::endl;

  auto id = h::server_identity(5s);
  if (!id || id->cert_pem.find("BEGIN CERTIFICATE") == std::string::npos || id->key_pem.empty() || id->unique_id.size() != 36) {
    std::cout << "FAIL 推流服务端身份不对" << std::endl;
    return 1;
  }
  std::cout << "IDENTITY ok" << std::endl;  // 私钥不打印

  const std::string fp(64, 'a');
  auto tls = h::authorize(fp, "100.64.0.9", "", false);
  std::cout << "TLS allowed=" << tls.allowed << " code=" << tls.code << std::endl;
  auto launch = h::authorize(fp, "100.64.0.9", "bogus", true);
  std::cout << "LAUNCH allowed=" << launch.allowed << " code=" << launch.code << std::endl;
  if (tls.allowed || launch.allowed) {
    std::cout << "FAIL 没有放行码却放行了" << std::endl;
    return 1;
  }

  std::cout << "WAIT_LOST" << std::endl;  // smoke.py 这时杀掉组网服务
  if (!wait_for([&] { return lost.load(); }, 15s)) {
    std::cout << "FAIL 组网服务退出后没收到 lost" << std::endl;
    return 1;
  }
  auto after = h::authorize(fp, "100.64.0.9", "", false);
  std::cout << "AFTER_LOST allowed=" << after.allowed << " code=" << after.code << std::endl;
  if (after.allowed || h::subscribed()) {
    std::cout << "FAIL 组网服务不在了还放行" << std::endl;
    return 1;
  }
  std::cout << "DONE" << std::endl;
  return 0;
}
