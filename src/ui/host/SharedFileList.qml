// 被控端发送浮窗里“对方放上来的文件”（R-035）：控制端放进串流工具条“文件传输”面板的文件，每个有「下载」，
// 点了由 FileFetcher 存进本机「下载」；下载中显示进度，下完显示“已存进「下载」”，按钮换成「打开文件夹」。
// 只收自己点了下载的：控制端不能往这台电脑硬塞文件（node/fileshelf.go）。文字取自 errors.md「文件传输」。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// AgentModel.offers：[{ id, name, sizeText }]
    property var offers: []
    /// FileFetcher
    property var fetcher

    spacing: Theme.space2

    Text {
        text: qsTr("对方放上来的文件")
        color: Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        font.weight: Theme.weightSemibold
    }

    Repeater {
        model: root.offers

        Column {
            id: item
            /// 这个文件：{ id, name, sizeText }
            required property var modelData
            /// 下载状态：{ state, progress, message, folderUrl }，没点过下载时为空
            readonly property var st: root.fetcher.states[modelData.id] || ({})

            width: root.width
            spacing: Theme.space1

            Item {
                width: parent.width
                height: Math.max(name.implicitHeight, button.height)
                Text {
                    id: name
                    anchors.left: parent.left
                    anchors.right: button.left
                    anchors.rightMargin: Theme.space2
                    anchors.verticalCenter: parent.verticalCenter
                    text: item.modelData.name
                    elide: Text.ElideMiddle
                    color: Theme.text1
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontFootnote
                }
                OdButton {
                    id: button
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    small: true
                    loading: item.st.state === "downloading"
                    text: item.st.state === "saved" ? qsTr("打开文件夹") : qsTr("下载")
                    accessibleName: item.st.state === "saved" ? qsTr("打开 %1 所在的文件夹").arg(item.modelData.name)
                                                              : qsTr("下载 %1").arg(item.modelData.name)
                    onClicked: item.st.state === "saved" ? Qt.openUrlExternally(item.st.folderUrl)
                                                         : root.fetcher.download(item.modelData.id)
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: item.st.state === "downloading" ? qsTr("正在下载，%1%").arg(Math.floor(item.st.progress * 100))
                    : item.st.state === "saved" ? qsTr("已存进「下载」")
                    : item.st.state === "error" ? item.st.message
                    : item.modelData.sizeText
                color: item.st.state === "error" ? Theme.red : Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
            }
            Rectangle {  // 进度条：只在下的时候
                visible: item.st.state === "downloading"
                width: parent.width
                height: Theme.space1
                radius: height / 2
                color: Theme.hairline
                Rectangle {
                    width: parent.width * (item.st.progress || 0)
                    height: parent.height
                    radius: parent.radius
                    color: Theme.accent
                }
            }
        }
    }
}
