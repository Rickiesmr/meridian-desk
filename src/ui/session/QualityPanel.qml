// 串流工具条的画质面板（R-007 窗口里能调分辨率、帧率、码率，K-04；照原型 prototype/index.html 的“画质”弹层）。
// 选好后点“按新画质重新连接”才生效：每改一次 moonlight 都要断开再开流，不能边拖边重连。只影响这次连接。
// 选的码率是上限；自动码率（R-045）跟着线路在它下面调，码率下面写着现在是多少。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// 这次连接现在的画质：{ width, height, fps, bitrateKbps }
    property var quality: ({})
    /// 那台电脑正在推的显示器的原生分辨率，“宽x高”；不知道时为空。列在分辨率最前面，最清楚
    property string nativeRes
    /// 现在实际用的码率（千比特每秒）；0 = 被控端不支持自动码率，不显示那一行
    property int liveBitrateKbps
    /// 点了“按新画质重新连接”
    signal applied(int width, int height, int fps, int bitrateKbps)

    // 面板里正在选的值；每次打开面板从现在的画质开始
    /// 选中的分辨率，“宽x高”
    property string res: quality.width + "x" + quality.height
    /// 选中的帧率
    property int fps: quality.fps || 60
    /// 选中的码率（兆比特每秒）
    property int mbps: Math.round((quality.bitrateKbps || 20000) / 1000)
    onVisibleChanged: if (visible) {
        res = quality.width + "x" + quality.height
        fps = quality.fps || 60
        mbps = Math.round((quality.bitrateKbps || 20000) / 1000)
        bitrate.value = mbps
    }

    spacing: Theme.space2

    Text {
        text: qsTr("画质（只影响这次连接）")
        color: Theme.streamText
        bottomPadding: Theme.space1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody
        font.weight: Theme.weightSemibold
    }

    // 照原型 .rpop：深色玻璃上一行一项，名字在左、下拉或滑块在右
    PanelRow {
        title: qsTr("分辨率")
        OdSelect {
            onGlass: true
            label: qsTr("分辨率")
            options: {
                const out = root.nativeRes ? [{ value: root.nativeRes, text: qsTr("%1（那台电脑的屏幕）").arg(root.nativeRes.replace("x", "×")) }] : []
                // 最后一个是现在用的：会话中对方改了缩放或换了显示器，它就不再等于那台电脑的屏幕；不列的话下拉框会错写成第一项
                for (const r of ["1920x1080", "2560x1440", "1280x720", root.quality.width + "x" + root.quality.height])
                    if (!out.some(o => o.value === r)) out.push({ value: r, text: r.replace("x", "×") })
                return out
            }
            current: root.res
            onActivated: value => root.res = value
        }
    }
    PanelRow {
        title: qsTr("帧率")
        OdSelect {
            onGlass: true
            label: qsTr("帧率")
            options: [{ value: "120", text: qsTr("120 帧每秒") }, { value: "60", text: qsTr("60 帧每秒") }, { value: "30", text: qsTr("30 帧每秒") }]
            current: String(root.fps)
            onActivated: value => root.fps = Number(value)
        }
    }
    PanelRow {
        title: qsTr("码率最高 %1 兆比特每秒").arg(root.mbps)
        OdSlider {
            id: bitrate
            onGlass: true
            label: qsTr("码率")
            from: 5
            to: 150
            stepSize: 1
            value: root.mbps
            // 听 valueChanged 不听 moved：读屏软件调滑块不发 moved（实测），跟着改的“码率最高 N”会不对
            onValueChanged: root.mbps = Math.round(value)
        }
    }
    Text {
        visible: root.liveBitrateKbps > 0
        width: root.width
        wrapMode: Text.Wrap
        text: qsTr("现在 %1 兆比特每秒，随线路自动调").arg(Math.round(root.liveBitrateKbps / 1000))
        color: Theme.streamText
        opacity: 0.65
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }

    Text {
        width: root.width
        wrapMode: Text.Wrap
        // 能自动降时不教人调低：照做要重新连接，之后还被卡在调低的那个数上
        text: root.liveBitrateKbps > 0 ? qsTr("默认值在本机设置里改。网络慢时会自动降低，不用手动调")
                                       : qsTr("默认值在本机设置里改。网络慢时调低码率，字会稍微糊一点")
        color: Theme.streamText
        opacity: 0.65
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }

    OdButton {
        width: root.width
        kind: "primary"
        text: qsTr("按新画质重新连接")
        onClicked: {
            const wh = root.res.split("x")
            root.applied(Number(wh[0]), Number(wh[1]), root.fps, root.mbps * 1000)
        }
    }

    /// 面板里的一行：左边名字，右边放进来的控件
    component PanelRow: Item {
        id: row
        /// 左边的名字
        property string title
        default property alias control: slot.data
        width: root.width
        height: Math.max(name.implicitHeight, slot.height)
        Text {
            id: name
            anchors.verticalCenter: parent.verticalCenter
            text: row.title
            color: Theme.streamText
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
        Item {
            id: slot
            width: childrenRect.width
            height: childrenRect.height
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
