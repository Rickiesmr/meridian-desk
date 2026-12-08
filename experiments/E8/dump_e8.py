"""实验 E8：分享之后两边的组网状态里各看到什么（specs/001-一体化远控/design.md「风险与未决问题」E8，风险 RK-10）。

要回答三个问题：
  1. 主人的电脑 X 能不能看到被分享人 bob 的节点？看到的话带不带 ShareeNode 标记？
  2. X 对 bob 的组网地址做 WhoIs，能不能拿到 bob 的用户编号（准入、收回分享检测都靠它）？
  3. bob 那边看到的 X，用哪个字段判断“分享给我的”（候选：AltSharerUserID / UserID 不是自己）？

用法（两台电脑都装官方 Tailscale 客户端即可，字段和一体远控内置的 tailscaled 相同）：
  python dump_e8.py 阶段名 [要 WhoIs 的组网地址 ...]
阶段名用 before（分享前）/ shared（对方接受后）/ revoked（收回后）。
输出追加到同目录 result-<电脑名>.md；登录名（邮箱）只保留 @ 前第一个字母，不把邮箱写进文件。
"""
from __future__ import annotations

import json
import platform
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).parent
CANDIDATES = [
    r"C:\Program Files\Tailscale\tailscale.exe",
    "/Applications/Tailscale.app/Contents/MacOS/Tailscale",
]


def tailscale() -> str:
    found = shutil.which("tailscale")
    if found:
        return found
    for c in CANDIDATES:
        if Path(c).exists():
            return c
    sys.exit("找不到 tailscale 命令行，先装官方 Tailscale 客户端并登录")


def mask(s: str) -> str:
    """邮箱只留第一个字母：a***@example.com → 不写真实地址进实验记录。"""
    return re.sub(r"([A-Za-z0-9])[A-Za-z0-9._%+-]*@([A-Za-z0-9.-]+)", r"\1***@\2", s)


def run_json(args):
    r = subprocess.run([tailscale(), *args], capture_output=True, text=True, encoding="utf-8")
    if r.returncode:
        return {"error": (r.stderr or r.stdout).strip()}
    return json.loads(r.stdout)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    stage, addrs = sys.argv[1], sys.argv[2:]
    st = run_json(["status", "--json"])
    if "error" in st:
        sys.exit("tailscale status 失败：" + st["error"])
    users = {str(k): v for k, v in (st.get("User") or {}).items()}

    def who(uid):
        u = users.get(str(uid), {})
        return f"{uid}（{mask(u.get('LoginName', '?'))}）" if uid else "—"

    me = st["Self"]
    out = [f"## {stage}（{time.strftime('%Y-%m-%d %H:%M')}，本机 {me.get('HostName')}，本机用户 {who(me.get('UserID'))}）", "",
           "| 节点 | 系统 | 在线 | UserID | AltSharerUserID | ShareeNode | 组网地址 |", "|---|---|---|---|---|---|---|"]
    for p in (st.get("Peer") or {}).values():
        out.append(f"| {p.get('HostName')} | {p.get('OS')} | {p.get('Online')} | {who(p.get('UserID'))} | "
                   f"{who(p.get('AltSharerUserID'))} | {p.get('ShareeNode', False)} | {', '.join(p.get('TailscaleIPs') or [])} |")
    for a in addrs:
        w = run_json(["whois", "--json", a])
        if "error" in w:
            out += ["", f"WhoIs {a}：失败：{mask(w['error'])}"]
        else:
            up, node = w.get("UserProfile") or {}, w.get("Node") or {}
            out += ["", f"WhoIs {a}：用户 {up.get('ID')}（{mask(up.get('LoginName', '?'))}），节点 {node.get('Name')}，"
                        f"节点 User {node.get('User')}，Sharer {node.get('Sharer', 0)}"]
    text = "\n".join(out) + "\n\n"
    f = HERE / f"result-{platform.node()}.md"
    with f.open("a", encoding="utf-8") as fh:
        fh.write(text)
    print(text)
    print(f"已追加到 {f}")


if __name__ == "__main__":
    main()
