// 设备页（design.md 3b DevicesPage；R-002、R-004、R-005）：同账号和分享给我的设备列表，点连接直接出画面（不输 PIN）。
// 放在 moonlight 主窗口的 StackView 里当首页；拿到放行后把 moonlight 的 StreamSegue 推上去出画面，关窗后回到这里。
import QtQuick
import QtQuick.Controls
import onedesk.theme
import onedesk.app
import "../base"
import "../devices"

Item {
    id: page

    /// 正在连的那台设备（没有连接或已失败时为空），用来让那一行的按钮显示“请稍候…”
    readonly property string connectingId: SessionModel.phase === SessionModel.Idle || SessionModel.phase === SessionModel.Failed
                                           ? "" : connectingDevice
    /// 最近一次点了连接的设备
    property string connectingDevice

    DevicesModel { id: devices }

    Connections {
        target: SessionModel
        function onStreamReady(appName) {
            page.StackView.view.push("qrc:/gui/StreamSegue.qml",
                                     { "session": SessionModel.takeSession(), "appName": appName })
        }
    }

    // 不透明底：窗口材质（毛玻璃）随设计系统的窗口样式一起做，这之前先用卡片底色，免得透出 moonlight 的背景
    Rectangle {
        anchors.fill: parent
        color: Theme.card
    }

    Text {
        id: title
        text: qsTr("设备")
        color: Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontTitle1
        font.weight: Theme.weightBold
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: Theme.space6
    }

    ListView {
        id: list
        model: devices
        clip: true
        spacing: Theme.space1
        anchors.top: title.bottom
        anchors.topMargin: Theme.space4
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: card.visible ? card.top : parent.bottom
        anchors.margins: Theme.space4
        // 外面包一层 Item 接模型角色：直接在 DeviceRow 上声明同名 required 属性会遮住 DeviceRow 自己的属性
        delegate: Item {
            id: cell
            required property string deviceId  // DevicesModel 的角色
            required property string name  // DevicesModel 的角色
            required property string osDisplay  // DevicesModel 的角色
            required property string statusText  // DevicesModel 的角色
            required property string statusKind  // DevicesModel 的角色
            required property bool canConnect  // DevicesModel 的角色
            required property bool isSelf  // DevicesModel 的角色
            width: ListView.view.width
            height: row.implicitHeight

            DeviceRow {
                id: row
                anchors.fill: parent
                name: cell.name
                osDisplay: cell.osDisplay
                statusText: cell.statusText
                statusKind: cell.statusKind
                canConnect: cell.canConnect
                isSelf: cell.isSelf
                connecting: page.connectingId === cell.deviceId
                onConnectRequested: {
                    page.connectingDevice = cell.deviceId
                    SessionModel.connectTo(cell.deviceId, cell.name)
                }
            }
        }
    }

    Text {
        anchors.centerIn: list
        visible: list.count === 0
        horizontalAlignment: Text.AlignHCenter
        color: devices.status === DevicesModel.Unreachable ? Theme.red : Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody
        text: devices.status === DevicesModel.Loading ? qsTr("正在读取设备…")
            : devices.status === DevicesModel.Unreachable ? qsTr("连不上本机的一体远控服务，正在重试")
            : qsTr("还没有别的电脑。在另一台电脑上装好一体远控并登录同一个账号，它就会出现在这里")
    }

    RequestWaitCard {
        id: card
        visible: SessionModel.phase !== SessionModel.Idle && SessionModel.phase !== SessionModel.Streaming
        deviceName: SessionModel.deviceName
        outcome: SessionModel.phase === SessionModel.Waiting ? "waiting"
               : SessionModel.phase === SessionModel.Preparing ? "preparing"
               : SessionModel.phase === SessionModel.Failed ? "failed" : "asking"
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
