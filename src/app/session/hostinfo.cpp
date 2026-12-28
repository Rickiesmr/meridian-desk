// 等对方推流进程起来的实现（hostinfo.h）。
#include "hostinfo.h"

#include <QElapsedTimer>
#include <QThread>

#include "backend/nvhttp.h"

namespace meridiandesk::app {

  QString waitServerInfo(NvHTTP &http, const std::atomic_bool &stop, const std::function<void()> &onWaiting, int limitMs) {
    constexpr int RETRY_MS = 500;  // 被拒绝是立刻返回的，隔一下再试；没回应的那种 NvHTTP 自己已经等了 5 秒
    QElapsedTimer clock;
    clock.start();
    for (bool first = true;; first = false) {
      try {
        const QString info = http.getServerInfo(NvHTTP::NVLL_VERBOSE);
        if (!first) {
          qInfo() << "meridiandesk: 对方推流服务起来了，等了" << clock.elapsed() << "毫秒";
        }
        return info;
      } catch (const QtNetworkReplyException &) {
        if (stop || clock.elapsed() + RETRY_MS >= limitMs) {
          throw;
        }
      }
      if (first) {
        onWaiting();
      }
      QThread::msleep(RETRY_MS);
    }
  }

}  // namespace meridiandesk::app
