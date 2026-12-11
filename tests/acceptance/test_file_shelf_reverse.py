"""验收测试：文件传输的反方向（R-035 补充，specs/001-一体化远控/spec.md；2026-12-11 用户：
“被控制端无法将资料放到文件传输上面”“被控制端如何拿到资料”）。
在被控端上复制的文件（控制者在远程画面里 Ctrl+C）由后台模式放上，控制端面板“从对方拿文件”里列出，点了下载才发、存进「下载」。
“只在会话中、只给被控端自己放上的、会话结束清空”由组网服务把关，这里走真实组网服务验。
"""
import os
import unittest

from driver import Fleet


class FileShelfReverse(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")
        self.office = self.f.computer("办公室电脑", "alice", "win")
        self.s = self.me.connect(self.office).session

    def test_T_R035_4_copied_files_listed(self):
        big = os.urandom(2 * (1 << 20) + 99)
        self.assertEqual(self.office.copy_files([("合同.pdf", big), ("照片.jpg", b"jpg")]), "已放上")
        self.assertEqual(self.me.peer_files(), [("合同.pdf", len(big)), ("照片.jpg", 3)])

    def test_T_R035_4_fetch(self):
        big = os.urandom(3 * (1 << 20) + 4321)  # 多块，最后一块不满
        self.office.copy_files([("合同.pdf", big), ("照片.jpg", b"jpg")])
        self.assertEqual(self.me.fetch("照片.jpg"), "已存进「下载」")
        self.assertEqual(self.me.fetch("合同.pdf"), "已存进「下载」")
        self.assertEqual(self.me.received_files(), [("照片.jpg", b"jpg"), ("合同.pdf", big)])

    def test_T_R035_4_path_in_name_stripped(self):
        self.office.copy_files([("C:\\Users\\a\\..\\秘密.txt", b"x")])
        self.assertEqual(self.me.peer_files(), [("秘密.txt", 1)])

    def test_T_R035_5_only_offered_files(self):
        self.office.copy_files([("a.txt", b"1")])
        self.assertEqual(self.me.fetch("没放上的.txt"), "对方已经移除了这个文件")
        self.assertEqual(self.me.received_files(), [])

    def test_T_R035_5_cleared_after_session_ends(self):
        self.office.copy_files([("a.txt", b"1")])
        self.s.disconnect()
        self.me.connect(self.office)
        self.assertEqual(self.me.peer_files(), [])
        self.assertEqual(self.me.fetch("a.txt"), "对方已经移除了这个文件")

    def test_T_R035_5_not_in_session(self):
        third = self.f.computer("客厅电脑", "alice", "win")
        self.office.copy_files([("a.txt", b"1")])
        self.assertEqual(third.peer_files(), [])
        self.assertEqual(third.fetch("a.txt"), "没有进行中的会话")


if __name__ == "__main__":
    unittest.main()
