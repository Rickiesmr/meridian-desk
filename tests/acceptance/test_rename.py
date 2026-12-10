"""验收测试：改设备名并同步到组网（R-027，specs/001-一体化远控/spec.md；2026-12-11 用户提出）。
名字落在组网的机器名上（假组网服务器记下的 name，真组网是 tailscaled 的 Hostname），所以别的电脑和
Tailscale 后台看到的都是新名字；“分享给我的”电脑是别人账号的，不能改。
"""
import unittest

from driver import Fleet


def names(viewer):
    return {r.name for r in viewer.device_list()}


class Rename(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")
        self.mac = self.f.computer("办公室电脑", "alice", "mac")
        self.bob = self.f.computer("鲍勃的电脑", "bob", "win")
        self.bob.share_to("alice")
        self.f.accept_share(self.bob, "alice")

    def test_T_R027_1_rename_self(self):
        self.assertEqual(self.me.rename(self.me, "客厅电脑"), "已改名")
        self.assertIn("客厅电脑", names(self.me))
        self.assertIn("客厅电脑", names(self.mac))  # 别的电脑经组网看到新名字
        self.assertEqual(self.f.tailnet_name(self.me), "客厅电脑")

    def test_T_R027_1_bad_names_refused(self):
        self.assertEqual(self.me.rename(self.me, "   "), "名字不能为空")
        self.assertEqual(self.me.rename(self.me, "长" * 64), "名字最多 63 个字")
        self.assertIn("书房电脑", names(self.me))

    def test_T_R027_2_rename_my_other_computer(self):
        self.assertEqual(self.me.rename(self.mac, "工作室 Mac"), "已改名")
        self.assertIn("工作室 Mac", names(self.me))
        self.assertEqual(self.f.tailnet_name(self.mac), "工作室 Mac")

    def test_T_R027_2_shared_computer_refused(self):
        self.assertEqual(self.me.rename(self.bob, "随便"), "无权操作")
        self.assertEqual(self.f.tailnet_name(self.bob), "鲍勃的电脑")


if __name__ == "__main__":
    unittest.main()
