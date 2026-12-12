// 收到远程协助邀请的横幅（R-029）：从主窗口内容区顶上滑下来。两种样子：
// incoming —— 别人发来的邀请：“去接受”（浏览器打开链接）和“忽略”；
// own —— 自己刚点过「邀请别人控制」后复制的链接：只说“已复制，发给对方即可”，几秒后自己收起。
import QtQuick
import QtQuick.Effects
import meridiandesk.theme
import "../base"

Rectangle {
    id: root

    /// "" 不显示、"incoming" 收到邀请、"own" 自己的链接已复制
    property string mode: ""
    /// 点了“去接受”
    signal acceptRequested()
    /// 点了“忽略”或自己收起
    signal dismissed()

    readonly property bool shown: mode !== ""

    width: Math.min(parent.width - Theme.space6 * 2, Theme.sizeSettings)
    height: row.implicitHeight + Theme.space3 * 2
    x: (parent.width - width) / 2
    y: shown ? Theme.space3 : -height - Theme.space3
    visible: y > -height - Theme.space3
    radius: Theme.radiusGroup
    color: Theme.card
    border.width: 1
    border.color: Theme.hairline
    Behavior on y {
        NumberAnimation { duration: reducedMotion ? 0 : Theme.durationSelect; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
    }
    layer.enabled: true
    layer.effect: MultiEffect {
        shadowEnabled: true
        shadowColor: Theme.artShadow
        shadowOpacity: 0.5
        shadowVerticalOffset: Theme.space1
        shadowBlur: 0.8
        blurMax: Theme.space4
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title.text

    onModeChanged: if (mode === "own") ownTimer.restart()
    Timer {
        id: ownTimer
        interval: Theme.durationSlow * 8
        onTriggered: root.dismissed()
    }

    Row {
        id: row
        x: Theme.space4
        y: Theme.space3
        width: parent.width - Theme.space4 * 2
        spacing: Theme.space3

        Image {
            id: logo
            width: Theme.sizeIconBox - Theme.space1
            height: width
            anchors.verticalCenter: parent.verticalCenter
            source: "qrc:/meridiandesk/meridian.svg"
            sourceSize: Qt.size(width * 2, height * 2)
        }
        Column {
            width: row.width - logo.width - buttons.width - row.spacing * 2
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space1 / 2
            Text {
                id: title
                width: parent.width
                text: root.mode === "own" ? qsTr("邀请链接已复制") : qsTr("收到远程协助邀请")
                color: Theme.text1
                wrapMode: Text.Wrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                font.weight: Theme.weightSemibold
            }
            Text {
                width: parent.width
                text: root.mode === "own"
                      ? qsTr("把链接发给对方即可。对方复制后打开 Meridian Desk，会提示一键接受。")
                      : qsTr("你复制的是别人把电脑分享给你的链接。点「去接受」会在浏览器里打开，用登录 Meridian Desk 的同一个账号接受后，那台电脑会出现在「分享给我的」里。")
                color: Theme.text2
                wrapMode: Text.Wrap
                lineHeight: 1.25
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }
        }
        Row {
            id: buttons
            visible: root.mode === "incoming"
            width: visible ? implicitWidth : 0
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space2
            OdButton {
                small: true
                text: qsTr("忽略")
                onClicked: root.dismissed()
            }
            OdButton {
                small: true
                kind: "primary"
                text: qsTr("去接受")
                onClicked: root.acceptRequested()
            }
        }
    }
}
