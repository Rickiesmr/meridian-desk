// FilePane 的实现（filepane.h，R-047）。
#include "filepane.h"

#include <QCollator>
#include <QDateTime>
#include <QFileInfo>
#include <QSet>

#include <algorithm>
#include <utility>

#include "../ipc/ipcclient.h"

namespace meridiandesk::app {

  FilePane::FilePane(FileBackend *backend, QObject *parent):
      QAbstractListModel(parent), m_backend(backend) {}

  QString FilePane::displayPath(const QString &path) {
    const bool windows = path.size() > 1 && path.at(1) == u':';
    return windows ? QString(path).replace(u'/', u'\\') : path;
  }

  void FilePane::open(const QString &path) {
    // 地址栏里手打的：带引号（资源管理器“复制文件地址”）、反斜杠、结尾多一个斜杠都认
    QString p = path.trimmed();
    if (p.size() > 1 && p.startsWith(u'"') && p.endsWith(u'"')) {
      p = p.mid(1, p.size() - 2);
    }
    if (p.size() > 1 && p.at(1) == u':') {
      p.replace(u'\\', u'/');
      if (p.size() == 2) {
        p += u'/';
      }
    }
    load(p, Way::Go);
  }

  void FilePane::up() {
    if (canUp()) {
      load(m_parent, Way::Go);
    }
  }

  void FilePane::back() {
    if (canBack()) {
      load(m_history.last(), Way::Back);
    }
  }

  void FilePane::refresh() {
    load(m_path, Way::Stay);
  }

  void FilePane::landed() {
    if (m_loading) {
      m_stale = true;
    } else {
      refresh();
    }
  }

  void FilePane::load(const QString &path, Way way) {
    const int seq = ++m_seq;
    m_loading = true;
    emit changed();
    m_backend->call(listCall(path), [this, seq, path, way](const pb::FileReply &r) {
      if (seq != m_seq) {
        return;
      }
      m_loading = false;
      const bool again = std::exchange(m_stale, false);
      if (!r.code().isEmpty()) {
        m_error = codeText(r.code(), r.detail());  // 列表留着原来的：看错一个地址不该把手上的也弄没
        emit changed();
        return;
      }
      if (way == Way::Go && path != m_path) {
        m_history << m_path;
      } else if (way == Way::Back && !m_history.isEmpty()) {
        m_history.removeLast();
      }
      const bool same = r.path() == m_path && !m_rows.isEmpty();
      m_path = r.path();  // 远端整理过的写法；“此电脑”是空的
      show(r, same);
      if (again) {
        refresh();
      }
    });
  }

  void FilePane::show(const pb::FileReply &r, bool sameFolder) {
    // 刷新时原来选的还选着
    QSet<QString> kept;
    for (const Row &row : std::as_const(m_rows)) {
      if (row.selected) {
        kept << row.entry.path();
      }
    }
    QList<Row> rows;
    for (const pb::FileEntry &e : r.entries()) {
      Row row {e, false};
      row.selected = kept.contains(e.path()) && selectable(row);
      rows << row;
    }
    sort(rows, m_path.isEmpty());
    if (sameFolder) {
      merge(rows);
    } else {
      m_anchor.clear();
      beginResetModel();
      m_rows = rows;
      endResetModel();
    }
    m_parent = r.parent();
    m_truncated = r.truncated();
    m_error.clear();
    if (m_path.isEmpty()) {
      QVariantList places {QVariantMap {{"name", tr("此电脑")}, {"path", QString()}}};
      for (const pb::FileEntry &e : r.entries()) {
        places << QVariantMap {{"name", e.name()}, {"path", e.path()}};
      }
      if (places != m_places) {
        m_places = places;
        emit placesChanged();
      }
    }
    emit changed();
    emit selectionChanged();
  }

  void FilePane::merge(const QList<Row> &rows) {
    QSet<QString> still;
    for (const Row &row : rows) {
      still << row.entry.path();
    }
    for (int i = int(m_rows.size()) - 1; i >= 0; --i) {
      if (!still.contains(m_rows.at(i).entry.path())) {
        beginRemoveRows({}, i, i);
        m_rows.removeAt(i);
        endRemoveRows();
      }
    }
    QSet<QString> had;
    for (const Row &row : std::as_const(m_rows)) {
      had << row.entry.path();
    }
    for (int i = 0; i < rows.size(); ++i) {
      const QString path = rows.at(i).entry.path();
      if (!had.contains(path)) {
        beginInsertRows({}, i, i);
        m_rows.insert(i, rows.at(i));
        endInsertRows();
        continue;
      }
      if (m_rows.at(i).entry.path() != path) {  // 改过大小、时间，排到别处去了
        int from = i + 1;
        while (m_rows.at(from).entry.path() != path) {
          ++from;
        }
        beginMoveRows({}, from, from, {}, i);
        m_rows.move(from, i);
        endMoveRows();
      }
      const pb::FileEntry &old = m_rows.at(i).entry, &now = rows.at(i).entry;
      if (old.size() != now.size() || old.modifiedMs() != now.modifiedMs() || old.kind() != now.kind()) {
        m_rows[i] = rows.at(i);
        emit dataChanged(index(i), index(i));
      }
    }
  }

