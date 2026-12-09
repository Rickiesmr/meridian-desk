"""第 5 步补的测试（K-04）：会话功能里验收测试没覆盖、但设计里写了规则的情况。
需求：R-007、D-13（specs/001-一体化远控/design.md「剪贴板和显示器（D-13）」，单向门 U-9）。
不是锁定的验收测试，规则改了可以跟着改。
"""
import unittest

from driver import Fleet


def _session(displays=1):
    f = Fleet()
    me = f.computer("书房电脑", "alice", "win")
    mac = f.computer("办公室电脑", "alice", "mac", displays=displays)
    return f, me, mac, me.connect(mac).session


class SessionRules(unittest.TestCase):
    def test_switched_display_survives_quality_change(self):
        """切过显示器之后调画质（断开再开流）：推的还是切过去的那块，不回到主显示器（一致性检查 Q6）。"""
        _, _, _, s = _session(displays=2)
        other = next(d for d in s.displays() if d != s.main_display())
        s.switch_display(other)
        s.set_quality(1280, 720, 30, 8000)
        self.assertEqual(s.frame()["display"], other)

    def test_clipboard_over_1mb_is_truncated_on_char_boundary(self):
        """复制超过 1 MB 的文字：对方收到前 1 MB 以内、不切断汉字（单向门 U-9）。"""
        f, me, mac, _ = _session()
        text = "字" * 400_000  # 1.2 MB
        me.copy(text)
        f.advance(2)
        got = mac.clipboard()
        self.assertTrue(text.startswith(got))
        self.assertLessEqual(len(got.encode("utf-8")), 1 << 20)
        self.assertGreater(len(got.encode("utf-8")), (1 << 20) - 3)

    def test_clipboard_stops_after_session_ends(self):
        """会话结束后不再同步：控制端断开之后复制的文字，对方收不到（只在会话中，design.md）。"""
        f, me, mac, s = _session()
        me.copy("会话中")
        f.advance(2)
        self.assertEqual(mac.clipboard(), "会话中")
        s.disconnect()
        me.copy("断开以后")
        f.advance(2)
        self.assertEqual(mac.clipboard(), "会话中")


if __name__ == "__main__":
    unittest.main()
