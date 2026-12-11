// 串流工具条下方展开的面板（design.md 3b StreamToolbar；R-007、R-035）：画质、显示器、文件传输三选一，开关在 StreamToolbar。
// 从 StreamToolbar 拆出来：工具条加了文件传输后超过 200 行。
import QtQuick
import onedesk.theme

Rectangle {
    id: box

    /// 展开哪个："quality"、"display"、"files"
    property string panel
    /// 这次连接的画质：{ width, height, fps, bitrateKbps }
    property var quality: ({})
    /// 那台电脑的显示器：[{ index, name, primary, width, height }]
    property var displays: []
    /// 正在推的显示器编号
    property int currentDisplay
    /// FileShelf（SessionModel.shelf）
    property var shelf
    /// 点了“按新画质重新连接”
    signal qualityApplied(int width, int height, int fps, int bitrateKbps)
    /// 在显示器菜单里选了一块
    signal displayPicked(int index)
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
    Keys.onEscapePressed: box.closeRequested()

    QualityPanel {
        id: qualityPanel
        visible: box.panel === "quality"
        anchors.fill: parent
        anchors.margins: Theme.space4
        quality: box.quality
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
        onPicked: index => box.displayPicked(index)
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
