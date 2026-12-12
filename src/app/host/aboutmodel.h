// “关于”和自动更新的视图模型（R-014、R-015，K-12；design.md 3b「视图模型」HostModel 的关于、更新两块，
// 拆成单独一个类：和开关、权限、配对的 2 秒轮询无关，页面打开时读一次就够）。
// 关于：ipc.GetAbout（版本号、提交哈希、许可证、源码地址、第三方组件，构建时写进组网服务）。
// 更新：ipc.CheckUpdate 有新版本时设置页顶上多一张“可以更新”卡片，点“更新”调 ipc.ApplyUpdate（危险操作，组网服务下载、
// 验签、防降级、同句柄校验后启动安装程序）。安装程序随后会停掉组网服务、换上新版本，这个窗口可能被关掉，重新打开即可。
#pragma once

#include <QObject>
#include <QString>

namespace meridiandesk::app {

  /// 给 QML HostSettingsPage 的“关于”一节和“可以更新”卡片。
  class AboutModel: public QObject {
    Q_OBJECT
    /// 读到过“关于”
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    /// 本机版本号
    Q_PROPERTY(QString version READ version NOTIFY changed)
    /// 构建所用提交的哈希
    Q_PROPERTY(QString commit READ commit NOTIFY changed)
    /// 许可证（SPDX）
    Q_PROPERTY(QString license READ license NOTIFY changed)
    /// 源码地址
    Q_PROPERTY(QString sourceUrl READ sourceUrl NOTIFY changed)
    /// 第三方组件，一行：“Tailscale（BSD-3-Clause）、Sunshine（GPL-3.0-only）……”
    Q_PROPERTY(QString thirdParty READ thirdParty NOTIFY changed)
    /// 发布页上比本机新的版本号；没有新版本时为空
    Q_PROPERTY(QString updateVersion READ updateVersion NOTIFY updateChanged)
    /// 新版本的更新说明
    Q_PROPERTY(QString updateNotes READ updateNotes NOTIFY updateChanged)
    /// 正在下载、校验、启动安装程序
    Q_PROPERTY(bool updateBusy READ updateBusy NOTIFY updateChanged)
    /// 点“更新”之后给用户看的话（成功时说安装程序已启动；失败时是错误码对应的话）
    Q_PROPERTY(QString updateMessage READ updateMessage NOTIFY updateChanged)
    /// 上次点“更新”成功启动了安装程序
    Q_PROPERTY(bool updateOk READ updateOk NOTIFY updateChanged)
    /// 正在问发布页有没有新版本（“关于”里的「检查更新」转圈）
    Q_PROPERTY(bool updateChecking READ updateChecking NOTIFY updateChanged)
    /// 查过且查成了：没有新版本时“关于”才写“已是最新”
    Q_PROPERTY(bool updateChecked READ updateChecked NOTIFY updateChanged)
    /// 没查成的原因（错误码对应的话）；查成了为空
    Q_PROPERTY(QString updateProblem READ updateProblem NOTIFY updateChanged)
    /// 「检查更新」按钮旁边那句：“已是最新（21:50 查过）”或没查成的原因，带时间让每次点都看得出查过了
    Q_PROPERTY(QString updateNote READ updateNote NOTIFY updateChanged)

  public:
    /// 建好就读一次“关于”、查一次更新
    explicit AboutModel(QObject *parent = nullptr);

    bool loaded() const { return m_loaded; }
    QString version() const { return m_version; }
    QString commit() const { return m_commit; }
    QString license() const { return m_license; }
    QString sourceUrl() const { return m_sourceUrl; }
    QString thirdParty() const { return m_thirdParty; }
    QString updateVersion() const { return m_updateVersion; }
    QString updateNotes() const { return m_updateNotes; }
    bool updateBusy() const { return m_updateBusy; }
    QString updateMessage() const { return m_updateMessage; }
    bool updateOk() const { return m_updateOk; }
    bool updateChecking() const { return m_updateChecking; }
    bool updateChecked() const { return m_updateChecked; }
    QString updateProblem() const { return m_updateProblem; }
    QString updateNote() const { return m_updateNote; }

    /// 重读“关于”、重查更新（设置页每次显示时调）
    Q_INVOKABLE void refresh();
    /// 点“更新”
    Q_INVOKABLE void applyUpdate();
    /// 问组网服务有没有新版本（页面显示时自动查；正在检查或正在更新时不重复问）
    Q_INVOKABLE void checkUpdate();
    /// 点「检查更新」：查一次，查到新版本直接开始更新（用户 2026-12-11：“若是最新版本就在隔壁提示，若有新版本就自动更新”）
    Q_INVOKABLE void checkNow();
    /// 打开安装目录 licenses 文件夹（每个第三方组件的许可证原文）
    Q_INVOKABLE void openLicenses();

  signals:
    /// 关于的内容变了
    void changed();
    /// 更新卡片的内容或状态变了
    void updateChanged();

  private:
    bool m_loaded = false;
    QString m_version, m_commit, m_license, m_sourceUrl, m_thirdParty;
    QString m_updateVersion, m_updateNotes, m_updateMessage;
    bool m_updateBusy = false;
    bool m_updateOk = false;
    bool m_updateChecking = false;
    bool m_updateChecked = false;
    QString m_updateProblem, m_updateNote;
    bool m_applyWhenFound = false;  // 这次检查是点「检查更新」发起的：查到新版本就更新
  };

}  // namespace meridiandesk::app
