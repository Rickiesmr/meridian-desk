// 串流工具条下方展开的面板（design.md 3b StreamToolbar；R-007、R-035）：画质、显示器、文件传输三选一，开关在 StreamToolbar。
// 从 StreamToolbar 拆出来：工具条加了文件传输后超过 200 行。
// 展开时从工具条下面落下来（淡入、下移、放大），收起时往上收、淡出，播完才真的收（用户 2026-12-11：“弹出窗口要有动画效果”）；
// 系统关了动画（reducedMotion）时直接显示、收起。
import QtQuick
import meridiandesk.theme

Rectangle {
    id: box

    /// 要展开哪个（StreamToolbar.panel）："quality"、"display"、"files"，空 = 收起
    property string want
    /// 正在显示哪个：收起时等动画播完才变空
    property string panel

    onWantChanged: {
        if (want !== "") {
            leave.stop()
            panel = want
            if (!reducedMotion) enter.restart()
        } else if (panel !== "") {
            if (reducedMotion) panel = ""
            else leave.restart()
        }
    }
    /// 这次连接的画质：{ width, height, fps, bitrateKbps }
    property var quality: ({})
    /// 现在实际用的码率（千比特每秒）；0 = 被控端不支持自动码率
    property int liveBitrateKbps
    /// 那台电脑的显示器：[{ index, name, primary, width, height, scaleSteps }]
    property var displays: []
    /// 正在推的显示器编号
    property int currentDisplay
    /// 正在等对方改完显示缩放
    property bool scaleBusy
    /// FileShelf（SessionModel.shelf）
    property var shelf
    /// 点了“按新画质重新连接”
    signal qualityApplied(int width, int height, int fps, int bitrateKbps)
    /// 在显示器菜单里选了一块
    signal displayPicked(int index)
    /// 在显示器菜单里选了一档显示缩放（R-044）
    signal scalePicked(var step)
    /// 要收起（Esc、文件传输面板的“收起”）
    signal closeRequested()

    implicitWidth: Theme.sizeInspector
    width: implicitWidth
    height: (panel === "quality" ? qualityPanel.implicitHeight : panel === "files" ? files.implicitHeight
             : displayMenu.implicitHeight) + Theme.space4 * 2
    radius: Theme.radiusWindow
    color: Theme.streamBar
    border.width: 1
    border.color: Theme.streamButton
    visible: panel !== ""
    transformOrigin: Item.Top
    transform: Translate { id: shift }

    Shortcut {  // 不用 Keys：刚点开面板、或等对方改缩放时按钮都禁用着，没有控件拿着键盘焦点，Keys 收不到
        sequence: "Esc"
        enabled: box.want !== ""
        onActivated: box.closeRequested()
    }

    ParallelAnimation {
        id: enter
        NumberAnimation { target: box; property: "opacity"; from: 0; to: 1; duration: Theme.durationFast }
        NumberAnimation { target: box; property: "scale"; from: 0.94; to: 1; duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
        NumberAnimation { target: shift; property: "y"; from: -Theme.space3; to: 0; duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
    }
    SequentialAnimation {
        id: leave
        ParallelAnimation {
            NumberAnimation { target: box; property: "opacity"; to: 0; duration: Theme.durationFast * 0.6 }
            NumberAnimation { target: box; property: "scale"; to: 0.96; duration: Theme.durationFast * 0.6 }
            NumberAnimation { target: shift; property: "y"; to: -Theme.space2; duration: Theme.durationFast * 0.6; easing.type: Easing.InQuad }
        }
        ScriptAction { script: { box.panel = ""; box.opacity = 1; box.scale = 1; shift.y = 0 } }
    }

    QualityPanel {
        id: qualityPanel
        visible: box.panel === "quality"
        anchors.fill: parent
        anchors.margins: Theme.space4
        quality: box.quality
        liveBitrateKbps: box.liveBitrateKbps
        nativeRes: {
            const d = box.displays.find(x => x.index === box.currentDisplay)
            return d && d.width > 0 ? d.width + "x" + d.height : ""
        }
        onApplied: (w, h, fps, kbps) => box.qualityApplied(w, h, fps, kbps)
    }

    DisplayMenu {
        id: displayMenu
        visible: box.panel === "display"
        anchors.fill: parent
        anchors.margins: Theme.space4
        displays: box.displays
        currentDisplay: box.currentDisplay
        scaleBusy: box.scaleBusy
        onPicked: index => box.displayPicked(index)
        onScalePicked: step => box.scalePicked(step)
    }

    FileShelfPanel {
        id: files
        visible: box.panel === "files"
        anchors.fill: parent
        anchors.margins: Theme.space4
        shelf: box.shelf
        onCloseRequested: box.closeRequested()
    }
}
