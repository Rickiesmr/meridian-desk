"""验收测试：允许被控与权限引导、同账号自动配对、远程控制会话、开机与锁屏、被控提示、防睡眠。
需求：R-003、R-005、R-007、R-011、R-012、R-016（specs/001-一体化远控/spec.md）。
真实延迟、画面清晰度、真机重启、Mac 声音这些要两台真机判断的部分见 spec.md 测试计划里的实测用例。
"""
import unittest

from driver import Fleet


def row(viewer, name):
    return next(r for r in viewer.device_list() if r.name == name)


class AllowControl(unittest.TestCase):
    def test_T_R003_1_mac_permissions_guided(self):
        """刚装好的 Mac 打开「允许被控」，逐项检查屏幕录制、辅助功能，未授权的显示“去授权”，已授权的显示“已授权”。"""
        mac = Fleet().computer("办公室电脑", "alice", "mac", ready=False)
        mac.login()
        checks = {p.name: p for p in mac.allow_control(True)}
        self.assertEqual(set(checks), {"屏幕录制", "辅助功能"})
        for p in checks.values():
            self.assertFalse(p.granted)
            self.assertEqual(p.action, "去授权")
        self.assertEqual(mac.control_status(), "缺少权限")
        mac.grant("屏幕录制")
        checks = {p.name: p for p in mac.allow_control(True)}
        self.assertEqual(checks["屏幕录制"].action, "已授权")
        self.assertEqual(checks["辅助功能"].action, "去授权")

    def test_T_R003_2_all_granted_becomes_ready_without_restart(self):
        """全部授权后不用手动重启软件，状态变为“可被控”，同账号能连上。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac", ready=False)
        mac.login()
        mac.allow_control(True)
        mac.grant("屏幕录制")
        mac.grant("辅助功能")
        self.assertEqual(mac.control_status(), "可被控")
        self.assertTrue(me.connect(mac).connected)

    def test_T_R003_3_windows_checks_firewall(self):
        """Windows 上检查防火墙放行。"""
        pc = Fleet().computer("书房电脑", "alice", "win", ready=False)
        pc.login()
        self.assertIn("防火墙", [p.name for p in pc.allow_control(True)])


class SameAccount(unittest.TestCase):
    def test_T_R005_1_no_pin_no_browser(self):
        """同账号两台电脑，点击被控端不输 PIN、不开浏览器、被控端不弹允许，10 秒内出画面。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        a = me.connect(mac)
        self.assertTrue(a.connected)
        self.assertEqual(a.asked_for, [])
        self.assertEqual(mac.allow_prompts(), [])
        self.assertLessEqual(a.seconds_to_first_frame, 10)

    def test_T_R005_2_services_only_reachable_over_tailnet(self):
        """安全基线：推流、设备间协议、兜底远程桌面从局域网和公网地址都连不上，组网地址能连。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        mac.enable_fallback(True)
        for service in ("推流", "设备间协议", "兜底远程桌面"):
            for where in ("局域网", "公网"):
                with self.subTest(service=service, where=where):
                    self.assertFalse(f.reachable_from(mac, service, where))
        self.assertTrue(me.connect(mac).connected)


class SessionBasics(unittest.TestCase):
    def _session(self, displays=1):
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac", displays=displays)
        return f, me, mac, me.connect(mac).session

    def test_T_R007_1_default_1080p60_main_display_with_audio(self):
        """默认 1080p60、推被控端的主显示器、有声音。"""
        _, _, _, s = self._session(displays=2)
        fr = s.frame()
        self.assertEqual((fr["width"], fr["height"], fr["fps"]), (1920, 1080, 60))
        self.assertEqual(fr["display"], s.main_display())
        self.assertTrue(s.has_audio())

    def test_T_R007_2_quality_and_display_switch(self):
        """窗口里能调分辨率、帧率、码率，能切换显示器（D-13），能断开。"""
        _, _, _, s = self._session(displays=2)
        s.set_quality(1280, 720, 30, 8000)
        fr = s.frame()
        self.assertEqual((fr["width"], fr["height"], fr["fps"], fr["bitrate_kbps"]), (1280, 720, 30, 8000))
        other = next(d for d in s.displays() if d != s.main_display())
        s.switch_display(other)
        self.assertEqual(s.frame()["display"], other)
        s.disconnect()
        self.assertTrue(s.state().startswith("已断开"))

    def test_T_R007_3_clipboard_both_ways_within_2s(self):
        """一端复制的文本 2 秒内能在另一端粘贴，两个方向都行（D-13）。"""
        f, me, mac, _ = self._session()
        me.copy("会议号 123 456")
        f.advance(2)
        self.assertEqual(mac.clipboard(), "会议号 123 456")
        mac.copy("回传文字")
        f.advance(2)
        self.assertEqual(me.clipboard(), "回传文字")


class BootAndLock(unittest.TestCase):
    def test_T_R011_1_windows_reachable_at_login_screen(self):
        """Win 被控端重启后停在登录界面，控制端仍能连上。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "mac")
        pc = f.computer("客厅电脑", "alice", "win")
        pc.reboot()
        self.assertTrue(me.connect(pc).connected)

    def test_T_R011_2_mac_waits_for_login(self):
        """没开 FileVault 的 Mac 重启后未登录，列表显示“等待本机登录”、点不了连接；登录后 30 秒内可连。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac", filevault=False)
        mac.reboot()
        r = row(me, "办公室电脑")
        self.assertEqual(r.label, "等待本机登录")
        self.assertFalse(r.can_connect)
        mac.log_in()
        f.advance(30)
        self.assertTrue(me.connect(mac).connected)

    def test_T_R011_3_filevault_mac_offline_with_hint(self):
        """开了 FileVault 的 Mac 重启后未解锁，列表显示“离线”，点开提示需要本机解锁。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac", filevault=True)
        mac.reboot()
        r = row(me, "办公室电脑")
        self.assertFalse(r.online)
        self.assertEqual(r.label, "离线")
        self.assertIn("开了 FileVault 的 Mac 重启后需要本机解锁", me.row_detail(mac))


