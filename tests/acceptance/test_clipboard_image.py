"""补充验收测试：剪贴板同步图片（T-R007-6，2026-12-11 用户：“用控制端的工具截图后，在被控制端里 Ctrl+V 可以粘贴对应的图片”）。

单向门 U-9 由“只文本”放宽到图片：主界面 / 后台模式把剪贴板里的图片压成 PNG 或 JPEG（≤ 1.5 MB，放不下就缩小），
经本机组网服务转给会话另一端写进剪贴板。这里验组网服务这一段：两个方向、超限不转、会话外不转。
压缩和写进系统剪贴板在主界面里（src/app/session/clipboardsync.cpp），实测见 evidence.md。
"""
import unittest

from driver import Fleet

PNG = bytes.fromhex("89504e470d0a1a0a") + b"\x00" * 2000 + b"onedesk-screenshot"


def _session():
    f = Fleet()
    me = f.computer("书房电脑", "alice", "win")
    pc = f.computer("办公室电脑", "alice", "win")
    return f, me, pc, me.connect(pc).session


class ClipboardImage(unittest.TestCase):
    def test_T_R007_6_screenshot_reaches_host(self):
        """控制端截图（剪贴板里是图片）：被控端剪贴板里是同一张图。"""
        f, me, pc, _ = _session()
        self.assertEqual(me.copy_image(PNG), "")
        f.advance(2)
        self.assertEqual(pc.clipboard_image(), PNG)

    def test_T_R007_6_host_screenshot_reaches_controller(self):
        """反方向：被控端截的图，控制端也能粘贴。"""
        f, me, pc, _ = _session()
        self.assertEqual(pc.copy_image(PNG), "")
        f.advance(2)
        self.assertEqual(me.clipboard_image(), PNG)

    def test_T_R007_6_over_limit_not_sent(self):
        """主界面没按规矩压到 1.5 MB 以内：组网服务回 TOO_LARGE，对方剪贴板不动。"""
        f, me, pc, _ = _session()
        self.assertEqual(me.copy_image(b"\x89PNG" + b"\x01" * (1536 * 1024)), "TOO_LARGE")
        f.advance(2)
        self.assertEqual(pc.clipboard_image(), b"")

    def test_T_R007_6_not_after_session(self):
        """会话结束后截的图不同步。"""
        f, me, pc, s = _session()
        s.disconnect()
        self.assertEqual(me.copy_image(PNG), "NOT_IN_SESSION")
        f.advance(2)
        self.assertEqual(pc.clipboard_image(), b"")


if __name__ == "__main__":
    unittest.main()
