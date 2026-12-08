"""验收测试：自动更新、源码公开、iPhone 用 PIN 配对。需求：R-014、R-015、R-019（specs/001-一体化远控/spec.md）。"""
import re
import unittest

from driver import Fleet


class Update(unittest.TestCase):
    def test_T_R014_1_update_keeps_behaviour(self):
        """有新版本时提示并一键更新；更新后设置不变、Mac 仍可被控、被分享人仍免弹窗、iPhone 配对仍有效。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        bob = f.computer("bob 的电脑", "bob", "win")
        phone = f.phone("iPhone", "alice")
        mac.enable_fallback(True)
        mac.share_to("bob")
        f.accept_share(mac, "bob")
        first = bob.connect(mac)
        mac.answer_prompt("bob", "允许", always=True)
        first.session.disconnect()
        mac.enter_pairing_pin(phone.add_host(mac))
        before = mac.settings()

        f.release("0.2.0")
        self.assertTrue([n for n in mac.notices() if "新版本" in n.text])
        mac.update_to("0.2.0")

        self.assertEqual(mac.settings(), before)
        self.assertEqual(mac.control_status(), "可被控")
        self.assertTrue(me.connect(mac).connected)
        me.connect(mac).session.disconnect()
        again = bob.connect(mac)
        self.assertTrue(again.connected)
        self.assertEqual(mac.allow_prompts(), [])
        again.session.disconnect()
        self.assertTrue(phone.connect(mac).connected)


class SourceAvailable(unittest.TestCase):
    def test_T_R015_1_about_page(self):
        """“关于”页能看到许可证、源码地址、第三方组件许可证清单、版本号和提交哈希。"""
        about = Fleet().computer("书房电脑", "alice", "win").about()
        self.assertIn("GPL-3.0", about["license"])
        self.assertTrue(about["source_url"].startswith("https://"))
        names = " ".join(about["third_party"])
        for comp in ("Sunshine", "Moonlight", "Tailscale", "FFmpeg"):
            self.assertIn(comp, names)
        self.assertRegex(about["version"], r"^\d+\.\d+\.\d+")
        self.assertRegex(about["commit"], r"^[0-9a-f]{7,40}$")


class IPhonePin(unittest.TestCase):
    def test_T_R019_1_owner_enters_pin(self):
        """iPhone 上 Moonlight 添加本机显示 PIN，本机主人在设置里输入后配对成功，之后控制时提示条照常显示。"""
        f = Fleet()
        mac = f.computer("办公室电脑", "alice", "mac")
        phone = f.phone("iPhone", "alice")
        pin = phone.add_host(mac)
        self.assertTrue(re.fullmatch(r"\d{4}", pin))
        self.assertEqual(mac.enter_pairing_pin(pin), "配对成功")
        self.assertTrue(phone.connect(mac).connected)
        self.assertIsNotNone(mac.banner())

    def test_T_R019_2_wrong_pin_rejected(self):
        """输错 PIN 配对失败，iPhone 连不上。"""
        f = Fleet()
        mac = f.computer("办公室电脑", "alice", "mac")
        phone = f.phone("iPhone", "alice")
        pin = phone.add_host(mac)
        wrong = "0000" if pin != "0000" else "1111"
        self.assertEqual(mac.enter_pairing_pin(wrong), "PIN 不正确")
        self.assertFalse(phone.connect(mac).connected)


if __name__ == "__main__":
    unittest.main()
