// T-R602-2、R-606 的界面部分：真的标签条、控制中心里“断开”那几行在内存里画（offscreen），点一遍。由 tools/dev/control_center_ui_test.py 跑。
import QtQuick
import QtTest
import "session"
import meridiandesk.theme

Item {
    id: host
    width: 900
    height: 240

    property bool reducedMotion: true

    function tab(id, name, kind) { return { id: id, name: name, kind: kind || "direct", reconnecting: false, busy: false } }
    readonly property var six: ["书房电脑", "MacBook Pro", "DESKTOP-A1B2C3D", "客厅电脑", "Studio", "爸爸的电脑"].map((n, i) => tab("t" + i, n))

    Rectangle { anchors.fill: parent; color: strip.onGlass ? "#30343c" : "white" }
    SessionTabs { id: strip; x: 10; y: 20; currentId: "t1"; room: 600 }
    StopRows { id: rows; y: 100; width: 260 }
    SignalSpy { id: activated; target: strip; signalName: "activated" }
    SignalSpy { id: closed; target: strip; signalName: "closeRequested" }
    SignalSpy { id: added; target: strip; signalName: "addRequested" }
    SignalSpy { id: stopped; target: rows; signalName: "stopRequested" }
    SignalSpy { id: allStopped; target: rows; signalName: "stopAllRequested" }

    TestCase {
        id: testCase
        name: "SessionTabs"
        when: windowShown

        function init() {
            failOnWarning(/TypeError|ReferenceError|Unable to assign|binding loop/i)
            strip.onGlass = false
            ;[activated, closed, added, stopped, allStopped].forEach(s => s.clear())
        }
        /// 标签条里的标签，从左到右
        function tabs() {
            const out = []
            const walk = item => { for (const c of item.children) { if (c.linkKind !== undefined) out.push(c); else walk(c) } }
            walk(strip)
            return out
        }
        function shot(name) {
            waitForRendering(host, 200)
            grabImage(host).save(name + ".png")
        }

        function test_width_data() {
            return [{ tag: "一台", n: 1, room: 700, compact: false, full: true }, { tag: "两台", n: 2, room: 700, compact: false, full: true },
                    { tag: "六台放得下", n: 6, room: 1000, compact: false, full: true }, { tag: "六台缩短名字", n: 6, room: 560, compact: false, full: false },
                    { tag: "六台只剩圆点", n: 6, room: 260, compact: true, full: false }]
        }
        function test_width(row) {
            strip.tabs = host.six.slice(0, row.n)
            strip.room = row.room
            shot("标签条-" + row.tag)
            const all = tabs()
            compare(all.length, row.n)
            verify(strip.width <= row.room, "标签条 " + strip.width + " 超出了 " + row.room)
            all.forEach((t, i) => { compare(t.compact, row.compact); if (i) verify(t.mapToItem(strip, 0, 0).x >= all[i - 1].mapToItem(strip, 0, 0).x + all[i - 1].width, "标签叠在一起") })
            if (row.full) all.forEach(t => t.children.filter(c => c.truncated !== undefined).forEach(c => verify(!c.truncated, c.text + " 被切掉了")))
        }
        function test_least() {  // 给得再少也不少于 least：C++ 按它留地方
            strip.tabs = host.six
            strip.room = strip.least
            tryVerify(() => strip.width > 0 && strip.width <= strip.least)
        }
        function test_click() {
            strip.tabs = host.six.slice(0, 3)
            strip.room = 700
            waitForRendering(host, 200)
            const all = tabs()
            mouseClick(all[2], 20, all[2].height / 2)
            compare(activated.signalArguments.map(a => a[0]), ["t2"])
            mouseClick(all[0], 20, all[0].height / 2, Qt.MiddleButton)
            const x = all[1].children.find(c => c.Accessible.name === "关闭 MacBook Pro")
            verify(x && x.visible, "当前标签上有关闭")
            mouseClick(x)
            compare(closed.signalArguments.map(a => a[0]), ["t0", "t1"])
            mouseClick(strip, strip.width - strip.height / 2, strip.height / 2)
            compare(added.count, 1)
        }
        function test_update_keeps_tabs() {  // 延迟、线路变了只换内容，按着的那个标签不能被重建
            strip.tabs = host.six.slice(0, 2)
            const first = tabs()[0]
            strip.tabs = [host.tab("t0", "书房电脑", "relay"), host.six[1]]
            verify(tabs()[0] === first && first.linkKind === "relay")
        }
        function test_glass() {
            strip.tabs = host.six.slice(0, 3)
            strip.room = 700
            strip.onGlass = true
            shot("标签条-深色玻璃")
        }
        function row(i) { return rows.children[i] }
        function test_stop_rows() {
            rows.sessions = 1
            verify(!row(1).visible)
            rows.sessions = 3
            tryVerify(() => row(1).y > 0)
            verify(row(1).visible && row(1).text.includes("3"))
            mouseClick(row(0)); mouseClick(row(1))
            compare(stopped.count, 1); compare(allStopped.count, 1)
            rows.transfers = 2; rows.sending = 2
            mouseClick(row(0)); mouseClick(row(1))
            compare(stopped.count, 1); compare(allStopped.count, 1)
            verify(row(0).text.includes("2") && row(1).text.includes("2 台"))
            shot("断开-还有文件在传")
            mouseClick(row(0)); mouseClick(row(1))
            compare(stopped.count, 2); compare(allStopped.count, 2)
        }
    }
}
