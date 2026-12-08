// 实验 E5 用的假授权服务（specs/001-一体化远控/design.md「请求控制和放行」第 4、5 条）。
//
// 只为证明推流进程（Sunshine）里的两处挂钩能按设计放行，不是正式实现：
// 正式实现里这些规则在组网服务 admission/，推流进程经 hostctl.AuthorizeStream 去问。
// 这里把同样的规则写在进程内，放行码由测试脚本写进文件 ONEDESK_E5_GRANTS（模拟组网服务发放行码）。
//
// 文件每行一条：`<证书指纹> <组网地址> <放行码>`；一行 `end` 表示结束当前会话。
#pragma once

#include <cstdlib>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

namespace onedesk_e5 {

  /// 是否开了实验模式（设置了环境变量 ONEDESK_E5_GRANTS）。
  inline bool enabled() {
    return std::getenv("ONEDESK_E5_GRANTS") != nullptr;
  }

  /// 证书 DER 的 SHA-256，小写十六进制（和 hostctl.AuthorizeStreamRequest.client_cert_sha256 一致）。
  inline std::string fingerprint(X509 *cert) {
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int n = 0;
    if (!cert || X509_digest(cert, EVP_sha256(), md, &n) != 1) {
      return {};
    }
    static const char *hex = "0123456789abcdef";
    std::string out;
    for (unsigned int i = 0; i < n; ++i) {
      out.push_back(hex[md[i] >> 4]);
      out.push_back(hex[md[i] & 0xf]);
    }
    return out;
  }

  /// 从 PEM 文本算指纹（launch 处理函数里只拿得到 PEM）。
  inline std::string fingerprint_pem(const std::string &pem) {
    BIO *bio = BIO_new_mem_buf(pem.data(), (int) pem.size());
    X509 *cert = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    auto fp = fingerprint(cert);
    X509_free(cert);
    return fp;
  }

  struct grant_t {
    std::string fp, addr, token;
  };

  struct state_t {
    std::mutex m;
    std::set<std::string> used;  // 用过的放行码
    std::string session_fp, session_addr;  // 会话绑定
    bool ended_seen = false;
  };

  inline state_t &state() {
    static state_t s;
    return s;
  }

  inline std::vector<grant_t> read_grants(bool &end) {
    std::vector<grant_t> out;
    end = false;
    std::ifstream f(std::getenv("ONEDESK_E5_GRANTS"));
    std::string line;
    while (std::getline(f, line)) {
      if (line.rfind("end", 0) == 0) {
        end = true;
        continue;
      }
      std::istringstream ss(line);
      grant_t g;
      if (ss >> g.fp >> g.addr >> g.token) {
        out.push_back(g);
      }
    }
    return out;
  }

  /// 设计里 AuthorizeStream 的规则。reason 写进日志。
  inline bool authorize(const std::string &fp, const std::string &addr, const std::string &token, bool is_launch, std::string &reason) {
    auto &s = state();
    std::lock_guard lk(s.m);
    bool end = false;
    auto grants = read_grants(end);
    if (end && !s.ended_seen) {
      s.session_fp.clear();
      s.session_addr.clear();
      s.ended_seen = true;
    }
    if (!end) {
      s.ended_seen = false;
    }

    if (!s.session_fp.empty()) {
      if (s.session_fp == fp && s.session_addr == addr) {
        reason = "会话内（指纹+地址已绑定）";
        return true;
      }
      reason = "BUSY：已有别的会话";
      return false;
    }

    for (auto &g : grants) {
      if (g.fp != fp || g.addr != addr || s.used.count(g.token)) {
        continue;
      }
      if (!is_launch) {
        reason = "有未用的放行码，放行非开流请求";
        return true;
      }
      if (g.token == token) {
        s.used.insert(token);
        s.session_fp = fp;
        s.session_addr = addr;
        reason = "放行码有效，用掉并绑定会话";
        return true;
      }
    }
    reason = is_launch ? "GRANT_INVALID：开流没有有效放行码" : "GRANT_INVALID：没有会话也没有放行码";
    return false;
  }
}  // namespace onedesk_e5
