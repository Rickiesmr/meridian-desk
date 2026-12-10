"""第 5 步补的测试（K-10）：掉线和过期提醒里验收测试没覆盖、但设计里写了规则的情况。
需求：R-013（specs/001-一体化远控/design.md「发现与设备列表」最后两句、「K-10 设计补充」）。
不是锁定的验收测试，规则改了可以跟着改。
"""
import unittest

from driver import Fleet


def _offline(notices, name):
    return [n for n in notices if name in n.text and "离线" in n.text]


def _expiry(notices):
    return [n for n in notices if "过期" in n.text]


class OfflineRules(unittest.TestCase):
    def test_back_within_10_minutes_no_notice(self):
        """断网 5 分钟又回来（换网络、短暂睡眠）：不算掉线，之后再过多久也不提醒。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        f.change_network(mac, outage_seconds=300)
        f.advance(301)
        f.advance(600)
        self.assertFalse(_offline(me.notices(), "办公室电脑"))

    def test_notified_once_per_offline(self):
        """同一次离线只提醒一次（之后组网状态再变、重新判断也不再弹）；回来后再掉线、再满 10 分钟，再提醒一次。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        f.change_network(mac, outage_seconds=700)
        f.advance(601)
        f.block_direct(me)
        self.assertEqual(len(_offline(me.notices(), "办公室电脑")), 1)
        f.advance(600)
        self.assertEqual(len(_offline(me.notices(), "办公室电脑")), 1)
        f.go_offline(mac)
        f.advance(601)
        self.assertEqual(len(_offline(me.notices(), "办公室电脑")), 2)

    def test_shared_to_me_computer_offline_no_notice(self):
        """分享给我的电脑掉线不提醒：只看“我的电脑”（同一个组网账号），别人的电脑开没开机是别人的事。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        bobs = f.computer("bob 的电脑", "bob", "win")
        bobs.share_to("alice")
        f.accept_share(bobs, "alice")
        f.go_offline(bobs)
        f.advance(601)
        self.assertFalse(_offline(me.notices(), "bob 的电脑"))

    def test_offline_computer_itself_gets_nothing(self):
        """掉线的那台自己不弹（它连不上组网，也没人可报）；其他我的电脑各弹一次。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        old = f.computer("客厅电脑", "alice", "win")
        f.go_offline(mac)
        f.advance(601)
        self.assertEqual(len(_offline(me.notices(), "办公室电脑")), 1)
        self.assertEqual(len(_offline(old.notices(), "办公室电脑")), 1)
        self.assertFalse(mac.notices())


class ExpiryRules(unittest.TestCase):
    def test_expiry_disabled_no_notice(self):
        """在 Tailscale 后台关了过期（没有过期时间）：永远不提醒。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        f.advance(3600)
        self.assertFalse(_expiry(me.notices()))

    def test_crossing_14_days_over_time(self):
        """还剩 20 天时不提醒；时间走过 6 天、进入 14 天内时自己提醒（不用等组网状态再变），只提醒一次。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        f.set_key_expiry(me, 20)
        f.advance(5 * 86400)
        self.assertFalse(_expiry(me.notices()))
        f.advance(86400 + 1)
        hits = _expiry(me.notices())
        self.assertEqual(len(hits), 1)
        self.assertIn("14 天后过期", hits[0].text)
        f.advance(86400)
        self.assertEqual(len(_expiry(me.notices())), 1)

    def test_new_expiry_notifies_again(self):
        """续了登录又快到期（过期时间换了）：再提醒一次；只是我的另一台电脑快过期，这台不弹。"""
        f = Fleet()
        me = f.computer("书房电脑", "alice", "win")
        mac = f.computer("办公室电脑", "alice", "mac")
        f.set_key_expiry(me, 10)
        f.set_key_expiry(me, 12)
        self.assertEqual(len(_expiry(me.notices())), 2)
        f.set_key_expiry(mac, 3)
        self.assertEqual(len(_expiry(me.notices())), 2)
        self.assertIn("3 天后过期", _expiry(mac.notices())[0].text)


if __name__ == "__main__":
    unittest.main()
