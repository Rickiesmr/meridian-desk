"""补充验收测试：重启整个软件（T-R009-7，用户 2026-12-11：“右键给我加个重启和退出功能”“远程重启服务要的是远程重启软件”）。

托盘菜单「重启」和检查器「远程重启软件」都让组网服务退出、由系统服务管理器拉起，新组网服务换掉后台模式。
假构建不真退出（没有服务管理器），每次在数据目录记一行，这里数行数；推流进程照旧先重启（T-R009 那段不变）。
退出、重新拉起、换掉后台模式在真程序上的实测见 evidence.md。
"""
import time
import unittest

from driver import Fleet


class RestartSoftware(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")
        self.mac = self.f.computer("办公室电脑", "alice", "mac")

    def wait_restarts(self, who, n, seconds=3):
        end = time.time() + seconds
        while time.time() < end and len(who.service_restarts()) < n:
            time.sleep(0.1)
        return who.service_restarts()

    def test_T_R009_7_remote_restart_restarts_whole_software(self):
        """主人点“远程重启软件”：推流进程重启（原来的“已重启”），那台电脑的组网服务也被要求重启、不重开主界面。"""
        self.assertEqual(self.me.remote_restart(self.mac), "已重启")
        self.assertEqual(self.wait_restarts(self.mac, 1), ["false"])
        self.assertEqual(self.me.service_restarts(), [], "点的那台自己重启了")

    def test_T_R009_7_tray_restart(self):
        """托盘菜单「重启」：组网服务被要求重启，带上“重启后打开主界面”。"""
        self.assertEqual(self.me.tray_restart(), "")
        self.assertEqual(self.wait_restarts(self.me, 1), ["true"])


if __name__ == "__main__":
    unittest.main()
