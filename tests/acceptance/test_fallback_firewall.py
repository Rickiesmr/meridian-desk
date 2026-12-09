"""补充验收（K-08 实现时加，不在 spec.md 测试计划里）：兜底远程桌面端口只放行本人其他电脑，规则跟着组网和开关变。
需求：R-010 安全基线、R-006 第 6 条、单向门 U-5（design.md 威胁表“兜底远程桌面端口”一行）。
T-R010-1 只看本人能连，T-R006-9 只看界面回“无权操作”；被分享人也在组网里，能直接对 3389 发连接，
所以这里另外看端口本身：被分享人连不到，本人后加的电脑连得到，关了兜底谁都连不到。
"""
import unittest

from driver import Fleet


def can_reach(f, target, source):
    """source 这台电脑从组网地址能不能连到 target 的兜底端口（按 target 回报的防火墙规则）。"""
    port = 5900 if target.os == "mac" else 3389
    return f._net.reachable(target.live.node, port, source.live.node.addr)


class FallbackFirewall(unittest.TestCase):
    def test_only_own_computers_reach_fallback_port(self):
        f = Fleet()
        x = f.computer("妈妈的电脑", "alice", "win")
        bob = f.computer("bob 的电脑", "bob", "win")
        x.share_to("bob")
        f.accept_share(x, "bob")
        x.enable_fallback(True)
        self.assertFalse(can_reach(f, x, bob), "被分享人不该连到兜底端口")

        later = f.computer("alice 新买的电脑", "alice", "win")  # 开兜底之后才加进组网
        f._settle()
        self.assertTrue(can_reach(f, x, later), "本人后加的电脑应随组网状态放行")
        self.assertFalse(can_reach(f, x, bob), "规则里有了本人的电脑，被分享人仍然连不到")
        self.assertEqual(later.fallback_connect(x), "已连上")

        x.enable_fallback(False)
        self.assertFalse(can_reach(f, x, later), "关了兜底谁都连不到")
        self.assertIn("未开启", later.fallback_connect(x))


if __name__ == "__main__":
    unittest.main()
