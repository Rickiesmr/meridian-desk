// 首次向导「允许被控」一步、用连接码连接的小窗、默认码率（bugfix.md 2026-12-30）：真的界面文件在内存里画（offscreen），点一遍。
// 由 tools/dev/wizard_ui_test.py 跑；C++ 的视图模型换成 wizard_ui_test.py 里的替身，看界面让它们做了什么。
import QtQuick
import QtQuick.Controls
import QtTest
import "pages"
import "devices"
import "session"
import meridiandesk.app

Item {
    id: window
    width: 1180
    height: 860

    // main.cpp 里 setContextProperty 的
    property bool reducedMotion: true
    property bool windowMaterial: false

    Component { id: wizard; WizardPage { anchors.fill: parent } }
    DirectConnectDialog { id: dialog }
    SignalSpy { id: asked; target: dialog; signalName: "connectRequested" }
    QualityDefaults { id: quality; width: 640; visible: false }

    /// 树里第一个看得见、cond 成立的
    function find(item, cond) {
        if (!item || item.visible === false) return null
        if (cond(item)) return item
        for (const c of item.children) {
            const hit = find(c, cond)
            if (hit) return hit
        }
        return null
    }
    function button(root, text) { return find(root, i => i.text === text && i.kind !== undefined && i.loading !== undefined) }

    TestCase {
        name: "FirstRunWizard"
        when: windowShown

        /// 走到「允许被控」这一步
        function open() {
            const page = createTemporaryObject(wizard, window)
            verify(page)
            Fakes.wizard.loginState = WizardModel.Ok
            button(page, "开始").clicked()
            button(page, "继续").clicked()
            compare(page.step, 2)
            return page
        }
        function test_nothing_opens_before_continue() {
            const page = open()
            compare(Fakes.host.did, [])
            verify(!Fakes.host.allowControl)
            button(page, "上一步").clicked()
            compare(Fakes.host.did, [])
        }
        function test_continue_opens_then_moves_on() {
            const page = open()
            button(page, "继续").clicked()
            compare(Fakes.host.did, [true])
            compare(page.step, 2)  // 权限还没报齐
            grabImage(window).save("wizard-applying.png")
            Fakes.host.permissionsOk = true
            Fakes.host.changed()
            compare(page.step, 3)
        }
        function test_missing_permission_stays() {
            const page = open()
            button(page, "继续").clicked()
            tryVerify(() => !page.applying, 8000)
            compare(page.step, 2)
            verify(!button(page, "继续").enabled)
            Fakes.host.permissionsOk = true
            Fakes.host.changed()
            compare(page.step, 2)  // 过了那一会儿，由用户自己点
            button(page, "继续").clicked()
            compare(page.step, 3)
        }
        function test_refused_says_why() {
            const page = open()
            button(page, "继续").clicked()
            Fakes.host.allowControl = false
            Fakes.host.error = "要在这台电脑前操作"
            Fakes.host.changed()
            verify(!page.applying)
            compare(page.step, 2)
            verify(find(page, i => i.text === "要在这台电脑前操作"))
        }
        function test_switch_off_or_skip_never_opens() {
            let page = open()
            const sw = find(page, i => i.accessibleName === "允许被控" && i.checked !== undefined)
            verify(sw.checked)
            sw.toggled(false)
            verify(!sw.checked)
            button(page, "继续").clicked()
            compare(page.step, 3)
            compare(Fakes.host.did, [])
            page = open()
            button(page, "先不开，以后在本机设置里开").clicked()
            compare(page.step, 3)
            compare(Fakes.host.did, [])
        }
    }

    TestCase {
        name: "DirectConnect"
        when: windowShown

        function test_says_what_is_missing() {
            dialog.open()
            const hint = text => find(dialog.contentItem, i => i.text === text)
            const field = holder => find(dialog.contentItem, i => i.placeholder === holder)
            const go = button(dialog.contentItem, "连接")
            go.clicked()
            verify(hint("先填对方发来的连接码"))
            field("连接码（MD1- 开头）").text = "MD1-TEST"
            verify(!hint("先填对方发来的连接码"))
            field("PIN（6 位数字）").text = "123"
            go.clicked()
            verify(hint("PIN 是 6 位数字，看对方「公网直连」下面那串"))
            compare(asked.count, 0)
            grabImage(window).save("direct-missing.png")
            field("PIN（6 位数字）").text = "123456"
            go.clicked()
            compare(asked.count, 1)
            verify(!dialog.opened)
        }
    }

    TestCase {
        name: "DefaultBitrate"
        when: windowShown

        function test_auto_then_chosen_then_auto() {
            quality.visible = true
            const slider = find(quality, i => i.label === "默认码率")
            verify(find(quality, i => (i.text || "").startsWith("自动：")))
            verify(!button(quality, "恢复自动"))
            slider.value = 10
            compare(SessionModel.defaultQuality.bitrateKbps, 10000)
            verify(find(quality, i => (i.text || "").startsWith("最高 10 兆")))
            grabImage(quality).save("bitrate-chosen.png")
            button(quality, "恢复自动").clicked()
            compare(Math.round(slider.value), 20)
            verify(SessionModel.autoBitrate)
            verify(find(quality, i => (i.text || "").startsWith("自动：")))
            grabImage(quality).save("bitrate-auto.png")
            quality.visible = false
        }
    }
}
