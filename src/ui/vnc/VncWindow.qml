// 内置 VNC 查看器窗口（R-010、D-12，K-08b）：Win 控制 Mac 的兜底远程桌面。DevicesPage 收到 DevicesModel.vncRequested 时建一扇，关窗即断开。
// 先填那台 Mac 的登录账号和密码（不保存，只交给这一次认证），连上后画面铺满窗口、等比缩放；断开后可以重新连接。
// 只在 Win 版里有（meridiandesk.pri 的 MERIDIANDESK_VNC）：Mac 控制 Mac 用系统的屏幕共享。
import QtQuick
import QtQuick.Window
import meridiandesk.theme
import meridiandesk.vnc
import "../base"

Window {
    id: win

    /// 那台 Mac 的名字（标题和登录卡片上显示）
    property string deviceName
    /// 组网地址，开发时可带端口
    property string address

    // 打开时按最小尺寸的 1.6 倍（约 1216 × 832），Mac 的 16:10 屏幕铺满时上下留边少
    width: Theme.sizeWindowMinWidth * 1.6
    height: Theme.sizeWindowMinHeight * 1.6
    minimumWidth: Theme.sizeWindowMinWidth
    minimumHeight: Theme.sizeWindowMinHeight
    visible: true
    transientParent: null  // 由设备页建出来，但不跟着主窗口置顶、最小化
    title: qsTr("%1 的屏幕").arg(deviceName)
    color: session.state === "connected" ? "black" : Theme.window

    onClosing: {
        session.close()
        win.destroy()
    }

    VncSession {
        id: session
        onStateChanged: {
            if (state === "connected") {
                view.forceActiveFocus()
                pass.text = ""  // 认证用过了，框里的也清掉
            }
        }
    }

    function connectNow() {
        if (user.text && pass.text)
            session.open(win.address, user.text, pass.text)
    }

    VncView {
        id: view
        anchors.fill: parent
        session: session
        visible: session.state === "connected"
        focus: visible
    }

    // 登录卡片：没连、连接中、失败、断开时显示
    Rectangle {
        visible: session.state !== "connected"
        anchors.centerIn: parent
        width: Theme.sizeInspector
        height: column.implicitHeight + Theme.space6 * 2
        radius: Theme.radiusGroup
        color: Theme.card
        border.width: 1
        border.color: Theme.hairline

        Column {
            id: column
            anchors.fill: parent
            anchors.margins: Theme.space6
            spacing: Theme.space3

            Text {
                width: parent.width
                text: qsTr("登录 %1").arg(win.deviceName)
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontTitle3
                font.weight: Theme.weightSemibold
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                text: qsTr("输入这台 Mac 的登录账号和开机密码。密码只用来这一次登录，不会保存。")
                color: Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                wrapMode: Text.WordWrap
            }
            OdTextField {
                id: user
                width: parent.width
                placeholder: qsTr("账号（用户名）")
                onAccepted: pass.focusInput()
                Component.onCompleted: focusInput()
            }
            OdTextField {
                id: pass
                width: parent.width
                placeholder: qsTr("密码")
                password: true
                onAccepted: win.connectNow()
            }
            // 失败、断开的原因（文字在 VncSession，对应 errors.md 的 vnc_* 行）
            Text {
                width: parent.width
                visible: text !== ""
                text: session.state === "failed" || session.state === "closed" ? session.message : ""
                color: session.state === "failed" ? Theme.red : Theme.text2
                // 读屏要念出失败原因：做成提示消息（Qt 的 Text 默认不进无障碍树）
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                wrapMode: Text.WordWrap
            }
            OdButton {
                width: parent.width
                kind: "primary"
                text: session.state === "closed" ? qsTr("重新连接") : qsTr("连接")
                loading: session.state === "connecting"
                enabled: user.text !== "" && pass.text !== ""
                onClicked: win.connectNow()
            }
        }
    }
}
