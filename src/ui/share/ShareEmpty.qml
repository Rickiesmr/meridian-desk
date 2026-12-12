// 分享管理页里名单或连接记录为空时的一行（原型 .empty 的简化：卡片里居中一行标题、一行说明；K-06）。
// 空状态写下一步能做什么（分享名单为空时指向“打开分享页”）。
import QtQuick
import meridiandesk.theme

Column {
    /// 标题
    property string heading
    /// 说明，可为空
    property string detail

    width: parent.width
    topPadding: Theme.space5
    bottomPadding: Theme.space5
    spacing: Theme.space1
    Text {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        text: parent.heading
        color: Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody
        font.weight: Theme.weightSemibold
    }
    Text {
        width: parent.width
        visible: parent.detail !== ""
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: parent.detail
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }
}
