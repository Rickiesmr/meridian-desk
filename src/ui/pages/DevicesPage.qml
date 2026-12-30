// 设备页（design.md 3b DevicesPage；原型 .view.devices；R-002、R-004、R-005、R-008）：左边是设备列表（标题“设备”、搜索、
// 分段、按组的卡片），右边是选中那台的检查器（窗口窄于 Theme.breakWide 时检查器 320）。点一行选中，在检查器里连接
// （不输 PIN）。标题行「用连接码连接」连不在组网里的电脑（R-036 公网直连）。放在 Shell 里，向导和串流层也在 Shell；“打开本机设置”经 settingsRequested 让 Shell 切页。
import QtQuick
import meridiandesk.theme
import meridiandesk.app
import "../base"
import "../devices"

Item {
    id: page

    /// 本页的设备列表（Shell 从这里读本机名字给侧栏）
    readonly property alias model: devices
    /// 正在连的那台设备（没有连接或已失败时为空），检查器的“连接”换成“取消连接 / 断开连接”
    readonly property string connectingId: SessionModel.phase === SessionModel.Idle || SessionModel.phase === SessionModel.Failed
                                           ? "" : connectingDevice
    /// 最近一次点了连接的设备
    property string connectingDevice
    /// 选中的设备（检查器显示它）；不在当前列表里时自动换成第一行
    property string currentId
    /// 检查器按钮上面的一句结果（重新检测失败、远程重启、兜底远程桌面）：{ text, error }
    property var note: ({ text: "", error: true })
    /// 本机开着的代理软件虚拟网卡名（Shell 从账号状态给，R-030）；不空时列表顶上提醒
    property string proxyTun
    /// 本机还开着官方 Tailscale（Shell 从账号状态给，D-11）；是时列表顶上提醒
    property bool officialClient: false
    /// 检查器里点了“打开本机设置”
    signal settingsRequested()

    DevicesModel {
        id: devices
        onRevisionChanged: { if (!device(page.currentId).id) page.currentId = idAt(0); SessionModel.followLink(device(SessionModel.deviceId)) }
        onActionFinished: (ok, message) => page.note = { text: message, error: !ok }
        onActingChanged: if (acting) page.note = { text: "", error: true }
        onVncRequested: (name, address) => Qt.createComponent("qrc:/meridiandesk/vnc/VncWindow.qml").createObject(page, { deviceName: name, address: address })
    }

    Rectangle {  // 中栏（列表）的半透明底，窗口材质从下面透上来
        id: mid
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: inspector.left
        color: Theme.content
    }

    Text {
        id: title
        text: qsTr("设备")
        color: Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontTitle1
        font.weight: Theme.weightSemibold
        anchors.left: mid.left
        anchors.top: parent.top
        anchors.leftMargin: Theme.space4 + 2
        anchors.topMargin: Theme.space3 + 2
        Accessible.role: Accessible.Heading
    }

    OdButton {
        small: true
        text: qsTr("用连接码连接")
        anchors.right: search.left
        anchors.rightMargin: Theme.space2
        anchors.verticalCenter: title.verticalCenter
        onClicked: directDialog.open()
    }

    DirectConnectDialog {
        id: directDialog
        onConnectRequested: (code, pin) => {
            page.connectingDevice = ""
            SessionModel.connectDirect(code, pin)
        }
    }

    OdSearchField {
        id: search
        width: Theme.sizeSearch
        placeholder: qsTr("搜索电脑")
        anchors.right: mid.right
        anchors.rightMargin: Theme.space4 + 2
        anchors.verticalCenter: title.verticalCenter
        onEdited: text => devices.query = text
    }

    OdSegmented {
        id: seg
        width: Theme.sizeSegmented
        options: [{ value: "all", text: qsTr("全部") }, { value: "mine", text: qsTr("我的电脑") }, { value: "shared", text: qsTr("分享给我的") }]
        current: devices.filter
        onActivated: value => devices.filter = value
        anchors.left: title.left
        anchors.top: title.bottom
        anchors.topMargin: Theme.space3 - 2
    }

    NetworkNotices {
        id: notices
        adapter: page.proxyTun
        officialClient: page.officialClient
        anchors.top: seg.bottom
        anchors.topMargin: Theme.space3
        anchors.left: mid.left
        anchors.right: mid.right
        anchors.leftMargin: Theme.space4
        anchors.rightMargin: Theme.space4
    }

    ServiceDownNotice {  // 单独占一块，不盖在列表上
        id: down
        visible: devices.status === DevicesModel.Unreachable
        anchors.top: notices.visible ? notices.bottom : seg.bottom
        anchors.topMargin: Theme.space3
        anchors.left: mid.left
        anchors.right: mid.right
        anchors.leftMargin: Theme.space4
        anchors.rightMargin: Theme.space4
        onRetryRequested: devices.retryLocal()
        onLogsRequested: devices.openDiagnostics()
    }

    DeviceList {
        id: list
        model: devices
        currentId: page.currentId
        controllingId: SessionModel.phase === SessionModel.Streaming ? page.connectingId : ""
        onSelected: id => page.currentId = id
        anchors.top: down.visible ? down.bottom : notices.visible ? notices.bottom : seg.bottom
        anchors.topMargin: down.visible || notices.visible ? Theme.space2 : Theme.space1 / 2
        anchors.left: mid.left
        anchors.right: mid.right
        anchors.bottom: card.visible ? card.top : parent.bottom
    }

    Text {
        anchors.centerIn: list
        width: Math.min(list.width - Theme.space8 * 2, Theme.sizeInspector + Theme.space5)
        visible: list.count === 0 && devices.status !== DevicesModel.Unreachable
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        lineHeight: 1.4
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody
        text: devices.status === DevicesModel.Loading ? qsTr("正在读取组网里的电脑…")
            : devices.query ? qsTr("没有叫“%1”的电脑。换个关键字，或清空搜索看全部").arg(devices.query)
            : devices.filter === "shared" ? qsTr("还没有人把电脑分享给你。对方在 Tailscale 里分享、你接受后，它就会出现在这里")
            : qsTr("还没有别的电脑。在另一台电脑上装好Meridian Desk并登录同一个账号，它就会出现在这里")
    }

    DeviceInspector {
        id: inspector
        width: page.width < Theme.breakWide ? Theme.sizeInspectorNarrow : Theme.sizeInspector
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.bottom: card.visible ? card.top : parent.bottom
        // revision 变了就重读：device() 是函数，QML 不会自己跟着列表刷新
        device: devices.revision >= 0 ? devices.device(page.currentId) : ({})
        acting: devices.acting === page.currentId && page.currentId !== "" ? devices.actingWhat : ""
        connecting: page.connectingId === page.currentId && page.currentId !== ""
        connected: connecting && SessionModel.phase === SessionModel.Streaming
        note: page.note.text
        noteError: page.note.error
        quality: SessionModel.defaultQuality
        onConnectRequested: {
            page.connectingDevice = device.id
            SessionModel.connectTo(device.id, device.name, device)
        }
        onCancelRequested: SessionModel.phase === SessionModel.Streaming ? SessionModel.disconnect() : SessionModel.cancel()
        onRecheckRequested: devices.recheck(device.id)
        onRestartRequested: devices.remoteRestart(device.id)
        onRenameRequested: name => devices.rename(device.id, name)
        onFallbackRequested: devices.fallbackConnect(device.id)
        onSettingsRequested: page.settingsRequested()
    }

    RequestWaitCard {
        id: card
        visible: SessionModel.phase !== SessionModel.Idle && SessionModel.phase !== SessionModel.Streaming && !SessionModel.dropped
        deviceName: SessionModel.deviceName
        outcome: SessionModel.phase === SessionModel.Waiting ? "waiting"
               : SessionModel.phase === SessionModel.Preparing ? (SessionModel.hostStarting ? "starting" : "preparing")
               : SessionModel.phase === SessionModel.Failed ? (SessionModel.endedAfterStream ? "ended" : "failed") : "asking"
        secondsLeft: SessionModel.secondsLeft
        queuePosition: SessionModel.queuePosition
        message: SessionModel.message
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.space4
        onCancelRequested: SessionModel.cancel()
        onDismissRequested: SessionModel.dismiss()
    }
}
