// 登录等待页里“自己去浏览器登录”的一块（R-032 的补充，2026-12-14 用户：浏览器可能没自动跳出来，要能复制链接
// 自己去浏览器登录，软件自动识别）：一句说明、登录链接本身（能选中）、「复制登录链接」。
// 系统说浏览器打不开时说明改红字、复制按钮变主按钮。登录好了不用回来点：组网服务报已登录，向导自己往下走（WizardModel.loginState）。
// 从 LoginWaiting.qml 拆出来：那一页超过 200 行（docs/standards/frontend.md）。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// 这次登录的浏览器地址
    property string url
    /// 系统没能打开浏览器（WizardModel.browserFailed）
    property bool browserFailed: false
    /// 点了「复制登录链接」：由页面把地址放进剪贴板（WizardModel.copyLink）
    signal copy()

    spacing: Theme.space3

    Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: root.browserFailed ? Theme.red : Theme.text2
        lineHeight: 1.3
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        text: root.browserFailed
              ? qsTr("浏览器没能自动打开。复制下面的链接，粘到任意浏览器的地址栏里打开登录，登录好了这里自动继续。")
              : qsTr("浏览器没弹出来，或想换个浏览器登录：复制下面的链接，粘到浏览器地址栏里打开。登录好了这里自动继续。")
    }

    Item {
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
                anchors.fill: parent
                anchors.leftMargin: Theme.space2
                anchors.rightMargin: Theme.space2
                verticalAlignment: TextInput.AlignVCenter
                readOnly: true
                selectByMouse: true
                color: Theme.text2
                font.family: Theme.fontMono
                font.pixelSize: Theme.fontFootnote
                text: root.url
                Accessible.name: qsTr("登录链接")
            }
        }
        OdButton {
            id: copyBtn
            anchors.right: parent.right
            small: true
            kind: root.browserFailed ? "primary" : "normal"
            text: copied.running ? qsTr("已复制") : qsTr("复制登录链接")
            onClicked: { root.copy(); copied.restart() }
            Timer { id: copied; interval: 2000 }
        }
    }
}
