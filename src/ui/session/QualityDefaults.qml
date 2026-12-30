// 本机设置里的「画质默认值（控制别的电脑时）」（R-007 默认 1080p60，K-04；照原型 prototype/index.html 设置页同名一节）。
// 改了立即存盘，下次连接起生效；串流工具条“画质”里改的只影响那一次连接。从 HostSettingsPage 拆出来：页面要保持在 200 行内。
import QtQuick
import meridiandesk.theme
import meridiandesk.app
import "../base"

Column {
    id: root

    readonly property var q: SessionModel.defaultQuality

    /// 把这几项一起存成默认值
    function save(res, fps, mbps) {
        // “跟随那台电脑的屏幕”时存下的宽高只在对方报不出屏幕大小时用，保持原值
        const wh = res === "native" ? [q.width, q.height] : res.split("x")
        SessionModel.setDefaultQuality(Number(wh[0]), Number(wh[1]), fps, mbps * 1000)
    }

    spacing: Theme.space2

    Text {
        text: qsTr("画质默认值（控制别的电脑时）")
        color: Theme.text3
        leftPadding: Theme.space1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
        font.weight: Theme.weightSemibold
    }

    // 照原型设置页：一张分组卡片三行，名字在左、控件在右（分辨率、帧率是下拉，码率是滑块）
    OdSurface {
        width: parent.width
        height: rows.implicitHeight

        Column {
            id: rows
            width: parent.width

            QualityRow {
                title: qsTr("分辨率")
                OdSelect {
                    id: res
                    label: qsTr("默认分辨率")
                    options: [{ value: "native", text: qsTr("跟随那台电脑的屏幕") },
                              { value: "1920x1080", text: "1920×1080" }, { value: "2560x1440", text: "2560×1440" },
                              { value: "1280x720", text: "1280×720" }]
                    current: SessionModel.matchDisplay ? "native" : root.q.width + "x" + root.q.height
                    onActivated: value => {
                        SessionModel.matchDisplay = value === "native"
                        root.save(value, root.q.fps, bitrate.mbps)
                    }
                }
            }
            QualityRow {
                title: qsTr("帧率")
                // 120 帧：2026-12-13 用户要求默认仍 60、可以手动选 120（被控屏幕 144 赫兹，拖动更顺）
                note: qsTr("120 帧要两边屏幕都是高刷新率才有用，网络占用也更大。")
                OdSelect {
                    label: qsTr("默认帧率")
                    options: [{ value: "120", text: qsTr("120 帧每秒") }, { value: "60", text: qsTr("60 帧每秒") }, { value: "30", text: qsTr("30 帧每秒") }]
                    current: String(root.q.fps)
                    onActivated: value => root.save(res.current, Number(value), bitrate.mbps)
                }
            }
            QualityRow {
                title: qsTr("码率")
                // 0.1.50 之前的被控端不会自动降；这里还不知道要连谁，连上以后画质面板另有一句教人调低（R-045）
                note: SessionModel.autoBitrate ? qsTr("自动：按那台电脑的屏幕大小来定。拖动滑块可以自己定上限。")
                    : qsTr("最高 %1 兆比特每秒。网络慢时会自动降低。").arg(bitrate.mbps)
                last: true
                Row {
                    spacing: Theme.space3
                    OdButton {
                        anchors.verticalCenter: parent.verticalCenter
                        small: true
                        visible: SessionModel.matchDisplay && !SessionModel.autoBitrate
                        text: qsTr("恢复自动")
                        accessibleName: qsTr("码率恢复自动")
                        onClicked: {
                            SessionModel.resetBitrate()
                            bitrate.value = Math.round(root.q.bitrateKbps / 1000)  // 拖过以后滑块不再跟着 q
                        }
                    }
                    OdSlider {
                        id: bitrate
                        /// 滑块上的码率（兆比特每秒）
                        readonly property int mbps: Math.round(value)
                        label: qsTr("默认码率")
                        from: 5
                        to: 150
                        stepSize: 1
                        value: Math.round(root.q.bitrateKbps / 1000)
                        // 拖动时不存，松手再存；读屏软件调的（没有按下）立即存。
                        // 处理函数里直接用 value：这时 mbps 的绑定可能还没重算（实测拿到旧值，没存上）
                        onPressedChanged: if (!pressed) root.save(res.current, root.q.fps, Math.round(value))
                        onValueChanged: if (!pressed && Math.round(value) !== Math.round(root.q.bitrateKbps / 1000))
                            root.save(res.current, root.q.fps, Math.round(value))
                    }
                }
            }
        }
    }

    /// 卡片里的一行：左边名字（和一行说明），右边是放进来的控件
    component QualityRow: Item {
        id: row
        /// 左边的名字
        property string title
        /// 名字下面一行小字（码率写当前值）
        property string note
        /// 最后一行不画分隔线
        property bool last: false
        default property alias control: slot.data
        width: rows.width
        height: Math.max(names.implicitHeight, slot.childrenRect.height) + Theme.space3 * 2

        Column {
            id: names
            anchors.left: parent.left
            anchors.leftMargin: Theme.space4
            anchors.verticalCenter: parent.verticalCenter
            Text {
                text: row.title
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }
            Text {
                visible: row.note !== ""
                text: row.note
                color: Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
            }
        }
        Item {
            id: slot
            width: childrenRect.width
            height: childrenRect.height
            anchors.right: parent.right
            anchors.rightMargin: Theme.space4
            anchors.verticalCenter: parent.verticalCenter
        }
        Rectangle {  // 行间细线，从文字起头处开始（同设置页其他分组）
            visible: !row.last
            anchors.bottom: parent.bottom
            x: Theme.space4
            width: parent.width - x
            height: 1
            color: Theme.hairline
        }
    }
}
