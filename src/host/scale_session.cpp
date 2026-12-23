// scale_session.h 的实现：改过的屏幕各占一条，改之前先整份落盘，改回或作废后再整份落盘。
#include "scale_session.h"

#include <algorithm>
#include <utility>

namespace meridiandesk::host {

  scale_session_t::scale_session_t(scale_io_t io, std::vector<scale_change_t> left_over):
      io_(std::move(io)) {
    for (auto &c : left_over) {
      entries_.push_back({std::move(c), true});
    }
  }

  bool scale_session_t::change(const std::string &monitor, const scale_value_t &value) {
    const auto now = io_.read(monitor);
    if (!now) {
      return false;
    }
    if (*now == value) {
      return true;
    }
    // 现在这档是我们改成的，就还欠着更早的那档；不是，说明电脑前的人在两次之间自己调过，他要的是现在这档
    const auto ours = [&](const entry_t &e) { return e.change.monitor == monitor && e.change.ours == *now; };
    const auto last = std::find_if(entries_.begin(), entries_.end(), ours);
    const auto original = last == entries_.end() ? *now : last->change.original;

    const auto before = entries_;
    auto after = entries_;
    std::erase_if(after, [&](const entry_t &e) { return e.change.monitor == monitor; });
    auto during = after;
    // 改的过程中新旧两条都留在磁盘上：这时被杀，屏幕停在哪一档都有一条对得上，下次启动照样改回。只留新的那条，
    // 系统还没来得及改就会被当成电脑前的人改过，再也不改回
    if (last != entries_.end()) {
      during.push_back(*last);
    }
    during.push_back({{monitor, original, value}, false});  // due 为 false：新会话又用上了这块屏幕，等它结束再改回
    if (original != value) {
      after.push_back(during.back());
    }  // 不然就是调回了原来那档，之后电脑前的人怎么调都和我们无关

    if (!store(during)) {
      return false;
    }
    if (!io_.set(monitor, value)) {
      store(before);
      return false;
    }
    if (after.size() != during.size()) {
      store(std::move(after));
    }
    return true;
  }

  int scale_session_t::end() {
    for (auto &e : entries_) {
      e.due = true;
    }
    return retry();
  }

  int scale_session_t::retry() {
    int restored = 0;
    std::vector<entry_t> left;
    for (const auto &e : entries_) {
      if (!e.due) {
        left.push_back(e);
        continue;
      }
      const auto now = io_.read(e.change.monitor);
      if (!now) {
        left.push_back(e);  // 屏幕此刻不在：显示器睡着时常见，醒来再改
      } else if (*now == e.change.ours) {
        if (io_.set(e.change.monitor, e.change.original)) {
          ++restored;
        } else {
          left.push_back(e);
        }
      }
    }
    if (left.size() != entries_.size()) {
      store(std::move(left));
    }
    return restored;
  }

  bool scale_session_t::store(std::vector<entry_t> next) {
    std::vector<scale_change_t> changes;
    for (const auto &e : next) {
      changes.push_back(e.change);
    }
    if (!io_.save(changes)) {
      return false;
    }
    entries_ = std::move(next);
    return true;
  }

}  // namespace meridiandesk::host
