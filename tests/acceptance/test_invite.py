"""验收测试：认 Tailscale 分享邀请链接（R-029，specs/001-一体化远控/spec.md；2026-12-11 用户提出）。
规则在界面的纯 JS 模块 src/ui/share/invite.js 里（主界面读剪贴板时调它），这里用 Node 直接跑那份文件，
测的是发布出去的同一份代码，不另抄一份规则。
"""
import json
import shutil
import subprocess
import unittest
from pathlib import Path

INVITE_JS = Path(__file__).resolve().parents[2] / "src" / "ui" / "share" / "invite.js"
LINK = "https://login.tailscale.com/admin/invite/AbC123_x-9"
MIN = 60 * 1000


def classify(text, handled="", own_at=0, now=10 * 60 * MIN):
    """在 Node 里载入 invite.js（去掉 QML 的 .pragma 行），返回 classify(...) 的结果。"""
    src = INVITE_JS.read_text(encoding="utf-8").replace(".pragma library", "")
    call = f"console.log(JSON.stringify(classify({json.dumps(text)}, {json.dumps(handled)}, {own_at}, {now})))"
    out = subprocess.run([shutil.which("node") or "node", "-e", src + "\n" + call],
                         capture_output=True, text=True, encoding="utf-8", check=True).stdout
    return json.loads(out)


class Invite(unittest.TestCase):
    def test_T_R029_1_link_inside_text_is_found(self):
        r = classify(f"帮我看下电脑：{LINK} 谢谢")
        self.assertEqual(r["kind"], "incoming")
        self.assertEqual(r["code"], "AbC123_x-9")
        self.assertEqual(r["url"], LINK)

    def test_T_R029_1_other_text_is_ignored(self):
        for text in ("", "   ", "https://login.tailscale.com/admin/machines/100.64.0.2",
                     "https://example.com/admin/invite/AbC123", "邀请码 AbC123"):
            self.assertEqual(classify(text)["kind"], "none", text)

    def test_T_R029_1_handled_code_not_asked_again(self):
        self.assertEqual(classify(LINK, handled="AbC123_x-9")["kind"], "none")

    def test_T_R029_1_own_invite_within_30_minutes(self):
        now = 10 * 60 * MIN
        self.assertEqual(classify(LINK, own_at=now - 29 * MIN, now=now)["kind"], "own")
        self.assertEqual(classify(LINK, own_at=now - 31 * MIN, now=now)["kind"], "incoming")


if __name__ == "__main__":
    unittest.main()
