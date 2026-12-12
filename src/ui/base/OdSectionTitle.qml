// 设计系统基础组件：设置页、分享管理页里一节的小标题（原型 .sect > h3：灰色、11.5 号、半粗）。
// 从 HostSettingsPage 的内联组件提出来，分享管理页（K-06）也用。
import QtQuick
import meridiandesk.theme

Text {
    leftPadding: Theme.space1
    topPadding: Theme.space2
    color: Theme.text3
    font.family: Theme.fontFamily
    font.pixelSize: Theme.fontCaption
    font.weight: Theme.weightSemibold
    Accessible.role: Accessible.Heading
}
