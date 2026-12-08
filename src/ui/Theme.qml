// 由 tools/gen_theme.py 从 docs/system/design-system/tokens.json 生成，不手改（docs/standards/frontend.md）。
// 颜色默认跟随系统深浅色；字号是像素（tokens.json 按 macOS 的 pt 写，Qt 在两边都按逻辑像素画，视觉一致）。
pragma Singleton
import QtQuick

QtObject {
    /// 系统当前是深色模式
    readonly property bool dark: Qt.styleHints.colorScheme === Qt.ColorScheme.Dark

    // 颜色（只表示状态：绿直连、橙中继、红异常、蓝选中和主按钮）
    readonly property color window: dark ? "#B21E1E20" : "#B8FFFFFF"
    readonly property color sidebar: dark ? "#8C28282C" : "#9EECECF0"
    readonly property color content: dark ? "#8C1C1C1E" : "#8CFFFFFF"
    readonly property color inspector: dark ? "#B8222224" : "#C7FAFAFC"
    readonly property color card: dark ? "#0FFFFFFF" : "#FFFFFF"
    readonly property color hairline: dark ? "#1AFFFFFF" : "#1A000000"
    readonly property color field: dark ? "#3D767680" : "#1F767680"
    readonly property color track: dark ? "#5C787880" : "#3D787880"
    readonly property color segKnob: dark ? "#E6636366" : "#FFFFFF"
    readonly property color text1: dark ? "#F5F5F7" : "#1D1D1F"
    readonly property color text2: dark ? "#B2EBEBF5" : "#D13C3C43"
    readonly property color text3: dark ? "#8FEBEBF5" : "#B83C3C43"
    readonly property color accent: dark ? "#0066D6" : "#0066D6"
    readonly property color textOnAccent: dark ? "#FFFFFF" : "#FFFFFF"
    readonly property color selection: dark ? "#0066D6" : "#0066D6"
    readonly property color sidebarSelection: dark ? "#1AFFFFFF" : "#12000000"
    readonly property color green: dark ? "#30D158" : "#1A7F37"
    readonly property color orange: dark ? "#FF9F0A" : "#9F5300"
    readonly property color red: dark ? "#FF6961" : "#D12C22"
    readonly property color switchOn: dark ? "#30D158" : "#34C759"
    readonly property color focus: dark ? "#8C0A84FF" : "#730066D6"
    readonly property color statusBg: dark ? "#33767680" : "#1A767680"

    // 字体：Mac 用系统字体（苹方 / SF），Windows 用微软雅黑 UI（中英文都覆盖）
    readonly property string fontFamily: Qt.platform.os === "osx" ? "" : "Microsoft YaHei UI"
    readonly property real fontCaption: 11.5
    readonly property real fontFootnote: 12
    readonly property real fontBody: 13
    readonly property real fontCallout: 13.5
    readonly property real fontTitle3: 16
    readonly property real fontTitle2: 19
    readonly property real fontTitle1: 22
    readonly property real fontStat: 20
    readonly property int weightRegular: 400
    readonly property int weightMedium: 500
    readonly property int weightSemibold: 600
    readonly property int weightBold: 600

    // 间距、圆角、尺寸
    readonly property int space1: 4
    readonly property int space2: 8
    readonly property int space3: 12
    readonly property int space4: 16
    readonly property int space5: 20
    readonly property int space6: 24
    readonly property int space8: 32
    readonly property int space10: 40
    readonly property int radiusControl: 8
    readonly property int radiusRow: 9
    readonly property int radiusButton: 10
    readonly property int radiusGroup: 12
    readonly property int radiusWindow: 14
    readonly property int radiusPill: 999
    readonly property int sizeControlHeight: 28
    readonly property int sizeButtonHeight: 34
    readonly property int sizeRowHeight: 58
    readonly property int sizeSidebar: 220
    readonly property int sizeInspector: 360
    readonly property int sizeWindowMinWidth: 760
    readonly property int sizeWindowMinHeight: 520

    // 动效时长（毫秒）
    readonly property int durationFast: 250
    readonly property int durationBase: 450
    readonly property int durationSlow: 750
}
