"""验收测试：被控时拖文件发给控制端（R-031，specs/001-一体化远控/spec.md；2026-12-11 用户提出）。
被控端的后台模式把拖进发送浮窗的文件按块经两边的组网服务发给发起这次会话的控制端主界面；
“只在会话中、只往控制端发、名字只留文件名、最多 2 GB”由组网服务把关，这里走真实组网服务验。
"""
import os
import unittest

from driver import Fleet


class SendFile(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")
        self.office = self.f.computer("办公室电脑", "alice", "win")
        self.s = self.me.connect(self.office).session

    def test_T_R031_1_file_arrives_whole(self):
        data = os.urandom(3 * (1 << 20) + 12345)  # 不是整块：最后一块不满
        self.assertEqual(self.office.drag_send("报价单.pdf", data), "已发送")
        self.assertEqual(self.me.received_files(), [("报价单.pdf", data)])

    def test_T_R031_1_two_files_in_order(self):
        self.assertEqual(self.office.drag_send("a.txt", b"first"), "已发送")
        self.assertEqual(self.office.drag_send("b.txt", b"second"), "已发送")
        self.assertEqual(self.me.received_files(), [("a.txt", b"first"), ("b.txt", b"second")])

    def test_T_R031_1_path_in_name_stripped(self):
        self.assertEqual(self.office.drag_send("..\\..\\Windows/evil.bat", b"x"), "已发送")
        self.assertEqual([n for n, _ in self.me.received_files()], ["evil.bat"])

    def test_T_R031_2_after_session_ends(self):
        self.s.disconnect()
        self.assertEqual(self.office.drag_send("晚了.txt", b"late"), "没有进行中的会话")
        self.assertEqual(self.me.received_files(), [])

    def test_T_R031_2_not_in_session(self):
        third = self.f.computer("客厅电脑", "alice", "win")
        self.assertEqual(third.drag_send("没人要.txt", b"x"), "没有进行中的会话")
        self.assertEqual(self.me.received_files(), [])

    def test_T_R031_2_over_2gb_refused(self):
        self.assertEqual(self.office.drag_send("大.iso", size=(2 << 30) + 1), "文件太大，一次最多发 2 GB")
        self.assertEqual(self.me.received_files(), [])


if __name__ == "__main__":
    unittest.main()
