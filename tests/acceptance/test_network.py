"""验收测试：安装、组网、设备列表、连接方式、版本兼容、掉线与过期提醒、断网重连。
需求：R-001、R-002、R-004、R-008、R-013、R-017、R-018（specs/001-一体化远控/spec.md）。
"""
import unittest

from driver import Fleet


def row(viewer, name):
    return next(r for r in viewer.device_list() if r.name == name)


class Install(unittest.TestCase):
    def test_T_R001_1_one_installer_has_everything(self):
        """给定干净的电脑只装了本软件，那么组网服务、推流、主界面都在。"""
        pc = Fleet().computer("书房电脑", "alice", "win", ready=False)
        self.assertTrue({"组网服务", "推流", "主界面"} <= pc.installed_components())

    def test_T_R001_2_installer_under_200mb(self):
        """安装包 Win、Mac 各不超过 200 MB。"""
        f = Fleet()
        for os in ("win", "mac"):
            with self.subTest(os=os):
                self.assertLessEqual(f.installer_size_mb(os), 200)


class Network(unittest.TestCase):
    def test_T_R002_1_login_shows_address_and_peers(self):
        """给定刚装好，当在首次向导登录，那么 30 秒内显示本机组网地址，同账号在线的其他电脑出现在列表。"""
        f = Fleet()
        f.computer("办公室电脑", "alice", "mac")
        pc = f.computer("书房电脑", "alice", "win", ready=False)
        self.assertLessEqual(pc.login(), 30)
        self.assertRegex(pc.tailnet_address(), r"^100\.")
        self.assertIn("办公室电脑", [r.name for r in pc.device_list()])


