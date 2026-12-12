// 防窥画面（PrivacyCover，R-037）里满屏的 Go 代码：屏幕按等宽字的宽度分成几列，每列底部不断冒出新行、整列往上滚，
// 一打开就是满的（用户 2026-12-12：“整个屏幕布满代码”）。各列不同时冒行，看起来像几个程序在同时跑。
// 代码和上色在 gocode.js；这里只排版和计时。
import QtQuick
import meridiandesk.theme
import "gocode.js" as GoCode

Item {
    id: root

    /// 开着才冒新行（盖住屏幕时）
    property bool running

    /// 清空重来：每列先填满一屏
    function restart() {
        GoCode.setColors({ string: Theme.coverString, keyword: Theme.coverKeyword, func: Theme.coverFunc,
                           comment: Theme.coverComment, number: Theme.coverNumber })
        for (let i = 0; i < columns.count; i++)
            columns.itemAt(i).fill()
    }

    clip: true

    TextMetrics {
        id: glyph
        font.family: Theme.fontMono
        font.pixelSize: Theme.fontTitle3
        text: "M"
    }

    Repeater {
        id: columns
        // 一列 80 个字宽：行号 7 个字加上最长约 70 个字的代码行（gocode.js），宽屏上多分几列铺满
        model: Math.max(1, Math.floor(root.width / (glyph.advanceWidth * 80)))
        delegate: Text {
            /// 这一列的代码行（已上色），旧的在前
            property var lines: []
            /// 这一列自己的代码来源：每列接的代码段不一样
            property var source: GoCode.stream()
            readonly property int maxLines: Math.ceil(root.height / fontInfo.pixelSize / lineHeight) + 1

            /// 冒一行；还没满一屏（刚打开、屏幕刚变大）就先补满，满屏代码不靠慢慢滚出来
            function push() {
                let l = lines.slice()
                do
                    l.push(source.next())
                while (l.length < maxLines)
                lines = l.length > maxLines ? l.slice(l.length - maxLines) : l
            }
            /// 清空重新填满
            function fill() {
                lines = []
                push()
            }

            x: index * root.width / columns.count + Theme.space4
            width: root.width / columns.count - Theme.space4 * 2
            anchors.bottom: parent.bottom
            textFormat: Text.StyledText
            text: lines.join("<br>")
            color: Theme.coverText
            font.family: Theme.fontMono
            font.pixelSize: Theme.fontTitle3
            lineHeight: 1.35
            elide: Text.ElideNone
            wrapMode: Text.NoWrap
        }
    }

    Timer {
        interval: Theme.durationCodeLine
        running: root.running
        repeat: true
        onTriggered: {
            for (let i = 0; i < columns.count; i++) {
                if (Math.random() < 0.6)  // 大约六成的列这一拍冒一行，各列错开
                    columns.itemAt(i).push()
            }
        }
    }
}