class Banner(unittest.TestCase):
    def test_T_R012_1_banner_always_shows_controller_and_cannot_be_closed(self):
        """被控时提示条显示谁在控制（人名和控制端电脑名），10 分钟后仍在，控制方关不掉。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        me.connect(mac)
        self.assertIn("alice", mac.banner())
        self.assertIn("书房电脑", mac.banner())
        f.advance(600)
        self.assertIsNotNone(mac.banner())
        self.assertFalse(mac.try_close_banner_remotely())
        self.assertIsNotNone(mac.banner())

    def test_T_R012_2_disconnect_within_1s(self):
        """点提示条上的“断开”，1 秒内画面停止，控制端会话结束，提示条消失。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        s = me.connect(mac).session
        self.assertLessEqual(mac.banner_disconnect(), 1)
        self.assertTrue(s.state().startswith("已断开"))
        self.assertIsNone(mac.banner())

    def test_T_R012_3_banner_not_in_streamed_picture(self):
        """提示条不出现在推给控制方的画面里。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        me.connect(mac)
        self.assertIsNotNone(mac.banner())
        self.assertFalse(mac.banner_in_streamed_picture())


class StayAwake(unittest.TestCase):
    def test_T_R016_1_idle_two_hours_on_power(self):
        """开着「允许被控」、接着电源，空闲 2 小时后仍能按 R-005 的时限（10 秒内）出画面。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "mac")
        pc = f.computer("客厅电脑", "alice", "win")
        f.idle(pc, hours=2, on_power=True)
        a = me.connect(pc)
        self.assertTrue(a.connected)
        self.assertLessEqual(a.seconds_to_first_frame, 10)


if __name__ == "__main__":
    unittest.main()
