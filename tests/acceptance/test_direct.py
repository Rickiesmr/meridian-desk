"""验收测试：公网 IPv6 直连（R-036，specs/001-一体化远控/spec.md；2026-12-11 用户：“用公网直连，用公网ipv6”）。
被控端在分享管理页打开公网直连，给出连接码和 PIN；不在同一个组网、互相看不见的人凭它们请求控制。
这里走真实组网服务：假组网里两人互不可见（没有分享），被控端的“公网 IPv6 地址”是回环 ::1，入口是真的 TLS 监听。
"""
import unittest

from driver import Fleet, forge_fingerprint


class Direct(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.home = self.f.computer("家里电脑", "alice", "win")
        self.guest = self.f.computer("朋友的电脑", "dave", "win")  # 没有分享：组网里互相看不见

    def test_T_R036_1_connect_with_code_and_pin(self):
        card = self.home.direct_on()
        self.assertEqual(card.problem, "")
        self.assertTrue(card.code.startswith("MD1-"))
        self.assertRegex(card.pin, r"^\d{6}$")
        a = self.guest.connect_direct(card.code, card.pin)
        self.assertEqual(a.message, "等待对方允许")
        self.assertEqual(self.home.allow_prompts(), ["dave 想控制这台电脑"])
        self.assertTrue(self.home.allow_prompt_note("dave").startswith("公网直连（证书 "))
        self.home.answer_prompt("dave", "允许")
        self.assertTrue(a.connected)
        self.assertEqual(self.home.banner(), "dave（朋友的电脑）正在控制这台电脑")
        a.session.disconnect()
        self.assertEqual([h["who"] for h in self.home.connection_history()], ["dave"])

    def test_T_R036_1_always_allow_skips_pin(self):
        card = self.home.direct_on()
        a = self.guest.connect_direct(card.code, card.pin)
        self.home.answer_prompt("dave", "允许", always=True)
        a.session.disconnect()
        self.assertEqual(self.home.direct_people(), ["dave"])
        b = self.guest.connect_direct(card.code, "")
        self.assertTrue(b.connected)
        self.assertEqual(self.home.allow_prompts(), [])
        b.session.disconnect()
        self.home.direct_forget("dave")
        self.assertEqual(self.home.direct_people(), [])
        c = self.guest.connect_direct(card.code, "")
        self.assertEqual(c.message, "PIN 不对，请向对方再确认一遍")

    def test_T_R036_2_wrong_pin(self):
        card = self.home.direct_on()
        wrong = "%06d" % ((int(card.pin) + 1) % 1000000)
        a = self.guest.connect_direct(card.code, wrong)
        self.assertEqual(a.message, "PIN 不对，请向对方再确认一遍")
        self.assertEqual(self.home.allow_prompts(), [])

    def test_T_R036_2_lock_after_five_wrong(self):
        card = self.home.direct_on()
        wrong = "%06d" % ((int(card.pin) + 1) % 1000000)
        for _ in range(5):
            self.guest.connect_direct(card.code, wrong)
        a = self.guest.connect_direct(card.code, card.pin)
        self.assertEqual(a.message, "PIN 输错太多次，对方的 PIN 已经换了，10 分钟后再试")
        self.assertNotEqual(self.home.direct_on().pin, card.pin)

    def test_T_R036_2_new_pin(self):
        card = self.home.direct_on()
        pin2 = self.home.direct_new_pin()
        self.assertNotEqual(pin2, card.pin)
        self.assertEqual(self.guest.connect_direct(card.code, card.pin).message, "PIN 不对，请向对方再确认一遍")

    def test_T_R036_2_off_unreachable(self):
        card = self.home.direct_on()
        self.home.direct_off()
        a = self.guest.connect_direct(card.code, card.pin)
        self.assertEqual(a.message, "连不上对方：对方没开公网直连，或者光猫、路由器挡住了；两边都要有公网 IPv6")

    def test_T_R036_2_forged_fingerprint(self):
        card = self.home.direct_on()
        a = self.guest.connect_direct(forge_fingerprint(card.code), card.pin)
        self.assertEqual(a.message, "对方的证书和连接码对不上：可能连错了电脑，或有人冒充")
        self.assertEqual(self.home.allow_prompts(), [])

    def test_T_R036_2_garbage_code(self):
        self.assertEqual(self.guest.connect_direct("MD1-HELLO", "123456").message, "连接码不对：请让对方重新复制一次")

    def test_T_R036_2_no_public_ipv6(self):
        lonely = self.f.computer("没 IPv6 的电脑", "carol", "win", ipv6=False)
        card = lonely.direct_on()
        self.assertEqual(card.code, "")
        self.assertEqual(card.problem, "这台电脑没有公网 IPv6 地址：光猫或路由器没开 IPv6，或运营商没给")

    def test_T_R036_2_cannot_enable_while_controlled(self):
        me = self.f.computer("书房电脑", "alice", "win")
        me.connect(self.home)
        self.assertEqual(self.home.direct_on().problem, "正在被控制，结束后再改")


if __name__ == "__main__":
    unittest.main()
