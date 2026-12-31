// 由 tools/gen_theme.py 从 docs/system/design-system/tokens.json 生成，不手改（docs/standards/frontend.md）。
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
    readonly property color windowSolid: dark ? "#1E1E20" : "#F5F5F7"
    readonly property color selectionSub: dark ? "#D1FFFFFF" : "#D1FFFFFF"
    readonly property color selectionChip: dark ? "#38FFFFFF" : "#38FFFFFF"
    readonly property color accentShadow: dark ? "#590A84FF" : "#520066D6"
    readonly property color glow: dark ? "#8C0A84FF" : "#73007AFF"
    readonly property color glowRelay: dark ? "#73FF9F0A" : "#73FF9F0A"
    readonly property color glowError: dark ? "#66FF453A" : "#66FF453A"
    readonly property color glowIdle: dark ? "#4C8E8E93" : "#4C8E8E93"
    readonly property color glowControlled: dark ? "#80965AFF" : "#80965AFF"
    readonly property color sparkFill: dark ? "#470A84FF" : "#470A84FF"
    readonly property color tintBlue: dark ? "#240A84FF" : "#14007AFF"
    readonly property color tintOrange: dark ? "#1FFF9F0A" : "#1AFF9500"
    readonly property color tintRed: dark ? "#1AFF6961" : "#14FF3B30"
    readonly property color tintGreen: dark ? "#1F30D158" : "#1A34C759"
    readonly property color link: dark ? "#4DA3FF" : "#0066D6"
    readonly property color navIcon: dark ? "#0A84FF" : "#0066D6"
    readonly property color tileBlue: dark ? "#0A84FF" : "#0A84FF"
    readonly property color tileGreen: dark ? "#34C759" : "#34C759"
    readonly property color tileOrange: dark ? "#FF9500" : "#FF9500"
    readonly property color tilePurple: dark ? "#AF52DE" : "#AF52DE"
    readonly property color streamButton: dark ? "#24FFFFFF" : "#24FFFFFF"
    readonly property color streamRed: dark ? "#FF7D75" : "#FF7D75"
    readonly property color streamText: dark ? "#FFFFFF" : "#FFFFFF"
    readonly property color streamGreen: dark ? "#30D158" : "#30D158"
    readonly property color streamOrange: dark ? "#FF9F0A" : "#FF9F0A"
    readonly property color streamTitle: dark ? "#FFFFFF" : "#FFFFFF"
    readonly property color streamTitleText: dark ? "#1D1D1F" : "#1D1D1F"
    readonly property color streamTitleGreen: dark ? "#1A7F37" : "#1A7F37"
    readonly property color streamTitleOrange: dark ? "#9F5300" : "#9F5300"
    readonly property color streamScrim: dark ? "#73000000" : "#73000000"
    readonly property color streamSpinTrack: dark ? "#40FFFFFF" : "#40FFFFFF"
    readonly property color streamCanvas: dark ? "#000000" : "#000000"
    readonly property color streamGlow: dark ? "#290A84FF" : "#290A84FF"
    readonly property color coverCanvas: dark ? "#0B1220" : "#0B1220"
    readonly property color coverPill: dark ? "#E60B1220" : "#E60B1220"
    readonly property color coverPillBorder: dark ? "#3358A6FF" : "#3358A6FF"
    readonly property color coverText: dark ? "#C9D1D9" : "#C9D1D9"
    readonly property color coverKeyword: dark ? "#FF7B72" : "#FF7B72"
    readonly property color coverString: dark ? "#A5D6FF" : "#A5D6FF"
    readonly property color coverFunc: dark ? "#D2A8FF" : "#D2A8FF"
    readonly property color coverComment: dark ? "#6E7681" : "#6E7681"
    readonly property color coverNumber: dark ? "#79C0FF" : "#79C0FF"
    readonly property color surfaceTop: dark ? "#3D4048" : "#FFFFFF"
    readonly property color surfaceBottom: dark ? "#32343B" : "#FCFDFF"
    readonly property color sheen: dark ? "#2EFFFFFF" : "#FFFFFF"
    readonly property color shade: dark ? "#4C000000" : "#1A182448"
    readonly property color shadeFloat: dark ? "#99000000" : "#420E1838"
    readonly property color keyTop: dark ? "#646873" : "#FFFFFF"
    readonly property color keyBottom: dark ? "#50535D" : "#F4F6FA"
    readonly property color keyEdge: dark ? "#73000000" : "#2E182448"
    readonly property color grooveTop: dark ? "#52000000" : "#1C182448"
    readonly property color grooveBottom: dark ? "#29000000" : "#0D182448"
    readonly property color accentTop: dark ? "#1A70E0" : "#1A70E0"
    readonly property color accentBottom: dark ? "#0A66DA" : "#0A66DA"
    readonly property color accentEdge: dark ? "#0A5AC2" : "#0A5AC2"
    readonly property color stopTop: dark ? "#D93A30" : "#D93A30"
    readonly property color stopBottom: dark ? "#CB2E24" : "#CB2E24"
    readonly property color stopEdge: dark ? "#A9231A" : "#A9231A"
    readonly property color glassTop: dark ? "#FB4C5264" : "#FB4C5264"
    readonly property color glassBottom: dark ? "#FB2E323F" : "#FB2E323F"
    readonly property color glassSheen: dark ? "#57FFFFFF" : "#57FFFFFF"
    readonly property color glassKeyTop: dark ? "#33FFFFFF" : "#33FFFFFF"
    readonly property color glassKeyBottom: dark ? "#17FFFFFF" : "#17FFFFFF"
    readonly property color glassGrooveTop: dark ? "#47000000" : "#47000000"
    readonly property color glassGrooveBottom: dark ? "#26000000" : "#26000000"
    readonly property color streamGrooveTop: dark ? "#E2E7F0" : "#E2E7F0"
    readonly property color streamGrooveBottom: dark ? "#F3F6FA" : "#F3F6FA"

    // 字体：Mac 用系统字体（SF + 苹方），Windows 用微软雅黑 UI（中英文都覆盖）。
    // Mac 上不能写空字符串（2026-12-12 实测）：Qt 会落到一种数字很宽的后备字体，数字间距不齐；取应用默认字体就正常
    readonly property string fontFamily: Qt.platform.os === "osx" ? Qt.application.font.family : "Microsoft YaHei UI"
    // 等宽：提交哈希、组网地址这类要逐字核对的（原型 .mono：SF Mono / Consolas）
    readonly property string fontMono: Qt.platform.os === "osx" ? "Menlo" : "Consolas"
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
    readonly property int radiusNotice: 16
    readonly property int sizeControlHeight: 28
    readonly property int sizeButtonHeight: 34
    readonly property int sizeRowHeight: 62
    readonly property int sizeSidebar: 220
    readonly property int sizeInspector: 360
    readonly property int sizeWindowMinWidth: 760
    readonly property int sizeWindowMinHeight: 520
    readonly property int sizeWindowWidth: 1180
    readonly property int sizeWindowHeight: 720
    readonly property int sizeNavIcon: 16
    readonly property int sizeIconBox: 44
    readonly property int sizeIconGlyph: 26
    readonly property int sizeHero: 172
    readonly property int sizeHeroDevice: 252
    readonly property int sizePath: 74
    readonly property int sizeSpark: 40
    readonly property int sizeSearch: 180
    readonly property int sizeStatusDot: 7
    readonly property int sizeChevron: 12
    readonly property int sizeSidebarCompact: 64
    readonly property int sizeSettings: 680
    readonly property int sizeInspectorNarrow: 320
    readonly property int sizeWizardSide: 300
    readonly property int sizeWizardStage: 560
    readonly property int sizeWizardHero: 132
    readonly property int sizeWizardNode: 46
    readonly property int sizeLogo: 40
    readonly property int sizeStepDot: 22
    readonly property int sizeTileIcon: 32
    readonly property int sizeSegmented: 208
    readonly property int sizeReconnectBox: 380
    readonly property int sizeSpinner: 34
    readonly property int sizeSpinnerStroke: 3
    readonly property int sizePinField: 120
    readonly property int sizeNotice: 340
    readonly property int sizeNoticeLogo: 30
    readonly property int sizeKvKey: 110
    readonly property int sizeAsk: 400
    readonly property int sizeAvatar: 32
    readonly property int sizeCheckbox: 15
    readonly property int sizeWaitbar: 4
    readonly property int sizeFileDate: 116
    readonly property int sizeFileType: 78
    readonly property int sizeFileSize: 68
    readonly property int sizeFileCheck: 32
    readonly property int sizeMenu: 272
    readonly property int sizeMenuHeader: 104
    readonly property int sizeHeroRings: 196
    readonly property int sizeThumb: 54
    readonly property int sizeTab: 168
    readonly property int sizeTabMin: 60

    // 断点：窗口比它窄时收起（medium 以下侧栏只剩图标，wide 以下检查器变窄，原型 @media）
    readonly property int breakMedium: 980
    readonly property int breakWide: 1100
    // 动效时长（毫秒）和曲线（QML 的 Easing.BezierSpline 要 [x1, y1, x2, y2, 1, 1]）
    readonly property int durationFast: 250
    readonly property int durationBase: 450
    readonly property int durationSlow: 750
    readonly property int durationSelect: 550
    readonly property int durationSwap: 600
    readonly property int durationCount: 900
    readonly property int durationDraw: 1400
    readonly property int durationFlow: 1000
    readonly property int durationHop: 1600
    readonly property int durationBreathe: 2400
    readonly property int durationSpin: 800
    readonly property int durationNoticeLife: 12000
    readonly property int durationCodeLine: 350
    readonly property var springCurve: [0.32, 0.72, 0, 1, 1, 1]
    readonly property var easeCurve: [0.25, 0.1, 0.25, 1, 1, 1]
}
