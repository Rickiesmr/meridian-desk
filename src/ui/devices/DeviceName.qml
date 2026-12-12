// 检查器里的电脑名（R-027，2026-12-11 用户提出“这里支持修改设备名称，并且同步 tailscale”）。名字居中，右边一支铅笔；
// 点铅笔或双击名字换成输入框：回车或点 ✓ 保存，Esc 或点到别处取消。名字就是组网里的机器名，所以只有“我的电脑”（含本机）能改，
// 别人分享来的电脑不出铅笔；检查和出错文字在组网服务（node/rename.go），这里不重复判断。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

FocusScope {
    id: root

    /// 现在的名字
    property string name
    /// 能不能改：本机，或“我的电脑”里在线的
    property bool canRename: false
    /// 对这台有操作在进行（改名、重启……）：铅笔先不能点
    property bool busy: false
    /// 输入框开着
    property bool editing: false
    /// 确认了新名字（和原名不同时才发）
    signal renameRequested(string name)

    // 铅笔：原型图标集里没有，按 16×16 线条图标的画法补一支（笔杆 + 笔尖）
    readonly property string pencilPath: "M10.6 2.6l2.8 2.8-7.9 7.9H2.7v-2.8zM9.2 4l2.8 2.8"

    function begin() {
        if (!canRename || busy)
            return
        field.text = name
        editing = true
        field.focusInput()
    }
    function commit() {
        const v = field.text.trim()
        editing = false
        if (v !== name)
            renameRequested(v)
    }

    implicitHeight: editing ? field.height + hint.implicitHeight + Theme.space1 * 3 : label.implicitHeight + Theme.space1 + 2
    onActiveFocusChanged: if (!activeFocus) editing = false
    onNameChanged: editing = false
    Keys.onEscapePressed: editing = false

    Text {
        id: label
        visible: !root.editing
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        width: Math.min(implicitWidth, root.width - (pencil.width + Theme.space1) * 2)
        text: root.name
        color: Theme.text1
        elide: Text.ElideRight
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontTitle2
        font.weight: Theme.weightSemibold
        Accessible.role: Accessible.Heading
        Accessible.name: root.name
        TapHandler { onDoubleTapped: root.begin() }
    }

    // 小图标按钮（铅笔、保存）：悬停变亮，键盘 Tab 能到、空格回车能按，读屏和 UI 自动化能“按”
    component IconButton: Item {
        id: btn
        /// 图标路径（16×16）
        property string icon
        /// 读屏念的名字
        property string label
        /// 按下
        signal pressed()
        width: Theme.sizeNavIcon + Theme.space1 * 2
        height: width
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.onPressAction: btn.pressed()
        Keys.onSpacePressed: btn.pressed()
        Keys.onReturnPressed: btn.pressed()
        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusControl
            color: hover.hovered || btn.activeFocus ? Theme.field : "transparent"
            border.width: btn.activeFocus ? Theme.space1 / 2 : 0
            border.color: Theme.focus
        }
        OdIcon {
            anchors.centerIn: parent
            width: Theme.sizeNavIcon
            height: width
            path: btn.icon
            color: hover.hovered ? Theme.text1 : Theme.text2
        }
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: btn.pressed() }
    }

    IconButton {
        id: pencil
        visible: root.canRename && !root.editing
        anchors.left: label.right
        anchors.leftMargin: Theme.space1
        anchors.verticalCenter: label.verticalCenter
        opacity: root.busy ? 0.4 : 1
        icon: root.pencilPath
        label: qsTr("改名")
        onPressed: root.begin()
    }

    OdTextField {
        id: field
        visible: root.editing
        anchors.top: parent.top
        anchors.topMargin: Theme.space1
        anchors.left: parent.left
        width: root.width - save.width - Theme.space1
        placeholder: qsTr("电脑名")
        onAccepted: root.commit()
    }
    IconButton {
        id: save
        visible: root.editing
        anchors.right: parent.right
        anchors.verticalCenter: field.verticalCenter
        icon: Icons.check
        label: qsTr("保存名字")
        onPressed: root.commit()
    }
    Text {
        id: hint
        visible: root.editing
        anchors.top: field.bottom
        anchors.topMargin: Theme.space1
        width: root.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: qsTr("回车保存，Esc 取消；会同步到 Tailscale")
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }
}
