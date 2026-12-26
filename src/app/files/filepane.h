// 文件传输窗口的一半（R-047）：某台电脑的一个文件夹里有什么、选了哪些、怎么排。左边是本机、右边是远端，
// 差别只在 FileBackend。列表自己是 QAbstractListModel：一个文件夹可能有几千项，用数组每勾一个就全部重建。
#pragma once

#include <QAbstractListModel>
#include <QStringList>
#include <QVariantList>

#include "filebackend.h"

namespace meridiandesk::app {

  /// 一台电脑正在看的文件夹。
  class FilePane: public QAbstractListModel {
    Q_OBJECT
    /// 正在看的文件夹（"/" 分隔的绝对路径）；空 = “此电脑”
    Q_PROPERTY(QString path READ path NOTIFY changed)
    /// 界面上写的路径：Windows 的写成 D:\资料
    Q_PROPERTY(QString pathText READ pathText NOTIFY changed)
    /// 正在读
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    /// 读不出来时的原因；没事为空
    Q_PROPERTY(QString error READ error NOTIFY changed)
    /// 东西太多，只列了前面的
    Q_PROPERTY(bool truncated READ truncated NOTIFY changed)
    Q_PROPERTY(bool canUp READ canUp NOTIFY changed)
    Q_PROPERTY(bool canBack READ canBack NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    /// 选了几个（只有文件和文件夹能选，磁盘和常用文件夹不能）
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    /// 位置菜单：[{ name, path }]，第一项是“此电脑”
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged)
    /// 按哪一列排：name / date / type / size；ascending 是从小到大
    Q_PROPERTY(QString sortKey READ sortKey NOTIFY changed)
    Q_PROPERTY(bool ascending READ ascending NOTIFY changed)

  public:
    enum Role { Name = Qt::UserRole + 1, Path, Kind, DateText, TypeText, SizeText, Selected, IsFile };

    /// backend 归别人，要比本对象活得长
    explicit FilePane(FileBackend *backend, QObject *parent = nullptr);

    /// 打开一个文件夹；空 = “此电脑”。读到之前还显示原来的
    Q_INVOKABLE void open(const QString &path);
    /// 到上一级
    Q_INVOKABLE void up();
    /// 回到刚才看的
    Q_INVOKABLE void back();
    /// 重读这个文件夹
    Q_INVOKABLE void refresh();
    /// 双击一行：文件夹、磁盘就进去，文件没反应（返回 false）
    Q_INVOKABLE bool activate(int row);
    /// 在这个文件夹里新建一个，名字写不了时原因在 error
    Q_INVOKABLE void makeDir(const QString &name);
    /// 勾上或去掉一行
    Q_INVOKABLE void toggle(int row);
    /// 只选这一行；extend 时从上次点的一直选到这里（Shift）
    Q_INVOKABLE void pick(int row, bool extend);
    /// 全选或全不选
    Q_INVOKABLE void selectAll(bool on);
    /// 点表头：同一列再点一次反过来
    Q_INVOKABLE void sortBy(const QString &key);
    /// 最后点的那一行现在是第几行；它不在了就是第一行
    Q_INVOKABLE int anchorRow() const;
    /// 有文件传进了这个文件夹：正在读就等读完再刷新，不能把用户刚点的那一次顶掉
    void landed();
    /// 清空，回到刚建好的样子（会话结束）
    void reset();

    /// 选中的东西
    QList<pb::FileEntry> selection() const;

    /// 以下三个是 QAbstractListModel 的
    int rowCount(const QModelIndex &parent = {}) const override;
    /// 同上
    QVariant data(const QModelIndex &index, int role) const override;
    /// 同上
    QHash<int, QByteArray> roleNames() const override;

    QString path() const { return m_path; }
    QString pathText() const { return displayPath(m_path); }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    bool truncated() const { return m_truncated; }
    bool canUp() const { return !m_path.isEmpty(); }
    bool canBack() const { return !m_history.isEmpty(); }
    int count() const { return int(m_rows.size()); }
    /// 见 selectedCount 属性
    int selectedCount() const;
    QVariantList places() const { return m_places; }
    QString sortKey() const { return m_sortKey; }
    bool ascending() const { return m_ascending; }

    /// 路径的界面写法
    static QString displayPath(const QString &path);

  signals:
    /// 文件夹、读取状态、排序变了
    void changed();
    /// 选中的变了
    void selectionChanged();
    /// 位置菜单变了
    void placesChanged();

  private:
    /// 列表的一行
    struct Row {
      pb::FileEntry entry;
      bool selected = false;
    };
    /// 怎么走到一个文件夹的，决定“返回”的历史怎么记
    enum class Way {
      Go,  ///< 进去：现在这个记进历史
      Back,  ///< 返回：历史去掉最后一个
      Stay  ///< 刷新
    };
    /// 读一个文件夹；历史等读成了才动，没读成还能再试
    void load(const QString &path, Way way);
    /// 把读到的摆上列表
    void show(const pb::FileReply &r, bool sameFolder);
    /// 把 m_rows 一行一行改成 rows：只动变了的，滚动位置、键盘停的那行都不会跳
    void merge(const QList<Row> &rows);
    /// 按 m_sortKey 排
    void sort(QList<Row> &rows, bool places) const;
    /// 能不能选：磁盘和常用文件夹不能
    bool selectable(const Row &r) const;
    /// 这几行的选中变了，告诉界面
    void touched(int first, int last);

    FileBackend *m_backend;
    QList<Row> m_rows;
    QStringList m_history;
    QString m_path, m_parent, m_error;
    QVariantList m_places;
    QString m_sortKey = QStringLiteral("name");
    bool m_ascending = true, m_loading = false, m_truncated = false;
    bool m_stale = false;  // 读的时候又有文件传进来，读完再刷新一次
    QString m_anchor;  // Shift 连选的起点（路径：行号会随刷新、排序变）
    int m_seq = 0;  // 第几次读：点得快时只认最后一次的结果
  };

}  // namespace meridiandesk::app
