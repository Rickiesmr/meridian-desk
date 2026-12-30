// 大图里的那台电脑（DeviceHero）：平时是一张渲染图；远程进行中换成对应的两张——控制中屏幕里浮着另一台电脑的画面，
// 被控制中屏幕四周一圈彩光（tools/art/render.py 的 state）。两张只差光的颜色，来回淡入淡出，光就流动起来。
// 图里不写字（用户 2026-12-30 嫌写字土）：状态由下面的状态胶囊写。纯装饰，不进读屏。
import QtQuick
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// desktop / laptop / mini / imac
    property string formFactor: "desktop"
    /// controlling / controlled / 空
    property string activity

    Accessible.ignored: true

    OdArt {
        name: root.activity ? root.formFactor + "-" + root.activity : root.formFactor
        anchors.fill: parent
    }
    OdArt {
        id: drift
        name: root.activity ? root.formFactor + "-" + root.activity + "-2" : ""
        visible: root.activity !== ""
        anchors.fill: parent
        opacity: 0
        SequentialAnimation on opacity {
            running: drift.visible && root.visible && !reducedMotion
            loops: Animation.Infinite
            NumberAnimation { from: 0; to: 1; duration: Theme.durationBreathe; easing.type: Easing.InOutSine }
            NumberAnimation { from: 1; to: 0; duration: Theme.durationBreathe; easing.type: Easing.InOutSine }
        }
    }
}
