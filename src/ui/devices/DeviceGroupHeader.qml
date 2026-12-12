// 设备列表的分组标题（R-004：“我的电脑”“分享给我的”）。ListView 的 section.delegate，组名由 ListView 给。
import QtQuick
import meridiandesk.theme

Text {
    required property string section  // ListView 给的组名：mine / shared

    text: section === "shared" ? qsTr("分享给我的") : qsTr("我的电脑")
    color: Theme.text3
    topPadding: Theme.space3
    bottomPadding: Theme.space1
    leftPadding: Theme.space4
    font.family: Theme.fontFamily
    font.pixelSize: Theme.fontCaption
    font.weight: Theme.weightSemibold
    Accessible.role: Accessible.Heading
}
