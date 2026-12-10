// 侧栏的一个导航项（原型 .nav button）：16 像素蓝色图标 + 名字。选中的底色由 Sidebar 的滑块画，这里只管内容。
import QtQuick
import onedesk.theme
import "../base"

Item {
    id: root

    /// 导航项名字
    property string text
    /// 图标路径（base/icons.js）
    property string icon
    /// 侧栏收起时只显示图标
    property bool compact: false
    /// 当前页（选中滑块停在这一项）
    property bool current: false
    /// 右侧红色数字角标（原型 .badge：本机设置上是缺几项权限加有没有新版本），0 不显示
    property int badge: 0
    /// 被点了（鼠标、空格、回车、读屏）
    signal clicked()

    implicitHeight: label.implicitHeight + Theme.space4
    activeFocusOnTab: true
    Accessible.role: Accessible.PageTab
    Accessible.name: badge > 0 ? qsTr("%1，%2 项待处理").arg(text).arg(badge) : text
    Accessible.selected: current
    Accessible.onPressAction: root.clicked()
    Keys.onSpacePressed: root.clicked()
    Keys.onReturnPressed: root.clicked()

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusButton
        color: !root.current && pointer.containsMouse ? Theme.sidebarSelection : "transparent"
        Behavior on color { ColorAnimation { duration: reducedMotion ? 0 : Theme.durationFast } }
        border.width: root.activeFocus ? Theme.space1 / 2 : 0
        border.color: Theme.focus
    }

    OdIcon {
        id: glyph
        path: root.icon
        color: Theme.navIcon
        width: Theme.sizeNavIcon
        height: Theme.sizeNavIcon
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: root.compact ? (root.width - width) / 2 : Theme.space3
    }

    Text {
        id: label
        visible: !root.compact
        text: root.text
        color: Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: glyph.right
        anchors.leftMargin: Theme.space2
    }

    Rectangle {
        visible: root.badge > 0
        width: Math.max(height, count.implicitWidth + Theme.space2)
        height: count.implicitHeight + Theme.space1 / 2
        radius: height / 2
        color: Theme.red
        anchors.verticalCenter: root.compact ? undefined : parent.verticalCenter
        anchors.right: parent.right
        anchors.rightMargin: root.compact ? 0 : Theme.space3
        Text {
            id: count
            anchors.centerIn: parent
            text: root.badge
            color: Theme.textOnAccent
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
            font.weight: Theme.weightSemibold
        }
    }

    MouseArea {
        id: pointer
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
