// 推流进程里算客户端证书指纹：SHA-256(DER)，小写十六进制，和 hostctl.AuthorizeStreamRequest.client_cert_sha256、
// 控制端 ipc.ConnectRequest.stream_client_cert_sha256 是同一个值（src/protocol/hostctl.proto）。
// 单独成一个只依赖 OpenSSL 的头文件：Sunshine 本来就用 OpenSSL，挂钩处包含它不会引入 Qt。
#pragma once

#include <memory>
#include <string>

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

namespace meridiandesk::host {

  /// 证书 DER 的 SHA-256；cert 为空或出错时返回空串（调用方按“不放行”处理）。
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

  /// 从 PEM 文本算指纹（开流处理函数和会话里只有 PEM）。
  inline std::string fingerprint_pem(const std::string &pem) {
    std::unique_ptr<BIO, decltype(&BIO_free)> bio {BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), &BIO_free};
    if (!bio) {
      return {};
    }
    std::unique_ptr<X509, decltype(&X509_free)> cert {PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr), &X509_free};
    const auto fp = fingerprint(cert.get());
    return fp;
  }

}  // namespace meridiandesk::host
