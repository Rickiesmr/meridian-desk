// 控制中心最下面那一组（R-046，specs/006 R-606）：断开这台；同时控制两台以上时多一行断开全部。还有文件没传完时，点第一下只提醒，再点才断。
import QtQuick
import meridiandesk.theme

Column {
    id: root

    /// 这台还没传完的文件数
    property int transfers
    /// 正在控制几台
    property int sessions: 1
    /// 有几台还在传文件
    property int sending
    /// 已经提醒过这台还有文件在传
    property bool sure
    /// 已经提醒过别的那几台还有文件在传
    property bool sureAll
    /// 断开这台
    signal stopRequested()
    /// 断开全部
    signal stopAllRequested()

    MenuRow {
        icon: "power"
        stop: true
        text: root.sure ? qsTr("还有 %1 个没传完，仍要断开").arg(root.transfers) : qsTr("断开")
        onClicked: root.transfers > 0 && !root.sure ? root.sure = true : root.stopRequested()
    }
    MenuRow {
        visible: root.sessions > 1
        icon: "power"
        stop: true
        text: root.sureAll ? qsTr("%1 台还在传文件，仍要全部断开").arg(root.sending) : qsTr("断开全部 %1 台").arg(root.sessions)
        onClicked: root.sending > 0 && !root.sureAll ? root.sureAll = true : root.stopAllRequested()
    }
}
