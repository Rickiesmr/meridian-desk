// 发送浮窗（FileDropPad，R-031）里发文件时的细进度条。从 FileDropPad 拆出来，让它不超过 200 行。
import QtQuick
import meridiandesk.theme

Rectangle {
    /// 发了多少 0～1
    property real progress

    height: Theme.space1
    radius: height / 2
    color: Theme.hairline

    Rectangle {
        width: parent.width * parent.progress
        height: parent.height
        radius: parent.radius
        color: Theme.accent
    }
}
