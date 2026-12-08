// 设计系统基础组件：按钮（主 / 普通 / 危险，loading 时转为“请稍候…”不可点）。
// 样子见 docs/system/design-system/styleguide.html；只依赖 Theme（docs/standards/frontend.md）。
import QtQuick
import onedesk.theme

Rectangle {
    id: root

    /// 按钮文字，用动词写清点了会怎样（“连接”“取消请求”）
    property string text
    /// 样式：primary 主按钮（蓝底白字，一屏最多一个）、normal 普通、danger 危险
    property string kind: "normal"
    /// 正在处理：不能再点
    property bool loading: false
    /// 被点了（鼠标或空格 / 回车）
    signal clicked()

    implicitHeight: Theme.sizeButtonHeight
    implicitWidth: label.implicitWidth + Theme.space5 * 2
    radius: Theme.radiusButton
    color: kind === "primary" ? Theme.accent : Theme.field
    opacity: enabled ? 1 : 0.5
    border.width: activeFocus ? Theme.space1 / 2 : 0
    border.color: Theme.focus
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: text
    // 读屏软件和系统自动化（Windows UI Automation、macOS 辅助功能）按下按钮走这里
    Accessible.onPressAction: if (enabled && !loading) root.clicked()

    Keys.onSpacePressed: if (enabled && !loading) root.clicked()
    Keys.onReturnPressed: if (enabled && !loading) root.clicked()

    Text {
        id: label
        anchors.centerIn: parent
        text: root.loading ? qsTr("请稍候…") : root.text
        color: root.kind === "primary" ? Theme.textOnAccent : (root.kind === "danger" ? Theme.red : Theme.text1)
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody
        font.weight: Theme.weightMedium
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.enabled && !root.loading
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
