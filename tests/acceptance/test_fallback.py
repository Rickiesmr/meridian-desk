"""验收测试：守护与远程重启、兜底远程桌面。需求：R-009、R-010（specs/001-一体化远控/spec.md）。
守护的重启决策另有单元测试 src/svc/daemon/policy_test.go；这里从被控端进程和控制端列表上看到的效果来验，
时间边界用字面数字（29/31 秒，5 分钟内外各一例），防止有人改了常量测试还跟着变。
"""
import unittest

from driver import Fleet


def row(viewer, name):
    return next(r for r in viewer.device_list() if r.name == name)


def run_then_crash(f, mac, seconds_running):
    """等推流进程拉起（R-009：最多 10 秒），从拉起那一刻起跑 seconds_running 秒后让它异常退出。"""
    waited = 0
    while not mac.streaming_running():
        f.advance(1)
        waited += 1
        assert waited <= 10, "推流进程退出后 10 秒内没有拉起"
    f.advance(seconds_running)
    mac.kill_streaming_process()


class Watchdog(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")
        self.mac = self.f.computer("办公室电脑", "alice", "mac")

    def assert_restarts(self):
        self.f.advance(10)
        self.assertTrue(self.mac.streaming_running())

    def assert_stopped_abnormal(self):
        self.f.advance(10)
        self.assertFalse(self.mac.streaming_running())
        self.assertEqual(row(self.me, "办公室电脑").label, "推流服务异常")

    def test_T_R009_1_restarts_within_10s(self):
        """推流进程退出后 10 秒内重新拉起。"""
        self.assertTrue(self.mac.streaming_running())
        self.mac.kill_streaming_process()
        self.assertFalse(self.mac.streaming_running())
        self.assert_restarts()

    def test_T_R009_2_third_quick_failure_marks_abnormal(self):
        """拉起后 29 秒就退出算失败：前两次照常重启（辅助函数里等到拉起），第 3 次标“推流服务异常”并停止自动重启。"""
        for _ in range(3):
            run_then_crash(self.f, self.mac, 29)
        self.assert_stopped_abnormal()

    def test_T_R009_3_exit_after_31s_is_not_failure(self):
        """拉起后跑了 31 秒才退出不算失败，退出多少次都照常重启。"""
        for _ in range(5):
            run_then_crash(self.f, self.mac, 31)
        self.assert_restarts()
        self.assertEqual(row(self.me, "办公室电脑").label, "")

    def test_T_R009_4_failures_more_than_5_minutes_apart_forgotten(self):
        """两次快速失败后，中间正常跑了 4 轮各 80 秒，第三次快速失败离前两次都超过 5 分钟，不算累计 3 次。"""
        run_then_crash(self.f, self.mac, 1)
        run_then_crash(self.f, self.mac, 1)
        for _ in range(4):
            run_then_crash(self.f, self.mac, 80)
        run_then_crash(self.f, self.mac, 1)
        self.assert_restarts()

    def test_T_R009_5_failures_within_5_minutes_count(self):
        """第 1 次快速失败后正常跑 3 轮各 80 秒，再快速失败 2 次：3 次失败落在 5 分钟内（约 4 分 05 秒到 4 分 52 秒），标异常。"""
        run_then_crash(self.f, self.mac, 1)
        for _ in range(3):
            run_then_crash(self.f, self.mac, 80)
        run_then_crash(self.f, self.mac, 1)
        run_then_crash(self.f, self.mac, 1)
        self.assert_stopped_abnormal()

    def test_T_R009_6_remote_restart_by_owner(self):
        """异常后本机主人在控制端点“远程重启服务”，推流进程拉起、标记消失、失败计数清零。"""
        for _ in range(3):
            run_then_crash(self.f, self.mac, 1)
        self.assert_stopped_abnormal()
        self.assertEqual(self.me.remote_restart(self.mac), "已重启")
        self.assertTrue(self.mac.streaming_running())
        self.assertEqual(row(self.me, "办公室电脑").label, "")
        run_then_crash(self.f, self.mac, 1)
        self.assert_restarts()


class Fallback(unittest.TestCase):
    def _pair(self, ctl_os, tgt_os, edition="pro"):
        f = Fleet()
        ctl = f.computer("控制端", "alice", ctl_os)
        tgt = f.computer("被控端", "alice", tgt_os, edition=edition)
        tgt.enable_fallback(True)
        return ctl, tgt

    def test_T_R010_1_supported_combinations_connect(self):
        """矩阵里支持的组合：Mac→Mac、Win→Mac（内置查看器）、Win→Win 专业版，能经组网地址连上。"""
        for ctl_os, tgt_os in (("mac", "mac"), ("win", "mac"), ("win", "win")):
            with self.subTest(ctl=ctl_os, tgt=tgt_os):
                ctl, tgt = self._pair(ctl_os, tgt_os)
                self.assertEqual(ctl.fallback_connect(tgt), "已连上")

    def test_T_R010_2_mac_to_windows_needs_windows_app(self):
        """Mac 控制 Win 专业版：提示需另装微软 Windows App 并给下载链接。"""
        ctl, tgt = self._pair("mac", "win")
        text = ctl.fallback_connect(tgt)
        self.assertIn("Windows App", text)
        self.assertIn("https://", text)

    def test_T_R010_3_windows_home_not_supported(self):
        """被控端是 Win 家庭版：显示“不支持：系统没有远程桌面服务”。"""
        for ctl_os in ("mac", "win"):
            with self.subTest(ctl=ctl_os):
                ctl, tgt = self._pair(ctl_os, "win", edition="home")
                self.assertEqual(ctl.fallback_connect(tgt), "不支持：系统没有远程桌面服务")

    def test_T_R010_4_disabled_fallback_refused(self):
        """被控端没开兜底时，控制端看到需要先在被控端开启。"""
        f = Fleet()
        ctl = f.computer("控制端", "alice", "win")
        tgt = f.computer("被控端", "alice", "win")
        self.assertIn("未开启", ctl.fallback_connect(tgt))

    def test_T_R010_5_enable_warns_system_password(self):
        """安全基线：开启兜底前提示要有系统账号密码。"""
        tgt = Fleet().computer("被控端", "alice", "mac")
        self.assertIn("系统账号密码", tgt.enable_fallback(True))


if __name__ == "__main__":
    unittest.main()
