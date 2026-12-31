// 标签条（specs/006 R-602）：正在控制的每台电脑一个标签，最后一个加号打开设备列表。标题栏（TitleTabs）、全屏工具条（StreamBar）、
// 等待页（SessionWindow）共用。给多宽（room）就在里面排：放得下时按名字的长短，放不下时大家一样窄，再窄只剩圆点。
import QtQuick
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// 每项 { id, name, kind, reconnecting }（SessionLink.tabs）
    property var tabs: []
    /// 现在看着的是哪个标签
    property string currentId
    /// 最多能用多宽
    property real room
    /// 放在深色玻璃上
    property bool onGlass
    /// 点了某个标签
    signal activated(string id)
    /// 点了某个标签的关闭
    signal closeRequested(string id)
    /// 点了加号
    signal addRequested()

    readonly property int gap: Theme.space1 / 2
    /// 每个标签按名字要多宽：圆点、名字、关闭和它们之间的空
    readonly property var wanted: tabs.map(t => Math.min(Theme.sizeTab, Math.ceil(metrics.advanceWidth(t.name)) + Theme.sizeStatusDot + Theme.space4 + Theme.space5 + Theme.space1))
    /// 除去加号，标签能分到多宽
    readonly property real share: Math.max(0, room - height - gap)
    readonly property bool roomy: wanted.reduce((sum, w) => sum + w + gap, 0) <= share
    readonly property real even: tabs.length > 0 ? Math.floor(share / tabs.length) - gap : 0
    readonly property bool compact: !roomy && even < Theme.sizeTabMin
    /// 只剩圆点时要多宽：再窄就放不下了
    readonly property real least: tabs.length * (height + gap) + height + gap

    function widthOf(i) { return roomy ? wanted[i] : compact ? height : Math.min(even, Theme.sizeTab) }

    implicitHeight: Theme.space6
    width: row.width

    FontMetrics { id: metrics; font.family: Theme.fontFamily; font.pixelSize: Theme.fontFootnote; font.weight: Theme.weightSemibold }

    Row {
        id: row
        spacing: root.gap

        Repeater {
            model: root.tabs.length  // 按个数建：状态变了只换内容，鼠标正按着的标签不会被换掉
            SessionTab {
                /// 第几个
                required property int index
                readonly property var tab: root.tabs[index] || ({})
                width: root.widthOf(index) || 0
                height: root.height
                text: tab.name || ""
                linkKind: tab.kind || ""
                reconnecting: !!tab.reconnecting
                current: tab.id === root.currentId
                compact: root.compact
                onGlass: root.onGlass
                onClicked: root.activated(tab.id)
                onCloseClicked: root.closeRequested(tab.id)
            }
        }
        Rectangle {  // 加号
            width: root.height
            height: root.height
            radius: Theme.radiusControl - 2
            color: addArea.containsMouse ? (root.onGlass ? Theme.streamButton : Theme.streamGrooveTop) : "transparent"
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("再连一台电脑")
            Accessible.onPressAction: root.addRequested()
            Repeater {
                model: 2
                Rectangle {
                    required property int index  /// 0 横、1 竖
                    anchors.centerIn: parent
                    width: index === 0 ? Theme.sizeChevron - 1 : 1.5
                    height: index === 0 ? 1.5 : Theme.sizeChevron - 1
                    color: root.onGlass ? Theme.streamText : Theme.streamTitleText
                }
            }
            MouseArea { id: addArea; anchors.fill: parent; hoverEnabled: true; onClicked: root.addRequested() }
        }
    }
}
