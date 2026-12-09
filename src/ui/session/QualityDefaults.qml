// 本机设置里的「画质默认值（控制别的电脑时）」（R-007 默认 1080p60，K-04；照原型 prototype/index.html 设置页同名一节）。
// 改了立即存盘，下次连接起生效；串流工具条“画质”里改的只影响那一次连接。从 HostSettingsPage 拆出来：页面要保持在 200 行内。
import QtQuick
import onedesk.theme
import onedesk.app
import "../base"

Column {
    id: root

    readonly property var q: SessionModel.defaultQuality

    /// 把这几项一起存成默认值
    function save(res, fps, mbps) {
        const wh = res.split("x")
        SessionModel.setDefaultQuality(Number(wh[0]), Number(wh[1]), fps, mbps * 1000)
    }

    spacing: Theme.space2

    Text {
        text: qsTr("画质默认值（控制别的电脑时）")
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        font.weight: Theme.weightSemibold
    }

    Rectangle {
        width: parent.width
        height: rows.implicitHeight + Theme.space4 * 2
        radius: Theme.radiusGroup
        color: Theme.card
        border.width: 1
        border.color: Theme.hairline

        Column {
            id: rows
            anchors.fill: parent
            anchors.margins: Theme.space4
            spacing: Theme.space3

            Text {
                text: qsTr("分辨率")
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }
            OdSegmented {
                id: res
                width: rows.width
                options: [{ value: "1920x1080", text: "1920×1080" }, { value: "2560x1440", text: "2560×1440" },
                          { value: "1280x720", text: "1280×720" }]
                current: root.q.width + "x" + root.q.height
                onActivated: value => root.save(value, root.q.fps, bitrate.mbps)
                Accessible.name: qsTr("默认分辨率")
            }

            Text {
                text: qsTr("帧率")
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }
            OdSegmented {
                width: rows.width
                options: [{ value: "60", text: qsTr("60 帧每秒") }, { value: "30", text: qsTr("30 帧每秒") }]
                current: String(root.q.fps)
                onActivated: value => root.save(res.current, Number(value), bitrate.mbps)
                Accessible.name: qsTr("默认帧率")
            }

            Text {
                text: qsTr("码率 %1 兆比特每秒。网络慢时调低。").arg(bitrate.mbps)
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }
            OdSlider {
                id: bitrate
                /// 滑块上的码率（兆比特每秒）
                readonly property int mbps: Math.round(value)
                width: rows.width
                label: qsTr("默认码率")
                from: 5
                to: 80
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
