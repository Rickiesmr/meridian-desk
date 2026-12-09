"""假的 Mac 屏幕共享服务端：在没有 Mac 的开发机上试内置 VNC 查看器（R-010、D-12，K-08b）。

只做查看器用得到的那部分 RFB 3.8：
- 安全类型只给 30（Apple 远程桌面认证）：DH 交换后用 MD5(共享密钥) 做 AES-128-ECB 的钥匙，解出 64 字节账号 + 64 字节密码，和真 Mac 一样；
  账号密码不对回 SecurityResult=1 和原因（真 Mac 也是这样，查看器据此说“账号或密码不对”）。
- 画面是一张固定的“桌面”（灰菜单栏、蓝桌面、白窗口），右上角的方块每秒变一次色，用来看增量更新；只发 Raw 编码，按客户端设的像素格式（32 位真彩）编码。
- 收到的键盘、鼠标事件按行打印 JSON 到标准输出（{"key": 键码, "down": true} / {"pointer": [x, y], "buttons": 掩码}），冒烟测试据此断言。

用法：python tools/dev/fake_vnc.py --port 5901 --user rickie --password 'mac 密码'
"""
import argparse
import hashlib
import json
import os
import socket
import struct
import sys
import threading
import time

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

# RFC 2409 第 2 组（1024 位）素数，生成元 2：macOS 屏幕共享的 ARD 认证用的就是 128 字节的模数
PRIME = int(
    "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74020BBEA63B139B22514A08798E3404DD"
    "EF9519B3CD3A431B302B0A6DF25F14374FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
    "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE65381FFFFFFFFFFFFFFFF", 16)
KEYLEN = 128

W, H = 1440, 900


def desktop(tick: int):
    """返回 (x, y, w, h, (r, g, b)) 的矩形列表，后面的盖前面的。"""
    blink = [(255, 95, 87), (254, 188, 46), (40, 200, 64)][tick % 3]
    return [
        (0, 0, W, H, (38, 92, 168)),           # 桌面
        (0, 0, W, 28, (236, 236, 236)),         # 菜单栏
        (360, 200, 720, 460, (250, 250, 250)),  # 窗口
        (360, 200, 720, 36, (225, 225, 225)),   # 窗口标题栏
        (376, 212, 12, 12, (255, 95, 87)),
        (396, 212, 12, 12, (254, 188, 46)),
        (416, 212, 12, 12, (40, 200, 64)),
        (W - 60, 6, 48, 16, blink),             # 每秒变色的方块
    ]


def recv_exact(s: socket.socket, n: int) -> bytes:
    b = b""
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c:
            raise ConnectionError("对方断开")
        b += c
    return b


def emit(obj):
    print(json.dumps(obj, ensure_ascii=False), flush=True)