class DeviceList(unittest.TestCase):
    def test_T_R004_1_groups_and_filters(self):
        """给定账号下 3 台电脑（含本机）、1 部 iPhone、1 台没装本软件的设备，别人分享了 1 台，
        那么“我的电脑”2 台加本机、“分享给我的”1 台，iPhone 和没装的设备不显示。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        f.computer("办公室电脑", "alice", "mac")
        f.computer("客厅电脑", "alice", "win")
        f.phone("iPhone", "alice")
        f.other_device("NAS", "alice")
        bobs = f.computer("爸爸的电脑", "bob", "win")
        bobs.share_to("alice")
        f.accept_share(bobs, "alice")
        rows = me.device_list()
        mine = [r for r in rows if r.group == "我的电脑"]
        shared = [r for r in rows if r.group == "分享给我的"]
        self.assertEqual(sorted(r.name for r in mine), sorted(["书房电脑", "客厅电脑", "办公室电脑"]))
        self.assertEqual([r.name for r in mine if r.is_self], ["书房电脑"])
        self.assertEqual([r.name for r in shared], ["爸爸的电脑"])
        self.assertNotIn("iPhone", [r.name for r in rows])
        self.assertNotIn("NAS", [r.name for r in rows])

    def test_T_R004_2_row_shows_os_online_and_open(self):
        """每行显示名称、系统、在线状态、是否开放控制；关着「允许被控」的显示“未开放控制”，点不了连接。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        mac.allow_control(False)
        r = row(me, "办公室电脑")
        self.assertEqual(r.os, "macOS")
        self.assertTrue(r.online)
        self.assertFalse(r.open_for_control)
        self.assertEqual(r.label, "未开放控制")
        self.assertFalse(r.can_connect)
        self.assertFalse(me.connect(mac).connected)

    def test_T_R004_3_multiple_nodes_one_row(self):
        """同一台物理电脑在组网里有两个节点（同时装了官方客户端）时只显示一行。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        f.computer("办公室电脑", "alice", "mac", extra_node=True)
        self.assertEqual([r.name for r in me.device_list()].count("办公室电脑"), 1)


class ConnectionKind(unittest.TestCase):
    def test_T_R008_1_direct_vs_relay(self):
        """直连通时显示“直连”；直连被挡时显示“中继”，点开有原因和处理步骤。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        self.assertEqual(row(me, "办公室电脑").connection, "直连")
        f.block_direct(mac)
        me.recheck_connection(mac)
        self.assertEqual(row(me, "办公室电脑").connection, "中继")
        help_text = " ".join(me.relay_help(mac))
        for hint in ("UDP 41641", "IPv6", "防火墙"):
            self.assertIn(hint, help_text)

    def test_T_R008_2_recheck_updates_within_10s(self):
        """处理后点“重新检测”，10 秒内更新结果，不用重启软件。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        f.block_direct(mac)
        me.recheck_connection(mac)
        f.block_direct(mac, False)
        self.assertLessEqual(me.recheck_connection(mac), 10)
        self.assertEqual(row(me, "办公室电脑").connection, "直连")


class VersionCompat(unittest.TestCase):
    def test_T_R017_1_incompatible_shows_upgrade_and_blocks(self):
        """对方设备间协议大版本更旧，列表显示“版本过旧，需升级到 ≥ 2.0”，不能连接。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win", protocol="2.0")
        old = f.computer("旧电脑", "alice", "win", protocol="1.3")
        r = row(me, "旧电脑")
        self.assertEqual(r.label, "版本过旧，需升级到 ≥ 2.0")
        self.assertFalse(r.can_connect)
        self.assertFalse(me.connect(old).connected)

    def test_T_R017_2_compatible_minor_difference_connects(self):
        """只差小版本时正常连接。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win", protocol="1.4")
        old = f.computer("旧电脑", "alice", "win", protocol="1.1")
        self.assertEqual(row(me, "旧电脑").label, "")
        self.assertTrue(me.connect(old).connected)


class Reminders(unittest.TestCase):
    def test_T_R013_1_key_expiry_within_14_days(self):
        """本机组网登录将在 14 天内过期，提示并给出去后台关闭过期的链接；还有 15 天时不提示。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        f.set_key_expiry(me, 15)
        self.assertFalse([n for n in me.notices() if "过期" in n.text])
        f.set_key_expiry(me, 14)
        hits = [n for n in me.notices() if "过期" in n.text]
        self.assertTrue(hits)
        self.assertIn("login.tailscale.com", hits[0].link)

    def test_T_R013_2_offline_over_10_minutes_notifies_owner_only(self):
        """自己的被控电脑离线超过 10 分钟，在自己的其他在线电脑上弹通知；599 秒不弹；被分享人不收到。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        bob = f.computer("bob 的电脑", "bob", "win")
        mac.share_to("bob")
        f.accept_share(mac, "bob")
        f.go_offline(mac)
        f.advance(599)
        self.assertFalse([n for n in me.notices() if "办公室电脑" in n.text])
        f.advance(2)
        self.assertTrue([n for n in me.notices() if "办公室电脑" in n.text and "离线" in n.text])
        self.assertFalse([n for n in bob.notices() if "办公室电脑" in n.text])


class Reconnect(unittest.TestCase):
    def test_T_R018_1_controller_network_switch_recovers_within_30s(self):
        """会话中控制端换网络（断 20 秒），显示“正在重连”，30 秒内恢复画面。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        s = me.connect(mac).session
        f.change_network(me, outage_seconds=20)
        self.assertEqual(s.state(), "正在重连")
        f.advance(30)
        self.assertEqual(s.state(), "已连接")
        self.assertTrue(s.frame())

    def test_T_R018_2_target_ip_change_recovers(self):
        """会话中被控端 IP 变化，同样 30 秒内恢复。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        s = me.connect(mac).session
        f.change_network(mac, outage_seconds=5)
        f.advance(30)
        self.assertEqual(s.state(), "已连接")

    def test_T_R018_3_gives_up_after_60s_with_reason(self):
        """超过 60 秒恢复不了，断开并显示原因；59 秒时仍在重连。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        s = me.connect(mac).session
        f.go_offline(mac)
        f.advance(59)
        self.assertEqual(s.state(), "正在重连")
        f.advance(2)
        self.assertRegex(s.state(), r"^已断开：.+")


if __name__ == "__main__":
    unittest.main()
