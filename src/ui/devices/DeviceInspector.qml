// 设备检查器（design.md 3b DeviceInspector；原型 .insp；R-004、R-008、R-009、R-010、R-011、R-017）：点开列表里的一台电脑，
// 右栏从上到下是渲染图（DeviceHero）、名字（DeviceName，可改名 R-027）、“系统，版本”、状态胶囊、连接路径、连接数据和延迟曲线（LinkStats，连得上时）、
// 状态说明和提示块（DeviceNotes），底部是按钮（InspectorActions）。换设备时内容淡入上浮、数字和曲线重来。
// 数据都来自 DevicesModel.device()，这里不拼状态文字。
import QtQuick
import meridiandesk.theme
import "../base"

Rectangle {
    id: root

    /// DevicesModel.device() 给的一台设备；空表时不显示内容
    property var device: ({})
    /// 对这台正在进行的操作：recheck / restart / fallback，没有时为空
    property string acting
    /// 正在连这台
    property bool connecting: false
    /// 已经连上这台
    property bool connected: false
    /// 正在等别的电脑放行：这台先不能点连接
    property bool blocked: false
    /// 按钮上面的一句结果（重新检测、远程重启、兜底远程桌面），没有时为空
    property string note
    /// note 是不是出错（红字）
    property bool noteError: true
    /// 连上后开流的画质（SessionModel.defaultQuality：fps、bitrateKbps）
    property var quality: ({})
    /// 点了“连接 / 请求控制”
    signal connectRequested()
    /// 点了“切到画面”
    signal showRequested()
    /// 点了“取消连接 / 断开连接”
    signal cancelRequested()
    /// 点了“重新检测”（K-02）
    signal recheckRequested()
    /// 点了“远程重启服务”（K-07）
    signal restartRequested()
    /// 点了“兜底远程桌面”（K-08）
    signal fallbackRequested()
    /// 改了名字（DeviceName，R-027）
    signal renameRequested(string name)
    /// 本机点了“打开本机设置”
    signal settingsRequested()

    readonly property bool has: device && device.id !== undefined
    // 能连（没有异常标签）才画数据卡和曲线；路线照原型 pathSvg：被控中也画直连线，其余画虚线写原因
    // 正在控制它时对方报的是“正在被控制”，这时照样能连，数据卡照常画
    readonly property bool live: has && (connected || device.statusKind === "direct" || device.statusKind === "relay" || device.statusKind === "linking")
    /// 大图上的远程状态（DeviceHero.activity）
    readonly property string activity: connected ? "controlling" : has && device.isSelf && device.label === "busy" ? "controlled" : ""
    readonly property string pathKind: live || (has && device.statusKind === "busy") ? device.linkKind : "none"
    readonly property var idleWhy: ({ host_abnormal: qsTr("组网在线，推流服务没响应"), not_open: qsTr("组网在线，没开放控制"),
                                      waiting_login: qsTr("组网在线，等人登录"), version_too_old: qsTr("组网在线，版本说不通"),
                                      missing_permission: qsTr("组网在线，缺少权限"), unreachable: qsTr("组网在线，软件没回应") })
    readonly property var samples: has ? device.latencySamples : []
    /// 正在显示的那台的 id：换了才播淡入、重放数字和曲线
    property string shownId

    color: Theme.inspector
    Accessible.role: Accessible.Pane
    Accessible.name: has ? device.name : ""

    onDeviceChanged: if (has && device.id !== shownId) {
        shownId = device.id
        nameRow.editing = false
        actions.whyShown = false
        swap.restart()
        stats.replay()
    }

    Rectangle { width: 1; height: parent.height; color: Theme.hairline }  // 左边的分隔线

    HoverHandler { id: pointer }  // 指针在检查器里时，大图跟着倾斜（motion.heroTilt）

    Flickable {
        anchors.fill: parent
        anchors.leftMargin: Theme.space5
        anchors.rightMargin: Theme.space5
        anchors.topMargin: Theme.space4 + 2
        anchors.bottomMargin: actions.height + Theme.space5 + Theme.space4 + (result.visible ? result.height + Theme.space2 : 0)
        contentHeight: column.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        visible: root.has

        Column {
            id: column
            width: parent.width
            spacing: Theme.space1 / 2
            transform: Translate { id: shift }

            ParallelAnimation {
                id: swap
                NumberAnimation { target: column; property: "opacity"; from: 0; to: 1; duration: Theme.durationSwap; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
                NumberAnimation { target: shift; property: "y"; from: Theme.space3 - 2; to: 0; duration: Theme.durationSwap; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
            }

            DeviceHero {
                width: parent.width
                formFactor: root.has ? root.device.formFactor : "desktop"
                activity: root.activity
                glow: !root.has || root.connected ? Theme.glow : root.activity ? Theme.glowControlled
                    : root.device.statusKind === "relay" || root.device.statusKind === "warn" ? Theme.glowRelay
                    : root.device.statusKind === "error" ? Theme.glowError
                    : !root.device.isSelf && !root.live ? Theme.glowIdle : Theme.glow
                tiltX: pointer.hovered ? pointer.point.position.x / root.width - 0.5 : 0
                tiltY: pointer.hovered ? pointer.point.position.y / root.height - 0.5 : 0
            }
            DeviceName {
                id: nameRow
                width: parent.width
                name: root.has ? root.device.name : ""
                canRename: root.has && root.device.group === "mine" && (root.device.isSelf || root.device.online)
                busy: root.acting !== ""
                onRenameRequested: name => root.renameRequested(name)
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: !root.has ? "" : [root.device.osDisplay, root.device.appVersion ? qsTr("版本 %1").arg(root.device.appVersion) : "",
                                         root.device.group === "shared" && root.device.ownerName ? qsTr("%1 分享给你").arg(root.device.ownerName) : ""]
                                        .filter(s => s).join(qsTr("，"))
                color: Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }
            Item {
                width: parent.width
                height: chip.height + Theme.space2
                OdStatus {
                    id: chip
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    text: root.connected ? qsTr("控制中") : root.has ? root.device.statusText : ""
                    kind: root.connected ? "busy" : root.has ? root.device.statusKind : "neutral"
                }
            }
            ConnectionPath {
                width: parent.width
                height: implicitHeight + Theme.space4
                visible: root.has && !root.device.isSelf
                kind: root.pathKind
                relayName: root.has ? root.device.relayName : ""
                idleText: root.has && root.idleWhy[root.device.label] || qsTr("没有连接")
            }
            LinkStats {
                id: stats
                width: parent.width
                visible: root.live
                latencyMs: root.samples.length ? root.samples[root.samples.length - 1] : (root.has ? root.device.latencyMs : 0)
                fps: root.quality.fps || 0
                mbps: Math.round((root.quality.bitrateKbps || 0) / 1000)
                samples: root.samples
            }
            DeviceNotes {
                width: parent.width
                device: root.device
                whyShown: actions.whyShown
            }
        }
    }

    Text {  // 操作结果（重新检测、远程重启、兜底远程桌面）
        id: result
        width: actions.width
        anchors.left: actions.left
        anchors.bottom: actions.top
        anchors.bottomMargin: Theme.space2
        visible: root.has && root.note.length > 0
        text: root.note
        color: root.noteError ? Theme.red : Theme.text2
        wrapMode: Text.Wrap
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }

    InspectorActions {
        id: actions
        visible: root.has
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.space5
        anchors.bottomMargin: Theme.space4 + 2
        device: root.has ? root.device : ({})
        acting: root.acting
        connecting: root.connecting
        connected: root.connected
        blocked: root.blocked
        onShowRequested: root.showRequested()
        onConnectRequested: root.connectRequested()
        onCancelRequested: root.cancelRequested()
        onRecheckRequested: root.recheckRequested()
        onRestartRequested: root.restartRequested()
        onFallbackRequested: root.fallbackRequested()
        onSettingsRequested: root.settingsRequested()
    }
}
