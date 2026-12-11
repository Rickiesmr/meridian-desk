"""补充验收测试：主窗口每个用户只开一个（T-R028-3，2026-12-11 用户反馈“每次安装完后，打开软件会重复打开两次”）。

升级后组网服务自己重开主界面（T-R028-2），安装向导最后一页「打开软件」又开一个，原来就是两个窗口。
这里直接跑构建出来的真程序（不经假组网：主窗口连不上组网服务也照常显示），各自用独立的临时目录当“一个用户”。
没构建过（build/mlq）或不是 Windows 时跳过。
"""
import os
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/mlq/app/release/Moonlight.exe"
QT_BIN = Path(os.environ.get("ONEDESK_QT_BIN", r"C:\Qt\6.11.3\msvc2022_64\bin"))
UIA = ROOT / "tools/dev/uia.ps1"


@unittest.skipUnless(os.name == "nt" and EXE.exists() and QT_BIN.exists(), "要 Windows 上构建好的主界面")
class SingleMainWindow(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="onedesk-si-")
        self.procs = []

    def tearDown(self):
        for p in self.procs:
            if p.poll() is None:
                p.kill()
                p.wait(10)
        # 主窗口打开时会把不在的后台模式拉起来（R-033，singlewindow.cpp ensureAgentRunning），它占着临时目录里的
        # onedesk-agent.lock，不关掉就删不了临时目录。按父进程认，只关这几个主窗口拉起的（用户 2026-12-11 同意改收尾）
        pids = ",".join(str(p.pid) for p in self.procs)
        subprocess.run(["powershell", "-NoProfile", "-Command",
                        "Get-CimInstance Win32_Process -Filter \"Name='Moonlight.exe'\" | Where-Object { "
                        f"$_.CommandLine -like '*--agent*' -and $_.ParentProcessId -in @({pids}) }} | "
                        "ForEach-Object { Stop-Process -Id $_.ProcessId -Force }"], capture_output=True)
        time.sleep(0.5)
        self.tmp.cleanup()

    def start(self, view=None):
        env = dict(os.environ, TEMP=self.tmp.name, TMP=self.tmp.name, ONEDESK_IPC="127.0.0.1:1",
                   PATH=str(QT_BIN) + os.pathsep + os.environ["PATH"])
        env.pop("ONEDESK_START_VIEW", None)
        if view:
            env["ONEDESK_START_VIEW"] = view
        p = subprocess.Popen([str(EXE)], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.procs.append(p)
        return p

    def names(self, pid):
        out = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(UIA),
                              "-Action", "names", "-ProcId", str(pid)], capture_output=True, text=True,
                             encoding="utf-8", errors="replace")
        return out.stdout

    def wait_window(self, pid, text, seconds=20):
        end = time.time() + seconds
        while time.time() < end:
            if text in self.names(pid):
                return True
            time.sleep(1)
        return False

    def test_T_R028_3_second_launch_joins_first(self):
        """主窗口开着时再打开：新起的进程几秒内退出，原来的窗口还在。"""
        first = self.start()
        self.assertTrue(self.wait_window(first.pid, "本机设置"), "主窗口没出来")
        second = self.start()
        second.wait(10)
        self.assertIsNotNone(second.poll(), "第二次打开没有并进已开的窗口")
        self.assertIsNone(first.poll(), "原来的主窗口被关掉了")

    def test_T_R028_3_goes_to_settings_when_asked(self):
        """后台模式通知上点“去更新”（要去本机设置）而主窗口已开着：原来的窗口切到本机设置。"""
        first = self.start()
        self.assertTrue(self.wait_window(first.pid, "本机设置"))
        self.assertNotIn("防止电脑休眠", self.names(first.pid))
        self.start("settings").wait(10)
        self.assertTrue(self.wait_window(first.pid, "防止电脑休眠", 10), "没切到本机设置")

    def test_T_R028_3_opens_after_previous_crashed(self):
        """上一个主窗口崩溃（锁文件还在）：再打开照常出窗口。"""
        first = self.start()
        self.assertTrue(self.wait_window(first.pid, "本机设置"))
        first.kill()
        first.wait(10)
        again = self.start()
        self.assertTrue(self.wait_window(again.pid, "本机设置"), "崩溃后打不开了")
        self.assertIsNone(again.poll())


if __name__ == "__main__":
    unittest.main()
