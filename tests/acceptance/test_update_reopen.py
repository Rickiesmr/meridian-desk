"""补充验收测试：更新装完重新打开主界面（R-028，T-R028-2）。

真的安装程序先关掉旧的主界面和后台模式才能换文件；新版本的组网服务起来后，屏幕前有人就把主界面打开。
按“版本变了”判断（node/reopen.go），所以普通的服务重启、第一次装都不打开。
"""
import time
import unittest

from driver import Fleet


class ReopenAfterUpdate(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")

    def test_T_R028_2_opens_once_after_update(self):
        """一键更新后主界面被打开一次；之后服务再重启（版本没变）不再打开。"""
        self.assertEqual(self.me.main_window_opened(), 0, "第一次装就打开了主界面")
        self.f.release("0.2.0")
        self.assertEqual(self.me.update_to("0.2.0"), "已更新")
        self.assertEqual(self.me.main_window_opened(), 1)
        self.me.crash_service()
        time.sleep(0.5)
        self.assertEqual(self.me.main_window_opened(), 1, "版本没变的重启也打开了主界面")

    def test_T_R028_2_plain_restart_does_not_open(self):
        """没更新过，组网服务崩溃后被系统拉起：不打开主界面。"""
        self.me.crash_service()
        time.sleep(0.5)
        self.assertEqual(self.me.main_window_opened(), 0)


if __name__ == "__main__":
    unittest.main()
