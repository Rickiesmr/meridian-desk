"""验收测试：两台电脑不能互相控制（R-006；用户 2026-12-31 报“被控制端里可以控制控制端，导致双向控制”，见 bugfix.md）。"""
import unittest

from driver import Fleet
import live


class MutualControl(unittest.TestCase):
    def test_controlled_computer_cannot_control_back(self):
        """家里控制公司时，公司的列表写“正在控制这台电脑”，点了也连不上；去连第三台照常；断开以后能反过来连。"""
        f = Fleet()
        home = f.computer("家里电脑", "alice", "win")
        office = f.computer("公司电脑", "alice", "win")
        third = f.computer("笔记本", "alice", "mac")
        first = home.connect(office)
        self.assertTrue(first.connected, first.message)

        row = next(r for r in office.device_list() if r.name == "家里电脑")
        self.assertEqual(row.label, live.LABEL_TEXT["controlling_me"])
        back = office.connect(home)
        self.assertFalse(back.connected)
        self.assertEqual(back.message, live.CODE_TEXT["MUTUAL_CONTROL"])
        self.assertIsNone(home.banner())  # 没有真的被反过来控制
        self.assertIn("alice", office.banner())  # 原来的会话没受影响

        jump = office.connect(third)
        self.assertTrue(jump.connected, jump.message)
        jump.session.disconnect()

        first.session.disconnect()
        again = office.connect(home)
        self.assertTrue(again.connected, again.message)


if __name__ == "__main__":
    unittest.main()
