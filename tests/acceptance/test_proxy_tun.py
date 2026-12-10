"""验收测试：本机开着代理软件的虚拟网卡（TUN）时提醒（R-030，specs/001-一体化远控/spec.md；2026-12-11 用户问
Clash Verge 虚拟网卡模式下的网络问题）。虚拟网卡接管全部流量后，组网打洞的包被送进代理，连接只能走中继或连不上；
软件不改别人的配置，只认出来、提醒、给出绕开的设置。驱动给电脑设“开着的网卡”，看主界面拿到的网卡名。
"""
import unittest

from driver import Fleet


class ProxyTun(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")

    def test_T_R030_1_clash_tun_shown_then_cleared(self):
        self.me.set_adapters(["以太网", "Meridian Desk", "Mihomo"])
        self.assertEqual(self.me.proxy_tun_notice(), "Mihomo")
        self.me.set_adapters(["以太网", "Meridian Desk"])
        self.assertEqual(self.me.proxy_tun_notice(), "")

    def test_T_R030_1_other_proxy_tools(self):
        for name in ("Meta", "Clash", "sing-box", "singbox_tun", "xray_tun", "nekoray-tun", "HiddifyTunnel"):
            with self.subTest(name=name):
                self.me.set_adapters(["WLAN", name])
                self.assertEqual(self.me.proxy_tun_notice(), name)
                self.me.set_adapters(["WLAN"])
                self.assertEqual(self.me.proxy_tun_notice(), "")

    def test_T_R030_1_ordinary_adapters_not_flagged(self):
        self.me.set_adapters(["以太网", "WLAN", "Tailscale", "Meridian Desk", "vEthernet (WSL)", "utun3", "Metadata Adapter"])
        self.assertEqual(self.me.proxy_tun_notice(), "")


if __name__ == "__main__":
    unittest.main()
