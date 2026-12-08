"""验收测试：跨人分享与首次允许（R-006 补充说明 6 条，含并发）。
场景：X 是 alice 的电脑，alice 把 X 分享给 bob（specs/001-一体化远控/spec.md）。
T-R006-7 是同一线程里先后发出的两个请求，验证排队规则；真正同时到达的竞态在第 4 步状态机验证里做。
"""
import unittest

from driver import Fleet

PROMPT = "{} 想控制这台电脑"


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


class Share(unittest.TestCase):
    def test_T_R006_1_share_appears_after_accept(self):
        """第 1 条：分享后对方接受之前 X 不出现；接受后出现在 bob 的“分享给我的”组。"""
        f = Fleet()
        x = f.computer("妈妈的电脑", "alice", "win")
        bob = f.computer("bob 的电脑", "bob", "win")
        x.share_to("bob")
        self.assertNotIn("妈妈的电脑", [r.name for r in bob.device_list()])
        f.accept_share(x, "bob")
        rows = [r for r in bob.device_list() if r.group == "分享给我的"]
        self.assertEqual([r.name for r in rows], ["妈妈的电脑"])

    def test_T_R006_2_first_connect_needs_allow(self):
        """第 2 条：bob 第一次连，X 上弹“bob 想控制这台电脑”，bob 看到等待；点允许后连上。"""
        _, x, _, o = shared_setup()
        a = o["bob"].connect(x)
        self.assertFalse(a.connected)
        self.assertEqual(x.allow_prompts(), [PROMPT.format("bob")])
        x.answer_prompt("bob", "允许")
        self.assertTrue(a.connected)
        self.assertIsNotNone(a.session)
        self.assertIn("bob", x.banner())

    def test_T_R006_3_timeout_auto_rejects(self):
        """第 2 条：59 秒弹窗还在；60 秒没人点自动拒绝，bob 看到“无人响应”，可以立刻再发。"""
        f, x, _, o = shared_setup()
        a = o["bob"].connect(x)
        f.advance(59)
        self.assertEqual(x.allow_prompts(), [PROMPT.format("bob")])
        f.advance(1)
        self.assertFalse(a.connected)
        self.assertEqual(a.message, "无人响应")
        self.assertEqual(x.allow_prompts(), [])
        o["bob"].connect(x)
        self.assertEqual(x.allow_prompts(), [PROMPT.format("bob")])

    def test_T_R006_4_reject_message(self):
        """第 2 条：X 前的人点“拒绝”，bob 看到“对方拒绝”。"""
        _, x, _, o = shared_setup()
        a = o["bob"].connect(x)
        x.answer_prompt("bob", "拒绝")
        self.assertFalse(a.connected)
        self.assertEqual(a.message, "对方拒绝")

    def test_T_R006_5_always_allow_only_for_that_person(self):
        """第 3 条：勾选“总是允许此人”后 bob 以后连接不再弹窗；carol 仍要弹窗。"""
        _, x, _, o = shared_setup("bob", "carol")
        first = o["bob"].connect(x)
        x.answer_prompt("bob", "允许", always=True)
        first.session.disconnect()
        again = o["bob"].connect(x)
        self.assertTrue(again.connected)
        self.assertEqual(x.allow_prompts(), [])
        self.assertIn("bob", x.always_allowed())
        again.session.disconnect()
        o["carol"].connect(x)
        self.assertEqual(x.allow_prompts(), [PROMPT.format("carol")])

    def test_T_R006_6_single_session_no_preemption(self):
        """第 4 条：X 被 bob 控制时，alice 本人点 X 看到“正在被 bob 控制”，不抢占。"""
        _, x, alice_mac, o = shared_setup()
        o["bob"].connect(x)
        x.answer_prompt("bob", "允许")
        a = alice_mac.connect(x)
        self.assertFalse(a.connected)
        self.assertEqual(a.message, "正在被 bob 控制")
        self.assertIn("bob", x.banner())

    def test_T_R006_7_two_first_requests_queue(self):
        """第 4 条：两人先后第一次请求，弹窗按先后排队；允许 bob 后 carol 的请求结束，看到“正在被 bob 控制”。"""
        _, x, _, o = shared_setup("bob", "carol")
        a_bob = o["bob"].connect(x)
        a_carol = o["carol"].connect(x)
        self.assertEqual(x.allow_prompts(), [PROMPT.format("bob"), PROMPT.format("carol")])
        x.answer_prompt("bob", "允许")
        self.assertTrue(a_bob.connected)
        self.assertFalse(a_carol.connected)
        self.assertEqual(a_carol.message, "正在被 bob 控制")
        self.assertEqual(x.allow_prompts(), [])

    def test_T_R006_8_revoke_within_10s(self):
        """第 5 条：收回分享后 10 秒内 X 从 bob 列表消失、会话断开、“总是允许”清除；重新分享后再连又要允许。"""
        f, x, _, o = shared_setup()
        a = o["bob"].connect(x)
        x.answer_prompt("bob", "允许", always=True)
        s = a.session
        x.revoke_share("bob")
        f.advance(10)
        self.assertNotIn("妈妈的电脑", [r.name for r in o["bob"].device_list()])
        self.assertTrue(s.state().startswith("已断开"))
        self.assertNotIn("bob", x.always_allowed())
        x.share_to("bob")
        f.accept_share(x, "bob")
        o["bob"].connect(x)
        self.assertEqual(x.allow_prompts(), [PROMPT.format("bob")])

    def test_T_R006_9_recipient_limits(self):
        """第 6 条：bob 不能远程重启 X 的服务、不能用兜底远程桌面、看不到 alice 的其他电脑。"""
        _, x, _, o = shared_setup()
        x.enable_fallback(True)
        self.assertEqual(o["bob"].remote_restart(x), "无权操作")
        self.assertEqual(o["bob"].fallback_connect(x), "无权操作")
        self.assertNotIn("alice 的笔记本", [r.name for r in o["bob"].device_list()])


if __name__ == "__main__":
    unittest.main()
