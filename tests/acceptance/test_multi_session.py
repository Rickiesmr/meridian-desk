"""验收测试：一台电脑同时控制两台（R-601、R-605；specs/006-多设备标签页/spec.md）。

看的是组网服务这一层：两条会话各走各的，断一条、断网一台、推剪贴板都不影响另一条。标签和窗口在 tools/dev/tabs_smoke.py。
"""
import unittest

from driver import Fleet
import live


class TwoAtOnce(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")
        self.home = self.f.computer("家里电脑", "alice", "win")
        self.mac = self.f.computer("办公室电脑", "alice", "mac")
        first, second = self.me.connect(self.home), self.me.connect(self.mac)
        self.assertTrue(first.connected, first.message)
        self.assertTrue(second.connected, second.message)
        self.first, self.second = first.session, second.session

    def test_T_R601_1_disconnect_one_keeps_other(self):
        """两台都有画面、都有提示条；断开一台，另一台照常。"""
        self.assertTrue(self.first.frame())
        self.assertTrue(self.second.frame())
        self.assertIn("书房电脑", self.home.banner())
        self.assertIn("书房电脑", self.mac.banner())
        self.first.disconnect()
        self.assertIsNone(self.home.banner())
        self.assertEqual(self.second.state(), "已连接")
        self.assertIn("书房电脑", self.mac.banner())

    def test_T_R601_2_outage_of_one_leaves_other(self):
        """一台断网：只有它在重连，另一台一直连着；网络回来后它自己接上。"""
        self.f.change_network(self.home, outage_seconds=20)
        self.assertEqual(self.first.state(), "正在重连")
        self.assertEqual(self.second.state(), "已连接")
        self.f.advance(25)
        self.assertEqual(self.first.state(), "已连接")
        self.assertEqual(self.second.state(), "已连接")

    def test_T_R605_1_clipboards_do_not_mix(self):
        """按会话推剪贴板：推给一台的，另一台收不到。"""
        lv = self.me.live
        for seq, (session, text) in enumerate([(self.first, "给家里"), (self.second, "给办公室")], 1):
            r = lv.proxy.call(lv.ipc, live.IPC + "PushClipboard",
                              {"request_id": session._attempt._rid, "text": text, "seq": seq})
            self.assertEqual(r.get("code", ""), "")
        self.f.advance(2)
        self.assertEqual(self.home.clipboard(), "给家里")
        self.assertEqual(self.mac.clipboard(), "给办公室")


if __name__ == "__main__":
    unittest.main()
