// 串流工具条收起时屏幕顶上的把手（StreamToolbar 用，R-007）：一小颗深色胶囊，浅色、深色的远程桌面上都看得见，
// 告诉人工具条在这里；鼠标移上去整条滑下来。工具条被左右拖过时把手跟着在那个位置（用户 2026-12-12）。
import QtQuick
import meridiandesk.theme

Rectangle {
    y: Theme.space1 / 2
    width: Theme.sizeNavIcon * 4
    height: Theme.space2 + 2
    radius: height / 2
    color: Theme.streamBar
    border.width: 1
    border.color: Theme.streamButton
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("显示串流工具条")

    Rectangle {
        anchors.centerIn: parent
        width: parent.width / 2
        height: Theme.space1 / 2
        radius: height / 2
        color: Theme.streamSpinTrack
    }
}
