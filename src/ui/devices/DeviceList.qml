// 设备列表（原型 .list）：按组（我的电脑 / 分享给我的）的白底圆角卡片，卡片里一行一台；选中的行是一块蓝底，
// 换选中时蓝底在行之间滑过去（motion.select）。两层叠着：底层只画卡片和蓝底，上层画行的内容——
// ListView 的高亮总在行下面，行自己又要画卡片白底，放在同一层蓝底会被盖住。
import QtQuick
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// DevicesModel
    property var model
    /// 选中的设备
    property string currentId
    /// 本机正在控制的设备，没有时为空：那一行写“控制中”，不写对方报的“正在被某某控制”（某某就是自己）
    property var controllingIds: []
    /// 点了某一行（DevicesModel 的 id）
    signal selected(string id)

    readonly property int currentIndex: {
        model.revision  // 列表变了重算
        for (let i = 0; i < model.rowCount(); i++)
            if (model.idAt(i) === currentId)
                return i
        return -1
    }
    readonly property int count: list.count

    // 底层：卡片切片 + 滑动的蓝底；跟着上层滚动，不接收鼠标
    ListView {
        id: back
        anchors.fill: list
        interactive: false
        contentY: list.contentY
        model: root.model
        currentIndex: root.currentIndex
        section.property: "group"
        section.delegate: DeviceGroupHeader { opacity: 0 }
        highlightFollowsCurrentItem: true
        highlightMoveVelocity: -1  // 按时长而不是速度动：远近两行都是同样 550 毫秒
        highlightMoveDuration: Theme.durationSelect
        highlightResizeDuration: 0
        // ListView 把高亮铺满整行；蓝底左右收进 4、上下收进 2（原型 .selbg）
        highlight: Item {
            z: 2
            visible: back.currentIndex >= 0
            OdSurface {
                topColor: Theme.accentTop
                bottomColor: Theme.accentBottom
                edgeColor: Theme.accentEdge
                sheenColor: Theme.glassSheen
                shadeColor: Theme.accentShadow
                anchors.fill: parent
                anchors.leftMargin: Theme.space1
                anchors.rightMargin: Theme.space1
                anchors.topMargin: Theme.space1 / 2
                anchors.bottomMargin: Theme.space1 / 2
                radius: Theme.radiusRow
            }
        }
        delegate: Item {
            id: slice
            /// 第几行
            required property int index
            readonly property bool first: ListView.previousSection !== ListView.section
            readonly property bool last: ListView.nextSection !== ListView.section
            width: ListView.view.width
            height: Theme.sizeRowHeight
            clip: true
            // 整张圆角卡片按这一行的位置露出一段：组里第一行露出上圆角，最后一行露出下圆角
            Rectangle {
                width: parent.width
                y: slice.first ? 0 : -Theme.radiusGroup * 2
                height: parent.height + (slice.first ? 0 : Theme.radiusGroup * 2) + (slice.last ? 0 : Theme.radiusGroup * 2)
                radius: Theme.radiusGroup
                color: Theme.card
                border.width: 1
                border.color: Theme.hairline
            }
        }
    }

    ListView {
        id: list
        anchors.fill: parent
        anchors.leftMargin: Theme.space3
        anchors.rightMargin: Theme.space3
        clip: true
        model: root.model
        bottomMargin: Theme.space4
        boundsBehavior: Flickable.StopAtBounds
        section.property: "group"
        section.delegate: DeviceGroupHeader {}
        // 外面包一层 Item 接模型角色：直接在 DeviceRow 上声明同名 required 属性会遮住 DeviceRow 自己的属性
        delegate: Item {
            id: cell
            /// 第几行
            required property int index
            required property string deviceId  // DevicesModel 的角色
            required property string name  // DevicesModel 的角色
            required property string subtitle  // DevicesModel 的角色
            required property string formFactor  // DevicesModel 的角色
            required property bool online  // DevicesModel 的角色
            required property string statusText  // DevicesModel 的角色
            required property string statusKind  // DevicesModel 的角色
            required property bool isSelf  // DevicesModel 的角色
            width: ListView.view.width
            height: Theme.sizeRowHeight

            DeviceRow {
                id: row
                anchors.fill: parent
                first: cell.ListView.previousSection !== cell.ListView.section
                name: cell.name
                subtitle: cell.subtitle
                formFactor: cell.formFactor
                online: cell.online
                isSelf: cell.isSelf
                selected: root.currentId === cell.deviceId
                readonly property bool mine: cell.deviceId !== "" && root.controllingIds.includes(cell.deviceId)
                statusText: mine ? qsTr("控制中") : cell.statusText
                statusKind: mine ? "busy" : cell.statusKind
                onSelectRequested: root.selected(cell.deviceId)
                // 第一次出现时依次上浮淡入（motion.windowOpen：间隔 55 毫秒）
                opacity: 0
                Component.onCompleted: appear.start()
                transform: Translate { id: lift; y: Theme.space2 }
                SequentialAnimation {
                    id: appear
                    PauseAnimation { duration: Math.min(cell.index, 12) * Theme.durationSelect / 10 }
                    ParallelAnimation {
                    PropertyAnimation { target: row; property: "opacity"; to: 1; duration: Theme.durationSlow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
                    PropertyAnimation { target: lift; property: "y"; to: 0; duration: Theme.durationSlow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
                    }
                }
            }
        }
    }
}
