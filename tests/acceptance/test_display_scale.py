"""验收测试：远程时调被控电脑的显示缩放（R-044，specs/001-一体化远控/spec.md；2026-12-22 用户提出），T-R044-1。
走真实组网服务；被控端推流进程由 scale.Screens 扮演，真正改系统缩放、会话结束改回原来那档在 T-R044-3、T-R044-4。
"""
import unittest

from scale import WIN_STEPS, ScaleFleet, ScaleRow, Screens


def win(now):
    return ScaleRow(now, "150%", list(WIN_STEPS))


class DisplayScale(unittest.TestCase):
    def setUp(self):
        self.f = ScaleFleet()
        self.me = self.f.computer("书房电脑", "alice", "win")

    def test_T_R044_1_panel_even_with_one_screen(self):
        office = self.f.computer("办公室电脑", "alice", "win")
        Screens(office, {1: win("150%")})
        s = self.me.connect(office).session
        self.assertEqual(self.f.scale_panel(s), {1: win("150%")})

    def test_T_R044_1_change_one_of_two_screens(self):
        office = self.f.computer("办公室电脑", "alice", "win", displays=2)
        screens = Screens(office, {1: win("100%"), 2: win("150%")})
        s = self.me.connect(office).session
        self.assertEqual(self.f.set_scale(s, 2, "200%"), "")
        self.assertEqual(screens.asked, [(2, "200%")])
        panel = self.f.scale_panel(s, until=lambda rows: rows[2].now == "200%")
        self.assertEqual(panel, {1: win("100%"), 2: win("200%")})
        self.assertEqual(s.state(), "已连接")

    def test_T_R044_1_mac_looks_like(self):
        mac = self.f.computer("MacBook Pro", "alice", "mac")
        steps = ["1024×640", "1280×800", "1440×900", "1680×1050"]
        screens = Screens(mac, {1: ScaleRow("1440×900", "1440×900", steps)})
        s = self.me.connect(mac).session
        self.assertEqual(self.f.scale_panel(s), {1: ScaleRow("1440×900", "1440×900", steps)})
        self.assertEqual(self.f.set_scale(s, 1, "1680×1050"), "")
        self.assertEqual(screens.asked, [(1, "1680×1050")])
        self.assertEqual(self.f.scale_panel(s, until=lambda rows: rows[1].now == "1680×1050")[1].now, "1680×1050")

    def test_T_R044_1_system_refuses(self):
        office = self.f.computer("办公室电脑", "alice", "win")
        screens = Screens(office, {1: win("150%")})
        s = self.me.connect(office).session
        screens.refuse = True
        self.assertEqual(self.f.set_scale(s, 1, "300%"), "没能改缩放：对方的系统没有接受")
        self.assertEqual(self.f.scale_panel(s), {1: win("150%")})
        screens.refuse = False
        self.assertEqual(self.f.set_scale(s, 1, "300%"), "")  # 再点一次照样能改

    def test_T_R044_1_follows_the_person_at_the_computer(self):
        office = self.f.computer("办公室电脑", "alice", "win")
        screens = Screens(office, {1: win("150%")})
        s = self.me.connect(office).session
        screens.user_sets(1, "125%")
        self.assertEqual(self.f.scale_panel(s, until=lambda rows: rows[1].now == "125%"), {1: win("125%")})

    def test_T_R044_1_not_after_the_session(self):
        office = self.f.computer("办公室电脑", "alice", "win")
        screens = Screens(office, {1: win("150%")})
        s = self.me.connect(office).session
        s.disconnect()
        self.assertEqual(self.f.set_scale(s, 1, "200%"), "没有进行中的会话")
        self.assertEqual(screens.asked, [])

    def test_T_R044_1_connection_code_session(self):
        home = self.f.computer("家里电脑", "alice", "win")
        screens = Screens(home, {1: win("150%")})
        guest = self.f.computer("朋友的电脑", "dave", "win")  # 组网里互相看不见，没有设备列表可看
        card = home.direct_on()
        a = guest.connect_direct(card.code, card.pin)
        home.answer_prompt("dave", "允许")
        self.assertEqual(self.f.scale_panel(a.session), {1: win("150%")})
        self.assertEqual(self.f.set_scale(a.session, 1, "125%"), "")
        self.assertEqual(screens.asked, [(1, "125%")])
        self.assertEqual(self.f.scale_panel(a.session, until=lambda rows: rows[1].now == "125%"), {1: win("125%")})


if __name__ == "__main__":
    unittest.main()
