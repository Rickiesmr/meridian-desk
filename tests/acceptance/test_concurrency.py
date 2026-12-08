"""第 5 步补的并发测试 T-C4-1～3（spec.md「第 5 步补的测试」）：把第 4 步模型检查查出的三条出错路径（F1、F2、F4）
在真的组网服务上按步骤重放。被控端的推流进程、后台模式由驱动扮演，驱动按用例要求让它们的回报迟到。

T-C4-1 原文是“bob 正在控制时……本人来请求”。分享和允许弹窗在 K-06 才接，这里先用本人的另一台电脑当后来者：
规则（收尾中来的请求回“正在被 X 控制”、等推流进程回报“已踢掉”才收提示条、放下一个）不看来人是谁，K-06 接上分享后补 bob 版。
T-C4-4（模型检查本身）由 specs/001-一体化远控/verification/run_all.py 跑。
"""
import unittest

from driver import Fleet


class Concurrency(unittest.TestCase):
    def test_T_C4_1_next_waits_for_kicked(self):
        """点断开后推流进程的“已踢掉”回报迟到：这期间来的请求回“正在被 X 控制”，提示条不收；回报到了才放下一个，推流进程里最多一路画面。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        laptop = f.computer("笔记本", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        me.connect(mac)
        self.assertEqual(mac.streams(), ["书房电脑"])
        mac.hold_kicked()
        mac.press_banner_disconnect()
        a = laptop.connect(mac)
        self.assertFalse(a.connected)
        self.assertEqual(a.message, "正在被 alice 控制")
        self.assertIsNotNone(mac.banner())
        self.assertLessEqual(len(mac.streams()), 1)
        mac.hold_kicked(False)
        f.advance(0)
        self.assertIsNone(mac.banner())
        b = laptop.connect(mac)
        self.assertTrue(b.connected)
        self.assertEqual(mac.streams(), ["笔记本"])

    def test_T_C4_2_service_crash_stops_streams(self):
        """会话中组网服务进程崩溃：推流进程断开全部客户端；组网服务被拉起后，控制端不带放行码重连被拒。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        s = me.connect(mac).session
        mac.crash_service()
        self.assertEqual(mac.streams(), [])
        self.assertFalse(s.reconnect())
        self.assertEqual(mac.streams(), [])

    def test_T_C4_3_late_report_of_previous_request_ignored(self):
        """后台模式回报前退出、本人马上再请求：上一次请求的迟到回报不能让这一次放行。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        mac.hold_banner_reports()
        first = me.connect(mac)
        self.assertFalse(first.connected)
        mac.restart_agent()
        second = me.connect(mac)
        mac.hold_banner_reports(False, deliver=1)  # 先到的是上一次请求那条迟到的回报：不能放行这一次
        f.advance(0)
        self.assertFalse(first.connected)
        self.assertFalse(second.connected)
        mac.hold_banner_reports(False)  # 这一次自己的回报到了才放行
        f.advance(0)
        self.assertTrue(second.connected)
        self.assertEqual(mac.streams(), ["书房电脑"])


if __name__ == "__main__":
    unittest.main()
