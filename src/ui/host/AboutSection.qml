// 本机设置最下面的“关于”（原型 renderSettings 的「关于」节 .kv；design.md 3b HostSettingsPage；R-015，K-12）。
// 左列键名、右列内容：版本（含提交哈希和更新状态，下面「检查更新」/「更新到 x.y.z」按钮）、许可证、源码地址、第三方组件和“查看全部许可证原文”。
// 内容全部来自组网服务（ipc.GetAbout，构建时写进去的），按 README 从源码编出来的程序显示的版本号、提交哈希和发布包一致。
import QtQuick
import onedesk.theme
import "../base"

Grid {
    id: kv

    /// AboutModel：version、commit、license、sourceUrl、thirdParty、updateVersion、updateChecking、updateChecked、
    /// updateProblem、updateBusy、updateMessage、updateOk、checkUpdate、applyUpdate、openLicenses
    property var about

    width: parent ? parent.width : 0
    columns: 2
    columnSpacing: Theme.space3
    rowSpacing: Theme.space1 + 2
    topPadding: Theme.space3
    bottomPadding: Theme.space3

    Key { text: qsTr("版本") }
    // 版本号后面写更新状态，下面一个按钮：没有新版本时「检查更新」，有新版本时「更新到 x.y.z」（2026-12-11 用户：
    // “本机设置里有个检查更新按钮，有新版本就可以点击更新”；顶上的“可以更新”卡片翻到最下面时看不见）。
    // 没查成（包里没带更新令牌、连不上发布页）写原因，不写“已是最新”。
    Column {
        width: kv.width - Theme.sizeKvKey - kv.columnSpacing
        spacing: Theme.space1 + 2
        Value {
            textFormat: Text.RichText  // StyledText 不认 font face，提交哈希要等宽字
            text: qsTr("%1（提交 <span style=\"font-family:'%2'\">%3</span>）").arg(kv.about.version).arg(Theme.fontMono).arg(kv.about.commit)
                  + (kv.about.updateVersion !== "" ? qsTr("，可以更新到 %1").arg(kv.about.updateVersion)
                     : kv.about.updateChecking ? qsTr("，正在检查更新…")
                     : kv.about.updateChecked ? qsTr("，已是最新")
                     : kv.about.updateProblem !== "" ? qsTr("。%1").arg(kv.about.updateProblem) : "")
        }
        OdButton {
            text: kv.about.updateVersion !== "" ? qsTr("更新到 %1").arg(kv.about.updateVersion) : qsTr("检查更新")
            kind: kv.about.updateVersion !== "" ? "primary" : "normal"
            small: true
            loading: kv.about.updateChecking || kv.about.updateBusy
            enabled: !kv.about.updateOk
            onClicked: kv.about.updateVersion !== "" ? kv.about.applyUpdate() : kv.about.checkUpdate()
        }
        Value {
            visible: kv.about.updateMessage !== ""
            text: kv.about.updateMessage
            color: kv.about.updateOk ? Theme.green : Theme.red
            Accessible.role: Accessible.AlertMessage
        }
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
