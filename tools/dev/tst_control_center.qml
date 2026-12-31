// T-R046-2、T-R047-4、T-R044-1 的界面部分：真的控制中心菜单、标题栏按钮、全屏工具条、文件传输窗口在内存里画（offscreen），点一遍。
// 由 tools/dev/control_center_ui_test.py 拼好 import 路径后用 qmltestrunner 跑；鼠标键盘事件只发给本进程的窗口，不动系统的。
import QtQuick
import QtTest
import "session"
import "devices"
import meridiandesk.theme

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

    /// SessionModel 的替身：记下菜单让它做了什么
    component Session: QtObject {
        property string deviceName: "DESKTOP-A1B2C3D"
        property string formFactor: "desktop"
        property string linkKind: "direct"
        property int latencyMs: 4
        property var displays: []
        property int currentDisplay: 1
        property var quality: ({ width: 3840, height: 2160, fps: 60, bitrateKbps: 80000 })
        property int liveBitrateKbps: 0
        property bool scaleBusy: false
        property bool direct: false
        property bool windowed: true
        property var did: []
        function note(what) { did = did.concat([what]) }
        function changeQuality(w, h, fps, kbps) { note(["quality", w, h, fps, kbps]) }
        function switchDisplay(i) { note(["display", i]) }
        function setDisplayScale(i, s) { note(["scale", i, s.percent]) }
        function minimizeStream() { note(["minimize"]) }
        function toggleWindowed() { note(["window"]) }
        function disconnect() { note(["disconnect"]) }
    }
    Component { id: sessionMaker; Session {} }
    Component { id: menuMaker; ControlMenu {} }
    Component { id: pillMaker; TitlePill { visible: true; barHeight: 30; room: 600; linkKind: "direct"; latencyMs: 7 } }
    Component { id: barMaker; StreamToolbar { visible: true; deviceName: "Test"; linkKind: "direct"; latencyMs: 11 } }

    /// FilePane 的替身
    component Pane: ListModel {
        property string path: ""
        property string pathText: ""
        property bool loading: false
        property string error: ""
        property bool truncated: false
        property bool canUp: path !== ""
        property bool canBack: false
        property int selectedCount: 0
        property var places: [{ name: "此电脑", path: "" }, { name: "桌面", path: "C:/桌面" }, { name: "本地磁盘 (C:)", path: "C:/" }]
        property string sortKey: "name"
        property bool ascending: true
        property var did: []
        dynamicRoles: true
        function note(what) { did = did.concat([what]) }
        function recount() { let n = 0; for (let i = 0; i < count; ++i) n += get(i).selected ? 1 : 0; selectedCount = n }
        function open(p) { note("open " + p) }
        function up() { note("up") }
        function back() { note("back") }
        function refresh() { note("refresh") }
        function activate(i) { note("enter " + get(i).name) }
        function makeDir(n) { note("mkdir " + n) }
        function toggle(i) { setProperty(i, "selected", !get(i).selected); recount() }
        function pick(i, extend) { for (let k = 0; k < count; ++k) setProperty(k, "selected", k === i); recount() }
        function selectAll(on) { for (let k = 0; k < count; ++k) setProperty(k, "selected", on); recount() }
        function sortBy(k) { note("sort " + k) }
        function fill(rows) {
            for (const r of rows)
                append({ name: r[0], kind: r[1], isFile: r[1] === "file", path: "x/" + r[0], dateText: r[2] || "", typeText: r[3] || "文件夹",
                         sizeText: r[4] || "", selected: false })
        }
    }
    /// TransferQueue 的替身
    component Queue: ListModel {
        property int unfinished: 0
        property var did: []
        dynamicRoles: true
        function note(what) { did = did.concat([what]) }
        function pause(id) { note("pause " + id) }
        function resume(id) { note("resume " + id) }
        function cancel(id) { note("cancel " + id) }
        function pauseAll() { note("pauseAll") }
        function resumeAll() { note("resumeAll") }
        function cancelAll() { note("cancelAll") }
        function clearFinished() { note("clear") }
    }
    component Transfer: QtObject {
        property Pane local: Pane {}
        property Pane remote: Pane {}
        property Queue queue: Queue {}
        property var did: []
        function opened() { did = did.concat(["opened"]) }
        function send() { did = did.concat(["send"]) }
        function fetch() { did = did.concat(["fetch"]) }
        function paste() { did = did.concat(["paste"]) }
        function sendUrls(u) { did = did.concat(["drop"]) }
    }
    Component { id: transferMaker; Transfer {} }
    Component { id: filesMaker; FileTransferWindow { deviceName: "公司主机" } }

    TestCase {
        id: testCase
        name: "ControlCenter"
        when: windowShown

        property var session
        property var menu
        /// 全屏工具条一共画了几帧
        property int frames: 0
        property var bar
        Connections {
            target: testCase.bar || null
            function onFrameSwapped() { testCase.frames++ }
        }

        function initTestCase() {
            // 没读到字体时每个字都是同宽的方框，下面的“没被切掉”就没有意义
            const need = Qt.platform.os === "osx" ? "Hiragino Sans GB" : "Microsoft YaHei UI"
            verify(Qt.fontFamilies().includes(need), "没读到字体 " + need)
        }
        function init() {
            failOnWarning(/TypeError|ReferenceError|Unable to assign|binding loop/i)
            session = createTemporaryObject(sessionMaker, host)
            menu = createTemporaryObject(menuMaker, host, { session: session })
        }
        function shot(win, name) {
            waitForRendering(win.contentItem, 300)
            wait(60)
            grabImage(win.contentItem).save(name + ".png")
        }

        /// from 里看得见的、文字是 text 的那个控件；没有时为 null
        function shown(text, from) {
            const item = from || menu.contentItem
            if (item.visible && (item.text === text || item.accessibleName === text || item.name === text)) return item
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
            walk(from || menu.contentItem)
            return out
        }
        /// 菜单里看得见的各行
        function rows() {
            const out = []
            const walk = item => {
                if (!item.visible) return
                if (item.more !== undefined) out.push(item.text)
                for (const c of item.children) walk(c)
            }
            walk(menu.contentItem)
            return out
        }
        function open(displays, panel) {
            session.displays = displays
            menu.openAt(700, 60, menu.screen)
            tryCompare(menu, "active", true)
            if (panel) menu.panel = panel
            waitForRendering(menu.contentItem, 300)
        }

        // ---- 控制中心 ----

        function test_menu_rows_data() {
            return [
                { tag: "一块屏、不能改缩放", displays: [display(1, [])], direct: false, want: ["画质", "文件传输", "最小化", "全屏", "断开"] },
                { tag: "一块屏、能改缩放", displays: [display(1, winSteps(5, 2))], direct: false, want: ["画质", "显示器", "文件传输", "最小化", "全屏", "断开"] },
                { tag: "两块屏", displays: [display(1, []), display(2, [])], direct: false,
                  want: ["切换下一个屏幕", "画质", "显示器", "文件传输", "最小化", "全屏", "断开"] },
                { tag: "用连接码连的不能传文件", displays: [], direct: true, want: ["画质", "最小化", "全屏", "断开"] },
            ]
        }
        function test_menu_rows(d) {
            session.direct = d.direct
            open(d.displays)
            compare(rows(), d.want)
        }
        function test_actions_data() {
            return [
                { tag: "切换下一个屏幕", want: ["display", 1] },  // 正看着第 2 块，下一块绕回第 1 块
                { tag: "最小化", want: ["minimize"] },
                { tag: "全屏", want: ["window"] },
                { tag: "断开", want: ["disconnect"] },
            ]
        }
        function test_actions(d) {
            session.currentDisplay = 2
            open([display(1, []), display(2, [])])
            mouseClick(shown(d.tag))
            compare(session.did, [d.want])
            verify(!menu.visible)
        }
        SignalSpy { id: filesAsked; signalName: "filesRequested" }
        function test_files() {
            filesAsked.target = menu
            filesAsked.clear()
            open([display(1, [])])
            mouseClick(shown("文件传输"))
            compare(filesAsked.count, 1)
            verify(!menu.visible)
        }
        // 还有文件在传时，断开要点两次
        function test_disconnect_asks_when_transferring() {
            menu.transfers = 2
            open([display(1, [])])
            mouseClick(shown("断开"))
            compare(session.did, [])
            verify(menu.visible)
            mouseClick(shown("还有 2 个没传完，仍要断开"))
            compare(session.did, [["disconnect"]])
            open([display(1, [])])
            verify(shown("断开"))  // 再打开又从头问
        }
        // 全屏工具条上直接点断开，也要先问
        function test_ask_stop_from_toolbar() {
            menu.transfers = 1
            menu.askStop(700, 60, menu.screen)
            tryCompare(menu, "active", true)
            compare(session.did, [])
            mouseClick(shown("还有 1 个没传完，仍要断开"))
            compare(session.did, [["disconnect"]])
        }
        function test_fullscreen_row() {
            session.windowed = false
            open([display(1, [])])
            verify(shown("退出全屏"))
        }
        function test_submenu_and_escape() {
            open([display(1, winSteps(5, 2))])
            const w = menu.width, x = menu.x
            mouseClick(shown("画质"))
            compare(menu.panel, "quality")
            mouseClick(shown("显示器"))
            compare(menu.panel, "display")
            compare([menu.width, menu.x], [w, x])  // 开关下一级不挪窗口
            keyClick(Qt.Key_Escape)
            compare(menu.panel, "")
            verify(menu.visible)
            keyClick(Qt.Key_Escape)
            verify(!menu.visible)
        }
        // 用户 2026-12-29：展开的卡片要看得出是哪一行的——和那一行上边对齐（放不下就往上挪），尖角正对着它
        function panelOf(item) {
            if (item.pointerY !== undefined) return item
            for (const c of item.children) { const hit = panelOf(c); if (hit) return hit }
            return null
        }
        function rowOf(text) { let i = shown(text); while (i.more === undefined) i = i.parent; return i }
        function test_panel_lines_up_with_its_row_data() {
            return [
                { tag: "一块屏", displays: [display(1, winSteps(9, 2))] },
                { tag: "两块屏", displays: [display(1, winSteps(5, 2)), display(2, winSteps(5, 1))] },
                { tag: "Mac 12 档", displays: [display(1, macSteps(3))] },
            ]
        }
        function test_panel_lines_up_with_its_row(d) {
            open(d.displays)
            const size = [menu.x, menu.y, menu.width]
            for (const [text, name] of [["画质", "quality"], ["显示器", "display"]]) {
                mouseClick(shown(text))
                compare(menu.panel, name)
                const card = panelOf(menu.contentItem), row = rowOf(text)
                const top = row.mapToItem(menu.contentItem, 0, 0).y
                verify(card.y <= top + 0.5 && card.y >= menu.margin, text + " 卡片顶 " + card.y + " 行顶 " + top)
                verify(card.y + card.height <= menu.height - menu.margin + 0.5, "卡片伸出窗口")
                fuzzyCompare(card.y + card.pointerY, top + row.height / 2, 0.5)  // 尖角对着这一行的中间
                verify(card.pointerY < card.height - card.radius, "尖角跑到卡片外面")
                shot(menu, "panel-" + d.displays.length + "-" + name)
            }
            compare([menu.x, menu.y, menu.width], size)
        }
        // 开着一张时指着另一行就换过去；换过去后顺手点一下不能又收掉，再点一下才收
        function test_hover_switches_panel() {
            open([display(1, winSteps(5, 2))])
            mouseMove(shown("显示器"))
            wait(400)
            compare(menu.panel, "")  // 没展开时只指着不展开
            mouseMove(shown("画质"))
            mouseClick(shown("画质"))
            mouseMove(shown("显示器"))
            compare(menu.panel, "quality")  // 路过不换
            tryCompare(menu, "panel", "display")
            mouseClick(shown("显示器"))
            compare(menu.panel, "display")
            mouseClick(shown("显示器"))
            compare(menu.panel, "")
        }

        // ---- 取消连接、断开连接（用户 2026-12-29） ----

        Component { id: actionsMaker; InspectorActions { width: 320; device: ({ canConnect: true, online: true, canRestart: true }) } }
        SignalSpy { id: asked; signalName: "connectRequested" }
        SignalSpy { id: canceled; signalName: "cancelRequested" }
        SignalSpy { id: showing; signalName: "showRequested" }
        function test_connect_becomes_cancel_then_disconnect() {
            const a = createTemporaryObject(actionsMaker, host)
            asked.target = canceled.target = showing.target = a
            asked.clear(); canceled.clear(); showing.clear()
            mouseClick(shown("连接", a))
            compare(asked.count, 1)
            a.connecting = true
            mouseClick(a, 20, a.height / 2)  // 双击的第二下
            compare([asked.count, canceled.count], [1, 0])
            wait(Theme.durationFast * 2 + 50)
            mouseClick(shown("取消连接", a))
            compare(canceled.count, 1)
            a.connected = true
            const off = shown("断开连接", a)
            tryVerify(() => off.x > 0)  // 等它排到「切到画面」右边
            mouseClick(shown("切到画面", a))
            compare([asked.count, canceled.count, showing.count], [1, 1, 1])
            mouseClick(off)
            compare([asked.count, canceled.count], [1, 2])
            a.connecting = a.connected = false
            verify(shown("连接", a))
            a.blocked = true  // 正在等别的电脑放行（specs/006 R-601）
            mouseClick(shown("连接", a))
            compare(asked.count, 1)
        }
        Component { id: cardMaker; RequestWaitCard { width: 380; deviceName: "公司主机" } }
        function test_every_step_can_be_cancelled_data() {
            return ["asking", "waiting", "preparing", "starting"].map(s => ({ tag: s }))
        }
        function test_every_step_can_be_cancelled(d) {
            const card = createTemporaryObject(cardMaker, host, { outcome: d.tag })
            canceled.target = card
            canceled.clear()
            mouseClick(shown("取消连接", card))
            compare(canceled.count, 1)
        }
        Component { id: leaveMaker; LoadingCancel {} }
        function test_loading_page_cancel() {
            const c = createTemporaryObject(leaveMaker, host)
            canceled.target = c
            canceled.clear()
            mouseClick(shown("取消连接", c))
            verify(shown("正在取消…", c))
            c.leave()
            compare(canceled.count, 1)
        }

        Component { id: otherMaker; Window { width: 50; height: 50; visible: false } }
        // 刚弹出时激活跳一下不算点了别处；之后别的窗口拿到激活（点了远程画面、别的程序）就收
        function test_closes_when_something_else_is_clicked() {
            const other = createTemporaryObject(otherMaker, host)
            open([display(1, [])])
            other.show()
            other.requestActivate()
            tryCompare(menu, "active", false)
            verify(menu.visible)
            tryCompare(menu, "visible", false, 3000)  // 一直没再拿到激活
            open([display(1, [])])
            wait(900)
            other.requestActivate()
            tryCompare(menu, "visible", false, 300)
        }
        function test_click_outside() {
            open([display(1, winSteps(5, 2))])
            mouseClick(menu.contentItem, 5, 5)  // 没展开时左边是空的
            verify(!menu.visible)
        }
        function test_keyboard() {
            open([display(1, [])])
            shown("画质").forceActiveFocus()
            keyClick(Qt.Key_Down)
            verify(shown("文件传输").activeFocus)
            keyClick(Qt.Key_Up)
            keyClick(Qt.Key_Return)
            compare(menu.panel, "quality")
        }
        function test_shots() {
            open([display(1, winSteps(5, 2)), display(2, winSteps(5, 1))])
            shot(menu, "menu")
            menu.panel = "quality"
            shot(menu, "menu-quality")
            menu.panel = "display"
            shot(menu, "menu-display")
        }

        // ---- 显示缩放（R-044，原来在工具条的面板里） ----

        function test_scale_hidden_below_two_steps() {
            open([display(1, winSteps(1, 0)), display(2, winSteps(5, 1))], "display")
            compare(chips().length, 0)
            compare(shown("显示缩放"), null)
            session.currentDisplay = 2  // 换到能改的那块：列的是正在推的那块屏幕的档
            compare(chips().length, 5)
            verify(shown("显示缩放"))
            verify(shown("改的是对方电脑，断开后自动改回去"))
        }
        function test_scale_labels() {
            open([display(1, winSteps(5, 0))], "display")
            compare(chips().map(c => c.accessibleName), ["100%", "125%", "150%（推荐）", "175%", "200%"])
            session.displays = [display(1, macSteps(0))]
            compare(chips()[3].text, "1440 × 900（默认）")
            session.displays = [display(1, winSteps(4, 0))]  // 档数变少（对方换了分辨率）
            compare(chips().length, 4)
        }
        function test_scale_click_waits_for_host() {
            session.currentDisplay = 2
            open([display(1, []), display(2, winSteps(5, 1))], "display")
            mouseClick(chips()[3])
            compare(session.did, [["scale", 2, 175]])
            compare(menu.panel, "display")  // 不收面板：要看着新的一档打上勾
            compare(chips().findIndex(c => c.scaleStep.isCurrent), 1)  // 对方没说改成之前不换勾
            session.displays = [display(1, []), display(2, winSteps(5, 3))]
            compare(chips().findIndex(c => c.scaleStep.isCurrent), 3)
        }
        function test_scale_busy() {
            session.scaleBusy = true
            open([display(1, winSteps(5, 1))], "display")
            verify(shown("请稍候…"))
            for (const c of chips()) {
                verify(!c.enabled)
                mouseClick(c)
            }
            compare(session.did, [])
            session.scaleBusy = false
            compare(shown("请稍候…"), null)
            verify(chips()[0].enabled)
        }
        // 用键盘改：按下空格 → 等待（按钮禁用）→ 对方的新清单到 → 焦点还在原来那个按钮上，Esc 随时能收面板
        function test_scale_keyboard_keeps_focus() {
            open([display(1, winSteps(5, 1))], "display")
            chips()[2].forceActiveFocus()
            keyClick(Qt.Key_Space)
            compare(session.did.length, 1)
            session.scaleBusy = true
            session.displays = [display(1, winSteps(5, 2))]
            session.scaleBusy = false
            verify(chips()[2].activeFocus)
            session.scaleBusy = true
            keyClick(Qt.Key_Escape)
            compare(menu.panel, "")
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
            session.scaleBusy = !!d.busy
            open(d.displays, "display")
            const all = chips()
            compare(all.length, d.displays[0].scaleSteps.length)
            const panel = all[0].parent.parent  // 流式排列的那块就是 ScalePicker 的内容宽
            for (const c of all) {
                const p = c.mapToItem(menu.contentItem, 0, 0)
                verify(p.x >= 0 && p.x + c.width <= menu.width, c.text + " 横向出界")
                verify(p.y >= 0 && p.y + c.height <= menu.height, c.text + " 纵向出界")
                verify(c.x + c.width <= panel.width, c.text + " 超出面板")
            }
        }

        // ---- 画质 ----

        // Esc 先关下拉框的浮层，再按一次才收面板
        function test_escape_closes_popup_first() {
            open([display(1, [])], "quality")
            shown("3840×2160（那台电脑的屏幕）").parent.forceActiveFocus()
            keyClick(Qt.Key_Space)
            tryVerify(() => shown("2560×1440"))  // 只有浮层里才有这一项
            keyClick(Qt.Key_Escape)
            tryVerify(() => !shown("2560×1440"))
            compare(menu.panel, "quality")
            keyClick(Qt.Key_Escape)
            compare(menu.panel, "")
        }
        // 对方改了缩放（Mac 的像素数会跟着变）或换了显示器以后，画质面板写的仍是这次连接真正用的分辨率
        function test_quality_shows_what_is_used() {
            session.quality = { width: 2880, height: 1800, fps: 60, bitrateKbps: 60000 }
            open([display(1, macSteps(5))], "quality")
            verify(shown("2880×1800"))
            // 这时下拉框有 5 项，比平时长：整张浮层都要在小窗里，出了窗口的部分画不出来也点不到
            shown("2880×1800").parent.forceActiveFocus()
            keyClick(Qt.Key_Space)
            tryVerify(() => shown("1280×720"))
            const last = shown("1280×720").parent.parent  // 浮层里的那一列
            wait(500)  // 浮层弹出的动画走完，位置和高度才是最后的
            verify(last.mapToItem(menu.contentItem, 0, last.height).y <= menu.height)
        }
        function test_live_bitrate() {
            const byHand = "默认值在本机设置里改。网络慢时调低码率，字会稍微糊一点"
            const byItself = "默认值在本机设置里改。网络慢时会自动降低，不用手动调"
            session.quality = { width: 3840, height: 2160, fps: 60, bitrateKbps: 150000 }  // 滑块的最大值，这行字最长的时候
            open([display(1, [])], "quality")
            const title = shown("码率最高 150 兆比特每秒")
            verify(title)
            const slider = title.parent.children[1]  // PanelRow：左边名字，右边控件
            verify(title.x + title.width <= slider.x, "名字和滑块叠在一起")
            verify(shown(byHand))  // 对方改不了码率（旧版本）：还是要自己调低
            session.liveBitrateKbps = 23400
            verify(shown("现在 23 兆比特每秒，随线路自动调"))
            // 自动降的时候不能再教人调低：照做要重新连接，之后还被卡在调低的那个数上
            verify(shown(byItself))
            compare(shown(byHand), null)
        }
        function test_quality_applies() {
            open([display(1, [])], "quality")
            mouseClick(shown("按新画质重新连接"))
            compare(session.did, [["quality", 3840, 2160, 60, 80000]])
            verify(!menu.visible)
        }

        // ---- 标题栏按钮、全屏工具条 ----

        SignalSpy { id: pillClicked; signalName: "clicked" }
        function test_pill_shrinks() {
            const pill = createTemporaryObject(pillMaker, host)
            verify(shown("直连 7 毫秒", pill.contentItem) && shown("控制中心", pill.contentItem))
            shot(pill, "pill")
            for (const bar of [23, 30, 31, 36]) {  // 上下要留出空（用户 2026-12-29：“太贴了”）；最大化时标题栏矮，至少不顶满
                pill.barHeight = bar
                verify(bar - pill.height >= (bar >= 30 ? 5 : 1), "标题栏 " + bar + " 按钮 " + pill.height)
            }
            pill.barHeight = 30
            pill.linkKind = "linking"  // 刚连上、还在找直连的路（用户 2026-12-29）
            verify(shown("正在建立直连", pill.contentItem) && !shown("中继", pill.contentItem))
            pill.linkKind = "relay"
            verify(shown("中继", pill.contentItem))
            pill.linkKind = "direct"
            for (const room of [600, 150, 90, 40]) {
                pill.room = room
                tryVerify(() => pill.width <= Math.max(room, 45), 1000, "超过能用的 " + room)
            }
            compare(shown("直连 7 毫秒", pill.contentItem), null)
            pillClicked.target = pill
            pillClicked.clear()
            mouseClick(pill.contentItem, pill.width / 2, pill.height / 2)
            compare(pillClicked.count, 1)
            pill.room = 600
            pill.transfers = 2
            verify(shown("控制中心　2 个在传", pill.contentItem))
            pill.reconnecting = true
            verify(shown("正在重连", pill.contentItem))
        }
        SignalSpy { id: barMenu; signalName: "menuRequested" }
        // 收起后一直开着、看不见的呼吸波纹会让这个置顶小窗按屏幕刷新率一直重画（control-plane.md 12.1）
        function test_toolbar_collapses_and_stops_drawing() {
            bar = createTemporaryObject(barMaker, host)
            tryCompare(bar, "reveal", 1)  // 刚进全屏先露出来
            shot(bar, "fullscreen-bar")
            barMenu.target = bar
            barMenu.clear()
            mouseClick(shown("控制中心", bar.contentItem))
            compare(barMenu.count, 1)
            bar.menuOpen = true
            wait(3500)
            compare(bar.reveal, 1)  // 菜单开着不收
            bar.menuOpen = false
            mouseMove(host, 1, 1)
            tryCompare(bar, "reveal", 0, 6000)
            wait(200)
            const before = frames
            wait(1000)
            verify(frames - before <= 2, "收起后 1 秒里还画了 " + (frames - before) + " 帧")
        }

        // ---- 文件传输窗口 ----

        function files() {
            const t = transferMaker.createObject(testCase)  // 比窗口活得长，真程序里也是
            t.local.path = "C:/桌面"
            t.local.fill([["报价", "dir", "2026/12/20 09:12"], ["2026 年春季报价单（含运费，给工厂的最终版）.xlsx", "file", "2026/12/25 18:03", "XLSX 文件", "1.2 MB"],
                          ["产品照片.zip", "file", "2026/11/02 10:20", "ZIP 文件", "356 MB"], ["说明", "file", "2026/1/2 8:00", "文件", "3 KB"]])
            t.remote.fill([["桌面", "desktop"], ["下载", "downloads"], ["文档", "documents"], ["图片", "pictures"], ["本地磁盘 (C:)", "drive", "", "磁盘"]])
            const w = createTemporaryObject(filesMaker, host, { transfer: t })
            w.open(Qt.rect(0, 0, 0, 0), menu.screen)
            tryCompare(w, "active", true)
            waitForRendering(w.contentItem, 300)
            return w
        }
        function test_files_send() {
            const w = files(), t = w.transfer
            compare(t.did, ["opened"])
            const send = shown("把选中的发送到远端", w.contentItem)
            verify(!send.enabled)
            mouseClick(shown("说明", w.contentItem))
            compare(t.local.selectedCount, 1)
            mouseClick(shown("报价", w.contentItem), 10, 10, Qt.LeftButton, Qt.ControlModifier)
            compare(t.local.selectedCount, 2)
            verify(shown("已选 2 项", w.contentItem))
            mouseClick(send)
            compare(t.did, ["opened", "send"])
            mouseDoubleClickSequence(shown("报价", w.contentItem))
            compare(t.local.did.slice(-1), ["enter 报价"])
            mouseDoubleClickSequence(shown("本地磁盘 (C:)", w.contentItem))
            compare(t.remote.did.slice(-1), ["enter 本地磁盘 (C:)"])
        }
        function test_files_checkboxes() {
            const w = files(), t = w.transfer
            const row = shown("说明", w.contentItem)  // FileRow
            mouseClick(row, 15, row.height / 2)
            compare(t.local.selectedCount, 1)
            const row2 = shown("产品照片.zip", w.contentItem)
            mouseClick(row2, 15, row2.height / 2)
            compare(t.local.selectedCount, 2)  // 点方框是加选
            mouseClick(row2, 15, row2.height / 2)
            compare(t.local.selectedCount, 1)
        }
        function test_files_toolbar_and_keys() {
            const w = files(), t = w.transfer
            for (const [name, want] of [["上一级", "up"], ["刷新", "refresh"]]) {
                mouseClick(shown(name, w.contentItem))
                compare(t.local.did.slice(-1), [want])
            }
            mouseClick(shown("新建文件夹", w.contentItem))
            tryVerify(() => shown("新建", w.contentItem))
            wait(400)
            keyClick(Qt.Key_A)
            keyClick(Qt.Key_Return)
            compare(t.local.did.slice(-1), ["mkdir a"])
            wait(400)  // 浮层收完，点得到下面
            mouseClick(shown("修改日期", w.contentItem))
            compare(t.local.did.slice(-1), ["sort date"])
            keySequence(StandardKey.Paste)
            compare(t.did.slice(-1), ["paste"])
        }
        function test_files_queue() {
            const w = files(), q = w.transfer.queue
            shot(w, "files-empty")
            const base = { isFolder: false, toRemote: true, progress: 0, sizeText: "356 MB", fromText: "C:\\桌面", toText: "D:\\资料" }
            for (const r of [{ jobId: "a", name: "产品照片.zip", step: "running", stateText: "42%，12.3 MB/s", progress: 0.42 },
                             { jobId: "b", name: "报价", isFolder: true, step: "paused", stateText: "已暂停 10%", progress: 0.1 },
                             { jobId: "c", name: "视频.mp4", step: "failed", stateText: "磁盘空间不够：清理一下，或换个文件夹" },
                             { jobId: "d", name: "说明", step: "done", stateText: "已完成", progress: 1 }])
                q.append(Object.assign({}, base, r))
            q.unfinished = 2
            w.transfer.local.toggle(1)
            wait(100)
            mouseClick(shown("重试", w.contentItem))
            mouseClick(shown("继续", w.contentItem))
            mouseClick(shown("暂停", w.contentItem))
            mouseClick(shown("清除完结任务", w.contentItem))
            compare(q.did, ["resume c", "resume b", "pause a", "clear"])
            verify(shown("传输列表　还有 2 个没传完", w.contentItem))
            shot(w, "files")
            w.width = w.minimumWidth
            w.height = w.minimumHeight
            shot(w, "files-small")
        }
        // 关窗口只是藏起来，传输照样；取消一行时列表不跳到底
        function test_files_close_and_scroll() {
            const w = files(), q = w.transfer.queue
            for (let i = 0; i < 30; ++i)
                q.append({ jobId: "j" + i, name: "文件" + i, isFolder: false, toRemote: true, step: "paused", stateText: "", progress: 0,
                           sizeText: "1 KB", fromText: "", toText: "" })
            wait(50)
            verify(shown("文件29", w.contentItem))
            let list = shown("文件29", w.contentItem)
            while (list.contentY === undefined) list = list.parent
            list.positionViewAtBeginning()
            const y = list.contentY
            q.remove(1)
            wait(50)
            compare(list.contentY, y)
            w.close()
            verify(!w.visible)
            w.open(Qt.rect(0, 0, 0, 0), menu.screen)
            verify(w.visible)
        }
        function test_files_error() {
            const w = files(), t = w.transfer
            t.remote.error = "对方锁屏了，或者还没登录：解锁后再传文件"
            verify(shown(t.remote.error, w.contentItem))
        }
    }
}