class Conn:
    def __init__(self, s: socket.socket, args):
        self.s, self.args = s, args
        self.lock = threading.Lock()
        # 默认像素格式：32 位、小端、红 16 绿 8 蓝 0（客户端多半会再发 SetPixelFormat）
        self.fmt = dict(bpp=32, big=0, rmax=255, gmax=255, bmax=255, rs=16, gs=8, bs=0)
        self.pending = None  # 增量请求等下一次变化
        self.tick = 0

    def pixel(self, rgb) -> bytes:
        f = self.fmt
        v = ((rgb[0] * f["rmax"] // 255) << f["rs"]) | ((rgb[1] * f["gmax"] // 255) << f["gs"]) | ((rgb[2] * f["bmax"] // 255) << f["bs"])
        return v.to_bytes(f["bpp"] // 8, "big" if f["big"] else "little")

    def raw_rect(self, x, y, w, h) -> bytes:
        bpp = self.fmt["bpp"] // 8
        buf = bytearray(self.pixel((0, 0, 0)) * (w * h))
        for rx, ry, rw, rh, rgb in desktop(self.tick):
            x0, y0, x1, y1 = max(rx, x), max(ry, y), min(rx + rw, x + w), min(ry + rh, y + h)
            if x0 >= x1 or y0 >= y1:
                continue
            row = self.pixel(rgb) * (x1 - x0)
            for yy in range(y0, y1):
                o = ((yy - y) * w + (x0 - x)) * bpp
                buf[o:o + len(row)] = row
        return struct.pack(">HHHHi", x, y, w, h, 0) + bytes(buf)

    def send_update(self, rects):
        with self.lock:
            self.s.sendall(struct.pack(">BxH", 0, len(rects)) + b"".join(self.raw_rect(*r) for r in rects))

    def handshake(self) -> bool:
        s = self.s
        s.sendall(b"RFB 003.008\n")
        recv_exact(s, 12)
        s.sendall(bytes([1, 30]))  # 只给 Apple 远程桌面认证
        if recv_exact(s, 1)[0] != 30:
            return False
        priv = int.from_bytes(os.urandom(32), "big")
        pub = pow(2, priv, PRIME)
        s.sendall(struct.pack(">HH", 2, KEYLEN) + PRIME.to_bytes(KEYLEN, "big") + pub.to_bytes(KEYLEN, "big"))
        cipher = recv_exact(s, 128)
        peer = int.from_bytes(recv_exact(s, KEYLEN), "big")
        key = hashlib.md5(pow(peer, priv, PRIME).to_bytes(KEYLEN, "big")).digest()
        d = Cipher(algorithms.AES(key), modes.ECB()).decryptor()
        plain = d.update(cipher) + d.finalize()
        user = plain[:64].split(b"\0", 1)[0].decode("utf-8", "replace")
        pw = plain[64:].split(b"\0", 1)[0].decode("utf-8", "replace")
        ok = user == self.args.user and pw == self.args.password
        emit({"auth": "ok" if ok else "failed", "user": user})
        if not ok:
            reason = "Authentication failed".encode()
            s.sendall(struct.pack(">II", 1, len(reason)) + reason)
            return False
        s.sendall(struct.pack(">I", 0))
        recv_exact(s, 1)  # ClientInit（共享标志）
        name = self.args.name.encode("utf-8")
        f = self.fmt
        s.sendall(struct.pack(">HHBBBBHHHBBB3xI", W, H, 32, 24, f["big"], 1, 255, 255, 255, 16, 8, 0, len(name)) + name)
        return True

    def ticker(self):
        while True:
            time.sleep(1)
            self.tick += 1
            req, self.pending = self.pending, None
            if req is not None:
                try:
                    self.send_update([(W - 60, 6, 48, 16)])
                except OSError:
                    return

    def serve(self):
        if not self.handshake():
            return
        threading.Thread(target=self.ticker, daemon=True).start()
        s = self.s
        while True:
            t = recv_exact(s, 1)[0]
            if t == 0:  # SetPixelFormat
                b = recv_exact(s, 19)
                bpp, _depth, big, _tc, rmax, gmax, bmax, rs, gs, bs = struct.unpack(">3xBBBBHHHBBB3x", b)
                self.fmt = dict(bpp=bpp, big=big, rmax=rmax, gmax=gmax, bmax=bmax, rs=rs, gs=gs, bs=bs)
            elif t == 2:  # SetEncodings
                (n,) = struct.unpack(">xH", recv_exact(s, 3))
                emit({"encodings": list(struct.unpack(f">{n}i", recv_exact(s, 4 * n)))})
            elif t == 3:  # FramebufferUpdateRequest
                inc, x, y, w, h = struct.unpack(">BHHHH", recv_exact(s, 9))
                if inc:
                    self.pending = (x, y, w, h)
                else:
                    self.send_update([(0, 0, W, H)])
            elif t == 4:  # KeyEvent
                down, key = struct.unpack(">B2xI", recv_exact(s, 7))
                emit({"key": key, "down": bool(down)})
            elif t == 5:  # PointerEvent
                mask, x, y = struct.unpack(">BHH", recv_exact(s, 5))
                emit({"pointer": [x, y], "buttons": mask})
            elif t == 6:  # ClientCutText
                _, n = struct.unpack(">3sI", recv_exact(s, 7))
                recv_exact(s, n)
            else:
                emit({"unknown": t})
                return


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=5901)
    ap.add_argument("--user", default="rickie")
    ap.add_argument("--password", default="mac-pass")
    ap.add_argument("--name", default="工作室 iMac")
    args = ap.parse_args()
    srv = socket.create_server(("127.0.0.1", args.port))
    emit({"listening": args.port})
    while True:
        c, _ = srv.accept()
        emit({"connected": True})

        def run(c=c):
            try:
                Conn(c, args).serve()
            except (ConnectionError, OSError):
                pass
            finally:
                c.close()
                emit({"closed": True})
        threading.Thread(target=run, daemon=True).start()


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
