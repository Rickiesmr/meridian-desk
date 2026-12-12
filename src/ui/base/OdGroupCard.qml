// 设计系统基础组件：一节的圆角卡片（原型 .grp-card）：里面的行左右留 14、上下贴边，放 SettingRow、分享名单这类行。
// 从 HostSettingsPage 的内联组件提出来，分享管理页（K-06）也用。宽度跟着父 Column。
import QtQuick
import meridiandesk.theme

Rectangle {
    /// 卡片里的行，从上往下排
    default property alias rows: inner.data

    width: parent.width
    height: inner.implicitHeight + Theme.space1
    radius: Theme.radiusGroup
    color: Theme.card
    border.width: 1
    border.color: Theme.hairline
    Column {
        id: inner
        x: Theme.space3 + 2
        y: Theme.space1 / 2
        width: parent.width - x * 2
    }
}
