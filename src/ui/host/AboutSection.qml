// 本机设置最下面的“关于”（原型 renderSettings 的「关于」节 .kv；design.md 3b HostSettingsPage；R-015，K-12）。
// 左列键名、右列内容：版本（含提交哈希，没有新版本时写“已是最新”）、许可证、源码地址、第三方组件和“查看全部许可证原文”。
// 内容全部来自组网服务（ipc.GetAbout，构建时写进去的），按 README 从源码编出来的程序显示的版本号、提交哈希和发布包一致。
import QtQuick
import onedesk.theme

Grid {
    id: kv

    /// AboutModel：version、commit、license、sourceUrl、thirdParty、updateVersion、openLicenses
    property var about

    width: parent ? parent.width : 0
    columns: 2
    columnSpacing: Theme.space3
    rowSpacing: Theme.space1 + 2
    topPadding: Theme.space3
    bottomPadding: Theme.space3

    Key { text: qsTr("版本") }
    Value {
        textFormat: Text.RichText  // StyledText 不认 font face，提交哈希要等宽字
        text: qsTr("%1（提交 <span style=\"font-family:'%2'\">%3</span>）").arg(kv.about.version).arg(Theme.fontMono).arg(kv.about.commit)
              + (kv.about.updateVersion === "" ? qsTr("，已是最新") : "")
    }

    Key { text: qsTr("许可证") }
    Value { text: qsTr("%1。你可以自由使用、修改和再分发，再分发时要同样公开源码。").arg(kv.about.license) }

    Key { text: qsTr("源码") }
    Value {
        textFormat: Text.StyledText
        text: "<a href=\"%1\">%1</a>".arg(kv.about.sourceUrl)
        linkColor: Theme.link
        onLinkActivated: (url) => Qt.openUrlExternally(url)
        HoverHandler { cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
    }

    Key { text: qsTr("第三方组件") }
    Column {
        width: kv.width - Theme.sizeKvKey - kv.columnSpacing
        spacing: Theme.space1 / 2
        Value { text: kv.about.thirdParty }
        Text {
            text: qsTr("查看全部许可证原文")
            color: Theme.link
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
            Accessible.role: Accessible.Link
            Accessible.name: text
            Accessible.onPressAction: kv.about.openLicenses()
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: kv.about.openLicenses()
            }
        }
    }

    // 键名（原型 .kv dt）：固定宽度、次要文字色
    component Key: Text {
        width: Theme.sizeKvKey
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }

    // 内容（原型 .kv dd）：占满剩下的宽度、可换行
    component Value: Text {
        width: kv.width - Theme.sizeKvKey - kv.columnSpacing
        color: Theme.text1
        wrapMode: Text.Wrap  // 按词换行，FFmpeg 这类英文名不拆开；放不下一个词（长网址）时才拆
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }
}