  void FilePane::sort(QList<Row> &rows, bool places) const {
    if (places) {
      return;  // 常用文件夹在前、磁盘在后，对方给的就是这个顺序
    }
    QCollator names;
    names.setNumericMode(true);  // “第 2 章”排在“第 10 章”前面，和资源管理器一样
    names.setCaseSensitivity(Qt::CaseInsensitive);
    const auto type = [](const Row &r) { return QFileInfo(r.entry.name()).suffix().toLower(); };
    std::stable_sort(rows.begin(), rows.end(), [&](const Row &a, const Row &b) {
      const bool da = a.entry.kind() == u"dir", db = b.entry.kind() == u"dir";
      if (da != db) {
        return da;  // 文件夹总在前面，倒着排也一样
      }
      const Row &x = m_ascending ? a : b, &y = m_ascending ? b : a;
      if (m_sortKey == u"date" && x.entry.modifiedMs() != y.entry.modifiedMs()) {
        return x.entry.modifiedMs() < y.entry.modifiedMs();
      }
      if (m_sortKey == u"size" && x.entry.size() != y.entry.size()) {
        return x.entry.size() < y.entry.size();
      }
      if (m_sortKey == u"type") {
        if (const int c = names.compare(type(x), type(y)); c != 0) {
          return c < 0;
        }
      }
      return names.compare(x.entry.name(), y.entry.name()) < 0;
    });
  }

  void FilePane::sortBy(const QString &key) {
    m_ascending = m_sortKey == key ? !m_ascending : true;
    m_sortKey = key;
    beginResetModel();
    sort(m_rows, m_path.isEmpty());
    endResetModel();
    emit changed();
  }

  bool FilePane::activate(int row) {
    if (row < 0 || row >= m_rows.size() || m_rows.at(row).entry.kind() == u"file") {
      return false;
    }
    load(m_rows.at(row).entry.path(), Way::Go);
    return true;
  }

  void FilePane::makeDir(const QString &name) {
    if (m_path.isEmpty() || name.trimmed().isEmpty()) {
      return;
    }
    m_backend->call(makeDirCall(m_path, name.trimmed()), [this](const pb::FileReply &r) {
      if (r.code().isEmpty()) {
        refresh();
      } else {
        m_error = codeText(r.code(), r.detail());
        emit changed();
      }
    });
  }

  bool FilePane::selectable(const Row &r) const {
    return r.entry.kind() == u"file" || r.entry.kind() == u"dir";
  }

  void FilePane::touched(int first, int last) {
    emit dataChanged(index(first), index(last), {Selected});
    emit selectionChanged();
  }

  void FilePane::toggle(int row) {
    if (row >= 0 && row < m_rows.size() && selectable(m_rows.at(row))) {
      m_rows[row].selected = !m_rows.at(row).selected;
      m_anchor = m_rows.at(row).entry.path();
      touched(row, row);
    }
  }

  void FilePane::pick(int row, bool extend) {
    if (row < 0 || row >= m_rows.size()) {
      return;
    }
    if (!extend) {
      m_anchor = m_rows.at(row).entry.path();
    }
    const int from = anchorRow(), lo = std::min(from, row), hi = std::max(from, row);
    for (int i = 0; i < m_rows.size(); ++i) {
      m_rows[i].selected = i >= lo && i <= hi && selectable(m_rows.at(i));
    }
    touched(0, int(m_rows.size()) - 1);
  }

  void FilePane::selectAll(bool on) {
    if (m_rows.isEmpty()) {
      return;
    }
    for (Row &r : m_rows) {
      r.selected = on && selectable(r);
    }
    touched(0, int(m_rows.size()) - 1);
  }

  int FilePane::anchorRow() const {
    const auto it = std::find_if(m_rows.begin(), m_rows.end(), [this](const Row &r) { return r.entry.path() == m_anchor; });
    return it == m_rows.end() ? 0 : int(it - m_rows.begin());
  }

  void FilePane::reset() {
    ++m_seq;  // 还在路上的结果不要了
    beginResetModel();
    m_rows.clear();
    endResetModel();
    m_history.clear();
    m_path.clear();
    m_parent.clear();
    m_error.clear();
    m_places.clear();
    m_anchor.clear();
    m_loading = m_truncated = m_stale = false;
    emit changed();
    emit selectionChanged();
    emit placesChanged();
  }

  QList<pb::FileEntry> FilePane::selection() const {
    QList<pb::FileEntry> out;
    for (const Row &r : m_rows) {
      if (r.selected) {
        out << r.entry;
      }
    }
    return out;
  }

  int FilePane::selectedCount() const {
    return int(std::count_if(m_rows.begin(), m_rows.end(), [](const Row &r) { return r.selected; }));
  }

  int FilePane::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_rows.size());
  }

  QVariant FilePane::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_rows.size()) {
      return {};
    }
    const Row &r = m_rows.at(index.row());
    const pb::FileEntry &e = r.entry;
    switch (role) {
      case Name:
        return e.name();
      case Path:
        return e.path();
      case Kind:
        return e.kind();
      case Selected:
        return r.selected;
      case IsFile:
        return e.kind() == u"file";
      case SizeText:
        return e.kind() == u"file" ? sizeText(qint64(e.size())) : QString();
      case DateText:
        return e.modifiedMs() == 0 ? QString() : QDateTime::fromMSecsSinceEpoch(e.modifiedMs()).toString(QStringLiteral("yyyy/M/d HH:mm"));
      case TypeText: {
        if (e.kind() == u"drive") {
          return tr("磁盘");
        }
        const QString ext = QFileInfo(e.name()).suffix().toUpper();
        return e.kind() != u"file" ? tr("文件夹") : ext.isEmpty() || ext.size() > 8 ? tr("文件") : tr("%1 文件").arg(ext);
      }
      default:
        return {};
    }
  }

  QHash<int, QByteArray> FilePane::roleNames() const {
    return {{Name, "name"}, {Path, "path"}, {Kind, "kind"}, {DateText, "dateText"}, {TypeText, "typeText"},
            {SizeText, "sizeText"}, {Selected, "selected"}, {IsFile, "isFile"}};
  }

}  // namespace meridiandesk::app
