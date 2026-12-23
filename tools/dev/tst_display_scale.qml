// T-R044-1 的界面部分、R-045 画质面板的码率一行：真的 StreamToolbar 在内存里画（offscreen），用 Qt Quick Test 点一遍。
// 由 tools/dev/display_scale_ui_test.py 拼好 import 路径后用 qmltestrunner 跑；鼠标键盘事件只发给本进程的窗口，不动系统的。
import QtQuick
import QtTest
import "session"

Item {
    id: host
    width: 400
    height: 200

    // 组件里直接用的上下文属性（main.cpp 里 setContextProperty 的）：关掉动画，面板当场开合
    property bool reducedMotion: true

    /// 造一档；percent 为 0 就是 Mac 的“看起来像 w × h”
    function step(percent, w, h, isCurrent, isRecommended) {
        return { text: percent > 0 ? percent + "%" : w + " × " + h, percent: percent, looksLikeWidth: w, looksLikeHeight: h,
                 isCurrent: isCurrent, isRecommended: isRecommended }
    }
    /// Win：从 100% 起 n 档，第 current 档在用，150% 是推荐
    function winSteps(n, current) {
        const all = [100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500]
        return all.slice(0, n).map((p, i) => step(p, 0, 0, i === current, p === 150))
    }
    /// Mac：12 档，名字最长的那种
    function macSteps(current) {
        const all = [[1024, 640], [1152, 720], [1280, 800], [1440, 900], [1512, 982], [1680, 1050], [1800, 1169], [1920, 1200],
                     [2048, 1280], [2304, 1440], [2560, 1600], [3024, 1964]]
        return all.map((s, i) => step(0, s[0], s[1], i === current, i === 3))
    }
    function display(index, steps) {
        return { index: index, name: "显示器 " + index + (index === 1 ? "（主）" : ""), primary: index === 1, width: 3840, height: 2160, scaleSteps: steps }
    }

    Component {
        id: maker
        StreamToolbar {
            visible: true
            deviceName: "Test"
            linkKind: "direct"
            latencyMs: 11
            windowed: true
            currentDisplay: 1
            quality: ({ width: 3840, height: 2160, fps: 60, bitrateKbps: 80000 })
        }
    }
    SignalSpy { id: picked; signalName: "displayScaleRequested" }

    TestCase {
        id: testCase
        name: "DisplayScale"
        when: windowShown

        property var bar
        /// 工具条这个小窗一共画了几帧
        property int frames: 0
        Connections {
            target: testCase.bar || null
            function onFrameSwapped() { testCase.frames++ }
        }

        function initTestCase() {
            // 没读到字体时每个字都是同宽的方框，下面的“没被切掉”就没有意义
            verify(Qt.fontFamilies().includes("Microsoft YaHei UI"))
        }
        function init() {
            failOnWarning(/TypeError|ReferenceError|Unable to assign/)
            bar = createTemporaryObject(maker, host)
            verify(bar)
            picked.target = bar
            picked.clear()
        }

        /// 工具条里（含收起的面板）看得见的、文字是 text 的那个控件；没有时为 null
        function shown(text, from) {
            const item = from || bar.contentItem
            if (item.visible && item.text === text) return item
            for (const c of item.children) {
                const hit = shown(text, c)
                if (hit) return hit
            }
            return null
        }
        /// 看得见的缩放按钮，从上到下、从左到右
        function chips(from) {
            const out = []
            const walk = item => {
                if (!item.visible) return
                if (item.scaleStep !== undefined) out.push(item)
                for (const c of item.children) walk(c)
            }
            walk(from || bar.contentItem)
            return out
        }
        function open(displays, busy) {
            bar.displays = displays
            bar.scaleBusy = !!busy
            bar.panel = "display"
            tryCompare(bar, "active", true)  // 面板一开就要激活；键盘事件发给激活的窗口
            waitForRendering(bar.contentItem)  // 排好位置再点
        }

        function test_button_data() {
            return [
                { tag: "一块屏、不能改", displays: [display(1, [])], want: false },
                { tag: "一块屏、只有一档", displays: [display(1, winSteps(1, 0))], want: false },
                { tag: "一块屏、能改", displays: [display(1, winSteps(5, 2))], want: true },
                { tag: "两块屏、不能改", displays: [display(1, []), display(2, [])], want: true },
                { tag: "清单是空的（旧版被控端）", displays: [], want: false },
            ]
        }
        function test_button(d) {
            bar.displays = d.displays
            compare(shown("显示器 1（主）") !== null, d.want)
        }

        function test_hidden_below_two_steps() {
            open([display(1, winSteps(1, 0)), display(2, winSteps(5, 1))])
            compare(chips().length, 0)
            compare(shown("显示缩放"), null)
            bar.currentDisplay = 2  // 换到能改的那块：列的是正在推的那块屏幕的档
            compare(chips().length, 5)
            verify(shown("显示缩放"))
            verify(shown("改的是对方电脑，断开后自动改回去"))
        }

        function test_labels() {
            open([display(1, winSteps(5, 0))])
            compare(chips().map(c => c.accessibleName), ["100%", "125%", "150%（推荐）", "175%", "200%"])
            bar.displays = [display(1, macSteps(0))]
            compare(chips()[3].text, "1440 × 900（默认）")
            bar.displays = [display(1, winSteps(4, 0))]  // 档数变少（对方换了分辨率）
            compare(chips().length, 4)
        }

        function test_click_asks_and_waits_for_host() {
            bar.currentDisplay = 2
            open([display(1, []), display(2, winSteps(5, 1))])
            mouseClick(chips()[3])
            compare(picked.count, 1)
            compare(picked.signalArguments[0][0], 2)
            compare(picked.signalArguments[0][1].percent, 175)
            compare(bar.panel, "display")  // 不收面板：要看着新的一档打上勾
            compare(chips().findIndex(c => c.scaleStep.isCurrent), 1)  // 对方没说改成之前不换勾
            bar.displays = [display(1, []), display(2, winSteps(5, 3))]
            compare(chips().findIndex(c => c.scaleStep.isCurrent), 3)
        }

        function test_busy() {
            open([display(1, winSteps(5, 1))], true)
            verify(shown("请稍候…"))
            for (const c of chips()) {
                verify(!c.enabled)
                mouseClick(c)
            }
            compare(picked.count, 0)
            bar.scaleBusy = false
            compare(shown("请稍候…"), null)
            verify(chips()[0].enabled)
        }

        // 用键盘改：按下空格 → 等待（按钮禁用）→ 对方的新清单到 → 焦点还在原来那个按钮上，Esc 随时能收面板
        function test_keyboard_keeps_focus() {
            open([display(1, winSteps(5, 1))])
            chips()[2].forceActiveFocus()
            keyClick(Qt.Key_Space)
            compare(picked.count, 1)
            bar.scaleBusy = true
            bar.displays = [display(1, winSteps(5, 2))]
            bar.scaleBusy = false
            verify(chips()[2].activeFocus)
            bar.scaleBusy = true
            keyClick(Qt.Key_Escape)
            compare(bar.panel, "")
        }
        // Esc 先关下拉框的浮层，再按一次才收面板
        function test_escape_closes_popup_first() {
            bar.panel = "quality"
            tryCompare(bar, "active", true)
            waitForRendering(bar.contentItem)
            shown("3840×2160").parent.forceActiveFocus()
            keyClick(Qt.Key_Space)
            tryVerify(() => shown("2560×1440"))  // 只有浮层里才有这一项
            keyClick(Qt.Key_Escape)
            tryVerify(() => !shown("2560×1440"))
            compare(bar.panel, "quality")
            keyClick(Qt.Key_Escape)
            compare(bar.panel, "")
        }
        // 刚用鼠标点开、还没有控件拿到焦点时，Esc 也要能收
        function test_escape_without_focus() {
            open([display(1, winSteps(5, 1))])
            keyClick(Qt.Key_Escape)
            compare(bar.panel, "")
        }

        function test_nothing_clipped_data() {
            return [
                { tag: "Win 5 档", displays: [display(1, winSteps(5, 2))] },
                { tag: "Win 12 档、三块屏", displays: [display(1, winSteps(12, 11)), display(2, []), display(3, [])] },
                { tag: "Mac 12 档", displays: [display(1, macSteps(3))] },
                { tag: "Mac 12 档、三块屏、等待中", displays: [display(1, macSteps(3)), display(2, []), display(3, [])], busy: true },
            ]
        }
        function test_nothing_clipped(d) {
            open(d.displays, d.busy)
            const all = chips()
            compare(all.length, d.displays[0].scaleSteps.length)
            const panel = all[0].parent.parent  // 流式排列的那块就是 ScalePicker 的内容宽
            for (const c of all) {
                const p = c.mapToItem(bar.contentItem, 0, 0)
                verify(p.x >= 0 && p.x + c.width <= bar.width, c.text + " 横向出界")
                verify(p.y >= 0 && p.y + c.height <= bar.height, c.text + " 纵向出界")
                verify(c.x + c.width <= panel.width, c.text + " 超出面板")
            }
        }

        // 收起后一直开着、看不见的呼吸波纹会让这个置顶小窗按屏幕刷新率一直重画（control-plane.md 12.1）
        function test_no_frames_while_collapsed() {
            bar.reconnecting = true  // 先整条露出来
            tryCompare(bar, "reveal", 1)
            bar.reconnecting = false
            tryCompare(bar, "reveal", 0, 6000)
            wait(200)
            const before = frames
            wait(1000)
            verify(frames - before <= 2, "收起后 1 秒里还画了 " + (frames - before) + " 帧")
        }

        // 对方改了缩放（Mac 的像素数会跟着变）或换了显示器以后，画质面板写的仍是这次连接真正用的分辨率
        function test_quality_shows_what_is_used() {
            bar.displays = [display(1, macSteps(5))]
            bar.quality = { width: 2880, height: 1800, fps: 60, bitrateKbps: 60000 }
            bar.panel = "quality"
            verify(shown("2880×1800"))
            // 这时下拉框有 5 项，比平时长：整张浮层都要在小窗里，出了窗口的部分画不出来也点不到
            tryCompare(bar, "active", true)
            waitForRendering(bar.contentItem)
            shown("2880×1800").parent.forceActiveFocus()
            keyClick(Qt.Key_Space)
            tryVerify(() => shown("1280×720"))
            const last = shown("1280×720").parent.parent  // 浮层里的那一列
            wait(500)  // 浮层弹出的动画走完，位置和高度才是最后的
            verify(last.mapToItem(bar.contentItem, 0, last.height).y <= bar.height)
        }

        function test_live_bitrate() {
            const byHand = "默认值在本机设置里改。网络慢时调低码率，字会稍微糊一点"
            const byItself = "默认值在本机设置里改。网络慢时会自动降低，不用手动调"
            bar.quality = { width: 3840, height: 2160, fps: 60, bitrateKbps: 150000 }  // 滑块的最大值，这行字最长的时候
            bar.panel = "quality"
            const title = shown("码率最高 150 兆比特每秒")
            verify(title)
            const slider = title.parent.children[1]  // PanelRow：左边名字，右边控件
            verify(title.x + title.width <= slider.x, "名字和滑块叠在一起")
            compare(shown("现在 0 兆比特每秒，随线路自动调"), null)
            verify(shown(byHand))  // 对方改不了码率（旧版本）：还是要自己调低
            bar.liveBitrateKbps = 23400
            verify(shown("现在 23 兆比特每秒，随线路自动调"))
            // 自动降的时候不能再教人调低：照做要重新连接，之后还被卡在调低的那个数上
            verify(shown(byItself))
            compare(shown(byHand), null)
        }

        function test_notice() {
            bar.showNotice("缩放已改成175%")
            verify(shown("缩放已改成175%"))
            tryVerify(() => shown("缩放已改成175%") === null, 6000)
        }
    }
}
