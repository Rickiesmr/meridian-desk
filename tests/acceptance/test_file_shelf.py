"""验收测试：串流工具条上的文件传输（R-035，specs/001-一体化远控/spec.md；2026-12-11 用户提出）。
控制端把文件放进工具条的“文件传输”面板，被控端发送浮窗里列出来、点了才下载；会话结束两边清空。
“只在会话中、只下载被控端自己点的、名字只留文件名、最多 2 GB”由组网服务把关，这里走真实组网服务验。
"""
import os
import unittest

from driver import Fleet


class FileShelf(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")
        self.office = self.f.computer("办公室电脑", "alice", "win")
        self.s = self.me.connect(self.office).session

    def test_T_R035_1_host_sees_offers(self):
        big = os.urandom(2 * (1 << 20) + 777)
        self.assertEqual(self.me.offer_files([("报价单.pdf", big), ("说明.txt", b"hello")]), "已放上")
        self.assertEqual(self.office.shared_files(), [("报价单.pdf", len(big)), ("说明.txt", 5)])

    def test_T_R035_1_download_each(self):
        big = os.urandom(3 * (1 << 20) + 12345)  # 不是整块：最后一块不满
        self.me.offer_files([("a.bin", big), ("b.txt", b"second")])
        self.assertEqual(self.office.download("b.txt"), "已存进「下载」")
        self.assertEqual(self.office.download("a.bin"), "已存进「下载」")
        self.assertEqual(self.office.downloaded_files(), [("b.txt", b"second"), ("a.bin", big)])

    def test_T_R035_1_path_in_name_stripped(self):
        self.me.offer_files([("..\\..\\Windows/evil.bat", b"x")])
        self.assertEqual(self.office.shared_files(), [("evil.bat", 1)])

    def test_T_R035_1_remove_offer(self):
        self.me.offer_files([("a.txt", b"1"), ("b.txt", b"22")])
        self.me.remove_offer("a.txt")
        self.assertEqual(self.office.shared_files(), [("b.txt", 2)])
        self.assertEqual(self.office.download("a.txt"), "对方已经移除了这个文件")

    def test_T_R035_2_cleared_after_session_ends(self):
        self.me.offer_files([("a.txt", b"1")])
        self.s.disconnect()
        self.assertEqual(self.office.shared_files(), [])
        self.assertEqual(self.office.download("a.txt"), "没有进行中的会话")

    def test_T_R035_2_not_in_session(self):
        third = self.f.computer("客厅电脑", "alice", "win")
        self.me.offer_files([("a.txt", b"1")])
        self.assertEqual(third.shared_files(), [])
        self.assertEqual(third.download("a.txt"), "没有进行中的会话")

    def test_T_R035_2_over_2gb_refused(self):
        self.assertEqual(self.me.offer_files([("大.iso", None)], size=(2 << 30) + 1), "文件太大，一次最多发 2 GB")
        self.assertEqual(self.office.shared_files(), [])

    def test_T_R035_2_no_push_without_request(self):
        self.me.offer_files([("a.txt", b"1")])
        self.assertNotEqual(self.me.push_unrequested("硬塞.exe", b"MZ"), "已发送")
        self.assertEqual(self.office.downloaded_files(), [])


if __name__ == "__main__":
    unittest.main()
