"""第 5 步补的测试（K-09）：断网重连里验收测试没覆盖、但设计里写了规则的情况。
需求：R-018（specs/001-一体化远控/design.md「断网重连」「K-09 设计补充」）。
不是锁定的验收测试，规则改了可以跟着改。
"""
import unittest

from driver import Fleet


def _session():
    f = Fleet()
    me = f.computer("书房电脑", "alice", "win")
    mac = f.computer("办公室电脑", "alice", "mac")
    return f, me, mac, me.connect(mac).session


class ReconnectRules(unittest.TestCase):
    def test_banner_says_reconnecting_then_back(self):
        """断网期间被控端提示条照常显示、后面加“（正在重连）”；恢复后去掉（design.md 状态图「宽限」）。"""
        f, me, mac, s = _session()
        f.change_network(me, outage_seconds=10)
        self.assertEqual(mac.banner(), "alice（书房电脑）正在控制这台电脑（正在重连）")
        f.advance(15)
        self.assertEqual(s.state(), "已连接")
        self.assertEqual(mac.banner(), "alice（书房电脑）正在控制这台电脑")

    def test_host_ends_during_outage_reason_reaches_controller(self):
        """控制端断网期间被控端点了提示条上的断开：控制端网络回来后看到的是“对方断开了控制”，不是重连超时
        （被控端记着结束原因，接回时告诉它）。"""
        f, me, mac, s = _session()
        f.change_network(me, outage_seconds=10)
        mac.live.press_disconnect()
        f.advance(15)
        self.assertEqual(s.state(), "已断开：对方断开了控制")
        self.assertIsNone(mac.banner())

    def test_disconnect_while_reconnecting_ends_at_once(self):
        """正在重连时点“断开”：马上结束，不再重连；被控端连不上，靠自己的 60 秒宽限收起提示条。"""
        f, me, mac, s = _session()
        f.go_offline(mac)
        s.disconnect()
        self.assertEqual(s.state(), "已断开：你断开了连接")

    def test_target_restart_long_outage_still_within_limit(self):
        """被控端断网 50 秒后回来（没超过 60 秒）：照样接回，提示条还是同一个会话的，不重新弹允许。"""
        f, me, mac, s = _session()
        f.change_network(mac, outage_seconds=50)
        f.advance(55)
        self.assertEqual(s.state(), "已连接")
        self.assertTrue(s.frame())
        self.assertEqual(mac.allow_prompts(), [])


    def test_resumes_as_soon_as_network_returns(self):
        """网络一回来就重拨接回，不等下一次定时重试（2 秒退避）：时钟只走到恢复那一刻也要“已连接”。
        2026-12-09 真界面实测发现的：假组网时钟不自己走时，恢复网络后一直停在“正在重连”。"""
        f, me, mac, s = _session()
        f.change_network(me, outage_seconds=1)
        f.advance(1)
        self.assertEqual(s.state(), "已连接")
        self.assertTrue(s.frame())

if __name__ == "__main__":
    unittest.main()
