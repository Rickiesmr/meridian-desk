// 自动码率接到真的串流上（R-045）：把收包情况喂给 ratecontrol.h 的规则，算出来的码率经控制流发给被控端
// （moonlight 补丁 video-ticks），每 10 秒写一行日志，记住每台电脑稳在多少。
// 全在自己的线程上做：主线程在串流时被 SDL 的事件循环占着，Qt 的事件要等它转到；收包线程又不能停。
// 被控端不认得改码率（0.1.50 之前的版本、别家的 Sunshine）时只写日志，码率照开流时谈的。
#pragma once

#include <QObject>
#include <QThread>
#include <atomic>

class Session;

namespace meridiandesk::app {

  /// SessionModel 有一个，跟着每次开流（重开流、调画质也算）自动开始和停
  class RateLink: public QObject {
    Q_OBJECT

  public:
    /// 起好自己的线程，等 follow
    explicit RateLink(QObject *parent = nullptr);
    ~RateLink() override;

    /// 开流前调：session 连上就开始，结束就停。hostId 是被控端推流进程的编号（NvComputer.uuid，连接码直连的也有），
    /// 用来记住稳在多少；ceilingKbps、fps 是这次谈的码率和帧率
    void follow(Session *session, const QString &hostId, int ceilingKbps, int fps);

    /// 这台没在看（specs/006 R-604）：让被控端降到 1.5 兆，回来时从离开前的码率接着算
    void setBackground(bool background);

    /// 现在让被控端用的码率；没在串流、被控端不支持时是 0
    int kbps() const {
      return m_kbps;
    }

  signals:
    /// kbps() 变了
    void changed();

  private:
    class Worker;

    QThread m_thread;
    Worker *m_worker;
    std::atomic<int> m_kbps {0};
  };

}  // namespace meridiandesk::app
