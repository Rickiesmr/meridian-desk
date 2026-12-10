"""补充验收测试：分享与允许的细则（R-006、单向门 U-7 / U-10，K-06；design.md「K-06 设计补充」）。
锁定的 test_share.py 验 R-006 的 6 条；这里补分享管理页（总是允许开关、连接记录）、被控期间的限制（跳板、危险操作）、
收回分享的确认（网络图一时不全不误删），以及 T-C4-1 的被分享人版本（test_concurrency.py 说 K-06 接上分享后补）。
场景同 test_share.py：X 是 alice 的电脑“妈妈的电脑”，alice 把 X 分享给 bob。
"""
import unittest

from driver import Fleet

PROMPT = "{} 想控制这台电脑"
IN_SESSION = "正在被控制，结束后再改"


def shared_setup(*people):
    f = Fleet()
    x = f.computer("妈妈的电脑", "alice", "win")
    alice_mac = f.computer("alice 的笔记本", "alice", "mac")
    others = {}
    for who in people or ("bob",):
        others[who] = f.computer(f"{who} 的电脑", who, "win")
        x.share_to(who)
        f.accept_share(x, who)
    return f, x, alice_mac, others


class Jump(unittest.TestCase):
    def test_recipient_in_control_cannot_use_x_as_jump(self):
        """bob 控制 X 时，X 上的一体远控只列本机，远程重启、兜底主人的其他电脑、打开兜底都回“正在被控制”；bob 断开后恢复。"""
        _, x, alice_mac, o = shared_setup()
        alice_mac.enable_fallback(True)
        a = o["bob"].connect(x)
        x.answer_prompt("bob", "允许")
        self.assertTrue(a.connected)
        self.assertEqual([r.name for r in x.device_list()], ["妈妈的电脑"])
        self.assertEqual(x.remote_restart(alice_mac), IN_SESSION)
        self.assertEqual(x.fallback_connect(alice_mac), IN_SESSION)
        self.assertEqual(x.try_enable_fallback(), IN_SESSION)
        a.session.disconnect()
        self.assertIn("alice 的笔记本", [r.name for r in x.device_list()])
        self.assertEqual(x.remote_restart(alice_mac), "已重启")

    def test_owner_in_control_keeps_list_but_not_dangerous_settings(self):
        """alice 用自己的笔记本控制 X：列表照常（本人不算跳板）；但打开兜底这类危险设置照样要等会话结束（U-7）。"""
        _, x, alice_mac, _ = shared_setup()
        s = alice_mac.connect(x).session
        self.assertIn("alice 的笔记本", [r.name for r in x.device_list()])
        self.assertEqual(x.try_enable_fallback(), IN_SESSION)
        s.disconnect()
        self.assertEqual(x.try_enable_fallback(), "")


class SharePage(unittest.TestCase):
    def test_always_toggle_on_share_page(self):
        """分享管理页列出 bob；打开“总是允许”后 bob 连接不弹窗，关掉后再连又要弹窗。"""
        _, x, _, o = shared_setup()
        self.assertEqual(x.shares(), [{"who": "bob", "always": False}])
        self.assertEqual(x.set_always_allow("bob", True), "")
        self.assertEqual(x.shares(), [{"who": "bob", "always": True}])
        a = o["bob"].connect(x)
        self.assertTrue(a.connected)
        self.assertEqual(x.allow_prompts(), [])
        a.session.disconnect()
        self.assertEqual(x.set_always_allow("bob", False), "")
        self.assertNotIn("bob", x.always_allowed())
        o["bob"].connect(x)
        self.assertEqual(x.allow_prompts(), [PROMPT.format("bob")])

    def test_turning_always_on_while_prompt_shows_lets_him_in(self):
        """bob 的弹窗正显示着，主人在分享管理里打开他的“总是允许”：等于点了允许，bob 连上，弹窗收起。"""
        _, x, _, o = shared_setup()
        a = o["bob"].connect(x)
        self.assertEqual(x.allow_prompts(), [PROMPT.format("bob")])
        self.assertEqual(x.set_always_allow("bob", True), "")
        self.assertTrue(a.connected)
        self.assertEqual(x.allow_prompts(), [])
        self.assertIn("bob", x.banner())

    def test_cannot_always_allow_someone_not_shared(self):
        """没分享给 carol，不能对她打开“总是允许”（防止给不相干的账号开后门）。"""
        f, x, _, _ = shared_setup()
        f.computer("carol 的电脑", "carol", "win")
        self.assertEqual(x.set_always_allow("carol", True), "这台电脑没分享给这个人，不能对他打开“总是允许”")
        self.assertEqual(x.always_allowed(), [])

    def test_history_records_sessions_only(self):
        """连接记录：bob 连了 30 秒、alice 本人连过，新的在前；被拒的 carol 不记。"""
        f, x, alice_mac, o = shared_setup("bob", "carol")
        c = o["carol"].connect(x)
        x.answer_prompt("carol", "拒绝")
        self.assertFalse(c.connected)
        a = o["bob"].connect(x)
        x.answer_prompt("bob", "允许")
        f.advance(30)
        a.session.disconnect()
        alice_mac.connect(x).session.disconnect()
        rows = x.connection_history()
        self.assertEqual([r["who"] for r in rows], ["alice", "bob"])
        self.assertEqual(rows[1], {"who": "bob", "from": "bob 的电脑", "seconds": 30, "how": "你点了允许"})
        self.assertEqual(rows[0]["how"], "本人的电脑")


class Revoke(unittest.TestCase):
    def test_brief_disappearance_keeps_always(self):
        """bob 的节点一时看不见、5 秒内又回来（组网重连、网络图一时不全）：不当成收回，“总是允许”还在。"""
        f, x, _, o = shared_setup()
        x.set_always_allow("bob", True)
        x.revoke_share("bob")
        f.advance(3)
        x.share_to("bob")
        f.accept_share(x, "bob")
        f.advance(10)
        self.assertIn("bob", x.always_allowed())
        self.assertTrue(o["bob"].connect(x).connected)

    def test_revoke_drops_waiting_prompt(self):
        """bob 的弹窗还在等人点时收回分享：10 秒内弹窗收起，不再等满 60 秒。"""
        f, x, _, o = shared_setup()
        o["bob"].connect(x)
        self.assertEqual(x.allow_prompts(), [PROMPT.format("bob")])
        x.revoke_share("bob")
        f.advance(10)
        self.assertEqual(x.allow_prompts(), [])


class ConcurrencyRecipient(unittest.TestCase):
    def test_T_C4_1_recipient_version(self):
        """T-C4-1 的被分享人版本：bob 控制时电脑前点断开，推流进程的“已踢掉”迟到；这期间 alice 本人来请求回“正在被 bob 控制”，
        提示条不收；回报到了才放 alice，推流进程里最多一路画面。"""
        f, x, alice_mac, o = shared_setup()
        o["bob"].connect(x)
        x.answer_prompt("bob", "允许")
        self.assertEqual(x.streams(), ["bob 的电脑"])
        x.hold_kicked()
        x.press_banner_disconnect()
        a = alice_mac.connect(x)
        self.assertFalse(a.connected)
        self.assertEqual(a.message, "正在被 bob 控制")
        self.assertIsNotNone(x.banner())
        self.assertLessEqual(len(x.streams()), 1)
        x.hold_kicked(False)
        f.advance(0)
        self.assertIsNone(x.banner())
        b = alice_mac.connect(x)
        self.assertTrue(b.connected)
        self.assertEqual(x.streams(), ["alice 的笔记本"])


if __name__ == "__main__":
    unittest.main()
