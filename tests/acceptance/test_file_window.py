"""验收测试：文件传输窗口（R-047，specs/001-一体化远控/spec.md；2026-12-26 用户：“发送文件不要了，换成 uu 远程这样，
专门做一个文件传输窗口”）。走两台真实组网服务，这里扮演控制端主界面和被控端后台模式：
后台模式领到操作、回了结果，控制端拿得到；会话结束就做不了；没被控的电脑谁也碰不到。
真读写文件由 tools/dev/filestore_test.py（规则）和 tools/dev/files_e2e.py（真程序）验。
"""
import base64
import os
import threading
import unittest

from driver import Fleet
from live import IPC, poll


class FileWindow(unittest.TestCase):
    def setUp(self):
        self.f = Fleet()
        self.me = self.f.computer("书房电脑", "alice", "win")
        self.office = self.f.computer("办公室电脑", "alice", "win")
        self.s = self.me.connect(self.office).session
        self.calls, self.disk = [], {}
        self.serve(self.office)

    def serve(self, pc):
        """扮演 pc 的后台模式：文件放在内存里。"""
        node = pc.live
        ready = threading.Event()

        def on_call(c):
            self.calls.append(c)
            r = {"call_id": c.get("call_id", "")}
            if "list" in c:
                r["entries"] = [{"name": n, "path": "D:/" + n, "kind": "file", "size": len(d)} for n, d in self.disk.items()]
            elif "read" in c:
                q = c["read"]
                off, d = int(q.get("offset", 0)), self.disk.get(q["path"][3:], b"")
                r |= {"data": base64.b64encode(d[off:off + q["length"]]).decode(), "size": len(d)}
            elif "write" in c:
                q = c["write"]
                off, d = int(q.get("offset", 0)), base64.b64decode(q["data"])
                buf = self.disk.setdefault("新文件", bytearray())
                buf[off:off + len(d)] = d
            if not c.get("session_ended"):
                threading.Thread(target=node.proxy.call, args=(node.ipc, IPC + "AnswerFileCall", r), daemon=True).start()

        node.proxy.watch(node.ipc, IPC + "ServeFileCalls", {}, on_call)
        poll(ready.is_set, 0.5)  # 订阅没有回音，给它一点时间

    def do(self, op: dict, pc=None, rid=None) -> dict:
        node = (pc or self.me).live
        return node.proxy.call(node.ipc, IPC + "DoFile", {"request_id": rid or self.rid(), **op}, timeout=40)

    def rid(self) -> str:
        return self.s._attempt._rid

    def test_T_R047_1_list_read_write(self):
        big = os.urandom((1 << 20) + 321)
        self.disk = {"报价单.pdf": big}
        got = self.do({"list": {"path": "D:/"}})
        self.assertEqual([(e["name"], int(e["size"])) for e in got["entries"]], [("报价单.pdf", len(big))])
        parts = [self.do({"read": {"path": "D:/报价单.pdf", "offset": o, "length": 1 << 19}}) for o in range(0, len(big), 1 << 19)]
        self.assertEqual(b"".join(base64.b64decode(p["data"]) for p in parts), big)
        self.assertEqual(self.do({"write": {"transfer_id": "t", "offset": 0, "data": base64.b64encode(big[:1 << 20]).decode()}}).get("code", ""), "")
        self.assertEqual(bytes(self.disk["新文件"]), big[:1 << 20])

    def test_T_R047_1_after_session_ends(self):
        rid = self.rid()
        self.s.disconnect()
        self.assertTrue(poll(lambda: any(c.get("session_ended") for c in self.calls), 10), "后台模式要收到会话结束，好删半截文件")
        self.assertEqual(self.do({"list": {}}, rid=rid)["code"], "NOT_IN_SESSION")

    def test_T_R047_1_only_the_controller(self):
        third = self.f.computer("客厅电脑", "alice", "win")
        self.assertEqual(self.do({"list": {}}, pc=third)["code"], "NOT_IN_SESSION")
        self.assertEqual(self.do({"list": {}}, pc=self.office)["code"], "NOT_IN_SESSION")  # 被控端反过来看不了控制端
        self.assertEqual(self.calls, [])


if __name__ == "__main__":
    unittest.main()
