// 登录组网的等待页（R-032；design.md 3b LoginWaiting）：点了“用 Tailscale 账号登录”、浏览器里还没授权完时，
// 向导第 1 步显示这张卡片，代替原来一句话的提示。
// 登录本身仍在系统浏览器里做（spec.md 2026-12-11 用户定：Tailscale 没有跳过它登录页的办法，嵌进窗口会被 Google 拦），
// 所以这里只做三件事：说清浏览器里要点什么、还剩多少时间、浏览器没开对时的出路（再打开、复制链接到别的浏览器、取消）。
import QtQuick
import meridiandesk.theme
import meridiandesk.app
import "../base"

Rectangle {
    id: root

    /// 账号和登录进度（loginUrl、loginDeadline、reopen、copyLink、cancelLogin）
    required property WizardModel account

    /// 已经拿到登录地址（浏览器已打开）；拿到之前按钮灰着
    readonly property bool ready: account.loginUrl !== ""
    /// 现在的时刻（毫秒），倒计时用，每秒刷新
    property real now: Date.now()
    /// 离 5 分钟时限还剩几秒
    readonly property int secondsLeft: Math.max(0, Math.ceil((account.loginDeadline - now) / 1000))
    /// 这张卡片出现的时刻（毫秒）；等了 slowAfter 还没拿到登录地址就写明可能的原因
    property real shownAt: Date.now()
    /// 2026-12-14 同事的 Mac 一直停在“正在准备登录页…”、两个按钮灰着，界面不说为什么。组网服务正常时一两秒就有地址
    readonly property int slowAfter: 20000
    readonly property bool slow: !ready && now - shownAt > slowAfter
    onVisibleChanged: if (visible) shownAt = Date.now()

    width: parent ? parent.width : 0
    height: col.implicitHeight + Theme.space4 * 2
    radius: Theme.radiusGroup
    color: Theme.card
    border.width: 1
    border.color: Theme.hairline

    // 倒计时每秒刷一次；看不见时不跑
    Timer {
        interval: 1000
        repeat: true
        running: root.visible && (root.account.loginDeadline > 0 || !root.ready)
        triggeredOnStart: true
        onTriggered: root.now = Date.now()
    }

    Column {
        id: col
        x: Theme.space4
        y: Theme.space4
        width: parent.width - Theme.space4 * 2
        spacing: Theme.space3

        Item {
            width: parent.width
            height: title.implicitHeight

            Rectangle {  // 在等的小圆点，慢慢呼吸
                id: dot
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.space2
                height: width
                radius: width / 2
                color: Theme.accent
                SequentialAnimation on opacity {
                    running: root.visible && !reducedMotion
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.25; duration: Theme.durationBreathe / 2; easing.type: Easing.InOutSine }
                    NumberAnimation { to: 1; duration: Theme.durationBreathe / 2; easing.type: Easing.InOutSine }
                }
            }
            Text {
                id: title
                anchors.left: dot.right
                anchors.leftMargin: Theme.space2
                anchors.right: remain.left
                elide: Text.ElideRight
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCallout
                font.weight: Theme.weightSemibold
                text: root.ready ? qsTr("等你在浏览器里登录") : qsTr("正在准备登录页…")
            }
            Text {
                id: remain
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: root.ready
                color: Theme.text3
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                font.features: { "tnum": 1 }  // 等宽数字：倒计时跳动时不左右晃
                text: qsTr("还剩 %1:%2").arg(Math.floor(root.secondsLeft / 60)).arg(String(root.secondsLeft % 60).padStart(2, "0"))
            }
        }

        Text {  // 等太久还没拿到登录地址：说清多半卡在哪、怎么办
            visible: root.slow
            width: parent.width
            wrapMode: Text.Wrap
            color: Theme.red
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
            text: qsTr("等了 20 秒还没拿到登录页。多半是这台电脑连不上 Tailscale 的登录服务器：公司网络拦了，或开着代理软件（Clash、Surge 等）、Tailscale 官方客户端。先退出它们或换个网络，再点「取消」重新登录。")
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        Rectangle { width: parent.width; height: 1; color: Theme.hairline }

        Repeater {
            // 浏览器里依次要做的事（Tailscale 登录页：选账号 → Connect 这台设备）
            model: [
                [qsTr("选一个账号登录"), qsTr("Google、微软、苹果或 GitHub 账号都行。家里每台电脑登录同一个账号，才会出现在彼此的列表里。")],
                [qsTr("点「Connect」"), qsTr("页面问要不要把这台电脑加进你的网络时点它。")],
                [qsTr("回到这里"), qsTr("登录好了这里自动继续，浏览器那一页可以关掉。")]
            ]
            delegate: Row {
                /// [标题, 说明]
                required property var modelData
                /// 第几步（从 0 数）
                required property int index
                width: col.width
                spacing: Theme.space3

                Rectangle {
                    width: Theme.space5
                    height: width
                    radius: width / 2
                    color: Theme.tintBlue
                    Text {
                        anchors.centerIn: parent
                        color: Theme.accent
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontFootnote
                        font.weight: Theme.weightSemibold
                        text: index + 1
                    }
                }
                Column {
                    width: parent.width - Theme.space5 - Theme.space3
                    spacing: Theme.space1 / 2
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        color: Theme.text1
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        font.weight: Theme.weightMedium
                        text: modelData[0]
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        color: Theme.text2
                        lineHeight: 1.3
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontFootnote
                        text: modelData[1]
                    }
                }
            }
        }

        Rectangle { width: parent.width; height: 1; color: Theme.hairline }

        // 手动登录的出路（2026-12-14 用户：浏览器可能没自动跳出来，要能复制链接自己去浏览器登录，软件自动识别）：
        // 拿到地址就把链接本身摆出来（能选中），旁边一个「复制登录链接」；系统说浏览器打不开时这段话改成红字、复制按钮变主按钮。
        // 登录好了不用回来点什么：组网服务报已登录，向导自己往下走（WizardModel.loginState）。
        Text {
            visible: root.ready
            width: parent.width
            wrapMode: Text.Wrap
            color: root.account.browserFailed ? Theme.red : Theme.text2
            lineHeight: 1.3
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
            text: root.account.browserFailed
                  ? qsTr("浏览器没能自动打开。复制下面的链接，粘到任意浏览器的地址栏里打开登录，登录好了这里自动继续。")
                  : qsTr("浏览器没弹出来，或想换个浏览器登录：复制下面的链接，粘到浏览器地址栏里打开。登录好了这里自动继续。")
        }

        Item {
            visible: root.ready
            width: parent.width
            height: copyBtn.implicitHeight

            Rectangle {  // 登录链接本身：只读、能选中，复制按钮失灵时也能手动选了复制
                anchors.left: parent.left
                anchors.right: copyBtn.left
                anchors.rightMargin: Theme.space2
                height: parent.height
                radius: Theme.radiusControl
                color: Theme.field
                clip: true
                TextInput {
                    id: linkText
                    anchors.fill: parent
                    anchors.leftMargin: Theme.space2
                    anchors.rightMargin: Theme.space2
                    verticalAlignment: TextInput.AlignVCenter
                    readOnly: true
                    selectByMouse: true
                    color: Theme.text2
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.fontFootnote
                    text: root.account.loginUrl
                    Accessible.name: qsTr("登录链接")
                }
            }
            OdButton {
                id: copyBtn
                anchors.right: parent.right
                small: true
                kind: root.account.browserFailed ? "primary" : "normal"
                text: copied.running ? qsTr("已复制") : qsTr("复制登录链接")
                onClicked: { root.account.copyLink(); copied.restart() }
                Timer { id: copied; interval: 2000 }
            }
        }

        Item {
            width: parent.width
            height: reopen.implicitHeight

            OdButton {
                id: reopen
                small: true
                enabled: root.ready
                text: qsTr("没看到浏览器？再打开一次")
                onClicked: root.account.reopen()
            }
            OdButton {
                anchors.right: parent.right
                small: true
                text: qsTr("取消")
                onClicked: root.account.cancelLogin()
            }
        }
    }
}
