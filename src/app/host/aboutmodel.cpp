// “关于”和自动更新视图模型的实现（aboutmodel.h）。
#include "aboutmodel.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QStringList>
#include <QTime>
#include <QUrl>

#include "../ipc/ipcclient.h"

namespace meridiandesk::app {

  namespace {
    QString tr(const char *s) {
      return QCoreApplication::translate("about", s);
    }
  }  // namespace

  AboutModel::AboutModel(QObject *parent):
      QObject(parent) {
    refresh();
  }

  void AboutModel::refresh() {
    whenDone(ipc().GetAbout(pb::Empty()), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto a = status.isOk() ? reply->read<pb::About>() : std::nullopt;
      if (!a) {
        return;  // 连不上服务时设置页上方已经有 HostModel 的出错提示，这里不重复
      }
      QStringList parts;
      for (const pb::Component &c : a->thirdParty()) {
        parts << tr("%1（%2）").arg(c.name(), c.license());
      }
      m_version = a->version();
      m_commit = a->commit();
      m_license = a->license();
      m_sourceUrl = a->sourceUrl();
      m_thirdParty = parts.join(tr("、"));
      m_loaded = true;
      emit changed();
    });
    checkUpdate();
  }

  void AboutModel::checkUpdate() {
    // 正在更新时不问：版本号要留着给结果那句话用
    if (m_updateBusy || m_updateChecking) {
      return;
    }
    m_updateChecking = true;
    emit updateChanged();
    whenDone(ipc().CheckUpdate(pb::Empty()), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto u = status.isOk() ? reply->read<pb::UpdateInfo>() : std::nullopt;
      const QString next = u && u->available() ? u->version() : QString();
      if (next != m_updateVersion) {
        m_updateVersion = next;
        m_updateNotes = u ? u->notes() : QString();
        m_updateMessage.clear();
      }
      m_updateChecking = false;
      // 没查成要说清楚，不能写“已是最新”：装的包没带更新令牌时以前就这样误导过（2026-12-11 用户反馈）。
      // 连不上本机服务时设置页上方已有 HostModel 的出错提示，这里只说没查成
      m_updateChecked = u && u->code().isEmpty();
      m_updateProblem = !u ? tr("没查成，本机服务没回应") : u->code().isEmpty() ? QString() : codeText(u->code(), QString());
      const QString at = QTime::currentTime().toString(QStringLiteral("HH:mm"));
      m_updateNote = !m_updateProblem.isEmpty() ? tr("%1（%2 查过）").arg(m_updateProblem, at)
                     : next.isEmpty()           ? tr("已是最新（%1 查过）").arg(at)
                                                : QString();
      const bool apply = m_applyWhenFound && !next.isEmpty();
      m_applyWhenFound = false;
      emit updateChanged();
      if (apply) {
        applyUpdate();
      }
    });
  }

  void AboutModel::checkNow() {
    if (m_updateBusy || m_updateChecking) {
      return;
    }
    // 上次已经查到新版本：直接更新，不用再查一遍
    if (!m_updateVersion.isEmpty()) {
      applyUpdate();
      return;
    }
    m_applyWhenFound = true;
    checkUpdate();
  }

  void AboutModel::applyUpdate() {
    if (m_updateBusy) {
      return;
    }
    m_updateBusy = true;
    m_updateOk = false;
    m_updateMessage.clear();
    emit updateChanged();
    // 下载上百兆的安装包要一阵子；组网服务做完下载、校验、启动安装程序才回复
    whenDone(ipc().ApplyUpdate(pb::Empty()), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = status.isOk() ? reply->read<pb::Result>() : std::nullopt;
      m_updateBusy = false;
      m_updateOk = r && r->code().isEmpty();
      // 连接断了多半是安装程序已经在停服务换版本，不算失败。安装程序随后关掉本窗口，装好后重新打开
      // （Win 由新组网服务打开，R-028，node/reopen.go；Mac 由 pkg 的安装后脚本打开，packaging/mac/scripts/postinstall）
      m_updateMessage = !r || m_updateOk
        ? tr("正在安装 %1。这个窗口会先关掉，装好后 Meridian Desk 自己重新打开，不用重新登录。").arg(m_updateVersion)
        : codeText(r->code(), r->detail());
      emit updateChanged();
    });
  }

  void AboutModel::openLicenses() {
    // 打包脚本把每个组件的许可证原文放在程序旁边的 licenses 文件夹（tools/build/package_win.py）
    QDesktopServices::openUrl(QUrl::fromLocalFile(QDir(QCoreApplication::applicationDirPath()).filePath("licenses")));
  }

}  // namespace meridiandesk::app
