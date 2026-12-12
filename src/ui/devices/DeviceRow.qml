// 设备列表的一行（design.md 3b DeviceRow；原型 .row）：形态图标、名字（本机带“本机”标记）、系统等第二行、状态胶囊、箭头。
// 点行选中、右侧检查器显示详情和“连接”（行上没有连接按钮，原型如此：先看清状态再连）。离线的行图标和名字变淡。
// 只画内容：分组卡片的白底和选中的蓝底由 DeviceList 的底层画（蓝底在行之间滑动）。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Item {
    id: root

    /// 电脑名
    property string name
    /// 第二行：系统，加上谁分享的、几天前在线
    property string subtitle
    /// desktop / laptop / mini / imac（DevicesModel formFactor）
    property string formFactor: "desktop"
    /// 离线时整行变淡
    property bool online: true
    /// 本机：名字后加“本机”标记
    property bool isSelf: false
    /// 选中：底层滑块是蓝色，这里字和图标换成白色
    property bool selected: false
    /// 状态胶囊的文字（errors.md「状态标签」）
    property string statusText
    /// 状态胶囊的颜色类别，见 OdStatus.kind
    property string statusKind: "neutral"
    /// 组里第一行（上面不画分隔线）
    property bool first: false
    /// 点了这一行
    signal selectRequested()

    readonly property bool dim: !online && !isSelf

    implicitHeight: Theme.sizeRowHeight
    activeFocusOnTab: true
    Accessible.role: Accessible.ListItem
    Accessible.name: name + "，" + statusText
    Accessible.selected: selected
    Accessible.onPressAction: root.selectRequested()
    Keys.onSpacePressed: root.selectRequested()
    Keys.onReturnPressed: root.selectRequested()

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: root.selectRequested() }

    Rectangle {  // 行间分隔线：从图标右边开始
        visible: !root.first
        x: Theme.space8 * 2
        width: parent.width - x - Theme.space3
        height: 1
        color: Theme.hairline
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: Theme.space1
        radius: Theme.radiusRow
        color: "transparent"
        border.width: root.activeFocus ? Theme.space1 / 2 + 1 : 0
        border.color: Theme.focus
    }

    Rectangle {
        id: icon
        width: Theme.sizeIconBox
        height: width
        radius: Theme.radiusButton
        anchors.left: parent.left
        anchors.leftMargin: Theme.space3 + Theme.space1 / 2
        anchors.verticalCenter: parent.verticalCenter
        opacity: root.dim ? 0.45 : 1
        scale: hover.hovered ? 1.06 : 1
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.iconTop }
            GradientStop { position: 1; color: Theme.iconBottom }
        }
        Behavior on scale { NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve } }

        OdIcon {
            anchors.centerIn: parent
            width: Theme.sizeIconGlyph
            height: width
            viewSize: Theme.sizeIconGlyph
            strokeWidth: 1.3
            color: Theme.text1
            path: Icons[root.formFactor] || Icons.desktop
        }
    }

    Column {
        anchors.left: icon.right
        anchors.leftMargin: Theme.space3
        anchors.right: status.left
        anchors.rightMargin: Theme.space3
        anchors.verticalCenter: parent.verticalCenter

        Row {
            width: parent.width
            spacing: Theme.space2 - Theme.space1 / 2
            Text {
                width: Math.min(implicitWidth, parent.width - (badge.visible ? badge.width + parent.spacing : 0))
                text: root.name
                color: root.selected ? Theme.textOnAccent : Theme.text1
                opacity: root.dim ? 0.45 : 1
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCallout
                font.weight: Theme.weightSemibold
            }
            Rectangle {  // “本机”标记
                id: badge
                visible: root.isSelf
                width: badgeText.implicitWidth + Theme.space3
                height: badgeText.implicitHeight + Theme.space1 / 2
                radius: Theme.radiusControl - Theme.space1 + 1
                anchors.verticalCenter: parent.verticalCenter
                color: root.selected ? Theme.selectionChip : Theme.statusBg
                Text {
                    id: badgeText
                    anchors.centerIn: parent
                    text: qsTr("本机")
                    color: root.selected ? Theme.textOnAccent : Theme.text2
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontCaption - 0.5
                    font.weight: Theme.weightMedium
                }
            }
        }
        Text {
            width: parent.width
            text: root.subtitle
            color: root.selected ? Theme.selectionSub : Theme.text2
            elide: Text.ElideRight
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
        }
    }

    OdStatus {
        id: status
        text: root.statusText
        kind: root.statusKind
        onAccent: root.selected
        anchors.right: chevron.left
        anchors.rightMargin: Theme.space3
        anchors.verticalCenter: parent.verticalCenter
    }

    OdIcon {
        id: chevron
        width: Theme.sizeChevron  // 路径在 7×12 里，左边留空
        height: Theme.sizeChevron
        viewSize: Theme.sizeChevron
        strokeWidth: 1.6
        color: root.selected ? Theme.selectionSub : Theme.text3
        path: Icons.chevron
        anchors.right: parent.right
        anchors.rightMargin: Theme.space3 + Theme.space1 / 2
        anchors.verticalCenter: parent.verticalCenter
    }
}
