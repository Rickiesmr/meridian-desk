// 设计系统基础组件：下拉选择（原型 prototype/index.html 设置页 .li select：高 26、圆角 7、灰底，右侧小箭头）。
// 点开是一张和“···”菜单同样子的浮层，当前项打勾；上下方向键直接换项（同系统下拉框）。
// 只发 activated，不自己改 current：当前值由用的人（视图模型）给。K-13 主界面对齐原型时加。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "icons.js" as Icons

Rectangle {
    id: root

    /// 各项：[{ value: "1920x1080", text: "1920×1080" }, …]
    property var options: []
    /// 当前项的 value
    property string current
    /// 读屏念的名字（“默认分辨率”）
    property string label
    /// 放在串流工具条的深色玻璃上（原型 .rpop select：半透明白底白字）
    property bool onGlass: false
    /// 选了某一项
    signal activated(string value)

    readonly property int index: Math.max(0, options.findIndex(o => o.value === current))

    implicitHeight: Theme.sizeControlHeight - Theme.space1
    implicitWidth: shown.implicitWidth + arrow.width + Theme.space2 * 3
    radius: Theme.radiusControl - 2
    color: onGlass ? Theme.streamButton : Theme.field
    border.width: activeFocus ? Theme.space1 / 2 : 0
    border.color: Theme.focus
    activeFocusOnTab: true
    Accessible.role: Accessible.ComboBox
    Accessible.name: label
    Accessible.description: shown.text
    Accessible.onPressAction: menu.open()
    Keys.onSpacePressed: menu.open()
    Keys.onUpPressed: if (index > 0) root.activated(options[index - 1].value)
    Keys.onDownPressed: if (index < options.length - 1) root.activated(options[index + 1].value)

    Text {
        id: shown
        anchors.verticalCenter: parent.verticalCenter
        x: Theme.space2
        text: root.options[root.index]?.text ?? ""  // 选项换掉的一瞬间，选中的那项可能还没跟上
        width: Math.min(implicitWidth, root.width - arrow.width - Theme.space2 * 3)
        elide: Text.ElideMiddle  // 被拉窄时（文件传输窗口的路径）头尾都要看得见
        color: root.onGlass ? Theme.streamText : Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }

    OdIcon {  // 朝下的箭头：图标库的右箭头转 90°
        id: arrow
        path: Icons.chevron
        color: root.onGlass ? Theme.streamText : Theme.text2
        strokeWidth: 1.6
        width: Theme.sizeChevron * 0.75
        height: width
        viewSize: Theme.sizeChevron
        rotation: 90
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: parent.right
        anchors.rightMargin: Theme.space2
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: menu.open()
    }

    Popup {
        id: menu
        y: root.height + Theme.space1
        x: root.width - width
        margins: 0  // 放不下时往上挪，不出窗口：串流工具条的小窗只有面板那么高，出界的几项画不出来也点不到
        padding: Theme.space1 + 1
        focus: true
        background: Rectangle {
            radius: Theme.radiusButton
            color: Theme.hud
            border.width: 1
            border.color: Theme.hairline
        }
        contentItem: Column {
            Repeater {
                model: root.options
                delegate: Rectangle {
                    id: item
                    required property var modelData  // options 里的一项
                    readonly property bool lit: area.containsMouse || activeFocus
                    width: Math.max(root.width, choice.implicitWidth + Theme.space6 * 2)
                    height: choice.implicitHeight + Theme.space2 * 2
                    radius: Theme.radiusControl - 2
                    color: lit ? Theme.accent : "transparent"
                    activeFocusOnTab: true
                    Accessible.role: Accessible.MenuItem
                    Accessible.name: modelData.text
                    Accessible.checked: modelData.value === root.current
                    Accessible.onPressAction: item.pick()
                    Keys.onReturnPressed: item.pick()
                    function pick() {
                        menu.close()
                        root.activated(modelData.value)
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        x: Theme.space2
                        visible: item.modelData.value === root.current
                        text: "✓"
                        color: item.lit ? Theme.textOnAccent : Theme.accent
                        font.pixelSize: Theme.fontFootnote
                    }
                    Text {
                        id: choice
                        anchors.verticalCenter: parent.verticalCenter
                        x: Theme.space6
                        text: item.modelData.text
                        color: item.lit ? Theme.textOnAccent : Theme.text1
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                    }
                    MouseArea {
                        id: area
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: item.pick()
                    }
                }
            }
        }
    }
}
