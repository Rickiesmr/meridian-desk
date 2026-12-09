"""第 5 步补的测试（K-11）：iPhone PIN 配对里验收测试没覆盖、但设计里写了规则的情况。
需求：R-019（specs/001-一体化远控/design.md「iPhone（R-019）」「K-11 设计补充」、安全设计 S5）。
不是锁定的验收测试，规则改了可以跟着改。
"""
import unittest

from driver import Fleet


def _paired():
    f = Fleet()
    mac = f.computer("办公室电脑", "alice", "mac")
    phone = f.phone("iPhone", "alice")
    assert mac.enter_pairing_pin(phone.add_host(mac)) == "配对成功"
    return f, mac, phone


class PairingRules(unittest.TestCase):
    def test_shared_persons_iphone_cannot_ask_for_pin(self):
        """被分享人的 iPhone 发起配对：组网服务 WhoIs 不是本机主人，直接拒绝，设置页没有“在等你输入 PIN”，
        主人就算输了 PIN 也配不上（防被分享人骗到本人级信任，安全设计 S5）。"""
        f = Fleet()
        mac = f.computer("办公室电脑", "alice", "mac")
        mac.share_to("bob")
        f.accept_share(mac, "bob")
        bobs = f.phone("bob 的 iPhone", "bob")
        pin = bobs.add_host(mac)
        self.assertEqual(mac.enter_pairing_pin(pin), "iPhone 没在等配对：先在 iPhone 的 Moonlight 里添加这台电脑，它显示 PIN 后再输入")
        self.assertEqual(mac.paired_phones(), [])
        self.assertFalse(bobs.connect(mac).connected)

    def test_banner_names_the_iphone(self):
        """iPhone 控制时提示条照常显示，写的是主人和 iPhone 的名字；配对后设置页列出它。"""
        f, mac, phone = _paired()
        self.assertEqual(mac.paired_phones(), ["iPhone"])
        self.assertTrue(phone.connect(mac).connected)
        self.assertEqual(mac.banner(), "alice（iPhone）正在控制这台电脑")

    def test_iphone_busy_when_someone_is_in_session(self):
        """已经有人在控制时 iPhone 连不上（被占用）；那边断开后能连。"""
        f, mac, phone = _paired()
        me = f.computer("书房电脑", "alice", "win")
        s = me.connect(mac).session
        a = phone.connect(mac)
        self.assertFalse(a.connected)
        self.assertEqual(a.code, "BUSY")
        s.disconnect()
        self.assertTrue(phone.connect(mac).connected)

    def test_iphone_certificate_from_another_persons_address_refused(self):
        """手机证书被拷到被分享人的设备上：被分享人连得到这台电脑、指纹也对得上，但组网地址 WhoIs 是别的用户，拒绝
        （指纹和用户编号都要对上）。用被分享人而不是陌生人：陌生人的设备本机 WhoIs 不到，走不到比对用户编号这一步。"""
        f, mac, phone = _paired()
        mac.share_to("bob")
        f.accept_share(mac, "bob")
        thief = f.phone("bob 的 iPhone", "bob")
        thief.cert_fp = phone.cert_fp
        self.assertFalse(thief.connect(mac).connected)
        self.assertIsNone(mac.banner())

    def test_unpaired_iphone_cannot_connect(self):
        """取消配对后它连不上，要重新输 PIN。"""
        f, mac, phone = _paired()
        mac.unpair_phone("iPhone")
        self.assertEqual(mac.paired_phones(), [])
        self.assertFalse(phone.connect(mac).connected)

    def test_iphone_respects_allow_control(self):
        """关了「允许被控」，已配对的 iPhone 也连不上。"""
        f, mac, phone = _paired()
        mac.allow_control(False)
        a = phone.connect(mac)
        self.assertFalse(a.connected)
        self.assertEqual(a.code, "NOT_OPEN")

    def test_pairing_survives_service_restart(self):
        """组网服务重启（崩溃后被系统拉起）后配对还在：存在 trust.json 里，不是内存。"""
        f, mac, phone = _paired()
        mac.crash_service()
        self.assertEqual(mac.paired_phones(), ["iPhone"])
        self.assertTrue(phone.connect(mac).connected)


if __name__ == "__main__":
    unittest.main()
