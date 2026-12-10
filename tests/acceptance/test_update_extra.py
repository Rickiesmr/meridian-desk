"""补充验收测试：自动更新的规则（R-014，K-12）。T-R014-1 要“总是允许”（K-06）才走得到更新那一段，
这里先把更新本身的规则单独验：有新版本时通知一次、一键更新后设置和配对都在、伪造 / 换包 / 降级都装不上
（design.md 3e「自动更新」、单向门 U-8）。和 T-R014-1 同样只经驱动层的动作，不碰组网服务内部。
"""
import unittest

from driver import Fleet


def update_notices(computer):
    return [n for n in computer.notices() if "可以更新" in n.text]  # 原型 nUpdate 的标题“一体远控 0.2.0 可以更新”


class UpdateFlow(unittest.TestCase):
    def test_update_keeps_settings_pairing_and_control(self):
        """有新版本时后台模式通知一次，第二天不再弹；点“更新”后版本变了，开关、配对、被控、iPhone 都照旧。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        phone = f.phone("iPhone", "alice")
        mac.enable_fallback(True)
        mac.enter_pairing_pin(phone.add_host(mac))
        before = mac.settings()
        self.assertEqual(before["paired"], ["iPhone"])

        f.release("0.2.0")
        self.assertEqual(len(update_notices(mac)), 1)
        self.assertEqual(mac.update_available(), "0.2.0")
        f.advance(24 * 3600)
        self.assertEqual(len(update_notices(mac)), 1, "同一个版本第二天又弹了一次")

        self.assertEqual(mac.update_to("0.2.0"), "已更新")
        self.assertEqual(mac.about()["version"], "0.2.0")
        self.assertEqual(mac.update_available(), "")
        self.assertEqual(mac.settings(), before)
        self.assertEqual(mac.control_status(), "可被控")
        attempt = me.connect(mac)
        self.assertTrue(attempt.connected)
        attempt.session.disconnect()
        self.assertTrue(phone.connect(mac).connected)

    def test_release_after_first_check_found_next_day(self):
        """装好一天后才发布的新版本：第二天的检查能查到并通知（每天查一次，不是只在开机后查一次）。"""
        f = Fleet()
        mac = f.computer("办公室电脑", "alice", "mac")
        f.advance(24 * 3600)  # 开机后的第一次检查已经查过，那时发布页上还没有新版本
        self.assertEqual(update_notices(mac), [])
        f.release("0.2.0")
        self.assertEqual(len(update_notices(mac)), 1)

    def test_same_version_is_not_new(self):
        """发布页上的版本和本机一样：不通知，设置页也没有“可以更新”。"""
        f = Fleet()
        pc = f.computer("书房电脑", "alice", "win")
        f.release(pc.about()["version"])
        self.assertEqual(update_notices(pc), [])
        self.assertEqual(pc.update_available(), "")


class UpdateRefused(unittest.TestCase):
    def test_forged_release_not_offered_nor_installed(self):
        """别人用自己的私钥签了个“新版本”：不通知、不显示可以更新，硬点更新也装不上，版本不变。"""
        f = Fleet()
        pc = f.computer("书房电脑", "alice", "win")
        old = pc.about()["version"]
        f.release("9.9.9", forged=True)
        self.assertEqual(update_notices(pc), [])
        self.assertEqual(pc.update_available(), "")
        self.assertEqual(pc.update_to("9.9.9"), "更新包的签名不对，为安全起见没有安装")
        self.assertEqual(pc.about()["version"], old)

    def test_swapped_package_not_installed(self):
        """清单和签名都对，但下载到的安装包被换过：不装，版本不变；包恢复正常前一直装不上。"""
        f = Fleet()
        pc = f.computer("书房电脑", "alice", "win")
        old = pc.about()["version"]
        f.release("0.2.0")
        f.swap_release_packages("0.2.0")
        self.assertEqual(pc.update_to("0.2.0"), "下载的安装包和发布的不一致，为安全起见没有安装；再试一次")
        self.assertEqual(pc.about()["version"], old)

    def test_no_downgrade_after_update(self):
        """更新到 0.2.0 后，发布页被换回旧的（签过名的）0.1.5：不提示、也装不回去。"""
        f = Fleet()
        pc = f.computer("书房电脑", "alice", "win")
        f.release("0.2.0")
        self.assertEqual(pc.update_to("0.2.0"), "已更新")
        f.release("0.1.5")
        self.assertEqual(pc.update_available(), "")
        self.assertEqual(pc.update_to("0.1.5"), "已经是最新版本")
        self.assertEqual(pc.about()["version"], "0.2.0")


if __name__ == "__main__":
    unittest.main()
